---
title: tmux MCP server for C++
description: Build the native C++ MCP executable and use its platform-specific tmux tool catalog.
port: cxx
product: mcp
sidebar:
  label: Overview
  order: 0
cards:
  - label: Install
    href: '#install'
    body: Point an MCP client at this server.
  - label: Tools
    href: ./tools/
    body: Every MCP operation, with its arguments and results.
  - label: Guides
    href: ./guides/
    body: Build the executable and select an endpoint.
  - label: Topics
    href: ./topics/
    body: Platform coverage, identifiers, and failures.
  - label: Examples
    href: ./examples/
    body: Call a tool, then explore server internals.
  - label: Language API
    href: ./reference/
    body: Embedding and implementation types.
---

`libtmux-mcp-server` is a native executable that exposes tmux through
MCP over standard input and output. It is an optional consumer of the C++
library, enabled separately in the CMake build. On POSIX, it requires tmux
3.3a or newer.

The catalog exposes discovery, creation, capture, input, search, and
bounded text waits. Native Windows advertises the same catalog, with
unsupported psmux operations failing explicitly at dispatch.

Toolsets and exact tool names select the startup surface. The static
`tmux://capabilities` resource reports it; workflow prompts and dynamic
resource templates are absent.

The [Workspace Manager](../workspace/) is another source consumer. Its
configuration types are not part of the installed core API, and the MCP
server does not include a workspace-file operation.

[Executable and platform contract](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/apps/mcp/README.md).
