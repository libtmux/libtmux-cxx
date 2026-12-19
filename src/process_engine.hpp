#pragma once

// Running tmux without waiting for it.
//
// Two threads and no more, whatever the load. A launch lane does process
// creation only, so a platform call that blocks cannot stall anything already
// running. A reactor owns every live child: its pipes, its deadline, its exit,
// and the one publication that fixes each caller's outcome.
//
// A submission completes when the child has exited *and* its output has ended.
// Those are separate facts and the earlier one is not an answer, which is the
// invariant CPython's subprocess transport enforces in `_try_finish`.

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "libtmux/expected.hpp"
#include "move_only_function.hpp"
#include "operation_state.hpp"
#include "posix_child.hpp"
#include "process.hpp"

LIBTMUX_NAMESPACE_BEGIN
namespace detail {

enum class EngineReactorEvent : std::uint8_t {
  waiting_for_launch,
  exited,
};

struct EngineConfig final {
  // Accepted work in flight. Submission past this is refused rather than
  // queued, so a caller learns immediately instead of waiting behind a bound
  // it cannot see.
  std::size_t operation_limit{256U};
  // A private scheduling seam for deterministic admission-race coverage.
  std::function<void()> admission_gate{};
  // A private pre-spawn seam for deterministic FIFO launch coverage.
  std::function<void(const ProcessRequest&)> launch_observer{};
  // A private scheduling seam for deterministic reactor shutdown coverage.
  std::function<void(EngineReactorEvent)> reactor_observer{};
};

// What shutdown could not finish, so a caller is told rather than assured.
struct EngineShutdown final {
  std::size_t operations_published{0U};
  std::size_t children_reaped{0U};
  bool complete{false};
};

// A submission the launch lane has not reached yet.
struct EnginePending final {
  ProcessRequest request;
  OperationSource<ProcessReply> source;
  std::optional<ChildClock::time_point> deadline;
  MoveOnlyFunction<void()> retirement_hook;
};

// A child the reactor owns.
struct EngineLive final {
  PosixChild child;
  OperationSource<ProcessReply> source;
  std::optional<ChildClock::time_point> deadline;
  ChildClock::time_point exit_drain_deadline{ChildClock::time_point::max()};
  std::optional<ChildClock::time_point> terminate_deadline{};
  std::optional<ProcessError> failure{};
  bool killed{false};
  // Ended because the caller withdrew, not because a deadline passed.
  bool withdrawn{false};
  // Ended because the engine is closing, which is neither.
  bool abandoned{false};
  MoveOnlyFunction<void()> retirement_hook;
};

struct EngineFailure final {
  std::string_view operation;
  std::error_code cause;
};

struct EngineAdmission final {
  bool accepted{false};
  std::optional<EngineFailure> failure{};
};

// A launch and fatal publication share this lock. Once launch has crossed
// this gate, its posix_spawn happens before a later fatal state can publish.
class EngineLaunchGate final {
public:
  EngineLaunchGate(EngineLaunchGate&&) noexcept = default;
  EngineLaunchGate& operator=(EngineLaunchGate&&) noexcept = default;
  EngineLaunchGate(const EngineLaunchGate&) = delete;
  EngineLaunchGate& operator=(const EngineLaunchGate&) = delete;

  [[nodiscard]] const std::optional<EngineFailure>& failure() const noexcept {
    return failure_;
  }
  void unlock() noexcept { lock_.unlock(); }

private:
  friend class EngineChannel;
  EngineLaunchGate(std::unique_lock<std::mutex> lock,
                   std::optional<EngineFailure> failure) noexcept
      : lock_{std::move(lock)}, failure_{failure} {}

  std::unique_lock<std::mutex> lock_;
  std::optional<EngineFailure> failure_;
};

// What a hook may still be holding once the engine is gone.
//
// The engine's threads must not own the engine, or its shutdown never runs.
// Nor may a hook revive it: `release_admission` is reached from the reactor,
// and reviving the engine there would leave the reactor joining itself. So
// the two things a hook reaches for -- the wake pipe and the admission count
// -- live here, where holding them keeps no thread alive and revives nothing.
class EngineChannel final {
public:
  EngineChannel(std::size_t operation_limit, int wake_read, int wake_write) noexcept;
  ~EngineChannel();
  EngineChannel(const EngineChannel&) = delete;
  EngineChannel& operator=(const EngineChannel&) = delete;

  // Accepted work in flight, against the bound. A refused caller is told at
  // once rather than queued behind a limit it cannot see.
  [[nodiscard]] EngineAdmission admit() noexcept;
  void release() noexcept;

  [[nodiscard]] EngineLaunchGate gate_launch() noexcept;

  void wake() noexcept;
  void drain() noexcept;
  void fail(std::string_view operation, int error_number) noexcept;
  [[nodiscard]] std::optional<EngineFailure> failure() const noexcept;
  [[nodiscard]] int wake_descriptor() const noexcept { return wake_read_; }

private:
  mutable std::mutex mutex_;
  std::size_t operation_limit_;
  std::size_t in_flight_{0U};
  int wake_read_{-1};
  int wake_write_{-1};
  std::optional<EngineFailure> failure_;
};

class ProcessEngine final {
public:
  [[nodiscard]] static expected<std::shared_ptr<ProcessEngine>, ProcessError>
  start(EngineConfig config = {});

  ~ProcessEngine();
  ProcessEngine(const ProcessEngine&) = delete;
  ProcessEngine& operator=(const ProcessEngine&) = delete;

  // Never waits. A closed engine or a full admission bound answers at once
  // with an operation that is already published.
  [[nodiscard]] Operation<ProcessReply>
  submit(ProcessRequest request, MoveOnlyFunction<void()> retirement_hook = {});

  void request_stop() noexcept;
  [[nodiscard]] EngineShutdown close();

private:
  explicit ProcessEngine(
      std::shared_ptr<EngineChannel> channel, std::function<void()> admission_gate,
      std::function<void(const ProcessRequest&)> launch_observer,
      std::function<void(EngineReactorEvent)> reactor_observer) noexcept;

  void launch_loop();
  void launch_one(EnginePending work, bool stopping,
                  std::optional<EngineFailure> failure);
  void reactor_loop();
  void fail(EngineFailure failure);

  std::shared_ptr<EngineChannel> channel_;
  std::function<void()> admission_gate_;
  std::function<void(const ProcessRequest&)> launch_observer_;
  std::function<void(EngineReactorEvent)> reactor_observer_;

  std::mutex mutex_;
  std::condition_variable launch_ready_;
  std::deque<EnginePending> pending_;
  std::vector<EngineLive> arrived_;
  // Work the launch lane has taken but not yet handed over. It is in neither
  // queue while the platform creates the process, and a reactor that read
  // that gap as "nothing left" would return and strand a live child.
  std::size_t launching_{0U};
  bool stop_requested_{false};
  bool close_joining_{false};
  bool terminal_{false};
  std::optional<EngineFailure> failure_;
  std::condition_variable terminal_ready_;
  EngineShutdown terminal_shutdown_{};

  std::size_t published_{0U};
  std::size_t reaped_{0U};

  std::thread launcher_;
  std::thread reactor_;
};

// Named here rather than inside the fault-injection guard below: the runtime
// names these points in its own code, so the enum exists in every build.
enum class RuntimeFailurePoint : std::uint8_t {
  completion_queue,
  result_publication,
  observer_enqueue,
  engine_shutdown,
  close,
};

// Fault injection, compiled in only where `LIBTMUX_ENABLE_FAULT_INJECTION`
// asks for it.
//
// These reach error paths a caller cannot provoke — a thread that will not
// start, an allocation that fails while a result is published — and they do it
// through process-wide mutable state. That state has no business in the
// archive a consumer links, so the default build has neither these entry
// points nor the globals behind them, and the branches that read them fold
// away. One lane turns it on and runs the tests that need it.
#if defined(LIBTMUX_FAULT_INJECTION)
void set_runtime_launch_observer_for_test(
    std::function<void(const ProcessRequest&)> observer);
void fail_next_runtime_action_for_test(RuntimeFailurePoint point);
void set_runtime_completion_observer_for_test(std::function<void()> observer);
void fail_next_runtime_start_for_test();
void fail_next_runtime_subscription_for_test();
void force_runtime_windows_validation_for_test(bool enabled);
#endif

} // namespace detail
LIBTMUX_NAMESPACE_END
