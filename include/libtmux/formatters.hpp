#pragma once

// Opt-in `std::formatter` specializations for core value types.
//
// Kept out of `command.hpp` and `entities.hpp` so callers that do not use
// `std::format` do not parse `<format>`. Included automatically by the
// umbrella header `libtmux/libtmux.hpp`.
//
// Inheriting `std::formatter<std::string>` / `std::formatter<std::string_view>`
// keeps fill, alignment, and width specs working (`{:>40}`, `{:>24}`).
// `__cpp_lib_format` is deliberately not tested here: libc++ 18 leaves it
// undefined while `std::format` works, so guarding on it would drop these
// specializations on Clang while keeping them on GCC.

#include "libtmux/command.hpp"
#include "libtmux/entities.hpp"
#include <format>
#include <string>
#include <string_view>

template <>
struct std::formatter<libtmux::CommandFailure> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::CommandFailure& failure, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(failure), context);
  }
};

template <typename Kind>
struct std::formatter<libtmux::EntityId<Kind>> : std::formatter<std::string_view> {
  template <typename Context>
  auto format(const libtmux::EntityId<Kind>& value, Context& context) const {
    return std::formatter<std::string_view>::format(value.value(), context);
  }
};

template <> struct std::formatter<libtmux::Session> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::Session& value, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(value), context);
  }
};

template <> struct std::formatter<libtmux::Window> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::Window& value, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(value), context);
  }
};

template <> struct std::formatter<libtmux::Pane> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::Pane& value, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(value), context);
  }
};

template <> struct std::formatter<libtmux::Client> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::Client& value, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(value), context);
  }
};
