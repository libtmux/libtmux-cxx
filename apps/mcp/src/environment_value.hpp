#pragma once

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace libtmux::mcp::detail {

// Read an environment variable without collapsing set-but-empty values to
// absent: `LIBTMUX_TOOLSETS=` selects no toolset rather than the default.
[[nodiscard]] inline std::optional<std::string>
environment_value(std::string_view name) {
  const std::string owned{name};
#if defined(_MSC_VER)
  char* raw = nullptr;
  std::size_t length = 0U;
  if (_dupenv_s(&raw, &length, owned.c_str()) != 0 || raw == nullptr) {
    return std::nullopt;
  }
  struct FreeDeleter {
    void operator()(char* pointer) const noexcept { std::free(pointer); }
  };
  const std::unique_ptr<char, FreeDeleter> buffer{raw};
  return std::string{buffer.get()};
#else
  const char* const found = std::getenv(owned.c_str());
  if (found == nullptr) {
    return std::nullopt;
  }
  return std::string{found};
#endif
}

} // namespace libtmux::mcp::detail
