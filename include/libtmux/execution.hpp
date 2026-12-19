#pragma once

// Optional NVIDIA stdexec adapter for commands admitted by CommandRuntime.
// Pending commands leave the supplied scheduler available for other work.

#include "libtmux/detail/command_completion.hpp"
#include "libtmux/server.hpp"
#include <atomic>
#include <cstdint>

#include <exception>
#include <mutex>
#include <optional>
#include <stdexec/execution.hpp>
#include <thread>
#include <type_traits>
#include <utility>

LIBTMUX_NAMESPACE_BEGIN
namespace detail {

template <class Scheduler> struct CommandSender final {
  using sender_concept = stdexec::sender_tag;
  using completion_signatures = stdexec::completion_signatures<
      stdexec::set_value_t(std::string), stdexec::set_error_t(CommandFailure),
      stdexec::set_error_t(std::exception_ptr), stdexec::set_stopped_t()>;

  Scheduler scheduler;
  Server server;
  CommandRuntime* runtime;
  CommandRequest request;
  stdexec::inplace_stop_token stop;

  template <class Receiver> class Operation;

  template <class Receiver> auto connect(Receiver receiver) && {
    return Operation<Receiver>{std::move(*this), std::move(receiver)};
  }
};

template <class Scheduler>
template <class Receiver>
class CommandSender<Scheduler>::Operation final : public CommandCompletion {
public:
  using operation_state_concept = stdexec::operation_state_tag;

  Operation(CommandSender command, Receiver receiver)
      : command_{std::move(command)}, receiver_{std::move(receiver)},
        receiver_stop_{stdexec::get_stop_token(stdexec::get_env(receiver_))},
        delivery_{stdexec::connect(schedule_delivery(std::move(command_.scheduler)),
                                   Delivery{this})} {}

  void start() noexcept {
    try {
      if (command_.stop.stop_requested()) {
        finish(unexpected(
            CommandFailure{.kind = FailureKind::cancelled,
                           .delivery = DeliveryStatus::not_started,
                           .diagnostic = "command cancelled before sender admission"}));
        return;
      }
      if (receiver_stop_.stop_requested()) {
        stdexec::set_stopped(std::move(receiver_));
        return;
      }
      auto failure = submit(command_.server, *command_.runtime,
                            std::move(command_.request), *this);
      if (failure) {
        finish(unexpected(std::move(*failure)));
      }
    } catch (...) {
      stdexec::set_error(std::move(receiver_), std::current_exception());
    }
  }

private:
  using ReceiverStop = stdexec::stop_token_of_t<stdexec::env_of_t<Receiver>>;

  enum class Disposition : std::uint8_t { value, error, stopped };

  struct ScheduledResult final {
    Disposition disposition;
    std::exception_ptr error{};
  };

  struct Delivery final {
    using receiver_concept = stdexec::receiver_tag;
    Operation* operation;

    auto get_env() const noexcept -> stdexec::env_of_t<Receiver> {
      return stdexec::get_env(operation->receiver_);
    }

    void set_value() && noexcept { operation->scheduled({Disposition::value}); }
    void set_stopped() && noexcept { operation->scheduled({Disposition::stopped}); }

    template <class Error> void set_error(Error&& error) && noexcept {
      if constexpr (std::is_same_v<std::remove_cvref_t<Error>, std::exception_ptr>) {
        operation->scheduled({Disposition::error, std::forward<Error>(error)});
      } else {
        try {
          throw std::forward<Error>(error);
        } catch (...) {
          operation->scheduled({Disposition::error, std::current_exception()});
        }
      }
    }
  };

  static auto schedule_delivery(Scheduler&& scheduler) {
    // A receiver stop request withdraws transport work. Deliver its outcome.
    return stdexec::write_env(
        stdexec::schedule(std::move(scheduler)),
        stdexec::prop{stdexec::get_stop_token, stdexec::never_stop_token{}});
  }

  void bind_cancellation(CommandCancellation cancel) noexcept override {
    try {
      receiver_cancellation_.emplace(receiver_stop_, cancel);
      explicit_cancellation_.emplace(command_.stop, cancel);
    } catch (...) {
      cancellation_error_ = std::current_exception();
      cancel();
    }
  }

  void finish(Result answer) noexcept override {
    receiver_cancellation_.reset();
    explicit_cancellation_.reset();
    answer_.emplace(std::move(answer));
    std::unique_lock lock{handoff_};
    submitting_thread_.store(std::this_thread::get_id(), std::memory_order_release);
    stdexec::start(delivery_);
    submitting_thread_.store(std::thread::id{}, std::memory_order_release);
    auto inline_result = std::move(inline_result_);
    lock.unlock();
    if (inline_result) {
      deliver(std::move(*inline_result));
    }
  }

  void scheduled(ScheduledResult result) noexcept {
    if (std::this_thread::get_id() ==
        submitting_thread_.load(std::memory_order_acquire)) {
      inline_result_.emplace(std::move(result));
      return;
    }
    {
      // Completion permits destroying the scheduler. Let its start return first.
      const std::lock_guard lock{handoff_};
    }
    deliver(std::move(result));
  }

  void deliver(ScheduledResult result) noexcept {
    if (result.disposition == Disposition::stopped) {
      stdexec::set_stopped(std::move(receiver_));
      return;
    }
    if (result.disposition == Disposition::error) {
      stdexec::set_error(std::move(receiver_), std::move(result.error));
      return;
    }
    if (cancellation_error_) {
      auto error = std::move(cancellation_error_);
      stdexec::set_error(std::move(receiver_), std::move(error));
      return;
    }
    auto answer = std::move(*answer_);
    if (answer) {
      stdexec::set_value(std::move(receiver_), std::move(*answer));
    } else {
      stdexec::set_error(std::move(receiver_), std::move(answer.error()));
    }
  }

  CommandSender command_;
  Receiver receiver_;
  ReceiverStop receiver_stop_;
  std::optional<stdexec::stop_callback_for_t<ReceiverStop, CommandCancellation>>
      receiver_cancellation_;
  std::optional<stdexec::inplace_stop_callback<CommandCancellation>>
      explicit_cancellation_;
  std::exception_ptr cancellation_error_;
  std::optional<Result> answer_;
  std::mutex handoff_;
  std::atomic<std::thread::id> submitting_thread_{};
  std::optional<ScheduledResult> inline_result_;
  stdexec::connect_result_t<decltype(schedule_delivery(std::declval<Scheduler>())),
                            Delivery>
      delivery_;
};

} // namespace detail

/// Schedules admission and receiver completion on the supplied scheduler.
/// A scheduler that dispatches on another thread must return from posting the
/// work without waiting for the receiver. Inline completion is supported.
/// The runtime hands off an admitted result from its completion thread. An
/// inline scheduler can run a receiver on that thread. Receivers running there
/// must return promptly and arrange runtime shutdown on another thread.
///
/// Owns the server and request. The connected operation owns the receiver.
/// Keep the operation state alive until receiver completion begins. Keep the
/// runtime, scheduler and explicit stop source alive through completion, even
/// if `CommandRuntime::close` has already returned.
///
/// The value channel carries the output string. The error channel carries
/// `CommandFailure`, including delivery information, or `std::exception_ptr`.
/// The scheduler can also stop admission or delivery. Admission forwards
/// scheduler errors. Delivery scheduling errors use `std::exception_ptr`.
/// Receiver stop can stop admission or request transport cancellation after
/// admission. The optional explicit token also requests transport cancellation.
/// Global observers still require `CommandRuntime::dispatch_ready`.
///
/// [Run example](https://github.com/libtmux/libtmux-cxx/blob/master/docs/execution.md).
template <stdexec::scheduler Scheduler>
[[nodiscard]] auto command_sender(Scheduler scheduler, const Server& server,
                                  CommandRuntime& runtime, CommandRequest request,
                                  stdexec::inplace_stop_token stop = {}) {
  auto admission = stdexec::schedule(Scheduler{scheduler});
  return stdexec::let_value(
      std::move(admission),
      [command = detail::CommandSender{std::move(scheduler), server, &runtime,
                                       std::move(request), stop}]() mutable {
        return std::move(command);
      });
}

LIBTMUX_NAMESPACE_END
