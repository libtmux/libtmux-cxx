---
title: "Develop the C++ workspace consumer"
description: "Build and exercise the source-only C++ workspace consumer."
port: cxx
product: workspace
sidebar:
  group: Internals
  label: Guides
  order: 2
tableOfContents: true
---

Try the workspace consumer from the libtmux C++ source checkout. It is built
as a repository target, so installing the core package alone does not provide
its headers or YAML reader.

## Build the consumer

Use the repository's prepared development toolchain and install tmux 3.3a or
newer. Clone the release that this page documents:

```console
$ git clone \
    --depth=1 \
    --branch v0.2.0 \
    https://github.com/libtmux/libtmux-cxx.git
```

```console
$ cd libtmux-cxx
```

Configure the development preset:

```console
$ cmake --preset cxx-dev
```

Build the workspace test executable:

```console
$ cmake --build --preset cxx-dev --target workspace_builder_test
```

Run the consumer tests against their isolated tmux fixtures:

```console
$ ctest --preset cxx-dev \
    -R '^consumer\.workspace$' \
    --output-on-failure
```

The tests exercise both YAML parsing and typed configuration. The
[example](../examples/) shows the session shape used by the builder test.

## Use it in an application

The `workspace_builder` CMake target provides the consumer include directory,
links the core [`libtmux::libtmux`](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/examples/workspace/CMakeLists.txt) target publicly, and keeps yaml-cpp private
to the YAML reader. If you adapt the consumer, preserve those dependency
boundaries and include the parser implementation when using `parse_tmuxp`.

Parse first and inspect `ParseError` before contacting tmux. Start the target
tmux server before opening its core handle, as the test fixture does, or open a
`startable_at_socket_name` handle, which can start it. Pass a core `Server` and
the parsed description to `build`. Check the returned expected value before
reading its session. A failed `build` removes the session it created; see
[failure effects](../topics/#failure-effects) for what remains.

The repository can install the `tmux-workspace` command, which uses this
builder, but not the builder itself. Do not expect core package managers to
expose `libtmux_consumers/workspace.hpp`.

[Consumer build targets](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/examples/workspace/CMakeLists.txt)
