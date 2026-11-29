#include "libtmux/notification.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string_view>

namespace {

thread_local bool count_allocations = false;
thread_local std::size_t allocation_count = 0;

void* allocate(std::size_t size) {
  if (count_allocations) {
    ++allocation_count;
  }
  if (void* allocation = std::malloc(size == 0U ? 1U : size)) {
    return allocation;
  }
  throw std::bad_alloc{};
}

} // namespace

void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void operator delete(void* allocation) noexcept { std::free(allocation); }
void operator delete[](void* allocation) noexcept { std::free(allocation); }
void operator delete(void* allocation, std::size_t) noexcept { std::free(allocation); }
void operator delete[](void* allocation, std::size_t) noexcept {
  std::free(allocation);
}

int main() {
  constexpr auto lines = std::to_array<std::string_view>({
      "%output %7 two words\nnext",
      "%extended-output %7 42 future : a b\nc",
      "%subscription-changed watch $1 @2 0 %7 : a b",
      "%window-pane-changed @2 %7",
      "%output",
      "%extended-output %7",
      "%subscription-changed watch",
      "",
  });
  std::array<libtmux::Notification, lines.size()> notifications;
  for (std::size_t index = 0; index < lines.size(); ++index) {
    const auto* first = reinterpret_cast<const std::byte*>(lines[index].data());
    notifications[index].body.assign(first, first + lines[index].size());
  }

  count_allocations = true;
  for (const auto& notification : notifications) {
    static_cast<void>(libtmux::parse(notification));
  }
  count_allocations = false;

  if (allocation_count != 0U) {
    std::fprintf(stderr, "notification parsing allocated %zu times\n",
                 allocation_count);
    return 1;
  }
  return 0;
}
