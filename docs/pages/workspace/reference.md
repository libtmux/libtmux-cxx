---
title: "C++ workspace builder API"
description: "Internal reference for the C++ workspace builder and configuration APIs."
port: cxx
product: workspace
sidebar:
  group: Internals
  label: API
  order: 4
tableOfContents: true
---

The workspace API described here belongs to the repository consumer. Its
headers are available through the `workspace_builder` target and are not
installed core library headers.

## Typed description

`libtmux_consumers/workspace.hpp` defines the `libtmux::workspace` namespace:

- `Workspace` holds the session name, directories, options, environment, and
  windows.
- `Window` holds layout, options, index, focus, and panes.
- `Pane` holds its shell, directory, environment, focus, and commands.
- `Command` controls text, Enter, delays, and history suppression.

`build(const Server&, const Workspace&)` returns
`libtmux::expected<libtmux::Session, BuildError>`. Optional arguments add a
before-build callback, an observer, and a session size.
`append(const libtmux::Session&, const Workspace&)` adds windows to an existing
session and returns the same type.

`BuildError` contains a window index, a reason, and the IDs of any new windows
that remain. A failed `build` removes the session it created, but server-wide
options it set remain. A failed `append` keeps the session and its new windows.
See [failure effects](../internals/topics/#failure-effects).

## YAML reader

`libtmux_consumers/tmuxp.hpp` declares `parse_tmuxp(std::string_view)`,
returning
`libtmux::expected<Workspace, ParseError>`. `ParseError.where` identifies the
configuration path and `reason` explains the refusal. `unsupported_key` is true
when the reader refused a key outside its subset.

The compiled implementation in `src/tmuxp.cpp` is the part that depends on
yaml-cpp. Applications constructing `Workspace` values directly do not need
to parse YAML.

## Core operations

The returned session is a core libtmux value. Use the
[C++ core reference](../../reference/) for subsequent inspection and mutation.
Consumer source contracts remain the authority for the workspace types.

[Workspace header](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/examples/workspace/include/libtmux_consumers/workspace.hpp); [YAML header](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/examples/workspace/include/libtmux_consumers/tmuxp.hpp).
