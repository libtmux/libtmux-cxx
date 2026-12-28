# Contributing

Thanks for looking. This is a C++ port of
[libtmux](https://libtmux.git-pull.com), and it is held to the same standard as
the original: nothing merges that is not proven against a real tmux.

The public API is still evolving. During the `0.1.x` series, a change to an
exported name or signature can ship without a deprecation period. Record how
callers should update their code in the changelog.

How this project writes prose — README, changelog, release notes, commit
messages, API documentation, and source comments — is set out separately in
[`WRITING.md`](WRITING.md). Read that before changing any of it. For layer
ownership, boundaries, and review rules, read [`REVIEW.md`](../REVIEW.md).

## Building

The default C++23 library uses the standard library. The C++20 build uses
`tl::expected`. See the [installation guide](../README.md#installation) for
consumer toolchains, the [optional stdexec adapter](../docs/execution.md) and the
[Windows psmux preview](../README.md#windows-through-psmux).

On Linux, the `cxx-dev` preset uses Ninja, CMake 3.25 or newer and clang
18.1.3 with libc++. Put tmux 3.3a or newer on `PATH`. Use tmux 3.7 or newer
to exercise control mode and notification streaming. The preset builds the
tests, examples, workspace CLI and MCP server and fetches their pinned
dependencies when needed.

```console
$ cmake --preset cxx-dev && cmake --build --preset cxx-dev
```

## Running the tests

```console
$ ctest --preset cxx-dev --no-tests=error
```

If that passes, you have everything. [`tests/README.md`](../tests/README.md)
explains what those tests are and why none of them mock tmux.

To test locally against other tmux matrix versions (`3.0a` onward, `preview`,
or git refs) on Linux or macOS, install them with
[`libtmux/mise-tmux`](https://github.com/libtmux/mise-tmux) (`v0.1.0`):

```console
$ mise plugins install tmux https://github.com/libtmux/mise-tmux
$ mise install tmux@3.3a tmux@3.8
```

Activate a release with `mise use tmux@3.3a` or run against it with
`mise exec tmux@3.3a -- ctest --preset cxx-dev --no-tests=error`.

### Never share a tmux server

Several libtmux ports run their suites on this kind of machine at once, and a
tmux server is shared state keyed only by its socket. Two suites on one socket
end each other's sessions, and the failure reads like a real bug in whichever
one noticed first.

The fixture already handles this: every test server gets a private tree and its
own socket, with `TMUX` and `TMUX_PANE` erased from the child environment. Use
[`ScopedTmuxServer`](../include/libtmux/testing/scoped_server.hpp); do not start
tmux another way in a test. It ships as `libtmux::testing`, behind
`find_package(libtmux COMPONENTS testing)`, so a suite outside this repository
uses the same one rather than reinventing it. Pass
`SocketNamespace::consumer("your-suite")` so a stray directory names who left
it.

ctest also clears every variable that selects a server and points
`TMUX_TMPDIR` into the build tree, and a test binary run by hand refuses to
start until it is set up the same way; [`tests/README.md`](../tests/README.md)
has the details.

A one-off probe does the same by hand:

```console
$ export TMUX_TMPDIR="$(mktemp -d -p /tmp libtmux-cxx-spike-XXXXXX)"
```

Then `unset TMUX TMUX_PANE`, address the server with `-L` or `-S` under that
directory, `kill-server` when finished, and remove the tree.

Never run a bare `tmux` command against the default server while working here.
It is somebody's real session, and a stray `kill-server` takes their work with
it.

### Run a program by hand on a socket of your own

The library, `tmux-workspace` and `libtmux-mcp-server` pass tmux no socket
unless `LIBTMUX_SOCKET_PATH` or `LIBTMUX_SOCKET` names one, so a program you run
yourself reaches the server tmux picks: the one `TMUX` names inside a pane, and
otherwise your default one. The tests never do, because ctest sandboxes them.
To keep a shell session off your own server, start one on a private socket and
export the variable from a `.env` file. `.gitignore` keeps `.env` out of the
tree and nothing packages it:

```console
$ socket=/tmp/libtmux-cxx-dev.sock
$ tmux -f /dev/null -S "$socket" new-session -d
$ echo "LIBTMUX_SOCKET_PATH=$socket" > .env
$ set -a; . ./.env; set +a
```

Stop that server by naming its socket, never with a bare `tmux kill-server`:

```console
$ tmux -S "$socket" kill-server
```

### Check the socket-path budget before macOS does

`sockaddr_un::sun_path` holds 104 bytes on macOS and 108 on Linux, and macOS
spends around sixty of them on `$TMPDIR` before this fixture adds anything:
`/var/folders/...` canonicalises to `/private/var/...`. A name or a nested
directory that costs ten bytes passes every Linux lane and fails there with
nothing but `File name too long`. `socket_path_fits` in the fixture reports that
case rather than letting tmux fail obscurely.

A test that starts a second server *inside* the fixture's tree pays for both
names at once. The fixture spends `libtmux-cxx-<label>-XXXXXX` on its private
directory, and the MCP suite then adds a socket such as `tmux-<uid>/default`
beneath it. Keep `SocketNamespace::consumer` labels to eight characters, which
fits under the temporary directory below.

Run the suite under a temporary directory as long as the one macOS gives:

```console
$ BASE=/tmp/$(printf 'm%.0s' $(seq 1 52)) && mkdir -p "$BASE" && TMPDIR="$BASE" ctest --preset cxx-dev --no-tests=error; rmdir "$BASE"
```

## Checks that must pass

Run what CI runs. The six build lanes disagree often enough to be worth the
time — clang with libc++, GCC with libstdc++, the C++20 build over
`tl::expected`, and the sanitizers, including a C++20 sanitizer lane that
repeats ASan and UBSan against libstdc++:

```console
$ (set -e; for p in \
    cxx-dev \
    cxx-sanitize \
    cxx-sanitize-cxx20 \
    cxx-tsan \
    cxx-gcc \
    cxx20; do \
    cmake --preset "$p"; \
    cmake --build --preset "$p"; \
    ctest \
      --preset "$p" \
      --no-tests=error; \
  done)
```

`cxx-sanitize` is also the fault-injection lane: it is the one build that sets
`LIBTMUX_ENABLE_FAULT_INJECTION`, so the seams reaching error paths a caller
cannot provoke — a thread that will not start, an allocation that fails while a
result is published — are compiled in and their tests run. Every other lane
builds the library a consumer links, and a test there asserts the archive
exports no seam at all. Tests that need one skip by name when it is absent.

```console
$ uv run --project scripts --locked python scripts/mutate/mutate.py \
    --preset cxx-dev
```

> [!WARNING]
> The mutation runner edits sources in place and puts each back as it goes. Do
> not commit or build from the tree while it runs. A commit taken during a run
> once captured a `load-buffer` without the flag naming its buffer, and the diff
> read like ordinary work.

Formatting and static analysis are configured in the repository and enforced by
CI, so there is nothing to argue about:

```console
$ git ls-files '*.cpp' '*.hpp' | xargs clang-format -i
```

The support scripts under [`scripts/`](../scripts/README.md) are typed Python.
CI runs Ruff and ty over these scripts and the Sphinx configuration on
Python 3.10. Pytest runs the scripts’ tests and doctests.

```console
$ uv run --project scripts --locked \
  --python 3.10 ruff format \
  --config scripts/pyproject.toml \
  --check scripts docs/conf.py
```

```console
$ uv run --project scripts --locked \
  --python 3.10 ruff check \
  --config scripts/pyproject.toml scripts docs/conf.py
```

```console
$ uv run --project scripts --locked \
  --python 3.10 ty check \
  --project scripts \
  --error-on-warning scripts docs/conf.py
```

```console
$ uv run --project scripts --locked --python 3.10 pytest scripts
```

[`SCRIPTS.md`](SCRIPTS.md) says what may stay under `scripts/`.

The API reference is generated from the public headers, and CI fails when it
drifts from them:

```console
$ uv run scripts/docs/api_index.py \
    --include include/libtmux \
    --output docs/api.md
```

A change to the generator's parser is checked against a focused fixture as
well. Rewrite its golden file after reading the diff, never before:

```console
$ uv run scripts/docs/api_index.py --write-fixture
```

The same headers are the Doxygen input libtmux.org renders, and CI fails on a
warning there because a warning always means prose did not survive the parse:

```console
$ doxygen Doxyfile
```

The README quotes `examples/05-readme.cpp` and `examples/08-quickstart.cpp`.
The sender guide quotes `examples/09-command-senders.cpp` and its output.
CTest runs the programs against private tmux servers. Check the quotes with:

```console
$ uv run scripts/docs/check_readme.py \
    --readme README.md \
    --readme include/libtmux/README.md \
    --readme docs/runtime.md \
    --readme docs/execution.md
```

Edit the example, never the block in the README, then bring the quote across:

```console
$ uv run scripts/docs/check_readme.py \
    --fix \
    --readme README.md \
    --readme include/libtmux/README.md \
    --readme docs/runtime.md \
    --readme docs/execution.md
```

Matching the code is not the same as pasting it: a region quoted mid-`main()`
can compile there while depending on a binding a reader's own file does not
have. Each `#region` must also compile as the only code in its own
translation unit, so a region that needs something declares it on its first
line as `// Given: <type> <name>` (repeated for more than one, separated by
`;`), which becomes that line in the README too:

```console
$ uv run scripts/docs/check_example_isolation.py
```

This repository is also a vcpkg registry, and the versions database can drift
from the ports beside it:

```console
$ uv run scripts/vcpkg/vcpkg_registry.py check
```

The library and each program keep a `CHANGELOG.md`, and each program installs
its own under `share/doc/`. Each one opens with its package's name, holds an
`## Unreleased` section and lists the same releases as the root file:

```console
$ uv run scripts/docs/check_changelogs.py
```

The tmux versions CI runs come from one manifest,
[`scripts/ci_plan/tmux_matrix.json`](../scripts/ci_plan/tmux_matrix.json). Adding a release
there is the whole change to CI, and this names each page that has to say so:

```console
$ uv run scripts/ci_plan/ci_check.py
```

### Running CI against any tmux

A push and a pull request run the oldest and newest released tmux in
[the table](#compatibility). Any other tmux runs on demand: dispatch `ci.yml`
from any branch with `scope=custom` and a comma-separated `tmux-ref`, each item
a release, a tag, a branch or a 40-hex commit from
[github.com/tmux/tmux](https://github.com/tmux/tmux).

```console
$ gh workflow run ci.yml --ref my-branch -f scope=custom -f tmux-ref=3.6b,master
```

`cxx-compiler` changes the toolchain of that job, as `clang-N` or `gcc-N`, and
repeats each tmux ref once per compiler. `scope=full` runs the whole table,
`master` and the refusal cells, as a release does.

```console
$ gh workflow run ci.yml --ref my-branch -f scope=custom -f tmux-ref=3.8 -f cxx-compiler=gcc-14
```

`tmate=on-failure` opens an
[`action-tmate`](https://github.com/mxschmitt/action-tmate) SSH session after a
failing leg, and `tmate=before-tests` opens one before the tests run. Only the
account that dispatched the run can connect, so it needs a public SSH key on its
GitHub profile. The plan accepts a session on exactly one leg, which means one
`tmux-ref` and at most one `cxx-compiler`.

```console
$ gh workflow run ci.yml --ref my-branch -f scope=custom -f tmux-ref=3.7b -f tmate=on-failure
```

The dispatch form is only available once `ci.yml` carries the inputs on the
default branch. This prints the legs a dispatch would run, without a runner:

```console
$ uv run scripts/ci_plan/ci_plan.py matrix --event workflow_dispatch --scope custom --tmux-ref 3.6b,master
```

Each dispatch is its own run: it does not cancel the push run on its branch,
and another dispatch does not cancel it.

## Pull requests

**Every capability needs a test against real tmux.** Not a mock, not a recorded
transcript — an integration test that starts a server, does the thing, and reads
back what tmux says happened. That is what makes a passing suite mean anything.

**A passing gate is evidence only once it has been shown able to fail.** Pair a
new test with a deliberate break that proves it bites; that is what
[the mutation catalogue](../scripts/mutate/README.md) does for the
suite as a whole.

For bug fixes and behavioural changes (against `origin/master`, or
`<pre_fix_head>` when fixing a defect introduced earlier in the same pull
request), temporarily restore modified non-test C++ files and remove newly
added production C++ files while keeping `tests/` and `libtmux::testing`
intact:

```console
$ : "${BITE_TEST:?set BITE_TEST to the regression test}" && \
  wt=$(mktemp -d) && \
  git worktree add --quiet --detach "$wt" HEAD && \
  ( cd "$wt" && \
    base=${BITE_BASE:-origin/master} && \
    git diff --name-only --no-renames "$base" HEAD | \
    grep -E '^(include|src|apps|tools)/.*\.(c|h)pp$' | \
    grep -Ev '^(include/libtmux|src)/testing/' \
      > bite.files && \
    git restore --source="$base" --worktree \
      --pathspec-from-file=bite.files && \
    { { cmake --preset cxx-dev && \
        cmake --build --preset cxx-dev && \
        ctest --preset cxx-dev --no-tests=error \
          -R "$BITE_TEST"; } 2>&1 | \
      tee bite.log; \
      grep -E '\*\*\*(Failed|Exception)' bite.log | \
        grep -F -- "$BITE_TEST"; } ); \
  bite=$?; \
  git worktree remove --force "$wt"; \
  test "$bite" -eq 0
```

This runs in a disposable `git worktree` at `HEAD`, so the checkout and any
uncommitted edit stay untouched; commit the change first. Set `BITE_TEST` to
the test's `ctest` name. `BITE_BASE` defaults to `origin/master`; set it to the
pre-fix commit when the defect was introduced earlier in the same pull request.
The command succeeds only when the runner reports that test as failed, and it
prints the failure line. A missing runner, a build error or an import error
prints no such line, so it is not a bite. Check that the printed failure is the
assertion that describes the defect.

**Errors are returned, never thrown.** The library reports failure as
`expected<T, CommandFailure>`, and that is not a style preference: it is the
whole error model. A `throw` in the library is a design change, not an
implementation detail.

**The typed surface should refuse what tmux would refuse.** If a mistake can be
caught at compile time, catch it there and add a case to
[`tests/compile/`](../tests/compile/) proving it stays caught. A refusal that
quietly stops refusing is a silent API regression.

**No dependencies in the core.** The library links nothing. The MCP server is
allowed a JSON parser because it is a program, not a library, and it is off by
default.

Keep the change narrowly scoped. Unrelated cleanup belongs in its own commit, or
its own pull request. Commit format is in [`WRITING.md`](WRITING.md).

## Review

Check [`REVIEW.md`](../REVIEW.md) alongside four questions, in this order:

1. **Would the test fail without the fix?** If the change is a bug fix and the
   test passes on the unfixed tree, the test is not testing it.
2. **Which compatibility class is this?** Source, ABI, behavioural or wire — the
   vocabulary is in [`WRITING.md`](WRITING.md#compatibility-vocabulary). A
   change that moves one of them says so in its commit message, and lands in the
   changelog saying so.
3. **Is anything here unrelated to the stated change?** Formatting, renames and
   drive-by cleanup get their own commits so the behavioural diff stays
   reviewable.
4. **Does every commit stand on its own?** Not just the tip. A commit that
   builds only once the next one lands turns a `git bisect` report into a
   wrong answer, which is worse than no answer.

## Releases

**Never create a tag, and never push one.** The maintainer tags, and a tag
triggers the publish workflow.

The order a release keeps is fixed by vcpkg, because the portfile fetches a
release tarball by hash and that hash cannot exist before the tag does:

1. `VERSION` is bumped and committed, together with the
   `LIBTMUX_VERSION_*` macros in
   [`include/libtmux/version.hpp`](../include/libtmux/version.hpp). They are
   written out rather than generated so the headers stay readable without
   CMake, and `ValueSemantics.TheCompiledVersionMatchesTheLinkedOne` fails if
   the two disagree.
2. The maintainer pushes the tag.
   [`release.yml`](workflows/release.yml) refuses a tag that disagrees with
   `VERSION`, and one whose packages lack notes for the tag.
3. GitHub generates the tarball; only now does its hash exist.
4. The port's `version-semver` and `SHA512` are updated, and `x-add-version`
   records the new git-tree.

Step 4 therefore lands on a commit after the tag it describes, which is why a
consumer's baseline is the registry commit that follows the tag rather than the
tag itself. [`docs/vcpkg-registry.md`](../docs/vcpkg-registry.md) has the whole
of it.

### What a release ships

The library is consumed through the registry, so its release is a git-tree
rather than a file to download. The MCP server is a program, and is published
as one:

- A `libtmux-mcp-server-<version>-<platform>` binary per platform, each with a
  `.sha256` beside it, and the server's changelog as
  `CHANGELOG-libtmux-mcp-server-<version>.md`.
- An SPDX SBOM describing what went into the archive.
- A build provenance attestation, signed with a short-lived workflow identity
  rather than a stored key.

The release notes open with the tagged version's section from each package's
`CHANGELOG.md`. From a checkout of the tag, preview that part with
`uv run scripts/docs/check_changelogs.py --release-notes v0.1.0`, substituting
the tag being released. The release is published after the Linux and Windows
registry jobs pass.

The notes carry the source archive's `SHA512` and the line that checks a
binary, so a consumer never has to work out how:

```console
$ gh attestation verify <file> --repo libtmux/libtmux-cxx
```

A claim about an artifact belongs in the notes only when a reader can check it
with a command the notes give them.

## Compatibility

tmux 3.3a and newer, through `master`. CI tests the oldest and newest
released tmux, 3.3a and 3.8, on every pull request and every change to master.
A release builds and tests pinned compatibility cells from 3.3a through 3.8,
plus `master`. It also runs tmux 3.0a, 3.1c, 3.2a and 3.3 as refusal cells,
each a daemon of that release behind a 3.3a client. The handful of capabilities that need a later tmux are covered by tests that skip
below the release providing them — [the README](../README.md#compatibility)
lists them.

Linux and macOS are the supported platforms. macOS is supported on a
best-effort basis, and CI coverage for it is highly limited: CI runs no macOS
job. Windows is an experimental x64 desktop preview built with Visual Studio
2022 against a pinned [psmux](../README.md#windows-through-psmux), which is
supported on a best-effort basis with highly limited CI coverage (CI builds it
but runs no psmux test), and it is deliberately narrower: it serves exact
read-only entity queries and refuses what it cannot do safely with
`FailureKind::unsupported` rather than approximating it. A claim about this
library now carries a platform — say which one it holds on, and check
`Server::capabilities()` rather than assuming the POSIX surface.

Two standards are supported: C++23 over `std::expected`, and C++20 over pinned
`tl::expected` with `LIBTMUX_CXX_STANDARD=20`. They are not ABI-compatible, so
each lives in its own inline namespace and mixing them is a link error rather
than a program that reads the wrong bytes.

A patch release in the `0.1.x` series can break source or binary compatibility.
When a public type changes layout, advance both ABI namespaces and tell
downstream users to rebuild their C++ objects.

The support policy, stated rather than implied: the newest release is the only
one that gets fixes, there are no backports, and the tmux range moves only when
a release leaves upstream support or a capability the library needs arrives.
A change that would move either floor says so in its commit message and in the
changelog, because moving a floor breaks somebody's build by definition.

## Reporting a bug

Say which tmux version (`tmux -V`), which compiler and standard library, and
which preset. A reproduction that starts its own server is worth more than a
description — [`examples/`](../examples/README.md) has the shape of one.

Behaviour that differs from Python libtmux is worth reporting even if this
library's behaviour seems reasonable. Parity is the goal, and a deliberate
divergence should be written down as one.

## Security

Report vulnerabilities privately through
[GitHub's advisory form](https://github.com/libtmux/libtmux-cxx/security/advisories/new)
rather than a public issue.

## License

MIT. By contributing you agree your work is published under it. See
[LICENSE](../LICENSE).
