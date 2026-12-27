---
title: Connect a C++ MCP client
description: Build the optional native executable and launch it against an explicit POSIX tmux socket.
port: cxx
product: mcp
equivalence: mcp-client-setup
sidebar:
  label: Guides
  order: 2
---

Build the optional MCP executable from the C++ repository, then configure
the client to launch it. This guide targets POSIX with tmux 3.3a or newer.
Native Windows has separate psmux prerequisites and command-dependent support.

## Build the executable

Use a toolchain supported by the repository's C++23 or C++20 build. Clone the
release that these pages document:

```console
$ git clone \
    --depth=1 \
    --branch v0.2.0 \
    https://github.com/libtmux/libtmux-cxx.git
```

```console
$ cd libtmux-cxx
```

Enable the server and download its JSON dependency:

```console
$ cmake \
    -S . \
    -B build/mcp \
    -DLIBTMUX_BUILD_MCP_SERVER=ON \
    -DLIBTMUX_FETCH_DEPS=ON \
    -DLIBTMUX_BUILD_TESTS=OFF \
    -DLIBTMUX_BUILD_EXAMPLES=OFF
```

Build it:

```console
$ cmake --build build/mcp
```

Install into the user's local prefix:

```console
$ cmake --install build/mcp \
    --prefix ~/.local
```

## Select the endpoint

Make the installed binary directory available to the MCP client.
For clients using `mcpServers`:

```json
{
  "mcpServers": {
    "tmux-cpp": {
      "command": "libtmux-mcp-server",
      "args": ["--socket-name", "docs-agent"]
    }
  }
}
```

Use `--socket-path` for an absolute POSIX socket path. Without a socket option,
`LIBTMUX_SOCKET_PATH` names the socket, else `LIBTMUX_SOCKET`. With neither
set, tmux picks the server: the one `TMUX` names when the client runs inside
tmux, else the default socket. `--socket inherit` uses only the server `TMUX`
names, and stops startup when it names none.

Connecting starts no tmux server, and closing the connection stops none. When
no server runs on the socket, `create_session` starts one. That server reads
your tmux configuration, or the file that `--tmux-config` or
`LIBTMUX_TMUX_CONFIG` names. With `--socket inherit`, it reads your tmux
configuration and ignores both settings.

## Verify the catalog

Have the client list tools, then call `list_sessions`, which returns an empty
list when no tmux server runs on the socket. Retain the returned session,
window, and pane identities for later calls.

Use `LIBTMUX_TOOLSETS=inspect` for discovery and reads. Read
`tmux://capabilities` to inspect the startup selection; see [Topics](../topics/)
for exact tool inclusions and exclusions.

[Build instructions](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/apps/mcp/README.md#quick-start),
[socket rules](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/apps/mcp/README.md#sockets)
and [selector implementation](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/apps/mcp/src/cli.cpp#L127-L267).
