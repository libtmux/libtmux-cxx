---
port: cxx
route: examples
title: Examples
description: Programs for sending input, capturing output, querying objects, and scheduling commands.
sidebar:
  label: Overview
  group: Examples
  order: 1
cards:
  - label: Attach and send keys
    href: attach-and-send-keys/
    body: Find a session, send a command, and read its output.
  - label: Capture pane output
    href: capture-pane-output/
    body: Read a pane's screen and wait for output to appear.
  - label: Filter a window snapshot
    href: ../concepts/queries/
    body: Select one match and handle missing or ambiguous results.
  - label: Command senders
    href: command-senders/
    body: Use the optional stdexec adapter to release a pending command.
  - label: Build a workspace from a file
    href: workspace-from-file/
    body: Create a session, windows, and panes from configuration.
---

Send input, capture output, query a snapshot, or schedule commands. Each
example links its source or explains how to run the complete program.

<a id="what-verified-means-per-port"></a>

## Source and verification

Port repositories use the following checks for their source examples. This site
reads or copies those examples; a successful site build alone does not execute
them:

The port's README example check compares quoted code and output with the
source files. CTest builds and runs the example programs.

See [Testing with libtmux](/guides/testing-with-libtmux/) for the fixture
each of those test suites runs against, and each example page for the
exact file a given snippet was quoted from.
