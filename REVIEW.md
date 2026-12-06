# Code and architecture review (`libtmux/libtmux-cxx`)

Posture: `experimental` (pre-1.0 C++20/C++23 library and programs for tmux;
align observable semantics, target resolution, capability contracts, and error
taxonomy with the libtmux ports documented at
[libtmux.org](https://libtmux.org) while expressing APIs in modern C++ value
and RAII idioms).

[Posture](https://github.com/libtmux/.github/blob/HEAD/CONTRIBUTING.md#posture)
defines `experimental`, `stable` and `private`.

Review the complete change against `<base>`, including untracked files. Report
all findings in one pass without editing files. Follow
[writing rules](.github/WRITING.md), [MCP rules](apps/mcp/AGENTS.md), and the
organization
[AI policy](https://github.com/libtmux/.github/blob/HEAD/AI_POLICY.md).

## 1. Layer ownership

| Layer | Paths and targets | Owns | Must not own |
| --- | --- | --- | --- |
| Public contract and core | `include/libtmux/`, `src/` | Inline C++23 (`std::expected`) and C++20 (`tl::expected`) ABI namespaces, `Server`/`Session`/`Window`/`Pane` entities, snapshots, `filter_expr` queries, `Chain` batching, `-C` control-mode client/notifications, and `expected<T, CommandFailure>` | Third-party dependencies, thrown C++ exceptions for tmux failures, test fault-injection seams when `LIBTMUX_ENABLE_FAULT_INJECTION=OFF`, or CLI/MCP schemas |
| Testing fixture library | `include/libtmux/testing/`, `src/testing/` (`libtmux::testing`) | `ScopedTmuxServer` (`tmux -f /dev/null` with `-L` / `-S` under `SocketNamespace` and `sun_path` budget checks) and `EnvironmentGuard` | Touching the default tmux server or leaking background daemons |
| Outer programs and tools | `apps/mcp/` (`libtmux-mcp-server`), `apps/workspace/` (`tmux-workspace`), `apps/matrix/`, `tools/mcp/` | Detached-safe MCP server, YAML workspace CLI, compatibility matrix driver, and client switcher consuming `libtmux` from outside | Raw `tmux` subprocess workarounds for missing `libtmux` APIs or duplicated wire parsing |
| Suites, examples, and packaging | `tests/` (`tests/compile/`, `tests/fuzz/`, `tests/windows/`), `examples/`, `benchmarks/`, `ports/`, `versions/`, `scripts/` | Real-tmux CTest suites, compile-time rejection proofs, parser fuzzers, `#region`-quoted examples, vcpkg registry metadata, and doc/CI/mutation tooling | Mocked tmux servers, unquoted `#region` drift, or unverified POSIX claims on the Windows `psmux` preview |

### Changing the map

Do not `BLOCK` against `<base>:REVIEW.md`'s prior owner row when a pull request
migrates an invariant cleanly to a single owner, updates callers, generated API
docs (`docs/api.md`), ABI namespaces (when public layout changes), tests, and
`REVIEW.md` in the same diff, and states the old and new owner in the pull
request description. Weigh any boundary-adapter or ownership-transfer
counter-case before blocking on placement.

### Rejected here

- **Program workarounds in `apps/mcp/` or `apps/workspace/`**: extend
  `include/libtmux/` and `src/` when outer programs need a tmux capability, and
  check C++23 (`std::expected`) and C++20 (`tl::expected`) builds together.
- **Exceptions, discarded results, or core dependencies**: reject `throw` for
  tmux failures in library paths, ignored `[[nodiscard]]` return values,
  third-party dependencies in core `libtmux`, or `NOLINT` / warning pragmas
  added to silence `clang-tidy` or sanitizer diagnostics.
- **Control-mode and subprocess lifecycle hazards**: check split-frame reads,
  octal escape decoding, `%begin`/`%end`/`%error` pairing, child process
  reaping, and cancellation/timeout teardown. Reject fixed `sleep` loops where
  `wait` helpers, format queries, or `%end` notifications provide deterministic
  readiness.
- **Unsandboxed tmux tests or socket-budget overflows**: live tests must use
  `ScopedTmuxServer` (`tmux -L` / `-S` with `-f /dev/null`, `TMUX` and
  `TMUX_PANE` cleared) and fit within the 104-byte macOS `sun_path` ceiling.
- **Capability-claim drift or Python copy-paste**: `README.md`, package
  READMEs, `docs/api.md`, `capabilities.json`, and `Server::capabilities()` may
  claim only implemented, tested behaviour across POSIX tmux and the Windows
  `psmux` preview; reject Python-era instructions (`## Python typing`).
- **Silent partial multi-step failure**: when a `Chain`, workspace build, or
  batch MCP call spans multiple side effects, verify what state persisted if
  step `N` fails and what `CommandFailure` reaches callers before retry.

## 2. Regression baseline and decision

1. For bug fixes and behavioural changes, reproduce the failure on `<base>`
   against a real `ScopedTmuxServer` (or in `tests/compile/` for compile-time
   refusals) rather than a mocked owner. When a follow-up commit fixes a defect
   introduced earlier in the same open pull request that did not exist on
   `<base>`, cite `<pre_fix_head>` and prove the regression test fails there.
2. Verify that restoring modified non-test `.cpp`/`.hpp` files and removing
   newly added production `.cpp`/`.hpp` files makes the new test fail for the
   expected reason, then restore production files and pass the CMake/CTest
   presets, `clang-format`, Doxygen/`api_index.py`, and `scripts/` gates. Track
   any temporary upstream workaround in `.github/workarounds.toml` when
   introduced.
3. Emit `BLOCK` or `NO FINDINGS` (plus optional non-blocking `NOTE` items).
   Every `BLOCK` must cite the file and broken rule or failing input, and state
   a concrete test, command, or code observation that would prove the finding
   wrong.

## 3. Verdict

These rules decide which findings block.

- **Base run**: A finding that code misbehaves shows its check run on `<base>`
  and on the change, with one line of output from each.
- **Existing and separate**: Behavior `<base>` already has does not block.
  Report it as a `NOTE`, unless the change adds a promise the behavior breaks;
  then the broken promise is the finding.
- **Unverified**: A gate nobody ran is unverified. Name the command that would
  run it. It holds the merge until someone runs it, and it does not make the
  verdict `BLOCK`.
- **Behavior defects**: A behavior defect blocks when a caller can reach it in
  a supported environment, or when it breaks a promise in the pull request
  description, a docstring, help text or the changelog. Otherwise it is a
  `NOTE`.
- **Checks and claims**: A weakened check, a rule written in a second place and
  a behavior claimed as tested with no test that bites block whether or not a
  caller reaches them.

