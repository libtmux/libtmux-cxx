# Owning tmux resources

`own_server` starts a daemon and its first session at the selected endpoint.
It refuses a daemon already running there. Use a fresh private socket directory
when the program needs its own server. `own_session`, `own_window` and
`own_pane` create a resource under an existing parent. Each returns a move-only
owner. Call `close()` to inspect
cleanup immediately, or retain `cleanup()` to read the result after scope exit.
These operations use the POSIX subprocess backend. Other backends return
`FailureKind::unsupported` before dispatch.

## A private server

This [program](../examples/08-lifecycle.cpp) starts its own server, creates
and reuses a window, adopts a pane it just split, and closes the server.

<!-- cpp-file: examples/08-lifecycle.cpp -->

```cpp
#include <filesystem>
#include <iostream>

#include <stdlib.h>

#include <libtmux/libtmux.hpp>

namespace {

libtmux::CommandFailure report(const libtmux::LifecycleFailure& failure) {
  if (failure.rollback) {
    std::cerr << "rollback: " << failure.rollback->diagnostic << '\n';
  }
  return failure.primary;
}

int run(const std::filesystem::path& directory) {
  const auto startable = libtmux::Server::startable_at_socket_path(
      directory / "tmux.sock", std::filesystem::path{"/dev/null"});
  if (!startable) {
    std::cerr << startable.error().diagnostic << '\n';
    return 1;
  }
  auto server =
      libtmux::own_server(*startable, {.name = "demo", .shell_command = "exec sh"});
  if (!server) {
    std::cerr << report(server.error()).diagnostic << '\n';
    return 1;
  }
  const auto result = libtmux::with_owned(
      *server,
      [&](const libtmux::Server& value)
          -> libtmux::expected<void, libtmux::CommandFailure> {
        const auto session = value.session("demo");
        if (!session) {
          return libtmux::unexpected(session.error());
        }
        auto build = libtmux::find_or_create_window(*session, {.name = "build"});
        if (!build) {
          return libtmux::unexpected(report(build.error()));
        }
        auto reused = libtmux::find_or_create_window(*session, {.name = "build"});
        if (!reused) {
          return libtmux::unexpected(report(reused.error()));
        }
        std::cout << "window created=" << build->created()
                  << " reused=" << !reused->created() << '\n';

        const auto first = build->value.active_pane();
        if (!first) {
          return libtmux::unexpected(first.error());
        }
        const auto borrowed = first->split();
        if (!borrowed) {
          return libtmux::unexpected(borrowed.error());
        }
        auto adopted = libtmux::adopt(*borrowed);
        if (!adopted) {
          return libtmux::unexpected(report(adopted.error()));
        }
        if (auto closed = adopted->close(); !closed) {
          return closed;
        }
        std::cout << "adopted pane cleaned=" << adopted->cleanup().report().complete
                  << '\n';

        const auto discovery = libtmux::discover_servers(
            {.roots = {directory}, .configured_roots = false});
        if (!discovery) {
          return libtmux::unexpected(discovery.error());
        }
        std::cout << discovery->servers.size()
                  << " server(s) in the selected directory\n";
        for (const auto& diagnostic : discovery->diagnostics) {
          if (diagnostic.failure) {
            std::cerr << diagnostic.path << ": " << diagnostic.failure->diagnostic
                      << '\n';
          }
        }
        if (build->owner) {
          return build->owner->close();
        }
        return {};
      });
  if (result.body_failure) {
    std::cerr << result.body_failure->diagnostic << '\n';
  }
  if (result.cleanup.failure) {
    std::cerr << "server cleanup: " << result.cleanup.failure->diagnostic << '\n';
  }
  if (result.body_exception || result.cleanup.exception) {
    std::cerr << "body or cleanup threw\n";
  }
  return result.ok() ? 0 : 1;
}

} // namespace

int main() {
  auto pattern = (std::filesystem::temp_directory_path() / "lt-life-XXXXXX").string();
  if (::mkdtemp(pattern.data()) == nullptr) {
    std::cerr << "could not create a private socket directory\n";
    return 1;
  }
  const std::filesystem::path directory{pattern};
  const int status = run(directory);
  std::error_code error;
  if (status == 0) {
    std::filesystem::remove_all(directory, error);
  } else {
    std::filesystem::remove(directory, error);
  }
  if (error) {
    std::cerr << directory << ": " << error.message() << '\n';
    return 1;
  }
  return status;
}
```

## Taking ownership of existing objects

Call `adopt(server)`, `adopt(session)`, `adopt(window)` or `adopt(pane)` to
accept destruction responsibility. `adopt` returns `expected<Owned<T>,
LifecycleFailure>` and sends no creation command. Reading or copying a borrowed
value does not destroy it at scope exit. The program above adopts the `Pane`
returned by `split()`.

Each owner retains the server's private hard-link route, daemon PID, start time,
generation token and exact object ID. A renamed session or moved pane keeps that
ID. A window owner destroys the window, its links and panes. Server adoption
destroys the entire accepted daemon; use an explicitly disposable endpoint for
that operation.

Adoption initializes the reserved server option `@libtmux_owner_generation` when
it is absent. An existing value must contain exactly 32 ASCII hexadecimal
characters. The owner retains a valid value and refuses an empty or malformed
one. Do not shadow or change this option. Cleanup checks the accepted identity
inside the daemon executing the destructive command.

## Finding running tmux servers

`discover_servers(DiscoveryOptions)` scans the supplied directories without
recursion. With `configured_roots=true`, it also considers the captured nonempty
`TMUX_TMPDIR/tmux-<uid>` and `/tmp/tmux-<uid>`. The example passes the selected
server's parent directory and disables additional roots, so its output describes
that directory.

The defaults bound discovery to 16 roots, 256 directory entries, 64 probes, a
two-second elapsed budget and 100 milliseconds per probe. `servers` contains
successful socket paths and daemon identities. `diagnostics` records opened or
inaccessible roots, duplicate roots and sockets, non-sockets, failed probes and
limits; `truncated` distinguishes a stopped search from a complete scan.
Symlinks follow filesystem semantics, including `symlink/..`. Duplicate roots
consume the root bound. Probes use a command that cannot start a daemon. A
blocked filesystem metadata call can exceed the elapsed budget.

## Find or create

`find_or_create_server(startable, first_session)` reuses the one daemon at that
endpoint or starts one through the supplied startable handle. A random inherited
startup nonce proves which caller started it. If another client wins startup,
cleanup may remove this call's new session but never claims its daemon.

`find_or_create_session(server, creation)` matches the exact session name.
`find_or_create_window(session, creation)` matches a window name within that
session. `find_or_create_pane(window, key, creation)` matches the nonempty
application key in `@libtmux_pane_key` within that window. Window names and pane
keys can match multiple objects; those calls return a validation failure. tmux
enforces unique session names, and an endpoint addresses one daemon.

Each result exposes `value`, `created()` and an optional `owner`. Reuse remains
borrowed. A created owner lives as long as the result unless the caller moves it
elsewhere. The library serializes these calls within this process, even across
separate handles. Cancellation and timeout apply while waiting for that
reservation. Other tmux clients can change state during the operation; this is
not a transaction across processes. Observer reentry returns `overloaded`
instead of waiting for its own acquisition.

## Cleanup at scope exit

`Owned<T>` is move-only. Its destructor attempts cleanup without throwing. Call
`close()` for a checked result, or retain `cleanup()` before scope exit to
inspect the latest attempt and retry. A successful close is idempotent. A failed
close remains incomplete. `CleanupHandle::report()` records completion, an
in-progress attempt, the attempt count, a command failure or an exception.
Copies of the handle share the result; destroying the handle itself performs no
cleanup.

`with_owned(owner, body)` runs an expected-style body, catches an exception from
it and attempts checked cleanup. `OwnedScopeResult` retains `body_failure`,
`body_exception` and the cleanup report separately. The program above prints the
body and cleanup diagnostics and returns a failure status if either operation
fails. Command observers run without lifecycle mutexes held; inspecting a
cleanup report is supported, and recursively closing the same active owner
returns `overloaded`.

`LifecycleOptions` supplies acquisition and cleanup timeouts. Its cancellation
predicate must be nonthrowing and thread-safe; an atomic flag works on both
supported standard-library lanes, and a caller can bind `std::stop_token` where
their standard library supplies it. Cleanup uses a separate timeout and ignores
acquisition cancellation. C++23 uses `std::expected`; the C++20 build retains
its existing `tl::expected` configuration.

Owned creation prints an ASCII receipt from the creating daemon, retains it
before interpreting command failure, then constructs the returned snapshot. A
valid receipt allows rollback after a command refusal, timeout, cancellation or
snapshot failure. `LifecycleFailure` retains the primary error, optional
rollback error, receipt and exception. Its `cleanup` handle retains the
daemon-bound transport, records the rollback attempt and lets you retry after
resolving a cleanup failure. Without a complete receipt, `uncertain` marks an
unknown dispatch result; the library does not guess an object from its name.
Allocation failure and process termination can still interrupt acquisition; an
external test runner must retain its own daemon responsibility.

An ownership refusal can accompany a command failure. If a creation receipt
contradicts the accepted daemon identity, or server startup reaches a daemon
started by another client, `primary` describes that ownership problem and
`command_failure` retains the captured command's original kind, delivery status,
exit code and diagnostic. `exception` retains the original observer exception. A
contradictory receipt sets `uncertain`, retains the receipt and grants no
cleanup handle. A foreign startup permits rollback of this call's new session;
the existing daemon and its other sessions remain borrowed. `command_failure` is
empty when neither the command nor its observer failed. On other failure paths,
the captured command failure remains in `primary`.

## Selecting an endpoint

`Server::at_default()` and `Server::startable_at_default()` honour
`LIBTMUX_SOCKET_PATH`, then `LIBTMUX_SOCKET`. Empty or whitespace-only
values count as unset. With neither set, the handle selects the endpoint a
bare tmux client would reach. An explicit socket factory selects its argument.
The POSIX handle retains the selected route so later environment changes
cannot redirect its cleanup.

An ordinary tmux command can use a short relative `-S` path even in a deep
working directory. To start an owned server, choose a socket whose absolute
path fits the Unix socket address. The owner passes that path to tmux so it
can identify the daemon it started.

`ExecutionPolicy::child_environment` supplies the complete environment for a
subprocess handle. `ConnectionOptions::child_environment` supplies one for a
control client. Without an override the handle captures its environment at
construction. After selecting the endpoint, POSIX child launches clear `TMUX`
and `TMUX_PANE`. The tmux server's own stored environment is a separate API.

## Borrowing a server for an example

The [selected-server example](../examples/07-default.cpp) requires
`--use-selected-server` and a nonblank `LIBTMUX_SOCKET_PATH` or `LIBTMUX_SOCKET`.
It creates and cleans up its own session and leaves the borrowed daemon running.
Its tests lend it a private `ScopedTmuxServer`. A fixture whose teardown cannot
observe process exit retains its directory and records the failure.

A C++ scope guard runs on normal scope exit and during stack unwinding.
After abrupt process termination, recovery belongs to the caller or the
external supervisor that owns the daemon.
