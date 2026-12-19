#pragma once

// The connection root.
//
// A Server names which tmux server to talk to and how to reach it. It is a
// handle: copying one costs a reference count, and every entity taken from it
// keeps the same connection alive, so a listing outlives the Server value that
// produced it.
//
// No transport type appears in this header. `run` is declared here and defined
// against a private backend, so an async or control-mode executor can replace
// that backend without changing a caller or breaking ABI.

#include "libtmux/abi.hpp"
#include "libtmux/command.hpp"
#include "libtmux/expected.hpp"
#include <chrono>
#include <concepts>
#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "libtmux/async.hpp"
#include "libtmux/batch.hpp"
#include "libtmux/capabilities.hpp"
#include "libtmux/chain.hpp"
#include "libtmux/control.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/layout.hpp"
#include "libtmux/options.hpp"
#include "libtmux/socket.hpp"
#include "libtmux/version.hpp"

LIBTMUX_NAMESPACE_BEGIN

class Server;

namespace detail {
/// Declared so the private constructor has exactly one way in. Defined in a
/// header this package does not install.
[[nodiscard]] Server server_over(std::shared_ptr<const Backend> backend);
} // namespace detail

/// What a caller-supplied transport tells the library about itself.
///
/// `implementation` answers what a caller may rely on, and only that. Leaving it
/// `unknown` makes `capabilities().supports(...)` answer no for every feature —
/// the library will not promise what it cannot recognise — but it does not stop
/// a typed call: `refuses` asks a separate question from `supports` rather than
/// its negation, so that a transport reaching a real tmux is not blocked for
/// being unfamiliar. Name `tmux` when the executor really does reach a POSIX
/// tmux server, so a caller asking what it may rely on gets a useful answer.
struct ExecutorOptions {
  ServerImplementation implementation{ServerImplementation::unknown};
  /// What `Server::socket_path()` reports. Informational; the library never
  /// resolves it, because the executor has already decided where it is talking.
  std::string socket_path{};
  /// The tmux this transport speaks to. Absent asks the executor by running
  /// `-V`, which a transport that only speaks tmux subcommands cannot answer —
  /// such an executor names the version here instead.
  std::optional<Version> version{};
};

/// One tmux server, addressed by the socket it listens on.
///
/// The entry point: sessions, windows and panes are read from here and carry
/// the server with them. Constructing a handle sends no command. Only a
/// startable handle may create an absent daemon; ordinary handles never do.
///
/// A Server is a handle. Copying one costs a reference count, and every entity
/// read from it keeps the same connection alive, so a listing outlives the
/// Server value that produced it. The connection is fixed at construction,
/// which is what makes a Server safe to copy between threads. Apart from
/// `is_alive()`, which answers `bool`, a call that reaches tmux returns an
/// `expected`, and the library does not throw to report a tmux failure.
///
/// # What is on here
///
/// The members fall into a few groups.
///
/// **Connecting.** `at_socket_path()` and `at_socket_name()` choose a socket by
/// path (`-S`) or by name (`-L`), `at_default()` takes the one tmux picks when
/// the caller names none, and `from_env()` reads the server this process is
/// already inside. `startable_at_socket_path()`, `startable_at_socket_name()`
/// and `startable_at_default()` build handles that may create an absent server,
/// and `over()` builds a handle over a transport you supply. `is_alive()` and
/// `check_alive()` answer whether anything is listening, the second keeping the
/// reason when nothing is. `capabilities()` says what the handle may rely on
/// and runs no command; on psmux that is exact inspection and namespace cleanup
/// only. Most typed calls outside it report `FailureKind::unsupported` there;
/// `control()` and `over_control()` report a `ProtocolError` instead, and the
/// environment calls and raw commands are not checked. `available()` adds the
/// tmux release to that answer for a feature that needs one. `tmux_version()`
/// reports the tmux release, and `socket_path()` reports the resolved socket.
/// `control()` and `control_with_options()` open a control-mode connection to
/// one session, and `over_control()` returns a Server whose commands travel
/// over held-open control clients.
///
/// `at_socket_path()`, `at_socket_name()`, `at_default()`, `from_env()`,
/// `startable_at_socket_path()`, `startable_at_socket_name()`,
/// `startable_at_default()`, `over()`, `is_alive()`, `check_alive()`,
/// `capabilities()`, `available()`, `control()`, `over_control()`,
/// `tmux_version()`, `socket_path()` and `control_with_options()`
///
/// **Finding one thing.** Look up a session, window or pane by a target, such
/// as an id or a `session:window` path. The lookup resolves the target the way
/// tmux does: a session target names that session's active pane and the window
/// that pane is in. A target tmux cannot resolve comes back as a
/// `FailureKind::missing` failure.
///
/// `session()`, `window()` and `pane()`
///
/// **Listing everything.** Each listing is one snapshot: iterating or filtering
/// it never reaches tmux again, and a current view needs a fresh call. The
/// window and pane listings span every session.
///
/// `sessions()`, `windows()`, `panes()` and `clients()`
///
/// **Querying things and getting around.** A listing already in memory is
/// filtered without tmux: `matching()` takes a `FilterExpr` built from an
/// entity's typed fields, and `exactly_one()` takes the single match, borrowing
/// it from the listing, where `exactly_one_owned()` takes a copy. Both report
/// `CardinalityError::none_matched` or `CardinalityError::several_matched`
/// otherwise. `children_of()` and `parent_of()` join two listings on an id so a
/// filter can ask about related rows. To move between levels, go down with
/// `Session::windows()`, `Session::panes()` and `Window::panes()`, up with
/// `Pane::window()`, `Pane::session()`, `Window::session()` and
/// `Client::session()`, and across to the active window or pane with
/// `Session::active_window()`, `Session::active_pane()` and
/// `Window::active_pane()`. Each of those asks tmux, so each can fail.
///
/// `matching()`, `exactly_one()`, `exactly_one_owned()`, `children_of()`,
/// `parent_of()`, `Session::windows()`, `Session::panes()`, `Window::panes()`,
/// `Pane::window()`, `Pane::session()`, `Window::session()`,
/// `Client::session()`, `Session::active_window()`, `Session::active_pane()`
/// and `Window::active_pane()`
///
/// **Changing things.** `new_session()` creates a session detached and returns
/// it, and `kill()` ends the server and everything in it.
///
/// `new_session()` and `kill()`
///
/// **Options and hooks.** `options()`, `server_options()`, `global_options()`,
/// `hooks()` and `global_hooks()` read them, `global_hooks()` being how a hook
/// set globally is read back, since `hooks()` without a target does not report
/// it; `set_server_option()`, `set_global_option()` and `set_global_hook()`
/// write them. The environment every new process starts with is
/// `environment()`, with `set_environment()` to bind a name,
/// `unset_environment()` to forget it, and `remove_environment()` to keep the
/// name but take it out of what a process inherits.
///
/// `options()`, `server_options()`, `global_options()`, `hooks()`,
/// `global_hooks()`, `set_server_option()`, `set_global_option()`,
/// `set_global_hook()`, `environment()`, `set_environment()`,
/// `unset_environment()` and `remove_environment()`
///
/// **Everything else tmux keeps.** Paste buffers: `buffers()` lists them,
/// `set_buffer()` fills one, and `load_buffer()` and `save_buffer()` move one
/// to and from files. Key bindings:
/// `bind_key()` and `unbind_key()`. `commands()` lists every command this tmux
/// understands, `expand()` expands a format against the server alone,
/// `source_file()` runs a configuration file and `check_file()` reports what
/// tmux would refuse in it without running any, and `validate_layouts()` checks
/// saved layouts without applying them. `run_shell()` reports whether a shell
/// command ran, not what it printed, and `show_message()` puts a message on
/// every attached client's status line. `wait_for()` blocks until `signal()`
/// releases a channel, and with no timeout never gives up; `wait_for_text()`
/// waits for the pane a target names to produce some text.
///
/// `buffers()`, `set_buffer()`, `load_buffer()`, `save_buffer()`, `bind_key()`,
/// `unbind_key()`, `commands()`, `expand()`, `source_file()`, `check_file()`,
/// `validate_layouts()`, `run_shell()`, `show_message()`, `wait_for()`,
/// `signal()` and `wait_for_text()`
///
/// **Things that need a terminal.** None are here: every command this library
/// runs talks to tmux through pipes. `Session::attach_command()` returns the
/// argv for a terminal you own to run.
///
/// `Session::attach_command()`
///
/// **Running a command.** Anything tmux can do that is not here is reachable
/// through `run()`, which runs one command; `run_batch()` and `run_chain()` run
/// several, and `try_submit()` admits one to a `CommandRuntime` without waiting
/// for it.
///
/// `run()`, `run_batch()`, `run_chain()` and `try_submit()`
struct BindKeyOptions {
  /// Let the key repeat without pressing the prefix again (`bind-key -r`).
  bool repeatable{false};
};

struct RunShellOptions {
  /// Return once started (`run-shell -b`). Exit status is not observed.
  bool background{false};
};

class Server {
public:
  /// `-S path`: the socket file, used verbatim.
  ///
  /// These report `CommandFailure`, the same type every other call reports,
  /// rather than the `SocketError` the argument builders use: a factory that
  /// failed differently is a factory nothing can be chained onto. The reason a
  /// selector was rejected is in the diagnostic, and `socket_path_arguments`
  /// still returns the enum for a caller that wants to branch on it.
  ///
  /// An observer, if given, is told about every command this server runs. It is
  /// fixed at construction because the connection is immutable afterwards, and
  /// that is what makes a Server safe to copy between threads. The policy is
  /// fixed for the same reason, and says what a call gets when it names no
  /// timeout or limit of its own.
  [[nodiscard]] static expected<Server, CommandFailure>
  at_socket_path(std::string_view path, CommandObserver observer = {},
                 ExecutionPolicy policy = {});
  /// Uses native path bytes on POSIX and UTF-8 on Windows. The exact path
  /// constraint keeps string and string-literal calls unambiguous.
  template <typename Path>
    requires std::same_as<std::remove_cvref_t<Path>, std::filesystem::path>
  [[nodiscard]] static expected<Server, CommandFailure>
  at_socket_path(Path&& path, CommandObserver observer = {},
                 ExecutionPolicy policy = {}) {
    const auto text = path.u8string();
    return at_socket_path(
        std::string_view{reinterpret_cast<const char*>(text.data()), text.size()},
        std::move(observer), policy);
  }
  /// `-L name`: resolved under tmux's socket directory, as the tmux flag does.
  [[nodiscard]] static expected<Server, CommandFailure>
  at_socket_name(std::string_view name, CommandObserver observer = {},
                 ExecutionPolicy policy = {});

  /// A socket handle that may create an absent server on its first
  /// `new_session` call or an explicit `run({"start-server"})`. `configuration`
  /// is passed to tmux as `-f`; absent
  /// preserves tmux's user configuration. Every other call remains no-start
  /// while the socket is absent. The selector and configuration are frozen in
  /// the handle, and concurrent first-session calls are serialized.
  [[nodiscard]] static expected<Server, CommandFailure>
  startable_at_socket_path(std::string_view path,
                           std::optional<std::filesystem::path> configuration,
                           CommandObserver observer = {}, ExecutionPolicy policy = {});
  template <typename Path>
    requires std::same_as<std::remove_cvref_t<Path>, std::filesystem::path>
  [[nodiscard]] static expected<Server, CommandFailure>
  startable_at_socket_path(Path&& path,
                           std::optional<std::filesystem::path> configuration,
                           CommandObserver observer = {}, ExecutionPolicy policy = {}) {
    const auto text = path.u8string();
    return startable_at_socket_path(
        std::string_view{reinterpret_cast<const char*>(text.data()), text.size()},
        std::move(configuration), std::move(observer), policy);
  }
  [[nodiscard]] static expected<Server, CommandFailure>
  startable_at_socket_name(std::string_view name,
                           std::optional<std::filesystem::path> configuration,
                           CommandObserver observer = {}, ExecutionPolicy policy = {});
  /// `at_default()`, for a handle that may create an absent server. The
  /// selection is the same, and so is what a variable that cannot be used
  /// reports.
  [[nodiscard]] static expected<Server, CommandFailure>
  startable_at_default(std::optional<std::filesystem::path> configuration,
                       CommandObserver observer = {}, ExecutionPolicy policy = {});

  /// The server this process is running inside.
  ///
  /// tmux exports `TMUX` to everything it starts, as
  /// `<socket path>,<server pid>,<session id>`. Only the socket path is read:
  /// the session id is stale the moment a pane moves, and a `#()` job carries
  /// no session at all — so a caller who wants the session asks tmux, rather
  /// than trusting what it inherited.
  [[nodiscard]] static expected<Server, CommandFailure>
  from_env(CommandObserver observer = {}, ExecutionPolicy policy = {});

  /// The server a bare `tmux` command reaches from this process, unless the
  /// environment names another: the one a person means when they say "my tmux".
  ///
  /// `LIBTMUX_SOCKET_PATH` selects a socket path (`-S`), else `LIBTMUX_SOCKET`
  /// a socket name (`-L`); `socket_from_environment()` has the rules for both
  /// set, for a blank value and for the diagnostic. With neither set the handle
  /// names no socket and tmux picks the server: the one `TMUX` names inside a
  /// tmux pane, and the default socket under `TMUX_TMPDIR` elsewhere. Either
  /// way `socket_path()` reports the server the commands reach. A variable
  /// that cannot be used fails with the variable named and its value left out;
  /// `at_socket_path()` and `at_socket_name()` read neither variable.
  [[nodiscard]] static expected<Server, CommandFailure>
  at_default(CommandObserver observer = {}, ExecutionPolicy policy = {});

  /// A Server over a transport the caller supplies.
  ///
  /// `BackendKind::custom` named this possibility from the first release and
  /// nothing could reach it: the interface a backend had to satisfy lived in a
  /// header this package does not install, so the only transport a consumer
  /// could get was the one that launches a subprocess per command. An executor
  /// answers one command; the library keeps session routing, batching, attach
  /// preparation and the rest on its own side rather than making them a
  /// promise.
  [[nodiscard]] static expected<Server, CommandFailure>
  over(std::shared_ptr<const CommandExecutor> executor, ExecutorOptions options = {},
       CommandObserver observer = {}, ExecutionPolicy policy = {});

  /// The local backend contract; no command runs. It never reads the tmux
  /// release, which `available()` does. `tmux_version()` separately queries the
  /// executable or the connected control server.
  [[nodiscard]] ServerCapabilities capabilities() const noexcept;

  /// Whether the tmux this handle reaches provides `feature`: what
  /// `capabilities().supports(feature)` says, and for a feature that needs a
  /// tmux release, that release too.
  ///
  /// `ServerFeature::control_mode` needs one. This answers `false` exactly where
  /// `control()`, `control_with_options()`, `over_control()` and
  /// `Connection::connect` refuse the daemon for its release, because the
  /// answer and the refusal read one release table. `true` means the release
  /// does not stand in the way, not that a daemon is listening.
  ///
  /// The release is read as `tmux_version()` reads it: the daemon's when one
  /// answers, otherwise the executable's, and `ExecutorOptions::version` when
  /// the transport declares one. That can run tmux, so the call can fail, with
  /// the failure `tmux_version()` reports. A backend that settles the answer
  /// alone runs nothing: `false` for psmux and for an implementation nobody
  /// recognises, `true` for a feature with no release floor.
  [[nodiscard]] expected<bool, CommandFailure> available(ServerFeature feature) const;

  /// The resolved path pinned by this handle, including a startable path whose
  /// server has not been created yet. Empty only when the backend has no socket
  /// path representation.
  [[nodiscard]] std::string_view socket_path() const& noexcept LIBTMUX_LIFETIMEBOUND;
  std::string_view socket_path() const&& =
      LIBTMUX_DELETED("keep the Server alive while using its socket_path()");

  /// Run one command and return its standard output.
  ///
  /// The timeout still rides on the call: how long a caller will wait is a
  /// property of what they asked for, and listing sessions does not share a
  /// deadline with attaching a client. Unset takes the server's
  /// `ExecutionPolicy`, which is thirty seconds rather than forever — a floor,
  /// not a guess at what this particular command needs.
  /// `output_limit` bounds how much of tmux's answer this call will hold. Past
  /// it the command reports `truncated` rather than returning a prefix that
  /// reads like a complete answer. Unset uses the package default, which is
  /// ample for every listing and can be too small for a long scrollback.
  ///
  /// The version probe, control writer and command share the caller's time
  /// budget. If the budget expires before dispatch, the call reports
  /// `timeout` and `delivery == not_started`. A custom executor receives
  /// the remaining time and controls how long its own work takes.
  [[nodiscard]] expected<std::string, CommandFailure>
  run(const CommandRequest& command,
      std::optional<std::chrono::milliseconds> timeout = {},
      std::optional<std::size_t> output_limit = {}) const;

  /// Admit one command to an explicit bounded runtime without waiting for it.
  /// A refusal before admission is returned here; an admitted command carries
  /// every later transport or tmux failure in its operation.
  ///
  /// Admission does not wait for a slot, but the daemon's release is asked
  /// before it. A submission to an endpoint whose daemon has not answered yet
  /// can block the calling thread on that probe. The probe and the command
  /// share one deadline, read when this is called: the command's timeout is what
  /// the probe left. An empty command is a validation error.
  [[nodiscard]] expected<CommandOperation, CommandFailure>
  try_submit(CommandRuntime& runtime, CommandRequest command,
             std::optional<std::chrono::milliseconds> timeout = {},
             std::optional<std::size_t> output_limit = {}) const;

  /// Run several commands in one invocation. tmux runs a batch fail-fast, so a
  /// failed batch is partially applied rather than rolled back, and one exit
  /// status covers the group, so tmux does not identify which member failed.
  [[nodiscard]] expected<std::string, CommandFailure>
  run_batch(const CommandBatch& batch) const;

  /// Run a chain. A chain that failed validation never reaches tmux, and says
  /// which step was wrong rather than surfacing a tmux message about it.
  [[nodiscard]] expected<std::string, CommandFailure>
  run_chain(const Chain& chain) const;

  /// Open a control-mode connection to one session.
  ///
  /// This is the streaming half of the transport: a control connection stays
  /// open, exposes guarded reply blocks in wire order, and delivers events
  /// outside those blocks. The synchronous surface above is unaffected —
  /// a caller who never opens one never pays for it. A guarded block is not a
  /// final result for commands whose work tmux completes asynchronously.
  ///
  /// Fails with `ProtocolError`, not `CommandFailure`, because that is what
  /// the `Connection` it returns speaks: an error type here that the value's
  /// own surface does not use would make the doorway disagree with the room.
  [[nodiscard]] expected<Connection, ProtocolError>
  control(std::string_view session) const;
  [[nodiscard]] expected<Connection, ProtocolError>
  control(const SessionId& session) const;
  /// The Server supplies the socket and `session` supplies the session name;
  /// every other connection option is kept, including pane output policy.
  /// `session` matches its exact tmux session name even when it holds a "."
  /// or ":", which would otherwise be split as a window or pane target.
  [[nodiscard]] expected<Connection, ProtocolError>
  control_with_options(std::string_view session, ConnectionOptions options) const;
  [[nodiscard]] expected<Connection, ProtocolError>
  control_with_options(const SessionId& session, ConnectionOptions options) const;

  /// A Server whose commands travel over held-open control clients attached to
  /// `session`, rather than one launched process each.
  ///
  /// Only where that gives the same answer. tmux can end a command's guarded
  /// block before the command has finished, so a command goes over the wire
  /// only if the typed surface issues it and tmux cannot defer it as sent —
  /// `split-window` without `-I` or `-W`, `display-message` without `-I`, the
  /// listings, and the other commands in the list in `server.cpp`, each checked
  /// against tmux's `CMD_RETURN_WAIT`. Anything else launches, as it would from
  /// this Server: a deferring command, one that acts on the client itself, an
  /// alias or an abbreviation this cannot see through. A failure reads as the
  /// same `CommandFailure` a launch would give.
  ///
  /// `connections` spreads commands over that many clients. One is enough for
  /// most callers — a connection already carries concurrent requests — and
  /// each extra client is attached to `session` and shows in `clients()`.
  ///
  /// A command with no target resolves against the control client's session
  /// rather than the most recently used one. The typed surface always names a
  /// target; a caller passing raw commands through `run` should too.
  [[nodiscard]] expected<Server, ProtocolError>
  over_control(std::string_view session, std::size_t connections = 1) const;
  [[nodiscard]] expected<Server, ProtocolError>
  over_control(const SessionId& session, std::size_t connections = 1) const;

  /// The release behind this handle: the daemon's when one answers, and
  /// otherwise the executable that would start one, read with `tmux -V`. A
  /// release below the floor is reported here, not refused; the commands are
  /// what refuse it. The call uses this Server's execution policy.
  [[nodiscard]] expected<Version, CommandFailure> tmux_version() const;

  /// Refuse a tmux below the floor exactly as the first command to this
  /// endpoint would, and send nothing. The daemon is asked when one answers,
  /// and otherwise the executable that would start one. For a caller that
  /// launches tmux itself, which this library cannot check. A refusal is
  /// `FailureKind::unsupported` with `DeliveryStatus::not_started`.
  [[nodiscard]] expected<void, CommandFailure> check_release() const;

  /// Validate the complete batch's syntax before any I/O, then ask for the
  /// release once for version-dependent names or v2 JSON layouts: the daemon's
  /// when one answers, otherwise the executable's. No layout is applied.
  [[nodiscard]] expected<void, LayoutFailure>
  validate_layouts(std::span<const LayoutRequest> layouts) const;

  /// Whether a server is answering on this socket. False covers every reason —
  /// no server, no socket, a tmux that would not run — because a caller who
  /// only wants to know whether to start one does not need to tell them apart.
  ///
  /// Bounded by default: the one call whose whole job is answering "can I reach
  /// this" must not be the call that hangs. A stalled socket or a stopped
  /// server answers no, in time, rather than never.
  [[nodiscard]] bool is_alive(std::chrono::milliseconds timeout = std::chrono::seconds{
                                  5}) const;
  /// The same question, keeping why the answer was no.
  [[nodiscard]] expected<void, CommandFailure>
  check_alive(std::chrono::milliseconds timeout = std::chrono::seconds{5}) const;

  /// End the server and everything in it.
  [[nodiscard]] expected<void, CommandFailure> kill() const;

  /// One snapshot each. Iterating or filtering the result never reaches tmux
  /// again; taking a current view means calling these again.
  [[nodiscard]] expected<std::vector<Session>, CommandFailure> sessions() const;
  /// tmux scopes window and pane listings to the current session unless asked
  /// for every one, so `-a` is part of the request rather than a caller's
  /// responsibility to remember.
  [[nodiscard]] expected<std::vector<Window>, CommandFailure> windows() const;
  [[nodiscard]] expected<std::vector<Pane>, CommandFailure> panes() const;
  [[nodiscard]] expected<std::vector<Client>, CommandFailure> clients() const;

  /// Block until someone signals this channel, or the deadline passes.
  ///
  /// tmux latches a signal: one sent while nobody is waiting satisfies the
  /// next wait rather than being lost. That makes signal-before-wait safe,
  /// and it also means a stale signal can release a later waiter, so a
  /// channel is worth naming for one exchange rather than reusing.
  ///
  /// A server that dies under a waiter makes tmux exit zero, which is
  /// indistinguishable from being signalled — a caller would carry on as
  /// though the other side had spoken. This reports that as a failure
  /// instead, which is the reason to prefer it over running the command.
  ///
  /// Omitting `timeout` waits with no deadline: if the channel is never
  /// signalled, this call never returns. Waiting is the whole point of the
  /// request, so that is deliberate rather than a gap — pass a timeout to
  /// bound it.
  [[nodiscard]] expected<void, CommandFailure>
  wait_for(std::string_view channel,
           std::optional<std::chrono::milliseconds> timeout = {}) const;

  /// Release whoever is waiting on the channel, or latch it for whoever
  /// waits next.
  [[nodiscard]] expected<void, CommandFailure> signal(std::string_view channel) const;

  /// Every command this tmux understands, with its alias and usage.
  ///
  /// Asking beats inferring: the supported-version range is a floor, not a
  /// description, and a distribution can ship a build with commands left
  /// out. A caller deciding whether a capability exists can look.
  [[nodiscard]] expected<std::vector<Command>, CommandFailure> commands() const;

  /// The server's cut buffers, newest first as tmux orders them. A server
  /// holding none answers with an empty list rather than a failure, like
  /// every other listing here.
  [[nodiscard]] expected<std::vector<Buffer>, CommandFailure> buffers() const;

  /// Read a file into a named buffer without interpreting its bytes.
  ///
  /// tmux resolves `from`, including format expressions, `~/` and relative
  /// paths. The transport determines which tmux client or server opens it.
  [[nodiscard]] expected<void, CommandFailure>
  load_buffer(std::string_view name, const std::filesystem::path& from) const;

  /// Save a buffer to a literal path on this process's filesystem.
  ///
  /// Relative paths use this process's current directory; `~` is literal.
  /// The tmux client or custom executor must see the same file, and its
  /// directory entries must remain stable during the call. POSIX only.
  ///
  /// A new file starts with mode `0600`, reduced by the umask. An existing
  /// regular file keeps its mode and is truncated. Empty paths, `-`, embedded
  /// NULs, symlinks, non-regular destinations and local open failures return
  /// `FailureKind::validation` before dispatch.
  ///
  /// A completed or undispatched failure removes a file this call created if
  /// it still names the same inode. After uncertain delivery the file remains
  /// private because tmux may still write it. Cleanup is best effort.
  [[nodiscard]] expected<void, CommandFailure>
  save_buffer(std::string_view name, const std::filesystem::path& to) const;

  /// Bind a key in a key table, and take a binding away again.
  ///
  /// The command is argv, not a string, so nothing here has to be quoted for
  /// tmux to take it apart again correctly.
  ///
  /// A table name containing whitespace is refused. tmux accepts one and then
  /// prints it unquoted in `list-keys`, where `-T my table X command` cannot
  /// be told apart from the table `my` bound to the key `table` — so a name
  /// that survives being listed is required, the same way a target refuses a
  /// name that cannot survive being parsed.
  ///
  /// Key names are tmux's to check: unlike `send-keys`, `bind-key` reports an
  /// unknown one — including an empty one — so there is nothing for this to
  /// add, and nothing here repeats it.
  ///
  /// `repeatable` is tmux's `-r`, letting the key repeat without the prefix
  /// being pressed again.
  [[nodiscard]] expected<void, CommandFailure>
  bind_key(std::string_view table, std::string_view key,
           std::span<const std::string_view> command,
           BindKeyOptions options = {}) const;
  [[nodiscard]] expected<void, CommandFailure>
  bind_key(std::string_view table, std::string_view key,
           std::initializer_list<std::string_view> command,
           BindKeyOptions options = {}) const {
    return bind_key(table, key, std::span<const std::string_view>{command}, options);
  }
  [[nodiscard]] expected<void, CommandFailure>
  bind_key(std::string_view table, std::string_view key,
           std::span<const std::string> command, BindKeyOptions options = {}) const {
    std::vector<std::string_view> views;
    views.reserve(command.size());
    for (const std::string& part : command) {
      views.emplace_back(part);
    }
    return bind_key(table, key, std::span<const std::string_view>{views}, options);
  }

  /// Unbinding a key that was not bound succeeds; unbinding in a table that
  /// does not exist is refused. A table exists only while something is bound
  /// in it, so taking away the last binding takes the table with it.
  [[nodiscard]] expected<void, CommandFailure> unbind_key(std::string_view table,
                                                          std::string_view key) const;

  /// Run a shell command on the machine the server is on.
  ///
  /// Reports whether it ran, not what it printed. tmux hands back the output
  /// on most versions and discards it on 3.3a and 3.4, and an answer that is
  /// empty on two versions in the middle of the range is worse than no answer
  /// at all. A caller that needs the output redirects it to a file.
  ///
  /// What is uniform is the exit status: a command that fails is a failure
  /// here, carrying its code in `exit_code`.
  ///
  /// `background` is tmux's `-b`, which returns as soon as the command is
  /// started. Nothing can then be said about how it ended, so a backgrounded
  /// command that fails still reports success.
  [[nodiscard]] expected<void, CommandFailure>
  run_shell(std::string_view command, RunShellOptions options = {}) const;

  /// Run the commands in a file, the way tmux runs a configuration file.
  ///
  /// The server reads the file, so the path is the server's to resolve. A
  /// file it cannot read is reported rather than passed over.
  /// A control-backed Server rejects execution because the file can add an
  /// unknowable number of reply blocks; `check_file` remains available there.
  [[nodiscard]] expected<void, CommandFailure>
  source_file(const std::filesystem::path& file) const;

  /// Parse the same file and report what tmux would refuse in it, running
  /// none of it. This is how a program checks a configuration it is about to
  /// apply without applying half of it first.
  [[nodiscard]] expected<void, CommandFailure>
  check_file(const std::filesystem::path& file) const;

  /// Ask tmux to expand a format, against no target but the server itself.
  ///
  /// Unguarded, unlike the entity forms: there is no target here that could
  /// have gone away. A server kept alive with no sessions still answers its
  /// own fields, and answers the session-scoped ones with nothing — which is
  /// the truth about that server, not a failure to report.
  [[nodiscard]] expected<std::string, CommandFailure>
  expand(std::string_view format) const;

  /// Put a message on the status line of every attached client, and send it
  /// to each control client as `%message`.
  ///
  /// tmux expands the text as a format, so a `#{...}` in it is substituted
  /// rather than shown. Text built from data belongs in `escape_literal`
  /// first.
  [[nodiscard]] expected<void, CommandFailure>
  show_message(std::string_view text) const;

  /// Put text in a named buffer, replacing what was there. An empty name
  /// lets tmux choose one, which is what a caller copying without caring
  /// about the name wants.
  [[nodiscard]] expected<void, CommandFailure> set_buffer(std::string_view name,
                                                          std::string_view data) const;

  /// One object by target, for a caller holding an id or a `session:window`
  /// path that came from somewhere else. The target is resolved the way tmux
  /// resolves it, so a session target names that session's active pane and the
  /// window that pane is in. A target tmux cannot resolve is reported missing.
  [[nodiscard]] expected<Session, CommandFailure>
  session(std::string_view target) const;
  [[nodiscard]] expected<Session, CommandFailure> session(const SessionId& id) const;
  [[nodiscard]] expected<Window, CommandFailure> window(std::string_view target) const;
  [[nodiscard]] expected<Window, CommandFailure> window(const WindowId& id) const;
  [[nodiscard]] expected<Pane, CommandFailure> pane(std::string_view target) const;
  [[nodiscard]] expected<Pane, CommandFailure> pane(const PaneId& id) const;

  /// Wait until the pane `target` names produces `wanted`. For a caller holding
  /// a target rather than a `Pane` — `Pane::wait_for_text` is the same wait
  /// without the lookup. One deadline covers both: a target that will not
  /// resolve cannot spend the whole budget and leave nothing for waiting, and
  /// `WaitPath::pane_lookup` says that is what happened.
  [[nodiscard]] expected<WaitResult, CommandFailure>
  wait_for_text(std::string_view target, std::string_view wanted,
                const WaitOptions& options = {}) const;
  [[nodiscard]] expected<WaitResult, CommandFailure>
  wait_for_text(const PaneId& id, std::string_view wanted,
                const WaitOptions& options = {}) const;

  /// Created detached, and returned, because tmux prints what it made. Windows
  /// psmux rejects typed creation: concurrent creators cannot prove ownership.
  [[nodiscard]] expected<Session, CommandFailure>
  new_session(std::string_view name) const;
  [[nodiscard]] expected<Session, CommandFailure>
  new_session(NewSessionOptions options) const;

  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure>
  options(std::string_view target = {}) const;
  /// The server's own options, which are neither session nor window options
  /// and are the only ones a server without a session still has.
  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure>
  server_options() const;
  [[nodiscard]] expected<void, CommandFailure>
  set_server_option(std::string_view name, std::string_view value) const;
  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure>
  global_options() const;
  /// Sets the value every session inherits, rather than one session's own.
  [[nodiscard]] expected<void, CommandFailure>
  set_global_option(std::string_view name, std::string_view value) const;
  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure>
  hooks(std::string_view target = {}) const;

  /// The environment every new process on this server starts with.
  ///
  /// Server-global here; a session has its own. tmux keeps hidden entries
  /// apart from these, and this asks for neither `-h` nor the shell form, so
  /// what comes back is the plain listing a caller means.
  [[nodiscard]] expected<std::vector<EnvironmentEntry>, CommandFailure>
  environment() const;

  /// Bind a name. An empty value binds it to empty, which is not the same as
  /// not binding it at all.
  [[nodiscard]] expected<void, CommandFailure>
  set_environment(std::string_view name, std::string_view value) const;

  /// Forget the name, so a new process inherits whatever the tmux server
  /// itself has. This is tmux's `-u`.
  [[nodiscard]] expected<void, CommandFailure>
  unset_environment(std::string_view name) const;

  /// Keep the name and take it out of what a new process inherits — tmux's
  /// `-r`, which a listing then prints as `-NAME`. Different from forgetting
  /// it: this one is remembered, as an instruction to remove.
  [[nodiscard]] expected<void, CommandFailure>
  remove_environment(std::string_view name) const;
  /// A hook set globally is not reported by the unscoped listing, so reading it
  /// back needs the scope it was set with.
  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> global_hooks() const;
  [[nodiscard]] expected<void, CommandFailure>
  set_global_hook(std::string_view name, std::string_view command) const;

private:
  explicit Server(std::shared_ptr<const detail::Backend> backend)
      : backend_{std::move(backend)} {}

  friend Server detail::server_over(std::shared_ptr<const detail::Backend> backend);
  friend class detail::CommandCompletion;

  /// Whether this server is known to get `feature` wrong, which is what the
  /// typed surface refuses on. Distinct from `capabilities().supports`, which a
  /// caller asks about what it may rely on.
  [[nodiscard]] bool refuses(ServerFeature feature) const noexcept;

  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure>
  show(std::vector<std::string> request, std::string_view target) const;

  std::shared_ptr<const detail::Backend> backend_;
};

LIBTMUX_NAMESPACE_END
