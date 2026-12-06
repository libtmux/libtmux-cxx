"""Tests for mutation-runner evidence selection."""

from __future__ import annotations

import hashlib
import json
import pathlib
import subprocess
import tempfile
import unittest

from mutate_runner import Mutation, _fingerprint, run


class MutationRunnerTest(unittest.TestCase):
    """Require the runner to prove both its binary and test selection."""

    def test_fingerprint_finds_a_windows_executable(self) -> None:
        """Recognize the executable suffix produced by native Windows builds."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            executable = (
                root
                / "build"
                / "windows-psmux"
                / "tests"
                / "windows"
                / "Debug"
                / "libtmux_windows_psmux_smoke.exe"
            )
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"windows executable")

            self.assertEqual(
                _fingerprint(root, "windows-psmux", "libtmux_windows_psmux_smoke"),
                hashlib.sha256(b"windows executable").hexdigest(),
            )

    def test_run_can_fingerprint_an_output_named_differently_from_its_target(
        self,
    ) -> None:
        """Track an executable whose OUTPUT_NAME differs from its CMake target."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.cpp"
            source.write_text("guard = true;\n", encoding="utf-8")
            executable = root / "build" / "cxx-dev" / "libtmux-mcp-server"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"before")
            builds = 0
            tests = 0

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                nonlocal builds, tests
                if argv[0] == "cmake":
                    builds += 1
                    if builds == 2:
                        executable.write_bytes(b"after")
                    elif builds == 3:
                        executable.write_bytes(b"restored")
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                if "--show-only=json-v1" in argv:
                    listing = json.dumps({"tests": [{"name": "protocol"}]}).encode()
                    return subprocess.CompletedProcess(argv, 0, listing, b"")
                tests += 1
                return subprocess.CompletedProcess(
                    argv, 1 if tests == 2 else 0, b"", b""
                )

            outcome = run(
                Mutation(
                    mutation_id="renamed-output",
                    path="guard.cpp",
                    find="true",
                    replace="false",
                    target="libtmux_mcp_server",
                    executable="libtmux-mcp-server",
                    guards="the renamed executable",
                    test_regex=r"^protocol$",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "killed")

    def test_run_uses_the_explicit_test_selector(self) -> None:
        """Run a target whose CTest name cannot be inferred from its target."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.cpp"
            source.write_text("guard = true;\n", encoding="utf-8")
            executable = (
                root
                / "build"
                / "windows-psmux"
                / "Debug"
                / "libtmux_windows_psmux_smoke.exe"
            )
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"before")
            commands: list[list[str]] = []
            builds = 0
            test_runs = 0

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                nonlocal builds, test_runs
                commands.append(argv)
                if argv[0] == "cmake":
                    builds += 1
                    if builds == 2:
                        executable.write_bytes(b"after")
                    elif builds == 3:
                        executable.write_bytes(b"restored")
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                if "--show-only=json-v1" in argv:
                    listing = json.dumps(
                        {"tests": [{"name": "windows.psmux-smoke"}]}
                    ).encode()
                    return subprocess.CompletedProcess(argv, 0, listing, b"")
                test_runs += 1
                status = 1 if test_runs == 2 else 0
                return subprocess.CompletedProcess(argv, status, b"", b"")

            selector = r"^windows[.]psmux-smoke$"
            outcome = run(
                Mutation(
                    mutation_id="windows-guard",
                    path="guard.cpp",
                    find="true",
                    replace="false",
                    target="libtmux_windows_psmux_smoke",
                    guards="the Windows guard",
                    test_regex=selector,
                ),
                root,
                "windows-psmux",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "killed")
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = true;\n")
            selected = [command for command in commands if command[0] == "ctest"]
            self.assertEqual(len(selected), 4)
            for command in selected:
                self.assertEqual(command[command.index("--tests-regex") + 1], selector)

    def test_empty_test_selection_is_not_a_kill(self) -> None:
        """Do not mistake CTest's no-tests failure for a killed mutation."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.cpp"
            source.write_text("guard = true;\n", encoding="utf-8")
            executable = root / "build" / "cxx-dev" / "guard_test"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"before")

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                if argv[0] == "cmake":
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                listing = json.dumps({"tests": []}).encode()
                return subprocess.CompletedProcess(argv, 0, listing, b"")

            outcome = run(
                Mutation(
                    mutation_id="unselected-guard",
                    path="guard.cpp",
                    find="true",
                    replace="false",
                    target="guard_test",
                    guards="the guard",
                    test_regex=r"^missing$",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "not a result")
            self.assertEqual(outcome.detail, "the test selector matched no tests")
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = true;\n")

    def test_red_baseline_is_not_a_kill(self) -> None:
        """Refuse a verdict when the selected test was already failing."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.cpp"
            source.write_text("guard = true;\n", encoding="utf-8")
            executable = root / "build" / "cxx-dev" / "guard_test"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"before")

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                if argv[0] == "cmake":
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                if "--show-only=json-v1" in argv:
                    listing = json.dumps({"tests": [{"name": "guard"}]}).encode()
                    return subprocess.CompletedProcess(argv, 0, listing, b"")
                return subprocess.CompletedProcess(argv, 1, b"failed", b"")

            outcome = run(
                Mutation(
                    mutation_id="red-baseline",
                    path="guard.cpp",
                    find="true",
                    replace="false",
                    target="guard_test",
                    guards="the guard",
                    test_regex=r"^guard$",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "not a result")
            self.assertIn("the selected tests already fail", outcome.detail)
            self.assertIn("failed", outcome.detail)
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = true;\n")

    def test_a_baseline_that_skips_itself_is_not_survived(self) -> None:
        """Do not read a GTEST_SKIP() baseline as a passing, evaluable test.

        Its own guarding test exits 0 whether it ran and passed or skipped
        itself before an assertion -- indistinguishable by return code alone.
        A version-gated guard would otherwise report "survived" on any
        preset whose tmux does not meet its floor, which is not evidence
        the guard stopped working; it is evidence nothing here could tell.
        """
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.cpp"
            source.write_text("guard = true;\n", encoding="utf-8")
            executable = root / "build" / "cxx-dev" / "guard_test"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"before")

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                if argv[0] == "cmake":
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                if "--show-only=json-v1" in argv:
                    listing = json.dumps({"tests": [{"name": "guard"}]}).encode()
                    return subprocess.CompletedProcess(argv, 0, listing, b"")
                summary = (
                    b"1/1 Test #1: guard ...***Skipped   0.03 sec\n"
                    b"The following tests did not run:\n"
                    b"\t1 - guard (Skipped)\n"
                )
                return subprocess.CompletedProcess(argv, 0, summary, b"")

            outcome = run(
                Mutation(
                    mutation_id="version-gated-guard",
                    path="guard.cpp",
                    find="true",
                    replace="false",
                    target="guard_test",
                    guards="a guard that needs a newer tmux than this preset has",
                    test_regex=r"^guard$",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "skipped here")
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = true;\n")

    def test_recovery_failure_keeps_the_test_diagnostic(self) -> None:
        """Expose a restored binary's failure instead of an opaque non-result."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.cpp"
            source.write_text("guard = true;\n", encoding="utf-8")
            executable = root / "build" / "cxx-dev" / "guard_test"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"before")
            builds = 0
            tests = 0

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                nonlocal builds, tests
                if argv[0] == "cmake":
                    builds += 1
                    executable.write_bytes(str(builds).encode())
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                if "--show-only=json-v1" in argv:
                    listing = json.dumps({"tests": [{"name": "guard"}]}).encode()
                    return subprocess.CompletedProcess(argv, 0, listing, b"")
                tests += 1
                if tests == 1:
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                if tests == 2:
                    return subprocess.CompletedProcess(argv, 1, b"mutant failed", b"")
                self.assertIn("--output-on-failure", argv)
                return subprocess.CompletedProcess(
                    argv,
                    1,
                    b"x" * 10_000 + b"restored test output\n",
                    b"session cleanup refused\xff\n",
                )

            outcome = run(
                Mutation(
                    "recovery", "guard.cpp", "true", "false", "guard_test", "guard"
                ),
                root,
                "cxx-dev",
                runner=execute,
            )
            self.assertEqual(outcome.verdict, "not a result")
            self.assertIn("the selected tests did not recover", outcome.detail)
            self.assertIn("restored test output", outcome.detail)
            self.assertIn("session cleanup refused\ufffd", outcome.detail)
            self.assertLess(len(outcome.detail), 8300)
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = true;\n")

    def test_run_forces_a_rebuild_when_a_restoration_misses_the_binary(self) -> None:
        """Never return leaving the mutated binary in the tree.

        A build system that decides by timestamp can skip the rebuild that puts
        the original back, and every later mutation sharing that target then
        reports against a binary nobody restored.
        """
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.cpp"
            source.write_text("guard = true;\n", encoding="utf-8")
            executable = root / "build" / "cxx-dev" / "tests" / "guard_test"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"before")
            builds = 0
            tests = 0

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                nonlocal builds, tests
                if argv[0] == "cmake":
                    builds += 1
                    if builds == 2:
                        executable.write_bytes(b"after")
                    elif builds == 4 and "--clean-first" in argv:
                        executable.write_bytes(b"restored")
                    # Build 3 is the restoration a stale timestamp skipped.
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                if "--show-only=json-v1" in argv:
                    listing = json.dumps({"tests": [{"name": "guard"}]}).encode()
                    return subprocess.CompletedProcess(argv, 0, listing, b"")
                tests += 1
                return subprocess.CompletedProcess(
                    argv, 1 if tests == 2 else 0, b"", b""
                )

            outcome = run(
                Mutation(
                    mutation_id="stale-restore",
                    path="guard.cpp",
                    find="true",
                    replace="false",
                    target="guard_test",
                    guards="the guard",
                    test_regex=r"^guard$",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "killed")
            self.assertEqual(executable.read_bytes(), b"restored")
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = true;\n")

    def test_python_mutation_kills_without_a_build(self) -> None:
        """Run a Python guard directly; no CMake step sits between edit and test."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.py"
            source.write_text("guard = True\n", encoding="utf-8")
            commands: list[list[str]] = []
            unittest_runs = 0

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                nonlocal unittest_runs
                commands.append(argv)
                if argv[2] == "py_compile":
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                unittest_runs += 1
                return subprocess.CompletedProcess(
                    argv, 1 if unittest_runs == 2 else 0, b"", b""
                )

            outcome = run(
                Mutation(
                    mutation_id="python-guard",
                    path="guard.py",
                    find="True",
                    replace="False",
                    target="unused",
                    guards="the guard",
                    python_test="tests/guard_test.py::GuardTest",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "killed")
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = True\n")
            self.assertTrue(all(command[0] != "cmake" for command in commands))

    def test_python_mutation_survivor_is_reported(self) -> None:
        """Report a Python mutation nothing noticed, with its guard text."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.py"
            source.write_text("guard = True\n", encoding="utf-8")

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                return subprocess.CompletedProcess(argv, 0, b"", b"")

            outcome = run(
                Mutation(
                    mutation_id="python-guard",
                    path="guard.py",
                    find="True",
                    replace="False",
                    target="unused",
                    guards="the guard nothing caught",
                    python_test="tests/guard_test.py::GuardTest",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "survived")
            self.assertEqual(outcome.detail, "the guard nothing caught")

    def test_python_mutation_red_baseline_is_not_a_kill(self) -> None:
        """Refuse a verdict when the selected Python test was already failing."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.py"
            source.write_text("guard = True\n", encoding="utf-8")

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                return subprocess.CompletedProcess(argv, 1, b"failed", b"")

            outcome = run(
                Mutation(
                    mutation_id="python-guard",
                    path="guard.py",
                    find="True",
                    replace="False",
                    target="unused",
                    guards="the guard",
                    python_test="tests/guard_test.py::GuardTest",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "not a result")
            self.assertEqual(outcome.detail, "the selected test already fails")
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = True\n")

    def test_python_mutation_that_does_not_parse_is_not_a_kill(self) -> None:
        """A mutation nobody could even run is not a result, not a kill.

        The C++ path's build step doubles as a syntax check; a Python mutation
        needs its own, or a mutation that leaves invalid text behind would read
        as killed for a reason nobody intended.
        """
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.py"
            source.write_text("guard = True\n", encoding="utf-8")
            unittest_runs = 0

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                nonlocal unittest_runs
                if argv[2] == "py_compile":
                    return subprocess.CompletedProcess(argv, 1, b"", b"SyntaxError")
                unittest_runs += 1
                return subprocess.CompletedProcess(argv, 0, b"", b"")

            outcome = run(
                Mutation(
                    mutation_id="python-guard",
                    path="guard.py",
                    find="True",
                    replace="((",
                    target="unused",
                    guards="the guard",
                    python_test="tests/guard_test.py::GuardTest",
                ),
                root,
                "cxx-dev",
                runner=execute,
            )

            self.assertEqual(outcome.verdict, "not a result")
            self.assertEqual(outcome.detail, "the mutation did not parse")
            self.assertEqual(unittest_runs, 1)  # only the baseline ran
            self.assertEqual(source.read_text(encoding="utf-8"), "guard = True\n")

    def test_baseline_cache_and_parallel_stop_on_failure_flags(self) -> None:
        """Reuse passed baselines and pass --stop-on-failure/--parallel."""
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "guard.cpp"
            source.write_text("a = true;\nb = true;\n", encoding="utf-8")
            executable = root / "build" / "cxx-dev" / "guard_test"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"0")
            builds = 0
            ctest_commands: list[list[str]] = []

            def execute(argv: list[str]) -> subprocess.CompletedProcess[bytes]:
                nonlocal builds
                if argv[0] == "cmake":
                    builds += 1
                    executable.write_bytes(str(builds).encode())
                    return subprocess.CompletedProcess(argv, 0, b"", b"")
                ctest_commands.append(argv)
                if "--show-only=json-v1" in argv:
                    listing = json.dumps({"tests": [{"name": "guard"}]}).encode()
                    return subprocess.CompletedProcess(argv, 0, listing, b"")
                # Mutant runs fail; baseline & recovery pass.
                # Mutation 1: baseline(1), mutant(2), recovery(3)
                # Mutation 2 (cached baseline): mutant(4), recovery(5)
                is_mutant = len(
                    [c for c in ctest_commands if "--show-only=json-v1" not in c]
                ) in (2, 4)
                return subprocess.CompletedProcess(
                    argv, 1 if is_mutant else 0, b"", b""
                )

            cache: dict[tuple[str, str], str] = {}
            m1 = Mutation(
                "m1", "guard.cpp", "a = true", "a = false", "guard_test", "guard a"
            )
            m2 = Mutation(
                "m2", "guard.cpp", "b = true", "b = false", "guard_test", "guard b"
            )
            self.assertEqual(
                run(
                    m1, root, "cxx-dev", runner=execute, jobs=4, baseline_cache=cache
                ).verdict,
                "killed",
            )
            self.assertEqual(
                run(
                    m2, root, "cxx-dev", runner=execute, jobs=4, baseline_cache=cache
                ).verdict,
                "killed",
            )
            # 1 --show-only + 5 ctest runs (vs 2 + 6 without cache).
            self.assertEqual(len(ctest_commands), 6)
            exec_runs = [c for c in ctest_commands if "--show-only=json-v1" not in c]
            self.assertEqual(len(exec_runs), 5)
            for cmd in exec_runs:
                self.assertIn("--stop-on-failure", cmd)
                self.assertEqual(cmd[cmd.index("--parallel") + 1], "4")
