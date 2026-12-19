#include "connection_spawn.hpp"

#include "libtmux/expected.hpp"
#include "notification_stream.hpp"
#include "spawn_descriptors.hpp"
#include "spawn_signals.hpp"
#include "support_capabilities.hpp"
#include "support_commands.hpp"
#include "support_versions.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <exception>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

LIBTMUX_NAMESPACE_BEGIN

namespace detail::connection_spawn {

expected<BoundarySeed, ProtocolError> make_boundary_seed() {
  try {
    std::random_device source;
    std::uniform_int_distribution<unsigned int> byte{0U, 0xffU};
    BoundarySeed seed{};
    for (auto& value : seed) {
      value = static_cast<unsigned char>(byte(source));
    }

    static std::atomic<std::uint64_t> connection_sequence{0U};
    const auto local =
        static_cast<std::uint64_t>(Clock::now().time_since_epoch().count()) ^
        static_cast<std::uint64_t>(::getpid()) ^
        connection_sequence.fetch_add(1U, std::memory_order_relaxed);
    for (std::size_t index = 0; index < sizeof(local); ++index) {
      seed[index] ^= static_cast<unsigned char>(local >> (index * 8U));
    }
    return seed;
  } catch (const std::exception& exception) {
    return unexpected(
        ProtocolError{std::string{"request boundary entropy: "} + exception.what()});
  } catch (...) {
    return unexpected(ProtocolError{"request boundary entropy failed"});
  }
}

namespace {

void append_hex64(std::string& output, std::uint64_t value) {
  constexpr std::string_view alphabet = "0123456789abcdef";
  for (std::size_t remaining = 16U; remaining != 0U; --remaining) {
    const auto shift = (remaining - 1U) * 4U;
    output.push_back(alphabet[(value >> shift) & 0x0fU]);
  }
}

} // namespace

std::string boundary_name(const BoundarySeed& seed, std::uint64_t sequence) {
  std::string name{"__libtmux_request_"};
  name.reserve(name.size() + seed.size() * 2U + 1U + 16U);
  constexpr std::string_view alphabet = "0123456789abcdef";
  for (const auto value : seed) {
    name.push_back(alphabet[value >> 4U]);
    name.push_back(alphabet[value & 0x0fU]);
  }
  name.push_back('_');
  append_hex64(name, sequence);
  return name;
}

std::string boundary_reply(std::string_view name) {
  return "parse error: unknown command: " + std::string{name} + "\n";
}

bool is_boundary(const ControlBlock& block, std::string_view expected) {
  if (block.terminal != ControlTerminal::error || block.body_truncated ||
      block.body.size() != expected.size()) {
    return false;
  }
  for (std::size_t index = 0; index < expected.size(); ++index) {
    if (std::to_integer<unsigned char>(block.body[index]) !=
        static_cast<unsigned char>(expected[index])) {
      return false;
    }
  }
  return true;
}

void close_fd(int& descriptor) noexcept {
  if (descriptor >= 0) {
    static_cast<void>(::close(descriptor));
    descriptor = -1;
  }
}

ProtocolError system_error(std::string_view operation, int error_number) {
  return ProtocolError{std::string{operation} + ": " + std::strerror(error_number)};
}

ProtocolError not_started_error(std::string message) {
  return ProtocolError{.message = std::move(message),
                       .delivery = DeliveryStatus::not_started};
}

expected<std::array<int, 2>, ProtocolError> make_pipe() {
  std::array<int, 2> descriptors{-1, -1};
#if defined(__linux__) && !defined(LIBTMUX_FORCE_PORTABLE_SYSCALLS)
  if (::pipe2(descriptors.data(), O_CLOEXEC) != 0) {
    return unexpected(system_error("pipe2", errno));
  }
#else
  if (::pipe(descriptors.data()) != 0) {
    return unexpected(system_error("pipe", errno));
  }
  for (const auto descriptor : descriptors) {
    const auto flags = ::fcntl(descriptor, F_GETFD);
    if (flags < 0 || ::fcntl(descriptor, F_SETFD, flags | FD_CLOEXEC) != 0) {
      const auto saved_errno = errno;
      auto read_descriptor = descriptors[0];
      auto write_descriptor = descriptors[1];
      close_fd(read_descriptor);
      close_fd(write_descriptor);
      return unexpected(system_error("fcntl(FD_CLOEXEC)", saved_errno));
    }
  }
#endif
  return descriptors;
}

expected<void, ProtocolError> make_nonblocking(int descriptor) {
  const auto flags = ::fcntl(descriptor, F_GETFL);
  if (flags < 0 || ::fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) != 0) {
    return unexpected(system_error("fcntl(O_NONBLOCK)", errno));
  }
  return {};
}

bool contains_nul(std::string_view value) {
  return value.find('\0') != std::string_view::npos;
}

std::string encode_token(std::string_view value) {
  if (value.empty()) {
    return "''";
  }
  std::string encoded;
  encoded.reserve(value.size() * 4U);
  for (const auto character : value) {
    const auto byte = static_cast<unsigned char>(character);
    encoded.push_back('\\');
    encoded.push_back(static_cast<char>('0' + ((byte >> 6U) & 0x07U)));
    encoded.push_back(static_cast<char>('0' + ((byte >> 3U) & 0x07U)));
    encoded.push_back(static_cast<char>('0' + (byte & 0x07U)));
  }
  return encoded;
}

expected<std::string, ProtocolError> render_request(ControlRequest&& request) {
  if (request.group.empty()) {
    return unexpected(not_started_error("control request group is empty"));
  }
  std::string line;
  for (std::size_t operation_index = 0; operation_index < request.group.size();
       ++operation_index) {
    const auto& operation = request.group[operation_index];
    if (operation.argv.empty()) {
      return unexpected(not_started_error("control request operation has no command"));
    }
    if (operation_index != 0U) {
      line.append(" ; ");
    }
    for (std::size_t argument_index = 0; argument_index < operation.argv.size();
         ++argument_index) {
      const auto& argument = operation.argv[argument_index];
      if (contains_nul(argument)) {
        return unexpected(not_started_error("control request argument contains NUL"));
      }
      if (argument_index != 0U) {
        line.push_back(' ');
      }
      line.append(encode_token(argument));
    }
  }
  line.push_back('\n');
  return line;
}

std::vector<std::string> sanitized_environment() {
  std::vector<std::string> values;
  for (auto** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
    const std::string_view value{*entry};
    if (value.starts_with("TMUX=") || value.starts_with("TMUX_PANE=")) {
      continue;
    }
    values.emplace_back(value);
  }
  return values;
}

std::vector<char*> writable_pointers(std::vector<std::string>& values) {
  std::vector<char*> pointers;
  pointers.reserve(values.size() + 1U);
  for (auto& value : values) {
    pointers.push_back(value.data());
  }
  pointers.push_back(nullptr);
  return pointers;
}

expected<SpawnedClient, ProtocolError> spawn_client(const ConnectionOptions& options) {
  auto input_pipe = make_pipe();
  if (!input_pipe) {
    return unexpected(input_pipe.error());
  }
  auto output_pipe = make_pipe();
  if (!output_pipe) {
    close_fd((*input_pipe)[0]);
    close_fd((*input_pipe)[1]);
    return unexpected(output_pipe.error());
  }
  auto error_pipe = make_pipe();
  if (!error_pipe) {
    close_fd((*input_pipe)[0]);
    close_fd((*input_pipe)[1]);
    close_fd((*output_pipe)[0]);
    close_fd((*output_pipe)[1]);
    return unexpected(error_pipe.error());
  }

  const auto close_all = [&] {
    close_fd((*input_pipe)[0]);
    close_fd((*input_pipe)[1]);
    close_fd((*output_pipe)[0]);
    close_fd((*output_pipe)[1]);
    close_fd((*error_pipe)[0]);
    close_fd((*error_pipe)[1]);
  };

  posix_spawn_file_actions_t actions;
  auto result = ::posix_spawn_file_actions_init(&actions);
  if (result != 0) {
    close_all();
    return unexpected(system_error("posix_spawn_file_actions_init", result));
  }
  const auto fail_actions =
      [&](std::string_view operation,
          int error_number) -> expected<SpawnedClient, ProtocolError> {
    static_cast<void>(::posix_spawn_file_actions_destroy(&actions));
    close_all();
    return unexpected(system_error(operation, error_number));
  };
  result = ::posix_spawn_file_actions_adddup2(&actions, (*input_pipe)[0], STDIN_FILENO);
  if (result != 0) {
    return fail_actions("posix_spawn_file_actions_adddup2(stdin)", result);
  }
  result =
      ::posix_spawn_file_actions_adddup2(&actions, (*output_pipe)[1], STDOUT_FILENO);
  if (result != 0) {
    return fail_actions("posix_spawn_file_actions_adddup2(stdout)", result);
  }
  result =
      ::posix_spawn_file_actions_adddup2(&actions, (*error_pipe)[1], STDERR_FILENO);
  if (result != 0) {
    return fail_actions("posix_spawn_file_actions_adddup2(stderr)", result);
  }
  posix_spawnattr_t attributes;
  result = ::posix_spawnattr_init(&attributes);
  if (result != 0) {
    return fail_actions("posix_spawnattr_init", result);
  }
  const auto fail_attributes =
      [&](std::string_view operation,
          int error_number) -> expected<SpawnedClient, ProtocolError> {
    static_cast<void>(::posix_spawnattr_destroy(&attributes));
    return fail_actions(operation, error_number);
  };
  result = detail::apply_clean_signal_attributes(attributes, POSIX_SPAWN_SETPGROUP);
  if (result != 0) {
    return fail_attributes("posix_spawnattr signal setup", result);
  }
  result = ::posix_spawnattr_setpgroup(&attributes, 0);
  if (result != 0) {
    return fail_attributes("posix_spawnattr_setpgroup", result);
  }
  const auto descriptor_policy =
      detail::apply_spawn_descriptor_policy(actions, attributes, false);
  if (!descriptor_policy) {
    return fail_attributes("posix spawn descriptor policy", descriptor_policy.error());
  }

  // tmux takes these as one comma-separated list. `no-output` and
  // `pause-after` are opposites in effect and both may be absent, so the list
  // is built rather than spelled.
  std::vector<std::string> client_flags;
  if (!options.pane_output) {
    client_flags.emplace_back("no-output");
  } else if (options.pause_after.has_value()) {
    client_flags.push_back("pause-after=" +
                           std::to_string(options.pause_after->count()));
  }
  std::string flags;
  for (const std::string& flag : client_flags) {
    if (!flags.empty()) {
      flags += ',';
    }
    flags += flag;
  }

  std::vector<std::string> arguments{options.tmux_binary.value_or("tmux").string(),
                                     "-N",
                                     "-u",
                                     "-S",
                                     options.socket_path.string(),
                                     "-C",
                                     "attach-session"};
  if (!flags.empty()) {
    arguments.insert(arguments.end(), {"-f", flags});
  }
  arguments.insert(arguments.end(), {"-t", "=" + options.session_name});
  auto argument_pointers = writable_pointers(arguments);
  auto environment = sanitized_environment();
  auto environment_pointers = writable_pointers(environment);
  pid_t pid = -1;
  result = ::posix_spawnp(&pid, arguments.front().c_str(), &actions, &attributes,
                          argument_pointers.data(), environment_pointers.data());
  const auto destroy_attributes = ::posix_spawnattr_destroy(&attributes);
  const auto destroy_actions = ::posix_spawn_file_actions_destroy(&actions);
  if (result != 0) {
    close_all();
    return unexpected(system_error("posix_spawnp", result));
  }
  if (destroy_attributes != 0 || destroy_actions != 0) {
    static_cast<void>(::kill(-pid, SIGKILL));
    static_cast<void>(::waitpid(pid, nullptr, 0));
    close_all();
    return unexpected(ProtocolError{"posix_spawn cleanup failed"});
  }

  close_fd((*input_pipe)[0]);
  close_fd((*output_pipe)[1]);
  close_fd((*error_pipe)[1]);
  for (const auto descriptor :
       {(*input_pipe)[1], (*output_pipe)[0], (*error_pipe)[0]}) {
    auto nonblocking = make_nonblocking(descriptor);
    if (!nonblocking) {
      static_cast<void>(::kill(-pid, SIGKILL));
      static_cast<void>(::waitpid(pid, nullptr, 0));
      close_fd((*input_pipe)[1]);
      close_fd((*output_pipe)[0]);
      close_fd((*error_pipe)[0]);
      return unexpected(nonblocking.error());
    }
  }
  return SpawnedClient{.pid = pid,
                       .input = (*input_pipe)[1],
                       .output = (*output_pipe)[0],
                       .error = (*error_pipe)[0]};
}

std::optional<std::uint64_t> guard_flags(const ControlBlock& block) {
  const auto raw = std::span<const std::byte>{block.begin_metadata};
  const std::string_view metadata{reinterpret_cast<const char*>(raw.data()),
                                  raw.size()};
  const auto last_space = metadata.rfind(' ');
  if (last_space == std::string_view::npos || last_space + 1U == metadata.size()) {
    return std::nullopt;
  }
  std::uint64_t flags = 0;
  const auto field = metadata.substr(last_space + 1U);
  const auto converted =
      std::from_chars(field.data(), field.data() + field.size(), flags);
  if (converted.ec != std::errc{} || converted.ptr != field.data() + field.size()) {
    return std::nullopt;
  }
  return flags;
}

std::string notification_text(const Notification& notification) {
  const auto raw = std::span<const std::byte>{notification.body};
  return {reinterpret_cast<const char*>(raw.data()), raw.size()};
}

// Take the SIGPIPE this thread just generated off the pending queue, so that
// unblocking the mask does not deliver it to a process that never asked for it.
//
// The caller has established the exact situation this is safe in: `write`
// answered EPIPE, and SIGPIPE was not pending beforehand. A SIGPIPE raised by
// `write` is directed at the calling thread, so it is queued for this thread
// and no other thread can consume it first.
void drain_pending_sigpipe(const sigset_t& blocked) {
#if defined(__linux__) && !defined(LIBTMUX_FORCE_PORTABLE_SYSCALLS)
  const timespec no_wait{.tv_sec = 0, .tv_nsec = 0};
  for (;;) {
    const auto signal = ::sigtimedwait(&blocked, nullptr, &no_wait);
    if (signal == SIGPIPE || (signal < 0 && errno == EAGAIN)) {
      return;
    }
    if (signal < 0 && errno == EINTR) {
      continue;
    }
    return;
  }
#else
  // macOS has no `sigtimedwait`, and the nearest call — `sigwait` — blocks
  // forever when nothing is queued. The caller's reasoning says something is,
  // but "should be queued" is not a safe basis for an unbounded wait on the
  // writer thread: a platform that answers EPIPE without raising SIGPIPE would
  // hang the connection rather than report anything.
  //
  // So ask first and only then take it. `sigpending` is cheap, and after it
  // says SIGPIPE is there, `sigwait` returns without waiting.
  for (;;) {
    sigset_t queued{};
    if (sigpending(&queued) != 0 || sigismember(&queued, SIGPIPE) != 1) {
      return;
    }
    int signal = 0;
    // POSIX has `sigwait` return the error number; macOS returns -1 and sets
    // errno. Zero means it took one either way, and both spellings of EINTR
    // are worth retrying.
    const auto result = ::sigwait(&blocked, &signal);
    if (result == 0) {
      return;
    }
    if (result != EINTR && errno != EINTR) {
      return;
    }
  }
#endif
}

expected<ssize_t, ProtocolError> write_without_sigpipe(int descriptor, const void* data,
                                                       std::size_t size) {
  sigset_t blocked{};
  sigset_t previous{};
  sigset_t pending{};
  // Unqualified: these four are functions on Linux but macros on macOS, and a
  // macro will not take a `::`.
  if (sigemptyset(&blocked) != 0 || sigaddset(&blocked, SIGPIPE) != 0) {
    return unexpected(system_error("prepare SIGPIPE mask", errno));
  }
  const auto mask_result = ::pthread_sigmask(SIG_BLOCK, &blocked, &previous);
  if (mask_result != 0) {
    return unexpected(system_error("pthread_sigmask(SIG_BLOCK)", mask_result));
  }
  if (sigpending(&pending) != 0) {
    const auto saved_errno = errno;
    static_cast<void>(::pthread_sigmask(SIG_SETMASK, &previous, nullptr));
    return unexpected(system_error("sigpending", saved_errno));
  }
  const auto already_pending = sigismember(&pending, SIGPIPE) == 1;

  const auto count = ::write(descriptor, data, size);
  const auto write_errno = errno;
  if (count < 0 && write_errno == EPIPE && !already_pending) {
    drain_pending_sigpipe(blocked);
  }
  const auto restore_result = ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
  if (restore_result != 0) {
    return unexpected(system_error("pthread_sigmask(SIG_SETMASK)", restore_result));
  }
  errno = write_errno;
  return count;
}

} // namespace detail::connection_spawn
LIBTMUX_NAMESPACE_END
