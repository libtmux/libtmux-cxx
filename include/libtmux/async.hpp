#pragma once

// Explicit bounded ownership for asynchronous Server commands.
// Results and global observations remain independent after admission.

#include "libtmux/abi.hpp"

#include "libtmux/cancellation.hpp"
#include "libtmux/command.hpp"
#include "libtmux/expected.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <version>

#if defined(__cpp_lib_jthread) && __cpp_lib_jthread >= 201911L
#include <stop_token>
#endif

LIBTMUX_NAMESPACE_BEGIN

class Server;

namespace detail {
class CommandCompletion;
} // namespace detail

enum class ReadyStatus : std::uint8_t { ready, timeout, closed };

/// The maximum number of accepted commands retaining any lifecycle leg.
/// `start` rejects zero with `DeliveryStatus::not_started`.
/// How many commands the runtime will admit at once.
struct CommandRuntimeConfig final {
  std::size_t capacity{256U};
};

/// A lock-consistent instant; values may change immediately after it is read.
/// Admission, refusal, and completion totals are monotonic.
/// The runtime's counters at one instant, for diagnostics rather than control.
///
/// Read under a lock and stale immediately after, so a caller must not branch
/// on `in_flight` expecting it to still hold. The totals only ever increase.
struct CommandRuntimeSnapshot final {
  std::size_t capacity{};
  /// Accepted commands retaining transport, result, or observer work.
  std::size_t in_flight{};
  /// Result handles not yet waited, detached, or destroyed.
  std::size_t pending_results{};
  /// Observer records not yet claimed for dispatch or discarded, ready or not.
  std::size_t pending_observers{};
  /// Commands admitted since startup.
  std::uint64_t accepted{};
  /// Commands refused before admission since startup.
  std::uint64_t refused{};
  /// Accepted results whose observer record, when present, is also ready.
  std::uint64_t completed{};
  /// True while neither stop nor close has ended admission.
  bool accepting{};
};

/// The first successful `close` report; every later call returns this value.
/// Discharge result and observer work first when `safe_to_unload` must be true.
struct CommandRuntimeShutdown final {
  /// Result obligations outstanding when the first close succeeded.
  std::size_t pending_results{};
  /// Observer obligations outstanding when the first close succeeded.
  std::size_t pending_observers{};
  /// Whether every owned child and transport thread retired.
  bool transports_stopped{};
  /// True only when transports and pending work ended and no caller-side
  /// readiness wait, dispatch or discard, including callback-target teardown,
  /// remains active.
  /// Callers must prevent concurrent or later runtime entry before unloading.
  bool safe_to_unload{};
  /// The first runtime lifecycle failure; an operation may also carry it.
  std::optional<CommandFailure> failure;
};

/// Move-only owner of the transport threads, admission bound, and observations.
/// Runtime operations, including `try_submit`, may race; move and destruction
/// may not.
class CommandRuntime final {
public:
  /// Starts the bounded transport; startup failures are not-started values.
  static expected<CommandRuntime, CommandFailure>
  start(CommandRuntimeConfig config = {});
  CommandRuntime(CommandRuntime&&) noexcept;
  CommandRuntime& operator=(CommandRuntime&&) noexcept;
  CommandRuntime(const CommandRuntime&) = delete;
  CommandRuntime& operator=(const CommandRuntime&) = delete;
  /// Stops and joins owned threads; pending observers are discarded, not
  /// invoked.
  /// Call `close` first when its terminal report matters.
  ~CommandRuntime();

  /// Stops admission and requests cancellation without waiting.
  void request_stop() noexcept;
  /// Joins every owned thread without invoking or discarding observers, and
  /// does not return or throw until every blocked `wait_ready` caller has left.
  /// The first successful report is cached; a throwing shutdown can be retried.
  [[nodiscard]] CommandRuntimeShutdown close();
  /// Reads one lock-consistent instant without waiting for work.
  [[nodiscard]] CommandRuntimeSnapshot snapshot() const noexcept;
  /// Waits for a ready observer without invoking it. `closed` means close has
  /// joined the transports and no ready observers remain, or this owner was moved.
  /// Ready records take precedence over closure and deadline expiry.
  [[nodiscard]] ReadyStatus
  wait_ready(std::chrono::steady_clock::time_point deadline =
                 std::chrono::steady_clock::time_point::max());
  [[nodiscard]] ReadyStatus wait_ready_for(std::chrono::milliseconds timeout);
  /// Runs one snapshot of ready observers on this thread and returns its count.
  /// A callback exception releases that record, propagates, and leaves later
  /// records.
  [[nodiscard]] std::size_t dispatch_ready();
  /// Releases ready observer obligations without invoking callbacks.
  /// Only one dispatch or discard call runs at once; competitors return zero.
  [[nodiscard]] std::size_t discard_ready();

  /// Readable exactly when `wait_ready` would return without blocking, for a
  /// caller that owns an event loop and cannot park a thread in `wait_ready`.
  /// The same contract as `Connection::notification_fd`:
  ///
  ///   - Readability is the signal. Do not read from it: the byte carries
  ///     nothing and is this runtime's to consume. Drain by taking the work —
  ///     `dispatch_ready` or `discard_ready` — which clears it.
  ///   - A closed runtime makes it readable, so a poller learns that no answer
  ///     is coming rather than waiting for one.
  ///   - Valid until this runtime is destroyed or moved from. `-1` when the
  ///     pipe could not be created, and on Windows, where the runtime has no
  ///     descriptor to offer; a caller that gets `-1` uses `wait_ready`.
  [[nodiscard]] int ready_fd() const noexcept;

private:
  struct State;
  explicit CommandRuntime(std::unique_ptr<State> state) noexcept;
  friend class Server;
  friend class detail::CommandCompletion;

  std::unique_ptr<State> state_;
};

/// Move-only result handle for one admitted command; its methods are not
/// concurrent. Destruction releases its result without cancelling the command.
/// It may outlive the runtime without retaining runtime threads.
class CommandOperation final {
public:
  CommandOperation(CommandOperation&& other) noexcept;
  CommandOperation& operator=(CommandOperation&& other) noexcept;
  CommandOperation(const CommandOperation&) = delete;
  CommandOperation& operator=(const CommandOperation&) = delete;
  ~CommandOperation();

  /// Consumes the same bounded answer `Server::run` gives.
  /// Waiting never dispatches the Server's global observer.
  [[nodiscard]] expected<std::string, CommandFailure> wait() &&;

  /// True means the result can be taken; false means only this wait expired.
  /// Neither outcome consumes the handle or changes the command's deadline.
  /// A consumed or moved-from handle reports FailureKind::validation.
  [[nodiscard]] expected<bool, CommandFailure>
  wait_until(std::chrono::steady_clock::time_point deadline) const;
  [[nodiscard]] expected<bool, CommandFailure>
  wait_for(std::chrono::milliseconds timeout) const;

  /// Portable cancellation overloads available on both libc++ and libstdc++.
  [[nodiscard]] expected<std::string, CommandFailure>
  wait(CancellationToken cancel) && {
    const CancellationCallback cancellation{std::move(cancel), cancellation_callback()};
    return std::move(*this).wait();
  }
  [[nodiscard]] expected<bool, CommandFailure>
  wait_until(std::chrono::steady_clock::time_point deadline,
             CancellationToken cancel) const {
    const CancellationCallback cancellation{std::move(cancel), cancellation_callback()};
    return wait_until(deadline);
  }
  [[nodiscard]] expected<bool, CommandFailure>
  wait_for(std::chrono::milliseconds timeout, CancellationToken cancel) const {
    const CancellationCallback cancellation{std::move(cancel), cancellation_callback()};
    return wait_for(timeout);
  }

#if defined(__cpp_lib_jthread) && __cpp_lib_jthread >= 201911L
  /// These three overloads exist only where the standard library provides
  /// `std::stop_token`. libstdc++ does; libc++ does not without
  /// `-fexperimental-library`, and this package pins clang with libc++ — so a
  /// default build of it has no `stop_token` overload at all, and a caller
  /// reaching for one meets "no matching member function" rather than anything
  /// that explains itself. Every non-token overload below is always present,
  /// and `cancel()` is the portable way to withdraw a wait.
  ///
  /// The token requests transport cancellation only during this wait; it
  /// cannot undo tmux work. The eventual result retains its command failure
  /// and delivery status.
  [[nodiscard]] expected<std::string, CommandFailure> wait(std::stop_token stop) && {
    const std::stop_callback cancellation{stop, cancellation_callback()};
    return std::move(*this).wait();
  }
  [[nodiscard]] expected<bool, CommandFailure>
  wait_until(std::chrono::steady_clock::time_point deadline,
             std::stop_token stop) const {
    const std::stop_callback cancellation{stop, cancellation_callback()};
    return wait_until(deadline);
  }
  [[nodiscard]] expected<bool, CommandFailure>
  wait_for(std::chrono::milliseconds timeout, std::stop_token stop) const {
    const std::stop_callback cancellation{stop, cancellation_callback()};
    return wait_for(timeout);
  }
#endif

  /// Releases the result obligation without cancelling the command.
  /// The Server's global observer remains a runtime obligation.
  void detach() && noexcept;

  /// Requests withdrawal; false means no live transport cancellation remains.
  /// The eventual result's delivery says whether tmux may have acted.
  [[nodiscard]] bool request_cancel();

private:
  struct State;
  explicit CommandOperation(std::unique_ptr<State> state) noexcept;
  [[nodiscard]] std::function<void()> cancellation_callback() const;
  friend class CommandRuntime;
  friend class Server;

  std::unique_ptr<State> state_;
};

LIBTMUX_NAMESPACE_END
