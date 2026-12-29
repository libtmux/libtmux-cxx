---
port: cxx
route: topics/context-managers
title: Ownership and cleanup
description: Scope-based cleanup for tmux objects, and when your program must kill them explicitly.
sidebar:
  label: Ownership and cleanup
  group: Topics
  order: 4
tableOfContents: true
---

A tmux session, window, or pane normally remains until you kill it. Scope-based
cleanup can kill it when your code leaves a block, including after an exception.
See [Workspaces](/concepts/workspaces/) for a temporary layout example.

<a id="c-raii-exists-but-only-for-a-private-test-server"></a>

## Owning a test server

C++'s `Session`, `Window`, and `Pane` are non-owning values; destroying a handle
does not kill its tmux object. `libtmux::test::ScopedTmuxServer`, in the
separate `testing` CMake component, owns a private test server and its temporary
socket directory:

```cpp
auto fixture = libtmux::test::ScopedTmuxServer::start(
    {.socket_namespace = libtmux::test::SocketNamespace::consumer("my-suite")});
// fixture killed, and its tree removed, when this scope ends:
// even if the test that follows fails
```

## Killing a server at scope exit

`Server::kill_on_exit()` returns a move-only `ServerGuard` that kills the server
and all its sessions when the guard leaves scope. The guard does not check who
started that server. Refuse a server that is already running, and create the
guard only after your program has started its own:

```cpp
const auto server =
    libtmux::Server::startable_at_socket_name("my-app", std::nullopt);
if (!server.has_value() || server->is_alive()) {
  return 1;
}
const auto session = server->new_session("work");
if (!session.has_value()) {
  return 1;
}
auto guard = server->kill_on_exit();
// guard kills the my-app server when this scope ends
```

Choose a socket name that no other program uses. Another program could still
start that server between the check and `new_session`.

The guard ignores a failed kill at scope exit. Call `guard.kill_now()` to kill
the server earlier and inspect the result, or `guard.release()` to leave it
running.

<a id="what-this-means-in-practice"></a>

## Testing cleanup

Use explicit cleanup for objects whose handles have no disposal hook. For an
entire disposable test server, prefer your port's test fixture or server guard;
see [Testing with libtmux](/guides/testing-with-libtmux/).
