#pragma once

// The private half of the transport seam.
//
// Everything that reaches a process lives behind this interface. `Server` and
// `Snapshot` hold one by shared pointer and neither exposes it, so an async or
// control-mode executor arrives as another implementation rather than as a
// change to any installed header.
//
// Dispatch is virtual, which the transport bakeoff measured at about 19ns
// against a command that launches a process. That is the cost of the seam
// being real rather than asserted.

#include "libtmux/abi.hpp"
#include "libtmux/batch.hpp"
#include "libtmux/capabilities.hpp"
#include "libtmux/command.hpp"
#include "libtmux/expected.hpp"
#include "libtmux/layout.hpp"
#include "libtmux/version.hpp"
#include "process.hpp"
#include "support_versions.hpp"
#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN

class Server;
class Connection;

namespace detail {
using namespace support::versions;

class SocketAlias;

struct PreparedAttach {
  std::vector<std::string> argv;
  std::shared_ptr<const SocketAlias> route;
};

// The words tmux parses: a data argument that is `;` or ends in one carries
// the backslash tmux needs, and only a batch's separator stays bare. What the
// gates in `support::commands` read, since they follow tmux's own parse.
[[nodiscard]] std::vector<std::string> wire_argv(const CommandRequest& command);

// The command as one line, which is what a person reads in a log or in a
// diagnostic. Bounded: a format request is long, and a caller wanting all of
// it has the argv already.
[[nodiscard]] std::string rendered_command(const CommandRequest& command);

// The command's arguments, one element each, with every sensitive part
// replaced as `rendered_command` replaces it: what a report may carry.
[[nodiscard]] std::vector<std::string> redacted_argv(const CommandRequest& command);

class Backend {
public:
  Backend() = default;
  explicit Backend(CommandObserver observer, ExecutionPolicy policy = {})
      : observer_{std::move(observer)}, policy_{std::move(policy)} {}
  Backend(const Backend&) = delete;
  Backend& operator=(const Backend&) = delete;
  Backend(Backend&&) = delete;
  Backend& operator=(Backend&&) = delete;
  virtual ~Backend() = default;

  // No default argument: a default on a virtual function binds to the static
  // type, so an override could silently disagree about what "no timeout" is.
  [[nodiscard]] virtual expected<std::string, CommandFailure>
  run(const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit) const = 0;

  // Route an entity command through its owning psmux session. POSIX backends
  // already have one server-wide namespace, so their ordinary run is exact.
  [[nodiscard]] virtual expected<std::string, CommandFailure>
  run_in_session(const CommandRequest& command, std::string_view session_id,
                 std::string_view session_name,
                 std::optional<std::chrono::milliseconds> timeout,
                 std::optional<std::size_t> output_limit) const {
    static_cast<void>(session_id);
    static_cast<void>(session_name);
    return run(command, timeout, output_limit);
  }

  [[nodiscard]] virtual expected<bool, CommandFailure>
  session_belongs(std::string_view session_id, std::string_view session_name,
                  std::optional<std::chrono::milliseconds> timeout) const {
    static_cast<void>(session_id);
    static_cast<void>(session_name);
    static_cast<void>(timeout);
    return true;
  }

  [[nodiscard]] expected<std::string, CommandFailure>
  run(const CommandRequest& command) const {
    return run(command, std::nullopt, std::nullopt);
  }

  // What tmux printed, whether or not the command failed. A user's hook can
  // fail a command that has done its work and printed its answer, and a caller
  // that needs the answer even then asks here. An executor that reports only a
  // diagnostic answers with that: it is what tmux printed when tmux wrote no
  // error.
  struct Answer {
    std::string output;
    std::optional<CommandFailure> failure;
  };
  [[nodiscard]] virtual Answer answer(const CommandRequest& command,
                                      std::optional<std::chrono::milliseconds> timeout,
                                      std::optional<std::size_t> output_limit) const {
    auto reply = run(command, timeout, output_limit);
    if (reply.has_value()) {
      return Answer{.output = *std::move(reply), .failure = std::nullopt};
    }
    return Answer{.output = reply.error().diagnostic, .failure = reply.error()};
  }

  // A batch, with its structure intact.
  //
  // tmux reads a bare `;` argv element as the separator. Keeping the batch
  // virtual lets a custom executor preserve the same fail-fast contract.
  [[nodiscard]] virtual expected<std::string, CommandFailure>
  run_batch(const CommandBatch& batch, std::optional<std::chrono::milliseconds> timeout,
            std::optional<std::size_t> output_limit) const {
    return run(batch.request(), timeout, output_limit);
  }

  // The `-L name` or `-S path` pair that selects the server.
  [[nodiscard]] virtual const std::vector<std::string>& connection() const noexcept = 0;

  // Which server this talks to: a device-and-inode incarnation on POSIX and a
  // logical psmux selector on Windows. Empty identifies no server, even itself.
  //
  // On POSIX the selector cannot serve here: `-L work` and `-S <its path>`
  // select one server and must compare as one.
  [[nodiscard]] virtual std::string_view identity() const noexcept { return {}; }

  // The route used to open a control client. POSIX identity names an inode,
  // not this path.
  [[nodiscard]] virtual std::string_view socket_path() const noexcept { return {}; }

  // The operator-facing path selected before any private hard-link route was
  // created. This is stable disclosure and attachment data, not the control
  // transport's private alias.
  [[nodiscard]] virtual std::string_view selected_socket_path() const noexcept {
    return socket_path();
  }

  // Retains the socket alias across backend handoff.
  [[nodiscard]] virtual std::shared_ptr<const SocketAlias>
  socket_alias() const noexcept {
    return {};
  }

  [[nodiscard]] virtual expected<PreparedAttach, CommandFailure>
  prepare_attach(std::string_view target) const;

  // Unknown custom executors fail capability checks closed. Concrete package
  // backends override this with the routing contract they implement.
  [[nodiscard]] virtual ServerCapabilities capabilities() const noexcept { return {}; }

  // Which tmux is behind this connection: the daemon when one answers, and
  // otherwise the executable that would start it. How to ask depends on the
  // executor, so the executor answers. A release below the floor is reported
  // rather than refused; every command is what refuses it.
  [[nodiscard]] virtual expected<Version, CommandFailure> version() const = 0;

  // Refuse a release below the floor the way the first command would, sending
  // nothing. A backend with no release to check accepts.
  [[nodiscard]] virtual expected<void, CommandFailure> check_release() const {
    return {};
  }

  // What a call that names no timeout of its own gets. Applied where a caller
  // reaches the library, not here: this layer keeps taking `nullopt` to mean
  // no deadline, which is what `wait_for` needs to be able to ask for.
  [[nodiscard]] const ExecutionPolicy& policy() const noexcept { return policy_; }

  [[nodiscard]] std::optional<CommandObserver> command_observer() const {
    if (!observer_ || observer_suppressed()) {
      return std::nullopt;
    }
    return observer_;
  }

  // Suppresses observer delivery on this thread until destroyed. Used only for
  // best-effort cleanup after an observer threw mid-start, so cleanup cannot
  // throw a second time and leave a pane orphaned.
  class SuppressObserver final {
  public:
    SuppressObserver() noexcept;
    ~SuppressObserver() noexcept;
    SuppressObserver(const SuppressObserver&) = delete;
    SuppressObserver& operator=(const SuppressObserver&) = delete;
    SuppressObserver(SuppressObserver&&) = delete;
    SuppressObserver& operator=(SuppressObserver&&) = delete;

  private:
    bool previous_;
  };

protected:
  [[nodiscard]] static bool observer_suppressed() noexcept;
  [[nodiscard]] expected<std::string, CommandFailure>
  report_failure(const CommandRequest& command, CommandFailure failure,
                 std::optional<std::chrono::nanoseconds> elapsed = std::nullopt) const;

  // Render a command the way tmux received it and hand it to the observer, if
  // there is one. Called after the command finishes and outside any lock.
  void observe(const CommandRequest& command, const CommandFailure* failure,
               std::optional<std::chrono::nanoseconds> elapsed = std::nullopt) const;

  // Marks the span a command is actually dispatched over, so `observe` can
  // report its duration without every layer between the two passing a clock
  // reading down. Per thread and restoring on exit, so one command run while
  // another is being prepared on the same thread times itself rather than the
  // command around it.
  class Dispatching final {
  public:
    Dispatching() noexcept;
    ~Dispatching() noexcept;
    Dispatching(const Dispatching&) = delete;
    Dispatching& operator=(const Dispatching&) = delete;
    Dispatching(Dispatching&&) = delete;
    Dispatching& operator=(Dispatching&&) = delete;

  private:
    std::optional<std::chrono::steady_clock::time_point> previous_;
  };

  // How long this thread's current dispatch has been running, or nothing when
  // it is not inside one.
  [[nodiscard]] static std::optional<std::chrono::nanoseconds> dispatch_elapsed();
  [[nodiscard]] CommandFailure redact(CommandFailure failure,
                                      const CommandRequest& command) const;

private:
  CommandObserver observer_;
  ExecutionPolicy policy_;
};

[[nodiscard]] expected<void, LayoutFailure>
validate_layouts(const Backend& backend, std::span<const LayoutRequest> layouts);

// Why `layout` must not be sent to a daemon running `running`, by the same
// rules `validate_layouts` applies, for a layout in a command written by hand.
[[nodiscard]] std::optional<CommandFailure> layout_refusal(const Version& running,
                                                           std::string_view layout);

// Do two backends talk to one tmux?
//
// The pointer first, because a value and its refresh share a backend and that
// answer costs nothing. Then the socket, so two `Server`s opened on one socket
// agree — which is what a caller means by the same server, and what a command
// combining two entities has to be able to ask.
[[nodiscard]] inline bool same_server(const Backend* left,
                                      const Backend* right) noexcept {
  if (left == right) {
    return true;
  }
  if (left == nullptr || right == nullptr) {
    return false;
  }
  return !left->identity().empty() && left->identity() == right->identity();
}

// tmux in a child process: the only executor this library binds to.
class SubprocessBackend final : public Backend {
  struct PublishedEndpoint {
    std::vector<std::string> connection;
    std::string socket_path;
    std::string identity;
    std::shared_ptr<const SocketAlias> alias;
  };

public:
  [[nodiscard]] static expected<std::shared_ptr<const SubprocessBackend>,
                                CommandFailure>
  open(const std::vector<std::string>& connection, CommandObserver observer = {},
       ExecutionPolicy policy = {});
  [[nodiscard]] static expected<std::shared_ptr<const SubprocessBackend>,
                                CommandFailure>
  open_startable(const std::vector<std::string>& connection,
                 std::optional<std::string> configuration,
                 CommandObserver observer = {}, ExecutionPolicy policy = {});

  // Declaring an override hides the base's other overload, and the
  // one-argument form is how most callers spell "no timeout".
  using Backend::run;

  [[nodiscard]] expected<std::string, CommandFailure>
  run(const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit) const override;

  [[nodiscard]] Answer answer(const CommandRequest& command,
                              std::optional<std::chrono::milliseconds> timeout,
                              std::optional<std::size_t> output_limit) const override;

  [[nodiscard]] expected<std::string, CommandFailure>
  run_unobserved(const CommandRequest& command,
                 std::optional<std::chrono::milliseconds> timeout,
                 std::optional<std::size_t> output_limit) const;

#if defined(_WIN32)
  [[nodiscard]] expected<std::string, CommandFailure>
  run_cancellable(const CommandRequest& command,
                  std::optional<std::chrono::milliseconds> timeout,
                  std::optional<std::size_t> output_limit,
                  const CancellationProbe& cancelled) const;

  [[nodiscard]] expected<std::string, CommandFailure> run_cancellable_unobserved(
      const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit, const CancellationProbe& cancelled,
      ProcessTransportEntry entry) const;
#endif

  [[nodiscard]] expected<std::string, CommandFailure>
  run_in_session(const CommandRequest& command, std::string_view session_id,
                 std::string_view session_name,
                 std::optional<std::chrono::milliseconds> timeout,
                 std::optional<std::size_t> output_limit) const override;

  [[nodiscard]] expected<bool, CommandFailure>
  session_belongs(std::string_view session_id, std::string_view session_name,
                  std::optional<std::chrono::milliseconds> timeout) const override;

  [[nodiscard]] const std::vector<std::string>& connection() const noexcept override {
    if (auto endpoint = published_endpoint(); endpoint != nullptr) {
      return endpoint->connection;
    }
    return connection_;
  }

  [[nodiscard]] std::string_view identity() const noexcept override {
    if (auto endpoint = published_endpoint(); endpoint != nullptr) {
      return endpoint->identity;
    }
    return identity_;
  }

  [[nodiscard]] std::string_view socket_path() const noexcept override {
    if (socket_missing_.load(std::memory_order_acquire)) {
      return startable_ ? std::string_view{socket_path_} : std::string_view{};
    }
    if (auto endpoint = published_endpoint(); endpoint != nullptr) {
      return endpoint->socket_path;
    }
    return socket_path_;
  }

  [[nodiscard]] std::string_view selected_socket_path() const noexcept override {
    return selected_socket_path_;
  }

  [[nodiscard]] std::shared_ptr<const SocketAlias>
  socket_alias() const noexcept override {
    if (auto endpoint = published_endpoint(); endpoint != nullptr) {
      return endpoint->alias;
    }
    return socket_alias_;
  }

  [[nodiscard]] ServerCapabilities capabilities() const noexcept override {
#if defined(_WIN32)
    return {.implementation = ServerImplementation::psmux,
            .backend = BackendKind::subprocess};
#else
    return {.implementation = ServerImplementation::tmux,
            .backend = BackendKind::subprocess};
#endif
  }

  [[nodiscard]] expected<void, CommandFailure> async_preflight() const;

  // A command ready to launch, or nothing to launch because the endpoint is
  // already gone and the command is `kill-server`.
  struct PreparedRequest {
    ProcessRequest request;
    bool absent_noop{false};
  };

  // Check the endpoint, then build the invocation. A release below the floor,
  // an unreadable version and a raw tmux flag are refused here, before
  // anything is dispatched. `-V` and `-h` are executable diagnostics and are
  // not checked.
  [[nodiscard]] expected<PreparedRequest, CommandFailure> prepare_request(
      const CommandRequest& command, std::optional<std::string_view> session,
      std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit, bool allow_noop = true) const;

  // The two halves of `prepare_request`. Version check can launch a probe and wait
  // for it, so a caller holding a lock asks it first, outside the lock, and
  // assembles under it, which launches nothing. Nothing when the command is
  // one of the executable's own diagnostics.
  [[nodiscard]] expected<std::optional<EndpointVersion>, CommandFailure>
  check_command(const CommandRequest& command,
                std::optional<std::chrono::milliseconds> timeout) const;

  [[nodiscard]] PreparedRequest assemble_request(
      const CommandRequest& command, std::optional<std::string_view> session,
      std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit,
      const std::optional<EndpointVersion>& checked, bool allow_noop) const;

  // The tmux invocation a command becomes: the connection, the UTF-8 flag
  // every listing depends on, the argument escaping, and the capture bound.
  // `checked` adds what keeps the command on the daemon that was checked.
  [[nodiscard]] ProcessRequest
  build_request(const CommandRequest& command, std::optional<std::string_view> session,
                std::optional<std::chrono::milliseconds> timeout,
                std::optional<std::size_t> output_limit,
                const EndpointVersion* checked = nullptr) const;

  // What a reply means: the capture bound, the exit status, the diagnostic
  // tmux wrote, and the observer. All of it belongs to whoever is consuming
  // the answer rather than to the thread that read the pipe, which is why an
  // operation nobody has waited on yet can still carry it.
  [[nodiscard]] expected<std::string, CommandFailure>
  interpret(const CommandRequest& command, std::size_t allowed_bytes,
            const ProcessReply& reply) const;

  // The same, for a transport that failed before there was a reply.
  [[nodiscard]] expected<std::string, CommandFailure>
  interpret_failure(const CommandRequest& command, CommandFailure failure) const;

  [[nodiscard]] expected<std::string, CommandFailure>
  interpret_unobserved(const CommandRequest& command, std::size_t allowed_bytes,
                       const ProcessReply& reply) const;

  [[nodiscard]] expected<std::string, CommandFailure>
  interpret_failure_unobserved(const CommandRequest& command,
                               CommandFailure failure) const;

  // The daemon's version, read fresh; the executable's `-V` while no daemon
  // answers, so this works against a socket with no server on it.
  [[nodiscard]] expected<Version, CommandFailure> version() const override;

  [[nodiscard]] expected<void, CommandFailure> check_release() const override;

  [[nodiscard]] expected<PreparedAttach, CommandFailure>
  prepare_attach(std::string_view target) const override;

private:
  SubprocessBackend(std::vector<std::string> connection, std::string socket_path,
                    std::string selected_socket_path, std::string identity,
                    std::shared_ptr<const SocketAlias> socket_alias,
                    bool socket_missing, bool startable,
                    std::optional<std::string> startup_configuration,
                    CommandObserver observer, ExecutionPolicy policy);

  [[nodiscard]] expected<std::string, CommandFailure>
  run_scoped(const CommandRequest& command, std::optional<std::string_view> session,
             std::optional<std::chrono::milliseconds> timeout,
             std::optional<std::size_t> output_limit,
             std::string* printed = nullptr) const;

  // `printed` receives what a failed command wrote to standard output.
  [[nodiscard]] expected<std::string, CommandFailure>
  interpret_reply(const CommandRequest& command, std::size_t allowed_bytes,
                  const ProcessReply& reply, bool notify_observer,
                  std::string* printed = nullptr) const;

  // The endpoint's version once it has passed the floor. A live daemon is
  // remembered until a fenced command finds it replaced; an absent endpoint is
  // asked again every time, since a server can appear at any moment.
  [[nodiscard]] expected<EndpointVersion, CommandFailure>
  check_version(std::optional<std::chrono::milliseconds> timeout) const;

  [[nodiscard]] std::shared_ptr<const PublishedEndpoint>
  published_endpoint() const noexcept {
    if (socket_missing_.load(std::memory_order_acquire)) {
      return {};
    }
    return started_endpoint_;
  }

  // `start_stderr` is the first-start command's own stderr, captured by the
  // caller before this reply's text is discarded: tmux can exit 0 with
  // nothing bound (e.g. `-S` under a parent directory that does not exist)
  // and the only account of why is what it wrote there.
  [[nodiscard]] expected<void, CommandFailure>
  publish_started_endpoint(std::string_view start_stderr) const;

  std::vector<std::string> connection_;
  // Captured once, at construction. Keeping the alias alive keeps the inode
  // from being reused and prevents this handle from following a replacement.
  std::string identity_;
  std::string socket_path_;
  std::string selected_socket_path_;
  std::shared_ptr<const SocketAlias> socket_alias_;
  mutable std::atomic_bool socket_missing_{};
  // Written once under `startup_mutex_`, before `socket_missing_` is released,
  // and read only once that flag has been acquired. The flag publishes this
  // pointer, so it needs no atomic of its own. Published once and never
  // replaced, so references returned by the accessors remain valid for the
  // backend's lifetime.
  mutable std::shared_ptr<const PublishedEndpoint> started_endpoint_;
  bool startable_{};
  std::optional<std::string> startup_configuration_;
  mutable std::timed_mutex startup_mutex_;
  // `tmux -V` asks the executable, and the policy fixes which executable this
  // handle runs for its lifetime, so the answer cannot change under it.
  // Probing once keeps a version check — `select_layout` takes one to resolve
  // a preset — from costing a second process launch every time. Only a
  // successful probe is kept: a failure is usually transient, and caching one
  // would make a handle that met a busy machine once stay broken.
  mutable std::mutex version_mutex_;
  mutable std::optional<Version> version_;
  // What the fence of every command to a live daemon fails with when that
  // daemon is not the one checked.
  std::string fence_marker_{version_marker()};
  mutable std::mutex version_cache_mutex_;
  mutable std::optional<EndpointVersion> version_cache_;
};

// Build a Server over any backend. The only way to reach the private
// constructor, and the reason the seam can be exercised without a tmux.
[[nodiscard]] Server server_over(std::shared_ptr<const Backend> backend);

#if defined(LIBTMUX_FAULT_INJECTION)
// Build a ControlExecutor for seam tests of fallback timeout forwarding
// without requiring a tmux 3.7 control client.
[[nodiscard]] std::shared_ptr<const CommandExecutor>
make_control_executor_for_test(std::vector<std::shared_ptr<Connection>> connections,
                               std::shared_ptr<const Backend> launching);
#endif

} // namespace detail
LIBTMUX_NAMESPACE_END
