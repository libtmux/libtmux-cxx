#pragma once

#include "libtmux/control.hpp"
#include "libtmux/expected.hpp"

#include <array>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <sys/types.h>
#include <sys/wait.h>

LIBTMUX_NAMESPACE_BEGIN
namespace detail::connection_spawn {

using Clock = std::chrono::steady_clock;
using BoundarySeed = std::array<unsigned char, 16>;

inline constexpr std::size_t kMinimumBoundaryBytes = 128U;

// Only exits are wanted; some platforms report stops from `waitid` anyway.
// `LIBTMUX_SIMULATE_STOP_REPORTING_WAITID` requests stops to reproduce that
// shutdown deadlock on platforms that do not.
#if defined(LIBTMUX_SIMULATE_STOP_REPORTING_WAITID)
inline constexpr int kChildWaitOptions = WEXITED | WSTOPPED | WNOWAIT;
#else
inline constexpr int kChildWaitOptions = WEXITED | WNOWAIT;
#endif

struct SpawnedClient {
  pid_t pid{-1};
  int input{-1};
  int output{-1};
  int error{-1};
};

[[nodiscard]] expected<BoundarySeed, ProtocolError> make_boundary_seed();
[[nodiscard]] std::string boundary_name(const BoundarySeed& seed,
                                        std::uint64_t sequence);
[[nodiscard]] std::string boundary_reply(std::string_view name);
[[nodiscard]] bool is_boundary(const ControlBlock& block, std::string_view expected);
void close_fd(int& descriptor) noexcept;
[[nodiscard]] ProtocolError system_error(std::string_view operation, int error_number);
[[nodiscard]] ProtocolError not_started_error(std::string message);
[[nodiscard]] expected<std::array<int, 2>, ProtocolError> make_pipe();
[[nodiscard]] expected<void, ProtocolError> make_nonblocking(int descriptor);
[[nodiscard]] bool contains_nul(std::string_view value);
[[nodiscard]] std::string encode_token(std::string_view value);
[[nodiscard]] expected<std::string, ProtocolError>
render_request(ControlRequest&& request);
[[nodiscard]] std::vector<std::string> sanitized_environment();
[[nodiscard]] std::vector<char*> writable_pointers(std::vector<std::string>& values);
[[nodiscard]] expected<SpawnedClient, ProtocolError>
spawn_client(const ConnectionOptions& options);
[[nodiscard]] std::optional<std::uint64_t> guard_flags(const ControlBlock& block);
[[nodiscard]] std::string notification_text(const Notification& notification);
void drain_pending_sigpipe(const sigset_t& blocked);
[[nodiscard]] expected<ssize_t, ProtocolError>
write_without_sigpipe(int descriptor, const void* data, std::size_t size);

} // namespace detail::connection_spawn
LIBTMUX_NAMESPACE_END
