#include "libtmux/control.hpp"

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

using detail::connection_spawn::boundary_name;
using detail::connection_spawn::boundary_reply;
using detail::connection_spawn::BoundarySeed;
using detail::connection_spawn::Clock;
using detail::connection_spawn::close_fd;
using detail::connection_spawn::contains_nul;
using detail::connection_spawn::encode_token;
using detail::connection_spawn::guard_flags;
using detail::connection_spawn::is_boundary;
using detail::connection_spawn::kChildWaitOptions;
using detail::connection_spawn::kMinimumBoundaryBytes;
using detail::connection_spawn::make_boundary_seed;
using detail::connection_spawn::make_nonblocking;
using detail::connection_spawn::make_pipe;
using detail::connection_spawn::not_started_error;
using detail::connection_spawn::notification_text;
using detail::connection_spawn::render_request;
using detail::connection_spawn::spawn_client;
using detail::connection_spawn::SpawnedClient;
using detail::connection_spawn::system_error;
using detail::connection_spawn::write_without_sigpipe;

struct Connection::State {
  struct PendingRequest {
    explicit PendingRequest(std::string expected_boundary)
        : boundary(std::move(expected_boundary)) {}

    ControlRequestResult result;
    std::string boundary;
    std::atomic<DeliveryStatus> delivery{DeliveryStatus::not_started};
    bool complete{false};
  };

  // `parser` reads `options`, which is why it is spelled out here rather than
  // left to a default member initialiser: this order is the one the compiler
  // checks, and a reordered declaration is a warning instead of a decoder that
  // quietly took the defaults.
  State(ConnectionOptions requested_options, SpawnedClient client,
        BoundarySeed requested_boundary_seed)
      : options(std::move(requested_options)), pid(client.pid), input(client.input),
        output(client.output), error(client.error),
        parser(options.retained_reply_bytes, options.line_bytes),
        notifications(std::make_shared<detail::NotificationStream>()),
        legacy_notifications(notifications->subscribe(true)),
        boundary_seed(requested_boundary_seed) {}

  ~State() noexcept {
    // Kill first. Closing the input needs the writer's mutex, and a writer
    // blocked against a child that is not draining holds it for as long as its
    // own deadline allows — so waiting for the mutex before killing made the
    // teardown wait on the very thing the kill unsticks.
    const auto waiter_started = waiter.joinable();
    {
      std::lock_guard lock{mutex};
      signal_child_locked(SIGKILL);
    }
    {
      std::lock_guard write_lock{write_mutex};
      close_fd(input);
    }
    if (reader.joinable()) {
      reader.join();
    } else {
      close_fd(output);
      close_fd(error);
    }
    if (waiter.joinable()) {
      waiter.join();
    }
    notifications->close();
    if (!waiter_started) {
      int status = 0;
      pid_t waited = -1;
      do {
        waited = ::waitpid(pid, &status, 0);
      } while (waited < 0 && errno == EINTR);
      std::lock_guard lock{mutex};
      child_exited = waited == pid || (waited < 0 && errno == ECHILD);
      reaped = child_exited;
      if (waited == pid) {
        wait_status = status;
      }
    }
  }

  State(const State&) = delete;
  State& operator=(const State&) = delete;

  void signal_child_locked(int signal_number) const noexcept {
    // Gated on `reaped` alone. Until the child is reaped its pid cannot be
    // reused, so signalling is safe; after it is reaped the number could name
    // somebody else, so it is not. `child_exited` used to gate this too, which
    // meant a wrong belief that the child had exited disabled the signal that
    // would have made it true — and signalling a process that really has
    // exited is a harmless no-op, so there was nothing to buy.
    if (pid > 0 && !reaped) {
      static_cast<void>(::kill(-pid, signal_number));
    }
  }

  void fail_locked(ProtocolError failure) {
    if (!fatal_error) {
      fatal_error = std::move(failure);
    }
    for (auto& pending_request : pending) {
      if (!pending_request->result.connection_error) {
        ProtocolError request_error = fatal_error.value();
        request_error.delivery = pending_request->delivery.load();
        pending_request->result.connection_error = std::move(request_error);
      }
      pending_request->complete = true;
    }
    pending.clear();
    notifications->close();
    condition.notify_all();
  }

  void accept_event(Event event) {
    std::lock_guard lock{mutex};
    if (auto* notification = std::get_if<Notification>(&event)) {
      const auto text = notification_text(*notification);
      if (text == "%exit" || text.starts_with("%exit ")) {
        saw_exit = true;
      }
      notifications->push(std::move(*notification));
      return;
    }

    auto block = std::move(std::get<ControlBlock>(event));
    const auto flags = guard_flags(block);
    if (!flags) {
      fail_locked(ProtocolError{"control block has invalid guard flags"});
      return;
    }
    if (!startup_seen) {
      startup_seen = true;
      if (*flags != 0U || block.terminal != ControlTerminal::end) {
        fail_locked(ProtocolError{"control client attach failed"});
        return;
      }
      ready = true;
      condition.notify_all();
      return;
    }
    if (*flags == 0U) {
      return;
    }
    if (*flags != 1U) {
      fail_locked(ProtocolError{"control block has unsupported guard flags"});
      return;
    }
    if (pending.empty()) {
      if (!closing && !fatal_error) {
        fail_locked(ProtocolError{"control block has no pending request"});
      }
      return;
    }

    auto pending_request = pending.front();
    if (is_boundary(block, pending_request->boundary)) {
      pending_request->delivery.store(DeliveryStatus::replied);
      pending_request->complete = true;
      pending.pop_front();
      condition.notify_all();
      return;
    }
    pending_request->delivery.store(DeliveryStatus::replied);
    pending_request->result.blocks.push_back(std::move(block));
  }

  void read_output() {
    std::array<std::byte, 4096> buffer{};
    for (;;) {
      const auto count = ::read(output, buffer.data(), buffer.size());
      if (count > 0) {
        auto parsed = parser.feed(
            std::span<const std::byte>{buffer.data(), static_cast<std::size_t>(count)});
        if (!parsed) {
          std::lock_guard lock{mutex};
          fail_locked(parsed.error());
          return;
        }
        for (auto& event : *parsed) {
          accept_event(std::move(event));
        }
        continue;
      }
      if (count == 0) {
        close_fd(output);
        return;
      }
      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return;
      }
      const auto saved_errno = errno;
      close_fd(output);
      std::lock_guard lock{mutex};
      fail_locked(system_error("read(control stdout)", saved_errno));
      return;
    }
  }

  void read_error() {
    std::array<char, 4096> buffer{};
    for (;;) {
      const auto count = ::read(error, buffer.data(), buffer.size());
      if (count > 0) {
        constexpr std::size_t maximum = 64U * 1024U;
        const auto available = maximum - std::min(maximum, stderr_tail.size());
        const auto captured = std::min(available, static_cast<std::size_t>(count));
        stderr_tail.append(buffer.data(), captured);
        continue;
      }
      if (count == 0) {
        close_fd(error);
        return;
      }
      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return;
      }
      const auto saved_errno = errno;
      close_fd(error);
      std::lock_guard lock{mutex};
      fail_locked(system_error("read(control stderr)", saved_errno));
      return;
    }
  }

  // True only for the ways a process can be over. `waitid` reports stops and
  // continues with the same success code as an exit, distinguished by nothing
  // but this field.
  [[nodiscard]] static bool is_exit(int signal_code) noexcept {
    return signal_code == CLD_EXITED || signal_code == CLD_KILLED ||
           signal_code == CLD_DUMPED;
  }

  void waiter_main() noexcept {
    siginfo_t child{};
    int observed = -1;
    for (;;) {
      child = siginfo_t{};
      observed = ::waitid(P_PID, static_cast<id_t>(pid), &child, kChildWaitOptions);
      if (observed < 0) {
        if (errno == EINTR) {
          continue;
        }
        break;
      }
      // A successful return is not an exit. `si_pid` is zero when there was
      // nothing to report, and `si_code` says whether what happened was an exit
      // or merely a stop — which a platform may report even though this call
      // asked only for exits. Taking either for an exit is what deadlocked
      // shutdown: the flag it sets suppresses the very signals that would make
      // the child exit, so a stopped child could never be killed, this thread
      // never returned, and joining it hung for good.
      if (child.si_pid != 0 && is_exit(child.si_code)) {
        break;
      }
      // `WNOWAIT` leaves what was reported pending, so asking again returns the
      // same answer immediately. Wait a little rather than spin on a platform
      // that keeps offering a stop.
      std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    if (observed < 0) {
      const auto saved_errno = errno;
      std::lock_guard lock{mutex};
      if (saved_errno == ECHILD) {
        child_exited = true;
        reaped = true;
      } else {
        fail_locked(system_error("waitid(control client)", saved_errno));
      }
      condition.notify_all();
      return;
    }
    {
      std::lock_guard lock{mutex};
      child_exited = true;
      condition.notify_all();
    }

    int status = 0;
    pid_t waited = -1;
    do {
      waited = ::waitpid(pid, &status, 0);
    } while (waited < 0 && errno == EINTR);
    const auto saved_errno = errno;
    {
      std::lock_guard lock{mutex};
      if (waited == pid || (waited < 0 && saved_errno == ECHILD)) {
        reaped = true;
        if (waited == pid) {
          wait_status = status;
        }
      } else {
        fail_locked(system_error("waitpid(control client)", saved_errno));
      }
      condition.notify_all();
    }
  }

  void reader_main() noexcept {
    try {
      while (output >= 0 || error >= 0) {
        std::array<pollfd, 2> descriptors{{
            {.fd = output, .events = POLLIN, .revents = 0},
            {.fd = error, .events = POLLIN, .revents = 0},
        }};
        const auto result = ::poll(descriptors.data(), descriptors.size(), 50);
        if (result < 0) {
          if (errno == EINTR) {
            continue;
          }
          std::lock_guard lock{mutex};
          fail_locked(system_error("poll(control client)", errno));
          break;
        }
        if (output >= 0 &&
            (descriptors[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
          read_output();
        }
        if (error >= 0 &&
            (descriptors[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
          read_error();
        }
        {
          std::lock_guard lock{mutex};
          if (fatal_error) {
            break;
          }
        }
      }

      const auto finished = parser.finish();
      if (!finished) {
        std::lock_guard lock{mutex};
        fail_locked(finished.error());
      }
    } catch (const std::exception& exception) {
      std::lock_guard lock{mutex};
      fail_locked(
          ProtocolError{std::string{"control reader exception: "} + exception.what()});
    } catch (...) {
      std::lock_guard lock{mutex};
      fail_locked(ProtocolError{"control reader exception"});
    }

    bool terminate_client = false;
    {
      std::lock_guard lock{mutex};
      if (!saw_exit && !fatal_error) {
        fail_locked(ProtocolError{"control client exited without %exit"});
      }
      if (!pending.empty()) {
        fail_locked(ProtocolError{"control client exited with pending requests"});
      }
      terminate_client = fatal_error.has_value();
      if (terminate_client) {
        closing = true;
      }
    }
    if (terminate_client) {
      {
        std::lock_guard write_lock{write_mutex};
        close_fd(input);
      }
      {
        std::lock_guard lock{mutex};
        signal_child_locked(SIGTERM);
      }
    }
    close_fd(output);
    close_fd(error);
    {
      std::lock_guard lock{mutex};
      reader_done = true;
      condition.notify_all();
    }
    notifications->close();
  }

  expected<void, ProtocolError>
  write_bytes(std::string_view bytes_to_write, Clock::time_point deadline,
              bool permit_closing = false,
              std::atomic<DeliveryStatus>* delivery = nullptr) {
    std::size_t written = 0U;
    const auto failed = [&](ProtocolError error) -> expected<void, ProtocolError> {
      error.delivery =
          written == 0U ? DeliveryStatus::not_started : DeliveryStatus::indeterminate;
      return unexpected(std::move(error));
    };
    const auto advance_delivery = [&](DeliveryStatus next) {
      if (delivery == nullptr) {
        return;
      }
      DeliveryStatus current = delivery->load();
      while (current != DeliveryStatus::replied &&
             !delivery->compare_exchange_weak(current, next)) {
      }
    };
    while (written < bytes_to_write.size()) {
      if (!permit_closing) {
        std::lock_guard lock{mutex};
        if (closing || fatal_error) {
          return failed(ProtocolError{"control write cancelled by connection closure"});
        }
      }
      const auto now = Clock::now();
      if (now >= deadline) {
        return failed(ProtocolError{"control write deadline expired"});
      }
      const auto remaining =
          std::chrono::ceil<std::chrono::milliseconds>(deadline - now);
      const auto timeout =
          std::min<std::chrono::milliseconds>(remaining, std::chrono::milliseconds{50});
      pollfd descriptor{.fd = input, .events = POLLOUT, .revents = 0};
      const auto polled = ::poll(&descriptor, 1, static_cast<int>(timeout.count()));
      if (polled < 0) {
        if (errno == EINTR) {
          continue;
        }
        return failed(system_error("poll(control input)", errno));
      }
      if (polled == 0) {
        continue;
      }
      if ((descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
        return failed(ProtocolError{"control input pipe closed"});
      }
      auto safe_write = write_without_sigpipe(input, bytes_to_write.data() + written,
                                              bytes_to_write.size() - written);
      if (!safe_write) {
        return failed(safe_write.error());
      }
      const auto count = *safe_write;
      if (count > 0) {
        written += static_cast<std::size_t>(count);
        if (!permit_closing) {
          partial_command_frame = written != bytes_to_write.size();
          advance_delivery(partial_command_frame ? DeliveryStatus::indeterminate
                                                 : DeliveryStatus::written);
        }
        continue;
      }
      if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
        continue;
      }
      return failed(system_error("write(control input)", errno));
    }
    return {};
  }

  ConnectionOptions options;
  /// The release of the daemon this client attached to, which the literal
  /// command gates are read against.
  Version daemon_version{};
  pid_t pid{-1};
  int input{-1};
  int output{-1};
  int error{-1};
  Parser parser;
  std::thread reader;
  std::thread waiter;
  std::mutex mutex;
  std::timed_mutex write_mutex;
  std::timed_mutex lifecycle_mutex;
  std::condition_variable condition;
  std::deque<std::shared_ptr<PendingRequest>> pending;
  std::shared_ptr<detail::NotificationStream> notifications;
  std::shared_ptr<detail::NotificationCursor> legacy_notifications;
  std::optional<ProtocolError> fatal_error;
  std::string stderr_tail;
  BoundarySeed boundary_seed{};
  std::uint64_t next_boundary{0U};
  std::optional<int> wait_status;
  bool startup_seen{false};
  bool ready{false};
  bool closing{false};
  bool saw_exit{false};
  bool reader_done{false};
  bool child_exited{false};
  bool reaped{false};
  bool shutdown_complete{false};
  bool partial_command_frame{false};
  std::optional<ProtocolError> shutdown_error;
};

Connection::Connection(std::unique_ptr<State> state) noexcept
    : state_(std::move(state)) {}

Connection::~Connection() noexcept {
  if (!state_) {
    return;
  }
  try {
    static_cast<void>(shutdown(Clock::now() + state_->options.shutdown_timeout));
  } catch (...) {
  }
}

Connection::Connection(Connection&&) noexcept = default;

Connection& Connection::operator=(Connection&& other) noexcept {
  if (this == &other) {
    return *this;
  }
  state_.reset();
  state_ = std::move(other.state_);
  return *this;
}

expected<Connection, ProtocolError> Connection::connect(ConnectionOptions options) {
  if (options.tmux_binary.has_value() && options.tmux_binary->empty()) {
    return unexpected(not_started_error("tmux binary path is empty"));
  }
  if (!options.tmux_binary.has_value()) {
    options.tmux_binary = "tmux";
  }
  if (options.socket_path.empty()) {
    return unexpected(not_started_error("tmux socket path is empty"));
  }
  if (options.session_name.empty()) {
    return unexpected(not_started_error("tmux session name is empty"));
  }
  if (contains_nul(options.tmux_binary->native()) ||
      contains_nul(options.socket_path.native()) ||
      contains_nul(options.session_name)) {
    return unexpected(not_started_error("connection option contains NUL"));
  }
  if (options.startup_timeout <= std::chrono::milliseconds::zero() ||
      options.shutdown_timeout <= std::chrono::milliseconds::zero()) {
    return unexpected(not_started_error("connection timeouts must be positive"));
  }
  if ((options.retained_reply_bytes != 0U &&
       options.retained_reply_bytes < kMinimumBoundaryBytes) ||
      (options.line_bytes != 0U && options.line_bytes < kMinimumBoundaryBytes)) {
    return unexpected(
        not_started_error("connection reply and line bounds must be zero or at least " +
                          std::to_string(kMinimumBoundaryBytes) +
                          " bytes so private request boundaries remain readable"));
  }

  // The daemon is asked before a client attaches to it. An attach is a
  // dispatch like any other, and an older daemon is refused without one.
  const auto endpoint = support::versions::query_endpoint(
      *options.tmux_binary, {"-S", options.socket_path.string()},
      options.startup_timeout);
  if (!endpoint.has_value()) {
    return unexpected(not_started_error(endpoint.error().diagnostic));
  }
  if (auto supported = support::versions::require_supported(*endpoint);
      !supported.has_value()) {
    return unexpected(not_started_error(supported.error().diagnostic));
  }
  // Control mode crashes servers before 3.7 when a client attaches and
  // detaches early, and a fallback after the attach cannot undo that, so the
  // release decides here, before any client exists. A daemon that is absent
  // has nothing to crash and is left to the attach to report.
  const auto& control = support::capabilities::capability(
      support::capabilities::CapabilityId::control_mode);
  if (endpoint->live &&
      !support::capabilities::meets(support::capabilities::CapabilityId::control_mode,
                                    endpoint->version)) {
    return unexpected(not_started_error(
        "library-managed control mode needs tmux " + std::string{control.since.text} +
        " or newer; the daemon reports " + endpoint->token));
  }
  const std::string fence_marker = support::versions::version_marker();

  auto seed = make_boundary_seed();
  if (!seed) {
    ProtocolError failure = seed.error();
    failure.delivery = DeliveryStatus::not_started;
    return unexpected(std::move(failure));
  }

  auto spawned = spawn_client(options);
  if (!spawned) {
    ProtocolError failure = spawned.error();
    failure.delivery = DeliveryStatus::not_started;
    return unexpected(std::move(failure));
  }
  auto state = std::make_unique<State>(std::move(options), *spawned, std::move(*seed));
  state->daemon_version = endpoint->version;
  try {
    state->waiter =
        std::thread{[raw_state = state.get()] { raw_state->waiter_main(); }};
    state->reader =
        std::thread{[raw_state = state.get()] { raw_state->reader_main(); }};
  } catch (const std::exception& exception) {
    return unexpected(not_started_error(std::string{"control worker start failed: "} +
                                        exception.what()));
  }

  const auto startup_deadline = Clock::now() + state->options.startup_timeout;
  std::optional<ProtocolError> failure;
  bool ready = false;
  {
    std::unique_lock lock{state->mutex};
    static_cast<void>(state->condition.wait_until(lock, startup_deadline, [&] {
      return state->ready || state->fatal_error || state->reader_done;
    }));
    ready = state->ready;
    if (!ready) {
      const auto fatal_error = state->fatal_error;
      if (fatal_error) {
        failure = fatal_error.value();
      } else {
        failure = not_started_error("control client startup deadline expired");
      }
      failure->delivery = DeliveryStatus::not_started;
    }
  }

  if (ready) {
    Connection connection{std::move(state)};
    if (endpoint->live) {
      // The probe and the attach are two connections, so a daemon replaced
      // between them is caught by the first command this one sends.
      ControlRequest fence;
      std::vector<std::string> command{"if-shell", "-F",
                                       "#{==:#{version}," + endpoint->token + "}", "",
                                       fence_marker};
      fence.group.push_back(ControlCommand{std::move(command)});
      const auto fence_result = connection.execute(
          std::move(fence), Clock::now() + connection.state_->options.startup_timeout);
      const bool fence_refused =
          !fence_result.blocks.empty() &&
          fence_result.blocks.front().terminal == ControlTerminal::error;
      if (fence_result.connection_error.has_value() || fence_refused) {
        ProtocolError fence_failure = fence_result.connection_error.value_or(
            ProtocolError{.message = support::versions::replaced_daemon().diagnostic,
                          .delivery = DeliveryStatus::replied});
        static_cast<void>(connection.shutdown(
            Clock::now() + connection.state_->options.shutdown_timeout));
        return unexpected(std::move(fence_failure));
      }
    }
    // JSON layouts, not the classic form that renumbers a pane by index
    // whenever another pane in the window disappears. tmux 3.7c and earlier
    // silently ignore an unrecognised client flag; 3.8+ starts sending JSON
    // for `window_layout` and `%layout-change` from this point on. Verified
    // against raw tmux on 3.3a, 3.7c and next-3.9.
    ControlRequest layout_request;
    layout_request.group.push_back(
        ControlCommand{{"refresh-client", "-f", "new-layouts"}});
    const auto layout_deadline =
        Clock::now() + connection.state_->options.startup_timeout;
    const auto layout_result =
        connection.execute(std::move(layout_request), layout_deadline);
    const bool layout_refused =
        !layout_result.blocks.empty() &&
        layout_result.blocks.front().terminal == ControlTerminal::error;
    if (layout_result.connection_error.has_value() || layout_refused) {
      ProtocolError layout_failure = layout_result.connection_error.value_or(
          ProtocolError{.message = "tmux refused to request JSON layouts on connect",
                        .delivery = DeliveryStatus::replied});
      static_cast<void>(connection.shutdown(
          Clock::now() + connection.state_->options.shutdown_timeout));
      return unexpected(std::move(layout_failure));
    }
    return connection;
  }

  Connection cleanup{std::move(state)};
  static_cast<void>(
      cleanup.shutdown(Clock::now() + cleanup.state_->options.shutdown_timeout));
  return unexpected(std::move(failure.value()));
}

ControlRequestResult Connection::execute(ControlRequest request,
                                         Clock::time_point deadline) {
  ControlRequestResult failed;
  // Every command a caller writes meets the gates the typed calls meet, before
  // anything is written: this channel is tmux's own, so a refusal here is the
  // only thing between a command that ends the daemon and the daemon. Each
  // element is one command, so a trailing `;` in an argument is data.
  if (state_) {
    for (const ControlCommand& each : request.group) {
      std::vector<std::string> argv = each.argv;
      for (std::string& argument : argv) {
        if (!argument.empty() && argument.back() == ';') {
          argument.insert(argument.size() - 1U, 1U, '\\');
        }
      }
      if (auto refusal =
              support::commands::refuse_literal(argv, state_->daemon_version, true)) {
        failed.connection_error = not_started_error(std::move(refusal->diagnostic));
        return failed;
      }
    }
  }
  auto rendered = render_request(std::move(request));
  if (!rendered) {
    failed.connection_error = rendered.error();
    return failed;
  }
  if (!state_) {
    failed.connection_error = not_started_error("control connection has no state");
    return failed;
  }
  if (Clock::now() >= deadline) {
    failed.connection_error =
        not_started_error("control request deadline expired before dispatch");
    return failed;
  }

  std::shared_ptr<State::PendingRequest> pending;
  bool poison_connection = false;
  {
    std::unique_lock<std::timed_mutex> write_lock{state_->write_mutex, std::defer_lock};
    if (!write_lock.try_lock_until(deadline) || Clock::now() >= deadline) {
      failed.connection_error =
          not_started_error("control writer acquisition deadline expired");
      return failed;
    }
    const auto name = boundary_name(state_->boundary_seed, state_->next_boundary++);
    rendered->append(name);
    rendered->push_back('\n');
    pending = std::make_shared<State::PendingRequest>(boundary_reply(name));
    {
      std::lock_guard state_lock{state_->mutex};
      const auto fatal_error = state_->fatal_error;
      if (fatal_error) {
        failed.connection_error = fatal_error.value();
        failed.connection_error->delivery = DeliveryStatus::not_started;
        return failed;
      }
      if (!state_->ready || state_->closing || state_->shutdown_complete) {
        failed.connection_error =
            not_started_error("control connection is not accepting requests");
        return failed;
      }
      state_->pending.push_back(pending);
    }

    auto written = state_->write_bytes(*rendered, deadline, false, &pending->delivery);
    if (!written) {
      std::lock_guard state_lock{state_->mutex};
      if (!state_->closing) {
        state_->closing = true;
        state_->fail_locked(written.error());
        poison_connection = true;
      }
    }
  }

  {
    std::unique_lock lock{state_->mutex};
    if (!pending->complete) {
      const auto completed = state_->condition.wait_until(
          lock, deadline, [&] { return pending->complete; });
      if (!completed) {
        state_->closing = true;
        state_->fail_locked(
            ProtocolError{"control request deadline expired after dispatch"});
        poison_connection = true;
      }
    }
  }

  if (poison_connection) {
    {
      std::lock_guard write_lock{state_->write_mutex};
      close_fd(state_->input);
    }
    {
      std::lock_guard lock{state_->mutex};
      state_->signal_child_locked(SIGTERM);
    }
  }
  {
    std::lock_guard lock{state_->mutex};
    if (pending->result.connection_error) {
      // A reader can fail the connection between the pre-write closure check
      // and the write itself. Use the final progress observed by this writer,
      // not the earlier snapshot fail_locked had available.
      pending->result.connection_error->delivery = pending->delivery.load();
    }
  }
  return std::move(pending->result);
}

std::vector<Notification> Connection::take_notifications() {
  if (!state_) {
    return {};
  }
  return state_->notifications->take(state_->legacy_notifications);
}

NotificationWatch Connection::watch_notifications() {
  if (!state_) {
    return {};
  }
  auto cursor = state_->notifications->subscribe(false);
  return NotificationWatch{std::make_unique<detail::NotificationWatchState>(
      state_->notifications, std::move(cursor))};
}

std::vector<Notification>
Connection::wait_for_notifications(std::chrono::steady_clock::time_point deadline) {
  if (!state_) {
    return {};
  }
  return state_->notifications->wait(state_->legacy_notifications, deadline);
}

expected<void, ProtocolError>
Connection::set_pane_output(std::string_view pane, bool deliver,
                            std::chrono::steady_clock::time_point deadline) {
  if (!state_) {
    return unexpected(not_started_error("connection is empty"));
  }
  if (!state_->options.pane_output) {
    return unexpected(not_started_error(
        "this connection did not ask for pane output, and tmux cannot add it "
        "to a client that started without it"));
  }
  if (pane.empty()) {
    return unexpected(not_started_error("no pane named"));
  }

  ControlRequest request;
  ControlCommand refresh{
      {"refresh-client", "-A", std::string{pane} + (deliver ? ":on" : ":off")}};
  if (deliver) {
    // tmux tracks muted and paused output separately; resume clears both.
    refresh.argv.emplace_back("-A");
    refresh.argv.emplace_back(std::string{pane} + ":continue");
  }
  request.group.push_back(std::move(refresh));
  auto result = execute(std::move(request), deadline);
  if (result.connection_error.has_value()) {
    return unexpected(*result.connection_error);
  }
  if (result.blocks.size() != 1U) {
    return unexpected(ProtocolError{.message = "tmux returned " +
                                               std::to_string(result.blocks.size()) +
                                               " reply blocks for one refresh",
                                    .delivery = DeliveryStatus::written});
  }
  const auto& block = result.blocks.front();
  if (block.terminal == ControlTerminal::error) {
    return unexpected(ProtocolError{.message = "tmux refused to change output for " +
                                               std::string{pane},
                                    .delivery = DeliveryStatus::replied});
  }
  return {};
}

NotificationRange Connection::events(std::chrono::steady_clock::time_point deadline) {
  return NotificationRange{*this, deadline};
}

const Notification* NotificationRange::next() {
  while (true) {
    if (index_ < batch_.size()) {
      return &batch_[index_++];
    }
    if (connection_ == nullptr || std::chrono::steady_clock::now() >= deadline_) {
      return nullptr;
    }
    batch_ = connection_->wait_for_notifications(deadline_);
    index_ = 0;
    if (batch_.empty()) {
      return nullptr;
    }
  }
}

void NotificationRange::iterator::advance() {
  if (range_ == nullptr) {
    return;
  }
  const Notification* notification = range_->next();
  if (notification == nullptr) {
    range_ = nullptr;
    current_ = ParsedNotification{};
    return;
  }
  current_ = parse(*notification);
}

int Connection::notification_fd() const noexcept {
  return state_ ? state_->notifications->notification_fd(state_->legacy_notifications)
                : -1;
}

std::size_t Connection::dropped_notifications() const noexcept {
  if (!state_) {
    return 0;
  }
  return state_->notifications->dropped(state_->legacy_notifications);
}

std::int64_t Connection::native_child_pid() const noexcept {
  if (!state_) {
    return -1;
  }
  return static_cast<std::int64_t>(state_->pid);
}

expected<void, ProtocolError> Connection::shutdown(Clock::time_point deadline) {
  if (!state_) {
    return {};
  }
  std::unique_lock<std::timed_mutex> lifecycle_lock{state_->lifecycle_mutex,
                                                    std::defer_lock};
  if (!lifecycle_lock.try_lock_until(deadline) || Clock::now() >= deadline) {
    return unexpected(ProtocolError{"control shutdown acquisition deadline expired"});
  }
  {
    std::lock_guard lock{state_->mutex};
    if (state_->shutdown_complete) {
      const auto shutdown_error = state_->shutdown_error;
      if (shutdown_error) {
        return unexpected(shutdown_error.value());
      }
      return {};
    }
  }

  {
    std::lock_guard lock{state_->mutex};
    state_->closing = true;
    for (auto& pending_request : state_->pending) {
      if (!pending_request->result.connection_error) {
        pending_request->result.connection_error =
            ProtocolError{"control connection shut down"};
      }
      pending_request->complete = true;
    }
    state_->pending.clear();
    state_->condition.notify_all();
  }
  {
    std::unique_lock<std::timed_mutex> write_lock{state_->write_mutex, std::defer_lock};
    if (!write_lock.try_lock_until(deadline)) {
      return unexpected(ProtocolError{"control shutdown writer deadline expired"});
    }
    if (state_->input >= 0 && !state_->partial_command_frame &&
        Clock::now() < deadline) {
      const auto write_deadline =
          std::min(deadline, Clock::now() + std::chrono::milliseconds{50});
      static_cast<void>(state_->write_bytes("\n", write_deadline, true));
    }
    close_fd(state_->input);
  }

  const auto started = Clock::now();
  const auto remaining =
      deadline > started ? deadline - started : Clock::duration::zero();
  const auto graceful_deadline = started + remaining / 2;
  const auto terminate_deadline = started + (remaining * 3) / 4;
  {
    std::unique_lock lock{state_->mutex};
    static_cast<void>(state_->condition.wait_until(lock, graceful_deadline, [&] {
      return state_->reader_done && state_->reaped;
    }));
  }
  {
    std::lock_guard lock{state_->mutex};
    state_->signal_child_locked(SIGTERM);
  }
  {
    std::unique_lock lock{state_->mutex};
    static_cast<void>(state_->condition.wait_until(lock, terminate_deadline, [&] {
      return state_->reader_done && state_->reaped;
    }));
  }
  {
    std::lock_guard lock{state_->mutex};
    state_->signal_child_locked(SIGKILL);
  }
  bool shutdown_finished = false;
  {
    std::unique_lock lock{state_->mutex};
    static_cast<void>(state_->condition.wait_until(
        lock, deadline, [&] { return state_->reader_done && state_->reaped; }));
    shutdown_finished = state_->reader_done && state_->reaped;
  }
  if (!shutdown_finished) {
    return unexpected(ProtocolError{"control client shutdown deadline expired"});
  }
  if (state_->reader.joinable()) {
    state_->reader.join();
  }
  if (state_->waiter.joinable()) {
    state_->waiter.join();
  }

  std::optional<ProtocolError> shutdown_error;
  {
    std::lock_guard lock{state_->mutex};
    const auto fatal_error = state_->fatal_error;
    if (fatal_error) {
      shutdown_error = fatal_error.value();
    } else if (!state_->saw_exit) {
      shutdown_error = ProtocolError{"control client did not emit %exit"};
    }
    state_->shutdown_error = shutdown_error;
    state_->shutdown_complete = true;
  }
  if (shutdown_error) {
    return unexpected(std::move(shutdown_error.value()));
  }
  return {};
}

LIBTMUX_NAMESPACE_END
