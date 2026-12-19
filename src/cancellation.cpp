#include "libtmux/cancellation.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN

namespace detail {

struct CancellationState final {
  struct Entry {
    std::uint64_t id{};
    std::function<void()> callback;
    bool invoked{false};
  };

  std::atomic<bool> stopped{false};
  std::mutex mutex;
  std::condition_variable done;
  std::uint64_t next_id{1U};
  std::uint64_t active_id{0U};
  std::thread::id active_thread{};
  std::vector<Entry> callbacks;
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
  while (true) {
    auto next = std::ranges::find_if(
        state->callbacks, [](const CancellationState::Entry& e) { return !e.invoked; });
    if (next == state->callbacks.end()) {
      break;
    }
    next->invoked = true;
    const std::uint64_t id = next->id;
    std::function<void()> callback = std::move(next->callback);
    state->active_id = id;
    state->active_thread = self;
    lock.unlock();
    if (callback) {
      try {
        callback();
      } catch (...) {
      }
    }
    lock.lock();
    state->active_id = 0U;
    state->active_thread = {};
    state->done.notify_all();
  }
  state->callbacks.clear();
  return true;
}

std::uint64_t
register_cancellation_callback(const std::shared_ptr<CancellationState>& state,
                               std::function<void()>& callback) {
  std::lock_guard lock{state->mutex};
  if (state->stopped.load(std::memory_order_acquire)) {
    return 0U;
  }
  const std::uint64_t id = state->next_id++;
  state->callbacks.push_back(
      CancellationState::Entry{.id = id, .callback = std::move(callback)});
  return id;
}

void unregister_cancellation_callback(const std::shared_ptr<CancellationState>& state,
                                      std::uint64_t id) noexcept {
  std::unique_lock lock{state->mutex};
  const auto found = std::ranges::find_if(
      state->callbacks, [id](const CancellationState::Entry& e) { return e.id == id; });
  if (found != state->callbacks.end()) {
    if (!found->invoked) {
      state->callbacks.erase(found);
      return;
    }
  }
  const auto self = std::this_thread::get_id();
  if (state->active_id == id && state->active_thread != self) {
    state->done.wait(lock, [&] { return state->active_id != id; });
  }
}

} // namespace detail

CancellationSource::CancellationSource()
    : state_{std::make_shared<detail::CancellationState>()} {}

LIBTMUX_NAMESPACE_END
