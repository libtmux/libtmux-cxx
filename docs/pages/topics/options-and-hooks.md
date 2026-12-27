---
port: cxx
route: topics/options-and-hooks
title: Options and hooks
description: Read and update tmux options, and register commands for tmux events.
sidebar:
  label: Options and hooks
  group: Topics
  order: 6
tableOfContents: true
---

Use options to change tmux behavior, such as `automatic-rename` or the
status-line format. Use hooks to run commands on events such as
`session-renamed` or `after-split-window`. Choose the scope supported by the
option or hook.

## Reading and writing options

Read, set, or unset an option at its supported scope. Distinguish a local
override from the effective value inherited from a parent scope.

**Read all:** `pane->options()` sends `show-options -p -A`, so it lists every
pane option, including the values a wider scope supplies. Entries whose
`inherited` is false are this pane's own. The list leaves out window and
session options.

**Read effective/inherited:** `pane->option(name)` reads one option the same
way. For a pane option, its `OptionEntry::inherited` is true when a wider scope
supplies the value. For a window option such as `automatic-rename`, the call
reads the pane's window, and `inherited` is true when that window does not set
the option itself.

**Set:** `pane->set_option(name, value)`

**Unset:** `pane->unset_option(name)`

### Examples

After a successful write completes, read the option to obtain its updated value.
The following examples set, read, and unset an option:

```cpp
pane->set_option("remain-on-exit", "on");
pane->option("remain-on-exit"); // value "on", inherited false
pane->unset_option("remain-on-exit");
```

## Hooks

**Set:** `session.set_hook(name, command)`,
`server.options().set_global_hook(name, command)`: no `Window`/`Pane` overload
exists at all

**Unset:** Not listed.

**List:** `session.hooks()`, `server.options().global_hooks()`

**Run now, without the event:** Not listed.

### Examples

tmux stores hook commands in indexed arrays, such as `after-new-window[0]`.

Set and list a session hook. The next section explains window and pane scopes:

```cpp
session.set_hook("session-renamed", "display-message 'renamed'");
session.hooks(); // No session unset helper is listed above.
```

<a id="window-and-pane-hook-scopes-are-mostly-fiction"></a>

## Supported hook scopes

A tmux hook can be global. Otherwise, the event decides whether it belongs to a
session, a window or a pane:

| Event | Where its hooks live |
| --- | --- |
| `pane-` events, such as `pane-died` | A pane, or a window for all its panes |
| `window-` events, such as `window-renamed`, except the two below | A window |
| `window-linked`, `window-unlinked` and other built-in events, such as `session-renamed` | A session |

[`set-hook`](/tmux/latest/manual/set-hook/) and
[`show-hooks`](/tmux/latest/manual/show-hooks/) accept `-w` or `-p` for every
built-in event, and tmux ignores a flag that does not fit. A session event set
with `-p` is stored in the session, and `show-hooks -p` with that event's name
returns the session's hook. Without a name, `show-hooks -w` and `-p` list one
window's or pane's own hooks. The [hook catalog](/tmux/latest/catalog/hooks/)
lists the events of one tmux release with their scopes.

`Session::set_hook` and `hooks()` use one session's hooks.
`ServerOptions::set_global_hook` and `global_hooks()`, reached through
`server.options()`, use global hooks. Windows and panes have no hook methods, so
send the tmux command with `server.run`:

```cpp
const std::string target = pane->id().str();
const auto set = server.run({"set-hook", "-p", "-t", target, "pane-died",
                             "display-message 'pane died'"});
const auto listed = server.run({"show-hooks", "-p", "-t", target});
const auto unset = server.run({"set-hook", "-u", "-p", "-t", target,
                               "pane-died"});
```

Each result holds tmux's output or a `CommandFailure`. Pass `-w` and the
window's ID to set a window hook. `Session::set_hook` with a window or pane
event stores the hook on the session's current window, and `session.hooks()`
does not list it. `global_hooks()` lists session events only. For the others,
run `server.run({"show-hooks", "-g", "-w"})`.

Set a hook globally, with `set_global_hook`, when its event ends the pane,
window, session or client it is about, such as `pane-exited`, `after-kill-pane`,
`window-unlinked`, `session-closed` or `client-detached`. tmux can look for the
hook after that object is gone, so a hook on one object can miss its own event
and run for another's. Do the same for `window-layout-changed` before tmux 3.8,
and for `after-swap-window` from tmux 3.8. In a global `pane-exited` hook,
`#{hook_pane}` holds the pane's ID.

A hook for a new object, such as `session-created`, also has to be global,
because that object has no hooks yet. When a server's last session ends, even a
global hook may not run. `pane-died` works on one pane: it runs when
`remain-on-exit` keeps the pane after its program ends.

## tmux version compatibility

Check the library's supported tmux versions before using a version-specific
option or hook.

<details>
<summary>tmux manual and source</summary>

The tmux manual defines [option scopes and inherited reads](https://github.com/tmux/tmux/blob/94796f6b1182507efac8a272fc309a79e22e58a5/tmux.1#L4725).
Unsetting a local value restores inheritance. Hook programs run in tmux when
their event occurs; see the [hook implementation](https://github.com/tmux/tmux/blob/94796f6b1182507efac8a272fc309a79e22e58a5/cmd-set-option.c).
The manual says that hooks can be
[global or belong to a session, window or pane](https://github.com/tmux/tmux/blob/94796f6b1182507efac8a272fc309a79e22e58a5/tmux.1#L6399-L6400).
tmux 3.2 [moved window and pane events](https://github.com/tmux/tmux/blob/94796f6b1182507efac8a272fc309a79e22e58a5/CHANGES#L1506-L1525)
out of the session table, and tmux 3.3
[returned `window-linked` and `window-unlinked`](https://github.com/tmux/tmux/blob/94796f6b1182507efac8a272fc309a79e22e58a5/options-table.c#L2028-L2042)
to it. tmux
[picks the table from the event's name](https://github.com/tmux/tmux/blob/94796f6b1182507efac8a272fc309a79e22e58a5/options.c#L1014).

</details>
