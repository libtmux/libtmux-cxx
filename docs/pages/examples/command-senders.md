---
port: cxx
route: examples/command-senders
title: Release a pending command with stdexec
description: Run the optional NVIDIA stdexec example against a private tmux server.
sidebar:
  label: Command senders
  group: Examples
  order: 4
---

Release a pending tmux `wait-for` through the same scheduler worker that
admitted it. The example owns a private server and prints the output after
the signal. The application supplies the scheduler and the command runtime.

Build the example from a libtmux source revision that provides
`LIBTMUX_EXAMPLES_BUILD_EXECUTION`. For an installed package, use the
matching source revision and an install with the `testing` component. The
optional adapter uses NVIDIA stdexec headers with either the C++20 or C++23
libtmux ABI.

The reference shows the complete program and expected output, with build
commands pinned to the documented revision.
[Run the example in the reference](../../reference/libtmux-command_sender/).

The source guide also covers installed packages, error delivery and
completing senders before shutdown.
[Read the command sender guide](https://github.com/libtmux/libtmux-cxx/blob/c24483697c34613dfd66ddb390aabdca12366807/docs/execution.md).
