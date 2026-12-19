#pragma once

#include "process.hpp"
#include <cstdint>

#include <cstddef>

LIBTMUX_NAMESPACE_BEGIN
namespace detail {

enum class ProcessValidationMode : std::uint8_t { posix, windows };

enum class ProcessValidationFailure : std::uint8_t {
  none,
  structure,
  malformed_utf8,
  command_line_too_long,
};

struct ProcessValidationResult final {
  ProcessValidationFailure failure{ProcessValidationFailure::none};
  std::size_t windows_command_line_size{};
};

[[nodiscard]] ProcessValidationResult
validate_process_request(const ProcessRequest& request, ProcessValidationMode mode);

} // namespace detail
LIBTMUX_NAMESPACE_END
