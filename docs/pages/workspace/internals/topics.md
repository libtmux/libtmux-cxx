---
title: "C++ workspace builder behavior"
description: "Internal configuration, application, and failure contracts of the C++ workspace builder."
port: cxx
product: workspace
sidebar:
  group: Internals
  label: Topics
  order: 1
tableOfContents: true
---

The consumer separates parsing from application. `parse_tmuxp` reads a YAML
document into a `Workspace`; `build` applies the typed description through a
core `Server`.

## Supported data

Configuration covers session and window names, working directories,
environment values, options, layouts, focus, window indexes, and pane
commands. The YAML reader rejects keys outside its supported subset and
returns a document path and reason.

A `Command` holds text, whether to press Enter, pauses before and after
sending, and history suppression. A command with `enter: false` leaves text
at the prompt. Pauses delay construction; they do not check application
readiness. History suppression adds a leading space, whose effect depends on
the shell's history configuration.

## Build ordering

Open an ordinary server handle after its tmux socket exists. A handle opened
earlier never starts the server, and it stays unusable once the server runs. A
`startable_at_socket_name` or `startable_at_socket_path` handle starts an absent
server when the builder creates the session. The consumer tests use a running
isolated fixture before connecting.

The builder creates all described windows and panes before delivering pane
commands. It addresses panes by their actual IDs, so a configured
`pane-base-index` does not redirect input to the wrong pane.

Window options are applied before layouts. `options_after` is applied once
panes exist, which allows settings such as synchronized input to take effect
after creation. Focus choices are applied after the corresponding objects
exist.

## Failure effects

`build` needs a new session name; it leaves an existing session with that name
unchanged and fails. A failure returns `BuildError` with a window position and
diagnostic reason, and `build` kills the session it created. If that kill
fails, the reason says so. Server-wide options that the build had already set
stay set. A callback can keep the unfinished session by returning a `BuildStop`
with `retain` set.

`append` adds windows to a session you pass. After a failure, that session keeps
the new windows and the settings already applied. `BuildError::retained_windows`
holds the IDs of the new windows.

The parser has its own `ParseError`, with a path through the YAML document.
Keep parsing errors separate from tmux failures when reporting a problem to
someone editing the workspace file.

[Build and command contracts](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/examples/workspace/include/libtmux_consumers/workspace.hpp); [Parsing contract](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/examples/workspace/include/libtmux_consumers/tmuxp.hpp).
