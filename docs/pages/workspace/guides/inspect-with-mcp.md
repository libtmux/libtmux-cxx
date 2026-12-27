---
title: "Inspect a workspace through MCP"
description: "Connect the C++ MCP server to a session loaded by the C++ workspace CLI."
port: cxx
product: workspace
sidebar:
  label: "Inspect through MCP"
  group: "Guides"
  order: 28
tableOfContents: true
---

Inspect the session you loaded with the C++ workspace CLI by pointing its MCP
server at the same tmux socket. The loaded windows and panes are ordinary tmux
objects; discovery returns their existing IDs.

Continue the [installation walkthrough](../installation/#load-and-inspect)
through its detached load, keeping that shell and `WORKSPACE_TMP` available.
Leave the `workspace-guide` session running.

## Build the MCP server

Clone the release into its own directory, so the walkthrough's checkout and its
`tmux-workspace` stay in place:

```console
$ git clone \
    --depth=1 \
    --branch v0.2.0 \
    https://github.com/libtmux/libtmux-cxx.git \
    libtmux-mcp-source
```

```console
$ cd libtmux-mcp-source
```

Use the walkthrough's toolchain. The `cxx-dev` preset enables the MCP server;
these options leave out the parts this guide does not use:

```console
$ cmake --preset cxx-dev \
    -DLIBTMUX_BUILD_TESTS=OFF \
    -DLIBTMUX_BUILD_EXAMPLES=OFF \
    -DLIBTMUX_BUILD_WORKSPACE_CLI=OFF
```

Build the MCP executable:

```console
$ cmake --build --preset cxx-dev \
    --target libtmux_mcp_server \
    --parallel 2
```

## Select the same socket

Configure an MCP client to launch the following command with the shown
environment. The client owns the process's standard input and output for
JSON-RPC messages.

```console
$ LIBTMUX_TOOLSETS=inspect \
    build/cxx-dev/apps/mcp/libtmux-mcp-server \
    --socket-path "$WORKSPACE_TMP/tmux.sock"
```

In a client's configuration file, use absolute executable or script paths and
expand `WORKSPACE_TMP` to its actual value. Configuration files do not perform
shell variable expansion. Retain the environment used to build and run the
native executable.

For a workspace loaded with `-L NAME`, use MCP's `--socket-name NAME` instead.
Keep the same tmux executable on `PATH` for both processes.

## Inspect and wait

1. Discover tools with `tools/list` and read the `tmux://capabilities` resource.
   Confirm that its resolved endpoint matches the loaded socket.
2. Call [list_sessions][mcp-source], then [list_windows][mcp-source] with
   `session: "workspace-guide"`, and [list_panes][mcp-source]. Retain the
   returned session, window and pane IDs.
3. Select one returned pane ID for capture or a bounded text wait. Use the
   argument names below; discover the full schema before adding options.

| Tool | Arguments |
| --- | --- |
| [capture_pane][mcp-source] | `"paneId"` |
| [wait_for_text][mcp-source] | `"target"`, literal `"text"`, `"timeout_ms"` in milliseconds |

Set `"timeout_ms"` to `10000` for a ten-second wait. A pending wait permits
other inspection calls on the same connection. To check that behavior, start a
wait for text absent from the pane, then request [list_panes][mcp-source] before
its deadline. Client cancellation uses `notifications/cancelled` with the
outstanding request ID; the connection remains usable for inspection.

[capture_pane][mcp-source] returns visible text. Use [snapshot_pane][mcp-source]
for structured screen state and [capture_since][mcp-source] for incremental
observation.

If discovery does not show `workspace-guide`, compare the resolved socket in
capabilities with the CLI's `-S` path. A different socket selects a different
tmux server even when session names match.

## Close the connection

Close the MCP connection's standard input to stop the server and release pending
work. This separately loaded workspace remains running. When you finish the
walkthrough, remove only its session on the same socket:

```console
$ tmux \
    -S "$WORKSPACE_TMP/tmux.sock" \
    kill-session \
    -t '=workspace-guide'
```

The configuration and the MCP server's checkout remain in the temporary
directory until you remove it.

The release's READMEs describe the [MCP server][mcp-source] and the
[workspace CLI][workspace-source]. [Connect a C++ MCP
client](../../../mcp/guides/) covers socket and tool selection. Use the tool
schema from the executable you launch.

[workspace-source]: https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/apps/workspace/README.md
[mcp-source]: https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/apps/mcp/README.md
