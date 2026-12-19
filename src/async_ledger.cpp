#include "async_runtime_internal.hpp"

LIBTMUX_NAMESPACE_BEGIN

namespace detail::async_runtime {

bool RuntimeLedger::accepting() const noexcept {
  std::lock_guard lock{mutex_};
  return accepting_;
}

void RuntimeLedger::stop() noexcept {
  std::lock_guard lock{mutex_};
  accepting_ = false;
}

bool RuntimeLedger::full() const noexcept {
  std::lock_guard lock{mutex_};
  return in_flight_ >= capacity_;
}

void RuntimeLedger::refuse() noexcept {
  std::lock_guard lock{mutex_};
  ++refused_;
}

CommandRuntimeSnapshot RuntimeLedger::snapshot() const noexcept {
  std::lock_guard lock{mutex_};
  return CommandRuntimeSnapshot{.capacity = capacity_,
                                .in_flight = in_flight_,
                                .pending_results = pending_results_,
                                .pending_observers = pending_observers_,
                                .accepted = accepted_,
                                .refused = refused_,
                                .completed = completed_,
                                .accepting = accepting_};
}

void RuntimeLease::admit(bool has_observer) noexcept {
  std::lock_guard lock{ledger_->mutex_};
  admitted_ = true;
  observer_finished_ = !has_observer;
  ++ledger_->in_flight_;
  ++ledger_->pending_results_;
  if (has_observer) {
    ++ledger_->pending_observers_;
  }
  ++ledger_->accepted_;
}

void RuntimeLease::complete() noexcept {
  std::lock_guard lock{ledger_->mutex_};
  if (admitted_ && !completed_) {
    completed_ = true;
    ++ledger_->completed_;
  }
}

void RuntimeLease::finish(Leg leg) noexcept {
  std::lock_guard lock{ledger_->mutex_};
  if (!admitted_) {
    return;
  }
  switch (leg) {
  case Leg::transport:
    transport_finished_ = true;
    break;
  case Leg::result:
    if (!result_finished_) {
      result_finished_ = true;
      --ledger_->pending_results_;
    }
    break;
  case Leg::observer:
    if (!observer_finished_) {
      observer_finished_ = true;
      --ledger_->pending_observers_;
    }
    break;
  }
  if (!released_ && transport_finished_ && result_finished_ && observer_finished_) {
    released_ = true;
    --ledger_->in_flight_;
  }
}

} // namespace detail::async_runtime

#if !defined(_WIN32) && defined(LIBTMUX_FAULT_INJECTION)
namespace detail::async_runtime {

std::mutex launch_observer_mutex;
std::function<void(const detail::ProcessRequest&)> runtime_launch_observer;
std::function<void()> runtime_completion_observer;
std::optional<detail::RuntimeFailurePoint> runtime_action_failure;
bool fail_runtime_start{};
bool fail_runtime_subscription{};
bool force_windows_validation{};

[[nodiscard]] std::function<void(const detail::ProcessRequest&)>
copy_runtime_launch_observer() {
  std::lock_guard lock{launch_observer_mutex};
  return runtime_launch_observer;
}

[[nodiscard]] bool consume_runtime_start_failure() {
  std::lock_guard lock{launch_observer_mutex};
  return std::exchange(fail_runtime_start, false);
}

[[nodiscard]] bool consume_runtime_subscription_failure() {
  std::lock_guard lock{launch_observer_mutex};
  return std::exchange(fail_runtime_subscription, false);
}

[[nodiscard]] bool use_windows_validation_for_test() {
  std::lock_guard lock{launch_observer_mutex};
  return force_windows_validation;
}

[[nodiscard]] bool consume_runtime_action_failure(detail::RuntimeFailurePoint point) {
  std::lock_guard lock{launch_observer_mutex};
  if (runtime_action_failure != point) {
    return false;
  }
  runtime_action_failure.reset();
  return true;
}

void notify_runtime_completion_observer() noexcept {
  std::function<void()> observer;
  try {
    {
      std::lock_guard lock{launch_observer_mutex};
      observer = runtime_completion_observer;
    }
    if (observer) {
      observer();
    }
  } catch (...) {
  }
}

} // namespace detail::async_runtime

namespace detail {

void set_async_runtime::runtime_launch_observer_for_test(
    std::function<void(const ProcessRequest&)> observer) {
  std::lock_guard lock{async_runtime::launch_observer_mutex};
  async_runtime::runtime_launch_observer = std::move(observer);
}

void fail_next_runtime_action_for_test(RuntimeFailurePoint point) {
  std::lock_guard lock{async_runtime::launch_observer_mutex};
  async_runtime::runtime_action_failure = point;
}

void set_async_runtime::runtime_completion_observer_for_test(
    std::function<void()> observer) {
  std::lock_guard lock{async_runtime::launch_observer_mutex};
  async_runtime::runtime_completion_observer = std::move(observer);
}

void fail_next_runtime_start_for_test() {
  std::lock_guard lock{async_runtime::launch_observer_mutex};
  async_runtime::fail_runtime_start = true;
}

void fail_next_runtime_subscription_for_test() {
  std::lock_guard lock{async_runtime::launch_observer_mutex};
  async_runtime::fail_runtime_subscription = true;
}

void force_runtime_windows_validation_for_test(bool enabled) {
  std::lock_guard lock{async_runtime::launch_observer_mutex};
  async_runtime::force_windows_validation = enabled;
}

} // namespace detail
#endif

LIBTMUX_NAMESPACE_END
