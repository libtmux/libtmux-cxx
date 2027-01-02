# Compatibility

The tmux releases the library accepts, how it refuses the rest, and what it
cannot promise. The [README](../README.md#support-and-status) keeps the floor;
this page holds the rest.

## The floor

tmux 3.3a and newer. The floor is the complete release: tmux 3.3 is below it.
[`Version`][ref-version] orders releases correctly: `3.7 < 3.7a < 3.7b`, and `next-X.Y` and
`X.Y-rcN` precede `X.Y`. CI tests the oldest and newest released tmux, 3.3a
and 3.8, on every pull request and master change. A release builds and tests
pinned compatibility cells from 3.3a through 3.8, plus `master`.

tmux release candidates are not supported: a feature can require one only until
its release ships, and a candidate such as `X.Y-rcN` parses and ranks below
`X.Y`. See
[Release candidates](https://libtmux.org/tmux/guides/tmux-support/#release-candidates).

## How a release is refused

A command is checked against the version of the daemon it reaches. The
first command to a server asks the daemon for its version without running a
hook, and a release below the floor, an unreadable version, `next-3.3a` and an
undated `master` are refused with `FailureKind::unsupported` before the command
has any effect. A tmux older than 3.2 cannot run that probe: a 3.0a daemon
answers "server version is too old for client", a 3.1c daemon prints the
`run-shell` usage, and a 3.1c or older client rejects `-N`. All three are
refused the same way, promptly, though those daemons keep the client's stdout
open after it exits. The message says to upgrade tmux and restart the server,
or stay on the previous libtmux release. Every later command to that daemon
carries a check that fails the whole command list if another daemon has taken
its place. `-V` and `-h` stay available below the floor as diagnostics and
authorise nothing, and `tmux_version()` reports a daemon from 3.2 up that is
below it. Cleanup of an endpoint that is already gone, `kill-server` included,
is a no-op. A program that launches tmux itself asks `Server::check_release()`
first, which refuses a release below the floor as the first command would and
sends nothing.

This assumes tmux's built-in commands keep their meaning: a `command-alias`
that redefines one of the commands the library uses to ask is outside what is
qualified.

## Optional features by release

A feature that needs a newer daemon says so, is refused before it has an
effect, and does not raise the floor for anything else. The daemon decides, not
the client executable.

| Feature | Daemon | Below it |
|---|---|---|
| Control mode: `Server::control`, `control_with_options`, `Connection::connect` | 3.7 | Refused with `ProtocolError`, naming 3.7, before any client attaches ([why](#control-mode)). Attach on 3.7 and newer, idle only |
| Control-backed Server: `Server::over_control` | 3.7 | Refused with `CommandFailure` (`FailureKind::unsupported`), naming 3.7, before any client attaches |
| `wait_for_text` streaming | 3.7 | Polls the pane; control mode is never tried |
| `Server::run_program` | 3.7 | `FailureKind::unsupported`, naming 3.7, before any pane is made ([why](#program-runs)) |
| `Buffer::remove`, a literal `delete-buffer -b` or `set-buffer -b -n`, the MCP `paste_text` staging buffer | 3.4 | `FailureKind::unsupported`, before any buffer is touched ([why](#named-buffers)) |
| `:` or `.` in session and window names, typed or literal | not exactly 3.7 | `FailureKind::validation`, before dispatch ([why](#names-with-a-colon-or-a-period)) |
| Mirrored `main-*` presets, typed or in a literal `select-layout` | 3.5 | `FailureKind::validation`, before dispatch |
| JSON layouts, typed or in a literal `select-layout` | 3.8 | `FailureKind::validation`, before dispatch |
| A layout string tmux cannot read, typed or literal | never sent | `FailureKind::validation` on every release, before dispatch ([why](#unreadable-layout-strings)) |
| A literal `refresh-client -l`, under any alias or unique prefix | 3.6a | `FailureKind::unsupported`, before dispatch; no typed call ([why](#clipboard-query)) |
| A literal `break-pane` without `-n`, through `Server::run`, a batch or `Connection::execute` | not exactly 3.7 | `FailureKind::validation`, in any spelling and in a `;` list; `Pane::break_out` names the window itself ([why](#break-pane)) |

The gates that have a machine-readable entry are in
[`capabilities.json`](../capabilities.json).

## What differs across the range

tmux does not answer identically across the range, and where it cannot the
library cannot either. Each of these is tested only from the release that
provides it:

| Needs | Capability |
|---|---|
| tmux 3.4 | `%message` delivered to an attached control client |
| tmux 3.4 | Notification-shaped command output kept in the block body |
| tmux 3.6 | The created-window report when breaking a window's only pane |
| tmux 3.8 | JSON saved layouts, `{"V":2,...` |

These tmux defects depend on the release or how tmux was built.

| Broken on | What tmux does |
|---|---|
| tmux 3.4 – 3.5 | Echoes a non-UTF-8 byte back as its octal escape rather than the byte |
| tmux 3.4 | Adds a backslash before `$` when an option value it printed is set again |
| Every release tested, often before 3.7 and rarely from it | Can leave the end of a program's output out of a pane it keeps, when the program exits right after writing ([why](#program-runs)) |
| 3.5 to 3.7c | The server can end, with every session, when a client is ended while a user's hook (such as `after-display-message`, `after-capture-pane`, `after-kill-pane`, or `command-error`) or a `run-shell` job still has to print to it or fails. This applies to every command sent while the caller's command timeout, cancellation, or process exit can end the client, including `Program::close` and `Program::terminate`. Plain calls that finish within the caller's limit do not end their client. |
| Unpatched tmux builds before 3.6 linked with `libutempter` | A pane can exit while `pane_dead_status` stays empty until another child exits. [Fixed upstream in tmux 3.6](https://github.com/tmux/tmux/commit/fa5f3cef3d651b0eb9abfa77fc37ccade81679b5). |

A split carrying a percentage is spelled `-l 25%` rather than the `-p 25` that
tmux 3.4 removed, so it works on every supported release. Python libtmux still
emits `-p`.

`Server::run_shell` does not capture the job's output, so the 3.3 to 3.4
`run-shell` stdout defect does not reach it.

## Why a feature is refused

The table above lists each optional feature and the release it needs. The
causes sit here, one per section.

### Control mode

Short-lived control attaches crash 3.2a and 3.6b servers. Control mode is
refused below 3.7, so no such attach is made, and `wait_for_text` polls there.
`Server::available(ServerFeature::control_mode)` reads the same release and
answers `false` below it. `ServerCapabilities::supports` never reads the
release, so it cannot say.

### Program runs

When tmux collects a program that has ended, it closes the pane's terminal. From
3.7 it first looks for output still unread there
([3.7](https://github.com/tmux/tmux/blob/3.7/window.c#L372-L384)). Through 3.6b
it looks only when the pane has a pipe open
([3.6b](https://github.com/tmux/tmux/blob/3.6b/window.c#L370-L384)), so a
program that writes a few thousand lines and exits often loses the last of them.
`Server::run_program` is refused there.

From 3.7 the loss is rare but not gone: output that has not reached the terminal
when tmux looks is still dropped. A program whose last output matters should stay
until `Program::capture` has read it. The exit status and signal are exact.

Runs of `seq 1 5000; exit 7` that lost the end, observed in local runs on one
busy machine (no reproducer script is checked into this repository):

| tmux | Lost the end |
|---|---|
| 3.3a | 28 of 60 |
| 3.5a | 48 of 60 |
| 3.6 | 41 of 60 |
| 3.6b | 114 of 120 |
| 3.7 | 13 of 460 |
| 3.7c | 6 of 400 |
| 3.8 | 4 of 400 |

tmux 3.8 and newer print no `#{pane_pid}` once a pane's terminal is closed, by
the end of its process or by the process itself
([3.8](https://github.com/tmux/tmux/blob/3.8/format.c#L2580-L2585)). There
`Program` tells a respawned pane by its command line, random mark, and
non-empty `pane_tty` (see `held_by()` in `src/program.cpp`), and
`Program::terminate` signals a program that closed its terminal only if `ps`
shows it as a child of the tmux server. The comment on `Program` lists the two
cases that cannot be told apart. `Program::close` removes the pane in those two
and otherwise leaves one that somebody respawned or emptied.

With `destroy-unattached on`, tmux destroys the detached session created for
the program before `Server::run_program` can claim it. The call fails cleanly
(`FailureKind::missing`) and leaves no pane.

### Named buffers

Below 3.4, `delete-buffer -b NAME` and `set-buffer -b NAME -n` act on the
newest buffer when `NAME` does not exist. Nothing crashes; the wrong buffer is
deleted or renamed.

### Names with a colon or a period

Exactly 3.7 refuses `:` and `.` in session and window names. On a private 3.7
socket, `new-session -d -s a.b` and `new-window -n a.b` answer "invalid session
name: a.b" and "invalid window name: a.b" and create nothing; `rename-window`
answers the same and changes nothing. The library refuses such a name first,
before dispatch.

### Unreadable layout strings

On tmux 3.3 and 3.3a, a layout string tmux cannot parse ends the server. 3.4
answers "invalid layout". The library refuses such a string before dispatch on
every release.

### Clipboard query

`refresh-client -l` with an attached client ends a 3.3a server at once when the
client's terminal has the `Ms` clipboard capability, such as `xterm-256color` or
`tmux-256color`, and a 3.4 to 3.6 server when the client leaves before its
terminal answers. 3.6a is the first release without the crash.

### Break pane

Exact tmux 3.7 tests the window name inverted, so a `break-pane` without `-n`
on a window with more than one pane ends the server, and a given name is
ignored. 3.7a fixes both ([`CHANGES`](https://github.com/tmux/tmux/blob/3.7a/CHANGES#L3),
[3.7 source](https://github.com/tmux/tmux/blob/3.7/cmd-break-pane.c#L117-L124)).
`Pane::break_out` names the window itself.

## Commands the checks do not read

A literal command is read the way tmux reads it: under its alias or any unique
prefix, and in each position of a `;` list. That holds for `Server::run`,
batches and chains, asynchronous submissions, `Server::over_control` and
`Connection::execute`.

A command carried inside a string that tmux parses itself is sent as written:
the body of `if-shell`, the argument of `run-shell -C`, a brace block, a hook, a
key binding or a sourced file. For example, `if-shell -F 1 'break-pane -d'`
passes the checks unchanged. The affected commands:

| Command | Releases | What happens |
|---|---|---|
| `break-pane` without `-n` | exactly 3.7 | The server exits; 3.7a fixes it |
| `select-layout` with an unparseable string | 3.3, 3.3a | The server exits; 3.4 answers "invalid layout" |
| `refresh-client -l` | below 3.6a, with an attached client | The server exits ([why](#clipboard-query)) |
| `delete-buffer -b NAME`, `set-buffer -b NAME -n` | below 3.4 | The wrong buffer is changed ([why](#named-buffers)) |
| `split-window -p` | exactly 3.4 | tmux answers "size missing"; nothing changes |
| `:` or `.` in a name | exactly 3.7 | tmux answers "invalid session name" or "invalid window name"; nothing changes |

The library does not refuse a raw `split-window -p`; typed splits send
`-l N%`. On exact 3.7, name every `break-pane`, nested or not, or upgrade to
3.7a. The [default `prefix !` binding](https://github.com/tmux/tmux/blob/3.7/key-bindings.c#L358)
is itself a nameless `break-pane`, which no library check can reach.

[ref-version]: https://libtmux.org/cxx/reference/libtmux-version/
