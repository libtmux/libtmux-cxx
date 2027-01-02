---
port: cxx
route: topics/waiting-and-retry
title: Waiting and retrying
description: Polling a condition instead of guessing a sleep, and tmux's own wait-for signal channel as the alternative to polling.
sidebar:
  label: Waiting and retrying
  group: Topics
  order: 8
tableOfContents: true
---

After sending input or starting a process, wait for the state your next step
requires. This page covers waiting for screen text, for arbitrary conditions and
on tmux's named `wait-for` signal channels. [Pane
interaction](../pane-interaction/) covers sending input and capturing output.

## Polling a condition

Polling checks a condition repeatedly until it succeeds or a deadline expires.
Set a deadline and choose an interval that limits unnecessary tmux commands.

To wait for text, call `Pane::wait_for_text`, or call `Server::wait_for_text`
with a pane ID or target. Each waits until the pane has produced the text, for
ten seconds unless `WaitOptions::timeout` says otherwise, and returns a
`WaitResult`. Its `matched()`, `timed_out()` and `pane_died()` say how the wait
ended, and `text` holds the last capture. A timeout is a result, not a
`CommandFailure`.

The echo of a line you typed counts as output. If that line contains the text,
return the line from `WaitOptions::hooks.sent`, or the wait matches the echo.

Prefer a pane ID to a target. When a target names a window or pane index that
does not exist, tmux picks another pane in that session and the wait runs there.

The library has no helper that polls an arbitrary condition.

`CommandOperation::wait_until` waits for the result of one command that
`Server::try_submit` started, not for tmux state. It returns true when the
result can be taken. It returns false when only the wait expired, and the
command keeps running.

### Examples

Use a loop with a deadline and interval when a specific wait API does not fit.
[Pane interaction](../pane-interaction/#waiting-for-something-to-finish)
covers output waits.

## Running a program to its end

When the next step needs a program's exit status rather than its text, start it
with `Server::run_program`. It needs tmux 3.7 or newer. The program gets a pane
of its own, and no shell reads its arguments:

```cpp
auto program = server.run_program({"make", "check"});
if (!program) return report(program.error());
const auto status = program->wait({.timeout = std::chrono::minutes{5}});
if (!status) return report(status.error());
if (status->exited()) return *status->exit_status;
```

A wait whose deadline passes returns a status that still says `running`, and the
program carries on. A process the program leaves in the background does not hold
up the wait. While a user's `pipe-pane` still takes output, the wait goes on until
its deadline, or for 30 seconds without one, so that closing does not cut that
log. `Program::terminate` signals the program, and fails if the signal was
not sent. `Program::close`, or dropping the `Program`, removes the pane, unless
somebody respawned it: what runs there is then theirs, and it stays.

`Program::capture` reads the screen, also after the program has ended. The last
lines can be missing when a program exits right after writing them, so have it
stay until they are read. [The complete
program](https://github.com/libtmux/libtmux-cxx/blob/master/examples/api/run-program.cpp)
waits for a key before it exits.

## tmux's own wait-for channel

Use `tmux wait-for -S <channel>` to signal and `tmux wait-for <channel>` to
block until signalled. This avoids repeated screen captures when the command can
announce its own completion:

`Server.signal` signals a channel. `Server.wait_for` waits for the
channel with a timeout.

```cpp
server.signal("built");
server.wait_for("built", std::chrono::seconds{5});
```

tmux remembers a signal sent before a waiter starts. The next wait on that
channel returns immediately, so completion is not lost when the command finishes
first.

A raw `wait-for` client can exit zero when the server dies, as well as when the
channel is signalled. Verify server liveness when a lost server must be treated
as a failed task.

Use a channel name specific to the task. A remembered signal can otherwise
satisfy an unrelated later wait.

<details>
<summary>tmux manual and source</summary>

The tmux manual describes [completion channels](https://github.com/tmux/tmux/blob/94796f6b1182507efac8a272fc309a79e22e58a5/tmux.1#L8715).
The [channel implementation](https://github.com/tmux/tmux/blob/94796f6b1182507efac8a272fc309a79e22e58a5/cmd-wait-for.c#L388)
retains an early signal until a waiter consumes it. Use a fresh channel name
for each operation.

</details>
