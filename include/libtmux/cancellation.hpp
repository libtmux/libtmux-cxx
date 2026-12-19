#pragma once

// Portable cooperative cancellation across libc++ 18 and libstdc++.
//
// `std::stop_token` is absent on default libc++ 18 builds without
// `-fexperimental-library`. Unlike `std::stop_token` (which terminates on an
// uncaught callback exception), `CancellationSource::request_stop()` swallows
// callback exceptions while inline execution during `CancellationCallback`
// construction lets them propagate.

#include "libtmux/abi.hpp"

#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

LIBTMUX_NAMESPACE_BEGIN

namespace detail {
struct CancellationState;
struct CancellationCallbackBase {
  virtual ~CancellationCallbackBase() = default;
  virtual void invoke() = 0;
};
template <typename Callback>
class CancellationCallbackModel final : public CancellationCallbackBase {
public:
  template <typename Source>
  explicit CancellationCallbackModel(Source&& callback) noexcept(
      std::is_nothrow_constructible_v<Callback, Source&&>)
      : callback_{std::forward<Source>(callback)} {}
  void invoke() override { std::invoke(callback_); }

private:
  Callback callback_;
};
[[nodiscard]] bool
cancellation_requested(const std::shared_ptr<CancellationState>& state) noexcept;
[[nodiscard]] bool
request_cancellation(const std::shared_ptr<CancellationState>& state) noexcept;
[[nodiscard]] std::uint64_t
register_cancellation_callback(const std::shared_ptr<CancellationState>& state,
                               std::unique_ptr<CancellationCallbackBase>& callback);
void unregister_cancellation_callback(const std::shared_ptr<CancellationState>& state,
                                      std::uint64_t id) noexcept;
} // namespace detail

class CancellationSource;
class CancellationCallback;

/// Copyable observer of a `CancellationSource`. Checking `stop_requested()` is
/// lock-free.
class CancellationToken final {
public:
  CancellationToken() noexcept = default;

  [[nodiscard]] bool stop_possible() const noexcept {
    return static_cast<bool>(state_);
  }
  [[nodiscard]] bool stop_requested() const noexcept {
    return state_ != nullptr && detail::cancellation_requested(state_);
  }
  [[nodiscard]] explicit operator bool() const noexcept { return stop_possible(); }

private:
  friend class CancellationSource;
  friend class CancellationCallback;

  explicit CancellationToken(std::shared_ptr<detail::CancellationState> state) noexcept
      : state_{std::move(state)} {}

  std::shared_ptr<detail::CancellationState> state_{};
};

/// Copyable handle that triggers cancellation for all tokens issued from it.
class CancellationSource final {
public:
  CancellationSource();

  [[nodiscard]] CancellationToken token() const noexcept {
    return CancellationToken{state_};
  }
  [[nodiscard]] bool stop_requested() const noexcept {
    return state_ != nullptr && detail::cancellation_requested(state_);
  }
  bool request_stop() noexcept {
    return state_ != nullptr && detail::request_cancellation(state_);
  }

private:
  std::shared_ptr<detail::CancellationState> state_{};
};

/// RAII callback registration on a `CancellationToken`.
///
/// If the token is already stopped, the callback runs inline during
/// construction (and exceptions propagate). When invoked by
/// `CancellationSource::request_stop()`, exceptions are swallowed. Destruction
/// unregisters the callback and waits for any concurrent invocation on another
/// thread to finish without self-deadlocking when destroyed from inside its own
/// callback.
class CancellationCallback final {
public:
  template <typename Callback>
    requires std::invocable<std::decay_t<Callback>&> &&
             std::constructible_from<std::decay_t<Callback>, Callback&&>
  CancellationCallback(CancellationToken token, Callback&& callback) {
    if (!token.stop_possible()) {
      return;
    }
    std::unique_ptr<detail::CancellationCallbackBase> fn =
        std::make_unique<detail::CancellationCallbackModel<std::decay_t<Callback>>>(
            std::forward<Callback>(callback));
    state_ = std::move(token.state_);
    id_ = detail::register_cancellation_callback(state_, fn);
    if (id_ == 0U && fn) {
      state_.reset();
      fn->invoke();
    }
  }

  CancellationCallback(const CancellationCallback&) = delete;
  CancellationCallback& operator=(const CancellationCallback&) = delete;
  CancellationCallback(CancellationCallback&&) = delete;
  CancellationCallback& operator=(CancellationCallback&&) = delete;

  ~CancellationCallback() noexcept {
    if (state_ != nullptr && id_ != 0U) {
      detail::unregister_cancellation_callback(state_, id_);
    }
  }

private:
  std::shared_ptr<detail::CancellationState> state_{};
  std::uint64_t id_{0U};
};

LIBTMUX_NAMESPACE_END
