# Implementation

Nothing here is installed, and nothing here is a promise. The contract is
[`include/libtmux/`](../include/libtmux/README.md); this is what currently
satisfies it, and it is free to change.

```console
$ cmake --build --preset cxx-dev --target libtmux
```

## The transport seam

Concrete process and pipe ownership stays private. Everything that reaches
tmux goes through the backend interface, and the rest of the library is written
against that.

| File | Does |
|---|---|
| [`backend.hpp`](backend.hpp) | The seam itself — the only way anything here reaches tmux |
| [`backend.cpp`](backend.cpp) | The default backend: one process per command |
| `ControlExecutor`, in [`server.cpp`](server.cpp) | The other one: commands over held-open control connections, behind `Server::over_control` |
| [`process.hpp`](process.hpp), [`process.cpp`](process.cpp) | Spawning, timeouts, capture limits. The only file that knows what a pipe is |
| [`connection.cpp`](connection.cpp), [`connection_spawn.cpp`](connection_spawn.cpp) | The control client lifecycle, request writes, reply ownership, and POSIX child spawn helpers |
| [`notification_stream.cpp`](notification_stream.cpp) | One bounded notification log with independent consumer cursors |

Contract tests use a scripted executor to pin the argv an operation sends
without running tmux. Integration tests check behaviour against private real
servers. The seam also lets control mode supply a second implementation.

## The rest

| File | Does |
|---|---|
| [`entities.cpp`](entities.cpp), [`session.cpp`](session.cpp), [`window.cpp`](window.cpp), [`pane.cpp`](pane.cpp) | Shared entity helpers, buffer/client operations, and session/window/pane operations |
| [`server.cpp`](server.cpp), [`server_handles.cpp`](server_handles.cpp) | Listing, addressing, factories, sub-handles (`buffers`, `keys`, `environment`, `options`), and `ServerSnapshot` |
| [`async.cpp`](async.cpp), [`async_ledger.cpp`](async_ledger.cpp) | Asynchronous command runtime, operations, admission ledger, and leases |
| [`snapshot.cpp`](snapshot.cpp) | Parsing what tmux printed into the shared row store an entity indexes into |
| [`control.cpp`](control.cpp) | Control-mode types on the public side of the seam |
| [`version.cpp`](version.cpp) | Out of line so the package ships a compiled artifact, not headers alone |
| [`acquire.hpp`](acquire.hpp), [`transport_values.hpp`](transport_values.hpp) | Internal helpers, deliberately not installed |

## Things that look wrong and are not

**`snapshot.cpp` splits before decoding.** tmux formats are joined with `␞`
(U+241E), which can also appear in a value. Live listings escape that separator
and the escape marker before joining fields, then decode each field after
splitting, so a literal `␞` in a window name survives the round trip.

**Every command carries `-u`.** tmux decides whether to emit UTF-8 from the
locale, so without it a machine with a non-UTF-8 locale gets different bytes
back. There is a CI lane that runs the whole suite under one.

**A successful `waitid` does not mean the child exited.** It reports stops and
continues with the same success code, told apart only by `si_code`, and answers
0 with `si_pid == 0` when there was nothing to report at all. Taking either for
an exit once deadlocked shutdown permanently: the flag it set suppressed the
signals that would have made the child exit, so a stopped child could never be
killed and the thread waiting for it never returned.

`LIBTMUX_SIMULATE_STOP_REPORTING_WAITID` makes the waiter ask for stops as well,
which is what a platform that reports them looks like from here. That is how the
deadlock was reproduced on Linux, and it is how to check the guard still holds:

```console
$ cmake -S . -B build/stopsim -G Ninja -DLIBTMUX_FETCH_DEPS=ON -DCMAKE_CXX_FLAGS=-DLIBTMUX_SIMULATE_STOP_REPORTING_WAITID
```

**A missing object is detected, not reported by tmux.** Asked to format a
window that has been killed, tmux prints empty fields and exits zero. The
library notices and reports `FailureKind::missing`, because a caller's next
move differs from "it worked and everything was blank".

## Related

- [`include/libtmux/`](../include/libtmux/README.md) — the surface this satisfies
- [`docs/design/control-transport.md`](../docs/design/control-transport.md) — why the second backend exists and what it cost
- [`tests/`](../tests/README.md) — including the scripted-executor contract tests
