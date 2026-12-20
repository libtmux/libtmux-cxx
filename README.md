<!-- libtmux-logo -->
<div align="center">
  <picture>
    <source srcset="assets/logo.svg" type="image/svg+xml">
    <img src="assets/logo.png" width="128" height="128" alt="libtmux for C++">
  </picture>
</div>
<!-- /libtmux-logo -->

<div align="center">
  <h1>libtmux for C++</h1>
  <p><strong>Drive tmux from C++: typed, value-semantic control over servers, sessions, windows, and panes.</strong></p>
  <p>
    <a href="https://github.com/libtmux/libtmux-cxx/actions/workflows/ci.yml"><img src="https://github.com/libtmux/libtmux-cxx/actions/workflows/ci.yml/badge.svg" alt="CI status"></a>
    <a href="https://libtmux.org/en/cxx/"><img src="https://img.shields.io/badge/docs-libtmux.org-0b7285" alt="libtmux.org"></a>
    <a href="https://github.com/libtmux/libtmux-cxx/blob/master/LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue" alt="MIT licence"></a>
    <a href="#support-and-status"><img src="https://img.shields.io/badge/C%2B%2B-23%20%7C%2020-blue.svg" alt="C++23 or C++20"></a>
  </p>
</div>

> **Pre-1.0.** Pin an exact release. A patch upgrade can require source
> changes and a rebuild. Review the [changelog](CHANGELOG.md) before upgrading.
> This series is experimental.

A C++ port of [libtmux], the Python library behind [tmuxp]. Work with
[`Server`][ref-server], [`Session`][ref-session], [`Window`][ref-window], and
[`Pane`][ref-pane] as ordinary C++ values, filter listings with
[`FilterExpr`][ref-filterexpr], and inspect a failed command's
[`CommandFailure`][ref-commandfailure] for its delivery status.

**Contents** — [Quick start](#quick-start) · [Install](#installation) ·
[Find things](#find-sessions-windows-and-panes) ·
[Query](#query-with-typed-filters) ·
[Type and wait](#type-into-a-pane-and-wait) ·
[Failure](#when-things-fail) · [Options](#options) ·
[Batches and control mode](#batches-chains-and-control-mode) ·
[Async commands](#bounded-asynchronous-commands) ·
[Testing](#testing-your-own-tmux-tools) · [Packages](#packages) ·
[Leaves out](#what-it-leaves-out) · [Support](#support-and-status)

## Quick start

Type a command into tmux and wait for its answer. This is the whole program:

<!-- cpp-file: examples/08-quickstart.cpp -->

```cpp
// Command quickstart types a command into tmux and waits for its answer.
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>

#include <unistd.h>

#include <libtmux/libtmux.hpp>

namespace {

int run(const std::filesystem::path& socket) {
  // A server on a socket of its own, with no configuration file, so this
  // neither touches nor is changed by a tmux you already use.
  const auto server = libtmux::Server::startable_at_socket_path(
      socket, std::filesystem::path{"/dev/null"});
  if (!server.has_value()) {
    std::cerr << std::format("{}\n", server.error());
    return 1;
  }
  const auto guard = server->kill_on_exit();

  // The first session starts the server. Its pane runs `sh`, so the prompt
  // does not depend on your login shell.
  const auto session =
      server->new_session({.name = "demo", .shell_command = "exec sh"});
  const auto pane = session.and_then(
      [](const libtmux::Session& created) { return created.active_pane(); });
  if (!pane.has_value()) {
    std::cerr << std::format("{}\n", pane.error());
    return 1;
  }

  // The terminal echoes the typed line, so wait for the answer, which the
  // typed line never contains.
  const auto answered =
      pane->send_line("echo \"6 x 7 = $((6 * 7))\"").and_then([&pane] {
        return pane->wait_for_text("6 x 7 = 42", {.timeout = std::chrono::seconds{5}});
      });
  if (!answered.has_value()) {
    std::cerr << std::format("{}\n", answered.error());
    return 1;
  }
  if (!answered->matched()) {
    const std::string_view detail =
        answered->reason.has_value() && !answered->reason->empty()
            ? std::string_view{*answered->reason}
            : libtmux::to_string(answered->outcome);
    std::cerr << std::format("wait ended without a match: {}\n", detail);
    return 1;
  }
  std::cout << "the pane answered 6 x 7 = 42\n";
  return 0;
}

} // namespace

int main() {
  char directory[] = "/tmp/libtmux-quickstart-XXXXXX";
  if (mkdtemp(directory) == nullptr) {
    return 1;
  }
  const int status = run(std::filesystem::path{directory} / "tmux.sock");
  std::filesystem::remove_all(directory);
  return status;
}
```

It prints:

<!-- text-file: examples/08-quickstart.out -->

```text
the pane answered 6 x 7 = 42
```

Save the program as `main.cpp` and the [FetchContent project](#cmake-fetchcontent)
below as `CMakeLists.txt` in the same directory. With Clang and libc++:

```console
$ cmake -S . -B build \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_CXX_FLAGS=-stdlib=libc++
```

```console
$ cmake --build build
```

```console
$ ./build/quickstart
```

- [`Server::startable_at_socket_path`][ref-server-startable_at_socket_path]
  names a socket of its own and `/dev/null` as the configuration, so your own
  tmux is untouched.
- [`Server::new_session`][ref-server-new_session] starts that server;
  [`Pane::send_line`][ref-pane-send_line] types,
  [`Pane::wait_for_text`][ref-pane-wait_for_text] waits for the output, and
  [`Server::kill_on_exit`][ref-server-kill_on_exit] stops it on scope exit.
- [`Server::at_default()`][ref-server-at_default] drives the server your own
  `tmux` command does, or the one `LIBTMUX_SOCKET_PATH` or `LIBTMUX_SOCKET`
  names.

## Installation

Requires tmux 3.3a or newer and CMake 3.25 or newer. On Linux, CI builds the
C++23 core with Clang and libc++ or GCC and libstdc++. The C++20 build uses
`tl::expected` and `LIBTMUX_CXX_STANDARD=20`. See [Support and status](#support-and-status).

### Choose a server on POSIX

| Use case | Start here | First operation | Who stops tmux |
| --- | --- | --- | --- |
| Existing server at a known socket | [`Server::at_socket_path`][ref-server-at_socket_path] | `sessions()` lists its sessions. | The server stays running when the handle goes out of scope. |
| Server on demand | [`Server::startable_at_socket_path`][ref-server-startable_at_socket_path] | `new_session("work")` starts tmux if needed and creates a detached session. | The caller. Call [`kill()`][ref-server-kill] on a private server you started. |
| Private test server | [`ScopedTmuxServer::start`][ref-test-scopedtmuxserver-start] | Open `fixture.socket_path()` with `Server::at_socket_path`, then call `sessions()`. | The fixture stops tmux and removes its temporary directory at scope exit. |

If `at_socket_path()` opens a handle before the socket exists,
`sessions()` on that handle reports `missing`. Open a fresh handle once
tmux starts. For Windows server selection, see the [psmux preview](#windows-through-psmux).

### CMake FetchContent

This is the complete `CMakeLists.txt` for the [quick start](#quick-start).

```cmake
cmake_minimum_required(VERSION 3.25)
project(libtmux_quickstart LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(
  libtmux
  GIT_REPOSITORY https://github.com/libtmux/libtmux-cxx.git
  GIT_TAG        v0.2.0  # or a commit; never a moving branch
)
FetchContent_MakeAvailable(libtmux)

add_executable(quickstart main.cpp)
target_link_libraries(quickstart PRIVATE libtmux::libtmux)
```

Embedded this way, its tests, examples and MCP server default off.

### Build and install from source

```console
$ cmake -S . -B build -DLIBTMUX_BUILD_TESTS=OFF -DLIBTMUX_BUILD_EXAMPLES=OFF
```

```console
$ cmake --build build
```

```console
$ cmake --install build --prefix ~/.local
```

Then, from any project:

```cmake
find_package(libtmux REQUIRED)
target_link_libraries(your_target PRIVATE libtmux::libtmux)
```

[`examples/consume/`](examples/consume/) is that project, three files long.
Outside CMake, the installed `libtmux.pc` carries the same flags.

### Git submodule

```console
$ git submodule add \
    https://github.com/libtmux/libtmux-cxx.git \
    third_party/libtmux
```

```cmake
add_subdirectory(third_party/libtmux)
target_link_libraries(your_target PRIVATE libtmux::libtmux)
```

### vcpkg

This repository is a [vcpkg git registry](docs/vcpkg-registry.md): vcpkg
resolves `libtmux` by version from it. It is not in vcpkg's curated registry.

Declare the dependency in `vcpkg.json` first, with no registry file yet:

```json
{
  "name": "your-project",
  "version": "0.1.0",
  "dependencies": ["libtmux"]
}
```

Pin vcpkg's own baseline before naming a registry. **Order matters:** vcpkg
refuses a registry until the default registry has a baseline, even for the
command that adds one.

```console
$ vcpkg x-update-baseline --add-initial-baseline
```

Now add `vcpkg-configuration.json` beside the manifest, leaving `baseline`
empty for the next command to fill:

```json
{
  "registries": [
    {
      "kind": "git",
      "repository": "https://github.com/libtmux/libtmux-cxx",
      "baseline": "",
      "packages": ["libtmux"]
    }
  ]
}
```

```console
$ vcpkg x-update-baseline
```

That writes a commit of this repository into `baseline`. Re-run it to move to
a newer release.

```cmake
find_package(libtmux CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE libtmux::libtmux)
```

The [MCP server](#libtmux-mcp-server) is a vcpkg feature of `libtmux`. Ask for
it by name:

```json
{
  "dependencies": [{ "name": "libtmux", "features": ["mcp"] }]
}
```

[`docs/vcpkg-registry.md`](docs/vcpkg-registry.md#the-mcp-feature) covers where
the program installs, its socket options, and the Windows triplets.

### Build options

| Option | Default | What it does |
|---|---|---|
| `LIBTMUX_CXX_STANDARD` | `23` | `20` uses `tl::expected`: a system one, or the pinned fallback |
| `LIBTMUX_BUILD_TESTS` | on if top-level | POSIX suite with tmux and GoogleTest; native psmux smoke on Windows |
| `LIBTMUX_BUILD_EXECUTION_TESTS` | off | Exercise the optional stdexec adapter with the POSIX test suite |
| `LIBTMUX_BUILD_EXAMPLES` | on if top-level | POSIX programs or the native Windows psmux preview in [`examples/`](examples/README.md) |
| `LIBTMUX_BUILD_TESTING_LIBRARY` | on with tests or examples on POSIX; off on Windows | Install the POSIX private-server fixture |
| `LIBTMUX_BUILD_MCP_SERVER` | off | Build the [MCP server](#libtmux-mcp-server), which needs a JSON parser; Windows exposes its psmux-safe subset |
| `LIBTMUX_BUILD_FUZZERS` | off | Build the POSIX parser fuzzers |
| `LIBTMUX_FETCH_DEPS` | off | Download what is missing instead of failing |

- `LIBTMUX_FETCH_DEPS` is off by default: a build that needs the network says so
  and stops.
- It covers every dependency, the C++20 lane's `tl::expected` included: the
  build looks for an installed one first, and says what to install when there is
  none.
- The upstream `tl::expected` v1.1.0 install is accepted, although that release
  declares version 1.0.0.
- The installed package locates a system `tl::expected` for
  `find_package(libtmux)` consumers, and its pkg-config file names the include
  directories.

## Find sessions, windows and panes

The blocks below continue from [Quick start](#quick-start). Each names what it
is given on its first line and uses these includes
([`examples/05-readme.cpp`](examples/05-readme.cpp) runs them all):

```cpp
#include <algorithm>
#include <chrono>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <libtmux/libtmux.hpp>
```

### [`Server::sessions`][ref-server-sessions]: what tmux has now

To use tmux's `-L` selector, open the socket by name. To use the socket
inherited by a process started inside tmux, open it from the environment.
[`Server::at_socket_name`][ref-server-at_socket_name],
[`Server::from_env`][ref-server-from_env]

For the user’s tmux server, [`Server::at_default`][ref-server-at_default]
checks `LIBTMUX_SOCKET_PATH` first, then `LIBTMUX_SOCKET`. With neither set,
tmux selects the server.

[`Server::sessions`][ref-server-sessions] lists sessions;
[`Server::windows`][ref-server-windows] and
[`Server::panes`][ref-server-panes] are its siblings:

```cpp
// Given: const libtmux::Server& server
const auto sessions = server.sessions();
if (!sessions.has_value()) {
  std::cerr << std::format("{}\n", sessions.error());
  return 1;
}

for (const libtmux::Session& session : *sessions) {
  std::cout << std::format("{} has {} window(s)\n", session.name(),
                           session.window_count());
}
```

This prints one line per session. A [`Session`][ref-session] holds what tmux
said when you listed it;
[`Window::refresh`](#windowrefresh-read-an-entity-again) reads it again.

### [`Pane::window`][ref-pane-window]: walk up and down

Every entity knows the server it came from, so [`Pane::window`][ref-pane-window]
and [`Pane::session`][ref-pane-session] reach its parents, and
[`Session::windows`][ref-session-windows] and
[`Window::panes`][ref-window-panes] its children, without a target string:

```cpp
// Given: const libtmux::Pane& pane
// Every entity knows the server it came from, so it can reach its children
// and its parents without a target string.
const auto window = pane.window();
const auto owner = pane.session();
if (window.has_value() && owner.has_value()) {
  std::cout << std::format("{} is in {}, in {}\n", pane, *window, *owner);
}
```

This prints which window and session a pane is in. Each relation call is a new
read.

### [`Window::refresh`][ref-window-refresh]: read an entity again

An entity is one row of the listing that produced it, so reading a field costs
nothing and never fails, and answers for the moment it was listed.
[`Window::refresh`][ref-window-refresh] returns a new value and leaves the old
one as it was:

```cpp
// Given: const libtmux::Session& session
// An entity holds the row its listing returned. Ask again to read the
// present.
const auto editor = session.new_window({.name = "editor"});
if (!editor.has_value()) {
  std::cerr << std::format("{}\n", editor.error());
  return 1;
}
if (const auto renamed = editor->rename("renamed"); !renamed.has_value()) {
  std::cerr << std::format("{}\n", renamed.error());
  return 1;
}

std::cout << std::format("held: {}\n", editor->name()); // still "editor"

const auto now = editor->refresh();
if (now.has_value()) {
  std::cout << std::format("now: {}\n", now->name()); // "renamed"
}
```

This prints `held: editor`, then `now: renamed`.

## Query with typed filters

A [`FilterExpr`][ref-filterexpr] is built from typed fields. Fields compose
with `&&`, `||` and `!`, and [`matching`][ref-matching] applies an expression to
a listing you hold, as a standard range.
[Concepts][topic-queries] explains how a query narrows from a server to a pane.

### [`matching`][ref-matching]: find the pane you mean

[`first`][ref-first] returns a `const libtmux::Pane*` for the first match
or `nullptr` for an empty range. This sends Escape to an active editor pane.

```cpp
// Given: const libtmux::Server& server
{
  const auto panes = server.panes();
  if (!panes.has_value()) {
    std::cerr << std::format("{}\n", panes.error());
    return 1;
  }

  // Find the active pane running an editor, and press Escape in it.
  auto editing =
      *panes | libtmux::matching(libtmux::pane::command.ends_with("nvim") &&
                                 libtmux::pane::active);

  const auto* pane = libtmux::first(editing);
  if (pane == nullptr) {
    std::cerr << "no active editor pane matched\n";
    return 1;
  }
  if (const auto sent = pane->send_key("Escape"); !sent.has_value()) {
    std::cerr << std::format("{}\n", sent.error());
    return 1;
  }
  std::cout << std::format("sent Escape to {}\n", pane->id());
}
```

This prints `sent Escape to` and the pane ID. Keep `panes` and `editing` alive
while using the pointer. Erasing the row or reallocating its vector
invalidates the pointer.

Expressions combine, and an expression owns what it compares against, so one
built from a local string still works after that string has gone:

```cpp
// Given: const libtmux::Server& server
// A filter is built from typed fields. Filters compose with `&&`, `||` and
// `!`, and applying one gives a standard range.
{
  const auto panes = server.panes();
  if (!panes.has_value()) {
    std::cerr << std::format("{}\n", panes.error());
    return 1;
  }
  const auto interesting =
      (libtmux::pane::command == "bash" || libtmux::pane::command == "zsh") &&
      !libtmux::pane::dead;

  for (const libtmux::Pane& shell : *panes | libtmux::matching(interesting)) {
    std::cout << std::format("{} is a live shell, {} columns wide\n", shell.id(),
                             shell.width());
  }

  // An expression owns what it compares against, so this one still works
  // after the string it was built from has gone out of scope.
  const auto by_name = [] {
    const std::string wanted = std::string{"edi"} + "tor";
    return libtmux::window::name == wanted;
  }();

  const auto windows = server.windows();
  if (windows.has_value()) {
    auto matching_windows = *windows | libtmux::matching(by_name);
    const auto found = std::ranges::distance(matching_windows);
    std::cout << std::format("{} window(s) called editor\n", found);
  }
}
```

This prints one line per live shell, then how many windows are called `editor`.

### [`window::index`][ref-numberfieldhandle]: sort, count and project

A field handle ([`NumberFieldHandle`][ref-numberfieldhandle],
[`BoolFieldHandle`][ref-boolfieldhandle],
[`StringFieldHandle`][ref-stringfieldhandle]) is the accessor as well as the
name, so the vocabulary that filters also sorts, counts and projects:

```cpp
// Given: const libtmux::Server& server
// A handle reads a row, so the name that filters also projects, and a flag
// handle is a predicate on its own. The standard algorithms take them as
// they are, with no lambda naming the accessor a second time.
const auto windows = server.windows();
if (windows.has_value() && !windows->empty()) {
  std::vector<libtmux::Window> ordered = *windows;
  std::ranges::sort(ordered, {}, libtmux::window::index);

  const auto active = std::ranges::count_if(ordered, libtmux::window::active);
  const libtmux::Window widest =
      std::ranges::max(ordered, {}, libtmux::window::width);
  const auto count = ordered.size();
  const auto summary =
      std::format("{} of {} active, widest {}\n", active, count, widest);
  std::cout << summary;
}
```

A [`FilterExpr`][ref-filterexpr] is itself a predicate, so
`std::ranges::count_if(*windows, libtmux::window::width > 40)` asks a typed
question of any standard algorithm.

### [`exactly_one`][ref-exactly_one]: exactly one, or say why not

[`exactly_one`][ref-exactly_one] returns a reference wrapper for a single
match or an error for zero or several matches. It and [`first`][ref-first]
take a named forward range that yields lvalue references.

```cpp
// Given: const libtmux::Server& server
// `exactly_one` replaces a `.size() == 1` check, and says why it failed.
const auto panes = server.panes();
if (!panes.has_value()) {
  std::cerr << std::format("{}\n", panes.error());
  return 1;
}
if (panes->empty()) {
  std::cerr << "no panes to read\n";
  return 1;
}
auto addressed = *panes | libtmux::matching(libtmux::pane::id == panes->at(0).id());

if (const auto one = libtmux::exactly_one(addressed); one.has_value()) {
  std::cout << std::format("exactly one: {}\n", one->get());
}

// And when it is not one, the answer says which way it went wrong.
const auto missing = libtmux::pane::command == "no-such-command";
auto absent = *panes | libtmux::matching(missing);

if (const auto none = libtmux::exactly_one(absent); !none.has_value()) {
  std::cout << std::format("not one: {}\n", libtmux::to_string(none.error()));
}
```

This prints `exactly one:` with the pane, then `not one:` with the reason.

### [`first_owned`][ref-first_owned]: keep a matching pane

[`first_owned`][ref-first_owned] copies the match from this temporary view
into `std::optional<libtmux::Pane>`, which is empty when nothing matches.

```cpp
// Given: const libtmux::Server& server
std::optional<libtmux::Pane> selected;
{
  const auto panes = server.panes();
  if (!panes.has_value()) {
    std::cerr << std::format("{}\n", panes.error());
    return 1;
  }
  selected = libtmux::first_owned(*panes | libtmux::matching(libtmux::pane::active));
}

if (!selected.has_value()) {
  std::cerr << "no active pane matched\n";
  return 1;
}
std::cout << std::format("kept pane {}\n", selected->id());
```

This prints `kept pane` and its ID after the listing has gone out of scope.
Use [`exactly_one_owned`][ref-exactly_one_owned] to require a unique match.
The [standalone query example](examples/api/query.cpp) covers both lookups.

[Build and run it against the installed package][example-api-build].

### Fields refuse the wrong question

The compiler rejects a question a field cannot answer. Each of these is a build
error ([`tests/compile/`](tests/compile/)):

| Will not compile | Why |
|---|---|
| [`pane::active.starts_with("1")`](tests/compile/flag_field_has_no_string_operations.cpp) | A flag renders as `1` or `0`; comparing that text is the mistake |
| [`pane::width.contains("8")`](tests/compile/numeric_field_has_no_string_operations.cpp) | A size compares as a number, where 9 is less than 10 rather than after it |
| [`window::name > 5`](tests/compile/string_field_has_no_ordering.cpp) | Ordering a name as text is a different question from ordering numbers |

## Type into a pane and wait

### [`Session::new_window`][ref-session-new_window]: build a layout

[`Session::new_window`][ref-session-new_window] and
[`Window::split`][ref-window-split] build an arrangement without composing a tmux
argument, [`Window::resize`][ref-window-resize] and
[`Pane::set_width`][ref-pane-set_width] size it, and
[`Pane::send_line`][ref-pane-send_line] types text and Enter in one call:

```cpp
// Given: const libtmux::Session& session
// Build an arrangement without composing a single tmux argument.
{
  const auto editor = session.new_window({.name = "editor"});
  if (!editor.has_value()) {
    std::cerr << std::format("{}\n", editor.error());
    return 1;
  }

  const auto logs = editor->split({.horizontal = true, .percentage = 30});
  if (!logs.has_value()) {
    std::cerr << std::format("{}\n", logs.error());
    return 1;
  }

  // A window and a pane are sized by separate calls.
  if (const auto sized = editor->resize(120, 40); !sized.has_value()) {
    std::cerr << std::format("{}\n", sized.error());
    return 1;
  }
  if (const auto widened = logs->set_width(40); !widened.has_value()) {
    std::cerr << std::format("{}\n", widened.error());
    return 1;
  }

  // Text and Enter in one invocation, which is what running a command in a
  // pane means. `send_text` and `send_key` stay available for the times the
  // two halves are separate acts.
  if (const auto sent = logs->send_line("journalctl -f"); !sent.has_value()) {
    std::cerr << std::format("{}\n", sent.error());
    return 1;
  }
}
```

Every target is the id tmux gave the object, so a window called `my:window`
cannot redirect an operation.

[`Pane::kill`][ref-pane-kill], [`Window::kill`][ref-window-kill] and
[`Session::kill`][ref-session-kill] close what they name.

### [`Pane::wait_for_text`][ref-pane-wait_for_text]: wait for what a command prints

[`Pane::wait_for_text`][ref-pane-wait_for_text] returns a
[`WaitResult`][ref-waitresult]; [`WaitOptions`][ref-waitoptions] sets the
timeout, and [`WaitPath`][ref-waitpath] says whether a control-mode `%output`
notification or a capture answered:

```cpp
// Given: const libtmux::Pane& shell
// Type a command, then wait for what it prints. The terminal echoes the typed
// line too, so wait for text the answer has and the typed line lacks.
const auto answered =
    shell.send_line("echo \"6 x 7 = $((6 * 7))\"").and_then([&shell] {
      return shell.wait_for_text("6 x 7 = 42", {.timeout = std::chrono::seconds{5}});
    });
if (!answered.has_value()) {
  std::cerr << std::format("{}\n", answered.error());
  return 1;
}
if (!answered->matched()) {
  const std::string_view detail =
      answered->reason.has_value() && !answered->reason->empty()
          ? std::string_view{*answered->reason}
          : libtmux::to_string(answered->outcome);
  std::cerr << std::format("wait ended without a match: {}\n", detail);
  return 1;
}
std::cout << "the pane answered 6 x 7 = 42\n";
```

This prints `the pane answered 6 x 7 = 42`.

More: [pane interaction][topic-pane] and [waiting and retrying][topic-waiting].

### [`Pane::capture`][ref-pane-capture]: read what a pane shows

[`Pane::capture`][ref-pane-capture] reads the visible screen.
[`CaptureOptions`][ref-captureoptions] can include scrollback.

The line views from [`capture_lines`][ref-capture_lines] borrow from the
captured string. Keep `visible` alive and its string storage intact while
using the views.

```cpp
// Given: const libtmux::Pane& pane
const auto visible = pane.capture();
if (!visible.has_value()) {
  std::cerr << std::format("{}\n", visible.error());
  return 1;
}
const auto lines = libtmux::capture_lines(*visible);
if (!lines.empty()) {
  std::cout << std::format("first line: {}\n", lines.front());
}

const auto history = pane.capture({.whole_history = true});
if (!history.has_value()) {
  std::cerr << std::format("{}\n", history.error());
  return 1;
}
std::cout << std::format("{} bytes including scrollback\n", history->size());
```

This prints the first captured line and the byte count including scrollback.

A capture larger than [`CaptureOptions::output_limit`][ref-captureoptions]
fails with [`FailureKind::truncated`][ref-failurekind]; it never returns
shortened text.

## When things fail

Direct command calls return an [`expected`][ref-expected] holding the result
or a [`CommandFailure`][ref-commandfailure].
See [errors and exceptions][topic-errors].

The optional [stdexec adapter](docs/execution.md) delivers command failures
through `set_error`. `stdexec::sync_wait` can throw that `CommandFailure`.

### [`FailureKind`][ref-failurekind]: why a call did not answer

A caller can tell "you asked wrongly" from "tmux said no" from "tmux never
answered" by the [`FailureKind`][ref-failurekind] of a
[`CommandFailure`][ref-commandfailure]:

```cpp
// Given: const libtmux::Server& server
// Failures are values with a kind, so a caller can tell "you asked wrongly"
// from "tmux said no" from "tmux never answered".
const auto gone = server.run({"kill-session", "-t", "=no-such-session"});
if (!gone.has_value()) {
  switch (gone.error().kind) {
  case libtmux::FailureKind::validation:
    std::cout << "the request was malformed before it was sent\n";
    break;
  case libtmux::FailureKind::unsupported:
    std::cout << "this backend cannot provide the operation safely\n";
    break;
  case libtmux::FailureKind::refused:
    std::cout << std::format("tmux refused it: {}\n", gone.error().diagnostic);
    break;
  case libtmux::FailureKind::timeout:
    std::cout << "tmux did not answer in time\n";
    break;
  default:
    std::cout << std::format("{}\n", gone.error());
    break;
  }
}
```

This prints that tmux refused to kill a session that does not exist.

| Kind | Means |
|---|---|
| `validation` | The request was malformed; it never left the process |
| `unsupported` | The selected backend cannot provide the operation safely |
| `spawn`, `pre_exec`, `pipe` | tmux could not be started or talked to |
| `timeout` | A deadline expired |
| `refused` | tmux ran and said no |
| `missing` | The object is gone. tmux itself reports this as empty fields and exit zero |
| `truncated` | The answer did not fit the limit given |

[`DeliveryStatus`][ref-deliverystatus] says how far the command got:

| Delivery | Means |
|---|---|
| `not_started` | tmux definitely did not receive the command; blind retry is safe |
| `written` | the complete request reached the transport, but no terminal reply did |
| `replied` | tmux produced a terminal reply |
| `indeterminate` | the transport cannot prove whether tmux saw or completed it |

### [`expected`][ref-expected]: compose calls without nesting

Direct command calls share a failure type. In this chain, a failed session
lookup skips the pane lookup and returns the session error.

```cpp
// Given: const libtmux::Server& server; const libtmux::Session& session
const auto columns =
    server.session(session.name())
        .and_then([](const libtmux::Session& s) { return s.active_pane(); })
        .transform([](const libtmux::Pane& p) { return p.width(); });
std::cout << std::format("the active pane is {} columns wide\n",
                         columns.value_or(-1));
```

A caller who wants an exception at a boundary asks for one: `.value()` throws
[`bad_expected_access`][ref-bad_expected_access] of
[`CommandFailure`][ref-commandfailure], the same type in both builds. The library
never throws it itself.

### [`Server::run`][ref-server-run]: anything tmux can do

[`Server::run`][ref-server-run] sends any tmux command, and
[`Pane::expand`][ref-pane-expand] expands a format against a pane. Nothing here
is a dead end, whether or not the typed surface has named it yet:

```cpp
// Given: const libtmux::Pane& pane; const libtmux::Server& server
// Anything tmux knows and this library does not name yet: ask it directly,
// with a format string expanded against a pane.
const auto running = pane.expand("#{pane_current_command}");
if (running.has_value()) {
  std::cout << std::format("running {}\n", *running);
}

// Or run a command and read its output; tmux's answer ends in a newline.
const auto answer = server.run({"display-message", "-p", "#{version}"});
if (answer.has_value()) {
  std::cout << std::format("tmux {}", *answer);
}
```

This prints the command running in the pane, then `tmux ` and its version.

### Borrowing diagnostics

C++20 and C++23 builds reject temporary owners passed to
[`capture_lines`][ref-capture_lines], [`parse`][ref-parse],
[`children_of`][ref-children_of] or [`parent_of`][ref-parent_of] with a
deleted-function error.

A compiler that supports deletion reasons in C++26 mode names the owner to
keep alive. Run the [capture probe][example-capture-refusal] from the checkout
with Clang 20 and libc++ 18.

```console
$ clang++-20 \
    -std=c++2c \
    -stdlib=libc++ \
    -I include \
    -fsyntax-only \
    tests/compile/capture_lines_refuses_a_temporary.cpp
```

```text
error: call to deleted function 'capture_lines': keep the input string alive while using the line views
```

## Options

### [`Session::set_option`][ref-session-set_option]: set an option, read it back

Options are read and written where tmux scopes them: server, session, window,
pane.

[`Session::set_option`][ref-session-set_option] writes one and
[`Session::option`][ref-session-option] reads it. A value inherited from a wider
scope is reported as inherited ([`OptionEntry`][ref-optionentry]):

```cpp
// Given: const libtmux::Session& session
// Options are read and written where tmux scopes them.
if (const auto stored = session.set_option("@project", "libtmux");
    !stored.has_value()) {
  std::cerr << std::format("{}\n", stored.error());
  return 1;
}

const auto project = session.option("@project");
if (project.has_value()) {
  std::cout << std::format("@project is {}\n", project->value);
}
```

This prints `@project is libtmux`.

A hook runs a tmux command when an event fires.
[`Session::set_hook`][ref-session-set_hook] sets one on a session and
[`Session::hooks`][ref-session-hooks] lists them;
[`ServerOptions::set_global_hook`][ref-serveroptions-set_global_hook]
(`server.options().set_global_hook(...)`) sets one for every session.

More: [options and hooks][topic-options].

## Batches, chains and control mode

Four ways to send typed work, plus a raw control stream:

| | What it is | Failure |
|---|---|---|
| **[Call][ref-server-run]** | One command, one process | Reported on the call |
| **[Async][ref-commandruntime]** | One process per accepted command in an explicit runtime | Immediate refusal outside; later failure on the operation |
| **[Batch][ref-commandbatch]** | One tmux invocation, one fail-fast group | Partially applied, not rolled back |
| **[Chain][ref-chain]** | Validated as it is built | A bad target is caught before tmux is reached |
| **[Control][ref-connection]** | One connection held open | Ordered reply blocks before a private request boundary |

[Control mode versus one-shot commands][topic-transports] explains when to
choose each.

### [`Chain`][ref-chain]: refuse a bad batch before tmux

A [`Chain`][ref-chain] refuses a target it cannot address before reaching tmux
at all, so a malformed batch costs nothing:

```cpp
// A chain refuses a target it cannot address before reaching tmux at all,
// so a malformed batch costs nothing.
libtmux::Chain chain;
chain.new_window("a:b", "unreachable");
std::cout << std::format("chain valid: {}\n", chain.valid()); // false
```

This prints `chain valid: false`.

### [`Server::run_chain`][ref-server-run_chain]: several commands, one process

[`Server::run_chain`][ref-server-run_chain] sends a chain as one tmux
invocation, and [`Server::run_batch`][ref-server-run_batch] does the same for a
[`CommandBatch`][ref-commandbatch]:

```cpp
// Given: const libtmux::Server& server; const libtmux::Session& session
// A chain that passes validation is one tmux process, its commands run in
// order. tmux stops at the first one that fails, so a failed chain is
// partly applied, not rolled back.
const auto target = session.name();
libtmux::Chain setup;
setup.new_window(target, "chained").split_window(target, "chained");

const auto applied = server.run_chain(setup);
if (!applied.has_value()) {
  std::cerr << std::format("{}\n", applied.error());
  return 1;
}
const auto commands = setup.batch().size();
std::cout << std::format("{} commands, one tmux process\n", commands);
```

This prints `2 commands, one tmux process`.

### [`Server::control`][ref-server-control]: hear changes as they happen

[`Server::control`][ref-server-control] opens a [`Connection`][ref-connection]
to one session. [`Connection::events`][ref-connection-events] waits for what
tmux reports, so nothing polls:

```cpp
// Given: const libtmux::Server& server; const libtmux::Session& session
// Hold one control connection open, then let tmux say what changed.
auto connected = server.control(session.id());
if (!connected.has_value()) {
  std::cerr << std::format("{}\n", connected.error().message);
  return 1;
}
auto connection = *std::move(connected);

const auto watched = session.new_window({.name = "watched"});
if (!watched.has_value()) {
  std::cerr << std::format("{}\n", watched.error());
  return 1;
}

std::string added;
const auto wait = std::chrono::seconds{10};
const auto deadline = std::chrono::steady_clock::now() + wait;
for (const auto& event : connection.events(deadline)) {
  if (event.kind == libtmux::NotificationKind::window_add &&
      watched->id() == event.window) {
    added = std::string{event.window};
    break;
  }
}
if (added.empty()) {
  std::cerr << "tmux never reported the new window\n";
  return 1;
}
std::cout << std::format("window added: {}\n", added);
```

This prints `window added:` and the id tmux gave the new window.

- **Needs tmux 3.7.** An older daemon is refused before any client attaches
  ([why](docs/compatibility.md#control-mode)).
- **Notifications.** `take_notifications` is a single draining cursor; for two
  consumers, open a [`NotificationWatch`][ref-notificationwatch].
- **One-shot commands.** A `Server` call runs a tmux client process; use a
  `Connection` for notification streams.
- **Windows.** psmux rejects control mode.

[`parse`][ref-parse] returns views into the notification's body. Keep its
storage alive while using the views, or copy fields you need later. See the
`window_add` handler in the [streaming example](examples/06-streaming.cpp).

More: the [control transport design](docs/design/control-transport.md).

### [`Server::over_control`][ref-server-over_control]: no process per call

[`Server::over_control`][ref-server-over_control] returns a
[`Server`][ref-server] whose commands travel over held-open control clients.
The calls stay the same:

```cpp
// Given: const libtmux::Server& server; const libtmux::Session& session
// The same Server calls, sent over held-open control clients instead of
// starting a tmux process for each one.
const auto controlled = server.over_control(session.id());
if (!controlled.has_value()) {
  std::cerr << std::format("{}\n", controlled.error());
  return 1;
}
const auto listed = controlled->sessions();
if (!listed.has_value()) {
  std::cerr << std::format("{}\n", listed.error());
  return 1;
}
std::cout << std::format("{} session(s) listed over control\n", listed->size());
```

This prints `1 session(s) listed over control`. It needs tmux 3.7, like
[`Server::control`][ref-server-control].

## Bounded asynchronous commands

### [`Server::try_submit`][ref-server-try_submit]: submit, wait, or walk away

A [`CommandRuntime`][ref-commandruntime] owns the transport threads and a fixed
admission capacity. [`Server::try_submit`][ref-server-try_submit] returns a
[`CommandOperation`][ref-commandoperation] to wait on, detach or cancel:

```cpp
// Given: const libtmux::Server& server
// Submit one command to a bounded runtime, then wait for its result.
const libtmux::CommandRuntimeConfig config{.capacity = 1U};
auto started = libtmux::CommandRuntime::start(config);
if (!started.has_value()) {
  std::cerr << std::format("{}\n", started.error());
  return 1;
}
auto pool = *std::move(started);

auto job = server.try_submit(pool, {"display-message", "-p", "submitted"});
if (!job.has_value()) { // Refused before admission.
  std::cerr << std::format("{}\n", job.error());
  return 1;
}
const auto reply = std::move(*job).wait();
if (!reply.has_value()) { // Failed after admission.
  std::cerr << std::format("{}\n", reply.error());
  return 1;
}
std::cout << std::format("answered: {}", *reply);

if (const auto shutdown = pool.close(); shutdown.failure.has_value()) {
  std::cerr << std::format("{}\n", *shutdown.failure);
  return 1;
}
```

This prints `answered: submitted`.

- **Refused before admission** (a full, stopped or moved-from runtime, an
  invalid command): the outer `unexpected`, safe to retry once fixed.
- **Failed after admission:** the operation's result; its
  [`DeliveryStatus`][ref-deliverystatus] says what the transport can prove.
- **An expired [`wait_for`][ref-commandoperation-wait_for]** leaves the command
  running; [`request_cancel`][ref-commandoperation-request_cancel] asks the
  transport to withdraw it.
- **Observers** run only when you call
  [`CommandRuntime::dispatch_ready`][ref-commandruntime-dispatch_ready];
  [`CommandRuntime::close`][ref-commandruntime-close] blocks until the threads
  stop.

More: [`docs/runtime.md`](docs/runtime.md) covers admission, capacity,
cancellation, counters and shutdown.

With NVIDIA stdexec, include `<libtmux/execution.hpp>` and use
[`command_sender`][ref-command-sender]. After the runtime admits the command,
the scheduler worker can run other work while tmux finishes it.

The [sender guide](docs/execution.md) covers delivery, cancellation and when
it is safe to destroy a scheduler's thread pool.

## Testing your own tmux tools

Writing something that drives tmux on POSIX? The fixture this project's own
suite runs on ships with the package. Ask for it by name:

```cmake
find_package(libtmux REQUIRED COMPONENTS testing)
target_link_libraries(your_tests PRIVATE libtmux::testing)
```

### [`ScopedTmuxServer::start`][ref-test-scopedtmuxserver-start]: a private server for a suite

[`ScopedTmuxServer`][ref-test-scopedtmuxserver] gives a suite a server on its own
socket, and [`SocketNamespace::consumer`][ref-test-socketnamespace] names the
suite that left a stray directory:

```cpp
#include <format>
#include <iostream>

#include <libtmux/libtmux.hpp>
#include <libtmux/testing/scoped_server.hpp>
```

```cpp
// A private tmux for a suite of your own, gone when the scope ends.
auto fixture = libtmux::test::ScopedTmuxServer::start(
    {.socket_namespace = libtmux::test::SocketNamespace::consumer("my-suite")});
if (!fixture.has_value()) {
  std::cerr << std::format("{}\n", fixture.error());
  return 1;
}
const auto under_test =
    libtmux::Server::at_socket_path(fixture->socket_path().string());
if (!under_test.has_value()) {
  std::cerr << std::format("{}\n", under_test.error());
  return 1;
}
const auto fixture_sessions = under_test->sessions();
if (!fixture_sessions.has_value()) {
  std::cerr << std::format("{}\n", fixture_sessions.error());
  return 1;
}
std::cout << std::format("sessions on it: {}\n", fixture_sessions->size());
```

This prints the number of sessions on the private server.

- **Cleanup.** The server has its own `TMUX_TMPDIR` and is killed, its tree
  removed, when the scope ends, even when the test fails.
- **Never the default server.** A suite that uses it ends somebody else's
  session.
- **Any framework.** It links none: GoogleTest, Catch2 and doctest all work.

**[Testing API reference →](docs/api-testing.md)** ·
**[How this project tests →](tests/README.md)** ·
**[A worked consumer →](examples/tests/README.md)**

## Packages

- [`libtmux`](#libtmux): the library. Typed, value-semantic servers, sessions,
  windows and panes; the core links nothing.
- [`libtmux::testing`](#libtmuxtesting): a private tmux server for your own
  tests, installed as a CMake component.
- [`tmux-workspace`](#tmux-workspace): a command that loads, captures and
  converts tmuxp-style workspace files.
- [`libtmux-mcp-server`](#libtmux-mcp-server): a Model Context Protocol server,
  so an agent can drive tmux.

### [`libtmux`](https://github.com/libtmux/libtmux-cxx/tree/master/include/libtmux)

Typed, value-semantic control of tmux servers, sessions, windows and panes.

Reference: [API][ref-index], [getting started][guide-start],
[concepts][guide-concepts], [public headers](include/libtmux/README.md),
[changelog](CHANGELOG.md).

[`Server::capabilities`][ref-server-capabilities] reports what a
[`Server`][ref-server] handle can promise without starting tmux, so a program
can choose a workflow before its first command.
[`ServerCapabilities`][ref-servercapabilities] answers `supports(...)` for each
[`ServerFeature`][ref-serverfeature]:

```cpp
// Given: const libtmux::Server& server
// Ask what this server promises before choosing a workflow. The answer comes
// from the handle: it starts no process and cannot fail.
const libtmux::ServerCapabilities capabilities = server.capabilities();
const bool pane_io = capabilities.supports(libtmux::ServerFeature::pane_io);
std::cout << std::format("{} over {}: pane input and output supported: {}\n",
                         libtmux::to_string(capabilities.implementation),
                         libtmux::to_string(capabilities.backend), pane_io);
```

[`Server::available`][ref-server-available] adds the tmux release, which
`supports` never reads: it answers `false` for control mode where
[`Server::control`][ref-server-control] refuses the daemon's release. It can run
tmux, so it returns an `expected`.

### [`libtmux::testing`](https://github.com/libtmux/libtmux-cxx/tree/master/include/libtmux/testing)

A private tmux server for your own tests, removed when the scope ends. POSIX
only.

Reference: [Testing with libtmux][guide-testing],
[`ScopedTmuxServer`][ref-test-scopedtmuxserver],
[testing API](docs/api-testing.md),
[a suite that uses it](#testing-your-own-tmux-tools),
[changelog](CHANGELOG.md).

A [`TeardownReport`][ref-test-teardownreport] passed to
[`ScopedTmuxServer::start`][ref-test-scopedtmuxserver-start] collects what
teardown did, including anything it could not clean up:

```cpp
// A private server, and the messages its teardown recorded.
{
  const auto report = std::make_shared<libtmux::test::TeardownReport>();
  {
    auto scoped = libtmux::test::ScopedTmuxServer::start({
        .socket_namespace = libtmux::test::SocketNamespace::consumer("report"),
        .teardown_report = report,
    });
    if (!scoped.has_value()) {
      std::cerr << std::format("{}\n", scoped.error());
      return 1;
    }
  }
  for (const std::string& message : report->messages) {
    std::cout << std::format("teardown: {}\n", message);
  }
}
```

### [`tmux-workspace`](https://github.com/libtmux/libtmux-cxx/tree/master/apps/workspace)

Loads, captures, converts and imports tmuxp-style workspace files from the
command line. Optional; POSIX only.

Reference: [command manual][ws-cli], [`load`][ws-load],
[workspace configuration][ws-configuration],
[README](apps/workspace/README.md), [changelog](apps/workspace/CHANGELOG.md).

Build and install it:

```console
$ cmake -S . -B build/workspace \
    -DLIBTMUX_BUILD_WORKSPACE_CLI=ON \
    -DLIBTMUX_FETCH_DEPS=ON \
    -DLIBTMUX_BUILD_TESTS=OFF \
    -DLIBTMUX_BUILD_EXAMPLES=OFF \
    && cmake --build build/workspace \
    && cmake --install build/workspace --prefix ~/.local
```

With a workspace file saved as `project.yaml`, load it on a socket named
`project` without attaching:

```console
$ tmux-workspace load \
    -L project \
    -d \
    ./project.yaml
```

### [`libtmux-mcp-server`](https://github.com/libtmux/libtmux-cxx/tree/master/apps/mcp)

A [Model Context Protocol](https://modelcontextprotocol.io) server over stdio,
so an agent can drive tmux.

Reference: [overview][mcp-index], [tool reference][mcp-tools],
[connecting a client][mcp-guide], [README](apps/mcp/README.md),
[changelog](apps/mcp/CHANGELOG.md).

Build and install it:

```console
$ cmake -S . -B build/mcp \
    -DLIBTMUX_BUILD_MCP_SERVER=ON \
    -DLIBTMUX_FETCH_DEPS=ON \
    -DLIBTMUX_BUILD_TESTS=OFF \
    -DLIBTMUX_BUILD_EXAMPLES=OFF \
    && cmake --build build/mcp \
    && cmake --install build/mcp --prefix ~/.local
```

Register it with Claude Code, limited to the
[`inspect`][mcp-toolset-inspect] toolset:

```console
$ claude mcp add tmux \
    -e LIBTMUX_TOOLSETS=inspect \
    -- ~/.local/bin/libtmux-mcp-server --socket-name libtmux-agent
```

## What it leaves out

- **Workspaces from a config file.** [tmuxp] already does that;
  [`examples/workspace/`](examples/workspace/README.md) reads the same documents
  if you need it inside a C++ program, and [`tmux-workspace`](#tmux-workspace)
  loads them from the command line.
- **Scripting.** A shell script calling `tmux` is a fine answer to a one-off.
  This earns its keep when the thing you are writing has to *read* tmux's state
  and decide something.
- **Python.** Use [libtmux] — it is the original, has a wider surface, and this
  port is measured against it.
- **Live objects.** An entity is a snapshot taken when it was listed; ask again
  with [`Window::refresh`][ref-window-refresh] for the present.
- **Persistent control mode on Windows.** The psmux integration uses one
  `tmux.exe` subprocess per call.

## Support and status

- **Pre-1.0.** The public API can change without a deprecation period.
  Each release's [changelog](CHANGELOG.md) lists breaking changes.
- **tmux 3.3a or newer.** `tmux 3.3` and
  [release candidates](https://libtmux.org/en/tmux/guides/tmux-support/#release-candidates)
  are below the floor ([`Version`][ref-version] orders `3.7 < 3.7a < 3.7b`).
  Older daemons fail with [`FailureKind::unsupported`][ref-failurekind] before
  dispatch ([`Server::check_release()`][ref-server-check_release]).
- **C++ and build.** C++23 (Clang 17+ with libc++, GCC 13+ with libstdc++, or
  Visual Studio 2022 17.3+), or
  C++20 with `LIBTMUX_CXX_STANDARD=20` and `tl::expected`; CMake 3.25 or
  newer.
- **Platforms.** Linux (WSL included) is tested in CI; macOS and the
  [Windows preview](#windows-through-psmux) are best effort. Child processes do
  not inherit unrelated descriptors
  ([`docs/runtime.md`](docs/runtime.md#child-process-descriptors)).
- **Compatibility gates.** Known tmux defects are refused before dispatch or
  avoided by typed calls such as [`Pane::break_out`][ref-pane-break_out]; see
  [`docs/compatibility.md`](docs/compatibility.md),
  [`capabilities.json`](capabilities.json), and
  [design commitments](docs/design/commitments.md).

| Optional feature | Needs |
|---|---|
| Control mode, and `wait_for_text` streaming | tmux 3.7 |
| Named buffer operations, such as `Buffer::remove` | tmux 3.4 |
| Mirrored `main-*` layout presets | tmux 3.5 |
| JSON saved layouts | tmux 3.8 |

### Windows through psmux

An experimental x64 desktop preview, built with Visual Studio 2022, that
reaches a Windows terminal through [psmux]. It serves what it can prove and
refuses the rest; [`docs/windows.md`](docs/windows.md) lists both.

- **Use** [`Server::at_default()`][ref-server-at_default] or
  [`Server::at_socket_name(...)`][ref-server-at_socket_name], with psmux's
  `tmux.exe` alias installed.
- **Ask first.** [`Server::capabilities()`][ref-server-capabilities] says what
  is served; a typed call psmux cannot target safely returns
  [`FailureKind::unsupported`][ref-failurekind] with `delivery == not_started`.
- **Not available:** `-S` socket paths, persistent control mode, clients,
  buffers, options and hooks, session and window creation, pane input and
  capture.
- **Raw escape hatches.** [`Server::run`][ref-server-run], batches and chains
  pass argv through psmux's line protocol, where a semicolon can start another
  command.
- **Trust the server.** A server-side `command-alias` can redefine a command,
  so a read method is not guaranteed to read.
- **Best effort.** CI builds the preview and runs no psmux test.

To check a build, run the native smoke from a Developer PowerShell in a
Windows-path checkout, with a psmux `tmux.exe` on `PATH`:

```console
$ cmake --preset windows-psmux
```

```console
$ cmake --build --preset windows-psmux
```

```console
$ ctest --preset windows-psmux --no-tests=error
```

## AI policy

Use these packages with AI tools as you like. When contributing, check what you
submit and wait for a maintainer's invitation before preparing a pull request.
See the [AI policy](https://libtmux.org/en/meta/ai-policy/), also kept as
[AI_POLICY.md](https://github.com/libtmux/.github/blob/HEAD/AI_POLICY.md).

## Contributing

- [CONTRIBUTING.md](.github/CONTRIBUTING.md) covers getting a build, what a
  change needs to carry, and the gate to run before opening a pull request.
- Test each capability against real tmux using the private server fixture.
- [WRITING.md](.github/WRITING.md) covers the prose: the README, the changelog,
  release notes, commit messages, and what a header comment owes a caller.

## License

MIT. See [LICENSE](LICENSE).

Other language ports and companion APIs are indexed at
[libtmux.org](https://libtmux.org/).

[example-api-build]: examples/api/README.md#build-a-standalone-consumer
[example-capture-refusal]: tests/compile/capture_lines_refuses_a_temporary.cpp
[guide-concepts]: https://libtmux.org/en/cxx/latest/concepts/
[guide-start]: https://libtmux.org/en/cxx/latest/guides/getting-started/
[guide-testing]: https://libtmux.org/en/cxx/latest/guides/testing-with-libtmux/
[libtmux]: https://libtmux.git-pull.com
[mcp-guide]: https://libtmux.org/en/cxx/latest/mcp/guides/
[mcp-index]: https://libtmux.org/en/cxx/latest/mcp/
[mcp-tools]: https://libtmux.org/en/cxx/latest/mcp/tools/
[mcp-toolset-inspect]: https://libtmux.org/en/cxx/latest/mcp/reference/libtmux-mcp-toolset-inspect/
[psmux]: https://github.com/psmux/psmux
[ref-bad_expected_access]: https://libtmux.org/en/cxx/latest/reference/libtmux-bad_expected_access/
[ref-boolfieldhandle]: https://libtmux.org/en/cxx/latest/reference/libtmux-boolfieldhandle/
[ref-capture_lines]: https://libtmux.org/en/cxx/latest/reference/libtmux-capture_lines/
[ref-captureoptions]: https://libtmux.org/en/cxx/latest/reference/libtmux-captureoptions/
[ref-chain]: https://libtmux.org/en/cxx/latest/reference/libtmux-chain/
[ref-children_of]: https://libtmux.org/en/cxx/latest/reference/libtmux-children_of/
[ref-commandbatch]: https://libtmux.org/en/cxx/latest/reference/libtmux-commandbatch/
[ref-command-sender]: https://libtmux.org/en/cxx/latest/reference/libtmux-command_sender/
[ref-commandfailure]: https://libtmux.org/en/cxx/latest/reference/libtmux-commandfailure/
[ref-commandoperation-request_cancel]: https://libtmux.org/en/cxx/latest/reference/libtmux-commandoperation-request_cancel/
[ref-commandoperation-wait_for]: https://libtmux.org/en/cxx/latest/reference/libtmux-commandoperation-wait_for/
[ref-commandoperation]: https://libtmux.org/en/cxx/latest/reference/libtmux-commandoperation/
[ref-commandruntime-close]: https://libtmux.org/en/cxx/latest/reference/libtmux-commandruntime-close/
[ref-commandruntime-dispatch_ready]: https://libtmux.org/en/cxx/latest/reference/libtmux-commandruntime-dispatch_ready/
[ref-commandruntime]: https://libtmux.org/en/cxx/latest/reference/libtmux-commandruntime/
[ref-connection-events]: https://libtmux.org/en/cxx/latest/reference/libtmux-connection-events/
[ref-connection]: https://libtmux.org/en/cxx/latest/reference/libtmux-connection/
[ref-deliverystatus]: https://libtmux.org/en/cxx/latest/reference/libtmux-deliverystatus/
[ref-exactly_one]: https://libtmux.org/en/cxx/latest/reference/libtmux-exactly_one/
[ref-exactly_one_owned]: https://libtmux.org/en/cxx/latest/reference/libtmux-exactly_one_owned/
[ref-expected]: https://libtmux.org/en/cxx/latest/reference/libtmux-expected/
[ref-failurekind]: https://libtmux.org/en/cxx/latest/reference/libtmux-failurekind/
[ref-filterexpr]: https://libtmux.org/en/cxx/latest/reference/libtmux-filterexpr/
[ref-first]: https://libtmux.org/en/cxx/latest/reference/libtmux-first/
[ref-first_owned]: https://libtmux.org/en/cxx/latest/reference/libtmux-first_owned/
[ref-index]: https://libtmux.org/en/cxx/latest/reference/
[ref-matching]: https://libtmux.org/en/cxx/latest/reference/libtmux-matching/
[ref-notificationwatch]: https://libtmux.org/en/cxx/latest/reference/libtmux-notificationwatch/
[ref-numberfieldhandle]: https://libtmux.org/en/cxx/latest/reference/libtmux-numberfieldhandle/
[ref-optionentry]: https://libtmux.org/en/cxx/latest/reference/libtmux-optionentry/
[ref-pane-break_out]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-break_out/
[ref-pane-capture]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-capture/
[ref-pane-expand]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-expand/
[ref-pane-kill]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-kill/
[ref-pane-send_line]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-send_line/
[ref-pane-session]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-session/
[ref-pane-set_width]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-set_width/
[ref-pane-wait_for_text]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-wait_for_text/
[ref-pane-window]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane-window/
[ref-pane]: https://libtmux.org/en/cxx/latest/reference/libtmux-pane/
[ref-parent_of]: https://libtmux.org/en/cxx/latest/reference/libtmux-parent_of/
[ref-parse]: https://libtmux.org/en/cxx/latest/reference/libtmux-parse/
[ref-server-at_default]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-at_default/
[ref-server-at_socket_name]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-at_socket_name/
[ref-server-at_socket_path]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-at_socket_path/
[ref-server-available]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-available/
[ref-server-capabilities]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-capabilities/
[ref-server-check_release]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-check_release/
[ref-server-control]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-control/
[ref-server-from_env]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-from_env/
[ref-server-kill_on_exit]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-kill_on_exit/
[ref-server-new_session]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-new_session/
[ref-server-over_control]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-over_control/
[ref-server-panes]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-panes/
[ref-server-run]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-run/
[ref-server-run_batch]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-run_batch/
[ref-server-run_chain]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-run_chain/
[ref-server-sessions]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-sessions/
[ref-server-startable_at_socket_path]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-startable_at_socket_path/
[ref-server-try_submit]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-try_submit/
[ref-server-windows]: https://libtmux.org/en/cxx/latest/reference/libtmux-server-windows/
[ref-serveroptions-set_global_hook]: https://libtmux.org/en/cxx/latest/reference/libtmux-serveroptions-set_global_hook/
[ref-server]: https://libtmux.org/en/cxx/latest/reference/libtmux-server/
[ref-servercapabilities]: https://libtmux.org/en/cxx/latest/reference/libtmux-servercapabilities/
[ref-serverfeature]: https://libtmux.org/en/cxx/latest/reference/libtmux-serverfeature/
[ref-session-hooks]: https://libtmux.org/en/cxx/latest/reference/libtmux-session-hooks/
[ref-session-kill]: https://libtmux.org/en/cxx/latest/reference/libtmux-session-kill/
[ref-session-new_window]: https://libtmux.org/en/cxx/latest/reference/libtmux-session-new_window/
[ref-session-option]: https://libtmux.org/en/cxx/latest/reference/libtmux-session-option/
[ref-session-set_hook]: https://libtmux.org/en/cxx/latest/reference/libtmux-session-set_hook/
[ref-session-set_option]: https://libtmux.org/en/cxx/latest/reference/libtmux-session-set_option/
[ref-session-windows]: https://libtmux.org/en/cxx/latest/reference/libtmux-session-windows/
[ref-session]: https://libtmux.org/en/cxx/latest/reference/libtmux-session/
[ref-stringfieldhandle]: https://libtmux.org/en/cxx/latest/reference/libtmux-stringfieldhandle/
[ref-test-scopedtmuxserver-start]: https://libtmux.org/en/cxx/latest/reference/libtmux-test-scopedtmuxserver-start/
[ref-test-scopedtmuxserver]: https://libtmux.org/en/cxx/latest/reference/libtmux-test-scopedtmuxserver/
[ref-test-socketnamespace]: https://libtmux.org/en/cxx/latest/reference/libtmux-test-socketnamespace/
[ref-test-teardownreport]: https://libtmux.org/en/cxx/latest/reference/libtmux-test-teardownreport/
[ref-version]: https://libtmux.org/en/cxx/latest/reference/libtmux-version/
[ref-waitoptions]: https://libtmux.org/en/cxx/latest/reference/libtmux-waitoptions/
[ref-waitpath]: https://libtmux.org/en/cxx/latest/reference/libtmux-waitpath/
[ref-waitresult]: https://libtmux.org/en/cxx/latest/reference/libtmux-waitresult/
[ref-window-kill]: https://libtmux.org/en/cxx/latest/reference/libtmux-window-kill/
[ref-window-panes]: https://libtmux.org/en/cxx/latest/reference/libtmux-window-panes/
[ref-window-refresh]: https://libtmux.org/en/cxx/latest/reference/libtmux-window-refresh/
[ref-window-resize]: https://libtmux.org/en/cxx/latest/reference/libtmux-window-resize/
[ref-window-split]: https://libtmux.org/en/cxx/latest/reference/libtmux-window-split/
[ref-window]: https://libtmux.org/en/cxx/latest/reference/libtmux-window/
[tmuxp]: https://tmuxp.git-pull.com
[topic-errors]: https://libtmux.org/en/cxx/latest/topics/errors-and-exceptions/
[topic-options]: https://libtmux.org/en/cxx/latest/topics/options-and-hooks/
[topic-pane]: https://libtmux.org/en/cxx/latest/topics/pane-interaction/
[topic-queries]: https://libtmux.org/en/cxx/latest/concepts/queries/
[topic-transports]: https://libtmux.org/en/cxx/latest/concepts/transports/
[topic-waiting]: https://libtmux.org/en/cxx/latest/topics/waiting-and-retry/
[ws-cli]: https://libtmux.org/en/cxx/latest/workspace/cli/
[ws-configuration]: https://libtmux.org/en/cxx/latest/workspace/configuration/
[ws-load]: https://libtmux.org/en/cxx/latest/workspace/cli/load/
