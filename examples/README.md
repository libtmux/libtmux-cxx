# Examples

Programs that read top to bottom, plus larger consumers. The POSIX examples
are CTest cases that run against a tmux server of their own. The Windows psmux
example has a [native runner](windows/README.md), and
[`consume/`](consume/README.md) never contacts tmux.

```console
$ cmake --build --preset cxx-dev --target libtmux_example_01_tour
```

```console
$ ./build/cxx-dev/examples/libtmux_example_01_tour
```

After building the `cxx-dev` preset, run the examples through CTest:

```console
$ ctest --preset cxx-dev -L example --output-on-failure
```

The POSIX examples use the public `libtmux::testing` fixture to start a
private server and clean it up. [`tests/`](tests/README.md) shows how to use
the fixture in your own test suite.

To build these programs outside the library tree, first
[install the library and its testing component](api/README.md#build-a-standalone-consumer).
Configure the examples against that prefix:

```console
$ cmake -S examples -B build/examples -G Ninja \
    -DCMAKE_PREFIX_PATH="$PWD/build/api-prefix" \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_CXX_FLAGS=-stdlib=libc++
```

```console
$ cmake --build build/examples
```

```console
$ ctest --test-dir build/examples -L example --output-on-failure
```

## Complete API programs

[`api/`](api/README.md) contains standalone programs for construction, listings,
relations, creation, filtering, input, and capture. Each has its own entry point
and error handling and can be built against an installed package.

## The short ones

| Example | Reads as | Shows |
|---|---|---|
| [`01-tour.cpp`](01-tour.cpp) | Five minutes with the library | Connect, look around, act, read the result. Sessions, windows, panes, buffers, copy mode, formats. |
| [`02-workspace.cpp`](02-workspace.cpp) | Building an arrangement | Windows, splits, layouts, options, environment — without composing a single tmux argument. |
| [`03-filter.cpp`](03-filter.cpp) | Finding things | Typed fields, standard ranges, and cardinality that cannot throw. |
| [`04-errors.cpp`](04-errors.cpp) | What failure looks like | Inspect a command failure and its delivery status before retrying. |
| [`05-readme.cpp`](05-readme.cpp) | The README, compiled | The API snippets quoted in the README. |
| [`06-streaming.cpp`](06-streaming.cpp) | Watch a control connection (tmux 3.7+) | Read events and pane output from a blocking range. In a POSIX event loop, wait on the notification descriptor and match a new window by ID. |
| [`07-windows-psmux.cpp`](07-windows-psmux.cpp) | The Windows preview | Connect to an existing session and make exact, read-only entity queries. Its [native runner](windows/README.md) also wraps the MCP server in an isolated fixture. |
| [`08-quickstart.cpp`](08-quickstart.cpp) | The README's quick start | A whole program on a private server: start a session, type a command, wait for its answer. Its output is compared with [`08-quickstart.out`](08-quickstart.out). |
| [`09-command-senders.cpp`](09-command-senders.cpp) | Release a pending command on one scheduler worker | A stdexec sender waits for a tmux signal. A second sender on the same worker delivers it. The [sender guide](../docs/execution.md) shows how to enable and run it. |
| [`10-session-handoff.cpp`](10-session-handoff.cpp) | Follow a session through a rename | Look up the exact name, then check a local application token when reopening the session by ID. |

If you read one, read [`04-errors.cpp`](04-errors.cpp) second. The error model
is the part of this library least like the Python one.

### Quoting code in the README

The top-level README quotes [`08-quickstart.cpp`](08-quickstart.cpp) whole and
named regions of [`05-readme.cpp`](05-readme.cpp) verbatim. A region is a span
between two markers carrying the same name, unique in the file:

```cpp
  // #region chain
  // A chain refuses a target it cannot address before reaching tmux at all,
  // so a malformed batch costs nothing.
  libtmux::Chain chain;
  chain.new_window("a:b", "unreachable");
  std::cout << std::format("chain valid: {}\n", chain.valid()); // false
  // #endregion chain
```

[`check_readme.py`](../scripts/docs/check_readme.py) fails when a block matches no
region, and when a region nothing quotes goes stale. Edit the example, run it,
then bring the quote across:

```console
$ uv run scripts/docs/check_readme.py \
    --fix \
    --readme README.md \
    --readme include/libtmux/README.md \
    --readme docs/runtime.md \
    --readme docs/execution.md
```

`--fix` matches a block to a region by its first line; a block that matches
none is left alone and reported.

## Consuming the package from outside

[`consume/`](consume/README.md) is a complete project that finds the installed package
and links it — nothing else. It is the shortest answer to "what do I put in my
`CMakeLists.txt`":

```cmake
find_package(libtmux REQUIRED)
target_link_libraries(your_target PRIVATE libtmux::libtmux)
```

## The workspace builder

[`workspace/`](workspace/README.md) is larger, and is not really an example: it is a
consumer that exists to put weight on the public surface and report where that
surface is awkward. It builds a described session, and reads
[tmuxp](https://tmuxp.git-pull.com) documents.

It keeps its YAML parser to itself, so the library links none of it. What
tmuxp's own documents found is in
[`docs/design/workspace-corpus.md`](../docs/design/workspace-corpus.md).

```console
$ ./build/cxx-dev/examples/workspace/tmuxp_corpus_probe ~/src/tmuxp/examples/*.yaml
```

## Related

- [The library](../README.md) — what these are examples of
- [`apps/mcp`](../apps/mcp/README.md) — the other consumer, from the side a
  model sees
- [`tests/`](../tests/README.md) — where behaviour is pinned rather than shown
