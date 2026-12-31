"""Guard complete API program boundaries before native consumer execution."""

import json
import os
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from check_api_examples import (
    MANIFEST,
    ROOT,
    SERVER_SELECTORS,
    predates,
    read_manifest,
    run_program,
)


class ManifestContract(unittest.TestCase):
    """Refuse partial programs and ambiguous source ownership."""

    def setUp(self):
        """Copy source inputs without altering the checkout."""
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        shutil.copytree(ROOT / "examples/api", self.root / "examples/api")
        self.path = self.root / MANIFEST.relative_to(ROOT)
        self.manifest = json.loads(self.path.read_text())

    def check(self):
        """Validate the modified manifest against its copied files."""
        self.path.write_text(json.dumps(self.manifest))
        return read_manifest(self.path, self.root)

    def test_source_files_are_complete(self):
        """Accept the complete source-owned programs."""
        self.check()

    def test_a_duplicate_program_is_rejected(self):
        """Refuse two programs with the same selector."""
        self.manifest["programs"].append(self.manifest["programs"][0])
        with self.assertRaisesRegex(ValueError, "duplicate program"):
            self.check()

    def test_a_missing_program_is_rejected(self):
        """Refuse a target whose displayed source was deleted."""
        (self.root / self.manifest["programs"][0]["file"]).unlink()
        with self.assertRaisesRegex(ValueError, "missing or invalid source"):
            self.check()

    def test_a_snippet_without_an_entry_point_is_rejected(self):
        """Refuse code that cannot run as its own program."""
        path = self.root / self.manifest["programs"][0]["file"]
        path.write_text(path.read_text().replace("int main()", "int example()"))
        with self.assertRaisesRegex(ValueError, "no entry point"):
            self.check()

    def test_a_duplicate_target_is_rejected(self):
        """Refuse repeated attachments on one declaration."""
        targets = self.manifest["programs"][0]["symbols"]
        targets.append(targets[0])
        with self.assertRaisesRegex(ValueError, "duplicate or empty targets"):
            self.check()

    def test_an_unbound_setup_file_is_rejected(self):
        """Keep setup inside the source checkout."""
        self.manifest["projectFile"] = "../CMakeLists.txt"
        with self.assertRaisesRegex(ValueError, "missing or invalid source"):
            self.check()

    def test_incomplete_expected_output_is_rejected(self):
        """Preserve exact output including its final newline."""
        program = self.manifest["programs"][0]
        program["expectedOutput"] = program["expectedOutput"].rstrip()
        with self.assertRaisesRegex(ValueError, "output must end with a newline"):
            self.check()

    def test_a_release_that_does_not_parse_is_rejected(self):
        """Refuse a release that would never be compared."""
        self.manifest["programs"][0]["since"] = "newest"
        with self.assertRaisesRegex(ValueError, "invalid tmux release"):
            self.check()

    def test_long_comments_are_rejected(self):
        """Keep displayed explanations within the column limit."""
        path = self.root / self.manifest["programs"][0]["file"]
        path.write_text("// " + "x" * 100 + "\n" + path.read_text())
        with self.assertRaisesRegex(ValueError, "comment exceeds 100 columns"):
            self.check()


class ProgramRelease(unittest.TestCase):
    """Hold a program to its refusal on a tmux older than it needs."""

    def test_only_an_older_tmux_predates_a_release(self):
        """Compare the number and then the letter."""
        for version, since, expected in (
            ("tmux 3.3a", "3.7", True),
            ("tmux 3.6b", "3.7", True),
            ("tmux 3.7", "3.7a", True),
            ("tmux 3.7", "3.7", False),
            ("tmux 3.7c", "3.7", False),
            ("tmux 3.10", "3.7", False),
            ("tmux next-3.8", "3.7", False),
            ("tmux 3.3a", None, False),
        ):
            with self.subTest(version=version, since=since):
                self.assertEqual(predates(version, since), expected)

    def refusal(self, script: str) -> bool:
        """Run a stand-in program that starts one server and then does `script`."""
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / "program"
            binary.write_text(
                f'#!/bin/sh\ntmux -D -S "$TMUX_TMPDIR/s"\n{script}\nexit 1\n'
            )
            binary.chmod(0o755)
            program = {
                "id": "stand-in",
                "since": "3.7",
                "expectedOutput": "ran\n",
                "failureCommand": "respawn-pane",
            }
            return run_program(program, binary, Path("/bin/true"), False, True)[
                "passed"
            ]

    def test_a_refusal_names_the_release_and_starts_nothing(self):
        """Accept the refusal alone, and nothing that ran the program first."""
        named = "echo 'running it needs tmux 3.7 or newer' >&2"
        self.assertTrue(self.refusal(named))
        self.assertFalse(self.refusal("echo 'something else' >&2"))
        self.assertFalse(self.refusal(f"{named}; exit 0"))
        self.assertFalse(self.refusal(f"{named}; echo ran"))
        self.assertFalse(self.refusal(f"tmux respawn-pane; {named}"))


class ProgramEnvironment(unittest.TestCase):
    """Keep the programs off the server the checker was started from."""

    def test_nothing_that_selects_a_server_reaches_a_program(self):
        """Hand the program an environment without TMUX or LIBTMUX_SOCKET*."""
        seen = {}

        class Started(Exception):
            """Stop once the program's environment is known."""

        def popen(*args, **kwargs):
            seen.update(kwargs["env"])
            raise Started

        inherited = dict.fromkeys(SERVER_SELECTORS, "decoy")
        with (
            mock.patch.dict(os.environ, inherited),
            mock.patch("check_api_examples.subprocess.Popen", popen),
            self.assertRaises(Started),
        ):
            run_program({"failureCommand": ""}, Path("/none"), Path("/none"), False)
        self.assertEqual([name for name in SERVER_SELECTORS if name in seen], [])
        self.assertIn("TMUX_TMPDIR", seen)
