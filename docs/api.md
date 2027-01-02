# API reference

The full surface targets tmux on POSIX. Windows uses the bounded psmux
preview documented in the project README; unsupported operations fail
before dispatch rather than approximating tmux semantics.

Generated from the headers by `scripts/docs/api_index.py`; the prose here
is the prose there. Run it with `--check` to prove this page is current.

## Headers

- [`libtmux/libtmux.hpp`](#libtmux-libtmux-hpp)
- [`libtmux/server.hpp`](#libtmux-server-hpp)
- [`libtmux/layout.hpp`](#libtmux-layout-hpp)
- [`libtmux/async.hpp`](#libtmux-async-hpp)
- [`libtmux/cancellation.hpp`](#libtmux-cancellation-hpp)
- [`libtmux/execution.hpp`](#libtmux-execution-hpp)
- [`libtmux/capabilities.hpp`](#libtmux-capabilities-hpp)
- [`libtmux/entities.hpp`](#libtmux-entities-hpp)
- [`libtmux/program.hpp`](#libtmux-program-hpp)
- [`libtmux/snapshot.hpp`](#libtmux-snapshot-hpp)
- [`libtmux/filter_expr.hpp`](#libtmux-filter-expr-hpp)
- [`libtmux/relations.hpp`](#libtmux-relations-hpp)
- [`libtmux/cardinality.hpp`](#libtmux-cardinality-hpp)
- [`libtmux/delivery.hpp`](#libtmux-delivery-hpp)
- [`libtmux/error.hpp`](#libtmux-error-hpp)
- [`libtmux/command.hpp`](#libtmux-command-hpp)
- [`libtmux/options.hpp`](#libtmux-options-hpp)
- [`libtmux/control.hpp`](#libtmux-control-hpp)
- [`libtmux/notification.hpp`](#libtmux-notification-hpp)
- [`libtmux/batch.hpp`](#libtmux-batch-hpp)
- [`libtmux/chain.hpp`](#libtmux-chain-hpp)
- [`libtmux/keys.hpp`](#libtmux-keys-hpp)
- [`libtmux/capture.hpp`](#libtmux-capture-hpp)
- [`libtmux/wait.hpp`](#libtmux-wait-hpp)
- [`libtmux/target.hpp`](#libtmux-target-hpp)
- [`libtmux/socket.hpp`](#libtmux-socket-hpp)
- [`libtmux/format.hpp`](#libtmux-format-hpp)
- [`libtmux/formatters.hpp`](#libtmux-formatters-hpp)
- [`libtmux/version.hpp`](#libtmux-version-hpp)
- [`libtmux/lowering.hpp`](#libtmux-lowering-hpp)
- [`libtmux/lowered_node.hpp`](#libtmux-lowered-node-hpp)
- [`libtmux/legacy_lookup.hpp`](#libtmux-legacy-lookup-hpp)
- [`libtmux/expected.hpp`](#libtmux-expected-hpp)
- [`libtmux/abi.hpp`](#libtmux-abi-hpp)

<a id="libtmux-libtmux-hpp"></a>
## `libtmux/libtmux.hpp`

libtmux: a typed C++ interface to tmux.  This umbrella header pulls in the dependency-free core: value types for the things tmux prints, snapshots that own what a command returned, entities projected from those snapshots, and expressions for selecting among them. Nothing here spawns a process; execution belongs to the connection type.

<a id="libtmux-server-hpp"></a>
## `libtmux/server.hpp`

The connection root.  A Server names which tmux server to talk to and how to reach it. It is a handle: copying one costs a reference count, and every entity taken from it keeps the same connection alive, so a listing outlives the Server value that produced it.  No transport type appears in this header. `run` is declared here and defined against a private backend, so an async or control-mode executor can replace that backend without changing a caller or breaking ABI.

**Symbols:**

- [`ExecutorOptions`](#libtmux-server-hpp-executoroptions)
  - [`ExecutorOptions::implementation`](#libtmux-server-hpp-executoroptions-implementation)
  - [`ExecutorOptions::socket_path`](#libtmux-server-hpp-executoroptions-socket-path)
  - [`ExecutorOptions::version`](#libtmux-server-hpp-executoroptions-version)
- [`BindKeyOptions`](#libtmux-server-hpp-bindkeyoptions)
  - [`BindKeyOptions::repeatable`](#libtmux-server-hpp-bindkeyoptions-repeatable)
- [`RunShellOptions`](#libtmux-server-hpp-runshelloptions)
  - [`RunShellOptions::background`](#libtmux-server-hpp-runshelloptions-background)
- [`ServerBuffers`](#libtmux-server-hpp-serverbuffers)
  - [`ServerBuffers::list`](#libtmux-server-hpp-serverbuffers-list)
  - [`ServerBuffers::set`](#libtmux-server-hpp-serverbuffers-set)
  - [`ServerBuffers::load`](#libtmux-server-hpp-serverbuffers-load)
  - [`ServerBuffers::save`](#libtmux-server-hpp-serverbuffers-save)
- [`ServerKeys`](#libtmux-server-hpp-serverkeys)
  - [`ServerKeys::bind`](#libtmux-server-hpp-serverkeys-bind)
  - [`ServerKeys::bind`](#libtmux-server-hpp-serverkeys-bind-2)
  - [`ServerKeys::bind`](#libtmux-server-hpp-serverkeys-bind-3)
  - [`ServerKeys::unbind`](#libtmux-server-hpp-serverkeys-unbind)
- [`ServerEnvironment`](#libtmux-server-hpp-serverenvironment)
  - [`ServerEnvironment::list`](#libtmux-server-hpp-serverenvironment-list)
  - [`ServerEnvironment::set`](#libtmux-server-hpp-serverenvironment-set)
  - [`ServerEnvironment::unset`](#libtmux-server-hpp-serverenvironment-unset)
  - [`ServerEnvironment::remove`](#libtmux-server-hpp-serverenvironment-remove)
- [`ServerOptions`](#libtmux-server-hpp-serveroptions)
  - [`ServerOptions::list`](#libtmux-server-hpp-serveroptions-list)
  - [`ServerOptions::server`](#libtmux-server-hpp-serveroptions-server)
  - [`ServerOptions::set_server`](#libtmux-server-hpp-serveroptions-set-server)
  - [`ServerOptions::global`](#libtmux-server-hpp-serveroptions-global)
  - [`ServerOptions::set_global`](#libtmux-server-hpp-serveroptions-set-global)
  - [`ServerOptions::hooks`](#libtmux-server-hpp-serveroptions-hooks)
  - [`ServerOptions::global_hooks`](#libtmux-server-hpp-serveroptions-global-hooks)
  - [`ServerOptions::set_global_hook`](#libtmux-server-hpp-serveroptions-set-global-hook)
  - [`ServerOptions::source_file`](#libtmux-server-hpp-serveroptions-source-file)
  - [`ServerOptions::check_file`](#libtmux-server-hpp-serveroptions-check-file)
- [`ServerSnapshot`](#libtmux-server-hpp-serversnapshot)
  - [`ServerSnapshot::ServerSnapshot`](#libtmux-server-hpp-serversnapshot-serversnapshot)
  - [`ServerSnapshot::sessions`](#libtmux-server-hpp-serversnapshot-sessions)
  - [`ServerSnapshot::sessions`](#libtmux-server-hpp-serversnapshot-sessions-2)
  - [`ServerSnapshot::windows`](#libtmux-server-hpp-serversnapshot-windows)
  - [`ServerSnapshot::windows`](#libtmux-server-hpp-serversnapshot-windows-2)
  - [`ServerSnapshot::panes`](#libtmux-server-hpp-serversnapshot-panes)
  - [`ServerSnapshot::panes`](#libtmux-server-hpp-serversnapshot-panes-2)
  - [`ServerSnapshot::session`](#libtmux-server-hpp-serversnapshot-session)
  - [`ServerSnapshot::window`](#libtmux-server-hpp-serversnapshot-window)
  - [`ServerSnapshot::pane`](#libtmux-server-hpp-serversnapshot-pane)
  - [`ServerSnapshot::windows_of`](#libtmux-server-hpp-serversnapshot-windows-of)
  - [`ServerSnapshot::windows_of`](#libtmux-server-hpp-serversnapshot-windows-of-2)
  - [`ServerSnapshot::panes_of`](#libtmux-server-hpp-serversnapshot-panes-of)
  - [`ServerSnapshot::panes_of`](#libtmux-server-hpp-serversnapshot-panes-of-2)
  - [`ServerSnapshot::panes_of`](#libtmux-server-hpp-serversnapshot-panes-of-3)
  - [`ServerSnapshot::panes_of`](#libtmux-server-hpp-serversnapshot-panes-of-4)
  - [`ServerSnapshot::session_of`](#libtmux-server-hpp-serversnapshot-session-of)
  - [`ServerSnapshot::session_of`](#libtmux-server-hpp-serversnapshot-session-of-2)
  - [`ServerSnapshot::window_of`](#libtmux-server-hpp-serversnapshot-window-of)
  - [`ServerSnapshot::active_window_of`](#libtmux-server-hpp-serversnapshot-active-window-of)
  - [`ServerSnapshot::active_pane_of`](#libtmux-server-hpp-serversnapshot-active-pane-of)
  - [`ServerSnapshot::active_pane_of`](#libtmux-server-hpp-serversnapshot-active-pane-of-2)
- [`Server`](#libtmux-server-hpp-server)
  - [`Server::at_socket_path`](#libtmux-server-hpp-server-at-socket-path)
  - [`Server::at_socket_path`](#libtmux-server-hpp-server-at-socket-path-2)
  - [`Server::at_socket_name`](#libtmux-server-hpp-server-at-socket-name)
  - [`Server::startable_at_socket_path`](#libtmux-server-hpp-server-startable-at-socket-path)
  - [`Server::startable_at_socket_path`](#libtmux-server-hpp-server-startable-at-socket-path-2)
  - [`Server::startable_at_socket_name`](#libtmux-server-hpp-server-startable-at-socket-name)
  - [`Server::startable_at_default`](#libtmux-server-hpp-server-startable-at-default)
  - [`Server::from_env`](#libtmux-server-hpp-server-from-env)
  - [`Server::at_default`](#libtmux-server-hpp-server-at-default)
  - [`Server::over`](#libtmux-server-hpp-server-over)
  - [`Server::capabilities`](#libtmux-server-hpp-server-capabilities)
  - [`Server::available`](#libtmux-server-hpp-server-available)
  - [`Server::socket_path`](#libtmux-server-hpp-server-socket-path)
  - [`Server::socket_path`](#libtmux-server-hpp-server-socket-path-2)
  - [`Server::run`](#libtmux-server-hpp-server-run)
  - [`Server::try_submit`](#libtmux-server-hpp-server-try-submit)
  - [`Server::run_batch`](#libtmux-server-hpp-server-run-batch)
  - [`Server::run_chain`](#libtmux-server-hpp-server-run-chain)
  - [`Server::control`](#libtmux-server-hpp-server-control)
  - [`Server::control`](#libtmux-server-hpp-server-control-2)
  - [`Server::control_with_options`](#libtmux-server-hpp-server-control-with-options)
  - [`Server::control_with_options`](#libtmux-server-hpp-server-control-with-options-2)
  - [`Server::over_control`](#libtmux-server-hpp-server-over-control)
  - [`Server::over_control`](#libtmux-server-hpp-server-over-control-2)
  - [`Server::tmux_version`](#libtmux-server-hpp-server-tmux-version)
  - [`Server::check_release`](#libtmux-server-hpp-server-check-release)
  - [`Server::validate_layouts`](#libtmux-server-hpp-server-validate-layouts)
  - [`Server::is_alive`](#libtmux-server-hpp-server-is-alive)
  - [`Server::check_alive`](#libtmux-server-hpp-server-check-alive)
  - [`Server::kill`](#libtmux-server-hpp-server-kill)
  - [`Server::kill_on_exit`](#libtmux-server-hpp-server-kill-on-exit)
  - [`Server::sessions`](#libtmux-server-hpp-server-sessions)
  - [`Server::windows`](#libtmux-server-hpp-server-windows)
  - [`Server::panes`](#libtmux-server-hpp-server-panes)
  - [`Server::clients`](#libtmux-server-hpp-server-clients)
  - [`Server::snapshot`](#libtmux-server-hpp-server-snapshot)
  - [`Server::wait_for`](#libtmux-server-hpp-server-wait-for)
  - [`Server::signal`](#libtmux-server-hpp-server-signal)
  - [`Server::commands`](#libtmux-server-hpp-server-commands)
  - [`Server::buffers`](#libtmux-server-hpp-server-buffers)
  - [`Server::keys`](#libtmux-server-hpp-server-keys)
  - [`Server::environment`](#libtmux-server-hpp-server-environment)
  - [`Server::options`](#libtmux-server-hpp-server-options)
  - [`Server::run_shell`](#libtmux-server-hpp-server-run-shell)
  - [`Server::expand`](#libtmux-server-hpp-server-expand)
  - [`Server::show_message`](#libtmux-server-hpp-server-show-message)
  - [`Server::session`](#libtmux-server-hpp-server-session)
  - [`Server::session`](#libtmux-server-hpp-server-session-2)
  - [`Server::window`](#libtmux-server-hpp-server-window)
  - [`Server::window`](#libtmux-server-hpp-server-window-2)
  - [`Server::pane`](#libtmux-server-hpp-server-pane)
  - [`Server::pane`](#libtmux-server-hpp-server-pane-2)
  - [`Server::wait_for_text`](#libtmux-server-hpp-server-wait-for-text)
  - [`Server::wait_for_text`](#libtmux-server-hpp-server-wait-for-text-2)
  - [`Server::new_session`](#libtmux-server-hpp-server-new-session)
  - [`Server::new_session`](#libtmux-server-hpp-server-new-session-2)
  - [`Server::run_program`](#libtmux-server-hpp-server-run-program)
  - [`Server::run_program`](#libtmux-server-hpp-server-run-program-2)
- [`ServerGuard`](#libtmux-server-hpp-serverguard)
  - [`ServerGuard::ServerGuard`](#libtmux-server-hpp-serverguard-serverguard)
  - [`ServerGuard::ServerGuard`](#libtmux-server-hpp-serverguard-serverguard-2)
  - [`ServerGuard::ServerGuard`](#libtmux-server-hpp-serverguard-serverguard-3)
  - [`ServerGuard::operator=`](#libtmux-server-hpp-serverguard-operator)
  - [`ServerGuard::ServerGuard`](#libtmux-server-hpp-serverguard-serverguard-4)
  - [`ServerGuard::operator=`](#libtmux-server-hpp-serverguard-operator-2)
  - [`ServerGuard::~ServerGuard`](#libtmux-server-hpp-serverguard-serverguard-5)
  - [`ServerGuard::armed`](#libtmux-server-hpp-serverguard-armed)
  - [`ServerGuard::operatorbool`](#libtmux-server-hpp-serverguard-operatorbool)
  - [`ServerGuard::server`](#libtmux-server-hpp-serverguard-server)
  - [`ServerGuard::server`](#libtmux-server-hpp-serverguard-server-2)
  - [`ServerGuard::release`](#libtmux-server-hpp-serverguard-release)
  - [`ServerGuard::kill_now`](#libtmux-server-hpp-serverguard-kill-now)
- [`Free symbols`](#libtmux-server-hpp-free-symbols)
  - [`kill_on_exit`](#libtmux-server-hpp-free-symbols-kill-on-exit)

<a id="libtmux-server-hpp-executoroptions"></a>
### `ExecutorOptions`

What a caller-supplied transport tells the library about itself.  `implementation` answers what a caller may rely on, and only that. Leaving it `unknown` makes `capabilities().supports(...)` answer no for every feature — the library will not promise what it cannot recognise — but it does not stop a typed call: `refuses` asks a separate question from `supports` rather than its negation, so that a transport reaching a real tmux is not blocked for being unfamiliar. Name `tmux` when the executor really does reach a POSIX tmux server, so a caller asking what it may rely on gets a useful answer.

```cpp
struct ExecutorOptions;
```

<a id="libtmux-server-hpp-executoroptions-implementation"></a>
#### `ExecutorOptions::implementation`

```cpp
ServerImplementation implementation{ServerImplementation::unknown};
```

<a id="libtmux-server-hpp-executoroptions-socket-path"></a>
#### `ExecutorOptions::socket_path`

```cpp
std::string socket_path{};
```
What `Server::socket_path()` reports. Informational; the library never resolves it, because the executor has already decided where it is talking.

<a id="libtmux-server-hpp-executoroptions-version"></a>
#### `ExecutorOptions::version`

```cpp
std::optional<Version> version{};
```
The tmux this transport speaks to. Absent asks the executor by running `-V`, which a transport that only speaks tmux subcommands cannot answer — such an executor names the version here instead.

<a id="libtmux-server-hpp-bindkeyoptions"></a>
### `BindKeyOptions`

Options for `ServerKeys::bind()`.

```cpp
struct BindKeyOptions;
```

<a id="libtmux-server-hpp-bindkeyoptions-repeatable"></a>
#### `BindKeyOptions::repeatable`

```cpp
bool repeatable{false};
```
Let the key repeat without pressing the prefix again (`bind-key -r`).

<a id="libtmux-server-hpp-runshelloptions"></a>
### `RunShellOptions`

Options for `Server::run_shell()`.

```cpp
struct RunShellOptions;
```

<a id="libtmux-server-hpp-runshelloptions-background"></a>
#### `RunShellOptions::background`

```cpp
bool background{false};
```
Return once started (`run-shell -b`). Exit status is not observed.

<a id="libtmux-server-hpp-serverbuffers"></a>
### `ServerBuffers`

Paste buffer operations scoped to one `Server` connection.

```cpp
class ServerBuffers final;
```

<a id="libtmux-server-hpp-serverbuffers-list"></a>
#### `ServerBuffers::list`

```cpp
[[nodiscard]] expected<std::vector<Buffer>, CommandFailure> list() const;
```
The server's cut buffers, newest first as tmux orders them.

<a id="libtmux-server-hpp-serverbuffers-set"></a>
#### `ServerBuffers::set`

```cpp
[[nodiscard]] expected<void, CommandFailure> set(std::string_view name, std::string_view data) const;
```
Put text in a named buffer, replacing what was there. An empty name lets tmux choose one.

<a id="libtmux-server-hpp-serverbuffers-load"></a>
#### `ServerBuffers::load`

```cpp
[[nodiscard]] expected<void, CommandFailure> load(std::string_view name, const std::filesystem::path& from) const;
```
Read a file into a named buffer without interpreting its bytes. tmux resolves `from`, including format expressions, `~/` and relative paths.

<a id="libtmux-server-hpp-serverbuffers-save"></a>
#### `ServerBuffers::save`

```cpp
[[nodiscard]] expected<void, CommandFailure> save(std::string_view name, const std::filesystem::path& to) const;
```
Save a buffer to a literal path on this process's filesystem. POSIX only. A new file starts with mode `0600` reduced by the umask; an existing regular file keeps its mode and is truncated.

<a id="libtmux-server-hpp-serverkeys"></a>
### `ServerKeys`

Key-binding operations scoped to one `Server` connection.

```cpp
class ServerKeys final;
```

<a id="libtmux-server-hpp-serverkeys-bind"></a>
#### `ServerKeys::bind`

```cpp
[[nodiscard]] expected<void, CommandFailure> bind(std::string_view table, std::string_view key, std::span<const std::string_view> command, BindKeyOptions options = {}) const;
```
Bind a key in a key table. Command words are passed as argv. Table names containing whitespace are refused so `list-keys` stays unambiguous.

<a id="libtmux-server-hpp-serverkeys-bind-2"></a>
#### `ServerKeys::bind`

```cpp
[[nodiscard]] expected<void, CommandFailure> bind(std::string_view table, std::string_view key, std::initializer_list<std::string_view> command, BindKeyOptions options = {}) const;
```

<a id="libtmux-server-hpp-serverkeys-bind-3"></a>
#### `ServerKeys::bind`

```cpp
[[nodiscard]] expected<void, CommandFailure> bind(std::string_view table, std::string_view key, std::span<const std::string> command, BindKeyOptions options = {}) const;
```

<a id="libtmux-server-hpp-serverkeys-unbind"></a>
#### `ServerKeys::unbind`

```cpp
[[nodiscard]] expected<void, CommandFailure> unbind(std::string_view table, std::string_view key) const;
```
Unbind a key in a key table. Unbinding an absent key succeeds; unbinding in a table that does not exist is refused.

<a id="libtmux-server-hpp-serverenvironment"></a>
### `ServerEnvironment`

Server-global environment operations scoped to one `Server` connection. Calls are not capability-checked on psmux.

```cpp
class ServerEnvironment final;
```

<a id="libtmux-server-hpp-serverenvironment-list"></a>
#### `ServerEnvironment::list`

```cpp
[[nodiscard]] expected<std::vector<EnvironmentEntry>, CommandFailure> list() const;
```
The global environment every new process on this server starts with.

<a id="libtmux-server-hpp-serverenvironment-set"></a>
#### `ServerEnvironment::set`

```cpp
[[nodiscard]] expected<void, CommandFailure> set(std::string_view name, std::string_view value) const;
```
Bind a name. An empty value binds it to empty.

<a id="libtmux-server-hpp-serverenvironment-unset"></a>
#### `ServerEnvironment::unset`

```cpp
[[nodiscard]] expected<void, CommandFailure> unset(std::string_view name) const;
```
Forget the name (`set-environment -g -u`).

<a id="libtmux-server-hpp-serverenvironment-remove"></a>
#### `ServerEnvironment::remove`

```cpp
[[nodiscard]] expected<void, CommandFailure> remove(std::string_view name) const;
```
Keep the name and remove it from inherited child environments (`set-environment -g -r`).

<a id="libtmux-server-hpp-serveroptions"></a>
### `ServerOptions`

Option, hook, and configuration-file operations scoped to one `Server` connection.

```cpp
class ServerOptions final;
```

<a id="libtmux-server-hpp-serveroptions-list"></a>
#### `ServerOptions::list`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> list(std::string_view target = {}) const;
```

<a id="libtmux-server-hpp-serveroptions-server"></a>
#### `ServerOptions::server`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> server() const;
```

<a id="libtmux-server-hpp-serveroptions-set-server"></a>
#### `ServerOptions::set_server`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_server(std::string_view name, std::string_view value) const;
```

<a id="libtmux-server-hpp-serveroptions-global"></a>
#### `ServerOptions::global`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> global() const;
```

<a id="libtmux-server-hpp-serveroptions-set-global"></a>
#### `ServerOptions::set_global`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_global(std::string_view name, std::string_view value) const;
```

<a id="libtmux-server-hpp-serveroptions-hooks"></a>
#### `ServerOptions::hooks`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> hooks(std::string_view target = {}) const;
```

<a id="libtmux-server-hpp-serveroptions-global-hooks"></a>
#### `ServerOptions::global_hooks`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> global_hooks() const;
```

<a id="libtmux-server-hpp-serveroptions-set-global-hook"></a>
#### `ServerOptions::set_global_hook`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_global_hook(std::string_view name, std::string_view command) const;
```

<a id="libtmux-server-hpp-serveroptions-source-file"></a>
#### `ServerOptions::source_file`

```cpp
[[nodiscard]] expected<void, CommandFailure> source_file(const std::filesystem::path& file) const;
```
Run the commands in a configuration file on the server. Control-backed servers reject execution; use `check_file()` there.

<a id="libtmux-server-hpp-serveroptions-check-file"></a>
#### `ServerOptions::check_file`

```cpp
[[nodiscard]] expected<void, CommandFailure> check_file(const std::filesystem::path& file) const;
```
Parse a configuration file and report errors without running it.

<a id="libtmux-server-hpp-serversnapshot"></a>
### `ServerSnapshot`

Separate in-memory listings of sessions, windows, and panes for local navigation without per-hop tmux commands.  `Server::snapshot()` issues three separate listings (`sessions()`, `windows()`, `panes()`), so concurrent server changes between calls can leave an entity without a matching parent or child. On Windows psmux, `windows()` and `panes()` also run per-session queries.

```cpp
class ServerSnapshot final;
```

<a id="libtmux-server-hpp-serversnapshot-serversnapshot"></a>
#### `ServerSnapshot::ServerSnapshot`

```cpp
ServerSnapshot(std::vector<Session> sessions, std::vector<Window> windows, std::vector<Pane> panes) noexcept;
```

<a id="libtmux-server-hpp-serversnapshot-sessions"></a>
#### `ServerSnapshot::sessions`

```cpp
panes_{std::move(panes)} {} [[nodiscard]] std::span<const Session> sessions() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-server-hpp-serversnapshot-sessions-2"></a>
#### `ServerSnapshot::sessions`

```cpp
std::span<const Session> sessions() const&& = LIBTMUX_DELETED("keep the ServerSnapshot alive while borrowing sessions()");
```

<a id="libtmux-server-hpp-serversnapshot-windows"></a>
#### `ServerSnapshot::windows`

```cpp
[[nodiscard]] std::span<const Window> windows() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-server-hpp-serversnapshot-windows-2"></a>
#### `ServerSnapshot::windows`

```cpp
std::span<const Window> windows() const&& = LIBTMUX_DELETED("keep the ServerSnapshot alive while borrowing windows()");
```

<a id="libtmux-server-hpp-serversnapshot-panes"></a>
#### `ServerSnapshot::panes`

```cpp
[[nodiscard]] std::span<const Pane> panes() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-server-hpp-serversnapshot-panes-2"></a>
#### `ServerSnapshot::panes`

```cpp
std::span<const Pane> panes() const&& = LIBTMUX_DELETED("keep the ServerSnapshot alive while borrowing panes()");
```

<a id="libtmux-server-hpp-serversnapshot-session"></a>
#### `ServerSnapshot::session`

```cpp
[[nodiscard]] std::optional<Session> session(const SessionId& id) const;
```

<a id="libtmux-server-hpp-serversnapshot-window"></a>
#### `ServerSnapshot::window`

```cpp
[[nodiscard]] std::optional<Window> window(const WindowId& id) const;
```
Returns the first matching window. A window linked into several sessions appears once per session; use `windows_of()` or `window_of()` when session scope matters.

<a id="libtmux-server-hpp-serversnapshot-pane"></a>
#### `ServerSnapshot::pane`

```cpp
[[nodiscard]] std::optional<Pane> pane(const PaneId& id) const;
```
Returns the first matching pane. A pane in a linked window appears once per session; use `panes_of(const Window&)` when session scope matters.

<a id="libtmux-server-hpp-serversnapshot-windows-of"></a>
#### `ServerSnapshot::windows_of`

```cpp
[[nodiscard]] std::vector<Window> windows_of(const Session& session) const;
```

<a id="libtmux-server-hpp-serversnapshot-windows-of-2"></a>
#### `ServerSnapshot::windows_of`

```cpp
[[nodiscard]] std::vector<Window> windows_of(const SessionId& session_id) const;
```

<a id="libtmux-server-hpp-serversnapshot-panes-of"></a>
#### `ServerSnapshot::panes_of`

```cpp
[[nodiscard]] std::vector<Pane> panes_of(const Session& session) const;
```

<a id="libtmux-server-hpp-serversnapshot-panes-of-2"></a>
#### `ServerSnapshot::panes_of`

```cpp
[[nodiscard]] std::vector<Pane> panes_of(const SessionId& session_id) const;
```

<a id="libtmux-server-hpp-serversnapshot-panes-of-3"></a>
#### `ServerSnapshot::panes_of`

```cpp
[[nodiscard]] std::vector<Pane> panes_of(const Window& window) const;
```

<a id="libtmux-server-hpp-serversnapshot-panes-of-4"></a>
#### `ServerSnapshot::panes_of`

```cpp
[[nodiscard]] std::vector<Pane> panes_of(const WindowId& window_id) const;
```
Matches by window id across every session; a window linked into several sessions returns one entry per link. Use `panes_of(const Window&)` to restrict to one session.

<a id="libtmux-server-hpp-serversnapshot-session-of"></a>
#### `ServerSnapshot::session_of`

```cpp
[[nodiscard]] std::optional<Session> session_of(const Window& window) const;
```

<a id="libtmux-server-hpp-serversnapshot-session-of-2"></a>
#### `ServerSnapshot::session_of`

```cpp
[[nodiscard]] std::optional<Session> session_of(const Pane& pane) const;
```

<a id="libtmux-server-hpp-serversnapshot-window-of"></a>
#### `ServerSnapshot::window_of`

```cpp
[[nodiscard]] std::optional<Window> window_of(const Pane& pane) const;
```

<a id="libtmux-server-hpp-serversnapshot-active-window-of"></a>
#### `ServerSnapshot::active_window_of`

```cpp
[[nodiscard]] std::optional<Window> active_window_of(const Session& session) const;
```

<a id="libtmux-server-hpp-serversnapshot-active-pane-of"></a>
#### `ServerSnapshot::active_pane_of`

```cpp
[[nodiscard]] std::optional<Pane> active_pane_of(const Session& session) const;
```

<a id="libtmux-server-hpp-serversnapshot-active-pane-of-2"></a>
#### `ServerSnapshot::active_pane_of`

```cpp
[[nodiscard]] std::optional<Pane> active_pane_of(const Window& window) const;
```

<a id="libtmux-server-hpp-server"></a>
### `Server`

Handle to one tmux server, addressed by socket or custom executor.  Copying a `Server` copies a reference count; entities and sub-handles (`buffers()`, `keys()`, `environment()`, `options()`) share the same connection and may outlive the `Server` value. The connection is fixed at construction, so `Server` values are safe to copy between threads.  Ordinary factories never start an absent daemon; only `startable_*` handles do. Except for `is_alive()`, calls that reach tmux return `expected<..., CommandFailure>` (`ProtocolError` on `control()` and `control_with_options()`, `LayoutFailure` on `validate_layouts()`) and do not throw to report tmux failures. Use `snapshot()` to capture sessions, windows, and panes once for local navigation, and `kill_on_exit()` for scoped server teardown.

```cpp
class Server;
```

<a id="libtmux-server-hpp-server-at-socket-path"></a>
#### `Server::at_socket_path`

```cpp
[[nodiscard]] static expected<Server, CommandFailure> at_socket_path(std::string_view path, CommandObserver observer = {}, ExecutionPolicy policy = {});
```
`-S path`: the socket file, used verbatim.  These report `CommandFailure`, the same type every other call reports, rather than the `SocketError` the argument builders use: a factory that failed differently is a factory nothing can be chained onto. The reason a selector was rejected is in the diagnostic, and `socket_path_arguments` still returns the enum for a caller that wants to branch on it.  An observer, if given, is told about every command this server runs. It is fixed at construction because the connection is immutable afterwards, and that is what makes a Server safe to copy between threads. The policy is fixed for the same reason, and says what a call gets when it names no timeout or limit of its own.

<a id="libtmux-server-hpp-server-at-socket-path-2"></a>
#### `Server::at_socket_path`

```cpp
template <typename Path> requires std::same_as<std::remove_cvref_t<Path>, std::filesystem::path> [[nodiscard]] static expected<Server, CommandFailure> at_socket_path(Path&& path, CommandObserver observer = {}, ExecutionPolicy policy = {});
```
Uses native path bytes on POSIX and UTF-8 on Windows. The exact path constraint keeps string and string-literal calls unambiguous.

<a id="libtmux-server-hpp-server-at-socket-name"></a>
#### `Server::at_socket_name`

```cpp
[[nodiscard]] static expected<Server, CommandFailure> at_socket_name(std::string_view name, CommandObserver observer = {}, ExecutionPolicy policy = {});
```
`-L name`: resolved under tmux's socket directory, as the tmux flag does.

<a id="libtmux-server-hpp-server-startable-at-socket-path"></a>
#### `Server::startable_at_socket_path`

```cpp
[[nodiscard]] static expected<Server, CommandFailure> startable_at_socket_path(std::string_view path, std::optional<std::filesystem::path> configuration, CommandObserver observer = {}, ExecutionPolicy policy = {});
```
A socket handle that may create an absent server on its first `new_session` call or an explicit `run({"start-server"})`. `configuration` is passed to tmux as `-f`; absent preserves tmux's user configuration. Every other call remains no-start while the socket is absent. The selector and configuration are frozen in the handle, and concurrent first-session calls are serialized.

<a id="libtmux-server-hpp-server-startable-at-socket-path-2"></a>
#### `Server::startable_at_socket_path`

```cpp
template <typename Path> requires std::same_as<std::remove_cvref_t<Path>, std::filesystem::path> [[nodiscard]] static expected<Server, CommandFailure> startable_at_socket_path(Path&& path, std::optional<std::filesystem::path> configuration, CommandObserver observer = {}, ExecutionPolicy policy = {});
```

<a id="libtmux-server-hpp-server-startable-at-socket-name"></a>
#### `Server::startable_at_socket_name`

```cpp
[[nodiscard]] static expected<Server, CommandFailure> startable_at_socket_name(std::string_view name, std::optional<std::filesystem::path> configuration, CommandObserver observer = {}, ExecutionPolicy policy = {});
```

<a id="libtmux-server-hpp-server-startable-at-default"></a>
#### `Server::startable_at_default`

```cpp
[[nodiscard]] static expected<Server, CommandFailure> startable_at_default(std::optional<std::filesystem::path> configuration, CommandObserver observer = {}, ExecutionPolicy policy = {});
```
`at_default()`, for a handle that may create an absent server. The selection is the same, and so is what a variable that cannot be used reports.

<a id="libtmux-server-hpp-server-from-env"></a>
#### `Server::from_env`

```cpp
[[nodiscard]] static expected<Server, CommandFailure> from_env(CommandObserver observer = {}, ExecutionPolicy policy = {});
```
The server this process is running inside.  tmux exports `TMUX` to everything it starts, as `<socket path>,<server pid>,<session id>`. Only the socket path is read: the session id is stale the moment a pane moves, and a `#()` job carries no session at all — so a caller who wants the session asks tmux, rather than trusting what it inherited.

<a id="libtmux-server-hpp-server-at-default"></a>
#### `Server::at_default`

```cpp
[[nodiscard]] static expected<Server, CommandFailure> at_default(CommandObserver observer = {}, ExecutionPolicy policy = {});
```
The server a bare `tmux` command reaches from this process, unless the environment names another: the one a person means when they say "my tmux".  `LIBTMUX_SOCKET_PATH` selects a socket path (`-S`), else `LIBTMUX_SOCKET` a socket name (`-L`); `socket_from_environment()` has the rules for both set, for a blank value and for the diagnostic. With neither set the handle names no socket and tmux picks the server: the one `TMUX` names inside a tmux pane, and the default socket under `TMUX_TMPDIR` elsewhere. Either way `socket_path()` reports the server the commands reach. A variable that cannot be used fails with the variable named and its value left out; `at_socket_path()` and `at_socket_name()` read neither variable.

<a id="libtmux-server-hpp-server-over"></a>
#### `Server::over`

```cpp
[[nodiscard]] static expected<Server, CommandFailure> over(std::shared_ptr<const CommandExecutor> executor, ExecutorOptions options = {}, CommandObserver observer = {}, ExecutionPolicy policy = {});
```
A Server over a transport the caller supplies.  The executor answers one command; the library keeps session routing, batching, attach preparation, and capability checks on its own side.

<a id="libtmux-server-hpp-server-capabilities"></a>
#### `Server::capabilities`

```cpp
[[nodiscard]] ServerCapabilities capabilities() const noexcept;
```
The local backend contract; no command runs. It never reads the tmux release, which `available()` does. `tmux_version()` separately queries the executable or the connected control server.

<a id="libtmux-server-hpp-server-available"></a>
#### `Server::available`

```cpp
[[nodiscard]] expected<bool, CommandFailure> available(ServerFeature feature) const;
```
Whether the tmux this handle reaches provides `feature`: what `capabilities().supports(feature)` says, and for a feature that needs a tmux release, that release too.  `ServerFeature::control_mode` needs one. This answers `false` exactly where `control()`, `control_with_options()`, `over_control()` and `Connection::connect` refuse the daemon for its release, because the answer and the refusal read one release table. `true` means the release does not stand in the way, not that a daemon is listening.  The release is read as `tmux_version()` reads it: the daemon's when one answers, otherwise the executable's, and `ExecutorOptions::version` when the transport declares one. This may invoke tmux, so the call can fail, with the failure `tmux_version()` reports. A backend that settles the answer alone runs nothing: `false` for psmux and for an implementation nobody recognises, `true` for a feature with no release floor.

<a id="libtmux-server-hpp-server-socket-path"></a>
#### `Server::socket_path`

```cpp
[[nodiscard]] std::string_view socket_path() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
The resolved path pinned by this handle, including a startable path whose server has not been created yet. Empty only when the backend has no socket path representation.

<a id="libtmux-server-hpp-server-socket-path-2"></a>
#### `Server::socket_path`

```cpp
std::string_view socket_path() const&& = LIBTMUX_DELETED("keep the Server alive while using its socket_path()");
```

<a id="libtmux-server-hpp-server-run"></a>
#### `Server::run`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> run(const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout = {}, std::optional<std::size_t> output_limit = {}) const;
```
Run one command and return its standard output.  The timeout still rides on the call: how long a caller will wait is a property of what they asked for, and listing sessions does not share a deadline with attaching a client. Unset takes the server's `ExecutionPolicy`, which is thirty seconds rather than forever — a floor, not a guess at what this particular command needs. `output_limit` bounds how much of tmux's answer this call will hold. Past it the command reports `truncated` rather than returning a prefix that reads like a complete answer. Unset uses the package default, which is ample for every listing and can be too small for a long scrollback.  The version probe, control writer and command share the caller's time budget. If the budget expires before dispatch, the call reports `timeout` and `delivery == not_started`. A custom executor receives the remaining time and controls how long its own work takes.

<a id="libtmux-server-hpp-server-try-submit"></a>
#### `Server::try_submit`

```cpp
[[nodiscard]] expected<CommandOperation, CommandFailure> try_submit(CommandRuntime& runtime, CommandRequest command, std::optional<std::chrono::milliseconds> timeout = {}, std::optional<std::size_t> output_limit = {}) const;
```
Admit one command to an explicit bounded runtime without waiting for it. A refusal before admission is returned here; an admitted command carries every later transport or tmux failure in its operation.  Admission does not wait for a slot, but the daemon's release is asked before it. A submission to an endpoint whose daemon has not answered yet can block the calling thread on that probe. The probe and the command share one deadline, read when this is called: the command's timeout is what the probe left. An empty command is a validation error.

<a id="libtmux-server-hpp-server-run-batch"></a>
#### `Server::run_batch`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> run_batch(const CommandBatch& batch) const;
```
Run several commands in one invocation. tmux runs a batch fail-fast, so a failed batch is partially applied rather than rolled back, and one exit status covers the group, so tmux does not identify which member failed.

<a id="libtmux-server-hpp-server-run-chain"></a>
#### `Server::run_chain`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> run_chain(const Chain& chain) const;
```
Run a chain. A chain that failed validation never reaches tmux, and says which step was wrong rather than surfacing a tmux message about it.

<a id="libtmux-server-hpp-server-control"></a>
#### `Server::control`

```cpp
[[nodiscard]] expected<Connection, ProtocolError> control(std::string_view session) const;
```
Open a control-mode connection to one session.  This is the streaming half of the transport: a control connection stays open, exposes guarded reply blocks in wire order, and delivers events outside those blocks. The synchronous surface above is unaffected — a caller who never opens one never pays for it. A guarded block is not a final result for commands whose work tmux completes asynchronously.  Fails with `ProtocolError`, not `CommandFailure`, because that is what the `Connection` it returns speaks: an error type here that the value's own surface does not use would make the doorway disagree with the room.

<a id="libtmux-server-hpp-server-control-2"></a>
#### `Server::control`

```cpp
[[nodiscard]] expected<Connection, ProtocolError> control(const SessionId& session) const;
```

<a id="libtmux-server-hpp-server-control-with-options"></a>
#### `Server::control_with_options`

```cpp
[[nodiscard]] expected<Connection, ProtocolError> control_with_options(std::string_view session, ConnectionOptions options) const;
```
The Server supplies the socket and `session` supplies the session name; every other connection option is kept, including pane output policy. `session` matches its exact tmux session name even when it holds a "." or ":", which would otherwise be split as a window or pane target.

<a id="libtmux-server-hpp-server-control-with-options-2"></a>
#### `Server::control_with_options`

```cpp
[[nodiscard]] expected<Connection, ProtocolError> control_with_options(const SessionId& session, ConnectionOptions options) const;
```

<a id="libtmux-server-hpp-server-over-control"></a>
#### `Server::over_control`

```cpp
[[nodiscard]] expected<Server, CommandFailure> over_control(std::string_view session, std::size_t connections = 1) const;
```
A Server whose commands travel over held-open control clients attached to `session`, rather than one launched process each.  Only where that gives the same answer. tmux can end a command's guarded block before the command has finished, so a command goes over the wire only if the typed surface issues it and tmux cannot defer it as sent — `split-window` without `-I` or `-W`, `display-message` without `-I`, the listings, and the other allow-listed commands checked against tmux's `CMD_RETURN_WAIT`. Anything else launches, as it would from this Server: a deferring command, one that acts on the client itself, an alias or an abbreviation this cannot see through. A failure reads as the same `CommandFailure` a launch would give.  `connections` spreads commands over that many clients. One is enough for most callers — a connection already carries concurrent requests — and each extra client is attached to `session` and shows in `clients()`.  A command with no target resolves against the control client's session rather than the most recently used one. The typed surface always names a target; a caller passing raw commands through `run` should too. Fails with `CommandFailure`, preserving `DeliveryStatus` from control attach and distinguishing `FailureKind::validation` from `FailureKind::unsupported`.

<a id="libtmux-server-hpp-server-over-control-2"></a>
#### `Server::over_control`

```cpp
[[nodiscard]] expected<Server, CommandFailure> over_control(const SessionId& session, std::size_t connections = 1) const;
```

<a id="libtmux-server-hpp-server-tmux-version"></a>
#### `Server::tmux_version`

```cpp
[[nodiscard]] expected<Version, CommandFailure> tmux_version() const;
```
The release behind this handle: the daemon's when one answers, and otherwise the executable that would start one, read with `tmux -V`. A release below the floor is reported here, not refused; the commands are what refuse it. The call uses this Server's execution policy.

<a id="libtmux-server-hpp-server-check-release"></a>
#### `Server::check_release`

```cpp
[[nodiscard]] expected<void, CommandFailure> check_release() const;
```
Refuse a tmux below the floor exactly as the first command to this endpoint would, and send nothing. The daemon is asked when one answers, and otherwise the executable that would start one. For a caller that launches tmux itself, which this library cannot check. A refusal is `FailureKind::unsupported` with `DeliveryStatus::not_started`.

<a id="libtmux-server-hpp-server-validate-layouts"></a>
#### `Server::validate_layouts`

```cpp
[[nodiscard]] expected<void, LayoutFailure> validate_layouts(std::span<const LayoutRequest> layouts) const;
```
Validate the complete batch's syntax before any I/O, then ask for the release once for version-dependent names or v2 JSON layouts: the daemon's when one answers, otherwise the executable's. No layout is applied.

<a id="libtmux-server-hpp-server-is-alive"></a>
#### `Server::is_alive`

```cpp
[[nodiscard]] bool is_alive(std::chrono::milliseconds timeout = std::chrono::seconds{ 5}) const;
```
Whether a server is answering on this socket. False covers every reason — no server, no socket, a tmux that would not run — because a caller who only wants to know whether to start one does not need to tell them apart.  Bounded by default: the one call whose whole job is answering "can I reach this" must not be the call that hangs. A stalled socket or a stopped server answers no, in time, rather than never.

<a id="libtmux-server-hpp-server-check-alive"></a>
#### `Server::check_alive`

```cpp
[[nodiscard]] expected<void, CommandFailure> check_alive(std::chrono::milliseconds timeout = std::chrono::seconds{5}) const;
```
The same question, keeping why the answer was no.

<a id="libtmux-server-hpp-server-kill"></a>
#### `Server::kill`

```cpp
[[nodiscard]] expected<void, CommandFailure> kill() const;
```
End the server and everything in it.

<a id="libtmux-server-hpp-server-kill-on-exit"></a>
#### `Server::kill_on_exit`

```cpp
[[nodiscard]] ServerGuard kill_on_exit() const noexcept;
```
Move-only RAII guard that calls `kill()` on destruction unless released.

<a id="libtmux-server-hpp-server-sessions"></a>
#### `Server::sessions`

```cpp
[[nodiscard]] expected<std::vector<Session>, CommandFailure> sessions() const;
```
One snapshot each. Iterating or filtering the result never reaches tmux again; taking a current view means calling these again.

<a id="libtmux-server-hpp-server-windows"></a>
#### `Server::windows`

```cpp
[[nodiscard]] expected<std::vector<Window>, CommandFailure> windows() const;
```
tmux scopes window and pane listings to the current session unless asked for every one, so `-a` is part of the request rather than a caller's responsibility to remember.

<a id="libtmux-server-hpp-server-panes"></a>
#### `Server::panes`

```cpp
[[nodiscard]] expected<std::vector<Pane>, CommandFailure> panes() const;
```

<a id="libtmux-server-hpp-server-clients"></a>
#### `Server::clients`

```cpp
[[nodiscard]] expected<std::vector<Client>, CommandFailure> clients() const;
```

<a id="libtmux-server-hpp-server-snapshot"></a>
#### `Server::snapshot`

```cpp
[[nodiscard]] expected<ServerSnapshot, CommandFailure> snapshot() const;
```
Capture sessions, windows, and panes into one snapshot for local navigation without N+1 tmux commands.

<a id="libtmux-server-hpp-server-wait-for"></a>
#### `Server::wait_for`

```cpp
[[nodiscard]] expected<void, CommandFailure> wait_for(std::string_view channel, std::optional<std::chrono::milliseconds> timeout = {}) const;
```
Block until someone signals this channel, or the deadline passes.  tmux latches a signal: one sent while nobody is waiting satisfies the next wait rather than being lost. That makes signal-before-wait safe, and it also means a stale signal can release a later waiter, so a channel is worth naming for one exchange rather than reusing.  A server that dies under a waiter makes tmux exit zero, which is indistinguishable from being signalled — a caller would carry on as though the other side had spoken. This reports that as a failure instead, which is the reason to prefer it over running the command.  Omitting `timeout` waits with no deadline: if the channel is never signalled, this call never returns. Waiting is the whole point of the request, so that is deliberate rather than a gap — pass a timeout to bound it.

<a id="libtmux-server-hpp-server-signal"></a>
#### `Server::signal`

```cpp
[[nodiscard]] expected<void, CommandFailure> signal(std::string_view channel) const;
```
Release whoever is waiting on the channel, or latch it for whoever waits next.

<a id="libtmux-server-hpp-server-commands"></a>
#### `Server::commands`

```cpp
[[nodiscard]] expected<std::vector<Command>, CommandFailure> commands() const;
```
Every command this tmux understands, with its alias and usage.  Asking beats inferring: the supported-version range is a floor, not a description, and a distribution can ship a build with commands left out. A caller deciding whether a capability exists can look.

<a id="libtmux-server-hpp-server-buffers"></a>
#### `Server::buffers`

```cpp
[[nodiscard]] ServerBuffers buffers() const noexcept;
```
Paste buffer operations sharing this handle's connection.

<a id="libtmux-server-hpp-server-keys"></a>
#### `Server::keys`

```cpp
[[nodiscard]] ServerKeys keys() const noexcept;
```
Key-binding operations sharing this handle's connection.

<a id="libtmux-server-hpp-server-environment"></a>
#### `Server::environment`

```cpp
[[nodiscard]] ServerEnvironment environment() const noexcept;
```
Server-global environment operations sharing this handle's connection.

<a id="libtmux-server-hpp-server-options"></a>
#### `Server::options`

```cpp
[[nodiscard]] ServerOptions options() const noexcept;
```
Option, hook, and configuration-file operations sharing this handle's connection.

<a id="libtmux-server-hpp-server-run-shell"></a>
#### `Server::run_shell`

```cpp
[[nodiscard]] expected<void, CommandFailure> run_shell(std::string_view command, RunShellOptions options = {}) const;
```
Run a shell command on the machine the server is on.  Reports whether it ran, not what it printed. tmux hands back the output on most versions and discards it on 3.3a and 3.4, and an answer that is empty on two versions in the middle of the range is worse than no answer at all. A caller that needs the output redirects it to a file.  What is uniform is the exit status: a command that fails is a failure here, carrying its code in `exit_code`.  `background` is tmux's `-b`, which returns as soon as the command is started. Nothing can then be said about how it ended, so a backgrounded command that fails still reports success.

<a id="libtmux-server-hpp-server-expand"></a>
#### `Server::expand`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> expand(std::string_view format) const;
```
Ask tmux to expand a format, against no target but the server itself.  Unguarded, unlike the entity forms: there is no target here that could have gone away. A server kept alive with no sessions still answers its own fields, and answers the session-scoped ones with nothing — which is the truth about that server, not a failure to report.

<a id="libtmux-server-hpp-server-show-message"></a>
#### `Server::show_message`

```cpp
[[nodiscard]] expected<void, CommandFailure> show_message(std::string_view text) const;
```
Put a message on the status line of every attached client, and send it to each control client as `%message`.  tmux expands the text as a format, so a `#{...}` in it is substituted rather than shown. Text built from data belongs in `escape_literal` first.

<a id="libtmux-server-hpp-server-session"></a>
#### `Server::session`

```cpp
[[nodiscard]] expected<Session, CommandFailure> session(std::string_view target) const;
```
One object by target, for a caller holding an id or a `session:window` path that came from somewhere else. The target is resolved the way tmux resolves it, so a session target names that session's active pane and the window that pane is in. A target tmux cannot resolve is reported missing.

<a id="libtmux-server-hpp-server-session-2"></a>
#### `Server::session`

```cpp
[[nodiscard]] expected<Session, CommandFailure> session(const SessionId& id) const;
```

<a id="libtmux-server-hpp-server-window"></a>
#### `Server::window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> window(std::string_view target) const;
```

<a id="libtmux-server-hpp-server-window-2"></a>
#### `Server::window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> window(const WindowId& id) const;
```

<a id="libtmux-server-hpp-server-pane"></a>
#### `Server::pane`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> pane(std::string_view target) const;
```

<a id="libtmux-server-hpp-server-pane-2"></a>
#### `Server::pane`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> pane(const PaneId& id) const;
```

<a id="libtmux-server-hpp-server-wait-for-text"></a>
#### `Server::wait_for_text`

```cpp
[[nodiscard]] expected<WaitResult, CommandFailure> wait_for_text(std::string_view target, std::string_view wanted, const WaitOptions& options = {}) const;
```
Wait until the pane `target` names produces `wanted`. For a caller holding a target rather than a `Pane` — `Pane::wait_for_text` is the same wait without the lookup. One deadline covers both: a target that will not resolve cannot spend the whole budget and leave nothing for waiting, and `WaitPath::pane_lookup` says that is what happened.

<a id="libtmux-server-hpp-server-wait-for-text-2"></a>
#### `Server::wait_for_text`

```cpp
[[nodiscard]] expected<WaitResult, CommandFailure> wait_for_text(const PaneId& id, std::string_view wanted, const WaitOptions& options = {}) const;
```

<a id="libtmux-server-hpp-server-new-session"></a>
#### `Server::new_session`

```cpp
[[nodiscard]] expected<Session, CommandFailure> new_session(std::string_view name) const;
```
Created detached, and returned, because tmux prints what it made. Windows psmux rejects typed creation: concurrent creators cannot prove ownership.

<a id="libtmux-server-hpp-server-new-session-2"></a>
#### `Server::new_session`

```cpp
[[nodiscard]] expected<Session, CommandFailure> new_session(NewSessionOptions options) const;
```

<a id="libtmux-server-hpp-server-run-program"></a>
#### `Server::run_program`

```cpp
[[nodiscard]] expected<Program, CommandFailure> run_program(std::vector<std::string> argv) const;
```
Start a program from its argument vector, and own it.  The program runs in the only pane of a new detached session, so nothing the caller already had is touched, and no shell reads its arguments. The `Program` returned reads how it ends, signals it, captures its screen and removes the pane when it is closed or destroyed.  Needs tmux 3.7 or newer. On an older daemon the call fails with `FailureKind::unsupported` and makes no pane, because that tmux can close one with the end of the program's output unread.  Options are checked before tmux is asked for anything. If the start then fails, the pane made for it is removed before the failure is returned. The pane is known by a random name in the command it is made with, also when tmux did not get to say which one it made. Windows psmux rejects the call, as it does `new_session`.  Another client can respawn the pane while the call still runs, if a user's hook holds it up for long enough. The call then fails with `FailureKind::missing`. A start never changes or removes a pane that does not show what the start put in it. Such a pane stays, and the diagnostic names it. If tmux does not answer in time, it may still make the pane later: the diagnostic then says by which name to find it, and the `sleep` that runs there ends by itself.  The hooks a user has set in tmux run as they do for any client. One that fails or prints does not fail the start. One that opens a pane or a window in the new session takes part of the terminal's size, and leaves that session behind when the program is closed. With `destroy-unattached on`, tmux destroys the detached session before it can be claimed, so the start fails cleanly and leaves no pane.  If a `CommandObserver` throws during the start, the pane created for the program is removed before the exception propagates.  versionadded: 0.3.0

<a id="libtmux-server-hpp-server-run-program-2"></a>
#### `Server::run_program`

```cpp
[[nodiscard]] expected<Program, CommandFailure> run_program(ProgramOptions options) const;
```

<a id="libtmux-server-hpp-serverguard"></a>
### `ServerGuard`

Move-only RAII guard that kills an armed `Server` on destruction.

```cpp
class ServerGuard final;
```

<a id="libtmux-server-hpp-serverguard-serverguard"></a>
#### `ServerGuard::ServerGuard`

```cpp
ServerGuard() noexcept = default;
```

<a id="libtmux-server-hpp-serverguard-serverguard-2"></a>
#### `ServerGuard::ServerGuard`

```cpp
explicit ServerGuard(Server server) noexcept;
```

<a id="libtmux-server-hpp-serverguard-serverguard-3"></a>
#### `ServerGuard::ServerGuard`

```cpp
ServerGuard(const ServerGuard&) = delete;
```

<a id="libtmux-server-hpp-serverguard-operator"></a>
#### `ServerGuard::operator=`

```cpp
ServerGuard& operator=(const ServerGuard&) = delete;
```

<a id="libtmux-server-hpp-serverguard-serverguard-4"></a>
#### `ServerGuard::ServerGuard`

```cpp
ServerGuard(ServerGuard&& other) noexcept;
```

<a id="libtmux-server-hpp-serverguard-operator-2"></a>
#### `ServerGuard::operator=`

```cpp
ServerGuard& operator=(ServerGuard&& other) noexcept;
```

<a id="libtmux-server-hpp-serverguard-serverguard-5"></a>
#### `ServerGuard::~ServerGuard`

```cpp
~ServerGuard() noexcept;
```

<a id="libtmux-server-hpp-serverguard-armed"></a>
#### `ServerGuard::armed`

```cpp
[[nodiscard]] bool armed() const noexcept;
```

<a id="libtmux-server-hpp-serverguard-operatorbool"></a>
#### `ServerGuard::operatorbool`

```cpp
[[nodiscard]] explicit operator bool() const noexcept;
```

<a id="libtmux-server-hpp-serverguard-server"></a>
#### `ServerGuard::server`

```cpp
[[nodiscard]] const Server& server() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
Borrow the guarded `Server`. Precondition: `armed()` is true.

<a id="libtmux-server-hpp-serverguard-server-2"></a>
#### `ServerGuard::server`

```cpp
const Server& server() const&& = LIBTMUX_DELETED("keep the ServerGuard alive while borrowing its Server");
```

<a id="libtmux-server-hpp-serverguard-release"></a>
#### `ServerGuard::release`

```cpp
[[nodiscard]] std::optional<Server> release() noexcept;
```

<a id="libtmux-server-hpp-serverguard-kill-now"></a>
#### `ServerGuard::kill_now`

```cpp
[[nodiscard]] expected<void, CommandFailure> kill_now();
```
Disarm and call `kill()` immediately. Because this disarms first, a failed `kill()` is not retried on destruction.

<a id="libtmux-server-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-server-hpp-free-symbols-kill-on-exit"></a>
#### `kill_on_exit`

```cpp
inline ServerGuard Server::kill_on_exit() const noexcept;
```

<a id="libtmux-layout-hpp"></a>
## `libtmux/layout.hpp`

Planned panes that need cells. Use one when current topology is unknown.

**Symbols:**

- [`LayoutRequest`](#libtmux-layout-hpp-layoutrequest)
  - [`LayoutRequest::layout`](#libtmux-layout-hpp-layoutrequest-layout)
  - [`LayoutRequest::minimum_panes`](#libtmux-layout-hpp-layoutrequest-minimum-panes)
- [`LayoutFailure`](#libtmux-layout-hpp-layoutfailure)
  - [`LayoutFailure::index`](#libtmux-layout-hpp-layoutfailure-index)
  - [`LayoutFailure::cause`](#libtmux-layout-hpp-layoutfailure-cause)
- [`Free symbols`](#libtmux-layout-hpp-free-symbols)
  - [`validate_layout`](#libtmux-layout-hpp-free-symbols-validate-layout)

<a id="libtmux-layout-hpp-layoutrequest"></a>
### `LayoutRequest`

```cpp
struct LayoutRequest;
```

<a id="libtmux-layout-hpp-layoutrequest-layout"></a>
#### `LayoutRequest::layout`

```cpp
std::string_view layout;
```

<a id="libtmux-layout-hpp-layoutrequest-minimum-panes"></a>
#### `LayoutRequest::minimum_panes`

```cpp
std::size_t minimum_panes{1};
```
Planned panes that need cells. Use one when current topology is unknown.

<a id="libtmux-layout-hpp-layoutfailure"></a>
### `LayoutFailure`

```cpp
struct LayoutFailure;
```

<a id="libtmux-layout-hpp-layoutfailure-index"></a>
#### `LayoutFailure::index`

```cpp
std::size_t index{};
```
Index in the supplied batch, including failures while querying its daemon.

<a id="libtmux-layout-hpp-layoutfailure-cause"></a>
#### `LayoutFailure::cause`

```cpp
CommandFailure cause;
```

<a id="libtmux-layout-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-layout-hpp-free-symbols-validate-layout"></a>
#### `validate_layout`

```cpp
[[nodiscard]] expected<void, CommandFailure> validate_layout(std::string_view layout, std::size_t minimum_panes = 1);
```
Check names, v1 saved-layout checksum, v1/v2 tree grammar and minimum cell count without I/O. Names must be valid on at least one supported tmux version; Server::validate_layouts resolves version-dependent names and requires tmux 3.8 or newer for v2 JSON layouts. Saved input, including floating-pane metadata, is retained unchanged. The v2 reader follows tmux's restricted JSON syntax. Geometry and resizing remain tmux's responsibility. Empty layouts are invalid.

<a id="libtmux-async-hpp"></a>
## `libtmux/async.hpp`

Explicit bounded ownership for asynchronous Server commands. Results and global observations remain independent after admission.

**Symbols:**

- [`ReadyStatus`](#libtmux-async-hpp-readystatus)
  - [`ReadyStatus::ready`](#libtmux-async-hpp-readystatus-ready)
  - [`ReadyStatus::timeout`](#libtmux-async-hpp-readystatus-timeout)
  - [`ReadyStatus::closed`](#libtmux-async-hpp-readystatus-closed)
- [`CommandRuntimeConfig`](#libtmux-async-hpp-commandruntimeconfig)
  - [`CommandRuntimeConfig::capacity`](#libtmux-async-hpp-commandruntimeconfig-capacity)
- [`CommandRuntimeSnapshot`](#libtmux-async-hpp-commandruntimesnapshot)
  - [`CommandRuntimeSnapshot::capacity`](#libtmux-async-hpp-commandruntimesnapshot-capacity)
  - [`CommandRuntimeSnapshot::in_flight`](#libtmux-async-hpp-commandruntimesnapshot-in-flight)
  - [`CommandRuntimeSnapshot::pending_results`](#libtmux-async-hpp-commandruntimesnapshot-pending-results)
  - [`CommandRuntimeSnapshot::pending_observers`](#libtmux-async-hpp-commandruntimesnapshot-pending-observers)
  - [`CommandRuntimeSnapshot::accepted`](#libtmux-async-hpp-commandruntimesnapshot-accepted)
  - [`CommandRuntimeSnapshot::refused`](#libtmux-async-hpp-commandruntimesnapshot-refused)
  - [`CommandRuntimeSnapshot::completed`](#libtmux-async-hpp-commandruntimesnapshot-completed)
  - [`CommandRuntimeSnapshot::accepting`](#libtmux-async-hpp-commandruntimesnapshot-accepting)
- [`CommandRuntimeShutdown`](#libtmux-async-hpp-commandruntimeshutdown)
  - [`CommandRuntimeShutdown::pending_results`](#libtmux-async-hpp-commandruntimeshutdown-pending-results)
  - [`CommandRuntimeShutdown::pending_observers`](#libtmux-async-hpp-commandruntimeshutdown-pending-observers)
  - [`CommandRuntimeShutdown::transports_stopped`](#libtmux-async-hpp-commandruntimeshutdown-transports-stopped)
  - [`CommandRuntimeShutdown::safe_to_unload`](#libtmux-async-hpp-commandruntimeshutdown-safe-to-unload)
  - [`CommandRuntimeShutdown::failure`](#libtmux-async-hpp-commandruntimeshutdown-failure)
- [`CommandRuntime`](#libtmux-async-hpp-commandruntime)
  - [`CommandRuntime::start`](#libtmux-async-hpp-commandruntime-start)
  - [`CommandRuntime::CommandRuntime`](#libtmux-async-hpp-commandruntime-commandruntime)
  - [`CommandRuntime::operator=`](#libtmux-async-hpp-commandruntime-operator)
  - [`CommandRuntime::CommandRuntime`](#libtmux-async-hpp-commandruntime-commandruntime-2)
  - [`CommandRuntime::operator=`](#libtmux-async-hpp-commandruntime-operator-2)
  - [`CommandRuntime::~CommandRuntime`](#libtmux-async-hpp-commandruntime-commandruntime-3)
  - [`CommandRuntime::request_stop`](#libtmux-async-hpp-commandruntime-request-stop)
  - [`CommandRuntime::close`](#libtmux-async-hpp-commandruntime-close)
  - [`CommandRuntime::snapshot`](#libtmux-async-hpp-commandruntime-snapshot)
  - [`CommandRuntime::wait_ready`](#libtmux-async-hpp-commandruntime-wait-ready)
  - [`CommandRuntime::wait_ready_for`](#libtmux-async-hpp-commandruntime-wait-ready-for)
  - [`CommandRuntime::dispatch_ready`](#libtmux-async-hpp-commandruntime-dispatch-ready)
  - [`CommandRuntime::discard_ready`](#libtmux-async-hpp-commandruntime-discard-ready)
  - [`CommandRuntime::ready_fd`](#libtmux-async-hpp-commandruntime-ready-fd)
- [`CommandOperation`](#libtmux-async-hpp-commandoperation)
  - [`CommandOperation::CommandOperation`](#libtmux-async-hpp-commandoperation-commandoperation)
  - [`CommandOperation::operator=`](#libtmux-async-hpp-commandoperation-operator)
  - [`CommandOperation::CommandOperation`](#libtmux-async-hpp-commandoperation-commandoperation-2)
  - [`CommandOperation::operator=`](#libtmux-async-hpp-commandoperation-operator-2)
  - [`CommandOperation::~CommandOperation`](#libtmux-async-hpp-commandoperation-commandoperation-3)
  - [`CommandOperation::wait`](#libtmux-async-hpp-commandoperation-wait)
  - [`CommandOperation::wait_until`](#libtmux-async-hpp-commandoperation-wait-until)
  - [`CommandOperation::wait_for`](#libtmux-async-hpp-commandoperation-wait-for)
  - [`CommandOperation::wait`](#libtmux-async-hpp-commandoperation-wait-2)
  - [`CommandOperation::wait_until`](#libtmux-async-hpp-commandoperation-wait-until-2)
  - [`CommandOperation::wait_for`](#libtmux-async-hpp-commandoperation-wait-for-2)
  - [`CommandOperation::wait`](#libtmux-async-hpp-commandoperation-wait-3)
  - [`CommandOperation::wait_until`](#libtmux-async-hpp-commandoperation-wait-until-3)
  - [`CommandOperation::wait_for`](#libtmux-async-hpp-commandoperation-wait-for-3)
  - [`CommandOperation::detach`](#libtmux-async-hpp-commandoperation-detach)
  - [`CommandOperation::request_cancel`](#libtmux-async-hpp-commandoperation-request-cancel)

<a id="libtmux-async-hpp-readystatus"></a>
### `ReadyStatus`

```cpp
enum class ReadyStatus : std::uint8_t;
```

<a id="libtmux-async-hpp-readystatus-ready"></a>
#### `ReadyStatus::ready` — `ready,`

<a id="libtmux-async-hpp-readystatus-timeout"></a>
#### `ReadyStatus::timeout` — `timeout,`

<a id="libtmux-async-hpp-readystatus-closed"></a>
#### `ReadyStatus::closed` — `closed,`

<a id="libtmux-async-hpp-commandruntimeconfig"></a>
### `CommandRuntimeConfig`

Maximum accepted commands retaining any lifecycle leg. `start` rejects zero with `DeliveryStatus::not_started`.

```cpp
struct CommandRuntimeConfig final;
```

<a id="libtmux-async-hpp-commandruntimeconfig-capacity"></a>
#### `CommandRuntimeConfig::capacity`

```cpp
std::size_t capacity{256U};
```

<a id="libtmux-async-hpp-commandruntimesnapshot"></a>
### `CommandRuntimeSnapshot`

Lock-consistent diagnostic snapshot; values may change immediately after read. Admission, refusal, and completion totals are monotonic.

```cpp
struct CommandRuntimeSnapshot final;
```

<a id="libtmux-async-hpp-commandruntimesnapshot-capacity"></a>
#### `CommandRuntimeSnapshot::capacity`

```cpp
std::size_t capacity{};
```

<a id="libtmux-async-hpp-commandruntimesnapshot-in-flight"></a>
#### `CommandRuntimeSnapshot::in_flight`

```cpp
std::size_t in_flight{};
```
Accepted commands retaining transport, result, or observer work.

<a id="libtmux-async-hpp-commandruntimesnapshot-pending-results"></a>
#### `CommandRuntimeSnapshot::pending_results`

```cpp
std::size_t pending_results{};
```
Result handles not yet waited, detached, or destroyed.

<a id="libtmux-async-hpp-commandruntimesnapshot-pending-observers"></a>
#### `CommandRuntimeSnapshot::pending_observers`

```cpp
std::size_t pending_observers{};
```
Observer records not yet claimed for dispatch or discarded, ready or not.

<a id="libtmux-async-hpp-commandruntimesnapshot-accepted"></a>
#### `CommandRuntimeSnapshot::accepted`

```cpp
std::uint64_t accepted{};
```
Commands admitted since startup.

<a id="libtmux-async-hpp-commandruntimesnapshot-refused"></a>
#### `CommandRuntimeSnapshot::refused`

```cpp
std::uint64_t refused{};
```
Commands refused before admission since startup.

<a id="libtmux-async-hpp-commandruntimesnapshot-completed"></a>
#### `CommandRuntimeSnapshot::completed`

```cpp
std::uint64_t completed{};
```
Accepted results whose observer record, when present, is also ready.

<a id="libtmux-async-hpp-commandruntimesnapshot-accepting"></a>
#### `CommandRuntimeSnapshot::accepting`

```cpp
bool accepting{};
```
True while neither stop nor close has ended admission.

<a id="libtmux-async-hpp-commandruntimeshutdown"></a>
### `CommandRuntimeShutdown`

The first successful `close` report; every later call returns this value. Discharge result and observer work first when `safe_to_unload` must be true.

```cpp
struct CommandRuntimeShutdown final;
```

<a id="libtmux-async-hpp-commandruntimeshutdown-pending-results"></a>
#### `CommandRuntimeShutdown::pending_results`

```cpp
std::size_t pending_results{};
```
Result obligations outstanding when the first close succeeded.

<a id="libtmux-async-hpp-commandruntimeshutdown-pending-observers"></a>
#### `CommandRuntimeShutdown::pending_observers`

```cpp
std::size_t pending_observers{};
```
Observer obligations outstanding when the first close succeeded.

<a id="libtmux-async-hpp-commandruntimeshutdown-transports-stopped"></a>
#### `CommandRuntimeShutdown::transports_stopped`

```cpp
bool transports_stopped{};
```
Whether every owned child and transport thread retired.

<a id="libtmux-async-hpp-commandruntimeshutdown-safe-to-unload"></a>
#### `CommandRuntimeShutdown::safe_to_unload`

```cpp
bool safe_to_unload{};
```
True only when transports and pending work ended and no caller-side readiness wait, dispatch or discard, including callback-target teardown, remains active. Callers must prevent concurrent or later runtime entry before unloading.

<a id="libtmux-async-hpp-commandruntimeshutdown-failure"></a>
#### `CommandRuntimeShutdown::failure`

```cpp
std::optional<CommandFailure> failure;
```
The first runtime lifecycle failure; an operation may also carry it.

<a id="libtmux-async-hpp-commandruntime"></a>
### `CommandRuntime`

Move-only owner of the transport threads, admission bound, and observations. Runtime operations, including `try_submit`, may race; move and destruction may not.

```cpp
class CommandRuntime final;
```

<a id="libtmux-async-hpp-commandruntime-start"></a>
#### `CommandRuntime::start`

```cpp
[[nodiscard]] static expected<CommandRuntime, CommandFailure> start(CommandRuntimeConfig config = {});
```
Starts the bounded transport; startup failures are not-started values.

<a id="libtmux-async-hpp-commandruntime-commandruntime"></a>
#### `CommandRuntime::CommandRuntime`

```cpp
CommandRuntime(CommandRuntime&&) noexcept;
```

<a id="libtmux-async-hpp-commandruntime-operator"></a>
#### `CommandRuntime::operator=`

```cpp
CommandRuntime& operator=(CommandRuntime&&) noexcept;
```

<a id="libtmux-async-hpp-commandruntime-commandruntime-2"></a>
#### `CommandRuntime::CommandRuntime`

```cpp
CommandRuntime(const CommandRuntime&) = delete;
```

<a id="libtmux-async-hpp-commandruntime-operator-2"></a>
#### `CommandRuntime::operator=`

```cpp
CommandRuntime& operator=(const CommandRuntime&) = delete;
```

<a id="libtmux-async-hpp-commandruntime-commandruntime-3"></a>
#### `CommandRuntime::~CommandRuntime`

```cpp
~CommandRuntime();
```
Stops and joins owned threads; pending observers are discarded, not invoked. Call `close` first when its terminal report matters.

<a id="libtmux-async-hpp-commandruntime-request-stop"></a>
#### `CommandRuntime::request_stop`

```cpp
void request_stop() noexcept;
```
Stops admission and requests cancellation without waiting.

<a id="libtmux-async-hpp-commandruntime-close"></a>
#### `CommandRuntime::close`

```cpp
[[nodiscard]] CommandRuntimeShutdown close();
```
Joins every owned thread without invoking or discarding observers, and does not return or throw until every blocked `wait_ready` caller has left. The first successful report is cached; a throwing shutdown can be retried.

<a id="libtmux-async-hpp-commandruntime-snapshot"></a>
#### `CommandRuntime::snapshot`

```cpp
[[nodiscard]] CommandRuntimeSnapshot snapshot() const noexcept;
```
Reads one lock-consistent instant without waiting for work.

<a id="libtmux-async-hpp-commandruntime-wait-ready"></a>
#### `CommandRuntime::wait_ready`

```cpp
[[nodiscard]] ReadyStatus wait_ready(std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max());
```
Waits for a ready observer without invoking it. `closed` means close has joined the transports and no ready observers remain, or this owner was moved. Ready records take precedence over closure and deadline expiry.

<a id="libtmux-async-hpp-commandruntime-wait-ready-for"></a>
#### `CommandRuntime::wait_ready_for`

```cpp
[[nodiscard]] ReadyStatus wait_ready_for(std::chrono::milliseconds timeout);
```

<a id="libtmux-async-hpp-commandruntime-dispatch-ready"></a>
#### `CommandRuntime::dispatch_ready`

```cpp
[[nodiscard]] std::size_t dispatch_ready();
```
Runs one snapshot of ready observers on this thread and returns its count. A callback exception releases that record, propagates, and leaves later records.

<a id="libtmux-async-hpp-commandruntime-discard-ready"></a>
#### `CommandRuntime::discard_ready`

```cpp
[[nodiscard]] std::size_t discard_ready();
```
Releases ready observer obligations without invoking callbacks. Only one dispatch or discard call runs at once; competitors return zero.

<a id="libtmux-async-hpp-commandruntime-ready-fd"></a>
#### `CommandRuntime::ready_fd`

```cpp
[[nodiscard]] int ready_fd() const noexcept;
```
Readable exactly when `wait_ready` would return without blocking, for a caller that owns an event loop and cannot park a thread in `wait_ready`. The same contract as `Connection::notification_fd`:  - Readability is the signal. Do not read from it: the byte carries nothing and is this runtime's to consume. Drain by taking the work — `dispatch_ready` or `discard_ready` — which clears it. - A closed runtime makes it readable, so a poller learns that no answer is coming rather than waiting for one. - Valid until this runtime is destroyed or moved from. `-1` when the pipe could not be created, and on Windows, where the runtime has no descriptor to offer; a caller that gets `-1` uses `wait_ready`.

<a id="libtmux-async-hpp-commandoperation"></a>
### `CommandOperation`

Move-only result handle for one admitted command; its methods are not concurrent. Destruction releases its result without cancelling the command. It may outlive the runtime without retaining runtime threads.

```cpp
class CommandOperation final;
```

<a id="libtmux-async-hpp-commandoperation-commandoperation"></a>
#### `CommandOperation::CommandOperation`

```cpp
CommandOperation(CommandOperation&& other) noexcept;
```

<a id="libtmux-async-hpp-commandoperation-operator"></a>
#### `CommandOperation::operator=`

```cpp
CommandOperation& operator=(CommandOperation&& other) noexcept;
```

<a id="libtmux-async-hpp-commandoperation-commandoperation-2"></a>
#### `CommandOperation::CommandOperation`

```cpp
CommandOperation(const CommandOperation&) = delete;
```

<a id="libtmux-async-hpp-commandoperation-operator-2"></a>
#### `CommandOperation::operator=`

```cpp
CommandOperation& operator=(const CommandOperation&) = delete;
```

<a id="libtmux-async-hpp-commandoperation-commandoperation-3"></a>
#### `CommandOperation::~CommandOperation`

```cpp
~CommandOperation();
```

<a id="libtmux-async-hpp-commandoperation-wait"></a>
#### `CommandOperation::wait`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> wait() &&;
```
Consumes the same bounded answer `Server::run` gives. Waiting never dispatches the Server's global observer.

<a id="libtmux-async-hpp-commandoperation-wait-until"></a>
#### `CommandOperation::wait_until`

```cpp
[[nodiscard]] expected<bool, CommandFailure> wait_until(std::chrono::steady_clock::time_point deadline) const;
```
True means the result can be taken; false means only this wait expired. Neither outcome consumes the handle or changes the command's deadline. A consumed or moved-from handle reports FailureKind::validation.

<a id="libtmux-async-hpp-commandoperation-wait-for"></a>
#### `CommandOperation::wait_for`

```cpp
[[nodiscard]] expected<bool, CommandFailure> wait_for(std::chrono::milliseconds timeout) const;
```

<a id="libtmux-async-hpp-commandoperation-wait-2"></a>
#### `CommandOperation::wait`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> wait(CancellationToken cancel) &&;
```
Portable cancellation overloads available on both libc++ and libstdc++.

<a id="libtmux-async-hpp-commandoperation-wait-until-2"></a>
#### `CommandOperation::wait_until`

```cpp
[[nodiscard]] expected<bool, CommandFailure> wait_until(std::chrono::steady_clock::time_point deadline, CancellationToken cancel) const;
```

<a id="libtmux-async-hpp-commandoperation-wait-for-2"></a>
#### `CommandOperation::wait_for`

```cpp
[[nodiscard]] expected<bool, CommandFailure> wait_for(std::chrono::milliseconds timeout, CancellationToken cancel) const;
```

<a id="libtmux-async-hpp-commandoperation-wait-3"></a>
#### `CommandOperation::wait`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> wait(std::stop_token stop) &&;
```
Available when `defined(__cpp_lib_jthread) && __cpp_lib_jthread >= 201911L`.
These three overloads exist only where the standard library provides `std::stop_token`. libstdc++ does; libc++ does not without `-fexperimental-library`, and this package pins clang with libc++ — so a default build of it has no `stop_token` overload at all, and a caller reaching for one meets "no matching member function" rather than anything that explains itself. Every non-token overload above is always present, and `request_cancel()` or the `CancellationToken` overloads are the portable way to withdraw a wait.  The token requests transport cancellation only during this wait; it cannot undo tmux work. The eventual result retains its command failure and delivery status.

<a id="libtmux-async-hpp-commandoperation-wait-until-3"></a>
#### `CommandOperation::wait_until`

```cpp
[[nodiscard]] expected<bool, CommandFailure> wait_until(std::chrono::steady_clock::time_point deadline, std::stop_token stop) const;
```
Available when `defined(__cpp_lib_jthread) && __cpp_lib_jthread >= 201911L`.

<a id="libtmux-async-hpp-commandoperation-wait-for-3"></a>
#### `CommandOperation::wait_for`

```cpp
[[nodiscard]] expected<bool, CommandFailure> wait_for(std::chrono::milliseconds timeout, std::stop_token stop) const;
```
Available when `defined(__cpp_lib_jthread) && __cpp_lib_jthread >= 201911L`.

<a id="libtmux-async-hpp-commandoperation-detach"></a>
#### `CommandOperation::detach`

```cpp
void detach() && noexcept;
```
Releases the result obligation without cancelling the command. The Server's global observer remains a runtime obligation.

<a id="libtmux-async-hpp-commandoperation-request-cancel"></a>
#### `CommandOperation::request_cancel`

```cpp
[[nodiscard]] bool request_cancel();
```
Requests withdrawal; false means no live transport cancellation remains. The eventual result's delivery says whether tmux may have acted.

<a id="libtmux-cancellation-hpp"></a>
## `libtmux/cancellation.hpp`

Portable cooperative cancellation across libc++ 18 and libstdc++.  `std::stop_token` is absent on default libc++ 18 builds without `-fexperimental-library`. Unlike `std::stop_token` (which terminates on an uncaught callback exception), `CancellationSource::request_stop()` swallows callback exceptions while inline execution during `CancellationCallback` construction lets them propagate.

**Symbols:**

- [`CancellationToken`](#libtmux-cancellation-hpp-cancellationtoken)
  - [`CancellationToken::CancellationToken`](#libtmux-cancellation-hpp-cancellationtoken-cancellationtoken)
  - [`CancellationToken::stop_possible`](#libtmux-cancellation-hpp-cancellationtoken-stop-possible)
  - [`CancellationToken::stop_requested`](#libtmux-cancellation-hpp-cancellationtoken-stop-requested)
  - [`CancellationToken::operatorbool`](#libtmux-cancellation-hpp-cancellationtoken-operatorbool)
- [`CancellationSource`](#libtmux-cancellation-hpp-cancellationsource)
  - [`CancellationSource::CancellationSource`](#libtmux-cancellation-hpp-cancellationsource-cancellationsource)
  - [`CancellationSource::token`](#libtmux-cancellation-hpp-cancellationsource-token)
  - [`CancellationSource::stop_requested`](#libtmux-cancellation-hpp-cancellationsource-stop-requested)
  - [`CancellationSource::request_stop`](#libtmux-cancellation-hpp-cancellationsource-request-stop)
- [`CancellationCallback`](#libtmux-cancellation-hpp-cancellationcallback)
  - [`CancellationCallback::CancellationCallback`](#libtmux-cancellation-hpp-cancellationcallback-cancellationcallback)
  - [`CancellationCallback::CancellationCallback`](#libtmux-cancellation-hpp-cancellationcallback-cancellationcallback-2)
  - [`CancellationCallback::operator=`](#libtmux-cancellation-hpp-cancellationcallback-operator)
  - [`CancellationCallback::CancellationCallback`](#libtmux-cancellation-hpp-cancellationcallback-cancellationcallback-3)
  - [`CancellationCallback::operator=`](#libtmux-cancellation-hpp-cancellationcallback-operator-2)
  - [`CancellationCallback::~CancellationCallback`](#libtmux-cancellation-hpp-cancellationcallback-cancellationcallback-4)

<a id="libtmux-cancellation-hpp-cancellationtoken"></a>
### `CancellationToken`

Copyable observer of a `CancellationSource`. Checking `stop_requested()` is lock-free.

```cpp
class CancellationToken final;
```

<a id="libtmux-cancellation-hpp-cancellationtoken-cancellationtoken"></a>
#### `CancellationToken::CancellationToken`

```cpp
CancellationToken() noexcept = default;
```

<a id="libtmux-cancellation-hpp-cancellationtoken-stop-possible"></a>
#### `CancellationToken::stop_possible`

```cpp
[[nodiscard]] bool stop_possible() const noexcept;
```

<a id="libtmux-cancellation-hpp-cancellationtoken-stop-requested"></a>
#### `CancellationToken::stop_requested`

```cpp
[[nodiscard]] bool stop_requested() const noexcept;
```

<a id="libtmux-cancellation-hpp-cancellationtoken-operatorbool"></a>
#### `CancellationToken::operatorbool`

```cpp
[[nodiscard]] explicit operator bool() const noexcept;
```

<a id="libtmux-cancellation-hpp-cancellationsource"></a>
### `CancellationSource`

Copyable handle that triggers cancellation for all tokens issued from it.

```cpp
class CancellationSource final;
```

<a id="libtmux-cancellation-hpp-cancellationsource-cancellationsource"></a>
#### `CancellationSource::CancellationSource`

```cpp
CancellationSource();
```

<a id="libtmux-cancellation-hpp-cancellationsource-token"></a>
#### `CancellationSource::token`

```cpp
[[nodiscard]] CancellationToken token() const noexcept;
```

<a id="libtmux-cancellation-hpp-cancellationsource-stop-requested"></a>
#### `CancellationSource::stop_requested`

```cpp
[[nodiscard]] bool stop_requested() const noexcept;
```

<a id="libtmux-cancellation-hpp-cancellationsource-request-stop"></a>
#### `CancellationSource::request_stop`

```cpp
bool request_stop() noexcept;
```

<a id="libtmux-cancellation-hpp-cancellationcallback"></a>
### `CancellationCallback`

RAII callback registration on a `CancellationToken`.  If the token is already stopped, the callback runs inline during construction (and exceptions propagate). When invoked by `CancellationSource::request_stop()`, exceptions are swallowed. Destruction unregisters the callback and waits for any concurrent invocation on another thread to finish without self-deadlocking when destroyed from inside its own callback.

```cpp
class CancellationCallback final;
```

<a id="libtmux-cancellation-hpp-cancellationcallback-cancellationcallback"></a>
#### `CancellationCallback::CancellationCallback`

```cpp
template <typename Callback> requires std::invocable<std::decay_t<Callback>&> && std::constructible_from<std::decay_t<Callback>, Callback&&> CancellationCallback(CancellationToken token, Callback&& callback);
```

<a id="libtmux-cancellation-hpp-cancellationcallback-cancellationcallback-2"></a>
#### `CancellationCallback::CancellationCallback`

```cpp
CancellationCallback(const CancellationCallback&) = delete;
```

<a id="libtmux-cancellation-hpp-cancellationcallback-operator"></a>
#### `CancellationCallback::operator=`

```cpp
CancellationCallback& operator=(const CancellationCallback&) = delete;
```

<a id="libtmux-cancellation-hpp-cancellationcallback-cancellationcallback-3"></a>
#### `CancellationCallback::CancellationCallback`

```cpp
CancellationCallback(CancellationCallback&&) = delete;
```

<a id="libtmux-cancellation-hpp-cancellationcallback-operator-2"></a>
#### `CancellationCallback::operator=`

```cpp
CancellationCallback& operator=(CancellationCallback&&) = delete;
```

<a id="libtmux-cancellation-hpp-cancellationcallback-cancellationcallback-4"></a>
#### `CancellationCallback::~CancellationCallback`

```cpp
~CancellationCallback() noexcept;
```

<a id="libtmux-execution-hpp"></a>
## `libtmux/execution.hpp`

Optional NVIDIA stdexec adapter for commands admitted by CommandRuntime. Pending commands leave the supplied scheduler available for other work.

**Symbols:**

- [`Free symbols`](#libtmux-execution-hpp-free-symbols)
  - [`command_sender`](#libtmux-execution-hpp-free-symbols-command-sender)

<a id="libtmux-execution-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-execution-hpp-free-symbols-command-sender"></a>
#### `command_sender`

```cpp
template <stdexec::scheduler Scheduler> [[nodiscard]] auto command_sender(Scheduler scheduler, const Server& server, CommandRuntime& runtime, CommandRequest request, stdexec::inplace_stop_token stop = {});
```
Schedules admission and receiver completion on the supplied scheduler. A scheduler that dispatches on another thread must return from posting the work without waiting for the receiver. Inline completion is supported. The runtime hands off an admitted result from its completion thread. An inline scheduler can run a receiver on that thread. Receivers running there must return promptly and arrange runtime shutdown on another thread.  Owns the server and request. The connected operation owns the receiver. Keep the operation state alive until receiver completion begins. Keep the runtime, scheduler and explicit stop source alive through completion, even if `CommandRuntime::close` has already returned.  The value channel carries the output string. The error channel carries `CommandFailure`, including delivery information, or `std::exception_ptr`. The scheduler can also stop admission or delivery. Admission forwards scheduler errors. Delivery scheduling errors use `std::exception_ptr`. Receiver stop can stop admission or request transport cancellation after admission. The optional explicit token also requests transport cancellation. Global observers still require `CommandRuntime::dispatch_ready`.  [Run example](https://github.com/libtmux/libtmux-cxx/blob/master/docs/execution.md).

<a id="libtmux-capabilities-hpp"></a>
## `libtmux/capabilities.hpp`

What this Server can promise without probing tmux.  These describe the local backend contract, not the executable on PATH. An unrecognised backend reports no features, so every check says no.

**Symbols:**

- [`ServerImplementation`](#libtmux-capabilities-hpp-serverimplementation)
  - [`ServerImplementation::unknown`](#libtmux-capabilities-hpp-serverimplementation-unknown)
  - [`ServerImplementation::tmux`](#libtmux-capabilities-hpp-serverimplementation-tmux)
  - [`ServerImplementation::psmux`](#libtmux-capabilities-hpp-serverimplementation-psmux)
- [`BackendKind`](#libtmux-capabilities-hpp-backendkind)
  - [`BackendKind::custom`](#libtmux-capabilities-hpp-backendkind-custom)
  - [`BackendKind::subprocess`](#libtmux-capabilities-hpp-backendkind-subprocess)
  - [`BackendKind::control`](#libtmux-capabilities-hpp-backendkind-control)
- [`ServerFeature`](#libtmux-capabilities-hpp-serverfeature)
  - [`ServerFeature::exact_inspection`](#libtmux-capabilities-hpp-serverfeature-exact-inspection)
  - [`ServerFeature::server_cleanup`](#libtmux-capabilities-hpp-serverfeature-server-cleanup)
  - [`ServerFeature::server_entity_lookup`](#libtmux-capabilities-hpp-serverfeature-server-entity-lookup)
  - [`ServerFeature::session_creation`](#libtmux-capabilities-hpp-serverfeature-session-creation)
  - [`ServerFeature::window_creation`](#libtmux-capabilities-hpp-serverfeature-window-creation)
  - [`ServerFeature::captured_mutation`](#libtmux-capabilities-hpp-serverfeature-captured-mutation)
  - [`ServerFeature::pane_io`](#libtmux-capabilities-hpp-serverfeature-pane-io)
  - [`ServerFeature::terminal_attach`](#libtmux-capabilities-hpp-serverfeature-terminal-attach)
  - [`ServerFeature::reusable_window_target`](#libtmux-capabilities-hpp-serverfeature-reusable-window-target)
  - [`ServerFeature::server_state`](#libtmux-capabilities-hpp-serverfeature-server-state)
  - [`ServerFeature::wait_channels`](#libtmux-capabilities-hpp-serverfeature-wait-channels)
  - [`ServerFeature::control_mode`](#libtmux-capabilities-hpp-serverfeature-control-mode)
- [`ServerCapabilities`](#libtmux-capabilities-hpp-servercapabilities)
  - [`ServerCapabilities::implementation`](#libtmux-capabilities-hpp-servercapabilities-implementation)
  - [`ServerCapabilities::backend`](#libtmux-capabilities-hpp-servercapabilities-backend)
  - [`ServerCapabilities::supports`](#libtmux-capabilities-hpp-servercapabilities-supports)
  - [`ServerCapabilities::refuses`](#libtmux-capabilities-hpp-servercapabilities-refuses)
- [`Free symbols`](#libtmux-capabilities-hpp-free-symbols)
  - [`to_string`](#libtmux-capabilities-hpp-free-symbols-to-string)
  - [`to_string`](#libtmux-capabilities-hpp-free-symbols-to-string-2)
  - [`to_string`](#libtmux-capabilities-hpp-free-symbols-to-string-3)

<a id="libtmux-capabilities-hpp-serverimplementation"></a>
### `ServerImplementation`

Which server answered: tmux, a compatible reimplementation, or not yet determined.

```cpp
enum class ServerImplementation : std::uint8_t;
```

<a id="libtmux-capabilities-hpp-serverimplementation-unknown"></a>
#### `ServerImplementation::unknown` — `unknown,`

<a id="libtmux-capabilities-hpp-serverimplementation-tmux"></a>
#### `ServerImplementation::tmux` — `tmux,`

<a id="libtmux-capabilities-hpp-serverimplementation-psmux"></a>
#### `ServerImplementation::psmux` — `psmux,`

<a id="libtmux-capabilities-hpp-backendkind"></a>
### `BackendKind`

How commands reach the server: by spawning a process, or through a backend the caller supplied.

```cpp
enum class BackendKind : std::uint8_t;
```

<a id="libtmux-capabilities-hpp-backendkind-custom"></a>
#### `BackendKind::custom` — `custom,`

<a id="libtmux-capabilities-hpp-backendkind-subprocess"></a>
#### `BackendKind::subprocess` — `subprocess,`

<a id="libtmux-capabilities-hpp-backendkind-control"></a>
#### `BackendKind::control` — `control,`

Held-open control clients, with a launch for what they cannot answer completely. Appended: the values before it are an installed ABI.

<a id="libtmux-capabilities-hpp-serverfeature"></a>
### `ServerFeature`

Coarse-grained promises callers choose around. Raw commands remain unchecked; the psmux preview promises only exact inspection and namespace cleanup.

```cpp
enum class ServerFeature : std::uint8_t;
```

<a id="libtmux-capabilities-hpp-serverfeature-exact-inspection"></a>
#### `ServerFeature::exact_inspection` — `exact_inspection,`

Exact session/window/pane listings, traversal, refresh, and format reads.

<a id="libtmux-capabilities-hpp-serverfeature-server-cleanup"></a>
#### `ServerFeature::server_cleanup` — `server_cleanup,`

Cleanup of the selected namespace under the Server's execution policy.

<a id="libtmux-capabilities-hpp-serverfeature-server-entity-lookup"></a>
#### `ServerFeature::server_entity_lookup` — `server_entity_lookup,`

`Server::window` and `Server::pane` without an owning session handle.

<a id="libtmux-capabilities-hpp-serverfeature-session-creation"></a>
#### `ServerFeature::session_creation` — `session_creation,`

Typed session creation with an attributable result.

<a id="libtmux-capabilities-hpp-serverfeature-window-creation"></a>
#### `ServerFeature::window_creation` — `window_creation,`

Typed window creation with an attributable result.

<a id="libtmux-capabilities-hpp-serverfeature-captured-mutation"></a>
#### `ServerFeature::captured_mutation` — `captured_mutation,`

Mutating an object captured in an earlier snapshot.

<a id="libtmux-capabilities-hpp-serverfeature-pane-io"></a>
#### `ServerFeature::pane_io` — `pane_io,`

Pane input, capture, copy mode, history, and piping.

<a id="libtmux-capabilities-hpp-serverfeature-terminal-attach"></a>
#### `ServerFeature::terminal_attach` — `terminal_attach,`

Producing argv that attaches a caller-owned terminal to a session.

<a id="libtmux-capabilities-hpp-serverfeature-reusable-window-target"></a>
#### `ServerFeature::reusable_window_target` — `reusable_window_target,`

A reusable public target that identifies one captured window link.

<a id="libtmux-capabilities-hpp-serverfeature-server-state"></a>
#### `ServerFeature::server_state` — `server_state,`

Clients, buffers, commands, configuration, options, and hooks.

<a id="libtmux-capabilities-hpp-serverfeature-wait-channels"></a>
#### `ServerFeature::wait_channels` — `wait_channels,`

Latched `wait-for` channels.

<a id="libtmux-capabilities-hpp-serverfeature-control-mode"></a>
#### `ServerFeature::control_mode` — `control_mode,`

This backend can carry a persistent control connection. The tmux behind it must also be new enough, which `Server::available` reads and `ServerCapabilities` does not.

<a id="libtmux-capabilities-hpp-servercapabilities"></a>
### `ServerCapabilities`

What this server is known to support, decided without asking it.  Every query here is local: the implementation and backend were established once, and answering from them costs no process and cannot fail.

```cpp
struct ServerCapabilities;
```

<a id="libtmux-capabilities-hpp-servercapabilities-implementation"></a>
#### `ServerCapabilities::implementation`

```cpp
ServerImplementation implementation{ServerImplementation::unknown};
```

<a id="libtmux-capabilities-hpp-servercapabilities-backend"></a>
#### `ServerCapabilities::backend`

```cpp
BackendKind backend{BackendKind::custom};
```

<a id="libtmux-capabilities-hpp-servercapabilities-supports"></a>
#### `ServerCapabilities::supports`

```cpp
[[nodiscard]] constexpr bool supports(ServerFeature feature) const noexcept;
```
Purely local: this never launches tmux or touches a server, and it never reads the tmux release. For `ServerFeature::control_mode` it says whether the backend can carry control mode; `Server::available` says whether the tmux behind it is new enough.

<a id="libtmux-capabilities-hpp-servercapabilities-refuses"></a>
#### `ServerCapabilities::refuses`

```cpp
[[nodiscard]] constexpr bool refuses(ServerFeature feature) const noexcept;
```
Whether this implementation is known to get the feature wrong, which is the opposite question from `supports` rather than its negation. Both answer no for a backend nobody recognises: a caller asking what it may rely on must not be promised anything, and a custom executor running real tmux must not be refused for being unfamiliar.

<a id="libtmux-capabilities-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-capabilities-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(ServerImplementation implementation) noexcept;
```

<a id="libtmux-capabilities-hpp-free-symbols-to-string-2"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(BackendKind backend) noexcept;
```

<a id="libtmux-capabilities-hpp-free-symbols-to-string-3"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(ServerFeature feature) noexcept;
```

<a id="libtmux-entities-hpp"></a>
## `libtmux/entities.hpp`

The tmux object hierarchy.  A Session, Window, Pane or Client is one row of a snapshot: a shared pointer to the listing it came from plus the index of its row. That representation is what lets an entity be copied, stored in a container and returned from a function with nothing to keep alive alongside it, while still costing no per-row allocation and no tmux call to read.  The other side of that: keeping one entity keeps its whole listing. A pane held from a thousand-pane server retains all thousand rows and the bytes tmux sent for them, and ten panes from one listing retain it once, not ten times. For the sizes tmux serves this is the cheaper trade — but a program that holds handles across large servers for a long time should hold the id it needs and look the entity up again, rather than hold the entity.  Reading a field is local and cannot fail. Every method returning `expected` runs tmux, and a returned entity describes the moment that command ran: entities do not update themselves, `refresh` takes a new snapshot.  Psmux numbers windows and panes per session, so Windows snapshots retain their owning session identity alongside tmux's `$0`, `@0`, and `%0` IDs.  Every field below is a format token tmux 3.3a already registers, which is the oldest version this library supports. That is a hard constraint rather than a preference: tmux expands a token it does not know to the empty string, so requesting a newer one would read as a present-but-empty value on an older server instead of failing.

**Symbols:**

- [`SplitOptions`](#libtmux-entities-hpp-splitoptions)
  - [`SplitOptions::horizontal`](#libtmux-entities-hpp-splitoptions-horizontal)
  - [`SplitOptions::before`](#libtmux-entities-hpp-splitoptions-before)
  - [`SplitOptions::full_size`](#libtmux-entities-hpp-splitoptions-full-size)
  - [`SplitOptions::start_directory`](#libtmux-entities-hpp-splitoptions-start-directory)
  - [`SplitOptions::shell_command`](#libtmux-entities-hpp-splitoptions-shell-command)
  - [`SplitOptions::percentage`](#libtmux-entities-hpp-splitoptions-percentage)
  - [`SplitOptions::focus`](#libtmux-entities-hpp-splitoptions-focus)
  - [`SplitOptions::environment`](#libtmux-entities-hpp-splitoptions-environment)
- [`NewWindowOptions`](#libtmux-entities-hpp-newwindowoptions)
  - [`NewWindowOptions::name`](#libtmux-entities-hpp-newwindowoptions-name)
  - [`NewWindowOptions::start_directory`](#libtmux-entities-hpp-newwindowoptions-start-directory)
  - [`NewWindowOptions::shell_command`](#libtmux-entities-hpp-newwindowoptions-shell-command)
  - [`NewWindowOptions::after_current`](#libtmux-entities-hpp-newwindowoptions-after-current)
  - [`NewWindowOptions::index`](#libtmux-entities-hpp-newwindowoptions-index)
  - [`NewWindowOptions::focus`](#libtmux-entities-hpp-newwindowoptions-focus)
  - [`NewWindowOptions::environment`](#libtmux-entities-hpp-newwindowoptions-environment)
- [`NewSessionOptions`](#libtmux-entities-hpp-newsessionoptions)
  - [`NewSessionOptions::name`](#libtmux-entities-hpp-newsessionoptions-name)
  - [`NewSessionOptions::start_directory`](#libtmux-entities-hpp-newsessionoptions-start-directory)
  - [`NewSessionOptions::first_window_name`](#libtmux-entities-hpp-newsessionoptions-first-window-name)
  - [`NewSessionOptions::shell_command`](#libtmux-entities-hpp-newsessionoptions-shell-command)
  - [`NewSessionOptions::width`](#libtmux-entities-hpp-newsessionoptions-width)
  - [`NewSessionOptions::height`](#libtmux-entities-hpp-newsessionoptions-height)
  - [`NewSessionOptions::environment`](#libtmux-entities-hpp-newsessionoptions-environment)
- [`RespawnOptions`](#libtmux-entities-hpp-respawnoptions)
  - [`RespawnOptions::replace_running`](#libtmux-entities-hpp-respawnoptions-replace-running)
  - [`RespawnOptions::start_directory`](#libtmux-entities-hpp-respawnoptions-start-directory)
- [`PasteOptions`](#libtmux-entities-hpp-pasteoptions)
  - [`PasteOptions::consume`](#libtmux-entities-hpp-pasteoptions-consume)
  - [`PasteOptions::bracketed`](#libtmux-entities-hpp-pasteoptions-bracketed)
- [`CaptureOptions`](#libtmux-entities-hpp-captureoptions)
  - [`CaptureOptions::start_line`](#libtmux-entities-hpp-captureoptions-start-line)
  - [`CaptureOptions::end_line`](#libtmux-entities-hpp-captureoptions-end-line)
  - [`CaptureOptions::whole_history`](#libtmux-entities-hpp-captureoptions-whole-history)
  - [`CaptureOptions::join_wrapped`](#libtmux-entities-hpp-captureoptions-join-wrapped)
  - [`CaptureOptions::with_escape_sequences`](#libtmux-entities-hpp-captureoptions-with-escape-sequences)
  - [`CaptureOptions::keep_trailing_spaces`](#libtmux-entities-hpp-captureoptions-keep-trailing-spaces)
  - [`CaptureOptions::output_limit`](#libtmux-entities-hpp-captureoptions-output-limit)
- [`EntityId`](#libtmux-entities-hpp-entityid)
  - [`EntityId::EntityId`](#libtmux-entities-hpp-entityid-entityid)
  - [`EntityId::EntityId`](#libtmux-entities-hpp-entityid-entityid-2)
  - [`EntityId::value`](#libtmux-entities-hpp-entityid-value)
  - [`EntityId::value`](#libtmux-entities-hpp-entityid-value-2)
  - [`EntityId::str`](#libtmux-entities-hpp-entityid-str)
  - [`EntityId::str`](#libtmux-entities-hpp-entityid-str-2)
  - [`EntityId::str`](#libtmux-entities-hpp-entityid-str-3)
  - [`EntityId::empty`](#libtmux-entities-hpp-entityid-empty)
  - [`EntityId::operator==`](#libtmux-entities-hpp-entityid-operator)
  - [`EntityId::operator==`](#libtmux-entities-hpp-entityid-operator-2)
  - [`EntityId::operator<=>`](#libtmux-entities-hpp-entityid-operator-3)
- [`AttachCommand`](#libtmux-entities-hpp-attachcommand)
  - [`AttachCommand::AttachCommand`](#libtmux-entities-hpp-attachcommand-attachcommand)
  - [`AttachCommand::AttachCommand`](#libtmux-entities-hpp-attachcommand-attachcommand-2)
  - [`AttachCommand::operator=`](#libtmux-entities-hpp-attachcommand-operator)
  - [`AttachCommand::operator=`](#libtmux-entities-hpp-attachcommand-operator-2)
  - [`AttachCommand::~AttachCommand`](#libtmux-entities-hpp-attachcommand-attachcommand-3)
  - [`AttachCommand::argv`](#libtmux-entities-hpp-attachcommand-argv)
  - [`AttachCommand::argv`](#libtmux-entities-hpp-attachcommand-argv-2)
- [`Session`](#libtmux-entities-hpp-session)
  - [`Session::kNoun`](#libtmux-entities-hpp-session-knoun)
  - [`Session::kFields`](#libtmux-entities-hpp-session-kfields)
  - [`Session::field_name`](#libtmux-entities-hpp-session-field-name)
  - [`Session::Session`](#libtmux-entities-hpp-session-session)
  - [`Session::connection_identity`](#libtmux-entities-hpp-session-connection-identity)
  - [`Session::server`](#libtmux-entities-hpp-session-server)
  - [`Session::id`](#libtmux-entities-hpp-session-id)
  - [`Session::name`](#libtmux-entities-hpp-session-name)
  - [`Session::name`](#libtmux-entities-hpp-session-name-2)
  - [`Session::attached`](#libtmux-entities-hpp-session-attached)
  - [`Session::client_count`](#libtmux-entities-hpp-session-client-count)
  - [`Session::window_count`](#libtmux-entities-hpp-session-window-count)
  - [`Session::path`](#libtmux-entities-hpp-session-path)
  - [`Session::path`](#libtmux-entities-hpp-session-path-2)
  - [`Session::created`](#libtmux-entities-hpp-session-created)
  - [`Session::group`](#libtmux-entities-hpp-session-group)
  - [`Session::group`](#libtmux-entities-hpp-session-group-2)
  - [`Session::grouped`](#libtmux-entities-hpp-session-grouped)
  - [`Session::operator==`](#libtmux-entities-hpp-session-operator)
  - [`Session::windows`](#libtmux-entities-hpp-session-windows)
  - [`Session::panes`](#libtmux-entities-hpp-session-panes)
  - [`Session::active_window`](#libtmux-entities-hpp-session-active-window)
  - [`Session::active_pane`](#libtmux-entities-hpp-session-active-pane)
  - [`Session::select_next_window`](#libtmux-entities-hpp-session-select-next-window)
  - [`Session::select_previous_window`](#libtmux-entities-hpp-session-select-previous-window)
  - [`Session::select_last_window`](#libtmux-entities-hpp-session-select-last-window)
  - [`Session::new_window`](#libtmux-entities-hpp-session-new-window)
  - [`Session::new_window`](#libtmux-entities-hpp-session-new-window-2)
  - [`Session::rename`](#libtmux-entities-hpp-session-rename)
  - [`Session::kill`](#libtmux-entities-hpp-session-kill)
  - [`Session::refresh`](#libtmux-entities-hpp-session-refresh)
  - [`Session::options`](#libtmux-entities-hpp-session-options)
  - [`Session::option`](#libtmux-entities-hpp-session-option)
  - [`Session::set_option`](#libtmux-entities-hpp-session-set-option)
  - [`Session::unset_option`](#libtmux-entities-hpp-session-unset-option)
  - [`Session::attach_command`](#libtmux-entities-hpp-session-attach-command)
  - [`Session::detach_clients`](#libtmux-entities-hpp-session-detach-clients)
  - [`Session::expand`](#libtmux-entities-hpp-session-expand)
  - [`Session::show_message`](#libtmux-entities-hpp-session-show-message)
  - [`Session::hooks`](#libtmux-entities-hpp-session-hooks)
  - [`Session::set_hook`](#libtmux-entities-hpp-session-set-hook)
- [`Session::Field`](#libtmux-entities-hpp-session-field)
  - [`Session::Field::id`](#libtmux-entities-hpp-session-field-id)
  - [`Session::Field::name`](#libtmux-entities-hpp-session-field-name-2)
  - [`Session::Field::attached`](#libtmux-entities-hpp-session-field-attached)
  - [`Session::Field::windows`](#libtmux-entities-hpp-session-field-windows)
  - [`Session::Field::path`](#libtmux-entities-hpp-session-field-path)
  - [`Session::Field::created`](#libtmux-entities-hpp-session-field-created)
  - [`Session::Field::group`](#libtmux-entities-hpp-session-field-group)
  - [`Session::Field::grouped`](#libtmux-entities-hpp-session-field-grouped)
  - [`Session::Field::count_`](#libtmux-entities-hpp-session-field-count)
- [`Window`](#libtmux-entities-hpp-window)
  - [`Window::kNoun`](#libtmux-entities-hpp-window-knoun)
  - [`Window::kSessionNameField`](#libtmux-entities-hpp-window-ksessionnamefield)
  - [`Window::kFields`](#libtmux-entities-hpp-window-kfields)
  - [`Window::field_name`](#libtmux-entities-hpp-window-field-name)
  - [`Window::Window`](#libtmux-entities-hpp-window-window)
  - [`Window::connection_identity`](#libtmux-entities-hpp-window-connection-identity)
  - [`Window::server`](#libtmux-entities-hpp-window-server)
  - [`Window::id`](#libtmux-entities-hpp-window-id)
  - [`Window::name`](#libtmux-entities-hpp-window-name)
  - [`Window::name`](#libtmux-entities-hpp-window-name-2)
  - [`Window::active`](#libtmux-entities-hpp-window-active)
  - [`Window::session_id`](#libtmux-entities-hpp-window-session-id)
  - [`Window::index`](#libtmux-entities-hpp-window-index)
  - [`Window::pane_count`](#libtmux-entities-hpp-window-pane-count)
  - [`Window::width`](#libtmux-entities-hpp-window-width)
  - [`Window::height`](#libtmux-entities-hpp-window-height)
  - [`Window::layout`](#libtmux-entities-hpp-window-layout)
  - [`Window::layout`](#libtmux-entities-hpp-window-layout-2)
  - [`Window::zoomed`](#libtmux-entities-hpp-window-zoomed)
  - [`Window::bell`](#libtmux-entities-hpp-window-bell)
  - [`Window::activity`](#libtmux-entities-hpp-window-activity)
  - [`Window::linked_sessions`](#libtmux-entities-hpp-window-linked-sessions)
  - [`Window::session_name`](#libtmux-entities-hpp-window-session-name)
  - [`Window::session_name`](#libtmux-entities-hpp-window-session-name-2)
  - [`Window::operator==`](#libtmux-entities-hpp-window-operator)
  - [`Window::checked_target`](#libtmux-entities-hpp-window-checked-target)
  - [`Window::session`](#libtmux-entities-hpp-window-session)
  - [`Window::panes`](#libtmux-entities-hpp-window-panes)
  - [`Window::active_pane`](#libtmux-entities-hpp-window-active-pane)
  - [`Window::split`](#libtmux-entities-hpp-window-split)
  - [`Window::split`](#libtmux-entities-hpp-window-split-2)
  - [`Window::rename`](#libtmux-entities-hpp-window-rename)
  - [`Window::select_layout`](#libtmux-entities-hpp-window-select-layout)
  - [`Window::resize`](#libtmux-entities-hpp-window-resize)
  - [`Window::next_layout`](#libtmux-entities-hpp-window-next-layout)
  - [`Window::previous_layout`](#libtmux-entities-hpp-window-previous-layout)
  - [`Window::rotate`](#libtmux-entities-hpp-window-rotate)
  - [`Window::select_last_pane`](#libtmux-entities-hpp-window-select-last-pane)
  - [`Window::link_to`](#libtmux-entities-hpp-window-link-to)
  - [`Window::unlink`](#libtmux-entities-hpp-window-unlink)
  - [`Window::swap_with`](#libtmux-entities-hpp-window-swap-with)
  - [`Window::move_to`](#libtmux-entities-hpp-window-move-to)
  - [`Window::expand`](#libtmux-entities-hpp-window-expand)
  - [`Window::show_message`](#libtmux-entities-hpp-window-show-message)
  - [`Window::select`](#libtmux-entities-hpp-window-select)
  - [`Window::kill`](#libtmux-entities-hpp-window-kill)
  - [`Window::refresh`](#libtmux-entities-hpp-window-refresh)
  - [`Window::options`](#libtmux-entities-hpp-window-options)
  - [`Window::option`](#libtmux-entities-hpp-window-option)
  - [`Window::set_option`](#libtmux-entities-hpp-window-set-option)
  - [`Window::unset_option`](#libtmux-entities-hpp-window-unset-option)
- [`Window::Field`](#libtmux-entities-hpp-window-field)
  - [`Window::Field::id`](#libtmux-entities-hpp-window-field-id)
  - [`Window::Field::name`](#libtmux-entities-hpp-window-field-name-2)
  - [`Window::Field::active`](#libtmux-entities-hpp-window-field-active)
  - [`Window::Field::session_id`](#libtmux-entities-hpp-window-field-session-id)
  - [`Window::Field::index`](#libtmux-entities-hpp-window-field-index)
  - [`Window::Field::panes`](#libtmux-entities-hpp-window-field-panes)
  - [`Window::Field::width`](#libtmux-entities-hpp-window-field-width)
  - [`Window::Field::height`](#libtmux-entities-hpp-window-field-height)
  - [`Window::Field::layout`](#libtmux-entities-hpp-window-field-layout)
  - [`Window::Field::zoomed`](#libtmux-entities-hpp-window-field-zoomed)
  - [`Window::Field::bell`](#libtmux-entities-hpp-window-field-bell)
  - [`Window::Field::activity`](#libtmux-entities-hpp-window-field-activity)
  - [`Window::Field::linked_sessions`](#libtmux-entities-hpp-window-field-linked-sessions)
  - [`Window::Field::count_`](#libtmux-entities-hpp-window-field-count)
- [`Pane`](#libtmux-entities-hpp-pane)
  - [`Pane::kNoun`](#libtmux-entities-hpp-pane-knoun)
  - [`Pane::kSessionNameField`](#libtmux-entities-hpp-pane-ksessionnamefield)
  - [`Pane::kFields`](#libtmux-entities-hpp-pane-kfields)
  - [`Pane::field_name`](#libtmux-entities-hpp-pane-field-name)
  - [`Pane::Pane`](#libtmux-entities-hpp-pane-pane)
  - [`Pane::connection_identity`](#libtmux-entities-hpp-pane-connection-identity)
  - [`Pane::server`](#libtmux-entities-hpp-pane-server)
  - [`Pane::id`](#libtmux-entities-hpp-pane-id)
  - [`Pane::command`](#libtmux-entities-hpp-pane-command)
  - [`Pane::command`](#libtmux-entities-hpp-pane-command-2)
  - [`Pane::active`](#libtmux-entities-hpp-pane-active)
  - [`Pane::window_id`](#libtmux-entities-hpp-pane-window-id)
  - [`Pane::session_id`](#libtmux-entities-hpp-pane-session-id)
  - [`Pane::index`](#libtmux-entities-hpp-pane-index)
  - [`Pane::title`](#libtmux-entities-hpp-pane-title)
  - [`Pane::title`](#libtmux-entities-hpp-pane-title-2)
  - [`Pane::pid`](#libtmux-entities-hpp-pane-pid)
  - [`Pane::tty`](#libtmux-entities-hpp-pane-tty)
  - [`Pane::tty`](#libtmux-entities-hpp-pane-tty-2)
  - [`Pane::path`](#libtmux-entities-hpp-pane-path)
  - [`Pane::path`](#libtmux-entities-hpp-pane-path-2)
  - [`Pane::width`](#libtmux-entities-hpp-pane-width)
  - [`Pane::height`](#libtmux-entities-hpp-pane-height)
  - [`Pane::dead`](#libtmux-entities-hpp-pane-dead)
  - [`Pane::in_mode`](#libtmux-entities-hpp-pane-in-mode)
  - [`Pane::at_top`](#libtmux-entities-hpp-pane-at-top)
  - [`Pane::at_bottom`](#libtmux-entities-hpp-pane-at-bottom)
  - [`Pane::at_left`](#libtmux-entities-hpp-pane-at-left)
  - [`Pane::at_right`](#libtmux-entities-hpp-pane-at-right)
  - [`Pane::piping`](#libtmux-entities-hpp-pane-piping)
  - [`Pane::left`](#libtmux-entities-hpp-pane-left)
  - [`Pane::top`](#libtmux-entities-hpp-pane-top)
  - [`Pane::exit_status`](#libtmux-entities-hpp-pane-exit-status)
  - [`Pane::session_name`](#libtmux-entities-hpp-pane-session-name)
  - [`Pane::session_name`](#libtmux-entities-hpp-pane-session-name-2)
  - [`Pane::operator==`](#libtmux-entities-hpp-pane-operator)
  - [`Pane::window`](#libtmux-entities-hpp-pane-window)
  - [`Pane::session`](#libtmux-entities-hpp-pane-session)
  - [`Pane::send_text`](#libtmux-entities-hpp-pane-send-text)
  - [`Pane::send_key`](#libtmux-entities-hpp-pane-send-key)
  - [`Pane::send_line`](#libtmux-entities-hpp-pane-send-line)
  - [`Pane::split`](#libtmux-entities-hpp-pane-split)
  - [`Pane::capture`](#libtmux-entities-hpp-pane-capture)
  - [`Pane::capture`](#libtmux-entities-hpp-pane-capture-2)
  - [`Pane::wait_for_text`](#libtmux-entities-hpp-pane-wait-for-text)
  - [`Pane::set_width`](#libtmux-entities-hpp-pane-set-width)
  - [`Pane::set_height`](#libtmux-entities-hpp-pane-set-height)
  - [`Pane::swap_with`](#libtmux-entities-hpp-pane-swap-with)
  - [`Pane::toggle_zoom`](#libtmux-entities-hpp-pane-toggle-zoom)
  - [`Pane::break_out`](#libtmux-entities-hpp-pane-break-out)
  - [`Pane::join`](#libtmux-entities-hpp-pane-join)
  - [`Pane::enter_copy_mode`](#libtmux-entities-hpp-pane-enter-copy-mode)
  - [`Pane::leave_mode`](#libtmux-entities-hpp-pane-leave-mode)
  - [`Pane::pipe_to`](#libtmux-entities-hpp-pane-pipe-to)
  - [`Pane::stop_piping`](#libtmux-entities-hpp-pane-stop-piping)
  - [`Pane::set_title`](#libtmux-entities-hpp-pane-set-title)
  - [`Pane::respawn`](#libtmux-entities-hpp-pane-respawn)
  - [`Pane::clear_history`](#libtmux-entities-hpp-pane-clear-history)
  - [`Pane::expand`](#libtmux-entities-hpp-pane-expand)
  - [`Pane::show_message`](#libtmux-entities-hpp-pane-show-message)
  - [`Pane::paste`](#libtmux-entities-hpp-pane-paste)
  - [`Pane::select`](#libtmux-entities-hpp-pane-select)
  - [`Pane::kill`](#libtmux-entities-hpp-pane-kill)
  - [`Pane::refresh`](#libtmux-entities-hpp-pane-refresh)
  - [`Pane::options`](#libtmux-entities-hpp-pane-options)
  - [`Pane::option`](#libtmux-entities-hpp-pane-option)
  - [`Pane::set_option`](#libtmux-entities-hpp-pane-set-option)
  - [`Pane::unset_option`](#libtmux-entities-hpp-pane-unset-option)
- [`Pane::Field`](#libtmux-entities-hpp-pane-field)
  - [`Pane::Field::id`](#libtmux-entities-hpp-pane-field-id)
  - [`Pane::Field::command`](#libtmux-entities-hpp-pane-field-command)
  - [`Pane::Field::active`](#libtmux-entities-hpp-pane-field-active)
  - [`Pane::Field::window_id`](#libtmux-entities-hpp-pane-field-window-id)
  - [`Pane::Field::session_id`](#libtmux-entities-hpp-pane-field-session-id)
  - [`Pane::Field::index`](#libtmux-entities-hpp-pane-field-index)
  - [`Pane::Field::title`](#libtmux-entities-hpp-pane-field-title)
  - [`Pane::Field::pid`](#libtmux-entities-hpp-pane-field-pid)
  - [`Pane::Field::tty`](#libtmux-entities-hpp-pane-field-tty)
  - [`Pane::Field::path`](#libtmux-entities-hpp-pane-field-path)
  - [`Pane::Field::width`](#libtmux-entities-hpp-pane-field-width)
  - [`Pane::Field::height`](#libtmux-entities-hpp-pane-field-height)
  - [`Pane::Field::dead`](#libtmux-entities-hpp-pane-field-dead)
  - [`Pane::Field::in_mode`](#libtmux-entities-hpp-pane-field-in-mode)
  - [`Pane::Field::at_top`](#libtmux-entities-hpp-pane-field-at-top)
  - [`Pane::Field::at_bottom`](#libtmux-entities-hpp-pane-field-at-bottom)
  - [`Pane::Field::at_left`](#libtmux-entities-hpp-pane-field-at-left)
  - [`Pane::Field::at_right`](#libtmux-entities-hpp-pane-field-at-right)
  - [`Pane::Field::piping`](#libtmux-entities-hpp-pane-field-piping)
  - [`Pane::Field::left`](#libtmux-entities-hpp-pane-field-left)
  - [`Pane::Field::top`](#libtmux-entities-hpp-pane-field-top)
  - [`Pane::Field::exit_status`](#libtmux-entities-hpp-pane-field-exit-status)
  - [`Pane::Field::count_`](#libtmux-entities-hpp-pane-field-count)
- [`Command`](#libtmux-entities-hpp-command)
  - [`Command::kNoun`](#libtmux-entities-hpp-command-knoun)
  - [`Command::kFields`](#libtmux-entities-hpp-command-kfields)
  - [`Command::field_name`](#libtmux-entities-hpp-command-field-name)
  - [`Command::Command`](#libtmux-entities-hpp-command-command)
  - [`Command::connection_identity`](#libtmux-entities-hpp-command-connection-identity)
  - [`Command::server`](#libtmux-entities-hpp-command-server)
  - [`Command::name`](#libtmux-entities-hpp-command-name)
  - [`Command::name`](#libtmux-entities-hpp-command-name-2)
  - [`Command::alias`](#libtmux-entities-hpp-command-alias)
  - [`Command::alias`](#libtmux-entities-hpp-command-alias-2)
  - [`Command::usage`](#libtmux-entities-hpp-command-usage)
  - [`Command::usage`](#libtmux-entities-hpp-command-usage-2)
  - [`Command::operator==`](#libtmux-entities-hpp-command-operator)
- [`Command::Field`](#libtmux-entities-hpp-command-field)
  - [`Command::Field::name`](#libtmux-entities-hpp-command-field-name-2)
  - [`Command::Field::alias`](#libtmux-entities-hpp-command-field-alias)
  - [`Command::Field::usage`](#libtmux-entities-hpp-command-field-usage)
  - [`Command::Field::count_`](#libtmux-entities-hpp-command-field-count)
- [`Buffer`](#libtmux-entities-hpp-buffer)
  - [`Buffer::kNoun`](#libtmux-entities-hpp-buffer-knoun)
  - [`Buffer::kFields`](#libtmux-entities-hpp-buffer-kfields)
  - [`Buffer::field_name`](#libtmux-entities-hpp-buffer-field-name)
  - [`Buffer::Buffer`](#libtmux-entities-hpp-buffer-buffer)
  - [`Buffer::connection_identity`](#libtmux-entities-hpp-buffer-connection-identity)
  - [`Buffer::server`](#libtmux-entities-hpp-buffer-server)
  - [`Buffer::name`](#libtmux-entities-hpp-buffer-name)
  - [`Buffer::name`](#libtmux-entities-hpp-buffer-name-2)
  - [`Buffer::size`](#libtmux-entities-hpp-buffer-size)
  - [`Buffer::sample`](#libtmux-entities-hpp-buffer-sample)
  - [`Buffer::sample`](#libtmux-entities-hpp-buffer-sample-2)
  - [`Buffer::created`](#libtmux-entities-hpp-buffer-created)
  - [`Buffer::operator==`](#libtmux-entities-hpp-buffer-operator)
  - [`Buffer::contents`](#libtmux-entities-hpp-buffer-contents)
  - [`Buffer::remove`](#libtmux-entities-hpp-buffer-remove)
- [`Buffer::Field`](#libtmux-entities-hpp-buffer-field)
  - [`Buffer::Field::name`](#libtmux-entities-hpp-buffer-field-name-2)
  - [`Buffer::Field::size`](#libtmux-entities-hpp-buffer-field-size)
  - [`Buffer::Field::sample`](#libtmux-entities-hpp-buffer-field-sample)
  - [`Buffer::Field::created`](#libtmux-entities-hpp-buffer-field-created)
  - [`Buffer::Field::count_`](#libtmux-entities-hpp-buffer-field-count)
- [`Client`](#libtmux-entities-hpp-client)
  - [`Client::kNoun`](#libtmux-entities-hpp-client-knoun)
  - [`Client::kFields`](#libtmux-entities-hpp-client-kfields)
  - [`Client::field_name`](#libtmux-entities-hpp-client-field-name)
  - [`Client::Client`](#libtmux-entities-hpp-client-client)
  - [`Client::connection_identity`](#libtmux-entities-hpp-client-connection-identity)
  - [`Client::server`](#libtmux-entities-hpp-client-server)
  - [`Client::name`](#libtmux-entities-hpp-client-name)
  - [`Client::name`](#libtmux-entities-hpp-client-name-2)
  - [`Client::session_name`](#libtmux-entities-hpp-client-session-name)
  - [`Client::session_name`](#libtmux-entities-hpp-client-session-name-2)
  - [`Client::read_only`](#libtmux-entities-hpp-client-read-only)
  - [`Client::tty`](#libtmux-entities-hpp-client-tty)
  - [`Client::tty`](#libtmux-entities-hpp-client-tty-2)
  - [`Client::width`](#libtmux-entities-hpp-client-width)
  - [`Client::height`](#libtmux-entities-hpp-client-height)
  - [`Client::created`](#libtmux-entities-hpp-client-created)
  - [`Client::last_activity`](#libtmux-entities-hpp-client-last-activity)
  - [`Client::terminal`](#libtmux-entities-hpp-client-terminal)
  - [`Client::terminal`](#libtmux-entities-hpp-client-terminal-2)
  - [`Client::control_mode`](#libtmux-entities-hpp-client-control-mode)
  - [`Client::pid`](#libtmux-entities-hpp-client-pid)
  - [`Client::active_pane_id`](#libtmux-entities-hpp-client-active-pane-id)
  - [`Client::flags`](#libtmux-entities-hpp-client-flags)
  - [`Client::flags`](#libtmux-entities-hpp-client-flags-2)
  - [`Client::window_id`](#libtmux-entities-hpp-client-window-id)
  - [`Client::operator==`](#libtmux-entities-hpp-client-operator)
  - [`Client::session`](#libtmux-entities-hpp-client-session)
  - [`Client::switch_to`](#libtmux-entities-hpp-client-switch-to)
  - [`Client::detach`](#libtmux-entities-hpp-client-detach)
  - [`Client::refresh`](#libtmux-entities-hpp-client-refresh)
- [`Client::Field`](#libtmux-entities-hpp-client-field)
  - [`Client::Field::name`](#libtmux-entities-hpp-client-field-name-2)
  - [`Client::Field::session_name`](#libtmux-entities-hpp-client-field-session-name)
  - [`Client::Field::read_only`](#libtmux-entities-hpp-client-field-read-only)
  - [`Client::Field::tty`](#libtmux-entities-hpp-client-field-tty)
  - [`Client::Field::width`](#libtmux-entities-hpp-client-field-width)
  - [`Client::Field::height`](#libtmux-entities-hpp-client-field-height)
  - [`Client::Field::created`](#libtmux-entities-hpp-client-field-created)
  - [`Client::Field::last_activity`](#libtmux-entities-hpp-client-field-last-activity)
  - [`Client::Field::terminal`](#libtmux-entities-hpp-client-field-terminal)
  - [`Client::Field::control_mode`](#libtmux-entities-hpp-client-field-control-mode)
  - [`Client::Field::pid`](#libtmux-entities-hpp-client-field-pid)
  - [`Client::Field::active_pane_id`](#libtmux-entities-hpp-client-field-active-pane-id)
  - [`Client::Field::flags`](#libtmux-entities-hpp-client-field-flags)
  - [`Client::Field::window_id`](#libtmux-entities-hpp-client-field-window-id)
  - [`Client::Field::count_`](#libtmux-entities-hpp-client-field-count)
- [`std::hash<libtmux::EntityId<Kind>>`](#libtmux-entities-hpp-std-hash-libtmux-entityid-kind)
  - [`std::hash<libtmux::EntityId<Kind>>::operator()`](#libtmux-entities-hpp-std-hash-libtmux-entityid-kind-operator)
- [`std::hash<libtmux::Session>`](#libtmux-entities-hpp-std-hash-libtmux-session)
  - [`std::hash<libtmux::Session>::operator()`](#libtmux-entities-hpp-std-hash-libtmux-session-operator)
- [`std::hash<libtmux::Window>`](#libtmux-entities-hpp-std-hash-libtmux-window)
  - [`std::hash<libtmux::Window>::operator()`](#libtmux-entities-hpp-std-hash-libtmux-window-operator)
- [`std::hash<libtmux::Pane>`](#libtmux-entities-hpp-std-hash-libtmux-pane)
  - [`std::hash<libtmux::Pane>::operator()`](#libtmux-entities-hpp-std-hash-libtmux-pane-operator)
- [`std::hash<libtmux::Client>`](#libtmux-entities-hpp-std-hash-libtmux-client)
  - [`std::hash<libtmux::Client>::operator()`](#libtmux-entities-hpp-std-hash-libtmux-client-operator)
- [`Free symbols`](#libtmux-entities-hpp-free-symbols)
  - [`SessionId`](#libtmux-entities-hpp-free-symbols-sessionid)
  - [`WindowId`](#libtmux-entities-hpp-free-symbols-windowid)
  - [`PaneId`](#libtmux-entities-hpp-free-symbols-paneid)
  - [`operator<<`](#libtmux-entities-hpp-free-symbols-operator)
  - [`operator<<`](#libtmux-entities-hpp-free-symbols-operator-2)
  - [`operator<<`](#libtmux-entities-hpp-free-symbols-operator-3)
  - [`operator<<`](#libtmux-entities-hpp-free-symbols-operator-4)
  - [`operator<<`](#libtmux-entities-hpp-free-symbols-operator-5)
  - [`to_string`](#libtmux-entities-hpp-free-symbols-to-string)
  - [`to_string`](#libtmux-entities-hpp-free-symbols-to-string-2)
  - [`to_string`](#libtmux-entities-hpp-free-symbols-to-string-3)
  - [`to_string`](#libtmux-entities-hpp-free-symbols-to-string-4)
  - [`session::id`](#libtmux-entities-hpp-free-symbols-session-id)
  - [`session::name`](#libtmux-entities-hpp-free-symbols-session-name)
  - [`session::attached`](#libtmux-entities-hpp-free-symbols-session-attached)
  - [`session::path`](#libtmux-entities-hpp-free-symbols-session-path)
  - [`session::group`](#libtmux-entities-hpp-free-symbols-session-group)
  - [`session::grouped`](#libtmux-entities-hpp-free-symbols-session-grouped)
  - [`session::client_count`](#libtmux-entities-hpp-free-symbols-session-client-count)
  - [`session::window_count`](#libtmux-entities-hpp-free-symbols-session-window-count)
  - [`session::created`](#libtmux-entities-hpp-free-symbols-session-created)
  - [`window::id`](#libtmux-entities-hpp-free-symbols-window-id)
  - [`window::name`](#libtmux-entities-hpp-free-symbols-window-name)
  - [`window::active`](#libtmux-entities-hpp-free-symbols-window-active)
  - [`window::session_id`](#libtmux-entities-hpp-free-symbols-window-session-id)
  - [`window::session_name`](#libtmux-entities-hpp-free-symbols-window-session-name)
  - [`window::layout`](#libtmux-entities-hpp-free-symbols-window-layout)
  - [`window::zoomed`](#libtmux-entities-hpp-free-symbols-window-zoomed)
  - [`window::bell`](#libtmux-entities-hpp-free-symbols-window-bell)
  - [`window::activity`](#libtmux-entities-hpp-free-symbols-window-activity)
  - [`window::index`](#libtmux-entities-hpp-free-symbols-window-index)
  - [`window::pane_count`](#libtmux-entities-hpp-free-symbols-window-pane-count)
  - [`window::width`](#libtmux-entities-hpp-free-symbols-window-width)
  - [`window::height`](#libtmux-entities-hpp-free-symbols-window-height)
  - [`window::linked_sessions`](#libtmux-entities-hpp-free-symbols-window-linked-sessions)
  - [`pane::id`](#libtmux-entities-hpp-free-symbols-pane-id)
  - [`pane::command`](#libtmux-entities-hpp-free-symbols-pane-command)
  - [`pane::active`](#libtmux-entities-hpp-free-symbols-pane-active)
  - [`pane::window_id`](#libtmux-entities-hpp-free-symbols-pane-window-id)
  - [`pane::session_id`](#libtmux-entities-hpp-free-symbols-pane-session-id)
  - [`pane::session_name`](#libtmux-entities-hpp-free-symbols-pane-session-name)
  - [`pane::title`](#libtmux-entities-hpp-free-symbols-pane-title)
  - [`pane::tty`](#libtmux-entities-hpp-free-symbols-pane-tty)
  - [`pane::path`](#libtmux-entities-hpp-free-symbols-pane-path)
  - [`pane::dead`](#libtmux-entities-hpp-free-symbols-pane-dead)
  - [`pane::in_mode`](#libtmux-entities-hpp-free-symbols-pane-in-mode)
  - [`pane::index`](#libtmux-entities-hpp-free-symbols-pane-index)
  - [`pane::pid`](#libtmux-entities-hpp-free-symbols-pane-pid)
  - [`pane::width`](#libtmux-entities-hpp-free-symbols-pane-width)
  - [`pane::height`](#libtmux-entities-hpp-free-symbols-pane-height)
  - [`pane::at_top`](#libtmux-entities-hpp-free-symbols-pane-at-top)
  - [`pane::at_bottom`](#libtmux-entities-hpp-free-symbols-pane-at-bottom)
  - [`pane::at_left`](#libtmux-entities-hpp-free-symbols-pane-at-left)
  - [`pane::at_right`](#libtmux-entities-hpp-free-symbols-pane-at-right)
  - [`pane::piping`](#libtmux-entities-hpp-free-symbols-pane-piping)
  - [`pane::left`](#libtmux-entities-hpp-free-symbols-pane-left)
  - [`pane::top`](#libtmux-entities-hpp-free-symbols-pane-top)
  - [`pane::exit_status`](#libtmux-entities-hpp-free-symbols-pane-exit-status)
  - [`client::name`](#libtmux-entities-hpp-free-symbols-client-name)
  - [`client::session_name`](#libtmux-entities-hpp-free-symbols-client-session-name)
  - [`client::read_only`](#libtmux-entities-hpp-free-symbols-client-read-only)
  - [`client::tty`](#libtmux-entities-hpp-free-symbols-client-tty)
  - [`client::terminal`](#libtmux-entities-hpp-free-symbols-client-terminal)
  - [`client::control_mode`](#libtmux-entities-hpp-free-symbols-client-control-mode)
  - [`client::width`](#libtmux-entities-hpp-free-symbols-client-width)
  - [`client::height`](#libtmux-entities-hpp-free-symbols-client-height)
  - [`client::created`](#libtmux-entities-hpp-free-symbols-client-created)
  - [`client::last_activity`](#libtmux-entities-hpp-free-symbols-client-last-activity)
  - [`client::pid`](#libtmux-entities-hpp-free-symbols-client-pid)
  - [`client::active_pane_id`](#libtmux-entities-hpp-free-symbols-client-active-pane-id)
  - [`client::flags`](#libtmux-entities-hpp-free-symbols-client-flags)
  - [`client::window_id`](#libtmux-entities-hpp-free-symbols-client-window-id)
  - [`command::name`](#libtmux-entities-hpp-free-symbols-command-name)
  - [`command::alias`](#libtmux-entities-hpp-free-symbols-command-alias)
  - [`command::usage`](#libtmux-entities-hpp-free-symbols-command-usage)
  - [`buffer::name`](#libtmux-entities-hpp-free-symbols-buffer-name)
  - [`buffer::size`](#libtmux-entities-hpp-free-symbols-buffer-size)
  - [`buffer::sample`](#libtmux-entities-hpp-free-symbols-buffer-sample)
  - [`buffer::created`](#libtmux-entities-hpp-free-symbols-buffer-created)

<a id="libtmux-entities-hpp-splitoptions"></a>
### `SplitOptions`

```cpp
struct SplitOptions;
```

<a id="libtmux-entities-hpp-splitoptions-horizontal"></a>
#### `SplitOptions::horizontal`

```cpp
bool horizontal{false};
```
Side by side. tmux stacks by default.

<a id="libtmux-entities-hpp-splitoptions-before"></a>
#### `SplitOptions::before`

```cpp
bool before{false};
```
Before the target rather than after it.

<a id="libtmux-entities-hpp-splitoptions-full-size"></a>
#### `SplitOptions::full_size`

```cpp
bool full_size{false};
```
Spanning the full width or height of the window rather than of the pane.

<a id="libtmux-entities-hpp-splitoptions-start-directory"></a>
#### `SplitOptions::start_directory`

```cpp
std::optional<std::string> start_directory{};
```
Where the new pane starts. Absent inherits from the window.

<a id="libtmux-entities-hpp-splitoptions-shell-command"></a>
#### `SplitOptions::shell_command`

```cpp
std::optional<std::string> shell_command{};
```
Run this instead of the default shell.

<a id="libtmux-entities-hpp-splitoptions-percentage"></a>
#### `SplitOptions::percentage`

```cpp
std::optional<long long> percentage{};
```
Size as a percentage of the space being divided.

<a id="libtmux-entities-hpp-splitoptions-focus"></a>
#### `SplitOptions::focus`

```cpp
bool focus{false};
```
Make the new pane the active one.

<a id="libtmux-entities-hpp-splitoptions-environment"></a>
#### `SplitOptions::environment`

```cpp
std::vector<std::pair<std::string, std::string>> environment{};
```
Variables the new process starts with, on top of what tmux passes down.  Pairs rather than `NAME=value` strings: tmux takes a `-e` without an `=` without complaint and creates nothing, so the pair is joined here and a name carrying an `=` is refused where the command is built.  An empty value sets the variable to empty. It does not remove it.

<a id="libtmux-entities-hpp-newwindowoptions"></a>
### `NewWindowOptions`

What a new window is created as, and where it lands.  Placing a window after the current one shifts the windows above it up, so an index a caller is holding can change.

```cpp
struct NewWindowOptions;
```

<a id="libtmux-entities-hpp-newwindowoptions-name"></a>
#### `NewWindowOptions::name`

```cpp
std::optional<std::string> name{};
```
Required and non-empty; creation refuses an absent or empty name.

<a id="libtmux-entities-hpp-newwindowoptions-start-directory"></a>
#### `NewWindowOptions::start_directory`

```cpp
std::optional<std::string> start_directory{};
```

<a id="libtmux-entities-hpp-newwindowoptions-shell-command"></a>
#### `NewWindowOptions::shell_command`

```cpp
std::optional<std::string> shell_command{};
```

<a id="libtmux-entities-hpp-newwindowoptions-after-current"></a>
#### `NewWindowOptions::after_current`

```cpp
bool after_current{false};
```
Immediately after the current window rather than at the end.

<a id="libtmux-entities-hpp-newwindowoptions-index"></a>
#### `NewWindowOptions::index`

```cpp
std::optional<long long> index{};
```
Put the window at this index rather than at the next free one.  tmux refuses an index already in use rather than shifting anything, and that refusal is kept: a workspace rebuilt over a running one should say so rather than quietly land somewhere else.

<a id="libtmux-entities-hpp-newwindowoptions-focus"></a>
#### `NewWindowOptions::focus`

```cpp
bool focus{false};
```

<a id="libtmux-entities-hpp-newwindowoptions-environment"></a>
#### `NewWindowOptions::environment`

```cpp
std::vector<std::pair<std::string, std::string>> environment{};
```
Variables the new process starts with, on top of what tmux passes down.  Pairs rather than `NAME=value` strings: tmux takes a `-e` without an `=` without complaint and creates nothing, so the pair is joined here and a name carrying an `=` is refused where the command is built.  An empty value sets the variable to empty. It does not remove it.

<a id="libtmux-entities-hpp-newsessionoptions"></a>
### `NewSessionOptions`

What a new session is created as, including its first window.  tmux always creates a first window, so the fields naming one are not optional in effect — leaving them absent takes tmux's defaults rather than creating nothing.

```cpp
struct NewSessionOptions;
```

<a id="libtmux-entities-hpp-newsessionoptions-name"></a>
#### `NewSessionOptions::name`

```cpp
std::optional<std::string> name{};
```
Required and non-empty; creation refuses an absent or empty name.

<a id="libtmux-entities-hpp-newsessionoptions-start-directory"></a>
#### `NewSessionOptions::start_directory`

```cpp
std::optional<std::string> start_directory{};
```

<a id="libtmux-entities-hpp-newsessionoptions-first-window-name"></a>
#### `NewSessionOptions::first_window_name`

```cpp
std::optional<std::string> first_window_name{};
```
The name of the window the session starts with.

<a id="libtmux-entities-hpp-newsessionoptions-shell-command"></a>
#### `NewSessionOptions::shell_command`

```cpp
std::optional<std::string> shell_command{};
```

<a id="libtmux-entities-hpp-newsessionoptions-width"></a>
#### `NewSessionOptions::width`

```cpp
std::optional<long long> width{};
```
The size tmux gives the session while no client is attached. Without it a detached session is 80x24, and a pane that reports its size to a program reports that.

<a id="libtmux-entities-hpp-newsessionoptions-height"></a>
#### `NewSessionOptions::height`

```cpp
std::optional<long long> height{};
```

<a id="libtmux-entities-hpp-newsessionoptions-environment"></a>
#### `NewSessionOptions::environment`

```cpp
std::vector<std::pair<std::string, std::string>> environment{};
```
Variables the new process starts with, on top of what tmux passes down.  Pairs rather than `NAME=value` strings: tmux takes a `-e` without an `=` without complaint and creates nothing, so the pair is joined here and a name carrying an `=` is refused where the command is built.  An empty value sets the variable to empty. It does not remove it.

<a id="libtmux-entities-hpp-respawnoptions"></a>
### `RespawnOptions`

```cpp
struct RespawnOptions;
```

<a id="libtmux-entities-hpp-respawnoptions-replace-running"></a>
#### `RespawnOptions::replace_running`

```cpp
bool replace_running{false};
```

<a id="libtmux-entities-hpp-respawnoptions-start-directory"></a>
#### `RespawnOptions::start_directory`

```cpp
std::optional<std::string> start_directory{};
```
Where the replacement process starts. Absent inherits the pane's current directory. The command builder escapes tmux format markers once.

<a id="libtmux-entities-hpp-pasteoptions"></a>
### `PasteOptions`

```cpp
struct PasteOptions;
```

<a id="libtmux-entities-hpp-pasteoptions-consume"></a>
#### `PasteOptions::consume`

```cpp
bool consume{false};
```
Delete the buffer once pasted (`paste-buffer -d`).

<a id="libtmux-entities-hpp-pasteoptions-bracketed"></a>
#### `PasteOptions::bracketed`

```cpp
bool bracketed{false};
```
Wrap pasted bytes in bracketed-paste sequences (`paste-buffer -p`).

<a id="libtmux-entities-hpp-captureoptions"></a>
### `CaptureOptions`

Which part of a pane's screen and scrollback a capture reads.  A capture reads what the pane is showing, so a line the program redrew is the redrawn one and a line scrolled past the history limit is gone.

```cpp
struct CaptureOptions;
```

<a id="libtmux-entities-hpp-captureoptions-start-line"></a>
#### `CaptureOptions::start_line`

```cpp
std::optional<long long> start_line{};
```
Where to start, counting back into the scrollback. Absent starts at the top of the visible pane.

<a id="libtmux-entities-hpp-captureoptions-end-line"></a>
#### `CaptureOptions::end_line`

```cpp
std::optional<long long> end_line{};
```

<a id="libtmux-entities-hpp-captureoptions-whole-history"></a>
#### `CaptureOptions::whole_history`

```cpp
bool whole_history{false};
```
Everything tmux still remembers, which is what a caller reading history usually means.

<a id="libtmux-entities-hpp-captureoptions-join-wrapped"></a>
#### `CaptureOptions::join_wrapped`

```cpp
bool join_wrapped{false};
```
Join a line tmux wrapped back into the one line it was.

<a id="libtmux-entities-hpp-captureoptions-with-escape-sequences"></a>
#### `CaptureOptions::with_escape_sequences`

```cpp
bool with_escape_sequences{false};
```
Keep the escape sequences rather than the text they produced.

<a id="libtmux-entities-hpp-captureoptions-keep-trailing-spaces"></a>
#### `CaptureOptions::keep_trailing_spaces`

```cpp
bool keep_trailing_spaces{false};
```
Keep the spaces at the end of a line, which tmux otherwise trims.

<a id="libtmux-entities-hpp-captureoptions-output-limit"></a>
#### `CaptureOptions::output_limit`

```cpp
std::optional<std::size_t> output_limit{};
```
How much of the answer this call is prepared to hold. A scrollback can be far larger than the default, and one that does not fit is reported.

<a id="libtmux-entities-hpp-entityid"></a>
### `EntityId`

A tmux object id, typed by what it names.  tmux spells these `$0`, `@1` and `%2`. The prefix says which kind it is, and nothing in the type did: six accessors returned `std::string_view`, so a window id compiled wherever a pane id belonged, and `pane.id() == window.id()` was a comparison that can never be true but always built.  The string is reached through `value()` (borrowed view, deleted on rvalues) or `str()` (owned `std::string`, safe past the snapshot's lifetime) rather than through an implicit conversion. A conversion is what let the mix-up through in the first place: with one, every `std::string_view` parameter accepts any id again, and this would read as type safety while providing none.  An `EntityId` owns its `std::string` storage so saving `auto id = pane.id()` outlives the snapshot that produced it. Comparing an id to plain text still works, because that cannot confuse two kinds — `pane.id() == "%0"` asks something answerable. Comparing two ids of different kinds does not compile.

```cpp
template <typename Kind> class EntityId;
```

<a id="libtmux-entities-hpp-entityid-entityid"></a>
#### `EntityId::EntityId`

```cpp
EntityId() = default;
```

<a id="libtmux-entities-hpp-entityid-entityid-2"></a>
#### `EntityId::EntityId`

```cpp
explicit EntityId(std::string_view value);
```

<a id="libtmux-entities-hpp-entityid-value"></a>
#### `EntityId::value`

```cpp
[[nodiscard]] std::string_view value() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-entityid-value-2"></a>
#### `EntityId::value`

```cpp
std::string_view value() const&& = LIBTMUX_DELETED( "keep the EntityId alive while borrowing a string_view, or call str()");
```

<a id="libtmux-entities-hpp-entityid-str"></a>
#### `EntityId::str`

```cpp
[[nodiscard]] const std::string& str() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-entityid-str-2"></a>
#### `EntityId::str`

```cpp
[[nodiscard]] std::string str() && noexcept;
```

<a id="libtmux-entities-hpp-entityid-str-3"></a>
#### `EntityId::str`

```cpp
[[nodiscard]] std::string str() const&&;
```

<a id="libtmux-entities-hpp-entityid-empty"></a>
#### `EntityId::empty`

```cpp
[[nodiscard]] bool empty() const noexcept;
```

<a id="libtmux-entities-hpp-entityid-operator"></a>
#### `EntityId::operator==`

```cpp
[[nodiscard]] friend bool operator==(const EntityId& left, const EntityId& right) noexcept;
```

<a id="libtmux-entities-hpp-entityid-operator-2"></a>
#### `EntityId::operator==`

```cpp
[[nodiscard]] friend bool operator==(const EntityId& left, std::string_view right) noexcept;
```

<a id="libtmux-entities-hpp-entityid-operator-3"></a>
#### `EntityId::operator<=>`

```cpp
[[nodiscard]] friend auto operator<=>(const EntityId& left, const EntityId& right) noexcept;
```

<a id="libtmux-entities-hpp-attachcommand"></a>
### `AttachCommand`

An attach argv and the private route selecting this server incarnation. Keep it alive until the client exits; same-process `exec` leaves the route on disk.

```cpp
class AttachCommand final;
```

<a id="libtmux-entities-hpp-attachcommand-attachcommand"></a>
#### `AttachCommand::AttachCommand`

```cpp
AttachCommand(const AttachCommand&) noexcept;
```

<a id="libtmux-entities-hpp-attachcommand-attachcommand-2"></a>
#### `AttachCommand::AttachCommand`

```cpp
AttachCommand(AttachCommand&&) noexcept;
```

<a id="libtmux-entities-hpp-attachcommand-operator"></a>
#### `AttachCommand::operator=`

```cpp
AttachCommand& operator=(const AttachCommand&) noexcept;
```

<a id="libtmux-entities-hpp-attachcommand-operator-2"></a>
#### `AttachCommand::operator=`

```cpp
AttachCommand& operator=(AttachCommand&&) noexcept;
```

<a id="libtmux-entities-hpp-attachcommand-attachcommand-3"></a>
#### `AttachCommand::~AttachCommand`

```cpp
~AttachCommand();
```

<a id="libtmux-entities-hpp-attachcommand-argv"></a>
#### `AttachCommand::argv`

```cpp
[[nodiscard]] const std::vector<std::string>& argv() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
Exec-order arguments; empty after this value is moved from.

<a id="libtmux-entities-hpp-attachcommand-argv-2"></a>
#### `AttachCommand::argv`

```cpp
const std::vector<std::string>& argv() const&& = LIBTMUX_DELETED("keep the AttachCommand alive while using its argv()");
```

<a id="libtmux-entities-hpp-session"></a>
### `Session`

One session as one listing saw it.  Field accessors read the captured snapshot locally and never invoke tmux. Methods returning `expected` may invoke tmux and do not throw to report tmux failures. Equality compares the server incarnation and session id together, so a handle kept across a server restart does not match a reused `$0`.

```cpp
class Session;
```

<a id="libtmux-entities-hpp-session-knoun"></a>
#### `Session::kNoun`

```cpp
static constexpr std::string_view kNoun{"session"};
```

<a id="libtmux-entities-hpp-session-kfields"></a>
#### `Session::kFields`

```cpp
static constexpr std::array kFields = detail::make_field_names<Field>({{ {Field::id, "session_id"}, {Field::name, "session_name"}, {Field::attached, "session_attached"}, {Field::windows, "session_windows"}, {Field::path, "session_path"}, {Field::created, "session_created"}, {Field::group, "session_group"}, {Field::grouped, "session_grouped"}, }});
```

<a id="libtmux-entities-hpp-session-field-name"></a>
#### `Session::field_name`

```cpp
[[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept;
```

<a id="libtmux-entities-hpp-session-session"></a>
#### `Session::Session`

```cpp
Session(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept;
```

<a id="libtmux-entities-hpp-session-connection-identity"></a>
#### `Session::connection_identity`

```cpp
using Row::connection_identity;
```

<a id="libtmux-entities-hpp-session-server"></a>
#### `Session::server`

```cpp
using Row::server;
```

<a id="libtmux-entities-hpp-session-id"></a>
#### `Session::id`

```cpp
[[nodiscard]] SessionId id() const;
```

<a id="libtmux-entities-hpp-session-name"></a>
#### `Session::name`

```cpp
[[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-session-name-2"></a>
#### `Session::name`

```cpp
std::string_view name() const&& = LIBTMUX_DELETED("keep the Session alive while using its name()");
```

<a id="libtmux-entities-hpp-session-attached"></a>
#### `Session::attached`

```cpp
[[nodiscard]] bool attached() const noexcept;
```
`session_attached` counts clients rather than rendering a flag, so any count other than zero means attached.

<a id="libtmux-entities-hpp-session-client-count"></a>
#### `Session::client_count`

```cpp
[[nodiscard]] long long client_count() const noexcept;
```

<a id="libtmux-entities-hpp-session-window-count"></a>
#### `Session::window_count`

```cpp
[[nodiscard]] long long window_count() const noexcept;
```

<a id="libtmux-entities-hpp-session-path"></a>
#### `Session::path`

```cpp
[[nodiscard]] std::string_view path() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
The directory a new window starts in, not the shell's current directory.

<a id="libtmux-entities-hpp-session-path-2"></a>
#### `Session::path`

```cpp
std::string_view path() const&& = LIBTMUX_DELETED("keep the Session alive while using its path()");
```

<a id="libtmux-entities-hpp-session-created"></a>
#### `Session::created`

```cpp
[[nodiscard]] std::chrono::sys_seconds created() const noexcept;
```

<a id="libtmux-entities-hpp-session-group"></a>
#### `Session::group`

```cpp
[[nodiscard]] std::string_view group() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
Empty unless the session belongs to a group sharing its windows.

<a id="libtmux-entities-hpp-session-group-2"></a>
#### `Session::group`

```cpp
std::string_view group() const&& = LIBTMUX_DELETED("keep the Session alive while using its group()");
```

<a id="libtmux-entities-hpp-session-grouped"></a>
#### `Session::grouped`

```cpp
[[nodiscard]] bool grouped() const noexcept;
```

<a id="libtmux-entities-hpp-session-operator"></a>
#### `Session::operator==`

```cpp
[[nodiscard]] bool operator==(const Session& other) const noexcept;
```
Two values are the same session when they name the same tmux object on the same connection — not when they were listed at the same moment. A session refreshed after a rename equals the one it was refreshed from.

<a id="libtmux-entities-hpp-session-windows"></a>
#### `Session::windows`

```cpp
[[nodiscard]] expected<std::vector<Window>, CommandFailure> windows() const;
```

<a id="libtmux-entities-hpp-session-panes"></a>
#### `Session::panes`

```cpp
[[nodiscard]] expected<std::vector<Pane>, CommandFailure> panes() const;
```

<a id="libtmux-entities-hpp-session-active-window"></a>
#### `Session::active_window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> active_window() const;
```

<a id="libtmux-entities-hpp-session-active-pane"></a>
#### `Session::active_pane`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> active_pane() const;
```

<a id="libtmux-entities-hpp-session-select-next-window"></a>
#### `Session::select_next_window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> select_next_window() const;
```
Move the selection, and answer with the window it landed on.  Named for what they do rather than for what they return: `next_window()` would read as a question, and these change which window is active.  Relative navigation is tmux's to perform, not a caller's to compute. Next and previous wrap around the window list, and "last" means the previously selected window — state only the server holds, which a caller listing windows has no way to reconstruct.  Each fails when there is nowhere to go, as tmux does: a session with one window refuses all three rather than selecting the window already active.

<a id="libtmux-entities-hpp-session-select-previous-window"></a>
#### `Session::select_previous_window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> select_previous_window() const;
```

<a id="libtmux-entities-hpp-session-select-last-window"></a>
#### `Session::select_last_window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> select_last_window() const;
```

<a id="libtmux-entities-hpp-session-new-window"></a>
#### `Session::new_window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> new_window(std::string_view name) const;
```
Created detached: a library call that stole the terminal would be a surprise, and attaching is a separate decision.

<a id="libtmux-entities-hpp-session-new-window-2"></a>
#### `Session::new_window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> new_window(NewWindowOptions options) const;
```

<a id="libtmux-entities-hpp-session-rename"></a>
#### `Session::rename`

```cpp
[[nodiscard]] expected<void, CommandFailure> rename(std::string_view name) const;
```
Refuses an empty name before tmux runs.

<a id="libtmux-entities-hpp-session-kill"></a>
#### `Session::kill`

```cpp
[[nodiscard]] expected<void, CommandFailure> kill() const;
```

<a id="libtmux-entities-hpp-session-refresh"></a>
#### `Session::refresh`

```cpp
[[nodiscard]] expected<Session, CommandFailure> refresh() const;
```

<a id="libtmux-entities-hpp-session-options"></a>
#### `Session::options`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> options() const;
```
Session options. Reading reports the value tmux would use, marking one that comes from a wider scope as inherited rather than hiding it.

<a id="libtmux-entities-hpp-session-option"></a>
#### `Session::option`

```cpp
[[nodiscard]] expected<OptionEntry, CommandFailure> option(std::string_view name) const;
```

<a id="libtmux-entities-hpp-session-set-option"></a>
#### `Session::set_option`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_option(std::string_view name, std::string_view value) const;
```

<a id="libtmux-entities-hpp-session-unset-option"></a>
#### `Session::unset_option`

```cpp
[[nodiscard]] expected<void, CommandFailure> unset_option(std::string_view name) const;
```
Remove the value set here, so the wider scope shows through again.

<a id="libtmux-entities-hpp-session-attach-command"></a>
#### `Session::attach_command`

```cpp
[[nodiscard]] expected<AttachCommand, CommandFailure> attach_command() const;
```
A command line that attaches a terminal to this session.  Not a method that attaches: a tmux client needs a terminal, and every command this library runs talks to it through pipes, so an attach it performed itself could only ever fail. Spawn the returned argv and retain the value until that client exits.

<a id="libtmux-entities-hpp-session-detach-clients"></a>
#### `Session::detach_clients`

```cpp
[[nodiscard]] expected<void, CommandFailure> detach_clients() const;
```
Send every client here away, leaving the session running.

<a id="libtmux-entities-hpp-session-expand"></a>
#### `Session::expand`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> expand(std::string_view format) const;
```
Ask tmux to expand a format against this session. The fields above are what a session is; this reaches the rest of tmux's vocabulary without a method per variable.  A target tmux cannot find is not an error to tmux. It expands the fields it cannot resolve to nothing, prints the literals around them, and exits zero — so a session that has been killed answers with a blank that reads like a value. This asks for the session's own id alongside the caller's format and reports `missing` when the answer is not this session.

<a id="libtmux-entities-hpp-session-show-message"></a>
#### `Session::show_message`

```cpp
[[nodiscard]] expected<void, CommandFailure> show_message(std::string_view text) const;
```
Put a message on the status line of every client attached here, and send it to a control client as `%message`.  tmux expands the text as a format, so a `#{...}` in it is substituted rather than shown. Text built from data belongs in `escape_literal` first.

<a id="libtmux-entities-hpp-session-hooks"></a>
#### `Session::hooks`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> hooks() const;
```

<a id="libtmux-entities-hpp-session-set-hook"></a>
#### `Session::set_hook`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_hook(std::string_view name, std::string_view command) const;
```

<a id="libtmux-entities-hpp-session-field"></a>
### `Session::Field`

```cpp
enum class Field : std::uint8_t;
```

<a id="libtmux-entities-hpp-session-field-id"></a>
#### `Session::Field::id` — `id,`

<a id="libtmux-entities-hpp-session-field-name-2"></a>
#### `Session::Field::name` — `name,`

<a id="libtmux-entities-hpp-session-field-attached"></a>
#### `Session::Field::attached` — `attached,`

<a id="libtmux-entities-hpp-session-field-windows"></a>
#### `Session::Field::windows` — `windows,`

<a id="libtmux-entities-hpp-session-field-path"></a>
#### `Session::Field::path` — `path,`

<a id="libtmux-entities-hpp-session-field-created"></a>
#### `Session::Field::created` — `created,`

<a id="libtmux-entities-hpp-session-field-group"></a>
#### `Session::Field::group` — `group,`

<a id="libtmux-entities-hpp-session-field-grouped"></a>
#### `Session::Field::grouped` — `grouped,`

<a id="libtmux-entities-hpp-session-field-count"></a>
#### `Session::Field::count_` — `count_,`

<a id="libtmux-entities-hpp-window"></a>
### `Window`

One window as one listing saw it.  Field accessors read the captured snapshot locally and never invoke tmux. Methods returning `expected` may invoke tmux and do not throw to report tmux failures. A window may be linked into several sessions; this handle retains the session it was listed from so `checked_target()` qualifies commands to that home instead of letting tmux pick one.

```cpp
class Window;
```

<a id="libtmux-entities-hpp-window-knoun"></a>
#### `Window::kNoun`

```cpp
static constexpr std::string_view kNoun{"window"};
```

<a id="libtmux-entities-hpp-window-ksessionnamefield"></a>
#### `Window::kSessionNameField`

```cpp
static constexpr std::string_view kSessionNameField{"session_name"};
```

<a id="libtmux-entities-hpp-window-kfields"></a>
#### `Window::kFields`

```cpp
static constexpr std::array kFields = detail::make_field_names<Field>({{ {Field::id, "window_id"}, {Field::name, "window_name"}, {Field::active, "window_active"}, {Field::session_id, "session_id"}, {Field::index, "window_index"}, {Field::panes, "window_panes"}, {Field::width, "window_width"}, {Field::height, "window_height"}, {Field::layout, "window_layout"}, {Field::zoomed, "window_zoomed_flag"}, {Field::bell, "window_bell_flag"}, {Field::activity, "window_activity_flag"}, {Field::linked_sessions, "window_linked_sessions"}, }});
```

<a id="libtmux-entities-hpp-window-field-name"></a>
#### `Window::field_name`

```cpp
[[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept;
```

<a id="libtmux-entities-hpp-window-window"></a>
#### `Window::Window`

```cpp
Window(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept;
```

<a id="libtmux-entities-hpp-window-connection-identity"></a>
#### `Window::connection_identity`

```cpp
using Row::connection_identity;
```

<a id="libtmux-entities-hpp-window-server"></a>
#### `Window::server`

```cpp
using Row::server;
```

<a id="libtmux-entities-hpp-window-id"></a>
#### `Window::id`

```cpp
[[nodiscard]] WindowId id() const;
```

<a id="libtmux-entities-hpp-window-name"></a>
#### `Window::name`

```cpp
[[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-window-name-2"></a>
#### `Window::name`

```cpp
std::string_view name() const&& = LIBTMUX_DELETED("keep the Window alive while using its name()");
```

<a id="libtmux-entities-hpp-window-active"></a>
#### `Window::active`

```cpp
[[nodiscard]] bool active() const noexcept;
```

<a id="libtmux-entities-hpp-window-session-id"></a>
#### `Window::session_id`

```cpp
[[nodiscard]] SessionId session_id() const;
```
The link to the parent, carried in the row so traversal upward costs nothing until the parent itself is wanted.

<a id="libtmux-entities-hpp-window-index"></a>
#### `Window::index`

```cpp
[[nodiscard]] long long index() const noexcept;
```
Position within its session, which `base-index` is free to start anywhere.

<a id="libtmux-entities-hpp-window-pane-count"></a>
#### `Window::pane_count`

```cpp
[[nodiscard]] long long pane_count() const noexcept;
```

<a id="libtmux-entities-hpp-window-width"></a>
#### `Window::width`

```cpp
[[nodiscard]] long long width() const noexcept;
```

<a id="libtmux-entities-hpp-window-height"></a>
#### `Window::height`

```cpp
[[nodiscard]] long long height() const noexcept;
```

<a id="libtmux-entities-hpp-window-layout"></a>
#### `Window::layout`

```cpp
[[nodiscard]] std::string_view layout() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
An opaque token: hand it back to `select_layout` exactly as received, and do not parse its shape. tmux 3.8+ reports JSON here for a plain client, and keeps the classic layout string for a control client unless that client has asked tmux for JSON with `refresh-client -f new-layouts` — which `Connection::connect` sends on every connection, so control mode through this library gets JSON on 3.8+ too.  A version's own `layout()` output round-trips through its own `select_layout` on that version; see that method's comment for what "round-trips" promises and what it does not.

<a id="libtmux-entities-hpp-window-layout-2"></a>
#### `Window::layout`

```cpp
std::string_view layout() const&& = LIBTMUX_DELETED("keep the Window alive while using its layout()");
```

<a id="libtmux-entities-hpp-window-zoomed"></a>
#### `Window::zoomed`

```cpp
[[nodiscard]] bool zoomed() const noexcept;
```

<a id="libtmux-entities-hpp-window-bell"></a>
#### `Window::bell`

```cpp
[[nodiscard]] bool bell() const noexcept;
```

<a id="libtmux-entities-hpp-window-activity"></a>
#### `Window::activity`

```cpp
[[nodiscard]] bool activity() const noexcept;
```

<a id="libtmux-entities-hpp-window-linked-sessions"></a>
#### `Window::linked_sessions`

```cpp
[[nodiscard]] long long linked_sessions() const noexcept;
```
How many sessions hold this window. More than one means the same window is shown in several places, and a command aimed at a bare id could land on any of them — which is why targets here are qualified.

<a id="libtmux-entities-hpp-window-session-name"></a>
#### `Window::session_name`

```cpp
[[nodiscard]] std::string_view session_name() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
The owning psmux route carried by Windows live snapshots. Empty on POSIX and in recordings made from the backward-compatible `kFields` schema.

<a id="libtmux-entities-hpp-window-session-name-2"></a>
#### `Window::session_name`

```cpp
std::string_view session_name() const&& = LIBTMUX_DELETED("keep the entity alive while using its session_name()");
```

<a id="libtmux-entities-hpp-window-operator"></a>
#### `Window::operator==`

```cpp
[[nodiscard]] bool operator==(const Window& other) const noexcept;
```
Two values are the same window when they name the same tmux object on the same connection — not when they were listed at the same moment. A window refreshed after a rename equals the one it was refreshed from.

<a id="libtmux-entities-hpp-window-checked-target"></a>
#### `Window::checked_target`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> checked_target() const;
```
How to address this window, and the reason a window id alone will not do.  The same window can be linked into several sessions, and a bare `@id` leaves tmux to pick one of those homes: the index it reports, the session it names, and the link a move or a kill lands on then depend on a choice the caller did not make. Qualifying by the session this window was listed from names one link.

<a id="libtmux-entities-hpp-window-session"></a>
#### `Window::session`

```cpp
[[nodiscard]] expected<Session, CommandFailure> session() const;
```

<a id="libtmux-entities-hpp-window-panes"></a>
#### `Window::panes`

```cpp
[[nodiscard]] expected<std::vector<Pane>, CommandFailure> panes() const;
```

<a id="libtmux-entities-hpp-window-active-pane"></a>
#### `Window::active_pane`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> active_pane() const;
```

<a id="libtmux-entities-hpp-window-split"></a>
#### `Window::split`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> split() const;
```

<a id="libtmux-entities-hpp-window-split-2"></a>
#### `Window::split`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> split(SplitOptions options) const;
```

<a id="libtmux-entities-hpp-window-rename"></a>
#### `Window::rename`

```cpp
[[nodiscard]] expected<void, CommandFailure> rename(std::string_view name) const;
```
Refuses an empty name before tmux runs.

<a id="libtmux-entities-hpp-window-select-layout"></a>
#### `Window::select_layout`

```cpp
[[nodiscard]] expected<void, CommandFailure> select_layout(std::string_view layout) const;
```
Rearrange the panes. tmux names five layouts, plus two mirrored ones on tmux 3.5+, and also accepts the layout description `layout()` returns.  Restoring one exactly — the same pane back at the same position, not only the same shape — holds on tmux 3.8+, where the saved string is JSON and carries each pane's id. On tmux 3.7 and earlier the classic layout string restores the shape but can rotate which pane lands in which cell (measured against raw tmux; not a choice this library makes). A JSON layout is refused before 3.8, the first release that sends one, and a mirrored preset before 3.5.  Anything not shaped like one of those — a leading `-`, a name tmux does not know, or an incomplete layout string — is refused before reaching tmux rather than passed through: on tmux 3.3 and 3.3a, that shape crashes the server outright rather than being refused.

<a id="libtmux-entities-hpp-window-resize"></a>
#### `Window::resize`

```cpp
[[nodiscard]] expected<void, CommandFailure> resize(long long width, long long height) const;
```

<a id="libtmux-entities-hpp-window-next-layout"></a>
#### `Window::next_layout`

```cpp
[[nodiscard]] expected<void, CommandFailure> next_layout() const;
```
Step through tmux's preset arrangements, and turn the panes within the one in use.  The layouts are tmux's list, not a caller's: asking for "the next one" is the only way to reach them without naming each. Rotating is a different act — it moves which pane occupies which cell and leaves the cells where they are.  None of the three refuses a window holding a single pane. tmux accepts all of them there and changes nothing, which is worth knowing before treating success as evidence that something moved.

<a id="libtmux-entities-hpp-window-previous-layout"></a>
#### `Window::previous_layout`

```cpp
[[nodiscard]] expected<void, CommandFailure> previous_layout() const;
```

<a id="libtmux-entities-hpp-window-rotate"></a>
#### `Window::rotate`

```cpp
[[nodiscard]] expected<void, CommandFailure> rotate() const;
```

<a id="libtmux-entities-hpp-window-select-last-pane"></a>
#### `Window::select_last_pane`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> select_last_pane() const;
```
Go back to the pane that was selected before the current one, and answer with it.  Server state, like the window equivalent: nothing in a listing says which pane that was. A window holding one pane is refused rather than reselecting it, which is what tmux does.

<a id="libtmux-entities-hpp-window-link-to"></a>
#### `Window::link_to`

```cpp
[[nodiscard]] expected<void, CommandFailure> link_to(const Session& target) const;
```
Show this window in another session as well. The same window, not a copy: what runs in it is running in one place and shown in two.

<a id="libtmux-entities-hpp-window-unlink"></a>
#### `Window::unlink`

```cpp
[[nodiscard]] expected<void, CommandFailure> unlink() const;
```
Stop showing it in the session this value came from.  tmux refuses to remove the last link rather than leaving a window no session holds, and that refusal is kept: a caller who meant to be rid of the window wants `kill`, which says so.

<a id="libtmux-entities-hpp-window-swap-with"></a>
#### `Window::swap_with`

```cpp
[[nodiscard]] expected<void, CommandFailure> swap_with(const Window& other) const;
```
Exchange positions with another window, keeping both ids.

<a id="libtmux-entities-hpp-window-move-to"></a>
#### `Window::move_to`

```cpp
[[nodiscard]] expected<void, CommandFailure> move_to(long long index) const;
```
Move to another index within the same session.

<a id="libtmux-entities-hpp-window-expand"></a>
#### `Window::expand`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> expand(std::string_view format) const;
```
Ask tmux to expand a format against this window: the same reach the session form gives, guarded the same way. A window that has gone reports `missing` rather than answering with a blank.

<a id="libtmux-entities-hpp-window-show-message"></a>
#### `Window::show_message`

```cpp
[[nodiscard]] expected<void, CommandFailure> show_message(std::string_view text) const;
```
Show a message to the clients watching this window's session.  The window is the context the text expands in, not just who sees it: `#{window_name}` in a message sent from here names this window even while another is the active one.

<a id="libtmux-entities-hpp-window-select"></a>
#### `Window::select`

```cpp
[[nodiscard]] expected<void, CommandFailure> select() const;
```

<a id="libtmux-entities-hpp-window-kill"></a>
#### `Window::kill`

```cpp
[[nodiscard]] expected<void, CommandFailure> kill() const;
```

<a id="libtmux-entities-hpp-window-refresh"></a>
#### `Window::refresh`

```cpp
[[nodiscard]] expected<Window, CommandFailure> refresh() const;
```

<a id="libtmux-entities-hpp-window-options"></a>
#### `Window::options`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> options() const;
```
Window options. tmux looks a named option up in the table it belongs to, so the scope here selects which window provides the context and the inheritance chain, not which names are legal.

<a id="libtmux-entities-hpp-window-option"></a>
#### `Window::option`

```cpp
[[nodiscard]] expected<OptionEntry, CommandFailure> option(std::string_view name) const;
```

<a id="libtmux-entities-hpp-window-set-option"></a>
#### `Window::set_option`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_option(std::string_view name, std::string_view value) const;
```

<a id="libtmux-entities-hpp-window-unset-option"></a>
#### `Window::unset_option`

```cpp
[[nodiscard]] expected<void, CommandFailure> unset_option(std::string_view name) const;
```

<a id="libtmux-entities-hpp-window-field"></a>
### `Window::Field`

```cpp
enum class Field : std::uint8_t;
```

<a id="libtmux-entities-hpp-window-field-id"></a>
#### `Window::Field::id` — `id,`

<a id="libtmux-entities-hpp-window-field-name-2"></a>
#### `Window::Field::name` — `name,`

<a id="libtmux-entities-hpp-window-field-active"></a>
#### `Window::Field::active` — `active,`

<a id="libtmux-entities-hpp-window-field-session-id"></a>
#### `Window::Field::session_id` — `session_id,`

<a id="libtmux-entities-hpp-window-field-index"></a>
#### `Window::Field::index` — `index,`

<a id="libtmux-entities-hpp-window-field-panes"></a>
#### `Window::Field::panes` — `panes,`

<a id="libtmux-entities-hpp-window-field-width"></a>
#### `Window::Field::width` — `width,`

<a id="libtmux-entities-hpp-window-field-height"></a>
#### `Window::Field::height` — `height,`

<a id="libtmux-entities-hpp-window-field-layout"></a>
#### `Window::Field::layout` — `layout,`

<a id="libtmux-entities-hpp-window-field-zoomed"></a>
#### `Window::Field::zoomed` — `zoomed,`

<a id="libtmux-entities-hpp-window-field-bell"></a>
#### `Window::Field::bell` — `bell,`

<a id="libtmux-entities-hpp-window-field-activity"></a>
#### `Window::Field::activity` — `activity,`

<a id="libtmux-entities-hpp-window-field-linked-sessions"></a>
#### `Window::Field::linked_sessions` — `linked_sessions,`

<a id="libtmux-entities-hpp-window-field-count"></a>
#### `Window::Field::count_` — `count_,`

<a id="libtmux-entities-hpp-pane"></a>
### `Pane`

One pane as one listing saw it.  Field accessors read the captured snapshot locally and never invoke tmux. Methods returning `expected` may invoke tmux and do not throw to report tmux failures. `pid()` is the command tmux started (for example a shell), while `command()` is what runs in the pane now.

```cpp
class Pane;
```

<a id="libtmux-entities-hpp-pane-knoun"></a>
#### `Pane::kNoun`

```cpp
static constexpr std::string_view kNoun{"pane"};
```

<a id="libtmux-entities-hpp-pane-ksessionnamefield"></a>
#### `Pane::kSessionNameField`

```cpp
static constexpr std::string_view kSessionNameField{"session_name"};
```

<a id="libtmux-entities-hpp-pane-kfields"></a>
#### `Pane::kFields`

```cpp
static constexpr std::array kFields = detail::make_field_names<Field>({{ {Field::id, "pane_id"}, {Field::command, "pane_current_command"}, {Field::active, "pane_active"}, {Field::window_id, "window_id"}, {Field::session_id, "session_id"}, {Field::index, "pane_index"}, {Field::title, "pane_title"}, {Field::pid, "pane_pid"}, {Field::tty, "pane_tty"}, {Field::path, "pane_current_path"}, {Field::width, "pane_width"}, {Field::height, "pane_height"}, {Field::dead, "pane_dead"}, {Field::in_mode, "pane_in_mode"}, {Field::at_top, "pane_at_top"}, {Field::at_bottom, "pane_at_bottom"}, {Field::at_left, "pane_at_left"}, {Field::at_right, "pane_at_right"}, {Field::piping, "pane_pipe"}, {Field::left, "pane_left"}, {Field::top, "pane_top"}, {Field::exit_status, "pane_dead_status"}, }});
```

<a id="libtmux-entities-hpp-pane-field-name"></a>
#### `Pane::field_name`

```cpp
[[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept;
```

<a id="libtmux-entities-hpp-pane-pane"></a>
#### `Pane::Pane`

```cpp
Pane(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept;
```

<a id="libtmux-entities-hpp-pane-connection-identity"></a>
#### `Pane::connection_identity`

```cpp
using Row::connection_identity;
```

<a id="libtmux-entities-hpp-pane-server"></a>
#### `Pane::server`

```cpp
using Row::server;
```

<a id="libtmux-entities-hpp-pane-id"></a>
#### `Pane::id`

```cpp
[[nodiscard]] PaneId id() const;
```

<a id="libtmux-entities-hpp-pane-command"></a>
#### `Pane::command`

```cpp
[[nodiscard]] std::string_view command() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
What is running in the pane now, which is not what started it.

<a id="libtmux-entities-hpp-pane-command-2"></a>
#### `Pane::command`

```cpp
std::string_view command() const&& = LIBTMUX_DELETED("keep the Pane alive while using its command()");
```

<a id="libtmux-entities-hpp-pane-active"></a>
#### `Pane::active`

```cpp
[[nodiscard]] bool active() const noexcept;
```

<a id="libtmux-entities-hpp-pane-window-id"></a>
#### `Pane::window_id`

```cpp
[[nodiscard]] WindowId window_id() const;
```

<a id="libtmux-entities-hpp-pane-session-id"></a>
#### `Pane::session_id`

```cpp
[[nodiscard]] SessionId session_id() const;
```

<a id="libtmux-entities-hpp-pane-index"></a>
#### `Pane::index`

```cpp
[[nodiscard]] long long index() const noexcept;
```

<a id="libtmux-entities-hpp-pane-title"></a>
#### `Pane::title`

```cpp
[[nodiscard]] std::string_view title() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-pane-title-2"></a>
#### `Pane::title`

```cpp
std::string_view title() const&& = LIBTMUX_DELETED("keep the Pane alive while using its title()");
```

<a id="libtmux-entities-hpp-pane-pid"></a>
#### `Pane::pid`

```cpp
[[nodiscard]] long long pid() const noexcept;
```

<a id="libtmux-entities-hpp-pane-tty"></a>
#### `Pane::tty`

```cpp
[[nodiscard]] std::string_view tty() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-pane-tty-2"></a>
#### `Pane::tty`

```cpp
std::string_view tty() const&& = LIBTMUX_DELETED("keep the Pane alive while using its tty()");
```

<a id="libtmux-entities-hpp-pane-path"></a>
#### `Pane::path`

```cpp
[[nodiscard]] std::string_view path() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-pane-path-2"></a>
#### `Pane::path`

```cpp
std::string_view path() const&& = LIBTMUX_DELETED("keep the Pane alive while using its path()");
```

<a id="libtmux-entities-hpp-pane-width"></a>
#### `Pane::width`

```cpp
[[nodiscard]] long long width() const noexcept;
```

<a id="libtmux-entities-hpp-pane-height"></a>
#### `Pane::height`

```cpp
[[nodiscard]] long long height() const noexcept;
```

<a id="libtmux-entities-hpp-pane-dead"></a>
#### `Pane::dead`

```cpp
[[nodiscard]] bool dead() const noexcept;
```
A pane whose program exited while `remain-on-exit` kept it on screen.

<a id="libtmux-entities-hpp-pane-in-mode"></a>
#### `Pane::in_mode`

```cpp
[[nodiscard]] bool in_mode() const noexcept;
```
Copy mode and its relatives, in which sent keys move the cursor rather than reaching the program.

<a id="libtmux-entities-hpp-pane-at-top"></a>
#### `Pane::at_top`

```cpp
[[nodiscard]] bool at_top() const noexcept;
```

<a id="libtmux-entities-hpp-pane-at-bottom"></a>
#### `Pane::at_bottom`

```cpp
[[nodiscard]] bool at_bottom() const noexcept;
```

<a id="libtmux-entities-hpp-pane-at-left"></a>
#### `Pane::at_left`

```cpp
[[nodiscard]] bool at_left() const noexcept;
```

<a id="libtmux-entities-hpp-pane-at-right"></a>
#### `Pane::at_right`

```cpp
[[nodiscard]] bool at_right() const noexcept;
```

<a id="libtmux-entities-hpp-pane-piping"></a>
#### `Pane::piping`

```cpp
[[nodiscard]] bool piping() const noexcept;
```
Whether this pane's output is currently being copied to a command.

<a id="libtmux-entities-hpp-pane-left"></a>
#### `Pane::left`

```cpp
[[nodiscard]] long long left() const noexcept;
```
Position within the window, in cells from its top-left corner — the geometry `select_layout`'s saved arrangement places panes at.

<a id="libtmux-entities-hpp-pane-top"></a>
#### `Pane::top`

```cpp
[[nodiscard]] long long top() const noexcept;
```
Its counterpart along the other axis.

<a id="libtmux-entities-hpp-pane-exit-status"></a>
#### `Pane::exit_status`

```cpp
[[nodiscard]] std::optional<int> exit_status() const noexcept;
```
What the pane's process exited with, once it has.  Optional rather than a number because zero is a real exit status and "still running" is not a status at all — tmux renders the field empty until the process is gone. Only a pane held on screen by `remain-on-exit` can report one: without it tmux destroys the pane, and there is nothing left to ask.

<a id="libtmux-entities-hpp-pane-session-name"></a>
#### `Pane::session_name`

```cpp
[[nodiscard]] std::string_view session_name() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
The owning psmux route carried by Windows live snapshots. Empty on POSIX and in recordings made from the backward-compatible `kFields` schema.

<a id="libtmux-entities-hpp-pane-session-name-2"></a>
#### `Pane::session_name`

```cpp
std::string_view session_name() const&& = LIBTMUX_DELETED("keep the entity alive while using its session_name()");
```

<a id="libtmux-entities-hpp-pane-operator"></a>
#### `Pane::operator==`

```cpp
[[nodiscard]] bool operator==(const Pane& other) const noexcept;
```
Two values are the same pane when they name the same tmux object on the same connection — not when they were listed at the same moment. A pane refreshed after a rename equals the one it was refreshed from.

<a id="libtmux-entities-hpp-pane-window"></a>
#### `Pane::window`

```cpp
[[nodiscard]] expected<Window, CommandFailure> window() const;
```

<a id="libtmux-entities-hpp-pane-session"></a>
#### `Pane::session`

```cpp
[[nodiscard]] expected<Session, CommandFailure> session() const;
```

<a id="libtmux-entities-hpp-pane-send-text"></a>
#### `Pane::send_text`

```cpp
[[nodiscard]] expected<void, CommandFailure> send_text(std::string_view text) const;
```
Literal text, never interpreted as key names or formats, and never followed by a newline the caller did not ask for. Refuses empty text before tmux runs.

<a id="libtmux-entities-hpp-pane-send-key"></a>
#### `Pane::send_key`

```cpp
[[nodiscard]] expected<void, CommandFailure> send_key(std::string_view key) const;
```

<a id="libtmux-entities-hpp-pane-send-line"></a>
#### `Pane::send_line`

```cpp
[[nodiscard]] expected<void, CommandFailure> send_line(std::string_view text) const;
```
The text and then Enter, as one tmux invocation.  Running a command in a pane is two commands to tmux, and sending them separately costs two round trips and leaves a window where the line is typed and not submitted. This sends both in one batch, which tmux runs fail-fast, so a refused line is not followed by an Enter.  Empty text sends Enter alone, which is what submitting a blank line means. `send_text` refuses it instead: there, nothing would be sent.

<a id="libtmux-entities-hpp-pane-split"></a>
#### `Pane::split`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> split(SplitOptions options = {}) const;
```
Split this exact pane rather than whichever pane in its window happens to be active.

<a id="libtmux-entities-hpp-pane-capture"></a>
#### `Pane::capture`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> capture() const;
```
The visible contents, as tmux printed them. `capture_lines` frames it into lines, and takes a named string: the lines are views into it, so framing this return value directly is a compile error rather than a dangling read.  A pane's scrollback can be far larger than the default bound, and a capture that does not fit is reported rather than cut, so a caller reading history passes the size it is prepared to hold.

<a id="libtmux-entities-hpp-pane-capture-2"></a>
#### `Pane::capture`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> capture(CaptureOptions options) const;
```

<a id="libtmux-entities-hpp-pane-wait-for-text"></a>
#### `Pane::wait_for_text`

```cpp
[[nodiscard]] expected<WaitResult, CommandFailure> wait_for_text(std::string_view wanted, const WaitOptions& options = {}) const;
```
Wait until this pane produces `wanted`, rather than until it merely appears on screen. Prefers the control stream's `%output` and falls back to re-reading the screen when no connection can be opened; `WaitResult::path` reports which path answered. A caller that typed the text it is waiting for returns it from `WaitOptions::hooks.sent` (`WaitHooks::sent`), or the shell's echo of its own command is credited to the pane as output.

<a id="libtmux-entities-hpp-pane-set-width"></a>
#### `Pane::set_width`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_width(long long width) const;
```

<a id="libtmux-entities-hpp-pane-set-height"></a>
#### `Pane::set_height`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_height(long long height) const;
```

<a id="libtmux-entities-hpp-pane-swap-with"></a>
#### `Pane::swap_with`

```cpp
[[nodiscard]] expected<void, CommandFailure> swap_with(const Pane& other) const;
```

<a id="libtmux-entities-hpp-pane-toggle-zoom"></a>
#### `Pane::toggle_zoom`

```cpp
[[nodiscard]] expected<void, CommandFailure> toggle_zoom() const;
```
Toggle whether this pane's window is zoomed onto it — the whole window given over to one pane, full size. Zoom is window state, which `Window::zoomed()` reads; naming a pane here is how tmux picks which one to give the window to.  Only the zoom-in direction reads this pane: a window already zoomed unzooms on any target, this pane included, and stays on whichever pane it was zoomed onto (measured against raw tmux).

<a id="libtmux-entities-hpp-pane-break-out"></a>
#### `Pane::break_out`

```cpp
[[nodiscard]] expected<Window, CommandFailure> break_out(std::string_view name = {}) const;
```
Take this pane out into a window of its own, which is returned. If it is already the window's only pane, return that window without moving it. An empty name leaves tmux to name the window after what is running.

<a id="libtmux-entities-hpp-pane-join"></a>
#### `Pane::join`

```cpp
[[nodiscard]] expected<void, CommandFailure> join(const Window& target) const;
```
Move this pane into another window, splitting it. The other half of `break_out`: that takes the tree apart, this puts it back.  The pane keeps its id, so a value held across the move still names it. The window it came from disappears if it held nothing else, which is why the target is named rather than inferred from where this pane is.

<a id="libtmux-entities-hpp-pane-enter-copy-mode"></a>
#### `Pane::enter_copy_mode`

```cpp
[[nodiscard]] expected<void, CommandFailure> enter_copy_mode() const;
```
Put this pane into copy mode, where its contents can be scrolled and selected rather than typed into.  Needs no attached client: the mode is pane state, which `in_mode` reports. Entering twice is harmless.

<a id="libtmux-entities-hpp-pane-leave-mode"></a>
#### `Pane::leave_mode`

```cpp
[[nodiscard]] expected<void, CommandFailure> leave_mode() const;
```
Leave whatever mode the pane is in.  A pane in no mode is refused, with tmux's "not in a mode". That is kept rather than smoothed into success: checking first would cost a round trip and still race, and a caller who cares can read `in_mode` or ignore the failure.

<a id="libtmux-entities-hpp-pane-pipe-to"></a>
#### `Pane::pipe_to`

```cpp
[[nodiscard]] expected<void, CommandFailure> pipe_to(std::string_view command) const;
```
Copy everything this pane prints to a shell command, until told to stop. The command runs on the tmux server's machine with the pane's output on its standard input.  Starting a second pipe replaces the first: tmux keeps one per pane, so there is nothing to close and nothing to leak.

<a id="libtmux-entities-hpp-pane-stop-piping"></a>
#### `Pane::stop_piping`

```cpp
[[nodiscard]] expected<void, CommandFailure> stop_piping() const;
```
Stop copying. Harmless on a pane that was not piping.

<a id="libtmux-entities-hpp-pane-set-title"></a>
#### `Pane::set_title`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_title(std::string_view title) const;
```
Name this pane. The title is what `#{pane_title}` reports and what a status line can show; it survives the process being replaced.

<a id="libtmux-entities-hpp-pane-respawn"></a>
#### `Pane::respawn`

```cpp
[[nodiscard]] expected<void, CommandFailure> respawn(RespawnOptions options = {}) const;
```
Start the pane's command again.  tmux refuses a pane whose process is still running unless told to kill it, and that refusal is kept rather than smoothed over: replacing a live process is a decision, so `replace_running` has to be asked for.

<a id="libtmux-entities-hpp-pane-clear-history"></a>
#### `Pane::clear_history`

```cpp
[[nodiscard]] expected<void, CommandFailure> clear_history() const;
```
Forget the scrollback, which is the only way to bound a pane's memory without restarting what is running in it.

<a id="libtmux-entities-hpp-pane-expand"></a>
#### `Pane::expand`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> expand(std::string_view format) const;
```
Ask tmux to expand a format against this pane, useful for dynamic tokens outside the snapshot (`#{cursor_x}`, `#{cursor_y}`) or for re-reading one pane without listing every pane on the server.  Guarded like the session and window forms, because tmux answers a pane that has gone with a blank and a zero exit status.

<a id="libtmux-entities-hpp-pane-show-message"></a>
#### `Pane::show_message`

```cpp
[[nodiscard]] expected<void, CommandFailure> show_message(std::string_view text) const;
```
Show a message to the clients watching this pane's session, expanded against this pane.

<a id="libtmux-entities-hpp-pane-paste"></a>
#### `Pane::paste`

```cpp
[[nodiscard]] expected<void, CommandFailure> paste(const Buffer& buffer, PasteOptions options = {}) const;
```
Deliver a buffer's text to this pane, as if it had been typed. The text arrives on the command line and is not run: a caller wanting it executed sends Enter afterwards, which is the same distinction `send_text` draws.  `consume` is tmux's `-d`, deleting the buffer once it has been pasted, which is what a caller treating it as a one-shot transfer wants.

<a id="libtmux-entities-hpp-pane-select"></a>
#### `Pane::select`

```cpp
[[nodiscard]] expected<void, CommandFailure> select() const;
```

<a id="libtmux-entities-hpp-pane-kill"></a>
#### `Pane::kill`

```cpp
[[nodiscard]] expected<void, CommandFailure> kill() const;
```

<a id="libtmux-entities-hpp-pane-refresh"></a>
#### `Pane::refresh`

```cpp
[[nodiscard]] expected<Pane, CommandFailure> refresh() const;
```

<a id="libtmux-entities-hpp-pane-options"></a>
#### `Pane::options`

```cpp
[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> options() const;
```
Pane options, the narrowest scope tmux has, and the end of an inheritance chain that runs pane, window, session, global.

<a id="libtmux-entities-hpp-pane-option"></a>
#### `Pane::option`

```cpp
[[nodiscard]] expected<OptionEntry, CommandFailure> option(std::string_view name) const;
```

<a id="libtmux-entities-hpp-pane-set-option"></a>
#### `Pane::set_option`

```cpp
[[nodiscard]] expected<void, CommandFailure> set_option(std::string_view name, std::string_view value) const;
```

<a id="libtmux-entities-hpp-pane-unset-option"></a>
#### `Pane::unset_option`

```cpp
[[nodiscard]] expected<void, CommandFailure> unset_option(std::string_view name) const;
```

<a id="libtmux-entities-hpp-pane-field"></a>
### `Pane::Field`

```cpp
enum class Field : std::uint8_t;
```

<a id="libtmux-entities-hpp-pane-field-id"></a>
#### `Pane::Field::id` — `id,`

<a id="libtmux-entities-hpp-pane-field-command"></a>
#### `Pane::Field::command` — `command,`

<a id="libtmux-entities-hpp-pane-field-active"></a>
#### `Pane::Field::active` — `active,`

<a id="libtmux-entities-hpp-pane-field-window-id"></a>
#### `Pane::Field::window_id` — `window_id,`

<a id="libtmux-entities-hpp-pane-field-session-id"></a>
#### `Pane::Field::session_id` — `session_id,`

<a id="libtmux-entities-hpp-pane-field-index"></a>
#### `Pane::Field::index` — `index,`

<a id="libtmux-entities-hpp-pane-field-title"></a>
#### `Pane::Field::title` — `title,`

<a id="libtmux-entities-hpp-pane-field-pid"></a>
#### `Pane::Field::pid` — `pid,`

<a id="libtmux-entities-hpp-pane-field-tty"></a>
#### `Pane::Field::tty` — `tty,`

<a id="libtmux-entities-hpp-pane-field-path"></a>
#### `Pane::Field::path` — `path,`

<a id="libtmux-entities-hpp-pane-field-width"></a>
#### `Pane::Field::width` — `width,`

<a id="libtmux-entities-hpp-pane-field-height"></a>
#### `Pane::Field::height` — `height,`

<a id="libtmux-entities-hpp-pane-field-dead"></a>
#### `Pane::Field::dead` — `dead,`

<a id="libtmux-entities-hpp-pane-field-in-mode"></a>
#### `Pane::Field::in_mode` — `in_mode,`

<a id="libtmux-entities-hpp-pane-field-at-top"></a>
#### `Pane::Field::at_top` — `at_top,`

<a id="libtmux-entities-hpp-pane-field-at-bottom"></a>
#### `Pane::Field::at_bottom` — `at_bottom,`

<a id="libtmux-entities-hpp-pane-field-at-left"></a>
#### `Pane::Field::at_left` — `at_left,`

<a id="libtmux-entities-hpp-pane-field-at-right"></a>
#### `Pane::Field::at_right` — `at_right,`

<a id="libtmux-entities-hpp-pane-field-piping"></a>
#### `Pane::Field::piping` — `piping,`

<a id="libtmux-entities-hpp-pane-field-left"></a>
#### `Pane::Field::left` — `left,`

<a id="libtmux-entities-hpp-pane-field-top"></a>
#### `Pane::Field::top` — `top,`

<a id="libtmux-entities-hpp-pane-field-exit-status"></a>
#### `Pane::Field::exit_status` — `exit_status,`

<a id="libtmux-entities-hpp-pane-field-count"></a>
#### `Pane::Field::count_` — `count_,`

<a id="libtmux-entities-hpp-command"></a>
### `Command`

One command this tmux understands.  The list is how a caller asks what the server can do rather than deducing it from a version string. A build with commands compiled out, or a version between releases, answers for itself.

```cpp
class Command;
```

<a id="libtmux-entities-hpp-command-knoun"></a>
#### `Command::kNoun`

```cpp
static constexpr std::string_view kNoun{"command"};
```

<a id="libtmux-entities-hpp-command-kfields"></a>
#### `Command::kFields`

```cpp
static constexpr std::array kFields = detail::make_field_names<Field>({{ {Field::name, "command_list_name"}, {Field::alias, "command_list_alias"}, {Field::usage, "command_list_usage"}, }});
```

<a id="libtmux-entities-hpp-command-field-name"></a>
#### `Command::field_name`

```cpp
[[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept;
```

<a id="libtmux-entities-hpp-command-command"></a>
#### `Command::Command`

```cpp
Command(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept;
```

<a id="libtmux-entities-hpp-command-connection-identity"></a>
#### `Command::connection_identity`

```cpp
using Row::connection_identity;
```

<a id="libtmux-entities-hpp-command-server"></a>
#### `Command::server`

```cpp
using Row::server;
```

<a id="libtmux-entities-hpp-command-name"></a>
#### `Command::name`

```cpp
[[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-command-name-2"></a>
#### `Command::name`

```cpp
std::string_view name() const&& = LIBTMUX_DELETED("keep the Command alive while using its name()");
```

<a id="libtmux-entities-hpp-command-alias"></a>
#### `Command::alias`

```cpp
[[nodiscard]] std::string_view alias() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
tmux's short form, such as `lscm` for `list-commands`. Empty when the command has none.

<a id="libtmux-entities-hpp-command-alias-2"></a>
#### `Command::alias`

```cpp
std::string_view alias() const&& = LIBTMUX_DELETED("keep the Command alive while using its alias()");
```

<a id="libtmux-entities-hpp-command-usage"></a>
#### `Command::usage`

```cpp
[[nodiscard]] std::string_view usage() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
The flags and arguments, as tmux prints them in its own help.

<a id="libtmux-entities-hpp-command-usage-2"></a>
#### `Command::usage`

```cpp
std::string_view usage() const&& = LIBTMUX_DELETED("keep the Command alive while using its usage()");
```

<a id="libtmux-entities-hpp-command-operator"></a>
#### `Command::operator==`

```cpp
[[nodiscard]] bool operator==(const Command& other) const noexcept;
```

<a id="libtmux-entities-hpp-command-field"></a>
### `Command::Field`

```cpp
enum class Field : std::uint8_t;
```

<a id="libtmux-entities-hpp-command-field-name-2"></a>
#### `Command::Field::name` — `name,`

<a id="libtmux-entities-hpp-command-field-alias"></a>
#### `Command::Field::alias` — `alias,`

<a id="libtmux-entities-hpp-command-field-usage"></a>
#### `Command::Field::usage` — `usage,`

<a id="libtmux-entities-hpp-command-field-count"></a>
#### `Command::Field::count_` — `count_,`

<a id="libtmux-entities-hpp-buffer"></a>
### `Buffer`

A named piece of text the server holds, outliving the pane it came from.  tmux's cut buffers are the clipboard between panes: a pane's selection lands in one, and pasting reads one back. They belong to the server, not to any pane, which is why they are listed from it.

```cpp
class Buffer;
```

<a id="libtmux-entities-hpp-buffer-knoun"></a>
#### `Buffer::kNoun`

```cpp
static constexpr std::string_view kNoun{"buffer"};
```

<a id="libtmux-entities-hpp-buffer-kfields"></a>
#### `Buffer::kFields`

```cpp
static constexpr std::array kFields = detail::make_field_names<Field>({{ {Field::name, "buffer_name"}, {Field::size, "buffer_size"}, {Field::sample, "buffer_sample"}, {Field::created, "buffer_created"}, }});
```

<a id="libtmux-entities-hpp-buffer-field-name"></a>
#### `Buffer::field_name`

```cpp
[[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept;
```

<a id="libtmux-entities-hpp-buffer-buffer"></a>
#### `Buffer::Buffer`

```cpp
Buffer(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept;
```

<a id="libtmux-entities-hpp-buffer-connection-identity"></a>
#### `Buffer::connection_identity`

```cpp
using Row::connection_identity;
```

<a id="libtmux-entities-hpp-buffer-server"></a>
#### `Buffer::server`

```cpp
using Row::server;
```

<a id="libtmux-entities-hpp-buffer-name"></a>
#### `Buffer::name`

```cpp
[[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
Named by the caller, or by tmux as `buffer0` and upward when it is not.

<a id="libtmux-entities-hpp-buffer-name-2"></a>
#### `Buffer::name`

```cpp
std::string_view name() const&& = LIBTMUX_DELETED("keep the Buffer alive while using its name()");
```

<a id="libtmux-entities-hpp-buffer-size"></a>
#### `Buffer::size`

```cpp
[[nodiscard]] long long size() const noexcept;
```

<a id="libtmux-entities-hpp-buffer-sample"></a>
#### `Buffer::sample`

```cpp
[[nodiscard]] std::string_view sample() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
The opening of the contents, as tmux prints it in a listing. Truncated, and with control characters rendered — `contents()` reads the bytes.

<a id="libtmux-entities-hpp-buffer-sample-2"></a>
#### `Buffer::sample`

```cpp
std::string_view sample() const&& = LIBTMUX_DELETED("keep the Buffer alive while using its sample()");
```

<a id="libtmux-entities-hpp-buffer-created"></a>
#### `Buffer::created`

```cpp
[[nodiscard]] std::chrono::sys_seconds created() const noexcept;
```

<a id="libtmux-entities-hpp-buffer-operator"></a>
#### `Buffer::operator==`

```cpp
[[nodiscard]] bool operator==(const Buffer& other) const noexcept;
```

<a id="libtmux-entities-hpp-buffer-contents"></a>
#### `Buffer::contents`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> contents() const;
```
The whole contents. tmux prints them with no trailing newline, so what comes back is exactly what was put in.

<a id="libtmux-entities-hpp-buffer-remove"></a>
#### `Buffer::remove`

```cpp
[[nodiscard]] expected<void, CommandFailure> remove() const;
```

<a id="libtmux-entities-hpp-buffer-field"></a>
### `Buffer::Field`

```cpp
enum class Field : std::uint8_t;
```

<a id="libtmux-entities-hpp-buffer-field-name-2"></a>
#### `Buffer::Field::name` — `name,`

<a id="libtmux-entities-hpp-buffer-field-size"></a>
#### `Buffer::Field::size` — `size,`

<a id="libtmux-entities-hpp-buffer-field-sample"></a>
#### `Buffer::Field::sample` — `sample,`

<a id="libtmux-entities-hpp-buffer-field-created"></a>
#### `Buffer::Field::created` — `created,`

<a id="libtmux-entities-hpp-buffer-field-count"></a>
#### `Buffer::Field::count_` — `count_,`

<a id="libtmux-entities-hpp-client"></a>
### `Client`

One attached client, as one listing saw it.  The shortest-lived of these: a client goes away with its terminal, so a handle outlives what it names more often than the others do. It is named by its tty rather than by an id tmux issues.

```cpp
class Client;
```

<a id="libtmux-entities-hpp-client-knoun"></a>
#### `Client::kNoun`

```cpp
static constexpr std::string_view kNoun{"client"};
```

<a id="libtmux-entities-hpp-client-kfields"></a>
#### `Client::kFields`

```cpp
static constexpr std::array kFields = detail::make_field_names<Field>({{ {Field::name, "client_name"}, {Field::session_name, "client_session"}, {Field::read_only, "client_readonly"}, {Field::tty, "client_tty"}, {Field::width, "client_width"}, {Field::height, "client_height"}, {Field::created, "client_created"}, {Field::last_activity, "client_activity"}, {Field::terminal, "client_termname"}, {Field::control_mode, "client_control_mode"}, {Field::pid, "client_pid"}, {Field::active_pane_id, "pane_id"}, {Field::flags, "client_flags"}, {Field::window_id, "window_id"}, }});
```

<a id="libtmux-entities-hpp-client-field-name"></a>
#### `Client::field_name`

```cpp
[[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept;
```

<a id="libtmux-entities-hpp-client-client"></a>
#### `Client::Client`

```cpp
Client(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept;
```

<a id="libtmux-entities-hpp-client-connection-identity"></a>
#### `Client::connection_identity`

```cpp
using Row::connection_identity;
```

<a id="libtmux-entities-hpp-client-server"></a>
#### `Client::server`

```cpp
using Row::server;
```

<a id="libtmux-entities-hpp-client-name"></a>
#### `Client::name`

```cpp
[[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND;
```
A client is named by its terminal path, which is the only stable handle tmux gives; there is no client id format.

<a id="libtmux-entities-hpp-client-name-2"></a>
#### `Client::name`

```cpp
std::string_view name() const&& = LIBTMUX_DELETED("keep the Client alive while using its name()");
```

<a id="libtmux-entities-hpp-client-session-name"></a>
#### `Client::session_name`

```cpp
[[nodiscard]] std::string_view session_name() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-client-session-name-2"></a>
#### `Client::session_name`

```cpp
std::string_view session_name() const&& = LIBTMUX_DELETED("keep the Client alive while using its session_name()");
```

<a id="libtmux-entities-hpp-client-read-only"></a>
#### `Client::read_only`

```cpp
[[nodiscard]] bool read_only() const noexcept;
```

<a id="libtmux-entities-hpp-client-tty"></a>
#### `Client::tty`

```cpp
[[nodiscard]] std::string_view tty() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-client-tty-2"></a>
#### `Client::tty`

```cpp
std::string_view tty() const&& = LIBTMUX_DELETED("keep the Client alive while using its tty()");
```

<a id="libtmux-entities-hpp-client-width"></a>
#### `Client::width`

```cpp
[[nodiscard]] long long width() const noexcept;
```

<a id="libtmux-entities-hpp-client-height"></a>
#### `Client::height`

```cpp
[[nodiscard]] long long height() const noexcept;
```

<a id="libtmux-entities-hpp-client-created"></a>
#### `Client::created`

```cpp
[[nodiscard]] std::chrono::sys_seconds created() const noexcept;
```

<a id="libtmux-entities-hpp-client-last-activity"></a>
#### `Client::last_activity`

```cpp
[[nodiscard]] std::chrono::sys_seconds last_activity() const noexcept;
```

<a id="libtmux-entities-hpp-client-terminal"></a>
#### `Client::terminal`

```cpp
[[nodiscard]] std::string_view terminal() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-client-terminal-2"></a>
#### `Client::terminal`

```cpp
std::string_view terminal() const&& = LIBTMUX_DELETED("keep the Client alive while using its terminal()");
```

<a id="libtmux-entities-hpp-client-control-mode"></a>
#### `Client::control_mode`

```cpp
[[nodiscard]] bool control_mode() const noexcept;
```
A control-mode client is a program driving tmux, not a terminal.

<a id="libtmux-entities-hpp-client-pid"></a>
#### `Client::pid`

```cpp
[[nodiscard]] long long pid() const noexcept;
```

<a id="libtmux-entities-hpp-client-active-pane-id"></a>
#### `Client::active_pane_id`

```cpp
[[nodiscard]] PaneId active_pane_id() const;
```
The session window's active pane, not independent client-local focus.

<a id="libtmux-entities-hpp-client-flags"></a>
#### `Client::flags`

```cpp
[[nodiscard]] std::string_view flags() const& noexcept LIBTMUX_LIFETIMEBOUND;
```

<a id="libtmux-entities-hpp-client-flags-2"></a>
#### `Client::flags`

```cpp
std::string_view flags() const&& = LIBTMUX_DELETED("keep the Client alive while using its flags()");
```

<a id="libtmux-entities-hpp-client-window-id"></a>
#### `Client::window_id`

```cpp
[[nodiscard]] WindowId window_id() const;
```

<a id="libtmux-entities-hpp-client-operator"></a>
#### `Client::operator==`

```cpp
[[nodiscard]] bool operator==(const Client& other) const noexcept;
```
Two values are the same client when they name the same terminal on the same connection.

<a id="libtmux-entities-hpp-client-session"></a>
#### `Client::session`

```cpp
[[nodiscard]] expected<Session, CommandFailure> session() const;
```

<a id="libtmux-entities-hpp-client-switch-to"></a>
#### `Client::switch_to`

```cpp
[[nodiscard]] expected<void, CommandFailure> switch_to(const Session& session) const;
```
Point this client at another session, leaving it attached.

<a id="libtmux-entities-hpp-client-detach"></a>
#### `Client::detach`

```cpp
[[nodiscard]] expected<void, CommandFailure> detach() const;
```

<a id="libtmux-entities-hpp-client-refresh"></a>
#### `Client::refresh`

```cpp
[[nodiscard]] expected<void, CommandFailure> refresh() const;
```
Redraw, and tell tmux the size this client is now, which matters for a control-mode client whose size tmux cannot otherwise observe.

<a id="libtmux-entities-hpp-client-field"></a>
### `Client::Field`

```cpp
enum class Field : std::uint8_t;
```

<a id="libtmux-entities-hpp-client-field-name-2"></a>
#### `Client::Field::name` — `name,`

<a id="libtmux-entities-hpp-client-field-session-name"></a>
#### `Client::Field::session_name` — `session_name,`

<a id="libtmux-entities-hpp-client-field-read-only"></a>
#### `Client::Field::read_only` — `read_only,`

<a id="libtmux-entities-hpp-client-field-tty"></a>
#### `Client::Field::tty` — `tty,`

<a id="libtmux-entities-hpp-client-field-width"></a>
#### `Client::Field::width` — `width,`

<a id="libtmux-entities-hpp-client-field-height"></a>
#### `Client::Field::height` — `height,`

<a id="libtmux-entities-hpp-client-field-created"></a>
#### `Client::Field::created` — `created,`

<a id="libtmux-entities-hpp-client-field-last-activity"></a>
#### `Client::Field::last_activity` — `last_activity,`

<a id="libtmux-entities-hpp-client-field-terminal"></a>
#### `Client::Field::terminal` — `terminal,`

<a id="libtmux-entities-hpp-client-field-control-mode"></a>
#### `Client::Field::control_mode` — `control_mode,`

<a id="libtmux-entities-hpp-client-field-pid"></a>
#### `Client::Field::pid` — `pid,`

<a id="libtmux-entities-hpp-client-field-active-pane-id"></a>
#### `Client::Field::active_pane_id` — `active_pane_id,`

<a id="libtmux-entities-hpp-client-field-flags"></a>
#### `Client::Field::flags` — `flags,`

<a id="libtmux-entities-hpp-client-field-window-id"></a>
#### `Client::Field::window_id` — `window_id,`

<a id="libtmux-entities-hpp-client-field-count"></a>
#### `Client::Field::count_` — `count_,`

<a id="libtmux-entities-hpp-std-hash-libtmux-entityid-kind"></a>
### `std::hash<libtmux::EntityId<Kind>>`

Hashing an entity id hashes its text, keeping lookup consistent with equality.

```cpp
template <typename Kind> struct std::hash<libtmux::EntityId<Kind>>;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-entityid-kind-operator"></a>
#### `std::hash<libtmux::EntityId<Kind>>::operator()`

```cpp
[[nodiscard]] std::size_t operator()(const libtmux::EntityId<Kind>& value) const noexcept;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-session"></a>
### `std::hash<libtmux::Session>`

Hashing an entity uses exactly what its equality compares, so values from separate listings key an unordered container consistently.

```cpp
template <> struct std::hash<libtmux::Session>;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-session-operator"></a>
#### `std::hash<libtmux::Session>::operator()`

```cpp
[[nodiscard]] std::size_t operator()(const libtmux::Session& value) const noexcept;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-window"></a>
### `std::hash<libtmux::Window>`

Hashing a window, on the same terms as its equality.

```cpp
template <> struct std::hash<libtmux::Window>;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-window-operator"></a>
#### `std::hash<libtmux::Window>::operator()`

```cpp
[[nodiscard]] std::size_t operator()(const libtmux::Window& value) const noexcept;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-pane"></a>
### `std::hash<libtmux::Pane>`

Hashing a pane, on the same terms as its equality.

```cpp
template <> struct std::hash<libtmux::Pane>;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-pane-operator"></a>
#### `std::hash<libtmux::Pane>::operator()`

```cpp
[[nodiscard]] std::size_t operator()(const libtmux::Pane& value) const noexcept;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-client"></a>
### `std::hash<libtmux::Client>`

Hashing a client, on the same terms as its equality.

```cpp
template <> struct std::hash<libtmux::Client>;
```

<a id="libtmux-entities-hpp-std-hash-libtmux-client-operator"></a>
#### `std::hash<libtmux::Client>::operator()`

```cpp
[[nodiscard]] std::size_t operator()(const libtmux::Client& value) const noexcept;
```

<a id="libtmux-entities-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-entities-hpp-free-symbols-sessionid"></a>
#### `SessionId`

```cpp
using SessionId = EntityId<struct SessionIdKind>;
```
Distinct types, not aliases of one: `Kind` is only ever named here.

<a id="libtmux-entities-hpp-free-symbols-windowid"></a>
#### `WindowId`

```cpp
using WindowId = EntityId<struct WindowIdKind>;
```

<a id="libtmux-entities-hpp-free-symbols-paneid"></a>
#### `PaneId`

```cpp
using PaneId = EntityId<struct PaneIdKind>;
```

<a id="libtmux-entities-hpp-free-symbols-operator"></a>
#### `operator<<`

```cpp
template <typename Kind> std::ostream& operator<<(std::ostream& stream, const EntityId<Kind>& id);
```

<a id="libtmux-entities-hpp-free-symbols-operator-2"></a>
#### `operator<<`

```cpp
std::ostream& operator<<(std::ostream& stream, const Session& session);
```
Written as tmux would name it, with the detail that identifies it: an id and the thing a reader recognises it by. Declared against a forward-declared stream so no consumer pays for `<ostream>` to include an entity.

<a id="libtmux-entities-hpp-free-symbols-operator-3"></a>
#### `operator<<`

```cpp
std::ostream& operator<<(std::ostream& stream, const Window& window);
```

<a id="libtmux-entities-hpp-free-symbols-operator-4"></a>
#### `operator<<`

```cpp
std::ostream& operator<<(std::ostream& stream, const Pane& pane);
```

<a id="libtmux-entities-hpp-free-symbols-operator-5"></a>
#### `operator<<`

```cpp
std::ostream& operator<<(std::ostream& stream, const Client& client);
```

<a id="libtmux-entities-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] std::string to_string(const Session& session);
```
The same text as a value, for a caller building a message rather than writing to a stream. `std::format` reaches these through `libtmux/formatters.hpp` (included by `libtmux/libtmux.hpp`).

<a id="libtmux-entities-hpp-free-symbols-to-string-2"></a>
#### `to_string`

```cpp
[[nodiscard]] std::string to_string(const Window& window);
```

<a id="libtmux-entities-hpp-free-symbols-to-string-3"></a>
#### `to_string`

```cpp
[[nodiscard]] std::string to_string(const Pane& pane);
```

<a id="libtmux-entities-hpp-free-symbols-to-string-4"></a>
#### `to_string`

```cpp
[[nodiscard]] std::string to_string(const Client& client);
```

<a id="libtmux-entities-hpp-free-symbols-session-id"></a>
#### `session::id`

```cpp
inline constexpr IdFieldHandle<Session, SessionIdKind> id{ {Session::field_name(Session::Field::id), [](const Session& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-session-name"></a>
#### `session::name`

```cpp
inline constexpr StringFieldHandle<Session> name{ {Session::field_name(Session::Field::name), [](const Session& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-session-attached"></a>
#### `session::attached`

```cpp
inline constexpr BoolFieldHandle<Session> attached{ {Session::field_name(Session::Field::attached), [](const Session& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-session-path"></a>
#### `session::path`

```cpp
inline constexpr StringFieldHandle<Session> path{ {Session::field_name(Session::Field::path), [](const Session& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-session-group"></a>
#### `session::group`

```cpp
inline constexpr StringFieldHandle<Session> group{ {Session::field_name(Session::Field::group), [](const Session& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-session-grouped"></a>
#### `session::grouped`

```cpp
inline constexpr BoolFieldHandle<Session> grouped{ {Session::field_name(Session::Field::grouped), [](const Session& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-session-client-count"></a>
#### `session::client_count`

```cpp
inline constexpr NumberFieldHandle<Session> client_count{ {Session::field_name(Session::Field::attached), [](const Session& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-session-window-count"></a>
#### `session::window_count`

```cpp
inline constexpr NumberFieldHandle<Session> window_count{ {Session::field_name(Session::Field::windows), [](const Session& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-session-created"></a>
#### `session::created`

```cpp
inline constexpr NumberFieldHandle<Session> created{ {Session::field_name(Session::Field::created), [](const Session& row) { /* implementation omitted */ }}};
```
tmux renders a timestamp as epoch seconds, which is what a filter compares and what `-f` would compare on the server. The accessor beside this one answers `sys_seconds` because that is what a caller wants to hold.

<a id="libtmux-entities-hpp-free-symbols-window-id"></a>
#### `window::id`

```cpp
inline constexpr IdFieldHandle<Window, WindowIdKind> id{ {Window::field_name(Window::Field::id), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-name"></a>
#### `window::name`

```cpp
inline constexpr StringFieldHandle<Window> name{ {Window::field_name(Window::Field::name), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-active"></a>
#### `window::active`

```cpp
inline constexpr BoolFieldHandle<Window> active{ {Window::field_name(Window::Field::active), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-session-id"></a>
#### `window::session_id`

```cpp
inline constexpr IdFieldHandle<Window, SessionIdKind> session_id{ {Window::field_name(Window::Field::session_id), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-session-name"></a>
#### `window::session_name`

```cpp
inline constexpr StringFieldHandle<Window> session_name{ {Window::kSessionNameField, [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-layout"></a>
#### `window::layout`

```cpp
inline constexpr StringFieldHandle<Window> layout{ {Window::field_name(Window::Field::layout), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-zoomed"></a>
#### `window::zoomed`

```cpp
inline constexpr BoolFieldHandle<Window> zoomed{ {Window::field_name(Window::Field::zoomed), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-bell"></a>
#### `window::bell`

```cpp
inline constexpr BoolFieldHandle<Window> bell{ {Window::field_name(Window::Field::bell), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-activity"></a>
#### `window::activity`

```cpp
inline constexpr BoolFieldHandle<Window> activity{ {Window::field_name(Window::Field::activity), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-index"></a>
#### `window::index`

```cpp
inline constexpr NumberFieldHandle<Window> index{ {Window::field_name(Window::Field::index), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-pane-count"></a>
#### `window::pane_count`

```cpp
inline constexpr NumberFieldHandle<Window> pane_count{ {Window::field_name(Window::Field::panes), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-width"></a>
#### `window::width`

```cpp
inline constexpr NumberFieldHandle<Window> width{ {Window::field_name(Window::Field::width), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-height"></a>
#### `window::height`

```cpp
inline constexpr NumberFieldHandle<Window> height{ {Window::field_name(Window::Field::height), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-window-linked-sessions"></a>
#### `window::linked_sessions`

```cpp
inline constexpr NumberFieldHandle<Window> linked_sessions{ {Window::field_name(Window::Field::linked_sessions), [](const Window& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-id"></a>
#### `pane::id`

```cpp
inline constexpr IdFieldHandle<Pane, PaneIdKind> id{ {Pane::field_name(Pane::Field::id), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-command"></a>
#### `pane::command`

```cpp
inline constexpr StringFieldHandle<Pane> command{ {Pane::field_name(Pane::Field::command), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-active"></a>
#### `pane::active`

```cpp
inline constexpr BoolFieldHandle<Pane> active{ {Pane::field_name(Pane::Field::active), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-window-id"></a>
#### `pane::window_id`

```cpp
inline constexpr IdFieldHandle<Pane, WindowIdKind> window_id{ {Pane::field_name(Pane::Field::window_id), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-session-id"></a>
#### `pane::session_id`

```cpp
inline constexpr IdFieldHandle<Pane, SessionIdKind> session_id{ {Pane::field_name(Pane::Field::session_id), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-session-name"></a>
#### `pane::session_name`

```cpp
inline constexpr StringFieldHandle<Pane> session_name{ {Pane::kSessionNameField, [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-title"></a>
#### `pane::title`

```cpp
inline constexpr StringFieldHandle<Pane> title{ {Pane::field_name(Pane::Field::title), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-tty"></a>
#### `pane::tty`

```cpp
inline constexpr StringFieldHandle<Pane> tty{ {Pane::field_name(Pane::Field::tty), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-path"></a>
#### `pane::path`

```cpp
inline constexpr StringFieldHandle<Pane> path{ {Pane::field_name(Pane::Field::path), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-dead"></a>
#### `pane::dead`

```cpp
inline constexpr BoolFieldHandle<Pane> dead{ {Pane::field_name(Pane::Field::dead), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-in-mode"></a>
#### `pane::in_mode`

```cpp
inline constexpr BoolFieldHandle<Pane> in_mode{ {Pane::field_name(Pane::Field::in_mode), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-index"></a>
#### `pane::index`

```cpp
inline constexpr NumberFieldHandle<Pane> index{ {Pane::field_name(Pane::Field::index), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-pid"></a>
#### `pane::pid`

```cpp
inline constexpr NumberFieldHandle<Pane> pid{ {Pane::field_name(Pane::Field::pid), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-width"></a>
#### `pane::width`

```cpp
inline constexpr NumberFieldHandle<Pane> width{ {Pane::field_name(Pane::Field::width), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-height"></a>
#### `pane::height`

```cpp
inline constexpr NumberFieldHandle<Pane> height{ {Pane::field_name(Pane::Field::height), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-at-top"></a>
#### `pane::at_top`

```cpp
inline constexpr BoolFieldHandle<Pane> at_top{ {Pane::field_name(Pane::Field::at_top), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-at-bottom"></a>
#### `pane::at_bottom`

```cpp
inline constexpr BoolFieldHandle<Pane> at_bottom{ {Pane::field_name(Pane::Field::at_bottom), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-at-left"></a>
#### `pane::at_left`

```cpp
inline constexpr BoolFieldHandle<Pane> at_left{ {Pane::field_name(Pane::Field::at_left), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-at-right"></a>
#### `pane::at_right`

```cpp
inline constexpr BoolFieldHandle<Pane> at_right{ {Pane::field_name(Pane::Field::at_right), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-piping"></a>
#### `pane::piping`

```cpp
inline constexpr BoolFieldHandle<Pane> piping{ {Pane::field_name(Pane::Field::piping), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-left"></a>
#### `pane::left`

```cpp
inline constexpr NumberFieldHandle<Pane> left{ {Pane::field_name(Pane::Field::left), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-top"></a>
#### `pane::top`

```cpp
inline constexpr NumberFieldHandle<Pane> top{ {Pane::field_name(Pane::Field::top), [](const Pane& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-pane-exit-status"></a>
#### `pane::exit_status`

```cpp
inline constexpr NumberFieldHandle<Pane> exit_status{ {Pane::field_name(Pane::Field::exit_status), [](const Pane& row) { /* implementation omitted */ }}};
```
A pane that has not exited reads -1, which tmux cannot report: the field is `WEXITSTATUS` and so is 0 through 255, or empty. That makes `pane::exit_status == 0` exactly the panes that exited cleanly and `pane::exit_status >= 0` exactly the ones that exited at all, rather than folding "still running" into status zero.

<a id="libtmux-entities-hpp-free-symbols-client-name"></a>
#### `client::name`

```cpp
inline constexpr StringFieldHandle<Client> name{ {Client::field_name(Client::Field::name), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-session-name"></a>
#### `client::session_name`

```cpp
inline constexpr StringFieldHandle<Client> session_name{ {Client::field_name(Client::Field::session_name), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-read-only"></a>
#### `client::read_only`

```cpp
inline constexpr BoolFieldHandle<Client> read_only{ {Client::field_name(Client::Field::read_only), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-tty"></a>
#### `client::tty`

```cpp
inline constexpr StringFieldHandle<Client> tty{ {Client::field_name(Client::Field::tty), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-terminal"></a>
#### `client::terminal`

```cpp
inline constexpr StringFieldHandle<Client> terminal{ {Client::field_name(Client::Field::terminal), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-control-mode"></a>
#### `client::control_mode`

```cpp
inline constexpr BoolFieldHandle<Client> control_mode{ {Client::field_name(Client::Field::control_mode), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-width"></a>
#### `client::width`

```cpp
inline constexpr NumberFieldHandle<Client> width{ {Client::field_name(Client::Field::width), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-height"></a>
#### `client::height`

```cpp
inline constexpr NumberFieldHandle<Client> height{ {Client::field_name(Client::Field::height), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-created"></a>
#### `client::created`

```cpp
inline constexpr NumberFieldHandle<Client> created{ {Client::field_name(Client::Field::created), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-last-activity"></a>
#### `client::last_activity`

```cpp
inline constexpr NumberFieldHandle<Client> last_activity{ {Client::field_name(Client::Field::last_activity), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-pid"></a>
#### `client::pid`

```cpp
inline constexpr NumberFieldHandle<Client> pid{ {Client::field_name(Client::Field::pid), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-active-pane-id"></a>
#### `client::active_pane_id`

```cpp
inline constexpr IdFieldHandle<Client, PaneIdKind> active_pane_id{ {Client::field_name(Client::Field::active_pane_id), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-flags"></a>
#### `client::flags`

```cpp
inline constexpr StringFieldHandle<Client> flags{ {Client::field_name(Client::Field::flags), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-client-window-id"></a>
#### `client::window_id`

```cpp
inline constexpr IdFieldHandle<Client, WindowIdKind> window_id{ {Client::field_name(Client::Field::window_id), [](const Client& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-command-name"></a>
#### `command::name`

```cpp
inline constexpr StringFieldHandle<Command> name{ {Command::field_name(Command::Field::name), [](const Command& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-command-alias"></a>
#### `command::alias`

```cpp
inline constexpr StringFieldHandle<Command> alias{ {Command::field_name(Command::Field::alias), [](const Command& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-command-usage"></a>
#### `command::usage`

```cpp
inline constexpr StringFieldHandle<Command> usage{ {Command::field_name(Command::Field::usage), [](const Command& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-buffer-name"></a>
#### `buffer::name`

```cpp
inline constexpr StringFieldHandle<Buffer> name{ {Buffer::field_name(Buffer::Field::name), [](const Buffer& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-buffer-size"></a>
#### `buffer::size`

```cpp
inline constexpr NumberFieldHandle<Buffer> size{ {Buffer::field_name(Buffer::Field::size), [](const Buffer& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-buffer-sample"></a>
#### `buffer::sample`

```cpp
inline constexpr StringFieldHandle<Buffer> sample{ {Buffer::field_name(Buffer::Field::sample), [](const Buffer& row) { /* implementation omitted */ }}};
```

<a id="libtmux-entities-hpp-free-symbols-buffer-created"></a>
#### `buffer::created`

```cpp
inline constexpr NumberFieldHandle<Buffer> created{ {Buffer::field_name(Buffer::Field::created), [](const Buffer& row) { /* implementation omitted */ }}};
```
Epoch seconds, as tmux renders it and as `-f` would compare it; the accessor beside this one answers `sys_seconds` because that is what a caller holds.

<a id="libtmux-program-hpp"></a>
## `libtmux/program.hpp`

A program run in a pane this library made for it.  `Server::run_program` starts one from an argument vector, and the `Program` it returns keeps how it ended, signals it, captures its screen and removes its pane. Neither `Server::run` nor a pane's shell command line owns one.

**Symbols:**

- [`ProgramOptions`](#libtmux-program-hpp-programoptions)
  - [`ProgramOptions::argv`](#libtmux-program-hpp-programoptions-argv)
  - [`ProgramOptions::start_directory`](#libtmux-program-hpp-programoptions-start-directory)
  - [`ProgramOptions::environment`](#libtmux-program-hpp-programoptions-environment)
  - [`ProgramOptions::width`](#libtmux-program-hpp-programoptions-width)
  - [`ProgramOptions::height`](#libtmux-program-hpp-programoptions-height)
- [`ProgramState`](#libtmux-program-hpp-programstate)
  - [`ProgramState::running`](#libtmux-program-hpp-programstate-running)
  - [`ProgramState::exited`](#libtmux-program-hpp-programstate-exited)
  - [`ProgramState::signalled`](#libtmux-program-hpp-programstate-signalled)
- [`ProgramStatus`](#libtmux-program-hpp-programstatus)
  - [`ProgramStatus::state`](#libtmux-program-hpp-programstatus-state)
  - [`ProgramStatus::exit_status`](#libtmux-program-hpp-programstatus-exit-status)
  - [`ProgramStatus::signal`](#libtmux-program-hpp-programstatus-signal)
  - [`ProgramStatus::signal_name`](#libtmux-program-hpp-programstatus-signal-name)
  - [`ProgramStatus::running`](#libtmux-program-hpp-programstatus-running)
  - [`ProgramStatus::exited`](#libtmux-program-hpp-programstatus-exited)
  - [`ProgramStatus::signalled`](#libtmux-program-hpp-programstatus-signalled)
  - [`ProgramStatus::ended`](#libtmux-program-hpp-programstatus-ended)
- [`ProgramWaitOptions`](#libtmux-program-hpp-programwaitoptions)
  - [`ProgramWaitOptions::timeout`](#libtmux-program-hpp-programwaitoptions-timeout)
  - [`ProgramWaitOptions::poll_interval`](#libtmux-program-hpp-programwaitoptions-poll-interval)
  - [`ProgramWaitOptions::cancel`](#libtmux-program-hpp-programwaitoptions-cancel)
- [`ProgramSignal`](#libtmux-program-hpp-programsignal)
  - [`ProgramSignal::terminate`](#libtmux-program-hpp-programsignal-terminate)
  - [`ProgramSignal::kill`](#libtmux-program-hpp-programsignal-kill)
- [`Program`](#libtmux-program-hpp-program)
  - [`Program::Program`](#libtmux-program-hpp-program-program)
  - [`Program::operator=`](#libtmux-program-hpp-program-operator)
  - [`Program::Program`](#libtmux-program-hpp-program-program-2)
  - [`Program::operator=`](#libtmux-program-hpp-program-operator-2)
  - [`Program::~Program`](#libtmux-program-hpp-program-program-3)
  - [`Program::open`](#libtmux-program-hpp-program-open)
  - [`Program::pane`](#libtmux-program-hpp-program-pane)
  - [`Program::status`](#libtmux-program-hpp-program-status)
  - [`Program::wait`](#libtmux-program-hpp-program-wait)
  - [`Program::capture`](#libtmux-program-hpp-program-capture)
  - [`Program::terminate`](#libtmux-program-hpp-program-terminate)
  - [`Program::close`](#libtmux-program-hpp-program-close)
- [`Free symbols`](#libtmux-program-hpp-free-symbols)
  - [`to_string`](#libtmux-program-hpp-free-symbols-to-string)

<a id="libtmux-program-hpp-programoptions"></a>
### `ProgramOptions`

What `Server::run_program()` starts, and where. A string in it that holds a NUL byte is refused.  versionadded: 0.3.0

```cpp
struct ProgramOptions;
```

<a id="libtmux-program-hpp-programoptions-argv"></a>
#### `ProgramOptions::argv`

```cpp
std::vector<std::string> argv{};
```
The executable, then its arguments. Required and non-empty.  Every element reaches the program as one argument, byte for byte: no shell reads a space, a `$`, a quote or a `;` in it, and an empty element stays an empty argument. tmux finds the executable on `PATH` the way `execvp` does.  tmux hands a lone word to the user's shell as a command line, so a program with no arguments is started through `nice -n 0`, which tmux has to find on `PATH` too. It replaces itself with the program, at the same priority and with the same environment.

<a id="libtmux-program-hpp-programoptions-start-directory"></a>
#### `ProgramOptions::start_directory`

```cpp
std::optional<std::string> start_directory{};
```
Where the program starts. Absent starts it in the working directory of the tmux client that asked, which is the calling process's by default.

<a id="libtmux-program-hpp-programoptions-environment"></a>
#### `ProgramOptions::environment`

```cpp
std::vector<std::pair<std::string, std::string>> environment{};
```
Variables the program starts with, on top of what tmux passes down.  Pairs rather than `NAME=value` strings: tmux takes a `-e` without an `=` without complaint and creates nothing, so the pair is joined here and a name carrying an `=` is refused where the command is built.  An empty value sets the variable to empty. It does not remove it. tmux replaces `PATH` with that of an unattached client that asks, which the default transport is, so a `PATH` listed here is not one to rely on. Pass an absolute path to the executable, or run it through `/usr/bin/env PATH=...` when it needs a different `PATH`.  Not a place for a secret. Each pair is an argument of the `tmux` process that starts the program, which other users can list while it runs, and tmux keeps it in the server's message log, which `show-messages` prints to any client. It is in the program's own environment too. tmux keeps it out of `#{pane_start_command}` and `show-environment`, and a failure's diagnostic from this library leaves the value out.

<a id="libtmux-program-hpp-programoptions-width"></a>
#### `ProgramOptions::width`

```cpp
std::optional<long long> width{};
```
The size of the terminal the program sees. A side left absent takes tmux's `default-size` option, 80x24 unless the server was told otherwise.

<a id="libtmux-program-hpp-programoptions-height"></a>
#### `ProgramOptions::height`

```cpp
std::optional<long long> height{};
```

<a id="libtmux-program-hpp-programstate"></a>
### `ProgramState`

How a program stands.  versionadded: 0.3.0

```cpp
enum class ProgramState : std::uint8_t;
```

<a id="libtmux-program-hpp-programstate-running"></a>
#### `ProgramState::running` — `running,`

Still running, or ended without tmux having collected how yet.

<a id="libtmux-program-hpp-programstate-exited"></a>
#### `ProgramState::exited` — `exited,`

Ended by returning an exit status.

<a id="libtmux-program-hpp-programstate-signalled"></a>
#### `ProgramState::signalled` — `signalled,`

Ended by a signal.

<a id="libtmux-program-hpp-programstatus"></a>
### `ProgramStatus`

How a program stood when tmux was asked.  tmux starts a program it cannot find and then reports it as one that exited: with status 1 from its own failed `exec`, or status 127 and a line from `nice` for a program with no arguments. Neither is told apart from a program that returned that status itself.  versionadded: 0.3.0

```cpp
struct ProgramStatus;
```

<a id="libtmux-program-hpp-programstatus-state"></a>
#### `ProgramStatus::state`

```cpp
ProgramState state{ProgramState::running};
```

<a id="libtmux-program-hpp-programstatus-exit-status"></a>
#### `ProgramStatus::exit_status`

```cpp
std::optional<int> exit_status{};
```
What the program returned. Present exactly when `state` is `exited`.

<a id="libtmux-program-hpp-programstatus-signal"></a>
#### `ProgramStatus::signal`

```cpp
std::optional<int> signal{};
```
The number of the signal that ended the program.  tmux reports the number on Linux and the name on a platform that keeps a table of them, such as macOS and the BSDs. That is read from tmux's source: the names have been checked on Linux only, by rewriting tmux's answer, and not on a platform that prints them. A name is turned back into a number only for the signals every POSIX platform numbers alike: `HUP`, `INT`, `QUIT`, `ILL`, `TRAP`, `ABRT`, `FPE`, `KILL`, `SEGV`, `PIPE`, `ALRM` and `TERM`. For any other name this is absent and `signal_name` holds what tmux said.

<a id="libtmux-program-hpp-programstatus-signal-name"></a>
#### `ProgramStatus::signal_name`

```cpp
std::string signal_name{};
```
The signal's name in capitals without `SIG`, such as `TERM`. Empty for a number outside the list above, which names a different signal on different platforms.

<a id="libtmux-program-hpp-programstatus-running"></a>
#### `ProgramStatus::running`

```cpp
[[nodiscard]] bool running() const noexcept;
```

<a id="libtmux-program-hpp-programstatus-exited"></a>
#### `ProgramStatus::exited`

```cpp
[[nodiscard]] bool exited() const noexcept;
```

<a id="libtmux-program-hpp-programstatus-signalled"></a>
#### `ProgramStatus::signalled`

```cpp
[[nodiscard]] bool signalled() const noexcept;
```

<a id="libtmux-program-hpp-programstatus-ended"></a>
#### `ProgramStatus::ended`

```cpp
[[nodiscard]] bool ended() const noexcept;
```
Whether the program has ended, either way.

<a id="libtmux-program-hpp-programwaitoptions"></a>
### `ProgramWaitOptions`

How long `Program::wait()` watches, and how often it looks.  versionadded: 0.3.0

```cpp
struct ProgramWaitOptions;
```

<a id="libtmux-program-hpp-programwaitoptions-timeout"></a>
#### `ProgramWaitOptions::timeout`

```cpp
std::optional<std::chrono::milliseconds> timeout{};
```
Absent waits until the program ends or the wait is cancelled. The deadline is checked between reads, so one read of a tmux that has stopped answering can outlast it by the server's command timeout.

<a id="libtmux-program-hpp-programwaitoptions-poll-interval"></a>
#### `ProgramWaitOptions::poll_interval`

```cpp
std::chrono::milliseconds poll_interval{50};
```
Delay between reads. Anything under a millisecond is read as one. A cancellation is noticed between reads as well, so within this delay unless a read is under way, and a read of a tmux that has stopped answering lasts up to the server's command timeout.

<a id="libtmux-program-hpp-programwaitoptions-cancel"></a>
#### `ProgramWaitOptions::cancel`

```cpp
CancellationToken cancel{};
```
Ends the wait with `FailureKind::cancelled`. The program keeps running.

<a id="libtmux-program-hpp-programsignal"></a>
### `ProgramSignal`

Which signal `Program::terminate()` sends.  versionadded: 0.3.0

```cpp
enum class ProgramSignal : std::uint8_t;
```

<a id="libtmux-program-hpp-programsignal-terminate"></a>
#### `ProgramSignal::terminate` — `terminate,`

`SIGTERM`, which a program may catch to shut down in order.

<a id="libtmux-program-hpp-programsignal-kill"></a>
#### `ProgramSignal::kill` — `kill,`

`SIGKILL`, which it cannot catch.

<a id="libtmux-program-hpp-program"></a>
### `Program`

A running program and the pane made for it.  Move-only, because it owns the pane: `close()` removes it, and so does the destructor. Removing the pane hangs up the program's terminal and sends no other signal, so a program that ignores or handles `SIGHUP` outlives its pane. `terminate(ProgramSignal::kill)` and then `wait()` end one first.  The pane is the only one in a detached session `Server::run_program` created. tmux removes a session with its last pane, so that session goes when the program is closed, unless another client or a user's hook has put a pane or a window in it. A session of somebody else's goes the same way if the program's pane is all it holds by then, after a `swap-pane` or a `link-window`, or because the two are grouped. No other session is touched.  Reading does not end anything. `status()`, `wait()` and `capture()` only observe, and a wait that times out or is cancelled leaves the program running. `pane()` reaches the pane for input: `send_text`, `send_key` and `wait_for_text` work on it as on any other.  The pane stands for the program only until somebody respawns it. From then on `status()`, `wait()`, `capture()` and `terminate()` fail with `FailureKind::missing` and leave the other process alone. The process id and the command line of the pane tell the two apart. The pane keeps those of the program in its `@libtmux-program` option, behind a random name that no other start has.  tmux 3.8 and newer print no process id once the pane's terminal is closed, because the process ended or closed it. Two cases are not told apart there:  - A respawn with the same command line, or with none, which repeats it. Once that process has ended or closed its terminal it is read as this program, unless a call had already found the pane respawned. That is remembered. - On 3.8 itself, a pane emptied with `respawn-pane -E`. It reports the program's end, by `SIGHUP`, or reads as running if the program had already ended. Its screen can hold somebody else's text. From 3.8a it is told apart, as a respawn is.  `close()` goes by the same signs: it leaves a pane that somebody respawned or emptied, and removes it in these two cases.  tmux keeps the pane after the program ends so that its status and its last screen can still be read. The exit status and signal are exact. The end of the output is not always on that screen, as `capture()` says.  The const members may be called from several threads at once, so one thread can `wait()` while another calls `terminate()` or reads the screen. `close()`, a move and the destructor change the owner, so no other thread may be using it then: cancel a wait and let it return first.  versionadded: 0.3.0

```cpp
class Program final;
```

<a id="libtmux-program-hpp-program-program"></a>
#### `Program::Program`

```cpp
Program(const Program&) = delete;
```

<a id="libtmux-program-hpp-program-operator"></a>
#### `Program::operator=`

```cpp
Program& operator=(const Program&) = delete;
```

<a id="libtmux-program-hpp-program-program-2"></a>
#### `Program::Program`

```cpp
Program(Program&& other) noexcept;
```

<a id="libtmux-program-hpp-program-operator-2"></a>
#### `Program::operator=`

```cpp
Program& operator=(Program&& other) noexcept;
```
Closes the program this one owned before taking over the one `other` owns.

<a id="libtmux-program-hpp-program-program-3"></a>
#### `Program::~Program`

```cpp
~Program() noexcept;
```
Calls `close()` and drops its result. A caller that needs to know whether the pane went calls `close()` itself first.

<a id="libtmux-program-hpp-program-open"></a>
#### `Program::open`

```cpp
[[nodiscard]] bool open() const noexcept;
```
Whether this still owns its pane: false once closed or moved from.

<a id="libtmux-program-hpp-program-pane"></a>
#### `Program::pane`

```cpp
[[nodiscard]] Pane pane() const;
```
The pane as it stood when the program started. Its `pid()` is the program's process id on the server's machine.

<a id="libtmux-program-hpp-program-status"></a>
#### `Program::status`

```cpp
[[nodiscard]] expected<ProgramStatus, CommandFailure> status() const;
```
Ask tmux how the program stands. A pane that has gone, a pane that runs a process other than the one started here, or a server that has gone, is a failure rather than a status. A program that has ended is reported as ended while a process it left behind still holds its terminal.  tmux gives up on an answer that takes it more than 100 ms. It is asked up to three times, and then this fails with `FailureKind::timeout`.

<a id="libtmux-program-hpp-program-wait"></a>
#### `Program::wait`

```cpp
[[nodiscard]] expected<ProgramStatus, CommandFailure> wait(const ProgramWaitOptions& options = {}) const;
```
Watch until the program ends, and report how.  A program that ended before the first read is still reported, because tmux keeps its pane. A wait whose deadline passes returns the last status it read, whose state is `running`. That is a value and no failure, so a caller with a deadline checks `ended()` on what comes back. An answer tmux gave up on does not end the wait before its deadline.  A process the program left on its terminal does not hold up the wait for longer than half a second, in which tmux reads what the program wrote last.  If a user pipes the pane with `pipe-pane`, the wait goes on until that command has all of the output, because closing the program cuts off the rest. It ends at the deadline, or after 30 seconds without one.  Once the wait has read how the program ended it reports that, also if the pane goes, somebody respawns it or tmux stops answering before the output is complete.

<a id="libtmux-program-hpp-program-capture"></a>
#### `Program::capture`

```cpp
[[nodiscard]] expected<std::string, CommandFailure> capture(CaptureOptions options = {}) const;
```
The program's screen, as `Pane::capture` reads it: the visible rows unless `options` asks for scrollback, and at most `options.output_limit` bytes, or the server's limit when that is absent. A screen that does not fit is a failure rather than a shortened answer. Works after the program has ended, until the pane is closed. A pane that has gone or runs a process other than the one started here fails with `FailureKind::missing`, as it does for `status()`. A user's `after-capture-pane` hook runs: what it prints follows the screen, and one that fails makes this fail, as it does `Pane::capture`.  The text is the screen tmux holds, as UTF-8: a wide or combining character comes back as the program wrote it, and a byte that is not valid UTF-8 comes back as U+FFFD.  The end of a program's output can be missing when the program exits right after writing it. tmux closes the pane's terminal when it collects the program and sees nothing pending there ([window.c](https://github.com/tmux/tmux/blob/3.7/window.c#L372-L384)), so output still on its way at that moment is lost. A caller that needs the end of the output has the program stay until it is read.  tmux also deletes rows below the cursor when the window gets lower ([screen.c](https://github.com/tmux/tmux/blob/3.7/screen.c#L424-L433)), which a client that attaches can cause. Nothing here says that rows are missing.

<a id="libtmux-program-hpp-program-terminate"></a>
#### `Program::terminate`

```cpp
[[nodiscard]] expected<void, CommandFailure> terminate(ProgramSignal signal = ProgramSignal::terminate) const;
```
Send the program a signal, on the machine the server is on.  Success means that `kill` sent it, or that the program had already ended and there was nothing to send. The program may still be running: `wait()` says when it has ended, and how. Only the process tmux started is signalled, not what it started in turn.  A signal that was not sent is a failure. It is `FailureKind::refused` when `kill` failed, as it does for a program running as another user, and `FailureKind::missing` when the pane has gone or holds something else, or when this `Program` was closed or moved from.  tmux 3.8 and newer print no process id for a program that closed its terminal. The one it started with is signalled then, if `ps` shows it as a child of the tmux server. In the rare case tmux's 100 ms format timer expires while expanding `if-shell`'s inner job string, this call can return success without signalling.

<a id="libtmux-program-hpp-program-close"></a>
#### `Program::close`

```cpp
[[nodiscard]] expected<void, CommandFailure> close();
```
Remove the pane, and with it the session made for the program. The program is hung up, not waited for, and may still be running afterwards.  A pane that somebody respawned or emptied holds nothing of this program's. It stays, with what runs in it, and this succeeds and gives it up. tmux compares and removes in one step.  A window that holds only this pane is removed as a window. A user's `after-kill-pane` hook runs only if somebody put another pane in it.  A pane that is already gone counts as closed, and so does one whose tmux server has ended or been replaced. A socket somebody removed does not say that its server ended, so it is a failure. On a failure this still owns the pane, and the call can be made again. Calling it on a closed `Program` does nothing.

<a id="libtmux-program-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-program-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(ProgramState state) noexcept;
```

<a id="libtmux-snapshot-hpp"></a>
## `libtmux/snapshot.hpp`

tmux format requests and the snapshots their output becomes.  A snapshot is everything one tmux listing returned: the bytes, the rows parsed out of them, and the connection that produced them. Entities are a shared pointer to one of these plus a row index, which is why an entity can be copied, stored and returned with no owner to keep alive, and why iterating a filtered range never spawns tmux — the process ran once, when the snapshot was taken.  A snapshot is a moment. Nothing in it changes when tmux does; asking for current state means taking another one.

**Symbols:**

- [`Snapshot`](#libtmux-snapshot-hpp-snapshot)
  - [`Snapshot::format_request`](#libtmux-snapshot-hpp-snapshot-format-request)
  - [`Snapshot::from_recording`](#libtmux-snapshot-hpp-snapshot-from-recording)
  - [`Snapshot::Snapshot`](#libtmux-snapshot-hpp-snapshot-snapshot)
  - [`Snapshot::operator=`](#libtmux-snapshot-hpp-snapshot-operator)
  - [`Snapshot::Snapshot`](#libtmux-snapshot-hpp-snapshot-snapshot-2)
  - [`Snapshot::operator=`](#libtmux-snapshot-hpp-snapshot-operator-2)
  - [`Snapshot::~Snapshot`](#libtmux-snapshot-hpp-snapshot-snapshot-3)
  - [`Snapshot::index_of`](#libtmux-snapshot-hpp-snapshot-index-of)
  - [`Snapshot::rows`](#libtmux-snapshot-hpp-snapshot-rows)
- [`Free symbols`](#libtmux-snapshot-hpp-free-symbols)
  - [`kFormatSeparator`](#libtmux-snapshot-hpp-free-symbols-kformatseparator)
  - [`kFormatEscape`](#libtmux-snapshot-hpp-free-symbols-kformatescape)

<a id="libtmux-snapshot-hpp-snapshot"></a>
### `Snapshot`

Owning row storage, shared by every entity taken from it.

```cpp
class Snapshot;
```

<a id="libtmux-snapshot-hpp-snapshot-format-request"></a>
#### `Snapshot::format_request`

```cpp
[[nodiscard]] static std::string format_request(std::span<const std::string_view> fields);
```
Build the escaped tmux `-F` format string for `fields`, terminating every field with `kFormatSeparator` so trailing empty values remain columns.

<a id="libtmux-snapshot-hpp-snapshot-from-recording"></a>
#### `Snapshot::from_recording`

```cpp
[[nodiscard]] static std::shared_ptr<const Snapshot> from_recording(std::span<const std::string_view> fields, std::string output);
```
Output that did not come from a live server: a recording, a fixture, a test. Entities read and filter exactly as they would from a listing, and anything that would run a command reports that there is no connection. Embedded newlines remain value bytes; the final row terminator is optional. Returns null if a row does not match the fields it claims to have.

<a id="libtmux-snapshot-hpp-snapshot-snapshot"></a>
#### `Snapshot::Snapshot`

```cpp
Snapshot(const Snapshot&) = delete;
```

<a id="libtmux-snapshot-hpp-snapshot-operator"></a>
#### `Snapshot::operator=`

```cpp
Snapshot& operator=(const Snapshot&) = delete;
```

<a id="libtmux-snapshot-hpp-snapshot-snapshot-2"></a>
#### `Snapshot::Snapshot`

```cpp
Snapshot(Snapshot&&) = delete;
```

<a id="libtmux-snapshot-hpp-snapshot-operator-2"></a>
#### `Snapshot::operator=`

```cpp
Snapshot& operator=(Snapshot&&) = delete;
```

<a id="libtmux-snapshot-hpp-snapshot-snapshot-3"></a>
#### `Snapshot::~Snapshot`

```cpp
~Snapshot();
```

<a id="libtmux-snapshot-hpp-snapshot-index-of"></a>
#### `Snapshot::index_of`

```cpp
[[nodiscard]] std::size_t index_of(std::string_view field) const noexcept;
```

<a id="libtmux-snapshot-hpp-snapshot-rows"></a>
#### `Snapshot::rows`

```cpp
[[nodiscard]] const std::vector<std::vector<std::string_view>>& rows() const noexcept;
```

<a id="libtmux-snapshot-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-snapshot-hpp-free-symbols-kformatseparator"></a>
#### `kFormatSeparator`

```cpp
inline constexpr std::string_view kFormatSeparator = "␞";
```
tmux joins requested formats with a separator that cannot appear in a format name. U+241E matches the Python implementation's default so both can read the same recorded output.  It is multi-byte, so every tmux this library starts is passed `-u`: a tmux that believes the terminal is not UTF-8 substitutes an underscore and no row splits at all.

<a id="libtmux-snapshot-hpp-free-symbols-kformatescape"></a>
#### `kFormatEscape`

```cpp
inline constexpr std::string_view kFormatEscape = "␛";
```
Escape marker (U+241B) for literal separator and marker bytes inside values.  tmux accepts literal `kFormatSeparator` bytes in user-supplied names (such as window names), so live listings encode `kFormatEscape` as `␛E` and `kFormatSeparator` as `␛S` before joining fields. Decoding reverses both unambiguously after splitting.

<a id="libtmux-filter-expr-hpp"></a>
## `libtmux/filter_expr.hpp`

Value-semantic filter expressions over explicit snapshots.  An expression owns every operand it compares against, so it can outlive the call that built it and can be stored, copied, and later translated. It is deliberately not an expression template: the node set is a closed variant, so the same value that filters a range in memory can be inspected and, later, compiled to a tmux `-f` format string.

**Symbols:**

- [`StringOp`](#libtmux-filter-expr-hpp-stringop)
  - [`StringOp::equals`](#libtmux-filter-expr-hpp-stringop-equals)
  - [`StringOp::iequals`](#libtmux-filter-expr-hpp-stringop-iequals)
  - [`StringOp::contains`](#libtmux-filter-expr-hpp-stringop-contains)
  - [`StringOp::starts_with`](#libtmux-filter-expr-hpp-stringop-starts-with)
  - [`StringOp::ends_with`](#libtmux-filter-expr-hpp-stringop-ends-with)
- [`NumberOp`](#libtmux-filter-expr-hpp-numberop)
  - [`NumberOp::equals`](#libtmux-filter-expr-hpp-numberop-equals)
  - [`NumberOp::not_equals`](#libtmux-filter-expr-hpp-numberop-not-equals)
  - [`NumberOp::less`](#libtmux-filter-expr-hpp-numberop-less)
  - [`NumberOp::less_equal`](#libtmux-filter-expr-hpp-numberop-less-equal)
  - [`NumberOp::greater`](#libtmux-filter-expr-hpp-numberop-greater)
  - [`NumberOp::greater_equal`](#libtmux-filter-expr-hpp-numberop-greater-equal)
- [`Combine`](#libtmux-filter-expr-hpp-combine)
  - [`Combine::conjunction`](#libtmux-filter-expr-hpp-combine-conjunction)
  - [`Combine::disjunction`](#libtmux-filter-expr-hpp-combine-disjunction)
- [`StringField`](#libtmux-filter-expr-hpp-stringfield)
  - [`StringField::name`](#libtmux-filter-expr-hpp-stringfield-name)
  - [`StringField::string_view`](#libtmux-filter-expr-hpp-stringfield-string-view)
- [`BoolField`](#libtmux-filter-expr-hpp-boolfield)
  - [`BoolField::name`](#libtmux-filter-expr-hpp-boolfield-name)
  - [`BoolField::bool`](#libtmux-filter-expr-hpp-boolfield-bool)
- [`NumberField`](#libtmux-filter-expr-hpp-numberfield)
  - [`NumberField::name`](#libtmux-filter-expr-hpp-numberfield-name)
  - [`NumberField::long`](#libtmux-filter-expr-hpp-numberfield-long)
- [`FilterExpr`](#libtmux-filter-expr-hpp-filterexpr)
  - [`FilterExpr::Node`](#libtmux-filter-expr-hpp-filterexpr-node)
  - [`FilterExpr::FilterExpr`](#libtmux-filter-expr-hpp-filterexpr-filterexpr)
  - [`FilterExpr::FilterExpr`](#libtmux-filter-expr-hpp-filterexpr-filterexpr-2)
  - [`FilterExpr::operator=`](#libtmux-filter-expr-hpp-filterexpr-operator)
  - [`FilterExpr::FilterExpr`](#libtmux-filter-expr-hpp-filterexpr-filterexpr-3)
  - [`FilterExpr::operator=`](#libtmux-filter-expr-hpp-filterexpr-operator-2)
  - [`FilterExpr::~FilterExpr`](#libtmux-filter-expr-hpp-filterexpr-filterexpr-4)
  - [`FilterExpr::operator()`](#libtmux-filter-expr-hpp-filterexpr-operator-3)
  - [`FilterExpr::node`](#libtmux-filter-expr-hpp-filterexpr-node-2)
  - [`FilterExpr::operator&&`](#libtmux-filter-expr-hpp-filterexpr-operator-4)
  - [`FilterExpr::operator||`](#libtmux-filter-expr-hpp-filterexpr-operator-5)
- [`FilterExpr::StringTest`](#libtmux-filter-expr-hpp-filterexpr-stringtest)
  - [`FilterExpr::StringTest::field`](#libtmux-filter-expr-hpp-filterexpr-stringtest-field)
  - [`FilterExpr::StringTest::op`](#libtmux-filter-expr-hpp-filterexpr-stringtest-op)
  - [`FilterExpr::StringTest::operand`](#libtmux-filter-expr-hpp-filterexpr-stringtest-operand)
- [`FilterExpr::BoolTest`](#libtmux-filter-expr-hpp-filterexpr-booltest)
  - [`FilterExpr::BoolTest::field`](#libtmux-filter-expr-hpp-filterexpr-booltest-field)
  - [`FilterExpr::BoolTest::expected`](#libtmux-filter-expr-hpp-filterexpr-booltest-expected)
- [`FilterExpr::NumberTest`](#libtmux-filter-expr-hpp-filterexpr-numbertest)
  - [`FilterExpr::NumberTest::field`](#libtmux-filter-expr-hpp-filterexpr-numbertest-field)
  - [`FilterExpr::NumberTest::op`](#libtmux-filter-expr-hpp-filterexpr-numbertest-op)
  - [`FilterExpr::NumberTest::operand`](#libtmux-filter-expr-hpp-filterexpr-numbertest-operand)
- [`FilterExpr::Group`](#libtmux-filter-expr-hpp-filterexpr-group)
  - [`FilterExpr::Group::combine`](#libtmux-filter-expr-hpp-filterexpr-group-combine)
  - [`FilterExpr::Group::operands`](#libtmux-filter-expr-hpp-filterexpr-group-operands)
- [`FilterExpr::Negation`](#libtmux-filter-expr-hpp-filterexpr-negation)
  - [`FilterExpr::Negation::operand`](#libtmux-filter-expr-hpp-filterexpr-negation-operand)
- [`FilterExpr::RelationTest`](#libtmux-filter-expr-hpp-filterexpr-relationtest)
  - [`FilterExpr::RelationTest::relation`](#libtmux-filter-expr-hpp-filterexpr-relationtest-relation)
  - [`FilterExpr::RelationTest::quantifier`](#libtmux-filter-expr-hpp-filterexpr-relationtest-quantifier)
  - [`FilterExpr::RelationTest::bool`](#libtmux-filter-expr-hpp-filterexpr-relationtest-bool)
  - [`FilterExpr::RelationTest::child`](#libtmux-filter-expr-hpp-filterexpr-relationtest-child)
- [`StringFieldHandle`](#libtmux-filter-expr-hpp-stringfieldhandle)
  - [`StringFieldHandle::field`](#libtmux-filter-expr-hpp-stringfieldhandle-field)
  - [`StringFieldHandle::operator()`](#libtmux-filter-expr-hpp-stringfieldhandle-operator)
  - [`StringFieldHandle::operator()`](#libtmux-filter-expr-hpp-stringfieldhandle-operator-2)
  - [`StringFieldHandle::operator==`](#libtmux-filter-expr-hpp-stringfieldhandle-operator-3)
  - [`StringFieldHandle::operator!=`](#libtmux-filter-expr-hpp-stringfieldhandle-operator-4)
  - [`StringFieldHandle::iequals`](#libtmux-filter-expr-hpp-stringfieldhandle-iequals)
  - [`StringFieldHandle::contains`](#libtmux-filter-expr-hpp-stringfieldhandle-contains)
  - [`StringFieldHandle::starts_with`](#libtmux-filter-expr-hpp-stringfieldhandle-starts-with)
  - [`StringFieldHandle::ends_with`](#libtmux-filter-expr-hpp-stringfieldhandle-ends-with)
- [`IdFieldHandle`](#libtmux-filter-expr-hpp-idfieldhandle)
  - [`IdFieldHandle::field`](#libtmux-filter-expr-hpp-idfieldhandle-field)
  - [`IdFieldHandle::operator()`](#libtmux-filter-expr-hpp-idfieldhandle-operator)
  - [`IdFieldHandle::operator()`](#libtmux-filter-expr-hpp-idfieldhandle-operator-2)
  - [`IdFieldHandle::as_string_field`](#libtmux-filter-expr-hpp-idfieldhandle-as-string-field)
  - [`IdFieldHandle::operator==`](#libtmux-filter-expr-hpp-idfieldhandle-operator-3)
  - [`IdFieldHandle::operator!=`](#libtmux-filter-expr-hpp-idfieldhandle-operator-4)
  - [`IdFieldHandle::operator==`](#libtmux-filter-expr-hpp-idfieldhandle-operator-5)
  - [`IdFieldHandle::operator!=`](#libtmux-filter-expr-hpp-idfieldhandle-operator-6)
  - [`IdFieldHandle::operator==`](#libtmux-filter-expr-hpp-idfieldhandle-operator-7)
  - [`IdFieldHandle::operator!=`](#libtmux-filter-expr-hpp-idfieldhandle-operator-8)
  - [`IdFieldHandle::iequals`](#libtmux-filter-expr-hpp-idfieldhandle-iequals)
  - [`IdFieldHandle::contains`](#libtmux-filter-expr-hpp-idfieldhandle-contains)
  - [`IdFieldHandle::starts_with`](#libtmux-filter-expr-hpp-idfieldhandle-starts-with)
  - [`IdFieldHandle::ends_with`](#libtmux-filter-expr-hpp-idfieldhandle-ends-with)
- [`NumberFieldHandle`](#libtmux-filter-expr-hpp-numberfieldhandle)
  - [`NumberFieldHandle::field`](#libtmux-filter-expr-hpp-numberfieldhandle-field)
  - [`NumberFieldHandle::operator()`](#libtmux-filter-expr-hpp-numberfieldhandle-operator)
  - [`NumberFieldHandle::operator==`](#libtmux-filter-expr-hpp-numberfieldhandle-operator-2)
  - [`NumberFieldHandle::operator!=`](#libtmux-filter-expr-hpp-numberfieldhandle-operator-3)
  - [`NumberFieldHandle::operator<`](#libtmux-filter-expr-hpp-numberfieldhandle-operator-4)
  - [`NumberFieldHandle::operator<=`](#libtmux-filter-expr-hpp-numberfieldhandle-operator-5)
  - [`NumberFieldHandle::operator>`](#libtmux-filter-expr-hpp-numberfieldhandle-operator-6)
  - [`NumberFieldHandle::operator>=`](#libtmux-filter-expr-hpp-numberfieldhandle-operator-7)
- [`BoolFieldHandle`](#libtmux-filter-expr-hpp-boolfieldhandle)
  - [`BoolFieldHandle::field`](#libtmux-filter-expr-hpp-boolfieldhandle-field)
  - [`BoolFieldHandle::operator()`](#libtmux-filter-expr-hpp-boolfieldhandle-operator)
  - [`BoolFieldHandle::operatorFilterExpr<Entity>`](#libtmux-filter-expr-hpp-boolfieldhandle-operatorfilterexpr-entity)
  - [`BoolFieldHandle::operator==`](#libtmux-filter-expr-hpp-boolfieldhandle-operator-2)
  - [`BoolFieldHandle::operator!=`](#libtmux-filter-expr-hpp-boolfieldhandle-operator-3)
- [`Free symbols`](#libtmux-filter-expr-hpp-free-symbols)
  - [`is_character_type_v`](#libtmux-filter-expr-hpp-free-symbols-is-character-type-v)
  - [`FlagOperand`](#libtmux-filter-expr-hpp-free-symbols-flagoperand)
  - [`NumberOperand`](#libtmux-filter-expr-hpp-free-symbols-numberoperand)
  - [`operator!`](#libtmux-filter-expr-hpp-free-symbols-operator)
  - [`operator&&`](#libtmux-filter-expr-hpp-free-symbols-operator-2)
  - [`operator&&`](#libtmux-filter-expr-hpp-free-symbols-operator-3)
  - [`operator||`](#libtmux-filter-expr-hpp-free-symbols-operator-4)
  - [`operator||`](#libtmux-filter-expr-hpp-free-symbols-operator-5)
  - [`operator!`](#libtmux-filter-expr-hpp-free-symbols-operator-6)
  - [`operator&&`](#libtmux-filter-expr-hpp-free-symbols-operator-7)
  - [`operator||`](#libtmux-filter-expr-hpp-free-symbols-operator-8)
  - [`tmuxq::matching`](#libtmux-filter-expr-hpp-free-symbols-tmuxq-matching)
  - [`tmuxq::matching`](#libtmux-filter-expr-hpp-free-symbols-tmuxq-matching-2)
  - [`matching`](#libtmux-filter-expr-hpp-free-symbols-matching)

<a id="libtmux-filter-expr-hpp-stringop"></a>
### `StringOp`

How a text field is compared. `iequals` folds case; the rest do not.

```cpp
enum class StringOp : std::uint8_t;
```

<a id="libtmux-filter-expr-hpp-stringop-equals"></a>
#### `StringOp::equals` — `equals,`

<a id="libtmux-filter-expr-hpp-stringop-iequals"></a>
#### `StringOp::iequals` — `iequals,`

<a id="libtmux-filter-expr-hpp-stringop-contains"></a>
#### `StringOp::contains` — `contains,`

<a id="libtmux-filter-expr-hpp-stringop-starts-with"></a>
#### `StringOp::starts_with` — `starts_with,`

<a id="libtmux-filter-expr-hpp-stringop-ends-with"></a>
#### `StringOp::ends_with` — `ends_with,`

<a id="libtmux-filter-expr-hpp-numberop"></a>
### `NumberOp`

tmux renders a count, a size and an index as text. Comparing them as text puts "9" after "10", so a numeric field is its own kind with its own operations rather than a string field a caller must remember to convert. How a numeric field is compared, on the value rather than on its text.

```cpp
enum class NumberOp : std::uint8_t;
```

<a id="libtmux-filter-expr-hpp-numberop-equals"></a>
#### `NumberOp::equals` — `equals,`

<a id="libtmux-filter-expr-hpp-numberop-not-equals"></a>
#### `NumberOp::not_equals` — `not_equals,`

<a id="libtmux-filter-expr-hpp-numberop-less"></a>
#### `NumberOp::less` — `less,`

<a id="libtmux-filter-expr-hpp-numberop-less-equal"></a>
#### `NumberOp::less_equal` — `less_equal,`

<a id="libtmux-filter-expr-hpp-numberop-greater"></a>
#### `NumberOp::greater` — `greater,`

<a id="libtmux-filter-expr-hpp-numberop-greater-equal"></a>
#### `NumberOp::greater_equal` — `greater_equal,`

<a id="libtmux-filter-expr-hpp-combine"></a>
### `Combine`

Whether a group's operands must all hold or any one of them.

```cpp
enum class Combine : std::uint8_t;
```

<a id="libtmux-filter-expr-hpp-combine-conjunction"></a>
#### `Combine::conjunction` — `conjunction,`

<a id="libtmux-filter-expr-hpp-combine-disjunction"></a>
#### `Combine::disjunction` — `disjunction,`

<a id="libtmux-filter-expr-hpp-stringfield"></a>
### `StringField`

A field is a named accessor: the name is what a future tmux-format lowering needs, the accessor is what in-memory evaluation needs.  The two halves are only as consistent as whoever paired them, and nothing in the type system pairs them. A field naming `pane_title` while reading `pane_current_command` evaluates one way in memory and lowers to another, and the built-in handles avoid that only by taking their name from the entity's own `kFields` array rather than spelling it again.  Which is enough here and not enough everywhere. A caller may build a field however they like and get whatever they built — their process, their predicate. What must not follow is a forged pairing crossing a process boundary, so a document arriving from anywhere else is resolved by name against what this library actually queries, and a name it does not know is refused rather than evaluated to nothing. That check lives with the wire format, in the JSON integration, because it is the boundary that needs it.

```cpp
template <typename Entity> struct StringField;
```

<a id="libtmux-filter-expr-hpp-stringfield-name"></a>
#### `StringField::name`

```cpp
std::string_view name;
```

<a id="libtmux-filter-expr-hpp-stringfield-string-view"></a>
#### `StringField::string_view`

```cpp
std::string_view (*read)(const Entity&);
```

<a id="libtmux-filter-expr-hpp-boolfield"></a>
### `BoolField`

A flag on an entity, named for the expression and read through a function pointer rather than a member pointer so the same descriptor works for a field computed from several tmux tokens.

```cpp
template <typename Entity> struct BoolField;
```

<a id="libtmux-filter-expr-hpp-boolfield-name"></a>
#### `BoolField::name`

```cpp
std::string_view name;
```

<a id="libtmux-filter-expr-hpp-boolfield-bool"></a>
#### `BoolField::bool`

```cpp
bool (*read)(const Entity&);
```

<a id="libtmux-filter-expr-hpp-numberfield"></a>
### `NumberField`

A numeric field on an entity, read as a number rather than as the text tmux sends, so `9` orders before `10`.

```cpp
template <typename Entity> struct NumberField;
```

<a id="libtmux-filter-expr-hpp-numberfield-name"></a>
#### `NumberField::name`

```cpp
std::string_view name;
```

<a id="libtmux-filter-expr-hpp-numberfield-long"></a>
#### `NumberField::long`

```cpp
long long (*read)(const Entity&);
```

<a id="libtmux-filter-expr-hpp-filterexpr"></a>
### `FilterExpr`

A filter over one entity type, as a value.  Owns every operand it compares against, so it outlives the call that built it and can be stored and copied. The node set is a closed variant rather than an expression template, which is what lets the same value both filter a range already in memory and be translated to a tmux `-f` format later.

```cpp
template <typename Entity> class FilterExpr;
```

<a id="libtmux-filter-expr-hpp-filterexpr-node"></a>
#### `FilterExpr::Node`

```cpp
using Node = std::variant<StringTest, BoolTest, NumberTest, Group, Negation, std::unique_ptr<RelationTest>>;
```

<a id="libtmux-filter-expr-hpp-filterexpr-filterexpr"></a>
#### `FilterExpr::FilterExpr`

```cpp
explicit FilterExpr(Node node);
```

<a id="libtmux-filter-expr-hpp-filterexpr-filterexpr-2"></a>
#### `FilterExpr::FilterExpr`

```cpp
FilterExpr(const FilterExpr& other);
```

<a id="libtmux-filter-expr-hpp-filterexpr-operator"></a>
#### `FilterExpr::operator=`

```cpp
FilterExpr& operator=(const FilterExpr& other);
```

<a id="libtmux-filter-expr-hpp-filterexpr-filterexpr-3"></a>
#### `FilterExpr::FilterExpr`

```cpp
FilterExpr(FilterExpr&&) noexcept = default;
```

<a id="libtmux-filter-expr-hpp-filterexpr-operator-2"></a>
#### `FilterExpr::operator=`

```cpp
FilterExpr& operator=(FilterExpr&&) noexcept = default;
```

<a id="libtmux-filter-expr-hpp-filterexpr-filterexpr-4"></a>
#### `FilterExpr::~FilterExpr`

```cpp
~FilterExpr() = default;
```

<a id="libtmux-filter-expr-hpp-filterexpr-operator-3"></a>
#### `FilterExpr::operator()`

```cpp
[[nodiscard]] bool operator()(const Entity& entity) const;
```

<a id="libtmux-filter-expr-hpp-filterexpr-node-2"></a>
#### `FilterExpr::node`

```cpp
[[nodiscard]] const Node& node() const noexcept;
```

<a id="libtmux-filter-expr-hpp-filterexpr-operator-4"></a>
#### `FilterExpr::operator&&`

```cpp
[[nodiscard]] friend FilterExpr operator&&(FilterExpr left, FilterExpr right);
```

<a id="libtmux-filter-expr-hpp-filterexpr-operator-5"></a>
#### `FilterExpr::operator||`

```cpp
[[nodiscard]] friend FilterExpr operator||(FilterExpr left, FilterExpr right);
```

<a id="libtmux-filter-expr-hpp-filterexpr-stringtest"></a>
### `FilterExpr::StringTest`

A text field compared against an operand this node owns.

```cpp
struct StringTest;
```

<a id="libtmux-filter-expr-hpp-filterexpr-stringtest-field"></a>
#### `FilterExpr::StringTest::field`

```cpp
StringField<Entity> field;
```

<a id="libtmux-filter-expr-hpp-filterexpr-stringtest-op"></a>
#### `FilterExpr::StringTest::op`

```cpp
StringOp op;
```

<a id="libtmux-filter-expr-hpp-filterexpr-stringtest-operand"></a>
#### `FilterExpr::StringTest::operand`

```cpp
std::string operand;
```

<a id="libtmux-filter-expr-hpp-filterexpr-booltest"></a>
### `FilterExpr::BoolTest`

A flag compared against an expected value.

```cpp
struct BoolTest;
```

<a id="libtmux-filter-expr-hpp-filterexpr-booltest-field"></a>
#### `FilterExpr::BoolTest::field`

```cpp
BoolField<Entity> field;
```

<a id="libtmux-filter-expr-hpp-filterexpr-booltest-expected"></a>
#### `FilterExpr::BoolTest::expected`

```cpp
bool expected;
```

<a id="libtmux-filter-expr-hpp-filterexpr-numbertest"></a>
### `FilterExpr::NumberTest`

A numeric field compared against a number.

```cpp
struct NumberTest;
```

<a id="libtmux-filter-expr-hpp-filterexpr-numbertest-field"></a>
#### `FilterExpr::NumberTest::field`

```cpp
NumberField<Entity> field;
```

<a id="libtmux-filter-expr-hpp-filterexpr-numbertest-op"></a>
#### `FilterExpr::NumberTest::op`

```cpp
NumberOp op;
```

<a id="libtmux-filter-expr-hpp-filterexpr-numbertest-operand"></a>
#### `FilterExpr::NumberTest::operand`

```cpp
long long operand;
```

<a id="libtmux-filter-expr-hpp-filterexpr-group"></a>
### `FilterExpr::Group`

Several expressions combined, all of them or any of them.

```cpp
struct Group;
```

<a id="libtmux-filter-expr-hpp-filterexpr-group-combine"></a>
#### `FilterExpr::Group::combine`

```cpp
Combine combine;
```

<a id="libtmux-filter-expr-hpp-filterexpr-group-operands"></a>
#### `FilterExpr::Group::operands`

```cpp
std::vector<FilterExpr> operands;
```

<a id="libtmux-filter-expr-hpp-filterexpr-negation"></a>
### `FilterExpr::Negation`

One expression inverted. Held indirectly because a node cannot contain itself by value.

```cpp
struct Negation;
```

<a id="libtmux-filter-expr-hpp-filterexpr-negation-operand"></a>
#### `FilterExpr::Negation::operand`

```cpp
std::unique_ptr<FilterExpr> operand;
```

<a id="libtmux-filter-expr-hpp-filterexpr-relationtest"></a>
### `FilterExpr::RelationTest`

A relation crosses to another entity type, so its child expression cannot live in this variant. The node keeps the relation name and quantifier for inspection and owns the evaluation by value.

```cpp
struct RelationTest;
```

<a id="libtmux-filter-expr-hpp-filterexpr-relationtest-relation"></a>
#### `FilterExpr::RelationTest::relation`

```cpp
std::string relation;
```

<a id="libtmux-filter-expr-hpp-filterexpr-relationtest-quantifier"></a>
#### `FilterExpr::RelationTest::quantifier`

```cpp
int quantifier;
```

<a id="libtmux-filter-expr-hpp-filterexpr-relationtest-bool"></a>
#### `FilterExpr::RelationTest::bool`

```cpp
std::function<bool(const Entity&)> evaluate;
```

<a id="libtmux-filter-expr-hpp-filterexpr-relationtest-child"></a>
#### `FilterExpr::RelationTest::child`

```cpp
LoweredExpression child;
```
The child compares another entity, so it cannot live in this variant. Its lowered form can, which is what keeps a relation translatable.

<a id="libtmux-filter-expr-hpp-stringfieldhandle"></a>
### `StringFieldHandle`

A typed field handle. Only the operations a field's type actually supports are declared, so `pane::active.starts_with(...)` is a compile error rather than a runtime surprise.  A handle also reads a row, so the same name serves as a ranges projection — and a flag handle as a predicate — rather than a lambda that spells the accessor a second time. `sort(panes, {}, pane::index)` then orders by the number tmux rendered, where projecting the text puts `%10` before `%9`.

```cpp
template <typename Entity> struct StringFieldHandle;
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-field"></a>
#### `StringFieldHandle::field`

```cpp
StringField<Entity> field;
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-operator"></a>
#### `StringFieldHandle::operator()`

```cpp
[[nodiscard]] std::string_view operator()(const Entity& row LIBTMUX_LIFETIMEBOUND) const;
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-operator-2"></a>
#### `StringFieldHandle::operator()`

```cpp
std::string_view operator()(const Entity&&) const = LIBTMUX_DELETED("keep the entity alive while reading a string field");
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-operator-3"></a>
#### `StringFieldHandle::operator==`

```cpp
[[nodiscard]] FilterExpr<Entity> operator==(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-operator-4"></a>
#### `StringFieldHandle::operator!=`

```cpp
[[nodiscard]] FilterExpr<Entity> operator!=(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-iequals"></a>
#### `StringFieldHandle::iequals`

```cpp
[[nodiscard]] FilterExpr<Entity> iequals(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-contains"></a>
#### `StringFieldHandle::contains`

```cpp
[[nodiscard]] FilterExpr<Entity> contains(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-starts-with"></a>
#### `StringFieldHandle::starts_with`

```cpp
[[nodiscard]] FilterExpr<Entity> starts_with(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-stringfieldhandle-ends-with"></a>
#### `StringFieldHandle::ends_with`

```cpp
[[nodiscard]] FilterExpr<Entity> ends_with(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle"></a>
### `IdFieldHandle`

A typed entity-id field handle. Keeps the id kind intact across filter comparisons and relation joins while still accepting plain text literals.

```cpp
template <typename Entity, typename Kind> struct IdFieldHandle;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-field"></a>
#### `IdFieldHandle::field`

```cpp
StringField<Entity> field;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-operator"></a>
#### `IdFieldHandle::operator()`

```cpp
[[nodiscard]] std::string_view operator()(const Entity& row LIBTMUX_LIFETIMEBOUND) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-operator-2"></a>
#### `IdFieldHandle::operator()`

```cpp
std::string_view operator()(const Entity&&) const = LIBTMUX_DELETED("keep the entity alive while reading an id field");
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-as-string-field"></a>
#### `IdFieldHandle::as_string_field`

```cpp
[[nodiscard]] constexpr StringFieldHandle<Entity> as_string_field() const noexcept;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-operator-3"></a>
#### `IdFieldHandle::operator==`

```cpp
[[nodiscard]] FilterExpr<Entity> operator==(const EntityId<Kind>& operand) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-operator-4"></a>
#### `IdFieldHandle::operator!=`

```cpp
[[nodiscard]] FilterExpr<Entity> operator!=(const EntityId<Kind>& operand) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-operator-5"></a>
#### `IdFieldHandle::operator==`

```cpp
template <typename OtherKind> requires(!std::same_as<OtherKind, Kind>) FilterExpr<Entity> operator==(const EntityId<OtherKind>&) const = LIBTMUX_DELETED("compare an id field only with its own EntityId kind");
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-operator-6"></a>
#### `IdFieldHandle::operator!=`

```cpp
template <typename OtherKind> requires(!std::same_as<OtherKind, Kind>) FilterExpr<Entity> operator!=(const EntityId<OtherKind>&) const = LIBTMUX_DELETED("compare an id field only with its own EntityId kind");
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-operator-7"></a>
#### `IdFieldHandle::operator==`

```cpp
[[nodiscard]] FilterExpr<Entity> operator==(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-operator-8"></a>
#### `IdFieldHandle::operator!=`

```cpp
[[nodiscard]] FilterExpr<Entity> operator!=(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-iequals"></a>
#### `IdFieldHandle::iequals`

```cpp
[[nodiscard]] FilterExpr<Entity> iequals(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-contains"></a>
#### `IdFieldHandle::contains`

```cpp
[[nodiscard]] FilterExpr<Entity> contains(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-starts-with"></a>
#### `IdFieldHandle::starts_with`

```cpp
[[nodiscard]] FilterExpr<Entity> starts_with(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-idfieldhandle-ends-with"></a>
#### `IdFieldHandle::ends_with`

```cpp
[[nodiscard]] FilterExpr<Entity> ends_with(std::string_view operand) const;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle"></a>
### `NumberFieldHandle`

The value a numeric field name resolves to in an expression, whose comparison operators build the node rather than comparing anything.

```cpp
template <typename Entity> struct NumberFieldHandle;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle-field"></a>
#### `NumberFieldHandle::field`

```cpp
NumberField<Entity> field;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle-operator"></a>
#### `NumberFieldHandle::operator()`

```cpp
[[nodiscard]] long long operator()(const Entity& row) const;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle-operator-2"></a>
#### `NumberFieldHandle::operator==`

```cpp
template <NumberOperand Operand> [[nodiscard]] FilterExpr<Entity> operator==(Operand operand) const;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle-operator-3"></a>
#### `NumberFieldHandle::operator!=`

```cpp
template <NumberOperand Operand> [[nodiscard]] FilterExpr<Entity> operator!=(Operand operand) const;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle-operator-4"></a>
#### `NumberFieldHandle::operator<`

```cpp
template <NumberOperand Operand> [[nodiscard]] FilterExpr<Entity> operator<(Operand operand) const;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle-operator-5"></a>
#### `NumberFieldHandle::operator<=`

```cpp
template <NumberOperand Operand> [[nodiscard]] FilterExpr<Entity> operator<=(Operand operand) const;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle-operator-6"></a>
#### `NumberFieldHandle::operator>`

```cpp
template <NumberOperand Operand> [[nodiscard]] FilterExpr<Entity> operator>(Operand operand) const;
```

<a id="libtmux-filter-expr-hpp-numberfieldhandle-operator-7"></a>
#### `NumberFieldHandle::operator>=`

```cpp
template <NumberOperand Operand> [[nodiscard]] FilterExpr<Entity> operator>=(Operand operand) const;
```

<a id="libtmux-filter-expr-hpp-boolfieldhandle"></a>
### `BoolFieldHandle`

The value a flag's name resolves to in an expression. Converts to a filter on its own, so naming the field is the same as testing it for true.

```cpp
template <typename Entity> struct BoolFieldHandle;
```

<a id="libtmux-filter-expr-hpp-boolfieldhandle-field"></a>
#### `BoolFieldHandle::field`

```cpp
BoolField<Entity> field;
```

<a id="libtmux-filter-expr-hpp-boolfieldhandle-operator"></a>
#### `BoolFieldHandle::operator()`

```cpp
[[nodiscard]] bool operator()(const Entity& row) const;
```

<a id="libtmux-filter-expr-hpp-boolfieldhandle-operatorfilterexpr-entity"></a>
#### `BoolFieldHandle::operatorFilterExpr<Entity>`

```cpp
[[nodiscard]] operator FilterExpr<Entity>() const;
```

<a id="libtmux-filter-expr-hpp-boolfieldhandle-operator-2"></a>
#### `BoolFieldHandle::operator==`

```cpp
template <FlagOperand Operand> [[nodiscard]] FilterExpr<Entity> operator==(Operand expected) const;
```

<a id="libtmux-filter-expr-hpp-boolfieldhandle-operator-3"></a>
#### `BoolFieldHandle::operator!=`

```cpp
template <FlagOperand Operand> [[nodiscard]] FilterExpr<Entity> operator!=(Operand expected) const;
```

<a id="libtmux-filter-expr-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-filter-expr-hpp-free-symbols-is-character-type-v"></a>
#### `is_character_type_v`

```cpp
template <typename Type> inline constexpr bool is_character_type_v = std::same_as<Type, char> || std::same_as<Type, wchar_t> || std::same_as<Type, char8_t> || std::same_as<Type, char16_t> || std::same_as<Type, char32_t>;
```
Whether `Type` is a type whose purpose is to name a character. `char` is one; `signed char` and `unsigned char` (`int8_t`, `uint8_t`) are small integers and are not.

<a id="libtmux-filter-expr-hpp-free-symbols-flagoperand"></a>
#### `FlagOperand`

```cpp
template <typename Type> concept FlagOperand = std::same_as<Type, bool>;
```
What a flag field is compared with: a `bool`, and nothing that merely converts to one. A pointer converts to `bool`, so `field == "false"` once built a node that tested for true.

<a id="libtmux-filter-expr-hpp-free-symbols-numberoperand"></a>
#### `NumberOperand`

```cpp
template <typename Type> concept NumberOperand = std::integral<Type> && !std::same_as<Type, bool> && !is_character_type_v<Type> && std::in_range<long long>(std::numeric_limits<Type>::max()) && std::in_range<long long>(std::numeric_limits<Type>::min());
```
What a numeric field is compared with: an integer that is neither a `bool` nor a character type, and whose every value the field's `long long` holds. A floating-point operand would be truncated, a character would become its code, and an unsigned type as wide as `long long` could wrap to a negative number, so none of them is an operand; `std::uint8_t` and `unsigned int` are. A caller who means one of the refused types converts it first and owns the conversion.

<a id="libtmux-filter-expr-hpp-free-symbols-operator"></a>
#### `operator!`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> operator!(FilterExpr<Entity> operand);
```

<a id="libtmux-filter-expr-hpp-free-symbols-operator-2"></a>
#### `operator&&`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> operator&&(FilterExpr<Entity> left, BoolFieldHandle<Entity> right);
```

<a id="libtmux-filter-expr-hpp-free-symbols-operator-3"></a>
#### `operator&&`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> operator&&(BoolFieldHandle<Entity> left, FilterExpr<Entity> right);
```

<a id="libtmux-filter-expr-hpp-free-symbols-operator-4"></a>
#### `operator||`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> operator||(FilterExpr<Entity> left, BoolFieldHandle<Entity> right);
```

<a id="libtmux-filter-expr-hpp-free-symbols-operator-5"></a>
#### `operator||`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> operator||(BoolFieldHandle<Entity> left, FilterExpr<Entity> right);
```

<a id="libtmux-filter-expr-hpp-free-symbols-operator-6"></a>
#### `operator!`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> operator!(BoolFieldHandle<Entity> operand);
```

<a id="libtmux-filter-expr-hpp-free-symbols-operator-7"></a>
#### `operator&&`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> operator&&(BoolFieldHandle<Entity> left, BoolFieldHandle<Entity> right);
```

<a id="libtmux-filter-expr-hpp-free-symbols-operator-8"></a>
#### `operator||`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> operator||(BoolFieldHandle<Entity> left, BoolFieldHandle<Entity> right);
```

<a id="libtmux-filter-expr-hpp-free-symbols-tmuxq-matching"></a>
#### `tmuxq::matching`

```cpp
template <typename Entity> [[nodiscard]] auto matching(FilterExpr<Entity> expr);
```
`matching(expr)` is a range adaptor closure so it composes with std views.

<a id="libtmux-filter-expr-hpp-free-symbols-tmuxq-matching-2"></a>
#### `tmuxq::matching`

```cpp
template <typename Entity> [[nodiscard]] auto matching(BoolFieldHandle<Entity> field);
```
A bare flag field is a complete question, so it adapts a range directly.

<a id="libtmux-filter-expr-hpp-free-symbols-matching"></a>
#### `matching`

```cpp
using tmuxq::matching;
```

<a id="libtmux-relations-hpp"></a>
## `libtmux/relations.hpp`

Relation quantifiers over to-many and to-one links.  The quantifier is named rather than inferred so a reader never has to guess what an empty relation means: `all_of` is satisfied by an empty relation, `any_of` is not, and `none_of` is. That is the vacuous-truth convention the standard algorithms already use, stated explicitly because getting it wrong silently changes which entities a filter returns.

**Symbols:**

- [`Quantifier`](#libtmux-relations-hpp-quantifier)
  - [`Quantifier::any_of`](#libtmux-relations-hpp-quantifier-any-of)
  - [`Quantifier::all_of`](#libtmux-relations-hpp-quantifier-all-of)
  - [`Quantifier::none_of`](#libtmux-relations-hpp-quantifier-none-of)
  - [`Quantifier::is`](#libtmux-relations-hpp-quantifier-is)
- [`Free symbols`](#libtmux-relations-hpp-free-symbols)
  - [`children_of`](#libtmux-relations-hpp-free-symbols-children-of)
  - [`children_of`](#libtmux-relations-hpp-free-symbols-children-of-2)
  - [`children_of`](#libtmux-relations-hpp-free-symbols-children-of-3)
  - [`children_of`](#libtmux-relations-hpp-free-symbols-children-of-4)
  - [`parent_of`](#libtmux-relations-hpp-free-symbols-parent-of)
  - [`RelatedMany`](#libtmux-relations-hpp-free-symbols-relatedmany)
  - [`RelatedOne`](#libtmux-relations-hpp-free-symbols-relatedone)
  - [`quantified`](#libtmux-relations-hpp-free-symbols-quantified)
  - [`any_of`](#libtmux-relations-hpp-free-symbols-any-of)
  - [`all_of`](#libtmux-relations-hpp-free-symbols-all-of)
  - [`none_of`](#libtmux-relations-hpp-free-symbols-none-of)
  - [`is`](#libtmux-relations-hpp-free-symbols-is)
  - [`parent_of`](#libtmux-relations-hpp-free-symbols-parent-of-2)
  - [`parent_of`](#libtmux-relations-hpp-free-symbols-parent-of-3)
  - [`parent_of`](#libtmux-relations-hpp-free-symbols-parent-of-4)
  - [`parent_of`](#libtmux-relations-hpp-free-symbols-parent-of-5)
  - [`parent_of`](#libtmux-relations-hpp-free-symbols-parent-of-6)

<a id="libtmux-relations-hpp-quantifier"></a>
### `Quantifier`

How a filter applies across a relation.  `all_of` and `none_of` hold for an empty relation, which is set theory rather than an oversight; `any_of` is usually what a caller means.

```cpp
enum class Quantifier : std::uint8_t;
```

<a id="libtmux-relations-hpp-quantifier-any-of"></a>
#### `Quantifier::any_of` — `any_of,`

<a id="libtmux-relations-hpp-quantifier-all-of"></a>
#### `Quantifier::all_of` — `all_of,`

<a id="libtmux-relations-hpp-quantifier-none-of"></a>
#### `Quantifier::none_of` — `none_of,`

<a id="libtmux-relations-hpp-quantifier-is"></a>
#### `Quantifier::is` — `is,`

<a id="libtmux-relations-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-relations-hpp-free-symbols-children-of"></a>
#### `children_of`

```cpp
template <typename Parent, typename Child, typename Range> requires std::ranges::borrowed_range<Range> && std::ranges::range<const std::views::all_t<Range>> && std::same_as<std::ranges::range_value_t<Range>, Child> [[nodiscard]] auto children_of(Range&& rows, StringFieldHandle<Child> foreign_key, StringFieldHandle<Parent> key);
```
Join two listings on the id one of them carries.  A relation predicate has to reach the related rows without running tmux, so the caller lists both kinds once and links them here. The result borrows the rows it was given, exactly as a filtered view does, so it must not outlive the listing it reads.

<a id="libtmux-relations-hpp-free-symbols-children-of-2"></a>
#### `children_of`

```cpp
template <typename Parent, typename Child, typename Range> requires(!std::ranges::borrowed_range<Range>) && std::same_as<std::ranges::range_value_t<Range>, Child> auto children_of(Range&&, StringFieldHandle<Child>, StringFieldHandle<Parent>) = LIBTMUX_DELETED("keep the child listing alive while using the relation");
```

<a id="libtmux-relations-hpp-free-symbols-children-of-3"></a>
#### `children_of`

```cpp
template <typename Parent, typename Child, typename Kind, typename Range> requires std::ranges::borrowed_range<Range> && std::ranges::range<const std::views::all_t<Range>> && std::same_as<std::ranges::range_value_t<Range>, Child> [[nodiscard]] auto children_of(Range&& rows, IdFieldHandle<Child, Kind> foreign_key, IdFieldHandle<Parent, Kind> key);
```

<a id="libtmux-relations-hpp-free-symbols-children-of-4"></a>
#### `children_of`

```cpp
template <typename Parent, typename Child, typename Kind, typename Range> requires(!std::ranges::borrowed_range<Range>) && std::same_as<std::ranges::range_value_t<Range>, Child> auto children_of(Range&&, IdFieldHandle<Child, Kind>, IdFieldHandle<Parent, Kind>) = LIBTMUX_DELETED("keep the child listing alive while using the relation");
```

<a id="libtmux-relations-hpp-free-symbols-parent-of"></a>
#### `parent_of`

```cpp
template <typename Child, typename Parent, typename Range> requires std::ranges::borrowed_range<Range> && std::ranges::range<const std::views::all_t<Range>> && std::is_lvalue_reference_v<std::ranges::range_reference_t<Range>> && std::same_as<std::remove_cvref_t<std::ranges::range_reference_t<Range>>, Parent> [[nodiscard]] auto parent_of(Range&& rows, StringFieldHandle<Child> foreign_key, StringFieldHandle<Parent> key);
```
The same join read the other way: the one row a child points at, or none. Keep `rows` alive while using the lookup or a row it returns.

<a id="libtmux-relations-hpp-free-symbols-relatedmany"></a>
#### `RelatedMany`

```cpp
template <typename Entity, typename Read> using RelatedMany = std::ranges::range_value_t< std::remove_cvref_t<std::invoke_result_t<Read, const Entity&>>>;
```
The related entity is whatever the accessor yields, so a bare flag field can stand in for a predicate here exactly as it does in `matching`.

<a id="libtmux-relations-hpp-free-symbols-relatedone"></a>
#### `RelatedOne`

```cpp
template <typename Entity, typename Read> using RelatedOne = std::remove_cvref_t< std::remove_pointer_t<std::invoke_result_t<Read, const Entity&>>>;
```

<a id="libtmux-relations-hpp-free-symbols-quantified"></a>
#### `quantified`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> quantified(std::string name, Quantifier quantifier, auto read, auto predicate);
```
To-many and to-one links take different accessors, so they get different builders rather than one that has to compile both shapes.

<a id="libtmux-relations-hpp-free-symbols-any-of"></a>
#### `any_of`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> any_of(std::string name, auto read, auto predicate);
```

<a id="libtmux-relations-hpp-free-symbols-all-of"></a>
#### `all_of`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> all_of(std::string name, auto read, auto predicate);
```

<a id="libtmux-relations-hpp-free-symbols-none-of"></a>
#### `none_of`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> none_of(std::string name, auto read, auto predicate);
```

<a id="libtmux-relations-hpp-free-symbols-is"></a>
#### `is`

```cpp
template <typename Entity> [[nodiscard]] FilterExpr<Entity> is(std::string name, auto read, auto predicate);
```
An absent to-one link never satisfies `is`: a window with no active pane is not a window whose active pane runs an editor.

<a id="libtmux-relations-hpp-free-symbols-parent-of-2"></a>
#### `parent_of`

```cpp
template <typename Child, typename Parent, typename Kind, typename Range> requires std::ranges::borrowed_range<Range> && std::ranges::range<const std::views::all_t<Range>> && std::is_lvalue_reference_v<std::ranges::range_reference_t<Range>> && std::same_as<std::remove_cvref_t<std::ranges::range_reference_t<Range>>, Parent> [[nodiscard]] auto parent_of(Range&& rows, IdFieldHandle<Child, Kind> foreign_key, IdFieldHandle<Parent, Kind> key);
```

<a id="libtmux-relations-hpp-free-symbols-parent-of-3"></a>
#### `parent_of`

```cpp
template <typename Child, typename Parent, typename Kind, typename Range> requires std::ranges::borrowed_range<Range> && (!std::is_lvalue_reference_v<std::ranges::range_reference_t<Range>>) && std::same_as<std::ranges::range_value_t<Range>, Parent> auto parent_of(Range&&, IdFieldHandle<Child, Kind>, IdFieldHandle<Parent, Kind>) = LIBTMUX_DELETED("parent_of returns a pointer to an element, so the range must " "yield lvalue references");
```

<a id="libtmux-relations-hpp-free-symbols-parent-of-4"></a>
#### `parent_of`

```cpp
template <typename Child, typename Parent, typename Range> requires std::ranges::borrowed_range<Range> && (!std::is_lvalue_reference_v<std::ranges::range_reference_t<Range>>) && std::same_as<std::ranges::range_value_t<Range>, Parent> auto parent_of(Range&&, StringFieldHandle<Child>, StringFieldHandle<Parent>) = LIBTMUX_DELETED("parent_of returns a pointer to an element, so the range must " "yield lvalue references");
```

<a id="libtmux-relations-hpp-free-symbols-parent-of-5"></a>
#### `parent_of`

```cpp
template <typename Child, typename Parent, typename Kind, typename Range> requires(!std::ranges::borrowed_range<Range>) && std::same_as<std::ranges::range_value_t<Range>, Parent> auto parent_of(Range&&, IdFieldHandle<Child, Kind>, IdFieldHandle<Parent, Kind>) = LIBTMUX_DELETED( "keep the parent listing alive while using the lookup or its result");
```

<a id="libtmux-relations-hpp-free-symbols-parent-of-6"></a>
#### `parent_of`

```cpp
template <typename Child, typename Parent, typename Range> requires(!std::ranges::borrowed_range<Range>) && std::same_as<std::ranges::range_value_t<Range>, Parent> auto parent_of(Range&&, StringFieldHandle<Child>, StringFieldHandle<Parent>) = LIBTMUX_DELETED( "keep the parent listing alive while using the lookup or its result");
```

<a id="libtmux-cardinality-hpp"></a>
## `libtmux/cardinality.hpp`

Exception-free cardinality over snapshot views.  Callers ask for one entity far more often than they want to handle a range, and the two ways that request can fail are not the same failure: finding nothing is ordinary, finding several means the caller's filter was wrong. These return types keep both outcomes in the value channel.

**Symbols:**

- [`CardinalityError`](#libtmux-cardinality-hpp-cardinalityerror)
  - [`CardinalityError::none_matched`](#libtmux-cardinality-hpp-cardinalityerror-none-matched)
  - [`CardinalityError::several_matched`](#libtmux-cardinality-hpp-cardinalityerror-several-matched)
- [`Free symbols`](#libtmux-cardinality-hpp-free-symbols)
  - [`to_string`](#libtmux-cardinality-hpp-free-symbols-to-string)
  - [`Referenced`](#libtmux-cardinality-hpp-free-symbols-referenced)
  - [`ReferenceRange`](#libtmux-cardinality-hpp-free-symbols-referencerange)
  - [`first`](#libtmux-cardinality-hpp-free-symbols-first)
  - [`first`](#libtmux-cardinality-hpp-free-symbols-first-2)
  - [`exactly_one`](#libtmux-cardinality-hpp-free-symbols-exactly-one)
  - [`exactly_one`](#libtmux-cardinality-hpp-free-symbols-exactly-one-2)
  - [`first_owned`](#libtmux-cardinality-hpp-free-symbols-first-owned)
  - [`exactly_one_owned`](#libtmux-cardinality-hpp-free-symbols-exactly-one-owned)

<a id="libtmux-cardinality-hpp-cardinalityerror"></a>
### `CardinalityError`

Why a lookup that required exactly one match did not get one.  The two want opposite fixes, which is why they are distinct: one needs wider criteria and the other needs narrower.

```cpp
enum class CardinalityError : std::uint8_t;
```

<a id="libtmux-cardinality-hpp-cardinalityerror-none-matched"></a>
#### `CardinalityError::none_matched` — `none_matched,`

<a id="libtmux-cardinality-hpp-cardinalityerror-several-matched"></a>
#### `CardinalityError::several_matched` — `several_matched,`

<a id="libtmux-cardinality-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-cardinality-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(CardinalityError error) noexcept;
```

<a id="libtmux-cardinality-hpp-free-symbols-referenced"></a>
#### `Referenced`

```cpp
template <std::ranges::input_range Range> using Referenced = std::reference_wrapper<const std::ranges::range_value_t<Range>>;
```

<a id="libtmux-cardinality-hpp-free-symbols-referencerange"></a>
#### `ReferenceRange`

```cpp
template <typename Range> concept ReferenceRange = std::ranges::forward_range<Range> && std::is_lvalue_reference_v<std::ranges::range_reference_t<Range>>;
```
A forward range yielding lvalue references. Iterator copies and advancement must preserve the referenced elements for a borrowed lookup.

<a id="libtmux-cardinality-hpp-free-symbols-first"></a>
#### `first`

```cpp
template <ReferenceRange Range> [[nodiscard]] const std::ranges::range_value_t<Range>* first(Range& range);
```
Returns a pointer to the first element, or null when the range is empty. Erasing the element, reallocating its vector, or destroying its storage invalidates the pointer. Use `first_owned` to keep a copy.

<a id="libtmux-cardinality-hpp-free-symbols-first-2"></a>
#### `first`

```cpp
template <typename Range> auto first(const Range&&) = delete;
```

<a id="libtmux-cardinality-hpp-free-symbols-exactly-one"></a>
#### `exactly_one`

```cpp
template <ReferenceRange Range> [[nodiscard]] expected<Referenced<Range>, CardinalityError> exactly_one(Range& range);
```
`exactly_one` states that several is a caller error, and says which one.

<a id="libtmux-cardinality-hpp-free-symbols-exactly-one-2"></a>
#### `exactly_one`

```cpp
template <typename Range> auto exactly_one(const Range&&) = delete;
```

<a id="libtmux-cardinality-hpp-free-symbols-first-owned"></a>
#### `first_owned`

```cpp
template <std::ranges::input_range Range> requires std::constructible_from<std::ranges::range_value_t<Range>, std::ranges::range_reference_t<Range>> [[nodiscard]] std::optional<std::ranges::range_value_t<Range>> first_owned(Range&& range);
```
Copies referenced elements; moves when an iterator yields an rvalue. A temporary view over an lvalue container therefore leaves that container intact. Owning the element does not extend storage borrowed by its own members.

<a id="libtmux-cardinality-hpp-free-symbols-exactly-one-owned"></a>
#### `exactly_one_owned`

```cpp
template <std::ranges::input_range Range> requires std::constructible_from<std::ranges::range_value_t<Range>, std::ranges::range_reference_t<Range>> && std::move_constructible<std::ranges::range_value_t<Range>> [[nodiscard]] expected<std::ranges::range_value_t<Range>, CardinalityError> exactly_one_owned(Range&& range);
```
A forward range's iterator can be copied and advanced independently of the original, so a second element rules the range out before the first is materialized. A single-pass range (a stream, a generator) shares mutable state between copies instead, so it has no way to look ahead: the first element must be materialized before the range can be advanced to check for a second, and an error there still consumes it.

<a id="libtmux-delivery-hpp"></a>
## `libtmux/delivery.hpp`

How far a tmux command is known to have progressed before a failure.  Only `not_started` is safe to retry without inspecting the operation. `written` means the complete request reached the transport but no terminal reply did. `replied` means tmux produced a terminal reply. `indeterminate` means the transport cannot prove whether tmux saw or completed the request.

**Symbols:**

- [`DeliveryStatus`](#libtmux-delivery-hpp-deliverystatus)
  - [`DeliveryStatus::not_started`](#libtmux-delivery-hpp-deliverystatus-not-started)
  - [`DeliveryStatus::written`](#libtmux-delivery-hpp-deliverystatus-written)
  - [`DeliveryStatus::replied`](#libtmux-delivery-hpp-deliverystatus-replied)
  - [`DeliveryStatus::indeterminate`](#libtmux-delivery-hpp-deliverystatus-indeterminate)
- [`Free symbols`](#libtmux-delivery-hpp-free-symbols)
  - [`to_string`](#libtmux-delivery-hpp-free-symbols-to-string)

<a id="libtmux-delivery-hpp-deliverystatus"></a>
### `DeliveryStatus`

How far a command is known to have got before something stopped it.  This is the value that decides whether retrying is safe: only `not_started` is safe blindly, and `indeterminate` is an answer rather than a missing one.

```cpp
enum class DeliveryStatus : std::uint8_t;
```

<a id="libtmux-delivery-hpp-deliverystatus-not-started"></a>
#### `DeliveryStatus::not_started` — `not_started,`

<a id="libtmux-delivery-hpp-deliverystatus-written"></a>
#### `DeliveryStatus::written` — `written,`

<a id="libtmux-delivery-hpp-deliverystatus-replied"></a>
#### `DeliveryStatus::replied` — `replied,`

<a id="libtmux-delivery-hpp-deliverystatus-indeterminate"></a>
#### `DeliveryStatus::indeterminate` — `indeterminate,`

<a id="libtmux-delivery-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-delivery-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(DeliveryStatus status) noexcept;
```

<a id="libtmux-error-hpp"></a>
## `libtmux/error.hpp`

Crossing between this library's error types.  There are two runtime failure types, because the two transports answer different questions: `CommandFailure` says whether tmux acted, and `ProtocolError` says what the control wire did. A caller that handles both surfaces wants one type, and wrote the same adapter to get it.  The validation enums are a separate matter. Each names why a pure argument builder refused, and none of them ever reached tmux — which is why they are their own small types rather than failures with a delivery status. Folding one into a `CommandFailure` is always `validation` and `not_started`, and this is where that is written once.  Its own header, not `command.hpp`: only a caller that crosses surfaces pays for including every error type at once.

**Symbols:**

- [`Free symbols`](#libtmux-error-hpp-free-symbols)
  - [`as_command_failure`](#libtmux-error-hpp-free-symbols-as-command-failure)
  - [`as_protocol_error`](#libtmux-error-hpp-free-symbols-as-protocol-error)
  - [`is_validation_reason`](#libtmux-error-hpp-free-symbols-is-validation-reason)
  - [`TargetError`](#libtmux-error-hpp-free-symbols-targeterror)
  - [`SocketError`](#libtmux-error-hpp-free-symbols-socketerror)
  - [`CardinalityError`](#libtmux-error-hpp-free-symbols-cardinalityerror)
  - [`LookupParseError`](#libtmux-error-hpp-free-symbols-lookupparseerror)
  - [`VersionError`](#libtmux-error-hpp-free-symbols-versionerror)
  - [`KeyError`](#libtmux-error-hpp-free-symbols-keyerror)
  - [`as_command_failure`](#libtmux-error-hpp-free-symbols-as-command-failure-2)

<a id="libtmux-error-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-error-hpp-free-symbols-as-command-failure"></a>
#### `as_command_failure`

```cpp
[[nodiscard]] inline CommandFailure as_command_failure(ProtocolError error);
```
A control-wire failure as a command failure, keeping what it says about delivery — the one thing a caller cannot reconstruct. A protocol error that never started is a validation refusal; past that point the wire is what broke, which is `pipe`.

<a id="libtmux-error-hpp-free-symbols-as-protocol-error"></a>
#### `as_protocol_error`

```cpp
[[nodiscard]] inline ProtocolError as_protocol_error(CommandFailure failure);
```
The other direction, for a caller handing a command failure to a surface that speaks the wire's type. The kind is dropped because the wire has no word for it; the diagnostic carries what it said.

<a id="libtmux-error-hpp-free-symbols-is-validation-reason"></a>
#### `is_validation_reason`

```cpp
template <typename Reason> inline constexpr bool is_validation_reason = false;
```
Which error types name a validation reason rather than a runtime failure. Opted in one by one rather than matched on being an enum: `FailureKind` and `DeliveryStatus` are enums too, and neither is a reason a call was refused.

<a id="libtmux-error-hpp-free-symbols-targeterror"></a>
#### `TargetError`

```cpp
template <> inline constexpr bool is_validation_reason<TargetError> = true;
```

<a id="libtmux-error-hpp-free-symbols-socketerror"></a>
#### `SocketError`

```cpp
template <> inline constexpr bool is_validation_reason<SocketError> = true;
```

<a id="libtmux-error-hpp-free-symbols-cardinalityerror"></a>
#### `CardinalityError`

```cpp
template <> inline constexpr bool is_validation_reason<CardinalityError> = true;
```

<a id="libtmux-error-hpp-free-symbols-lookupparseerror"></a>
#### `LookupParseError`

```cpp
template <> inline constexpr bool is_validation_reason<LookupParseError> = true;
```

<a id="libtmux-error-hpp-free-symbols-versionerror"></a>
#### `VersionError`

```cpp
template <> inline constexpr bool is_validation_reason<VersionError> = true;
```

<a id="libtmux-error-hpp-free-symbols-keyerror"></a>
#### `KeyError`

```cpp
template <> inline constexpr bool is_validation_reason<KeyError> = true;
```

<a id="libtmux-error-hpp-free-symbols-as-command-failure-2"></a>
#### `as_command_failure`

```cpp
template <typename Reason> requires is_validation_reason<Reason> [[nodiscard]] CommandFailure as_command_failure(Reason reason);
```
Why a pure argument builder refused, as a command failure. Nothing was dispatched, so the delivery is `not_started` and there is no exit status.

<a id="libtmux-command-hpp"></a>
## `libtmux/command.hpp`

Why a tmux command produced no answer.  `refused` means tmux ran and said no; `missing` means tmux ran, said yes, and the object asked about was not there; `truncated` means it answered at greater length than the caller allowed for. `unsupported` is a backend feature gap; `validation` is a bad request, so callers handle them differently.

**Symbols:**

- [`FailureKind`](#libtmux-command-hpp-failurekind)
  - [`FailureKind::validation`](#libtmux-command-hpp-failurekind-validation)
  - [`FailureKind::spawn`](#libtmux-command-hpp-failurekind-spawn)
  - [`FailureKind::pre_exec`](#libtmux-command-hpp-failurekind-pre-exec)
  - [`FailureKind::pipe`](#libtmux-command-hpp-failurekind-pipe)
  - [`FailureKind::timeout`](#libtmux-command-hpp-failurekind-timeout)
  - [`FailureKind::refused`](#libtmux-command-hpp-failurekind-refused)
  - [`FailureKind::missing`](#libtmux-command-hpp-failurekind-missing)
  - [`FailureKind::truncated`](#libtmux-command-hpp-failurekind-truncated)
  - [`FailureKind::unsupported`](#libtmux-command-hpp-failurekind-unsupported)
  - [`FailureKind::overloaded`](#libtmux-command-hpp-failurekind-overloaded)
  - [`FailureKind::cancelled`](#libtmux-command-hpp-failurekind-cancelled)
- [`CommandFailure`](#libtmux-command-hpp-commandfailure)
  - [`CommandFailure::kind`](#libtmux-command-hpp-commandfailure-kind)
  - [`CommandFailure::delivery`](#libtmux-command-hpp-commandfailure-delivery)
  - [`CommandFailure::exit_code`](#libtmux-command-hpp-commandfailure-exit-code)
  - [`CommandFailure::diagnostic`](#libtmux-command-hpp-commandfailure-diagnostic)
- [`ArgumentSensitivity`](#libtmux-command-hpp-argumentsensitivity)
  - [`ArgumentSensitivity::public_value`](#libtmux-command-hpp-argumentsensitivity-public-value)
  - [`ArgumentSensitivity::secret`](#libtmux-command-hpp-argumentsensitivity-secret)
- [`CommandArgument`](#libtmux-command-hpp-commandargument)
  - [`CommandArgument::CommandArgument`](#libtmux-command-hpp-commandargument-commandargument)
  - [`CommandArgument::CommandArgument`](#libtmux-command-hpp-commandargument-commandargument-2)
  - [`CommandArgument::CommandArgument`](#libtmux-command-hpp-commandargument-commandargument-3)
  - [`CommandArgument::sensitive`](#libtmux-command-hpp-commandargument-sensitive)
  - [`CommandArgument::sensitive_range`](#libtmux-command-hpp-commandargument-sensitive-range)
  - [`CommandArgument::value`](#libtmux-command-hpp-commandargument-value)
  - [`CommandArgument::sensitivity`](#libtmux-command-hpp-commandargument-sensitivity)
  - [`CommandArgument::sensitive_parts`](#libtmux-command-hpp-commandargument-sensitive-parts)
  - [`CommandArgument::is_separator`](#libtmux-command-hpp-commandargument-is-separator)
- [`CommandRequest`](#libtmux-command-hpp-commandrequest)
  - [`CommandRequest::CommandRequest`](#libtmux-command-hpp-commandrequest-commandrequest)
  - [`CommandRequest::CommandRequest`](#libtmux-command-hpp-commandrequest-commandrequest-2)
  - [`CommandRequest::CommandRequest`](#libtmux-command-hpp-commandrequest-commandrequest-3)
  - [`CommandRequest::empty`](#libtmux-command-hpp-commandrequest-empty)
  - [`CommandRequest::size`](#libtmux-command-hpp-commandrequest-size)
  - [`CommandRequest::reserve`](#libtmux-command-hpp-commandrequest-reserve)
  - [`CommandRequest::emplace_back`](#libtmux-command-hpp-commandrequest-emplace-back)
  - [`CommandRequest::emplace_back`](#libtmux-command-hpp-commandrequest-emplace-back-2)
  - [`CommandRequest::emplace_back`](#libtmux-command-hpp-commandrequest-emplace-back-3)
  - [`CommandRequest::push_back`](#libtmux-command-hpp-commandrequest-push-back)
  - [`CommandRequest::arguments`](#libtmux-command-hpp-commandrequest-arguments)
  - [`CommandRequest::argv`](#libtmux-command-hpp-commandrequest-argv)
- [`CommandReport`](#libtmux-command-hpp-commandreport)
  - [`CommandReport::command`](#libtmux-command-hpp-commandreport-command)
  - [`CommandReport::argv`](#libtmux-command-hpp-commandreport-argv)
  - [`CommandReport::failure`](#libtmux-command-hpp-commandreport-failure)
  - [`CommandReport::elapsed`](#libtmux-command-hpp-commandreport-elapsed)
- [`CommandObserver`](#libtmux-command-hpp-commandobserver)
  - [`CommandObserver::CommandObserver`](#libtmux-command-hpp-commandobserver-commandobserver)
  - [`CommandObserver::CommandObserver`](#libtmux-command-hpp-commandobserver-commandobserver-2)
  - [`CommandObserver::CommandObserver`](#libtmux-command-hpp-commandobserver-commandobserver-3)
  - [`CommandObserver::operator=`](#libtmux-command-hpp-commandobserver-operator)
  - [`CommandObserver::CommandObserver`](#libtmux-command-hpp-commandobserver-commandobserver-4)
  - [`CommandObserver::operator=`](#libtmux-command-hpp-commandobserver-operator-2)
  - [`CommandObserver::~CommandObserver`](#libtmux-command-hpp-commandobserver-commandobserver-5)
  - [`CommandObserver::CommandObserver`](#libtmux-command-hpp-commandobserver-commandobserver-6)
  - [`CommandObserver::operatorbool`](#libtmux-command-hpp-commandobserver-operatorbool)
  - [`CommandObserver::operator()`](#libtmux-command-hpp-commandobserver-operator-3)
- [`ExecutionPolicy`](#libtmux-command-hpp-executionpolicy)
  - [`ExecutionPolicy::timeout`](#libtmux-command-hpp-executionpolicy-timeout)
  - [`ExecutionPolicy::output_limit`](#libtmux-command-hpp-executionpolicy-output-limit)
  - [`ExecutionPolicy::tmux_binary`](#libtmux-command-hpp-executionpolicy-tmux-binary)
- [`CommandExecutor`](#libtmux-command-hpp-commandexecutor)
  - [`CommandExecutor::CommandExecutor`](#libtmux-command-hpp-commandexecutor-commandexecutor)
  - [`CommandExecutor::CommandExecutor`](#libtmux-command-hpp-commandexecutor-commandexecutor-2)
  - [`CommandExecutor::operator=`](#libtmux-command-hpp-commandexecutor-operator)
  - [`CommandExecutor::CommandExecutor`](#libtmux-command-hpp-commandexecutor-commandexecutor-3)
  - [`CommandExecutor::operator=`](#libtmux-command-hpp-commandexecutor-operator-2)
  - [`CommandExecutor::~CommandExecutor`](#libtmux-command-hpp-commandexecutor-commandexecutor-4)
  - [`CommandExecutor::run`](#libtmux-command-hpp-commandexecutor-run)
- [`Free symbols`](#libtmux-command-hpp-free-symbols)
  - [`to_string`](#libtmux-command-hpp-free-symbols-to-string)
  - [`to_string`](#libtmux-command-hpp-free-symbols-to-string-2)

<a id="libtmux-command-hpp-failurekind"></a>
### `FailureKind`

Why a command did not produce an answer, in the order a caller would diagnose them: bad before it left, then how it left, then what came back.

```cpp
enum class FailureKind : std::uint8_t;
```

<a id="libtmux-command-hpp-failurekind-validation"></a>
#### `FailureKind::validation` — `validation,`

<a id="libtmux-command-hpp-failurekind-spawn"></a>
#### `FailureKind::spawn` — `spawn,`

<a id="libtmux-command-hpp-failurekind-pre-exec"></a>
#### `FailureKind::pre_exec` — `pre_exec,`

<a id="libtmux-command-hpp-failurekind-pipe"></a>
#### `FailureKind::pipe` — `pipe,`

<a id="libtmux-command-hpp-failurekind-timeout"></a>
#### `FailureKind::timeout` — `timeout,`

<a id="libtmux-command-hpp-failurekind-refused"></a>
#### `FailureKind::refused` — `refused,`

<a id="libtmux-command-hpp-failurekind-missing"></a>
#### `FailureKind::missing` — `missing,`

<a id="libtmux-command-hpp-failurekind-truncated"></a>
#### `FailureKind::truncated` — `truncated,`

tmux ran and answered, and the answer did not fit. Reported rather than returned, because a truncated answer is indistinguishable from a complete one: the last line is simply cut, mid-word.

<a id="libtmux-command-hpp-failurekind-unsupported"></a>
#### `FailureKind::unsupported` — `unsupported,`

The backend cannot provide this operation without weakening its contract; nothing was dispatched.

<a id="libtmux-command-hpp-failurekind-overloaded"></a>
#### `FailureKind::overloaded` — `overloaded,`

More work is in flight than the engine accepts. Nothing was dispatched, so this is the one refusal a caller may simply try again later — appended rather than grouped, because the values before it are an installed ABI.

<a id="libtmux-command-hpp-failurekind-cancelled"></a>
#### `FailureKind::cancelled` — `cancelled,`

The caller withdrew the call. Whether tmux acted is a separate question, and `delivery` is what answers it: a cancellation accepted before dispatch is not_started, and one accepted after the command was written is not.

<a id="libtmux-command-hpp-commandfailure"></a>
### `CommandFailure`

A command that did not produce an answer, and how far it got.  `delivery` is the part that decides whether retrying is safe; `kind` and `diagnostic` say what to fix.

```cpp
struct CommandFailure;
```

<a id="libtmux-command-hpp-commandfailure-kind"></a>
#### `CommandFailure::kind`

```cpp
FailureKind kind{FailureKind::refused};
```

<a id="libtmux-command-hpp-commandfailure-delivery"></a>
#### `CommandFailure::delivery`

```cpp
DeliveryStatus delivery{DeliveryStatus::not_started};
```
How far the command is known to have progressed. Only `not_started` is safe to retry blindly.

<a id="libtmux-command-hpp-commandfailure-exit-code"></a>
#### `CommandFailure::exit_code`

```cpp
int exit_code{};
```

<a id="libtmux-command-hpp-commandfailure-diagnostic"></a>
#### `CommandFailure::diagnostic`

```cpp
std::string diagnostic;
```

<a id="libtmux-command-hpp-argumentsensitivity"></a>
### `ArgumentSensitivity`

Whether an argument has bytes marked for redaction in reports and diagnostics.

```cpp
enum class ArgumentSensitivity : std::uint8_t;
```

<a id="libtmux-command-hpp-argumentsensitivity-public-value"></a>
#### `ArgumentSensitivity::public_value` — `public_value,`

<a id="libtmux-command-hpp-argumentsensitivity-secret"></a>
#### `ArgumentSensitivity::secret` — `secret,`

<a id="libtmux-command-hpp-commandargument"></a>
### `CommandArgument`

One command argument and the byte sequences marked for redaction.  Implicitly constructible from the string types. Marking a value affects reporting. Execution uses the original argument, which can appear in process arguments, tmux state, and command output.

```cpp
class CommandArgument;
```

<a id="libtmux-command-hpp-commandargument-commandargument"></a>
#### `CommandArgument::CommandArgument`

```cpp
CommandArgument(const char* value);
```

<a id="libtmux-command-hpp-commandargument-commandargument-2"></a>
#### `CommandArgument::CommandArgument`

```cpp
CommandArgument(std::string value);
```

<a id="libtmux-command-hpp-commandargument-commandargument-3"></a>
#### `CommandArgument::CommandArgument`

```cpp
CommandArgument(std::string_view value);
```

<a id="libtmux-command-hpp-commandargument-sensitive"></a>
#### `CommandArgument::sensitive`

```cpp
[[nodiscard]] static CommandArgument sensitive(std::string value);
```

<a id="libtmux-command-hpp-commandargument-sensitive-range"></a>
#### `CommandArgument::sensitive_range`

```cpp
[[nodiscard]] static CommandArgument sensitive_range(std::string value, std::size_t offset, std::size_t size);
```
Mark a byte range for redaction. An invalid range marks the whole argument.

<a id="libtmux-command-hpp-commandargument-value"></a>
#### `CommandArgument::value`

```cpp
[[nodiscard]] const std::string& value() const noexcept;
```

<a id="libtmux-command-hpp-commandargument-sensitivity"></a>
#### `CommandArgument::sensitivity`

```cpp
[[nodiscard]] ArgumentSensitivity sensitivity() const noexcept;
```

<a id="libtmux-command-hpp-commandargument-sensitive-parts"></a>
#### `CommandArgument::sensitive_parts`

```cpp
[[nodiscard]] const std::vector<std::string>& sensitive_parts() const noexcept;
```

<a id="libtmux-command-hpp-commandargument-is-separator"></a>
#### `CommandArgument::is_separator`

```cpp
[[nodiscard]] bool is_separator() const noexcept;
```
Whether this is the `;` a `CommandBatch` puts between its commands. Every other argument, including one that is exactly `;` or ends in one, is data.

<a id="libtmux-command-hpp-commandrequest"></a>
### `CommandRequest`

One tmux command as argv, with no shell between it and tmux.  Arguments are passed as separate words, so a value holding a space, a quote or a `;` arrives whole and nothing here needs escaping. That includes an argument that is exactly `;`: only the separator a `CommandBatch` adds between its commands is one, and `CommandArgument::is_separator` says which.

```cpp
class CommandRequest;
```

<a id="libtmux-command-hpp-commandrequest-commandrequest"></a>
#### `CommandRequest::CommandRequest`

```cpp
CommandRequest() = default;
```

<a id="libtmux-command-hpp-commandrequest-commandrequest-2"></a>
#### `CommandRequest::CommandRequest`

```cpp
CommandRequest(std::initializer_list<CommandArgument> arguments);
```

<a id="libtmux-command-hpp-commandrequest-commandrequest-3"></a>
#### `CommandRequest::CommandRequest`

```cpp
CommandRequest(std::vector<std::string> arguments);
```

<a id="libtmux-command-hpp-commandrequest-empty"></a>
#### `CommandRequest::empty`

```cpp
[[nodiscard]] bool empty() const noexcept;
```

<a id="libtmux-command-hpp-commandrequest-size"></a>
#### `CommandRequest::size`

```cpp
[[nodiscard]] std::size_t size() const noexcept;
```

<a id="libtmux-command-hpp-commandrequest-reserve"></a>
#### `CommandRequest::reserve`

```cpp
void reserve(std::size_t size);
```

<a id="libtmux-command-hpp-commandrequest-emplace-back"></a>
#### `CommandRequest::emplace_back`

```cpp
void emplace_back(const char* value);
```

<a id="libtmux-command-hpp-commandrequest-emplace-back-2"></a>
#### `CommandRequest::emplace_back`

```cpp
void emplace_back(std::string value);
```

<a id="libtmux-command-hpp-commandrequest-emplace-back-3"></a>
#### `CommandRequest::emplace_back`

```cpp
void emplace_back(std::string_view value);
```

<a id="libtmux-command-hpp-commandrequest-push-back"></a>
#### `CommandRequest::push_back`

```cpp
void push_back(CommandArgument argument);
```

<a id="libtmux-command-hpp-commandrequest-arguments"></a>
#### `CommandRequest::arguments`

```cpp
[[nodiscard]] const std::vector<CommandArgument>& arguments() const noexcept;
```

<a id="libtmux-command-hpp-commandrequest-argv"></a>
#### `CommandRequest::argv`

```cpp
[[nodiscard]] std::vector<std::string> argv() const;
```

<a id="libtmux-command-hpp-commandreport"></a>
### `CommandReport`

Told about every command, as it finishes.  The library masks marked argument bytes in the command description and argument list. It also filters exact byte matches from failure diagnostics. Escaped, truncated, or otherwise transformed copies can remain.  Synchronous calls invoke it on their caller's thread. Asynchronous calls invoke it only on the thread calling `CommandRuntime::dispatch_ready`. No internal lock is held; a shared observer must synchronise itself. Every member expires on return; a caller keeping any of it copies it.

```cpp
struct CommandReport;
```

<a id="libtmux-command-hpp-commandreport-command"></a>
#### `CommandReport::command`

```cpp
std::string_view command;
```
A human-readable command description with marked argument bytes masked.

<a id="libtmux-command-hpp-commandreport-argv"></a>
#### `CommandReport::argv`

```cpp
std::span<const std::string> argv;
```
One element per argument, with marked bytes replaced by `[REDACTED]` even when a secret is a substring of `[REDACTED]` (free-form `command` and failure diagnostics suppress the marker on collision instead). Empty when the report has no argv to give.

<a id="libtmux-command-hpp-commandreport-failure"></a>
#### `CommandReport::failure`

```cpp
const CommandFailure* failure;
```
Nothing when the command succeeded.

<a id="libtmux-command-hpp-commandreport-elapsed"></a>
#### `CommandReport::elapsed`

```cpp
std::optional<std::chrono::nanoseconds> elapsed;
```
How long the command took, measured around its dispatch. Absent when nothing was dispatched — a request rejected before it ran took no time, and reporting zero would read as an immeasurably fast command.

<a id="libtmux-command-hpp-commandobserver"></a>
### `CommandObserver`

Copyable observer callback invoked with a `CommandReport` for each command.  An observer should not throw. If it throws during `Server::run_program`, the pane created for the program is removed before the exception propagates, without calling the observer again.  Accepts both copyable and move-only callables. Copyable callables are cloned on copy so observation teardown runs when an observation is discarded, matching `std::function`; move-only callables share storage via `std::shared_ptr` so `Server::over_control()` and `CommandRuntime` can copy the observer handle. Null pointers and empty `std::function` values produce an empty observer.

```cpp
class CommandObserver final;
```

<a id="libtmux-command-hpp-commandobserver-commandobserver"></a>
#### `CommandObserver::CommandObserver`

```cpp
CommandObserver() noexcept = default;
```

<a id="libtmux-command-hpp-commandobserver-commandobserver-2"></a>
#### `CommandObserver::CommandObserver`

```cpp
CommandObserver(std::nullptr_t) noexcept;
```

<a id="libtmux-command-hpp-commandobserver-commandobserver-3"></a>
#### `CommandObserver::CommandObserver`

```cpp
CommandObserver(const CommandObserver& other);
```

<a id="libtmux-command-hpp-commandobserver-operator"></a>
#### `CommandObserver::operator=`

```cpp
CommandObserver& operator=(const CommandObserver& other);
```

<a id="libtmux-command-hpp-commandobserver-commandobserver-4"></a>
#### `CommandObserver::CommandObserver`

```cpp
CommandObserver(CommandObserver&&) noexcept = default;
```

<a id="libtmux-command-hpp-commandobserver-operator-2"></a>
#### `CommandObserver::operator=`

```cpp
CommandObserver& operator=(CommandObserver&&) noexcept = default;
```

<a id="libtmux-command-hpp-commandobserver-commandobserver-5"></a>
#### `CommandObserver::~CommandObserver`

```cpp
~CommandObserver() = default;
```

<a id="libtmux-command-hpp-commandobserver-commandobserver-6"></a>
#### `CommandObserver::CommandObserver`

```cpp
template <typename Callable> requires(!std::same_as<std::remove_cvref_t<Callable>, CommandObserver> && !std::same_as<std::remove_cvref_t<Callable>, std::nullptr_t> && std::is_constructible_v<std::decay_t<Callable>, Callable &&> && std::invocable<std::decay_t<Callable>&, const CommandReport&>) CommandObserver(Callable&& callable);
```

<a id="libtmux-command-hpp-commandobserver-operatorbool"></a>
#### `CommandObserver::operatorbool`

```cpp
[[nodiscard]] explicit operator bool() const noexcept;
```

<a id="libtmux-command-hpp-commandobserver-operator-3"></a>
#### `CommandObserver::operator()`

```cpp
void operator()(const CommandReport& report) const;
```

<a id="libtmux-command-hpp-executionpolicy"></a>
### `ExecutionPolicy`

What a call waits and holds when the caller did not say.  A timeout on the call is still how a caller says "this one in particular": listing sessions does not share a deadline with attaching a client. What was missing was a floor. Typed methods passed no timeout at all, so `window.rename(...)` waited for as long as the process ran if tmux never answered — and "tmux is normally fast" is not a liveness guarantee when a hook blocks, a filesystem stops answering, or a connection breaks without closing the pipe.  Thirty seconds is far past every tmux command that works and far short of forever. `wait_for` opts out, because waiting is the whole request.

```cpp
struct ExecutionPolicy;
```

<a id="libtmux-command-hpp-executionpolicy-timeout"></a>
#### `ExecutionPolicy::timeout`

```cpp
std::optional<std::chrono::milliseconds> timeout{std::chrono::seconds{30}};
```
Absent means wait. That is a thing to mean deliberately.

<a id="libtmux-command-hpp-executionpolicy-output-limit"></a>
#### `ExecutionPolicy::output_limit`

```cpp
std::optional<std::size_t> output_limit{};
```
Absent leaves the transport's own bound, which is one megabyte.

<a id="libtmux-command-hpp-executionpolicy-tmux-binary"></a>
#### `ExecutionPolicy::tmux_binary`

```cpp
std::filesystem::path tmux_binary{"tmux"};
```
Which tmux to run. A bare name is resolved through `PATH`, as tmux's own documentation assumes; a path containing a separator is used as given.  Naming it is how a caller stops `PATH` deciding: a hermetic build, a pinned version under test, or a wrapper that reaches tmux on another machine. It rides the policy rather than the call because a Server's connection is immutable, and because a handle that changed which tmux it meant between two calls would make its own entities disagree.  `Server::control` passes this to the connection it opens, so both transports run the same executable unless the caller overrides it in `ConnectionOptions`.

<a id="libtmux-command-hpp-commandexecutor"></a>
### `CommandExecutor`

A caller-supplied transport.  The executor answers one command; the library supplies session routing, batching, attach preparation, and the `run-shell -C` version probe unless `ExecutorOptions::version` supplies a version.  `run` is const and may be called from any thread, because a `Server` is copyable across threads and shares one executor. An implementation that keeps a connection or a buffer synchronises itself.  Returning the command's standard output is the whole contract: a listing answers its rows, a mutation answers whatever tmux printed, and a failure answers `CommandFailure` rather than throwing. An executor receives the original arguments and is responsible for what it includes in its diagnostics and logs. libtmux filters only exact byte matches of marked portions from returned failure diagnostics.  A batch arrives here too, as one request whose argv carries `;` between the grouped commands — there is no second method to implement, but the separators must reach tmux as they are. A transport that interprets or drops them turns one fail-fast group into something else without saying so.  Only an argument for which `CommandArgument::is_separator` holds is a separator. A data argument that is `;` or ends in one reaches tmux with a backslash before that `;`, or tmux reads it as the end of the command, and a transport that sends `argv()` as it stands loses the character.

```cpp
class CommandExecutor;
```

<a id="libtmux-command-hpp-commandexecutor-commandexecutor"></a>
#### `CommandExecutor::CommandExecutor`

```cpp
CommandExecutor() = default;
```

<a id="libtmux-command-hpp-commandexecutor-commandexecutor-2"></a>
#### `CommandExecutor::CommandExecutor`

```cpp
CommandExecutor(const CommandExecutor&) = delete;
```

<a id="libtmux-command-hpp-commandexecutor-operator"></a>
#### `CommandExecutor::operator=`

```cpp
CommandExecutor& operator=(const CommandExecutor&) = delete;
```

<a id="libtmux-command-hpp-commandexecutor-commandexecutor-3"></a>
#### `CommandExecutor::CommandExecutor`

```cpp
CommandExecutor(CommandExecutor&&) = delete;
```

<a id="libtmux-command-hpp-commandexecutor-operator-2"></a>
#### `CommandExecutor::operator=`

```cpp
CommandExecutor& operator=(CommandExecutor&&) = delete;
```

<a id="libtmux-command-hpp-commandexecutor-commandexecutor-4"></a>
#### `CommandExecutor::~CommandExecutor`

```cpp
virtual ~CommandExecutor() = default;
```

<a id="libtmux-command-hpp-commandexecutor-run"></a>
#### `CommandExecutor::run`

```cpp
[[nodiscard]] virtual expected<std::string, CommandFailure> run(const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout, std::optional<std::size_t> output_limit) const = 0;
```
Absent timeout means the caller named none; absent limit means the same. An implementation that cannot bound itself should refuse rather than wait forever, the way every transport here already does.

<a id="libtmux-command-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-command-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(FailureKind kind) noexcept;
```

<a id="libtmux-command-hpp-free-symbols-to-string-2"></a>
#### `to_string`

```cpp
[[nodiscard]] inline std::string to_string(const CommandFailure& failure);
```
One line naming what happened, what tmux said, and — through the delivery status — whether the call is safe to repeat.

<a id="libtmux-options-hpp"></a>
## `libtmux/options.hpp`

Parse `show-options`-shaped output.  tmux prints one option per line as `name value`, and an array option as `name[index] value`. The value may be quoted when it contains spaces, and an option with an empty value prints its name alone. Keeping all three shapes in one parser means callers never hand-split option output again.

**Symbols:**

- [`EnvironmentEntry`](#libtmux-options-hpp-environmententry)
  - [`EnvironmentEntry::name`](#libtmux-options-hpp-environmententry-name)
  - [`EnvironmentEntry::value`](#libtmux-options-hpp-environmententry-value)
- [`OptionEntry`](#libtmux-options-hpp-optionentry)
  - [`OptionEntry::name`](#libtmux-options-hpp-optionentry-name)
  - [`OptionEntry::index`](#libtmux-options-hpp-optionentry-index)
  - [`OptionEntry::value`](#libtmux-options-hpp-optionentry-value)
  - [`OptionEntry::inherited`](#libtmux-options-hpp-optionentry-inherited)
- [`Free symbols`](#libtmux-options-hpp-free-symbols)
  - [`parse_option`](#libtmux-options-hpp-free-symbols-parse-option)
  - [`parse_options`](#libtmux-options-hpp-free-symbols-parse-options)

<a id="libtmux-options-hpp-environmententry"></a>
### `EnvironmentEntry`

One name in the environment tmux gives processes it starts.  The value is optional because tmux distinguishes two things a listing shows side by side: a name bound to a value, printed `NAME=value`, and a name marked so that a child does *not* inherit it, printed `-NAME`. The second is an instruction rather than an empty value, and flattening it to `""` would tell a caller the child sees an empty string when it sees nothing at all.

```cpp
struct EnvironmentEntry;
```

<a id="libtmux-options-hpp-environmententry-name"></a>
#### `EnvironmentEntry::name`

```cpp
std::string name;
```

<a id="libtmux-options-hpp-environmententry-value"></a>
#### `EnvironmentEntry::value`

```cpp
std::optional<std::string> value;
```

<a id="libtmux-options-hpp-optionentry"></a>
### `OptionEntry`

One option as tmux reports it: its name, its value, and the array index it sits at when it is an array option.

```cpp
struct OptionEntry;
```

<a id="libtmux-options-hpp-optionentry-name"></a>
#### `OptionEntry::name`

```cpp
std::string name;
```

<a id="libtmux-options-hpp-optionentry-index"></a>
#### `OptionEntry::index`

```cpp
std::optional<std::size_t> index;
```
Present only for array options, which tmux indexes sparsely: absent indexes are genuinely unset rather than empty.

<a id="libtmux-options-hpp-optionentry-value"></a>
#### `OptionEntry::value`

```cpp
std::string value;
```

<a id="libtmux-options-hpp-optionentry-inherited"></a>
#### `OptionEntry::inherited`

```cpp
bool inherited{};
```
True when the value comes from a wider scope rather than being set here. `show-options -A` marks these with a trailing asterisk on the name.  tmux accepts a user option whose name itself ends in an asterisk, and prints `@star* value` for one set here — which is the same shape as `status-position* bottom` for an inherited option. In a listing the two cannot be told apart, and the marker reading wins. Asking for one option by name is exact, because the name asked for settles it.

<a id="libtmux-options-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-options-hpp-free-symbols-parse-option"></a>
#### `parse_option`

```cpp
[[nodiscard]] inline std::optional<OptionEntry> parse_option(std::string_view line);
```
Parse one line. Returns nullopt for a blank line so callers can feed raw output straight in.

<a id="libtmux-options-hpp-free-symbols-parse-options"></a>
#### `parse_options`

```cpp
[[nodiscard]] inline std::vector<OptionEntry> parse_options(std::string_view output);
```

<a id="libtmux-control-hpp"></a>
## `libtmux/control.hpp`

Decode tmux's control protocol.  A control-mode stream interleaves command reply blocks with asynchronous notifications. This parser turns bytes into those events and nothing else: no threads, no process, no executor. Feeding it is the caller's job, which is what lets the same decoder serve a synchronous read loop today and an async executor later without either appearing in this header.  Framing preserves bytes. A line inside a block that looks like a notification stays block body, because control-mode framing does not make it independently attributable, and block bodies are never converted to UTF-8.

**Symbols:**

- [`ProtocolError`](#libtmux-control-hpp-protocolerror)
  - [`ProtocolError::message`](#libtmux-control-hpp-protocolerror-message)
  - [`ProtocolError::delivery`](#libtmux-control-hpp-protocolerror-delivery)
- [`ControlTerminal`](#libtmux-control-hpp-controlterminal)
  - [`ControlTerminal::end`](#libtmux-control-hpp-controlterminal-end)
  - [`ControlTerminal::error`](#libtmux-control-hpp-controlterminal-error)
- [`ControlBlock`](#libtmux-control-hpp-controlblock)
  - [`ControlBlock::sequence`](#libtmux-control-hpp-controlblock-sequence)
  - [`ControlBlock::command_number`](#libtmux-control-hpp-controlblock-command-number)
  - [`ControlBlock::terminal`](#libtmux-control-hpp-controlblock-terminal)
  - [`ControlBlock::begin_metadata`](#libtmux-control-hpp-controlblock-begin-metadata)
  - [`ControlBlock::terminal_metadata`](#libtmux-control-hpp-controlblock-terminal-metadata)
  - [`ControlBlock::body`](#libtmux-control-hpp-controlblock-body)
  - [`ControlBlock::body_truncated`](#libtmux-control-hpp-controlblock-body-truncated)
  - [`ControlBlock::body_bytes`](#libtmux-control-hpp-controlblock-body-bytes)
- [`Parser`](#libtmux-control-hpp-parser)
  - [`Parser::Parser`](#libtmux-control-hpp-parser-parser)
  - [`Parser::Parser`](#libtmux-control-hpp-parser-parser-2)
  - [`Parser::feed`](#libtmux-control-hpp-parser-feed)
  - [`Parser::finish`](#libtmux-control-hpp-parser-finish)
- [`ControlCommand`](#libtmux-control-hpp-controlcommand)
  - [`ControlCommand::argv`](#libtmux-control-hpp-controlcommand-argv)
- [`ControlRequest`](#libtmux-control-hpp-controlrequest)
  - [`ControlRequest::group`](#libtmux-control-hpp-controlrequest-group)
- [`ControlRequestResult`](#libtmux-control-hpp-controlrequestresult)
  - [`ControlRequestResult::blocks`](#libtmux-control-hpp-controlrequestresult-blocks)
  - [`ControlRequestResult::connection_error`](#libtmux-control-hpp-controlrequestresult-connection-error)
- [`ConnectionOptions`](#libtmux-control-hpp-connectionoptions)
  - [`ConnectionOptions::tmux_binary`](#libtmux-control-hpp-connectionoptions-tmux-binary)
  - [`ConnectionOptions::socket_path`](#libtmux-control-hpp-connectionoptions-socket-path)
  - [`ConnectionOptions::session_name`](#libtmux-control-hpp-connectionoptions-session-name)
  - [`ConnectionOptions::startup_timeout`](#libtmux-control-hpp-connectionoptions-startup-timeout)
  - [`ConnectionOptions::shutdown_timeout`](#libtmux-control-hpp-connectionoptions-shutdown-timeout)
  - [`ConnectionOptions::retained_reply_bytes`](#libtmux-control-hpp-connectionoptions-retained-reply-bytes)
  - [`ConnectionOptions::line_bytes`](#libtmux-control-hpp-connectionoptions-line-bytes)
  - [`ConnectionOptions::pane_output`](#libtmux-control-hpp-connectionoptions-pane-output)
  - [`ConnectionOptions::pause_after`](#libtmux-control-hpp-connectionoptions-pause-after)
- [`NotificationRange`](#libtmux-control-hpp-notificationrange)
  - [`NotificationRange::NotificationRange`](#libtmux-control-hpp-notificationrange-notificationrange)
  - [`NotificationRange::begin`](#libtmux-control-hpp-notificationrange-begin)
  - [`NotificationRange::end`](#libtmux-control-hpp-notificationrange-end)
- [`NotificationRange::iterator`](#libtmux-control-hpp-notificationrange-iterator)
  - [`NotificationRange::iterator::difference_type`](#libtmux-control-hpp-notificationrange-iterator-difference-type)
  - [`NotificationRange::iterator::value_type`](#libtmux-control-hpp-notificationrange-iterator-value-type)
  - [`NotificationRange::iterator::iterator_concept`](#libtmux-control-hpp-notificationrange-iterator-iterator-concept)
  - [`NotificationRange::iterator::iterator`](#libtmux-control-hpp-notificationrange-iterator-iterator)
  - [`NotificationRange::iterator::iterator`](#libtmux-control-hpp-notificationrange-iterator-iterator-2)
  - [`NotificationRange::iterator::operator*`](#libtmux-control-hpp-notificationrange-iterator-operator)
  - [`NotificationRange::iterator::operator++`](#libtmux-control-hpp-notificationrange-iterator-operator-2)
  - [`NotificationRange::iterator::operator++`](#libtmux-control-hpp-notificationrange-iterator-operator-3)
  - [`NotificationRange::iterator::operator==`](#libtmux-control-hpp-notificationrange-iterator-operator-4)
- [`Connection`](#libtmux-control-hpp-connection)
  - [`Connection::connect`](#libtmux-control-hpp-connection-connect)
  - [`Connection::~Connection`](#libtmux-control-hpp-connection-connection)
  - [`Connection::Connection`](#libtmux-control-hpp-connection-connection-2)
  - [`Connection::operator=`](#libtmux-control-hpp-connection-operator)
  - [`Connection::Connection`](#libtmux-control-hpp-connection-connection-3)
  - [`Connection::operator=`](#libtmux-control-hpp-connection-operator-2)
  - [`Connection::execute`](#libtmux-control-hpp-connection-execute)
  - [`Connection::take_notifications`](#libtmux-control-hpp-connection-take-notifications)
  - [`Connection::watch_notifications`](#libtmux-control-hpp-connection-watch-notifications)
  - [`Connection::wait_for_notifications`](#libtmux-control-hpp-connection-wait-for-notifications)
  - [`Connection::notification_fd`](#libtmux-control-hpp-connection-notification-fd)
  - [`Connection::set_pane_output`](#libtmux-control-hpp-connection-set-pane-output)
  - [`Connection::mute_pane_output`](#libtmux-control-hpp-connection-mute-pane-output)
  - [`Connection::resume_pane_output`](#libtmux-control-hpp-connection-resume-pane-output)
  - [`Connection::events`](#libtmux-control-hpp-connection-events)
  - [`Connection::dropped_notifications`](#libtmux-control-hpp-connection-dropped-notifications)
  - [`Connection::native_child_pid`](#libtmux-control-hpp-connection-native-child-pid)
  - [`Connection::shutdown`](#libtmux-control-hpp-connection-shutdown)
- [`Free symbols`](#libtmux-control-hpp-free-symbols)
  - [`kDefaultRetainedReplyBytes`](#libtmux-control-hpp-free-symbols-kdefaultretainedreplybytes)
  - [`kDefaultLineBytes`](#libtmux-control-hpp-free-symbols-kdefaultlinebytes)
  - [`Event`](#libtmux-control-hpp-free-symbols-event)

<a id="libtmux-control-hpp-protocolerror"></a>
### `ProtocolError`

Why a control operation stopped. The stream is terminal after a protocol failure: a caller cannot resynchronise it, only start a new one. `delivery` says whether the affected request was untouched, fully written, answered, or left indeterminate.

```cpp
struct ProtocolError;
```

<a id="libtmux-control-hpp-protocolerror-message"></a>
#### `ProtocolError::message`

```cpp
std::string message;
```

<a id="libtmux-control-hpp-protocolerror-delivery"></a>
#### `ProtocolError::delivery`

```cpp
DeliveryStatus delivery{DeliveryStatus::indeterminate};
```

<a id="libtmux-control-hpp-controlterminal"></a>
### `ControlTerminal`

How tmux closed a reply block: normally, or reporting a failure.

```cpp
enum class ControlTerminal : std::uint8_t;
```

<a id="libtmux-control-hpp-controlterminal-end"></a>
#### `ControlTerminal::end` — `end,`

<a id="libtmux-control-hpp-controlterminal-error"></a>
#### `ControlTerminal::error` — `error,`

<a id="libtmux-control-hpp-controlblock"></a>
### `ControlBlock`

One reply block, framed between tmux's `%begin` and its terminator.  Framing is all this is: whether the command succeeded is `terminal`, and what it said is `body`. A body that hit the decoder's retention bound is still framed and still attributable — see `body_truncated`.

```cpp
struct ControlBlock;
```

<a id="libtmux-control-hpp-controlblock-sequence"></a>
#### `ControlBlock::sequence`

```cpp
std::uint64_t sequence;
```

<a id="libtmux-control-hpp-controlblock-command-number"></a>
#### `ControlBlock::command_number`

```cpp
std::uint64_t command_number;
```

<a id="libtmux-control-hpp-controlblock-terminal"></a>
#### `ControlBlock::terminal`

```cpp
ControlTerminal terminal;
```

<a id="libtmux-control-hpp-controlblock-begin-metadata"></a>
#### `ControlBlock::begin_metadata`

```cpp
std::vector<std::byte> begin_metadata;
```

<a id="libtmux-control-hpp-controlblock-terminal-metadata"></a>
#### `ControlBlock::terminal_metadata`

```cpp
std::vector<std::byte> terminal_metadata;
```

<a id="libtmux-control-hpp-controlblock-body"></a>
#### `ControlBlock::body`

```cpp
std::vector<std::byte> body;
```

<a id="libtmux-control-hpp-controlblock-body-truncated"></a>
#### `ControlBlock::body_truncated`

```cpp
bool body_truncated{false};
```
`body` holds the first `retained_reply_bytes` and stopped; `body_bytes` is how many there were. Set rather than reported as an error because framing is the parser's job and judging the answer is the caller's: the rest of the reply is still drained, so the next command's reply is still attributable.

<a id="libtmux-control-hpp-controlblock-body-bytes"></a>
#### `ControlBlock::body_bytes`

```cpp
std::size_t body_bytes{0};
```

<a id="libtmux-control-hpp-parser"></a>
### `Parser`

The control-mode wire format, decoded into whole events.  Owns the partial state between reads, so a caller feeds whatever bytes arrived and gets back only complete events. It bounds what it retains because a connection, unlike a subprocess, never gives its memory back.

```cpp
class Parser final;
```

<a id="libtmux-control-hpp-parser-parser"></a>
#### `Parser::Parser`

```cpp
Parser() = default;
```

<a id="libtmux-control-hpp-parser-parser-2"></a>
#### `Parser::Parser`

```cpp
Parser(std::size_t retained_reply_bytes, std::size_t line_bytes) noexcept;
```
Zero means unbounded, which only a test that owns both ends should ask for.

<a id="libtmux-control-hpp-parser-feed"></a>
#### `Parser::feed`

```cpp
[[nodiscard]] expected<std::vector<Event>, ProtocolError> feed(std::span<const std::byte> bytes);
```

<a id="libtmux-control-hpp-parser-finish"></a>
#### `Parser::finish`

```cpp
[[nodiscard]] expected<void, ProtocolError> finish();
```

<a id="libtmux-control-hpp-controlcommand"></a>
### `ControlCommand`

One command as argv, before it is joined into a control-mode line.

```cpp
struct ControlCommand;
```

<a id="libtmux-control-hpp-controlcommand-argv"></a>
#### `ControlCommand::argv`

```cpp
std::vector<std::string> argv;
```

<a id="libtmux-control-hpp-controlrequest"></a>
### `ControlRequest`

The commands sent as one group, which tmux runs until one fails.

```cpp
struct ControlRequest;
```

<a id="libtmux-control-hpp-controlrequest-group"></a>
#### `ControlRequest::group`

```cpp
std::vector<ControlCommand> group;
```

<a id="libtmux-control-hpp-controlrequestresult"></a>
### `ControlRequestResult`

What one request produced: its reply blocks, and the connection error that ended the exchange if one did.  A connection error is separate from a failed block because they need different handling: a failed command leaves the connection usable.

```cpp
struct ControlRequestResult;
```

<a id="libtmux-control-hpp-controlrequestresult-blocks"></a>
#### `ControlRequestResult::blocks`

```cpp
std::vector<ControlBlock> blocks;
```
Every synchronous reply block tmux emitted for this request, in wire order. tmux does not put a request or operation ID on its guards, so a command alias or inserted command may make this differ from `group`.

<a id="libtmux-control-hpp-controlrequestresult-connection-error"></a>
#### `ControlRequestResult::connection_error`

```cpp
std::optional<ProtocolError> connection_error;
```

<a id="libtmux-control-hpp-connectionoptions"></a>
### `ConnectionOptions`

How to start a control-mode connection, and what it is allowed to buffer.  Two of these cannot be changed later because tmux cannot: whether pane output is delivered at all is fixed when the connection starts, and the decoder's bounds belong to the decoder rather than to whatever reads it.

```cpp
struct ConnectionOptions;
```

<a id="libtmux-control-hpp-connectionoptions-tmux-binary"></a>
#### `ConnectionOptions::tmux_binary`

```cpp
std::optional<std::filesystem::path> tmux_binary{};
```
Which tmux to run. Absent means `tmux` from `PATH` — or, through `Server::control`, the tmux that Server's policy names. Absent rather than defaulting to `tmux`, so that a caller who writes `tmux` here gets it, instead of being indistinguishable from one who wrote nothing.

<a id="libtmux-control-hpp-connectionoptions-socket-path"></a>
#### `ConnectionOptions::socket_path`

```cpp
std::filesystem::path socket_path{};
```

<a id="libtmux-control-hpp-connectionoptions-session-name"></a>
#### `ConnectionOptions::session_name`

```cpp
std::string session_name{};
```

<a id="libtmux-control-hpp-connectionoptions-startup-timeout"></a>
#### `ConnectionOptions::startup_timeout`

```cpp
std::chrono::milliseconds startup_timeout{2000};
```

<a id="libtmux-control-hpp-connectionoptions-shutdown-timeout"></a>
#### `ConnectionOptions::shutdown_timeout`

```cpp
std::chrono::milliseconds shutdown_timeout{2000};
```

<a id="libtmux-control-hpp-connectionoptions-retained-reply-bytes"></a>
#### `ConnectionOptions::retained_reply_bytes`

```cpp
std::size_t retained_reply_bytes{kDefaultRetainedReplyBytes};
```
Passed to the decoder. Raise the first to hold a bigger capture; the second bounds a line that never ends. A connection accepts zero (unbounded) or at least 128 bytes, which leaves room for its private request boundary.

<a id="libtmux-control-hpp-connectionoptions-line-bytes"></a>
#### `ConnectionOptions::line_bytes`

```cpp
std::size_t line_bytes{kDefaultLineBytes};
```

<a id="libtmux-control-hpp-connectionoptions-pane-output"></a>
#### `ConnectionOptions::pane_output`

```cpp
bool pane_output{false};
```
Deliver `%output` for every pane, as notifications.  Off, so tmux is not asked to buffer pane output for a caller who never reads it. It is fixed at connect time because tmux fixes it: a connection started without output cannot be made to listen later, so this cannot be a subscription. See `docs/design/pane-output-streaming.md`.

<a id="libtmux-control-hpp-connectionoptions-pause-after"></a>
#### `ConnectionOptions::pause_after`

```cpp
std::optional<std::chrono::seconds> pause_after{};
```
Discard a pane's queued output once it is this far behind, and say so with `%pause`.  A data-loss policy rather than backpressure, and unset is a policy too: tmux then buffers until a queued block is five minutes old and closes the connection with `too far behind`. Set this and a slow reader survives having lost output; leave it and a slow enough reader loses the connection. Only meaningful with `pane_output`.  `%pause` is the sole report that anything was dropped, and it names the pane. A caller that sets this and ignores notifications has chosen to lose output silently.

<a id="libtmux-control-hpp-notificationrange"></a>
### `NotificationRange`

Everything tmux says, until the deadline, as one loop.  Draining by hand is two nested loops and a break: ask for a batch, stop if it is empty, walk it, ask again. That shape was written six times across this repository's own tests and examples before this existed, which is the argument for it.  An input range, single pass. A `ParsedNotification` views the notification it was read from, and this owns that notification only until the iterator advances — so copy what you need out of one before asking for the next.

```cpp
class NotificationRange final;
```

<a id="libtmux-control-hpp-notificationrange-notificationrange"></a>
#### `NotificationRange::NotificationRange`

```cpp
NotificationRange(Connection& connection, std::chrono::steady_clock::time_point deadline) noexcept;
```

<a id="libtmux-control-hpp-notificationrange-begin"></a>
#### `NotificationRange::begin`

```cpp
[[nodiscard]] iterator begin();
```

<a id="libtmux-control-hpp-notificationrange-end"></a>
#### `NotificationRange::end`

```cpp
[[nodiscard]] std::default_sentinel_t end() const noexcept;
```

<a id="libtmux-control-hpp-notificationrange-iterator"></a>
### `NotificationRange::iterator`

Single-pass, and the value it yields is borrowed: advancing invalidates the notification the previous dereference viewed.

```cpp
class iterator final;
```

<a id="libtmux-control-hpp-notificationrange-iterator-difference-type"></a>
#### `NotificationRange::iterator::difference_type`

```cpp
using difference_type = std::ptrdiff_t;
```

<a id="libtmux-control-hpp-notificationrange-iterator-value-type"></a>
#### `NotificationRange::iterator::value_type`

```cpp
using value_type = ParsedNotification;
```

<a id="libtmux-control-hpp-notificationrange-iterator-iterator-concept"></a>
#### `NotificationRange::iterator::iterator_concept`

```cpp
using iterator_concept = std::input_iterator_tag;
```

<a id="libtmux-control-hpp-notificationrange-iterator-iterator"></a>
#### `NotificationRange::iterator::iterator`

```cpp
iterator() = default;
```

<a id="libtmux-control-hpp-notificationrange-iterator-iterator-2"></a>
#### `NotificationRange::iterator::iterator`

```cpp
explicit iterator(NotificationRange* range);
```

<a id="libtmux-control-hpp-notificationrange-iterator-operator"></a>
#### `NotificationRange::iterator::operator*`

```cpp
[[nodiscard]] const ParsedNotification& operator*() const noexcept;
```

<a id="libtmux-control-hpp-notificationrange-iterator-operator-2"></a>
#### `NotificationRange::iterator::operator++`

```cpp
iterator& operator++();
```

<a id="libtmux-control-hpp-notificationrange-iterator-operator-3"></a>
#### `NotificationRange::iterator::operator++`

```cpp
void operator++(int);
```

<a id="libtmux-control-hpp-notificationrange-iterator-operator-4"></a>
#### `NotificationRange::iterator::operator==`

```cpp
[[nodiscard]] bool operator==(std::default_sentinel_t) const noexcept;
```

<a id="libtmux-control-hpp-connection"></a>
### `Connection`

One held-open control client.  Shared freely between threads. `execute`, `take_notifications`, `wait_for_notifications`, `watch_notifications`, `set_pane_output` and the muting pair may all be called at once: writes are serialized, and each reply is matched to its own request through a private boundary, which is what lets concurrent callers tell their blocks apart even though tmux puts no request id on a guard.  Moving from a connection, or destroying one, may not race with any of those — the same rule `CommandRuntime` states for itself.  It remains one FIFO client, so a command that waits on the server also delays whatever another thread asked for next. That is why `Server::run` stays the surface for a command whose final result matters.

```cpp
class Connection final;
```

<a id="libtmux-control-hpp-connection-connect"></a>
#### `Connection::connect`

```cpp
[[nodiscard]] static expected<Connection, ProtocolError> connect(ConnectionOptions options);
```

<a id="libtmux-control-hpp-connection-connection"></a>
#### `Connection::~Connection`

```cpp
~Connection() noexcept;
```

<a id="libtmux-control-hpp-connection-connection-2"></a>
#### `Connection::Connection`

```cpp
Connection(Connection&&) noexcept;
```

<a id="libtmux-control-hpp-connection-operator"></a>
#### `Connection::operator=`

```cpp
Connection& operator=(Connection&&) noexcept;
```

<a id="libtmux-control-hpp-connection-connection-3"></a>
#### `Connection::Connection`

```cpp
Connection(const Connection&) = delete;
```

<a id="libtmux-control-hpp-connection-operator-2"></a>
#### `Connection::operator=`

```cpp
Connection& operator=(const Connection&) = delete;
```

<a id="libtmux-control-hpp-connection-execute"></a>
#### `Connection::execute`

```cpp
[[nodiscard]] ControlRequestResult execute(ControlRequest request, std::chrono::steady_clock::time_point deadline);
```
Completes at this request's private protocol boundary and preserves every guarded block before it. This is wire evidence, not a final command result: tmux may end a block before a waiting job or file operation later reports unguarded output or failure. Use `Server::run` when final success or failure is required.  Each command is held to the checks `Server::run` applies to a literal command, under its alias or any unique prefix, before anything is written. A refusal comes back as a `connection_error` with `DeliveryStatus::not_started` and leaves the connection usable. A command held in a string tmux parses later is not read; see the README.

<a id="libtmux-control-hpp-connection-take-notifications"></a>
#### `Connection::take_notifications`

```cpp
[[nodiscard]] std::vector<Notification> take_notifications();
```
Every outside-block event tmux has written since the last call.  Taking drains: what comes back will not come back again. It says nothing about what happens next, so an empty result does not mean the stream has gone quiet, and a later one is new traffic rather than a repeat. Wait for the next event with `wait_for_notifications` rather than polling for one.

<a id="libtmux-control-hpp-connection-watch-notifications"></a>
#### `Connection::watch_notifications`

```cpp
[[nodiscard]] NotificationWatch watch_notifications();
```
Open an independent cursor at the next outside-block event. Unlike the legacy taking methods above, watches do not steal events from each other.

<a id="libtmux-control-hpp-connection-wait-for-notifications"></a>
#### `Connection::wait_for_notifications`

```cpp
[[nodiscard]] std::vector<Notification> wait_for_notifications(std::chrono::steady_clock::time_point deadline);
```
The same, but waits for something to arrive.  `take_notifications` returns immediately, so a caller reacting to tmux had to call it in a loop and sleep between — which either wakes too often or reacts too late, and picks that trade with no idea how long the next event will take. This blocks until at least one event is available, the connection fails, or the deadline passes, and returns whatever it has.  An empty result means the deadline passed or the stream ended; the two are told apart by asking `execute` or `shutdown`, which report the failure. Events already buffered are returned without waiting at all.

<a id="libtmux-control-hpp-connection-notification-fd"></a>
#### `Connection::notification_fd`

```cpp
[[nodiscard]] int notification_fd() const noexcept;
```
A descriptor that is readable exactly when a take would return something.  For a caller who owns their own event loop. Without it, integrating means a thread blocked in `wait_for_notifications`, a queue of their own, and a self-pipe to wake the loop — which is this descriptor, rebuilt by hand on top of the thread and queue this connection already has.  Do not read from it: readability is the signal and the byte is this connection's to consume. Drain with `take_notifications`, which clears it. A broken stream makes it readable too, so a poller learns of the failure rather than waiting for an answer that cannot come.  Valid until the connection is destroyed or moved from; `-1` if the pipe could not be created.

<a id="libtmux-control-hpp-connection-set-pane-output"></a>
#### `Connection::set_pane_output`

```cpp
[[nodiscard]] expected<void, ProtocolError> set_pane_output(std::string_view pane, bool deliver, std::chrono::steady_clock::time_point deadline);
```
Stop or resume `%output` for one pane, on a connection that asked for it.  The direction is not symmetrical, because tmux is not: a connection that started without `pane_output` cannot be made to listen to anything, and muting is the only per-pane control it offers. So this narrows what a listening connection receives; it cannot widen a silent one.  Resuming clears both mute and pause, starting at tmux's current output offset. What a caller sees for output produced while muted differs by tmux version, and is not this library's choice either way:  - Before tmux 3.7, muting stops delivery to this connection only. What the pane printed while muted is lost — resuming never replays it. - On tmux 3.7+, muting stops tmux from reading the pane's pty at all. The pane freezes for every attached client and tool, not only this connection, and what it printed while muted arrives as a backlog on resume (measured against raw tmux, both directions).

<a id="libtmux-control-hpp-connection-mute-pane-output"></a>
#### `Connection::mute_pane_output`

```cpp
[[nodiscard]] expected<void, ProtocolError> mute_pane_output(std::string_view pane, std::chrono::steady_clock::time_point deadline);
```
Named forms of set_pane_output; the same connection policy applies.  Muting is not this connection's private business on tmux 3.7+: tmux stops reading the pane's pty, so the pane freezes for every attached client and tool until it is resumed. `set_pane_output` has the version-by-version detail; this is the part worth knowing before reaching for the name.

<a id="libtmux-control-hpp-connection-resume-pane-output"></a>
#### `Connection::resume_pane_output`

```cpp
[[nodiscard]] expected<void, ProtocolError> resume_pane_output(std::string_view pane, std::chrono::steady_clock::time_point deadline);
```

<a id="libtmux-control-hpp-connection-events"></a>
#### `Connection::events`

```cpp
[[nodiscard]] NotificationRange events(std::chrono::steady_clock::time_point deadline);
```
Everything tmux says until the deadline, as one loop rather than two.  Borrows this connection, which must outlive it.

<a id="libtmux-control-hpp-connection-dropped-notifications"></a>
#### `Connection::dropped_notifications`

```cpp
[[nodiscard]] std::size_t dropped_notifications() const noexcept;
```
How many outside-block events this Connection's legacy taking cursor missed to keep the shared log bounded. Each watch has its own count.

<a id="libtmux-control-hpp-connection-native-child-pid"></a>
#### `Connection::native_child_pid`

```cpp
[[nodiscard]] std::int64_t native_child_pid() const noexcept;
```

<a id="libtmux-control-hpp-connection-shutdown"></a>
#### `Connection::shutdown`

```cpp
[[nodiscard]] expected<void, ProtocolError> shutdown(std::chrono::steady_clock::time_point deadline);
```

<a id="libtmux-control-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-control-hpp-free-symbols-kdefaultretainedreplybytes"></a>
#### `kDefaultRetainedReplyBytes`

```cpp
inline constexpr std::size_t kDefaultRetainedReplyBytes = 1024U * 1024U;
```
How much of one reply a decoder holds, and how long a single line may grow before the stream is called broken.  A subprocess ends and gives its memory back; a connection does not, so the bound has to be in the decoder rather than in whatever reads it afterwards. The reply bound is the subprocess transport's capture limit, so the same call costs the same memory over either transport. The line bound has no subprocess equivalent: it is the point past which an unterminated line is evidence of a broken stream rather than a large answer.

<a id="libtmux-control-hpp-free-symbols-kdefaultlinebytes"></a>
#### `kDefaultLineBytes`

```cpp
inline constexpr std::size_t kDefaultLineBytes = 1024U * 1024U;
```

<a id="libtmux-control-hpp-free-symbols-event"></a>
#### `Event`

```cpp
using Event = std::variant<ControlBlock, Notification>;
```
Anything the parser produces: a reply to something asked, or something tmux said on its own. The two arrive interleaved on one stream.

<a id="libtmux-notification-hpp"></a>
## `libtmux/notification.hpp`

Events tmux emits outside guarded control reply blocks.  Most are protocol notifications. A wait-capable command may also print delayed output or errors there, without a request identifier. Raw bytes preserve that ambiguity; `parse` adds borrowed views only for known notification shapes.

**Symbols:**

- [`Notification`](#libtmux-notification-hpp-notification)
  - [`Notification::body`](#libtmux-notification-hpp-notification-body)
- [`NotificationKind`](#libtmux-notification-hpp-notificationkind)
  - [`NotificationKind::unknown`](#libtmux-notification-hpp-notificationkind-unknown)
  - [`NotificationKind::output`](#libtmux-notification-hpp-notificationkind-output)
  - [`NotificationKind::extended_output`](#libtmux-notification-hpp-notificationkind-extended-output)
  - [`NotificationKind::paused`](#libtmux-notification-hpp-notificationkind-paused)
  - [`NotificationKind::resumed`](#libtmux-notification-hpp-notificationkind-resumed)
  - [`NotificationKind::sessions_changed`](#libtmux-notification-hpp-notificationkind-sessions-changed)
  - [`NotificationKind::session_changed`](#libtmux-notification-hpp-notificationkind-session-changed)
  - [`NotificationKind::session_renamed`](#libtmux-notification-hpp-notificationkind-session-renamed)
  - [`NotificationKind::session_window_changed`](#libtmux-notification-hpp-notificationkind-session-window-changed)
  - [`NotificationKind::client_detached`](#libtmux-notification-hpp-notificationkind-client-detached)
  - [`NotificationKind::client_session_changed`](#libtmux-notification-hpp-notificationkind-client-session-changed)
  - [`NotificationKind::window_add`](#libtmux-notification-hpp-notificationkind-window-add)
  - [`NotificationKind::window_close`](#libtmux-notification-hpp-notificationkind-window-close)
  - [`NotificationKind::window_renamed`](#libtmux-notification-hpp-notificationkind-window-renamed)
  - [`NotificationKind::window_pane_changed`](#libtmux-notification-hpp-notificationkind-window-pane-changed)
  - [`NotificationKind::unlinked_window_add`](#libtmux-notification-hpp-notificationkind-unlinked-window-add)
  - [`NotificationKind::unlinked_window_close`](#libtmux-notification-hpp-notificationkind-unlinked-window-close)
  - [`NotificationKind::unlinked_window_renamed`](#libtmux-notification-hpp-notificationkind-unlinked-window-renamed)
  - [`NotificationKind::pane_mode_changed`](#libtmux-notification-hpp-notificationkind-pane-mode-changed)
  - [`NotificationKind::paste_buffer_changed`](#libtmux-notification-hpp-notificationkind-paste-buffer-changed)
  - [`NotificationKind::paste_buffer_deleted`](#libtmux-notification-hpp-notificationkind-paste-buffer-deleted)
  - [`NotificationKind::subscription_changed`](#libtmux-notification-hpp-notificationkind-subscription-changed)
  - [`NotificationKind::config_error`](#libtmux-notification-hpp-notificationkind-config-error)
  - [`NotificationKind::exit`](#libtmux-notification-hpp-notificationkind-exit)
  - [`NotificationKind::layout_change`](#libtmux-notification-hpp-notificationkind-layout-change)
  - [`NotificationKind::message`](#libtmux-notification-hpp-notificationkind-message)
- [`ParsedNotification`](#libtmux-notification-hpp-parsednotification)
  - [`ParsedNotification::kind`](#libtmux-notification-hpp-parsednotification-kind)
  - [`ParsedNotification::name`](#libtmux-notification-hpp-parsednotification-name)
  - [`ParsedNotification::session`](#libtmux-notification-hpp-parsednotification-session)
  - [`ParsedNotification::window`](#libtmux-notification-hpp-parsednotification-window)
  - [`ParsedNotification::pane`](#libtmux-notification-hpp-parsednotification-pane)
  - [`ParsedNotification::text`](#libtmux-notification-hpp-parsednotification-text)
  - [`ParsedNotification::payload`](#libtmux-notification-hpp-parsednotification-payload)
  - [`ParsedNotification::age`](#libtmux-notification-hpp-parsednotification-age)
- [`NotificationWatch`](#libtmux-notification-hpp-notificationwatch)
  - [`NotificationWatch::NotificationWatch`](#libtmux-notification-hpp-notificationwatch-notificationwatch)
  - [`NotificationWatch::~NotificationWatch`](#libtmux-notification-hpp-notificationwatch-notificationwatch-2)
  - [`NotificationWatch::NotificationWatch`](#libtmux-notification-hpp-notificationwatch-notificationwatch-3)
  - [`NotificationWatch::operator=`](#libtmux-notification-hpp-notificationwatch-operator)
  - [`NotificationWatch::NotificationWatch`](#libtmux-notification-hpp-notificationwatch-notificationwatch-4)
  - [`NotificationWatch::operator=`](#libtmux-notification-hpp-notificationwatch-operator-2)
  - [`NotificationWatch::take_notifications`](#libtmux-notification-hpp-notificationwatch-take-notifications)
  - [`NotificationWatch::wait_for_notifications`](#libtmux-notification-hpp-notificationwatch-wait-for-notifications)
  - [`NotificationWatch::notification_fd`](#libtmux-notification-hpp-notificationwatch-notification-fd)
  - [`NotificationWatch::dropped_notifications`](#libtmux-notification-hpp-notificationwatch-dropped-notifications)
- [`Free symbols`](#libtmux-notification-hpp-free-symbols)
  - [`to_string`](#libtmux-notification-hpp-free-symbols-to-string)
  - [`parse`](#libtmux-notification-hpp-free-symbols-parse)
  - [`parse`](#libtmux-notification-hpp-free-symbols-parse-2)
  - [`parse`](#libtmux-notification-hpp-free-symbols-parse-3)
  - [`parse`](#libtmux-notification-hpp-free-symbols-parse-4)
  - [`parse`](#libtmux-notification-hpp-free-symbols-parse-5)
  - [`layout_contains_pane`](#libtmux-notification-hpp-free-symbols-layout-contains-pane)

<a id="libtmux-notification-hpp-notification"></a>
### `Notification`

One control event tmux sent unprompted, still as bytes.  Kept undecoded because deciding what it is costs a parse a caller may not need — `ParsedNotification` is that parse.

```cpp
struct Notification;
```

<a id="libtmux-notification-hpp-notification-body"></a>
#### `Notification::body`

```cpp
std::vector<std::byte> body;
```
Compatibility name for one outside-block control event. Unknown content is not proof that tmux emitted a notification rather than delayed output.

<a id="libtmux-notification-hpp-notificationkind"></a>
### `NotificationKind`

What a notification is, once its name and arguments have been read.  `unknown` is not a failure. The body may be a notification added by a newer tmux or unguarded delayed command output. A kind and fields keep additions from breaking an exhaustive `std::visit` in caller code.

```cpp
enum class NotificationKind : std::uint8_t;
```

<a id="libtmux-notification-hpp-notificationkind-unknown"></a>
#### `NotificationKind::unknown` — `unknown,`

<a id="libtmux-notification-hpp-notificationkind-output"></a>
#### `NotificationKind::output` — `output,`

<a id="libtmux-notification-hpp-notificationkind-extended-output"></a>
#### `NotificationKind::extended_output` — `extended_output,`

<a id="libtmux-notification-hpp-notificationkind-paused"></a>
#### `NotificationKind::paused` — `paused,`

<a id="libtmux-notification-hpp-notificationkind-resumed"></a>
#### `NotificationKind::resumed` — `resumed,`

<a id="libtmux-notification-hpp-notificationkind-sessions-changed"></a>
#### `NotificationKind::sessions_changed` — `sessions_changed,`

<a id="libtmux-notification-hpp-notificationkind-session-changed"></a>
#### `NotificationKind::session_changed` — `session_changed,`

<a id="libtmux-notification-hpp-notificationkind-session-renamed"></a>
#### `NotificationKind::session_renamed` — `session_renamed,`

<a id="libtmux-notification-hpp-notificationkind-session-window-changed"></a>
#### `NotificationKind::session_window_changed` — `session_window_changed,`

<a id="libtmux-notification-hpp-notificationkind-client-detached"></a>
#### `NotificationKind::client_detached` — `client_detached,`

<a id="libtmux-notification-hpp-notificationkind-client-session-changed"></a>
#### `NotificationKind::client_session_changed` — `client_session_changed,`

<a id="libtmux-notification-hpp-notificationkind-window-add"></a>
#### `NotificationKind::window_add` — `window_add,`

<a id="libtmux-notification-hpp-notificationkind-window-close"></a>
#### `NotificationKind::window_close` — `window_close,`

<a id="libtmux-notification-hpp-notificationkind-window-renamed"></a>
#### `NotificationKind::window_renamed` — `window_renamed,`

<a id="libtmux-notification-hpp-notificationkind-window-pane-changed"></a>
#### `NotificationKind::window_pane_changed` — `window_pane_changed,`

<a id="libtmux-notification-hpp-notificationkind-unlinked-window-add"></a>
#### `NotificationKind::unlinked_window_add` — `unlinked_window_add,`

<a id="libtmux-notification-hpp-notificationkind-unlinked-window-close"></a>
#### `NotificationKind::unlinked_window_close` — `unlinked_window_close,`

<a id="libtmux-notification-hpp-notificationkind-unlinked-window-renamed"></a>
#### `NotificationKind::unlinked_window_renamed` — `unlinked_window_renamed,`

<a id="libtmux-notification-hpp-notificationkind-pane-mode-changed"></a>
#### `NotificationKind::pane_mode_changed` — `pane_mode_changed,`

<a id="libtmux-notification-hpp-notificationkind-paste-buffer-changed"></a>
#### `NotificationKind::paste_buffer_changed` — `paste_buffer_changed,`

<a id="libtmux-notification-hpp-notificationkind-paste-buffer-deleted"></a>
#### `NotificationKind::paste_buffer_deleted` — `paste_buffer_deleted,`

<a id="libtmux-notification-hpp-notificationkind-subscription-changed"></a>
#### `NotificationKind::subscription_changed` — `subscription_changed,`

<a id="libtmux-notification-hpp-notificationkind-config-error"></a>
#### `NotificationKind::config_error` — `config_error,`

<a id="libtmux-notification-hpp-notificationkind-exit"></a>
#### `NotificationKind::exit` — `exit,`

<a id="libtmux-notification-hpp-notificationkind-layout-change"></a>
#### `NotificationKind::layout_change` — `layout_change,`

<a id="libtmux-notification-hpp-notificationkind-message"></a>
#### `NotificationKind::message` — `message,`

<a id="libtmux-notification-hpp-parsednotification"></a>
### `ParsedNotification`

A notification's arguments, as views into the notification it was read from.  IDs are read only from the positions defined by each notification's grammar. Their expected `$`, `@` or `%` prefix must be followed by decimal digits; missing or malformed IDs leave the corresponding fields empty.  `text` holds the trailing text after the fixed identity arguments, including its spaces. For `client_session_changed` and `subscription_changed`, it keeps the entire argument body, including the client or subscription name and IDs. Text-only and unknown notifications also keep their entire argument body. `payload` is the pane bytes of an output notification, already unescaped; it is empty for every other kind.  The string views and payload span borrow storage from `Notification::body`. Destroying the body or reallocating its storage invalidates them. `kind` and `age` are values.

```cpp
struct ParsedNotification;
```

<a id="libtmux-notification-hpp-parsednotification-kind"></a>
#### `ParsedNotification::kind`

```cpp
NotificationKind kind{NotificationKind::unknown};
```

<a id="libtmux-notification-hpp-parsednotification-name"></a>
#### `ParsedNotification::name`

```cpp
std::string_view name{};
```

<a id="libtmux-notification-hpp-parsednotification-session"></a>
#### `ParsedNotification::session`

```cpp
std::string_view session{};
```

<a id="libtmux-notification-hpp-parsednotification-window"></a>
#### `ParsedNotification::window`

```cpp
std::string_view window{};
```

<a id="libtmux-notification-hpp-parsednotification-pane"></a>
#### `ParsedNotification::pane`

```cpp
std::string_view pane{};
```

<a id="libtmux-notification-hpp-parsednotification-text"></a>
#### `ParsedNotification::text`

```cpp
std::string_view text{};
```

<a id="libtmux-notification-hpp-parsednotification-payload"></a>
#### `ParsedNotification::payload`

```cpp
std::span<const std::byte> payload{};
```

<a id="libtmux-notification-hpp-parsednotification-age"></a>
#### `ParsedNotification::age`

```cpp
std::optional<std::uint64_t> age{};
```
Milliseconds this output was behind when tmux wrote it. Only `extended_output` carries one.

<a id="libtmux-notification-hpp-notificationwatch"></a>
### `NotificationWatch`

One independent view of outside-block events emitted after opening.  Taking from one watch never drains another watch or the Connection's legacy event queue. The retained log is shared and bounded; this watch's dropped count reports only events this watch actually missed.  A watch retains the stream state. It can drain already-buffered events after its Connection is moved or destroyed; waits then wake as a closed stream.

```cpp
class NotificationWatch final;
```

<a id="libtmux-notification-hpp-notificationwatch-notificationwatch"></a>
#### `NotificationWatch::NotificationWatch`

```cpp
NotificationWatch() noexcept;
```

<a id="libtmux-notification-hpp-notificationwatch-notificationwatch-2"></a>
#### `NotificationWatch::~NotificationWatch`

```cpp
~NotificationWatch() noexcept;
```

<a id="libtmux-notification-hpp-notificationwatch-notificationwatch-3"></a>
#### `NotificationWatch::NotificationWatch`

```cpp
NotificationWatch(NotificationWatch&&) noexcept;
```

<a id="libtmux-notification-hpp-notificationwatch-operator"></a>
#### `NotificationWatch::operator=`

```cpp
NotificationWatch& operator=(NotificationWatch&&) noexcept;
```

<a id="libtmux-notification-hpp-notificationwatch-notificationwatch-4"></a>
#### `NotificationWatch::NotificationWatch`

```cpp
NotificationWatch(const NotificationWatch&) = delete;
```

<a id="libtmux-notification-hpp-notificationwatch-operator-2"></a>
#### `NotificationWatch::operator=`

```cpp
NotificationWatch& operator=(const NotificationWatch&) = delete;
```

<a id="libtmux-notification-hpp-notificationwatch-take-notifications"></a>
#### `NotificationWatch::take_notifications`

```cpp
[[nodiscard]] std::vector<Notification> take_notifications();
```
Everything this watch has not taken yet, returned without waiting.

<a id="libtmux-notification-hpp-notificationwatch-wait-for-notifications"></a>
#### `NotificationWatch::wait_for_notifications`

```cpp
[[nodiscard]] std::vector<Notification> wait_for_notifications(std::chrono::steady_clock::time_point deadline);
```
Wait for this watch to have an event, for the stream to close, or for the deadline. An empty result means one of the latter two happened.

<a id="libtmux-notification-hpp-notificationwatch-notification-fd"></a>
#### `NotificationWatch::notification_fd`

```cpp
[[nodiscard]] int notification_fd() const noexcept;
```
Readable when this watch has something to take or its stream has closed. Do not read it; taking all available events clears this watch's byte while the stream is open, and closure remains readable. `-1` means the pipe could not be created or the watch is empty/moved from.

<a id="libtmux-notification-hpp-notificationwatch-dropped-notifications"></a>
#### `NotificationWatch::dropped_notifications`

```cpp
[[nodiscard]] std::size_t dropped_notifications() const noexcept;
```
Events evicted before this watch took them, excluding events consumed by other cursors and events emitted before this watch opened.

<a id="libtmux-notification-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-notification-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] std::string_view to_string(NotificationKind kind) noexcept;
```

<a id="libtmux-notification-hpp-free-symbols-parse"></a>
#### `parse`

```cpp
[[nodiscard]] ParsedNotification parse(const Notification& notification);
```

<a id="libtmux-notification-hpp-free-symbols-parse-2"></a>
#### `parse`

```cpp
ParsedNotification parse(Notification&&) = delete("keep the notification alive while using its parsed views");
```
Available when `__cplusplus > 202302L && defined(__cpp_deleted_function)`.

<a id="libtmux-notification-hpp-free-symbols-parse-3"></a>
#### `parse`

```cpp
ParsedNotification parse(const Notification&&) = delete("keep the notification alive while using its parsed views");
```
Available when `__cplusplus > 202302L && defined(__cpp_deleted_function)`.

<a id="libtmux-notification-hpp-free-symbols-parse-4"></a>
#### `parse`

```cpp
ParsedNotification parse(Notification&&) = delete;
```
Available when `!(__cplusplus > 202302L && defined(__cpp_deleted_function))`.

<a id="libtmux-notification-hpp-free-symbols-parse-5"></a>
#### `parse`

```cpp
ParsedNotification parse(const Notification&&) = delete;
```
Available when `!(__cplusplus > 202302L && defined(__cpp_deleted_function))`.

<a id="libtmux-notification-hpp-free-symbols-layout-contains-pane"></a>
#### `layout_contains_pane`

```cpp
[[nodiscard]] std::optional<bool> layout_contains_pane(std::string_view layout_change_text, std::string_view pane_id);
```
Whether `pane_id` (<code>\%N</code>) is still part of a window's arrangement, reading a `layout_change` notification's own `text` — `window_layout` followed by `window_visible_layout` and the window's flags (control-notify.c) — for its first, whitespace-delimited token.  tmux gives no notification dedicated to a pane leaving its window; a <code>\%layout-change</code> naming the pane gone is the only signal there is. This answers only from the JSON layout (3.8+, and only for a connection that requested it — see `Window::layout()`), which carries each pane's stable id. The classic layout string encodes each pane's position by index instead, which the removal of any other pane in the window renumbers, so this returns `std::nullopt` there rather than guessing: killing the observed pane is the one case a caller most wants an honest answer for, and a stale index is exactly where a guess would be wrong.

<a id="libtmux-batch-hpp"></a>
## `libtmux/batch.hpp`

Build one tmux command sequence from several commands.  tmux accepts multiple commands in a single invocation separated by a `;` argument. Because the core execs argv directly and never goes through a shell, the separator is a bare `;` element, marked as one so a data argument that is also `;` is never mistaken for it.  A batch is one fail-fast group: tmux stops at the first command that errors. That is why a batch is a distinct type from a list of independent requests, which the transport runs separately and attributes individually.

**Symbols:**

- [`CommandBatch`](#libtmux-batch-hpp-commandbatch)
  - [`CommandBatch::add`](#libtmux-batch-hpp-commandbatch-add)
  - [`CommandBatch::size`](#libtmux-batch-hpp-commandbatch-size)
  - [`CommandBatch::empty`](#libtmux-batch-hpp-commandbatch-empty)
  - [`CommandBatch::request`](#libtmux-batch-hpp-commandbatch-request)
  - [`CommandBatch::argv`](#libtmux-batch-hpp-commandbatch-argv)
  - [`CommandBatch::commands`](#libtmux-batch-hpp-commandbatch-commands)
- [`Free symbols`](#libtmux-batch-hpp-free-symbols)
  - [`kCommandSeparator`](#libtmux-batch-hpp-free-symbols-kcommandseparator)

<a id="libtmux-batch-hpp-commandbatch"></a>
### `CommandBatch`

The argv a chain becomes: commands joined by tmux's separator.  A `;` inside a command is data, however it is spelled, and never ends it.  An empty command is rejected rather than emitted, because tmux reads two adjacent separators as the next command's first argument.

```cpp
class CommandBatch;
```

<a id="libtmux-batch-hpp-commandbatch-add"></a>
#### `CommandBatch::add`

```cpp
bool add(CommandRequest command);
```
Append one command. An empty command is rejected rather than emitted, because an empty argv between separators makes tmux read the next command's name as an argument.

<a id="libtmux-batch-hpp-commandbatch-size"></a>
#### `CommandBatch::size`

```cpp
[[nodiscard]] std::size_t size() const noexcept;
```

<a id="libtmux-batch-hpp-commandbatch-empty"></a>
#### `CommandBatch::empty`

```cpp
[[nodiscard]] bool empty() const noexcept;
```

<a id="libtmux-batch-hpp-commandbatch-request"></a>
#### `CommandBatch::request`

```cpp
[[nodiscard]] CommandRequest request() const;
```
Render the whole batch as one argv. A single command renders with no separator, so a batch of one is byte-identical to running it alone.

<a id="libtmux-batch-hpp-commandbatch-argv"></a>
#### `CommandBatch::argv`

```cpp
[[nodiscard]] std::vector<std::string> argv() const;
```

<a id="libtmux-batch-hpp-commandbatch-commands"></a>
#### `CommandBatch::commands`

```cpp
[[nodiscard]] const std::vector<CommandRequest>& commands() const noexcept;
```

<a id="libtmux-batch-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-batch-hpp-free-symbols-kcommandseparator"></a>
#### `kCommandSeparator`

```cpp
inline constexpr std::string_view kCommandSeparator = ";";
```

<a id="libtmux-chain-hpp"></a>
## `libtmux/chain.hpp`

Compose several tmux commands as one fail-fast group.  Each step validates its arguments as it is added, stopping at the first validation failure so a later valid step cannot mask it.

**Symbols:**

- [`Chain`](#libtmux-chain-hpp-chain)
  - [`Chain::new_session`](#libtmux-chain-hpp-chain-new-session)
  - [`Chain::new_session`](#libtmux-chain-hpp-chain-new-session-2)
  - [`Chain::new_window`](#libtmux-chain-hpp-chain-new-window)
  - [`Chain::new_window`](#libtmux-chain-hpp-chain-new-window-2)
  - [`Chain::new_window`](#libtmux-chain-hpp-chain-new-window-3)
  - [`Chain::new_window`](#libtmux-chain-hpp-chain-new-window-4)
  - [`Chain::split_window`](#libtmux-chain-hpp-chain-split-window)
  - [`Chain::split_window`](#libtmux-chain-hpp-chain-split-window-2)
  - [`Chain::split_window`](#libtmux-chain-hpp-chain-split-window-3)
  - [`Chain::split_window`](#libtmux-chain-hpp-chain-split-window-4)
  - [`Chain::send_text`](#libtmux-chain-hpp-chain-send-text)
  - [`Chain::send_text`](#libtmux-chain-hpp-chain-send-text-2)
  - [`Chain::send_key`](#libtmux-chain-hpp-chain-send-key)
  - [`Chain::send_key`](#libtmux-chain-hpp-chain-send-key-2)
  - [`Chain::send_line`](#libtmux-chain-hpp-chain-send-line)
  - [`Chain::send_line`](#libtmux-chain-hpp-chain-send-line-2)
  - [`Chain::command`](#libtmux-chain-hpp-chain-command)
  - [`Chain::valid`](#libtmux-chain-hpp-chain-valid)
  - [`Chain::error`](#libtmux-chain-hpp-chain-error)
  - [`Chain::batch`](#libtmux-chain-hpp-chain-batch)

<a id="libtmux-chain-hpp-chain"></a>
### `Chain`

Several commands built up and sent as one fail-fast tmux invocation.

```cpp
class Chain;
```

<a id="libtmux-chain-hpp-chain-new-session"></a>
#### `Chain::new_session`

```cpp
Chain& new_session(std::string_view name, bool detached = true);
```

<a id="libtmux-chain-hpp-chain-new-session-2"></a>
#### `Chain::new_session`

```cpp
Chain& new_session(NewSessionOptions options);
```

<a id="libtmux-chain-hpp-chain-new-window"></a>
#### `Chain::new_window`

```cpp
template <std::convertible_to<std::string_view> Name> Chain& new_window(std::string_view session, Name&& name);
```

<a id="libtmux-chain-hpp-chain-new-window-2"></a>
#### `Chain::new_window`

```cpp
template <std::convertible_to<std::string_view> Name> Chain& new_window(const SessionId& session, Name&& name);
```

<a id="libtmux-chain-hpp-chain-new-window-3"></a>
#### `Chain::new_window`

```cpp
Chain& new_window(std::string_view session, NewWindowOptions options);
```

<a id="libtmux-chain-hpp-chain-new-window-4"></a>
#### `Chain::new_window`

```cpp
Chain& new_window(const SessionId& session, NewWindowOptions options);
```

<a id="libtmux-chain-hpp-chain-split-window"></a>
#### `Chain::split_window`

```cpp
template <std::convertible_to<std::string_view> WindowName> Chain& split_window(std::string_view session, WindowName&& window);
```

<a id="libtmux-chain-hpp-chain-split-window-2"></a>
#### `Chain::split_window`

```cpp
Chain& split_window(std::string_view target, SplitOptions options = {});
```

<a id="libtmux-chain-hpp-chain-split-window-3"></a>
#### `Chain::split_window`

```cpp
Chain& split_window(const WindowId& window, SplitOptions options = {});
```

<a id="libtmux-chain-hpp-chain-split-window-4"></a>
#### `Chain::split_window`

```cpp
Chain& split_window(const PaneId& pane, SplitOptions options = {});
```

<a id="libtmux-chain-hpp-chain-send-text"></a>
#### `Chain::send_text`

```cpp
Chain& send_text(std::string_view target, std::string_view text);
```
Literal text, never interpreted as key names or formats.

<a id="libtmux-chain-hpp-chain-send-text-2"></a>
#### `Chain::send_text`

```cpp
Chain& send_text(const PaneId& pane, std::string_view text);
```

<a id="libtmux-chain-hpp-chain-send-key"></a>
#### `Chain::send_key`

```cpp
Chain& send_key(std::string_view target, std::string_view key);
```

<a id="libtmux-chain-hpp-chain-send-key-2"></a>
#### `Chain::send_key`

```cpp
Chain& send_key(const PaneId& pane, std::string_view key);
```

<a id="libtmux-chain-hpp-chain-send-line"></a>
#### `Chain::send_line`

```cpp
Chain& send_line(std::string_view target, std::string_view line);
```
Literal text (when non-empty) followed by `Enter`, matching `Pane::send_line`.

<a id="libtmux-chain-hpp-chain-send-line-2"></a>
#### `Chain::send_line`

```cpp
Chain& send_line(const PaneId& pane, std::string_view line);
```

<a id="libtmux-chain-hpp-chain-command"></a>
#### `Chain::command`

```cpp
Chain& command(std::vector<std::string> argv);
```
Escape hatch for a command the typed steps do not cover.

<a id="libtmux-chain-hpp-chain-valid"></a>
#### `Chain::valid`

```cpp
[[nodiscard]] bool valid() const noexcept;
```

<a id="libtmux-chain-hpp-chain-error"></a>
#### `Chain::error`

```cpp
[[nodiscard]] const std::string& error() const noexcept;
```

<a id="libtmux-chain-hpp-chain-batch"></a>
#### `Chain::batch`

```cpp
[[nodiscard]] const CommandBatch& batch() const noexcept;
```

<a id="libtmux-keys-hpp"></a>
## `libtmux/keys.hpp`

Build `send-keys` arguments.  tmux does not report an unknown key name: `send-keys NoSuchKey` succeeds silently, so a typo is invisible at the call site and shows up later as input that never arrived. Key names are therefore validated here, where the caller can still be told.  Literal text takes `-l`, under which tmux interprets nothing — not key names, not formats. Choosing between the two is the caller's decision and is never inferred from the text.

**Symbols:**

- [`KeyError`](#libtmux-keys-hpp-keyerror)
  - [`KeyError::empty`](#libtmux-keys-hpp-keyerror-empty)
  - [`KeyError::unknown_name`](#libtmux-keys-hpp-keyerror-unknown-name)
- [`Free symbols`](#libtmux-keys-hpp-free-symbols)
  - [`to_string`](#libtmux-keys-hpp-free-symbols-to-string)
  - [`kNamedKeys`](#libtmux-keys-hpp-free-symbols-knamedkeys)
  - [`is_function_key`](#libtmux-keys-hpp-free-symbols-is-function-key)
  - [`is_key_name`](#libtmux-keys-hpp-free-symbols-is-key-name)
  - [`literal_arguments`](#libtmux-keys-hpp-free-symbols-literal-arguments)

<a id="libtmux-keys-hpp-keyerror"></a>
### `KeyError`

Why a key name could not be resolved to something tmux accepts.

```cpp
enum class KeyError : std::uint8_t;
```

<a id="libtmux-keys-hpp-keyerror-empty"></a>
#### `KeyError::empty` — `empty,`

<a id="libtmux-keys-hpp-keyerror-unknown-name"></a>
#### `KeyError::unknown_name` — `unknown_name,`

<a id="libtmux-keys-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-keys-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(KeyError error) noexcept;
```

<a id="libtmux-keys-hpp-free-symbols-knamedkeys"></a>
#### `kNamedKeys`

```cpp
inline constexpr std::array kNamedKeys{ std::string_view{"BSpace"}, std::string_view{"BTab"}, std::string_view{"DC"}, std::string_view{"Delete"}, std::string_view{"Down"}, std::string_view{"End"}, std::string_view{"Enter"}, std::string_view{"Escape"}, std::string_view{"Home"}, std::string_view{"IC"}, std::string_view{"Insert"}, std::string_view{"KP*"}, std::string_view{"KP+"}, std::string_view{"KP-"}, std::string_view{"KP."}, std::string_view{"KP/"}, std::string_view{"KP0"}, std::string_view{"KP1"}, std::string_view{"KP2"}, std::string_view{"KP3"}, std::string_view{"KP4"}, std::string_view{"KP5"}, std::string_view{"KP6"}, std::string_view{"KP7"}, std::string_view{"KP8"}, std::string_view{"KP9"}, std::string_view{"KPEnter"}, std::string_view{"Left"}, std::string_view{"NPage"}, std::string_view{"PPage"}, std::string_view{"PageDown"}, std::string_view{"PageUp"}, std::string_view{"PgDn"}, std::string_view{"PgUp"}, std::string_view{"Right"}, std::string_view{"Space"}, std::string_view{"Tab"}, std::string_view{"Up"}, };
```
Named keys tmux accepts, taken from the table in its own key-string.c at the oldest supported release. Function keys are generated rather than listed, and a single character is handled separately.

<a id="libtmux-keys-hpp-free-symbols-is-function-key"></a>
#### `is_function_key`

```cpp
[[nodiscard]] constexpr bool is_function_key(std::string_view name) noexcept;
```

<a id="libtmux-keys-hpp-free-symbols-is-key-name"></a>
#### `is_key_name`

```cpp
[[nodiscard]] constexpr bool is_key_name(std::string_view key) noexcept;
```
Accept a key with any number of C-, M-, or S- modifiers.

<a id="libtmux-keys-hpp-free-symbols-literal-arguments"></a>
#### `literal_arguments`

```cpp
[[nodiscard]] inline expected<std::vector<std::string>, KeyError> literal_arguments(std::string_view text);
```
Send text exactly as written: the flag, the end of flags, and the text.  `--` is part of the fragment rather than something a caller appends, because text beginning with a dash is read as another `send-keys` option without it and that is not a mistake worth making twice. It was made twice: this returned the flag and the text alone, `Pane::send_text` inserted the separator afterwards, and `Chain::send_text` did not — so the same text through the two spellings reached tmux as two different commands.

<a id="libtmux-capture-hpp"></a>
## `libtmux/capture.hpp`

Split `capture-pane -p` output into lines.  Every captured line is newline-terminated, so a naive split on '\n' yields a final empty element that is not a line. Blank rows inside the pane are genuine empty lines and must survive, which is why the terminator is removed by dropping exactly one trailing element rather than by trimming empties.  `-p` already strips trailing whitespace from each line; `-N` preserves it. Neither is re-implemented here: the caller chooses the flag and this only frames what tmux returned.

**Symbols:**

- [`Free symbols`](#libtmux-capture-hpp-free-symbols)
  - [`capture_lines`](#libtmux-capture-hpp-free-symbols-capture-lines)
  - [`capture_lines`](#libtmux-capture-hpp-free-symbols-capture-lines-2)
  - [`capture_lines`](#libtmux-capture-hpp-free-symbols-capture-lines-3)
  - [`without_trailing_blanks`](#libtmux-capture-hpp-free-symbols-without-trailing-blanks)
  - [`output_confirms`](#libtmux-capture-hpp-free-symbols-output-confirms)
  - [`output_confirms`](#libtmux-capture-hpp-free-symbols-output-confirms-2)
  - [`output_confirms`](#libtmux-capture-hpp-free-symbols-output-confirms-3)

<a id="libtmux-capture-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-capture-hpp-free-symbols-capture-lines"></a>
#### `capture_lines`

```cpp
template <typename Text> requires std::same_as<std::remove_cvref_t<Text>, std::string> && (!std::is_lvalue_reference_v<Text>) std::vector<std::string_view> capture_lines(Text&&) = delete("keep the input string alive while using the line views");
```
Available when `__cplusplus > 202302L && defined(__cpp_deleted_function)`.

<a id="libtmux-capture-hpp-free-symbols-capture-lines-2"></a>
#### `capture_lines`

```cpp
template <typename Text> requires std::same_as<std::remove_cvref_t<Text>, std::string> && (!std::is_lvalue_reference_v<Text>) std::vector<std::string_view> capture_lines(Text&&) = delete;
```
Available when `!(__cplusplus > 202302L && defined(__cpp_deleted_function))`.

<a id="libtmux-capture-hpp-free-symbols-capture-lines-3"></a>
#### `capture_lines`

```cpp
[[nodiscard]] inline std::vector<std::string_view> capture_lines(std::string_view output);
```
Keep `output`'s string alive while using the returned line views. Store the result of `Pane::capture()` in a named variable before splitting it.

<a id="libtmux-capture-hpp-free-symbols-without-trailing-blanks"></a>
#### `without_trailing_blanks`

```cpp
[[nodiscard]] inline std::vector<std::string_view> without_trailing_blanks(std::vector<std::string_view> lines);
```
Drop the blank rows a pane pads its height with, keeping blank lines that have content below them.

<a id="libtmux-capture-hpp-free-symbols-output-confirms"></a>
#### `output_confirms`

```cpp
[[nodiscard]] inline bool output_confirms(std::string_view captured, std::string_view wanted, std::span<const std::string_view> sent = {});
```
Whether `wanted` appears in captured text as something the pane produced, rather than as text that is merely on screen.  Waiting for a pane to say something is the first thing a supervising program needs and the easiest to get wrong, because a capture shows two things that are not output. The first is a command still sitting on the prompt: it has been typed, nothing has run it, and searching for it succeeds immediately. The second is its echo. A shell echoes typed input at least once — the kernel's own cooked-mode echo — and often twice more before anything runs, from the line editor's redisplay and from any unrelated repaint. None of those are output, however many rows they end up spread across.  `sent` is what the calling program itself typed into this pane and has not had confirmed. Every whole occurrence of every entry is masked before `wanted` is looked for, so an echo cannot be credited to the pane no matter where a redraw moved it, and a short entry cannot corrupt a longer real word that merely contains it. That is the check row position alone misses: the same unsubmitted line, unchanged, after something else pushed it off the last row without the pane having produced anything.

<a id="libtmux-capture-hpp-free-symbols-output-confirms-2"></a>
#### `output_confirms`

```cpp
[[nodiscard]] inline bool output_confirms(std::string_view captured, std::string_view wanted, std::initializer_list<std::string_view> sent);
```

<a id="libtmux-capture-hpp-free-symbols-output-confirms-3"></a>
#### `output_confirms`

```cpp
[[nodiscard]] inline bool output_confirms(std::string_view captured, std::string_view wanted, std::span<const std::string> sent);
```

<a id="libtmux-wait-hpp"></a>
## `libtmux/wait.hpp`

Wait for a pane to produce text.  Tells output apart from a command still sitting on the prompt (`output_confirms` in `capture.hpp`), prefers the control stream's `%output` over polling, and falls back to capture when no control connection opens.

**Symbols:**

- [`WaitOutcome`](#libtmux-wait-hpp-waitoutcome)
  - [`WaitOutcome::matched`](#libtmux-wait-hpp-waitoutcome-matched)
  - [`WaitOutcome::timed_out`](#libtmux-wait-hpp-waitoutcome-timed-out)
  - [`WaitOutcome::timed_out_unconfirmed`](#libtmux-wait-hpp-waitoutcome-timed-out-unconfirmed)
  - [`WaitOutcome::pane_died`](#libtmux-wait-hpp-waitoutcome-pane-died)
- [`WaitPath`](#libtmux-wait-hpp-waitpath)
  - [`WaitPath::pane_lookup`](#libtmux-wait-hpp-waitpath-pane-lookup)
  - [`WaitPath::capture_at_entry`](#libtmux-wait-hpp-waitpath-capture-at-entry)
  - [`WaitPath::capture_after_control_connect`](#libtmux-wait-hpp-waitpath-capture-after-control-connect)
  - [`WaitPath::capture_before_control`](#libtmux-wait-hpp-waitpath-capture-before-control)
  - [`WaitPath::control_output`](#libtmux-wait-hpp-waitpath-control-output)
  - [`WaitPath::capture_polling`](#libtmux-wait-hpp-waitpath-capture-polling)
- [`WaitResult`](#libtmux-wait-hpp-waitresult)
  - [`WaitResult::outcome`](#libtmux-wait-hpp-waitresult-outcome)
  - [`WaitResult::matched_at_entry`](#libtmux-wait-hpp-waitresult-matched-at-entry)
  - [`WaitResult::elapsed`](#libtmux-wait-hpp-waitresult-elapsed)
  - [`WaitResult::path`](#libtmux-wait-hpp-waitresult-path)
  - [`WaitResult::pane_id`](#libtmux-wait-hpp-waitresult-pane-id)
  - [`WaitResult::reason`](#libtmux-wait-hpp-waitresult-reason)
  - [`WaitResult::text`](#libtmux-wait-hpp-waitresult-text)
  - [`WaitResult::matched`](#libtmux-wait-hpp-waitresult-matched)
  - [`WaitResult::timed_out`](#libtmux-wait-hpp-waitresult-timed-out)
  - [`WaitResult::pane_died`](#libtmux-wait-hpp-waitresult-pane-died)
- [`WaitHooks`](#libtmux-wait-hpp-waithooks)
  - [`WaitHooks::sent`](#libtmux-wait-hpp-waithooks-sent)
  - [`WaitHooks::bool`](#libtmux-wait-hpp-waithooks-bool)
  - [`WaitHooks::bool`](#libtmux-wait-hpp-waithooks-bool-2)
  - [`WaitHooks::void`](#libtmux-wait-hpp-waithooks-void)
  - [`WaitHooks::observe_control_client`](#libtmux-wait-hpp-waithooks-observe-control-client)
- [`WaitOptions`](#libtmux-wait-hpp-waitoptions)
  - [`WaitOptions::timeout`](#libtmux-wait-hpp-waitoptions-timeout)
  - [`WaitOptions::match_budget`](#libtmux-wait-hpp-waitoptions-match-budget)
  - [`WaitOptions::poll_interval`](#libtmux-wait-hpp-waitoptions-poll-interval)
  - [`WaitOptions::cancel`](#libtmux-wait-hpp-waitoptions-cancel)
  - [`WaitOptions::hooks`](#libtmux-wait-hpp-waitoptions-hooks)
- [`Free symbols`](#libtmux-wait-hpp-free-symbols)
  - [`to_string`](#libtmux-wait-hpp-free-symbols-to-string)

<a id="libtmux-wait-hpp-waitoutcome"></a>
### `WaitOutcome`

How a wait ended. Mutually exclusive outcomes replace separate booleans so contradictory states are unrepresentable.

```cpp
enum class WaitOutcome : std::uint8_t;
```

<a id="libtmux-wait-hpp-waitoutcome-matched"></a>
#### `WaitOutcome::matched` — `matched,`

`text` contains `wanted` as output the pane produced.

<a id="libtmux-wait-hpp-waitoutcome-timed-out"></a>
#### `WaitOutcome::timed_out` — `timed_out,`

The deadline expired before `wanted` appeared as confirmed output.

<a id="libtmux-wait-hpp-waitoutcome-timed-out-unconfirmed"></a>
#### `WaitOutcome::timed_out_unconfirmed` — `timed_out_unconfirmed,`

The deadline expired while `wanted` was on screen, but every occurrence was unconfirmed (for example, echoed caller input).

<a id="libtmux-wait-hpp-waitoutcome-pane-died"></a>
#### `WaitOutcome::pane_died` — `pane_died,`

The pane or its server disappeared while the wait ran.

<a id="libtmux-wait-hpp-waitpath"></a>
### `WaitPath`

Which path answered the wait.

```cpp
enum class WaitPath : std::uint8_t;
```

<a id="libtmux-wait-hpp-waitpath-pane-lookup"></a>
#### `WaitPath::pane_lookup` — `pane_lookup,`

The target never resolved to a pane. Only the `Server` overload reports this; a `Pane` is already resolved.

<a id="libtmux-wait-hpp-waitpath-capture-at-entry"></a>
#### `WaitPath::capture_at_entry` — `capture_at_entry,`

Already on screen when the wait began, and credited to the pane.

<a id="libtmux-wait-hpp-waitpath-capture-after-control-connect"></a>
#### `WaitPath::capture_after_control_connect` — `capture_after_control_connect,`

Found by the capture taken right after the control connection opened.

<a id="libtmux-wait-hpp-waitpath-capture-before-control"></a>
#### `WaitPath::capture_before_control` — `capture_before_control,`

The budget expired before a control connection could be opened.

<a id="libtmux-wait-hpp-waitpath-control-output"></a>
#### `WaitPath::control_output` — `control_output,`

A `%output` notification for this pane prompted the matching capture.

<a id="libtmux-wait-hpp-waitpath-capture-polling"></a>
#### `WaitPath::capture_polling` — `capture_polling,`

Re-read on a timer because no control connection stayed open.

<a id="libtmux-wait-hpp-waitresult"></a>
### `WaitResult`

```cpp
struct WaitResult;
```

<a id="libtmux-wait-hpp-waitresult-outcome"></a>
#### `WaitResult::outcome`

```cpp
WaitOutcome outcome{WaitOutcome::timed_out};
```

<a id="libtmux-wait-hpp-waitresult-matched-at-entry"></a>
#### `WaitResult::matched_at_entry`

```cpp
bool matched_at_entry{};
```
Whether `wanted` was already on screen before the wait began, regardless of whether it was credited to the pane.

<a id="libtmux-wait-hpp-waitresult-elapsed"></a>
#### `WaitResult::elapsed`

```cpp
std::chrono::milliseconds elapsed{};
```

<a id="libtmux-wait-hpp-waitresult-path"></a>
#### `WaitResult::path`

```cpp
WaitPath path{};
```

<a id="libtmux-wait-hpp-waitresult-pane-id"></a>
#### `WaitResult::pane_id`

```cpp
std::optional<std::string> pane_id{};
```
The pane waited on; absent only when `Server::wait_for_text` timed out before resolving its target.

<a id="libtmux-wait-hpp-waitresult-reason"></a>
#### `WaitResult::reason`

```cpp
std::optional<std::string> reason{};
```
Why the pane could not be read, in tmux's own words. Present when `outcome == WaitOutcome::pane_died`.

<a id="libtmux-wait-hpp-waitresult-text"></a>
#### `WaitResult::text`

```cpp
std::string text{};
```
The last capture taken, matched or not.

<a id="libtmux-wait-hpp-waitresult-matched"></a>
#### `WaitResult::matched`

```cpp
[[nodiscard]] bool matched() const noexcept;
```

<a id="libtmux-wait-hpp-waitresult-timed-out"></a>
#### `WaitResult::timed_out`

```cpp
[[nodiscard]] bool timed_out() const noexcept;
```

<a id="libtmux-wait-hpp-waitresult-pane-died"></a>
#### `WaitResult::pane_died`

```cpp
[[nodiscard]] bool pane_died() const noexcept;
```

<a id="libtmux-wait-hpp-waithooks"></a>
### `WaitHooks`

Optional callbacks used by supervising callers such as the MCP server.

```cpp
struct WaitHooks;
```

<a id="libtmux-wait-hpp-waithooks-sent"></a>
#### `WaitHooks::sent`

```cpp
std::function<std::vector<std::string>(std::string_view pane_id)> sent{};
```
Whole input echoes to discount, queried before every match attempt.

<a id="libtmux-wait-hpp-waithooks-bool"></a>
#### `WaitHooks::bool`

```cpp
std::function<bool(std::string_view pane_id)> input_pending;
```
Read after `sent`. Absent means `!sent.empty()`.

<a id="libtmux-wait-hpp-waithooks-bool-2"></a>
#### `WaitHooks::bool`

```cpp
std::function<bool()> cancelled;
```
Polled alongside `poll_interval`; returning true ends the wait with `FailureKind::cancelled`.

<a id="libtmux-wait-hpp-waithooks-void"></a>
#### `WaitHooks::void`

```cpp
std::function<void(std::chrono::milliseconds elapsed, WaitPath path)> on_progress;
```
Called at most once per second while the wait runs.

<a id="libtmux-wait-hpp-waithooks-observe-control-client"></a>
#### `WaitHooks::observe_control_client`

```cpp
std::function<std::shared_ptr<void>(std::int64_t pid)> observe_control_client{};
```
Called with the control client's PID when the wait opens one; the wait holds the returned guard until it closes that connection.

<a id="libtmux-wait-hpp-waitoptions"></a>
### `WaitOptions`

```cpp
struct WaitOptions;
```

<a id="libtmux-wait-hpp-waitoptions-timeout"></a>
#### `WaitOptions::timeout`

```cpp
std::chrono::milliseconds timeout{std::chrono::seconds{10}};
```

<a id="libtmux-wait-hpp-waitoptions-match-budget"></a>
#### `WaitOptions::match_budget`

```cpp
std::size_t match_budget{8U * 1024U * 1024U};
```
Maximum total bytes searched across every capture before failing.

<a id="libtmux-wait-hpp-waitoptions-poll-interval"></a>
#### `WaitOptions::poll_interval`

```cpp
std::chrono::milliseconds poll_interval{50};
```
Delay between polling captures and maximum wait between cancellation checks on the event path.

<a id="libtmux-wait-hpp-waitoptions-cancel"></a>
#### `WaitOptions::cancel`

```cpp
CancellationToken cancel{};
```
Portable cooperative cancellation token checked alongside `hooks.cancelled`.

<a id="libtmux-wait-hpp-waitoptions-hooks"></a>
#### `WaitOptions::hooks`

```cpp
WaitHooks hooks{};
```

<a id="libtmux-wait-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-wait-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(WaitOutcome outcome) noexcept;
```

<a id="libtmux-target-hpp"></a>
## `libtmux/target.hpp`

Build tmux target specifiers.  tmux addresses objects either by id (`$0`, `@0`, `%0`) or by the `session:window.pane` path. Ids are unambiguous; the path is not, because `:` and `.` are its separators and a session or window name containing one silently re-parses as a different target. Prefer an id whenever one exists, and refuse to build a path from a name that cannot survive it.

**Symbols:**

- [`TargetError`](#libtmux-target-hpp-targeterror)
  - [`TargetError::empty_name`](#libtmux-target-hpp-targeterror-empty-name)
  - [`TargetError::separator_in_name`](#libtmux-target-hpp-targeterror-separator-in-name)
- [`Free symbols`](#libtmux-target-hpp-free-symbols)
  - [`to_string`](#libtmux-target-hpp-free-symbols-to-string)
  - [`is_pane_id`](#libtmux-target-hpp-free-symbols-is-pane-id)
  - [`is_window_id`](#libtmux-target-hpp-free-symbols-is-window-id)
  - [`is_session_id`](#libtmux-target-hpp-free-symbols-is-session-id)
  - [`path_component`](#libtmux-target-hpp-free-symbols-path-component)
  - [`session_target`](#libtmux-target-hpp-free-symbols-session-target)
  - [`window_target`](#libtmux-target-hpp-free-symbols-window-target)
  - [`pane_target`](#libtmux-target-hpp-free-symbols-pane-target)

<a id="libtmux-target-hpp-targeterror"></a>
### `TargetError`

Why a target could not be built from a name.

```cpp
enum class TargetError : std::uint8_t;
```

<a id="libtmux-target-hpp-targeterror-empty-name"></a>
#### `TargetError::empty_name` — `empty_name,`

<a id="libtmux-target-hpp-targeterror-separator-in-name"></a>
#### `TargetError::separator_in_name` — `separator_in_name,`

A name holding a separator would re-parse as a different target.

<a id="libtmux-target-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-target-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(TargetError error) noexcept;
```

<a id="libtmux-target-hpp-free-symbols-is-pane-id"></a>
#### `is_pane_id`

```cpp
[[nodiscard]] constexpr bool is_pane_id(std::string_view value) noexcept;
```
Whether a value is written as an id, which is what decides that it needs no separator validation below — not whether tmux would resolve it. `%x` is an id by this test and no pane by tmux's, and both are right: it carries no separator, so composing it can only produce the caller's own mistake back.

<a id="libtmux-target-hpp-free-symbols-is-window-id"></a>
#### `is_window_id`

```cpp
[[nodiscard]] constexpr bool is_window_id(std::string_view value) noexcept;
```

<a id="libtmux-target-hpp-free-symbols-is-session-id"></a>
#### `is_session_id`

```cpp
[[nodiscard]] constexpr bool is_session_id(std::string_view value) noexcept;
```

<a id="libtmux-target-hpp-free-symbols-path-component"></a>
#### `path_component`

```cpp
[[nodiscard]] inline expected<std::string, TargetError> path_component(std::string_view name);
```
Validate one path component. Ids skip validation because they contain no separator by construction.

<a id="libtmux-target-hpp-free-symbols-session-target"></a>
#### `session_target`

```cpp
[[nodiscard]] inline expected<std::string, TargetError> session_target(std::string_view session);
```
A session target is its id, or its validated name.

<a id="libtmux-target-hpp-free-symbols-window-target"></a>
#### `window_target`

```cpp
[[nodiscard]] inline expected<std::string, TargetError> window_target(std::string_view session, std::string_view window);
```
A window target is its id, which needs no session, or `session:window`.

<a id="libtmux-target-hpp-free-symbols-pane-target"></a>
#### `pane_target`

```cpp
[[nodiscard]] inline expected<std::string, TargetError> pane_target(std::string_view session, std::string_view window, std::string_view pane);
```
A pane target is its id, or `session:window.pane`.

<a id="libtmux-socket-hpp"></a>
## `libtmux/socket.hpp`

Build the connection arguments that select a tmux-compatible server.  tmux selects a server either by socket name (`-L`) or by socket path (`-S`). A name is resolved under the socket directory, so it must be a single path component; a path is used verbatim. Either way the result must fit a UNIX domain socket address. Windows psmux supports names but has no `-S` transport, so socket paths are rejected there.  A caller that selects neither leaves the choice to the environment: `socket_from_environment()` reads `LIBTMUX_SOCKET_PATH` and `LIBTMUX_SOCKET`, and with neither set nothing is selected, so tmux picks the server itself.

**Symbols:**

- [`SocketError`](#libtmux-socket-hpp-socketerror)
  - [`SocketError::empty`](#libtmux-socket-hpp-socketerror-empty)
  - [`SocketError::name_has_separator`](#libtmux-socket-hpp-socketerror-name-has-separator)
  - [`SocketError::path_too_long`](#libtmux-socket-hpp-socketerror-path-too-long)
  - [`SocketError::path_unsupported`](#libtmux-socket-hpp-socketerror-path-unsupported)
- [`SocketSource`](#libtmux-socket-hpp-socketsource)
  - [`SocketSource::none`](#libtmux-socket-hpp-socketsource-none)
  - [`SocketSource::path_variable`](#libtmux-socket-hpp-socketsource-path-variable)
  - [`SocketSource::name_variable`](#libtmux-socket-hpp-socketsource-name-variable)
- [`EnvironmentSocket`](#libtmux-socket-hpp-environmentsocket)
  - [`EnvironmentSocket::source`](#libtmux-socket-hpp-environmentsocket-source)
  - [`EnvironmentSocket::value`](#libtmux-socket-hpp-environmentsocket-value)
  - [`EnvironmentSocket::arguments`](#libtmux-socket-hpp-environmentsocket-arguments)
- [`Free symbols`](#libtmux-socket-hpp-free-symbols)
  - [`kSocketPathLimit`](#libtmux-socket-hpp-free-symbols-ksocketpathlimit)
  - [`kSocketPathLimit`](#libtmux-socket-hpp-free-symbols-ksocketpathlimit-2)
  - [`to_string`](#libtmux-socket-hpp-free-symbols-to-string)
  - [`socket_name_arguments`](#libtmux-socket-hpp-free-symbols-socket-name-arguments)
  - [`socket_path_arguments`](#libtmux-socket-hpp-free-symbols-socket-path-arguments)
  - [`to_string`](#libtmux-socket-hpp-free-symbols-to-string-2)
  - [`socket_from_environment`](#libtmux-socket-hpp-free-symbols-socket-from-environment)

<a id="libtmux-socket-hpp-socketerror"></a>
### `SocketError`

Why a socket name or path was rejected before any server was contacted.  Length is the one that surprises: a unix socket path is bounded by the platform, not by tmux.

```cpp
enum class SocketError : std::uint8_t;
```

<a id="libtmux-socket-hpp-socketerror-empty"></a>
#### `SocketError::empty` — `empty,`

<a id="libtmux-socket-hpp-socketerror-name-has-separator"></a>
#### `SocketError::name_has_separator` — `name_has_separator,`

<a id="libtmux-socket-hpp-socketerror-path-too-long"></a>
#### `SocketError::path_too_long` — `path_too_long,`

<a id="libtmux-socket-hpp-socketerror-path-unsupported"></a>
#### `SocketError::path_unsupported` — `path_unsupported,`

<a id="libtmux-socket-hpp-socketsource"></a>
### `SocketSource`

What chose a socket when the caller named none.

```cpp
enum class SocketSource : std::uint8_t;
```

<a id="libtmux-socket-hpp-socketsource-none"></a>
#### `SocketSource::none` — `none,`

<a id="libtmux-socket-hpp-socketsource-path-variable"></a>
#### `SocketSource::path_variable` — `path_variable,`

<a id="libtmux-socket-hpp-socketsource-name-variable"></a>
#### `SocketSource::name_variable` — `name_variable,`

<a id="libtmux-socket-hpp-environmentsocket"></a>
### `EnvironmentSocket`

The socket the environment selects, or none.

```cpp
struct EnvironmentSocket;
```

<a id="libtmux-socket-hpp-environmentsocket-source"></a>
#### `EnvironmentSocket::source`

```cpp
SocketSource source{SocketSource::none};
```

<a id="libtmux-socket-hpp-environmentsocket-value"></a>
#### `EnvironmentSocket::value`

```cpp
std::string value;
```
The variable's value, as given: not trimmed and not checked.

<a id="libtmux-socket-hpp-environmentsocket-arguments"></a>
#### `EnvironmentSocket::arguments`

```cpp
[[nodiscard]] expected<std::vector<std::string>, SocketError> arguments() const;
```
`-S path` for the path variable, `-L name` for the name variable, and nothing at all when no variable is set. A value `socket_path_arguments()` or `socket_name_arguments()` rejects is rejected here.

<a id="libtmux-socket-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-socket-hpp-free-symbols-ksocketpathlimit"></a>
#### `kSocketPathLimit`

```cpp
inline constexpr std::size_t kSocketPathLimit = 0U;
```
Available when `defined(_WIN32)`.

<a id="libtmux-socket-hpp-free-symbols-ksocketpathlimit-2"></a>
#### `kSocketPathLimit`

```cpp
inline constexpr std::size_t kSocketPathLimit = sizeof(sockaddr_un::sun_path) - 1U;
```
Available when `!(defined(_WIN32))`.

<a id="libtmux-socket-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(SocketError error) noexcept;
```

<a id="libtmux-socket-hpp-free-symbols-socket-name-arguments"></a>
#### `socket_name_arguments`

```cpp
[[nodiscard]] inline expected<std::vector<std::string>, SocketError> socket_name_arguments(std::string_view name);
```
`-L name`: a single component resolved under the socket directory.

<a id="libtmux-socket-hpp-free-symbols-socket-path-arguments"></a>
#### `socket_path_arguments`

```cpp
[[nodiscard]] inline expected<std::vector<std::string>, SocketError> socket_path_arguments(std::string_view path);
```
`-S path`: used verbatim, so the address limit applies to it directly.

<a id="libtmux-socket-hpp-free-symbols-to-string-2"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(SocketSource source) noexcept;
```
The variable a source names, for a diagnostic that must not quote its value.

<a id="libtmux-socket-hpp-free-symbols-socket-from-environment"></a>
#### `socket_from_environment`

```cpp
[[nodiscard]] EnvironmentSocket socket_from_environment();
```
Reads `LIBTMUX_SOCKET_PATH`, then `LIBTMUX_SOCKET`.  The path wins when both are set, as tmux's `-S` overrides `-L`. A variable that is empty or only whitespace counts as unset, each one alone, so an empty path leaves a set name in force. Any other value is returned as it was given. `TMUX` is not read: tmux follows it by itself when no socket is passed.

<a id="libtmux-format-hpp"></a>
## `libtmux/format.hpp`

Compose tmux format strings.  tmux treats `#` as the start of a substitution: `#{...}` expands a variable, `#(...)` runs a command, and `##` is a literal `#`. Any literal text placed in a format must therefore escape its `#` characters, or a status line containing `#1` silently becomes an expansion attempt.

**Symbols:**

- [`FormatBuilder`](#libtmux-format-hpp-formatbuilder)
  - [`FormatBuilder::literal`](#libtmux-format-hpp-formatbuilder-literal)
  - [`FormatBuilder::field`](#libtmux-format-hpp-formatbuilder-field)
  - [`FormatBuilder::str`](#libtmux-format-hpp-formatbuilder-str)
- [`Free symbols`](#libtmux-format-hpp-free-symbols)
  - [`escape_literal`](#libtmux-format-hpp-free-symbols-escape-literal)
  - [`variable`](#libtmux-format-hpp-free-symbols-variable)

<a id="libtmux-format-hpp-formatbuilder"></a>
### `FormatBuilder`

Build a format from alternating literal and variable pieces so a caller never hand-concatenates and forgets to escape one of them.

```cpp
class FormatBuilder;
```

<a id="libtmux-format-hpp-formatbuilder-literal"></a>
#### `FormatBuilder::literal`

```cpp
FormatBuilder& literal(std::string_view text);
```

<a id="libtmux-format-hpp-formatbuilder-field"></a>
#### `FormatBuilder::field`

```cpp
FormatBuilder& field(std::string_view name);
```

<a id="libtmux-format-hpp-formatbuilder-str"></a>
#### `FormatBuilder::str`

```cpp
[[nodiscard]] const std::string& str() const noexcept;
```

<a id="libtmux-format-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-format-hpp-free-symbols-escape-literal"></a>
#### `escape_literal`

```cpp
[[nodiscard]] inline std::string escape_literal(std::string_view text);
```
Escape literal text for inclusion in a format string.

<a id="libtmux-format-hpp-free-symbols-variable"></a>
#### `variable`

```cpp
[[nodiscard]] inline std::string variable(std::string_view name);
```
Wrap a variable name as a substitution. The name is not escaped: a name is chosen by the caller from tmux's format vocabulary, not built from data.

<a id="libtmux-formatters-hpp"></a>
## `libtmux/formatters.hpp`

Opt-in `std::formatter` specialisations for core value types.  Kept out of `command.hpp` and `entities.hpp` so callers that do not use `std::format` do not parse `<format>`. Included automatically by the umbrella header `libtmux/libtmux.hpp`.  Inheriting `std::formatter<std::string>` / `std::formatter<std::string_view>` keeps fill, alignment, and width specs working (`{:>40}`, `{:>24}`). `__cpp_lib_format` is deliberately not tested here: libc++ 18 leaves it undefined while `std::format` works, so guarding on it would drop these specialisations on Clang while keeping them on GCC.

**Symbols:**

- [`std::formatter<libtmux::CommandFailure>`](#libtmux-formatters-hpp-std-formatter-libtmux-commandfailure)
  - [`std::formatter<libtmux::CommandFailure>::format`](#libtmux-formatters-hpp-std-formatter-libtmux-commandfailure-format)
- [`std::formatter<libtmux::EntityId<Kind>>`](#libtmux-formatters-hpp-std-formatter-libtmux-entityid-kind)
  - [`std::formatter<libtmux::EntityId<Kind>>::format`](#libtmux-formatters-hpp-std-formatter-libtmux-entityid-kind-format)
- [`std::formatter<libtmux::Session>`](#libtmux-formatters-hpp-std-formatter-libtmux-session)
  - [`std::formatter<libtmux::Session>::format`](#libtmux-formatters-hpp-std-formatter-libtmux-session-format)
- [`std::formatter<libtmux::Window>`](#libtmux-formatters-hpp-std-formatter-libtmux-window)
  - [`std::formatter<libtmux::Window>::format`](#libtmux-formatters-hpp-std-formatter-libtmux-window-format)
- [`std::formatter<libtmux::Pane>`](#libtmux-formatters-hpp-std-formatter-libtmux-pane)
  - [`std::formatter<libtmux::Pane>::format`](#libtmux-formatters-hpp-std-formatter-libtmux-pane-format)
- [`std::formatter<libtmux::Client>`](#libtmux-formatters-hpp-std-formatter-libtmux-client)
  - [`std::formatter<libtmux::Client>::format`](#libtmux-formatters-hpp-std-formatter-libtmux-client-format)

<a id="libtmux-formatters-hpp-std-formatter-libtmux-commandfailure"></a>
### `std::formatter<libtmux::CommandFailure>`

```cpp
template <> struct std::formatter<libtmux::CommandFailure>;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-commandfailure-format"></a>
#### `std::formatter<libtmux::CommandFailure>::format`

```cpp
template <typename Context> auto format(const libtmux::CommandFailure& failure, Context& context) const;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-entityid-kind"></a>
### `std::formatter<libtmux::EntityId<Kind>>`

```cpp
template <typename Kind> struct std::formatter<libtmux::EntityId<Kind>>;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-entityid-kind-format"></a>
#### `std::formatter<libtmux::EntityId<Kind>>::format`

```cpp
template <typename Context> auto format(const libtmux::EntityId<Kind>& value, Context& context) const;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-session"></a>
### `std::formatter<libtmux::Session>`

```cpp
template <> struct std::formatter<libtmux::Session>;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-session-format"></a>
#### `std::formatter<libtmux::Session>::format`

```cpp
template <typename Context> auto format(const libtmux::Session& value, Context& context) const;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-window"></a>
### `std::formatter<libtmux::Window>`

```cpp
template <> struct std::formatter<libtmux::Window>;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-window-format"></a>
#### `std::formatter<libtmux::Window>::format`

```cpp
template <typename Context> auto format(const libtmux::Window& value, Context& context) const;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-pane"></a>
### `std::formatter<libtmux::Pane>`

```cpp
template <> struct std::formatter<libtmux::Pane>;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-pane-format"></a>
#### `std::formatter<libtmux::Pane>::format`

```cpp
template <typename Context> auto format(const libtmux::Pane& value, Context& context) const;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-client"></a>
### `std::formatter<libtmux::Client>`

```cpp
template <> struct std::formatter<libtmux::Client>;
```

<a id="libtmux-formatters-hpp-std-formatter-libtmux-client-format"></a>
#### `std::formatter<libtmux::Client>::format`

```cpp
template <typename Context> auto format(const libtmux::Client& value, Context& context) const;
```

<a id="libtmux-version-hpp"></a>
## `libtmux/version.hpp`

Parse and order tmux version strings.  Suffixes follow bare releases; `next-` precedes its release, a release candidate sits between the two. Psmux 3.3.7 occupies `revision=7`, equal to tmux 3.3g.

**Symbols:**

- [`VersionError`](#libtmux-version-hpp-versionerror)
  - [`VersionError::missing_prefix`](#libtmux-version-hpp-versionerror-missing-prefix)
  - [`VersionError::malformed`](#libtmux-version-hpp-versionerror-malformed)
- [`Version`](#libtmux-version-hpp-version)
  - [`Version::major`](#libtmux-version-hpp-version-major)
  - [`Version::minor`](#libtmux-version-hpp-version-minor)
  - [`Version::revision`](#libtmux-version-hpp-version-revision)
  - [`Version::prerelease`](#libtmux-version-hpp-version-prerelease)
  - [`Version::unbounded`](#libtmux-version-hpp-version-unbounded)
  - [`Version::candidate`](#libtmux-version-hpp-version-candidate)
  - [`Version::operator<=>`](#libtmux-version-hpp-version-operator)
  - [`Version::operator==`](#libtmux-version-hpp-version-operator-2)
- [`Free symbols`](#libtmux-version-hpp-free-symbols)
  - [`to_string`](#libtmux-version-hpp-free-symbols-to-string)
  - [`parse_version`](#libtmux-version-hpp-free-symbols-parse-version)
  - [`kMinimumSupported`](#libtmux-version-hpp-free-symbols-kminimumsupported)
  - [`kMinimumSupportedText`](#libtmux-version-hpp-free-symbols-kminimumsupportedtext)
  - [`is_supported`](#libtmux-version-hpp-free-symbols-is-supported)
  - [`library_version`](#libtmux-version-hpp-free-symbols-library-version)
  - [`LIBTMUX_VERSION_MAJOR`](#libtmux-version-hpp-free-symbols-libtmux-version-major)
  - [`LIBTMUX_VERSION_MINOR`](#libtmux-version-hpp-free-symbols-libtmux-version-minor)
  - [`LIBTMUX_VERSION_PATCH`](#libtmux-version-hpp-free-symbols-libtmux-version-patch)
  - [`LIBTMUX_VERSION_STRING`](#libtmux-version-hpp-free-symbols-libtmux-version-string)

<a id="libtmux-version-hpp-versionerror"></a>
### `VersionError`

Why a tmux version string could not be read.

```cpp
enum class VersionError : std::uint8_t;
```

<a id="libtmux-version-hpp-versionerror-missing-prefix"></a>
#### `VersionError::missing_prefix` — `missing_prefix,`

<a id="libtmux-version-hpp-versionerror-malformed"></a>
#### `VersionError::malformed` — `malformed,`

<a id="libtmux-version-hpp-version"></a>
### `Version`

A tmux version, ordered so a feature gate can compare against a literal.  A `next-` build and a release candidate order before the release they lead to, so a gate written against `X.Y` does not accept `X.Y-rcN`.

```cpp
struct Version;
```

<a id="libtmux-version-hpp-version-major"></a>
#### `Version::major`

```cpp
std::uint32_t major{};
```

<a id="libtmux-version-hpp-version-minor"></a>
#### `Version::minor`

```cpp
std::uint32_t minor{};
```

<a id="libtmux-version-hpp-version-revision"></a>
#### `Version::revision`

```cpp
std::uint32_t revision{};
```
0 for a bare release, 1 for `a`, 2 for `b`, and so on. Psmux's numeric third component occupies this existing slot as the corresponding number.

<a id="libtmux-version-hpp-version-prerelease"></a>
#### `Version::prerelease`

```cpp
bool prerelease{false};
```
A `next-` build precedes the release it leads to.

<a id="libtmux-version-hpp-version-unbounded"></a>
#### `Version::unbounded`

```cpp
bool unbounded{false};
```
Never set by `parse_version`. A harness that cannot read tmux's version sets it to mean "newest", so version-gated tests run rather than skip.

<a id="libtmux-version-hpp-version-candidate"></a>
#### `Version::candidate`

```cpp
std::uint16_t candidate{0};
```
0 for a release, 1 for `-rc` and N for `-rcN`: a candidate orders after a `next-` build and before its release.

<a id="libtmux-version-hpp-version-operator"></a>
#### `Version::operator<=>`

```cpp
[[nodiscard]] constexpr std::strong_ordering operator<=>(const Version& other) const noexcept;
```

<a id="libtmux-version-hpp-version-operator-2"></a>
#### `Version::operator==`

```cpp
[[nodiscard]] constexpr bool operator==(const Version&) const noexcept = default;
```

<a id="libtmux-version-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-version-hpp-free-symbols-to-string"></a>
#### `to_string`

```cpp
[[nodiscard]] constexpr std::string_view to_string(VersionError error) noexcept;
```

<a id="libtmux-version-hpp-free-symbols-parse-version"></a>
#### `parse_version`

```cpp
[[nodiscard]] inline expected<Version, VersionError> parse_version(std::string_view output);
```
Parse the first line of `tmux -V`, with or without its trailing newline.

<a id="libtmux-version-hpp-free-symbols-kminimumsupported"></a>
#### `kMinimumSupported`

```cpp
inline constexpr Version kMinimumSupported{.major = 3, .minor = 3, .revision = 1};
```
The oldest release this library supports: 3.3a. Patch letters count, so 3.3 is below it, as is every development build or release candidate of 3.3.

<a id="libtmux-version-hpp-free-symbols-kminimumsupportedtext"></a>
#### `kMinimumSupportedText`

```cpp
inline constexpr std::string_view kMinimumSupportedText{"3.3a"};
```
The floor as the messages name it; `parse_version` reads it back as `kMinimumSupported`.

<a id="libtmux-version-hpp-free-symbols-is-supported"></a>
#### `is_supported`

```cpp
[[nodiscard]] constexpr bool is_supported(const Version& version) noexcept;
```

<a id="libtmux-version-hpp-free-symbols-library-version"></a>
#### `library_version`

```cpp
[[nodiscard]] std::string_view library_version() noexcept;
```
This package's own version, not tmux's.

<a id="libtmux-version-hpp-free-symbols-libtmux-version-major"></a>
#### `LIBTMUX_VERSION_MAJOR`

```cpp
#define LIBTMUX_VERSION_MAJOR 0
```
The same version, available to the preprocessor.  `library_version()` answers what was linked; these answer what was compiled against, which is the question a consumer has to ask before using something that may not exist yet:  `#if LIBTMUX_VERSION_MAJOR > 0 || LIBTMUX_VERSION_MINOR >= 2`  Written here rather than generated into the build directory, so that `include/libtmux/` stays self-contained for anyone reading or vendoring it without CMake. A test compares `LIBTMUX_VERSION_STRING` against `library_version()`, which the build takes from the `VERSION` file, so the two cannot drift apart unnoticed.

<a id="libtmux-version-hpp-free-symbols-libtmux-version-minor"></a>
#### `LIBTMUX_VERSION_MINOR`

```cpp
#define LIBTMUX_VERSION_MINOR 2
```

<a id="libtmux-version-hpp-free-symbols-libtmux-version-patch"></a>
#### `LIBTMUX_VERSION_PATCH`

```cpp
#define LIBTMUX_VERSION_PATCH 0
```

<a id="libtmux-version-hpp-free-symbols-libtmux-version-string"></a>
#### `LIBTMUX_VERSION_STRING`

```cpp
#define LIBTMUX_VERSION_STRING "0.2.0"
```

<a id="libtmux-lowering-hpp"></a>
## `libtmux/lowering.hpp`

Walk a FilterExpr and hand its shape to a caller-supplied sink.  The core stays dependency-free by never naming a serialization library: the sink is whatever the caller passes, so a JSON integration lives entirely outside this header. The same walk is what a future tmux `-f` compiler will use, which is why the node keeps its field name rather than only its accessor.

**Symbols:**

- [`Free symbols`](#libtmux-lowering-hpp-free-symbols)
  - [`name_of`](#libtmux-lowering-hpp-free-symbols-name-of)
  - [`name_of`](#libtmux-lowering-hpp-free-symbols-name-of-2)
  - [`replay`](#libtmux-lowering-hpp-free-symbols-replay)
  - [`lower`](#libtmux-lowering-hpp-free-symbols-lower)

<a id="libtmux-lowering-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-lowering-hpp-free-symbols-name-of"></a>
#### `name_of`

```cpp
[[nodiscard]] constexpr std::string_view name_of(StringOp op) noexcept;
```

<a id="libtmux-lowering-hpp-free-symbols-name-of-2"></a>
#### `name_of`

```cpp
[[nodiscard]] constexpr std::string_view name_of(NumberOp op) noexcept;
```

<a id="libtmux-lowering-hpp-free-symbols-replay"></a>
#### `replay`

```cpp
template <typename Sink> void replay(const LoweredExpression& nodes, Sink& sink);
```
Replay an already-lowered child into a sink.

<a id="libtmux-lowering-hpp-free-symbols-lower"></a>
#### `lower`

```cpp
template <typename Entity, typename Sink> void lower(const FilterExpr<Entity>& expr, Sink& sink);
```
A sink receives one call per node in prefix order. Groups and negations are bracketed by begin/end so a sink never has to count operands itself.

<a id="libtmux-lowered-node-hpp"></a>
## `libtmux/lowered_node.hpp`

One node of a lowered expression.  Lowering flattens an expression into a sequence a caller can serialize or compile without knowing the entity type it came from. That erasure is what lets a relation keep its child: the child compares a different entity, so it cannot live in the parent's variant, but its lowered form can.

**Symbols:**

- [`LoweredNode`](#libtmux-lowered-node-hpp-lowerednode)
  - [`LoweredNode::kind`](#libtmux-lowered-node-hpp-lowerednode-kind)
  - [`LoweredNode::name`](#libtmux-lowered-node-hpp-lowerednode-name)
  - [`LoweredNode::op`](#libtmux-lowered-node-hpp-lowerednode-op)
  - [`LoweredNode::operand`](#libtmux-lowered-node-hpp-lowerednode-operand)
  - [`LoweredNode::number`](#libtmux-lowered-node-hpp-lowerednode-number)
  - [`LoweredNode::conjunction`](#libtmux-lowered-node-hpp-lowerednode-conjunction)
  - [`LoweredNode::expected`](#libtmux-lowered-node-hpp-lowerednode-expected)
  - [`LoweredNode::quantifier`](#libtmux-lowered-node-hpp-lowerednode-quantifier)
- [`LoweredNode::Kind`](#libtmux-lowered-node-hpp-lowerednode-kind-2)
  - [`LoweredNode::Kind::string_test`](#libtmux-lowered-node-hpp-lowerednode-kind-string-test)
  - [`LoweredNode::Kind::bool_test`](#libtmux-lowered-node-hpp-lowerednode-kind-bool-test)
  - [`LoweredNode::Kind::number_test`](#libtmux-lowered-node-hpp-lowerednode-kind-number-test)
  - [`LoweredNode::Kind::begin_group`](#libtmux-lowered-node-hpp-lowerednode-kind-begin-group)
  - [`LoweredNode::Kind::end_group`](#libtmux-lowered-node-hpp-lowerednode-kind-end-group)
  - [`LoweredNode::Kind::begin_negation`](#libtmux-lowered-node-hpp-lowerednode-kind-begin-negation)
  - [`LoweredNode::Kind::end_negation`](#libtmux-lowered-node-hpp-lowerednode-kind-end-negation)
  - [`LoweredNode::Kind::begin_relation`](#libtmux-lowered-node-hpp-lowerednode-kind-begin-relation)
  - [`LoweredNode::Kind::end_relation`](#libtmux-lowered-node-hpp-lowerednode-kind-end-relation)
- [`NodeCollector`](#libtmux-lowered-node-hpp-nodecollector)
  - [`NodeCollector::string_test`](#libtmux-lowered-node-hpp-nodecollector-string-test)
  - [`NodeCollector::bool_test`](#libtmux-lowered-node-hpp-nodecollector-bool-test)
  - [`NodeCollector::number_test`](#libtmux-lowered-node-hpp-nodecollector-number-test)
  - [`NodeCollector::begin_group`](#libtmux-lowered-node-hpp-nodecollector-begin-group)
  - [`NodeCollector::end_group`](#libtmux-lowered-node-hpp-nodecollector-end-group)
  - [`NodeCollector::begin_negation`](#libtmux-lowered-node-hpp-nodecollector-begin-negation)
  - [`NodeCollector::end_negation`](#libtmux-lowered-node-hpp-nodecollector-end-negation)
  - [`NodeCollector::begin_relation`](#libtmux-lowered-node-hpp-nodecollector-begin-relation)
  - [`NodeCollector::end_relation`](#libtmux-lowered-node-hpp-nodecollector-end-relation)
  - [`NodeCollector::nodes`](#libtmux-lowered-node-hpp-nodecollector-nodes)
  - [`NodeCollector::take`](#libtmux-lowered-node-hpp-nodecollector-take)
- [`Free symbols`](#libtmux-lowered-node-hpp-free-symbols)
  - [`LoweredExpression`](#libtmux-lowered-node-hpp-free-symbols-loweredexpression)

<a id="libtmux-lowered-node-hpp-lowerednode"></a>
### `LoweredNode`

One node of a filter after it has been reduced to what tmux's `-f` format language can express.

```cpp
struct LoweredNode;
```

<a id="libtmux-lowered-node-hpp-lowerednode-kind"></a>
#### `LoweredNode::kind`

```cpp
Kind kind{Kind::string_test};
```

<a id="libtmux-lowered-node-hpp-lowerednode-name"></a>
#### `LoweredNode::name`

```cpp
std::string name;
```
Field name for a test, relation name for a relation, empty otherwise.

<a id="libtmux-lowered-node-hpp-lowerednode-op"></a>
#### `LoweredNode::op`

```cpp
std::string op;
```

<a id="libtmux-lowered-node-hpp-lowerednode-operand"></a>
#### `LoweredNode::operand`

```cpp
std::string operand;
```

<a id="libtmux-lowered-node-hpp-lowerednode-number"></a>
#### `LoweredNode::number`

```cpp
long long number{};
```
The value a number_test compares against, kept as a number so a future tmux `-f` compiler does not have to parse it back out of the operand.

<a id="libtmux-lowered-node-hpp-lowerednode-conjunction"></a>
#### `LoweredNode::conjunction`

```cpp
bool conjunction{};
```

<a id="libtmux-lowered-node-hpp-lowerednode-expected"></a>
#### `LoweredNode::expected`

```cpp
bool expected{};
```

<a id="libtmux-lowered-node-hpp-lowerednode-quantifier"></a>
#### `LoweredNode::quantifier`

```cpp
int quantifier{};
```

<a id="libtmux-lowered-node-hpp-lowerednode-kind-2"></a>
### `LoweredNode::Kind`

```cpp
enum class Kind : std::uint8_t;
```

<a id="libtmux-lowered-node-hpp-lowerednode-kind-string-test"></a>
#### `LoweredNode::Kind::string_test` — `string_test,`

<a id="libtmux-lowered-node-hpp-lowerednode-kind-bool-test"></a>
#### `LoweredNode::Kind::bool_test` — `bool_test,`

<a id="libtmux-lowered-node-hpp-lowerednode-kind-number-test"></a>
#### `LoweredNode::Kind::number_test` — `number_test,`

<a id="libtmux-lowered-node-hpp-lowerednode-kind-begin-group"></a>
#### `LoweredNode::Kind::begin_group` — `begin_group,`

<a id="libtmux-lowered-node-hpp-lowerednode-kind-end-group"></a>
#### `LoweredNode::Kind::end_group` — `end_group,`

<a id="libtmux-lowered-node-hpp-lowerednode-kind-begin-negation"></a>
#### `LoweredNode::Kind::begin_negation` — `begin_negation,`

<a id="libtmux-lowered-node-hpp-lowerednode-kind-end-negation"></a>
#### `LoweredNode::Kind::end_negation` — `end_negation,`

<a id="libtmux-lowered-node-hpp-lowerednode-kind-begin-relation"></a>
#### `LoweredNode::Kind::begin_relation` — `begin_relation,`

<a id="libtmux-lowered-node-hpp-lowerednode-kind-end-relation"></a>
#### `LoweredNode::Kind::end_relation` — `end_relation,`

<a id="libtmux-lowered-node-hpp-nodecollector"></a>
### `NodeCollector`

Collects a lowered expression. This is the sink the relation builders use to capture their child, and it is a plain value so the result is copyable. Builds the flat node list a lowered expression is, keeping the indices stable so a parent can reference a child it has not finished emitting.

```cpp
class NodeCollector;
```

<a id="libtmux-lowered-node-hpp-nodecollector-string-test"></a>
#### `NodeCollector::string_test`

```cpp
void string_test(std::string_view field, std::string_view op, std::string_view operand);
```

<a id="libtmux-lowered-node-hpp-nodecollector-bool-test"></a>
#### `NodeCollector::bool_test`

```cpp
void bool_test(std::string_view field, bool expected);
```

<a id="libtmux-lowered-node-hpp-nodecollector-number-test"></a>
#### `NodeCollector::number_test`

```cpp
void number_test(std::string_view field, std::string_view op, long long operand);
```

<a id="libtmux-lowered-node-hpp-nodecollector-begin-group"></a>
#### `NodeCollector::begin_group`

```cpp
void begin_group(bool conjunction);
```

<a id="libtmux-lowered-node-hpp-nodecollector-end-group"></a>
#### `NodeCollector::end_group`

```cpp
void end_group();
```

<a id="libtmux-lowered-node-hpp-nodecollector-begin-negation"></a>
#### `NodeCollector::begin_negation`

```cpp
void begin_negation();
```

<a id="libtmux-lowered-node-hpp-nodecollector-end-negation"></a>
#### `NodeCollector::end_negation`

```cpp
void end_negation();
```

<a id="libtmux-lowered-node-hpp-nodecollector-begin-relation"></a>
#### `NodeCollector::begin_relation`

```cpp
void begin_relation(std::string_view name, int quantifier);
```

<a id="libtmux-lowered-node-hpp-nodecollector-end-relation"></a>
#### `NodeCollector::end_relation`

```cpp
void end_relation();
```

<a id="libtmux-lowered-node-hpp-nodecollector-nodes"></a>
#### `NodeCollector::nodes`

```cpp
[[nodiscard]] const LoweredExpression& nodes() const noexcept;
```

<a id="libtmux-lowered-node-hpp-nodecollector-take"></a>
#### `NodeCollector::take`

```cpp
[[nodiscard]] LoweredExpression take() noexcept;
```

<a id="libtmux-lowered-node-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-lowered-node-hpp-free-symbols-loweredexpression"></a>
#### `LoweredExpression`

```cpp
using LoweredExpression = std::vector<LoweredNode>;
```
A whole lowered filter, flat: children are referenced by index rather than owned, so the vector can be walked without recursion.

<a id="libtmux-legacy-lookup-hpp"></a>
## `libtmux/legacy_lookup.hpp`

Edge parser for the Python `field__lookup=value` spelling.  This exists so a caller migrating from Python libtmux can hand a recorded filter string straight across. It is deliberately an edge: it produces the same FilterExpr the typed fields produce, so nothing downstream knows a string was ever involved, and the typed spelling stays the only way to write a new filter.

**Symbols:**

- [`LookupParseError`](#libtmux-legacy-lookup-hpp-lookupparseerror)
  - [`LookupParseError::missing_value`](#libtmux-legacy-lookup-hpp-lookupparseerror-missing-value)
  - [`LookupParseError::unknown_field`](#libtmux-legacy-lookup-hpp-lookupparseerror-unknown-field)
  - [`LookupParseError::unknown_lookup`](#libtmux-legacy-lookup-hpp-lookupparseerror-unknown-lookup)
- [`Free symbols`](#libtmux-legacy-lookup-hpp-free-symbols)
  - [`lookup_of`](#libtmux-legacy-lookup-hpp-free-symbols-lookup-of)
  - [`parse_lookup`](#libtmux-legacy-lookup-hpp-free-symbols-parse-lookup)

<a id="libtmux-legacy-lookup-hpp-lookupparseerror"></a>
### `LookupParseError`

Why a legacy lookup string could not be read.

```cpp
enum class LookupParseError : std::uint8_t;
```

<a id="libtmux-legacy-lookup-hpp-lookupparseerror-missing-value"></a>
#### `LookupParseError::missing_value` — `missing_value,`

<a id="libtmux-legacy-lookup-hpp-lookupparseerror-unknown-field"></a>
#### `LookupParseError::unknown_field` — `unknown_field,`

<a id="libtmux-legacy-lookup-hpp-lookupparseerror-unknown-lookup"></a>
#### `LookupParseError::unknown_lookup` — `unknown_lookup,`

<a id="libtmux-legacy-lookup-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-legacy-lookup-hpp-free-symbols-lookup-of"></a>
#### `lookup_of`

```cpp
[[nodiscard]] inline expected<StringOp, LookupParseError> lookup_of(std::string_view name);
```
`eq` is the implicit lookup, matching Python's bare `field=value`. An empty name reaches here only from a key that carried no separator at all; a key ending in one is refused before this is asked.

<a id="libtmux-legacy-lookup-hpp-free-symbols-parse-lookup"></a>
#### `parse_lookup`

```cpp
template <typename Entity> [[nodiscard]] expected<FilterExpr<Entity>, LookupParseError> parse_lookup(std::string_view term, std::span<const StringFieldHandle<Entity>> fields);
```
Parse one `field[__lookup]=value` term against a caller-supplied field table.  The value is taken verbatim after the first `=`, so a value containing `=` or `__` survives unchanged; only the key is split.

<a id="libtmux-expected-hpp"></a>
## `libtmux/expected.hpp`

The one C++23 library facility this package's public surface needs.  Recoverable failure is reported by value, not by exception, which means `std::expected`. That type arrived in C++23, so a toolchain shipping a C++20 standard library cannot provide it. Rather than fork the API, the C++20 build substitutes the reference implementation the standard type was modelled on.  Callers write `libtmux::expected` and never name either underlying type, so the same source compiles under both.

**Symbols:**

- [`Free symbols`](#libtmux-expected-hpp-free-symbols)
  - [`expected`](#libtmux-expected-hpp-free-symbols-expected)
  - [`expected`](#libtmux-expected-hpp-free-symbols-expected-2)
  - [`unexpected_t`](#libtmux-expected-hpp-free-symbols-unexpected-t)
  - [`unexpected_t`](#libtmux-expected-hpp-free-symbols-unexpected-t-2)
  - [`bad_expected_access`](#libtmux-expected-hpp-free-symbols-bad-expected-access)
  - [`bad_expected_access`](#libtmux-expected-hpp-free-symbols-bad-expected-access-2)
  - [`unexpected`](#libtmux-expected-hpp-free-symbols-unexpected)

<a id="libtmux-expected-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-expected-hpp-free-symbols-expected"></a>
#### `expected`

```cpp
template <typename Value, typename Error> using expected = tl::expected<Value, Error>;
```
Available when `defined(LIBTMUX_USE_TL_EXPECTED)`.
A value or the reason there is not one.  `std::expected` where the standard library has it, and a drop-in otherwise, so a caller writes the same code either way. Nothing in this library throws to report a tmux failure.

<a id="libtmux-expected-hpp-free-symbols-expected-2"></a>
#### `expected`

```cpp
template <typename Value, typename Error> using expected = std::expected<Value, Error>;
```
Available when `!(defined(LIBTMUX_USE_TL_EXPECTED))`.
A value or the reason there is not one.  `std::expected` where the standard library has it, and a drop-in otherwise, so a caller writes the same code either way. Nothing in this library throws to report a tmux failure.

<a id="libtmux-expected-hpp-free-symbols-unexpected-t"></a>
#### `unexpected_t`

```cpp
template <typename Error> using unexpected_t = tl::unexpected<Error>;
```
Available when `defined(LIBTMUX_USE_TL_EXPECTED)`.
The error side of `expected`, named for the rare declaration that has to spell it. Returning one is how a function reports a failure.

<a id="libtmux-expected-hpp-free-symbols-unexpected-t-2"></a>
#### `unexpected_t`

```cpp
template <typename Error> using unexpected_t = std::unexpected<Error>;
```
Available when `!(defined(LIBTMUX_USE_TL_EXPECTED))`.
The error side of `expected`, named for the rare declaration that has to spell it. Returning one is how a function reports a failure.

<a id="libtmux-expected-hpp-free-symbols-bad-expected-access"></a>
#### `bad_expected_access`

```cpp
template <typename Error> using bad_expected_access = tl::bad_expected_access<Error>;
```
Available when `defined(LIBTMUX_USE_TL_EXPECTED)`.

<a id="libtmux-expected-hpp-free-symbols-bad-expected-access-2"></a>
#### `bad_expected_access`

```cpp
template <typename Error> using bad_expected_access = std::bad_expected_access<Error>;
```
Available when `!(defined(LIBTMUX_USE_TL_EXPECTED))`.

<a id="libtmux-expected-hpp-free-symbols-unexpected"></a>
#### `unexpected`

```cpp
template <typename Error> [[nodiscard]] constexpr auto unexpected(Error&& error);
```
A factory rather than an alias: an alias template cannot deduce its argument, so `unexpected(error)` would stop compiling at every call site.

<a id="libtmux-abi-hpp"></a>
## `libtmux/abi.hpp`

Binary identity.  The C++20 and C++23 builds are not ABI-compatible: every type that carries a result differs in layout because the underlying expected differs. Linking objects from both produces a program that appears to build and then reads the wrong bytes.  An inline namespace whose name encodes the ABI revision and expected choice makes incompatibility a link error. Callers still write `libtmux::Server`; the namespace is inline in source and decisive in the mangled name.

**Symbols:**

- [`Free symbols`](#libtmux-abi-hpp-free-symbols)
  - [`LIBTMUX_ABI_NAMESPACE`](#libtmux-abi-hpp-free-symbols-libtmux-abi-namespace)
  - [`LIBTMUX_ABI_NAMESPACE`](#libtmux-abi-hpp-free-symbols-libtmux-abi-namespace-2)
  - [`LIBTMUX_DELETED`](#libtmux-abi-hpp-free-symbols-libtmux-deleted)
  - [`LIBTMUX_DELETED`](#libtmux-abi-hpp-free-symbols-libtmux-deleted-2)
  - [`LIBTMUX_LIFETIMEBOUND`](#libtmux-abi-hpp-free-symbols-libtmux-lifetimebound)
  - [`LIBTMUX_LIFETIMEBOUND`](#libtmux-abi-hpp-free-symbols-libtmux-lifetimebound-2)
  - [`LIBTMUX_LIFETIMEBOUND`](#libtmux-abi-hpp-free-symbols-libtmux-lifetimebound-3)
  - [`LIBTMUX_NAMESPACE_BEGIN`](#libtmux-abi-hpp-free-symbols-libtmux-namespace-begin)
  - [`LIBTMUX_TEST_NAMESPACE_BEGIN`](#libtmux-abi-hpp-free-symbols-libtmux-test-namespace-begin)

<a id="libtmux-abi-hpp-free-symbols"></a>
### `Free symbols`

<a id="libtmux-abi-hpp-free-symbols-libtmux-abi-namespace"></a>
#### `LIBTMUX_ABI_NAMESPACE`

```cpp
#define LIBTMUX_ABI_NAMESPACE v4_cxx20
```
Available when `defined(LIBTMUX_USE_TL_EXPECTED)`.

<a id="libtmux-abi-hpp-free-symbols-libtmux-abi-namespace-2"></a>
#### `LIBTMUX_ABI_NAMESPACE`

```cpp
#define LIBTMUX_ABI_NAMESPACE v4_cxx23
```
Available when `!(defined(LIBTMUX_USE_TL_EXPECTED))`.

<a id="libtmux-abi-hpp-free-symbols-libtmux-deleted"></a>
#### `LIBTMUX_DELETED`

```cpp
#define LIBTMUX_DELETED(reason) delete (reason)
```
Available when `__cplusplus > 202302L && defined(__cpp_deleted_function)`.

<a id="libtmux-abi-hpp-free-symbols-libtmux-deleted-2"></a>
#### `LIBTMUX_DELETED`

```cpp
#define LIBTMUX_DELETED(reason) delete
```
Available when `!(__cplusplus > 202302L && defined(__cpp_deleted_function))`.

<a id="libtmux-abi-hpp-free-symbols-libtmux-lifetimebound"></a>
#### `LIBTMUX_LIFETIMEBOUND`

```cpp
#define LIBTMUX_LIFETIMEBOUND [[clang::lifetimebound]]
```
Available when `defined(__has_cpp_attribute) and __has_cpp_attribute(clang::lifetimebound)`.

<a id="libtmux-abi-hpp-free-symbols-libtmux-lifetimebound-2"></a>
#### `LIBTMUX_LIFETIMEBOUND`

```cpp
#define LIBTMUX_LIFETIMEBOUND
```
Available when `defined(__has_cpp_attribute) and !(__has_cpp_attribute(clang::lifetimebound))`.

<a id="libtmux-abi-hpp-free-symbols-libtmux-lifetimebound-3"></a>
#### `LIBTMUX_LIFETIMEBOUND`

```cpp
#define LIBTMUX_LIFETIMEBOUND
```
Available when `!(defined(__has_cpp_attribute))`.

<a id="libtmux-abi-hpp-free-symbols-libtmux-namespace-begin"></a>
#### `LIBTMUX_NAMESPACE_BEGIN`

```cpp
#define LIBTMUX_NAMESPACE_BEGIN                                                        \
namespace libtmux {                                                                  \
inline namespace LIBTMUX_ABI_NAMESPACE {
```

<a id="libtmux-abi-hpp-free-symbols-libtmux-test-namespace-begin"></a>
#### `LIBTMUX_TEST_NAMESPACE_BEGIN`

```cpp
#define LIBTMUX_TEST_NAMESPACE_BEGIN                                                   \
namespace libtmux::test {                                                            \
inline namespace LIBTMUX_ABI_NAMESPACE {
```
