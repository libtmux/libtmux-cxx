---
port: cxx
route: topics/socket-and-servers
title: Socket and servers
description: Select a server socket, check liveness, and detect a replacement daemon.
sidebar:
  label: Socket and servers
  group: Topics
  order: 10
tableOfContents: true
---

A tmux server is selected by its Unix-domain socket. Use different sockets for
independent servers, such as a development session and an isolated test server.
Choose the default socket, a named socket (`-L`), or an explicit path (`-S`).

## Naming a server

`Server::at_default()` uses the first of these that is set:

1. `LIBTMUX_SOCKET_PATH`, a socket path.
2. `LIBTMUX_SOCKET`, a socket name.
3. `TMUX`, which names the surrounding server inside a pane.

With none of them set, it uses the default socket. A `LIBTMUX_` variable that is
empty or only whitespace counts as unset, and one that tmux cannot use makes
`at_default()` fail.

Use `Server::at_socket_name("work")` for a named socket or
`Server::at_socket_path(path)` for an explicit path. Neither reads these
variables.

```cpp
auto named = libtmux::Server::at_socket_name("work");
```

Choose either a socket name or a socket path. tmux uses `TMUX_TMPDIR` to
resolve the directory for default and named sockets.

## Is the server actually there?

A server handle does not prove that the target server is running. Use a liveness
check when your program needs to distinguish a live server from an unavailable
socket:

`Server.is_alive` takes a timeout and returns a boolean.

```cpp
if (server.is_alive(std::chrono::seconds{2})) {
  server.sessions();
}
```

## Killing a server, and telling two apart

Killing a server ends all its sessions. Use this only for a server your program
owns; for narrower cleanup, kill the session or pane you created.

Call `server.kill()` and inspect its result for a failure.

A restarted server can reuse a socket path while having different state. Do
not treat a matching path as proof that a cached object still exists.
