#include "libtmux/cancellation.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

LIBTMUX_NAMESPACE_BEGIN

namespace detail {

struct CancellationState final {
  struct Entry {
    std::uint64_t id{};
    std::unique_ptr<CancellationCallbackBase> callback;
  };

  std::atomic<bool> stopped{false};
  std::mutex mutex;
  std::condition_variable done;
  std::uint64_t next_id{1U};
  std::uint64_t active_id{0U};
  std::thread::id active_thread{};
  std::deque<Entry> callbacks;
};

bool cancellation_requested(const std::shared_ptr<CancellationState>& state) noexcept {
  return state->stopped.load(std::memory_order_acquire);
}

bool request_cancellation(const std::shared_ptr<CancellationState>& state) noexcept {
  std::unique_lock lock{state->mutex};
  if (state->stopped.exchange(true, std::memory_order_release)) {
    return false;
  }
  const auto self = std::this_thread::get_id();
  while (!state->callbacks.empty()) {
    CancellationState::Entry entry = std::move(state->callbacks.front());
    state->callbacks.pop_front();
    state->active_id = entry.id;
    state->active_thread = self;
    lock.unlock();
    if (entry.callback) {
      try {
        entry.callback->invoke();
      } catch (...) {
      }
      entry.callback.reset();
    }
    lock.lock();
    state->active_id = 0U;
    state->active_thread = {};
    state->done.notify_all();
  }
  return true;
}

std::uint64_t
register_cancellation_callback(const std::shared_ptr<CancellationState>& state,
                               std::unique_ptr<CancellationCallbackBase>& callback) {
  std::lock_guard lock{state->mutex};
  if (state->stopped.load(std::memory_order_acquire)) {
    return 0U;
  }
  const std::uint64_t id = state->next_id++;
  state->callbacks.push_back(CancellationState::Entry{.id = id, .callback = nullptr});
  state->callbacks.back().callback = std::move(callback);
  return id;
}

void unregister_cancellation_callback(const std::shared_ptr<CancellationState>& state,
                                      std::uint64_t id) noexcept {
  std::unique_ptr<CancellationCallbackBase> discarded;
  {
    std::unique_lock lock{state->mutex};
    const auto found =
        std::ranges::find_if(state->callbacks, [id](const CancellationState::Entry& e) {
          return e.id == id;
        });
    if (found != state->callbacks.end()) {
      discarded = std::move(found->callback);
      state->callbacks.erase(found);
      return;
    }
    const auto self = std::this_thread::get_id();
    if (state->active_id == id && state->active_thread != self) {
      state->done.wait(lock, [&] { return state->active_id != id; });
    }
  }
}

} // namespace detail

CancellationSource::CancellationSource()
    : state_{std::make_shared<detail::CancellationState>()} {}

LIBTMUX_NAMESPACE_END
