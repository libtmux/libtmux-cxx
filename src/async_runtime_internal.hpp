#pragma once

#include "libtmux/async.hpp"
#include "libtmux/detail/command_completion.hpp"

#include "backend.hpp"
#include "command_engine.hpp"
#include "completion_queue.hpp"
#include "deadline.hpp"
#include "operation_state.hpp"
#include "process.hpp"
#include "process_validation.hpp"
#if !defined(_WIN32)
#include "process_engine.hpp"
#endif

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "libtmux/server.hpp"

LIBTMUX_NAMESPACE_BEGIN

namespace detail::async_runtime {

[[nodiscard]] inline ReadyStatus to_ready_status(detail::QueueReadyStatus status) {
  switch (status) {
  case detail::QueueReadyStatus::ready:
    return ReadyStatus::ready;
  case detail::QueueReadyStatus::timeout:
    return ReadyStatus::timeout;
  case detail::QueueReadyStatus::closed:
    return ReadyStatus::closed;
  }
  return ReadyStatus::closed;
}

[[nodiscard]] inline CommandFailure immediate_failure(FailureKind kind,
                                                      std::string diagnostic) {
  return CommandFailure{.kind = kind,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic = std::move(diagnostic)};
}

[[nodiscard]] inline CommandFailure
accepted_internal_failure(std::string_view diagnostic) noexcept {
  CommandFailure failure{.kind = FailureKind::pipe,
                         .delivery = DeliveryStatus::indeterminate,
                         .diagnostic = {}};
  // A diagnostic allocation must not interrupt completion of admitted work.
  try {
    failure.diagnostic.assign(diagnostic);
  } catch (const std::bad_alloc&) {
  }
  return failure;
}

#if !defined(_WIN32)
[[nodiscard]] inline FailureKind process_failure_kind(detail::ProcessError::Kind kind) {
  switch (kind) {
  case detail::ProcessError::Kind::validation:
    return FailureKind::validation;
  case detail::ProcessError::Kind::spawn:
    return FailureKind::spawn;
  case detail::ProcessError::Kind::pre_exec:
    return FailureKind::pre_exec;
  case detail::ProcessError::Kind::pipe:
  case detail::ProcessError::Kind::output_limit:
    return FailureKind::pipe;
  case detail::ProcessError::Kind::timeout:
    return FailureKind::timeout;
  case detail::ProcessError::Kind::cancelled:
    return FailureKind::cancelled;
  }
  return FailureKind::pipe;
}
#endif

class RuntimeLedger final {
public:
  explicit RuntimeLedger(std::size_t capacity) noexcept : capacity_{capacity} {}

  [[nodiscard]] bool accepting() const noexcept;
  void stop() noexcept;
  [[nodiscard]] bool full() const noexcept;
  void refuse() noexcept;
  [[nodiscard]] CommandRuntimeSnapshot snapshot() const noexcept;

private:
  friend class RuntimeLease;

  mutable std::mutex mutex_;
  std::size_t capacity_{};
  std::size_t in_flight_{};
  std::size_t pending_results_{};
  std::size_t pending_observers_{};
  std::uint64_t accepted_{};
  std::uint64_t refused_{};
  std::uint64_t completed_{};
  bool accepting_{true};
};

class RuntimeLease final {
public:
  explicit RuntimeLease(std::shared_ptr<RuntimeLedger> ledger) noexcept
      : ledger_{std::move(ledger)} {}

  void admit(bool has_observer) noexcept;
  void complete() noexcept;
  void finish_transport() noexcept { finish(Leg::transport); }
  void finish_result() noexcept { finish(Leg::result); }
  void finish_observer() noexcept { finish(Leg::observer); }

private:
  enum class Leg : std::uint8_t { transport, result, observer };

  void finish(Leg leg) noexcept;

  std::shared_ptr<RuntimeLedger> ledger_;
  bool admitted_{};
  bool completed_{};
  bool transport_finished_{};
  bool result_finished_{};
  bool observer_finished_{};
  bool released_{};
};

class ResultHooks final : public detail::OperationHooks {
public:
  explicit ResultHooks(std::shared_ptr<RuntimeLease> lease) noexcept
      : lease_{std::move(lease)} {}

  void wake_reactor() noexcept override {}

  void release_admission() noexcept override {
    if (lease_) {
      lease_->finish_result();
      lease_.reset();
    }
  }

private:
  std::shared_ptr<RuntimeLease> lease_;
};

class ObserverLeg final {
public:
  explicit ObserverLeg(std::shared_ptr<RuntimeLease> lease) noexcept
      : lease_{std::move(lease)} {}
  ~ObserverLeg() { release(); }
  ObserverLeg(const ObserverLeg&) = delete;
  ObserverLeg& operator=(const ObserverLeg&) = delete;
  ObserverLeg(ObserverLeg&& other) noexcept : lease_{std::move(other.lease_)} {}
  ObserverLeg& operator=(ObserverLeg&&) = delete;

  void release() noexcept {
    if (lease_) {
      lease_->finish_observer();
      lease_.reset();
    }
  }

private:
  std::shared_ptr<RuntimeLease> lease_;
};

struct Observation final {
  CommandObserver callback;
  std::string command;
  std::vector<std::string> argv;
  CommandFailure failure;
  bool failed{};
  // Measured from admission to the result being ready, which for an
  // asynchronous command is the wait a caller actually paid — not the span
  // the dispatching thread spent inside tmux.
  std::chrono::steady_clock::time_point started{std::chrono::steady_clock::now()};
  std::optional<std::chrono::nanoseconds> elapsed{};

  void dispatch() const {
    callback(CommandReport{.command = command,
                           .argv = argv,
                           .failure = failed ? &failure : nullptr,
                           .elapsed = elapsed});
  }
};

class ObserverRecord final {
public:
  ObserverRecord(std::shared_ptr<Observation> observation,
                 std::shared_ptr<RuntimeLease> lease) noexcept
      : observation_{std::move(observation)}, leg_{std::move(lease)} {}
  ~ObserverRecord() {
    leg_.release();
    observation_.reset();
  }
  ObserverRecord(const ObserverRecord&) = delete;
  ObserverRecord& operator=(const ObserverRecord&) = delete;
  ObserverRecord(ObserverRecord&&) noexcept = default;
  ObserverRecord& operator=(ObserverRecord&&) = delete;

  void operator()() {
    leg_.release();
    observation_->dispatch();
  }

private:
  std::shared_ptr<Observation> observation_;
  ObserverLeg leg_;
};

class ActiveObserverDisposition final {
public:
  explicit ActiveObserverDisposition(std::atomic_size_t& active) noexcept
      : active_{active} {
    active_.fetch_add(1U);
  }
  ~ActiveObserverDisposition() { active_.fetch_sub(1U); }
  ActiveObserverDisposition(const ActiveObserverDisposition&) = delete;
  ActiveObserverDisposition& operator=(const ActiveObserverDisposition&) = delete;

private:
  std::atomic_size_t& active_;
};

// Blocked `wait_ready` callers, which `close` waits out. Never held by the
// closing thread: `wait_ready` runs no caller code.
class ActiveReadinessWait final {
public:
  ActiveReadinessWait(std::atomic_size_t& active, std::mutex& mutex,
                      std::condition_variable& idle) noexcept
      : active_{active}, mutex_{mutex}, idle_{idle} {
    active_.fetch_add(1U);
  }
  ~ActiveReadinessWait() {
    const std::lock_guard<std::mutex> lock{mutex_};
    if (active_.fetch_sub(1U) == 1U) {
      idle_.notify_all();
    }
  }
  ActiveReadinessWait(const ActiveReadinessWait&) = delete;
  ActiveReadinessWait& operator=(const ActiveReadinessWait&) = delete;

private:
  std::atomic_size_t& active_;
  std::mutex& mutex_;
  std::condition_variable& idle_;
};

#if !defined(_WIN32)
#if defined(LIBTMUX_FAULT_INJECTION)
[[nodiscard]] std::function<void(const detail::ProcessRequest&)>
copy_runtime_launch_observer();
[[nodiscard]] bool consume_runtime_start_failure();
[[nodiscard]] bool consume_runtime_subscription_failure();
[[nodiscard]] bool use_windows_validation_for_test();
[[nodiscard]] bool consume_runtime_action_failure(detail::RuntimeFailurePoint point);
void notify_runtime_completion_observer() noexcept;
#else
// Constant-false stubs fold test-only branches out of shipped archives so
// neither the lock nor fault-injection paths are linked.
[[nodiscard]] constexpr bool consume_runtime_start_failure() noexcept { return false; }
[[nodiscard]] constexpr bool consume_runtime_subscription_failure() noexcept {
  return false;
}
[[nodiscard]] constexpr bool use_windows_validation_for_test() noexcept {
  return false;
}
[[nodiscard]] constexpr bool
consume_runtime_action_failure(detail::RuntimeFailurePoint) noexcept {
  return false;
}
[[nodiscard]] inline std::function<void(const detail::ProcessRequest&)>
copy_runtime_launch_observer() {
  return {};
}
inline void notify_runtime_completion_observer() noexcept {}
#endif
#endif

} // namespace detail::async_runtime
LIBTMUX_NAMESPACE_END
