#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""Run the mutation catalogue.

Run from the repository root, in the project environment so a guard that lives in
Python can run its pytest test::

    uv run --project scripts --locked python scripts/mutate/mutate.py --preset cxx-dev
"""

from __future__ import annotations

import argparse
import os
import pathlib
import subprocess
import sys
import typing as t

from mutate_catalogue import CATALOGUE, Mutation
from mutate_runner import failed, report, run


def _parse_shard(spec: str) -> tuple[int, int] | None:
    """Parse ``K/N`` (1-indexed shard number and total shard count)."""
    parts = spec.split("/")
    if len(parts) != 2:
        return None
    try:
        index, total = int(parts[0]), int(parts[1])
    except ValueError:
        return None
    if total < 1 or index < 1 or index > total:
        return None
    return index, total


class InvalidShardError(ValueError):
    """Raised when ``--shard`` is not ``K/N`` with ``1 <= K <= N``."""

    def __init__(self, spec: str) -> None:
        super().__init__(f"invalid --shard {spec!r}; expected K/N with 1 <= K <= N")


def select_shard(items: list[Mutation], spec: str) -> list[Mutation]:
    """Return the deterministic slice of ``items`` belonging to shard ``spec``."""
    parsed = _parse_shard(spec)
    if parsed is None:
        raise InvalidShardError(spec)
    index, total = parsed
    return [
        item for offset, item in enumerate(items) if (offset % total) == (index - 1)
    ]


def main(argv: t.Sequence[str] | None = None) -> int:
    """Run every catalogued mutation, or one named with ``--id``.

    Parameters
    ----------
    argv : Sequence[str] | None, optional
        Arguments after the program name.

    Returns
    -------
    int
        Zero only when every mutation was killed or, for one whose own
        guarding test skipped itself, could not be evaluated here.

    Examples
    --------
    >>> callable(main)
    True
    """
    parser = argparse.ArgumentParser(prog="mutate.py")
    parser.add_argument("--preset", default="cxx-dev")
    parser.add_argument("--repository", type=pathlib.Path, default=pathlib.Path())
    parser.add_argument("--id", dest="chosen", action="append")
    parser.add_argument("--build-root", type=pathlib.Path)
    parser.add_argument(
        "--jobs",
        type=int,
        default=max(1, min(os.cpu_count() or 1, 8)),
        help="Parallel CTest jobs per mutation",
    )
    parser.add_argument(
        "--no-final-rebuild",
        action="store_true",
        help="Skip the final full-tree rebuild after individual target restorations",
    )
    parser.add_argument(
        "--shard",
        help="Run only shard K/N of the selected mutations (1-indexed)",
    )
    parsed = parser.parse_args(argv)
    if parsed.jobs < 1:
        print("--jobs must be >= 1", file=sys.stderr)
        return 2
    chosen = set(parsed.chosen or ())
    known = {mutation.mutation_id for mutation in CATALOGUE}
    unknown = sorted(chosen - known)
    if unknown:
        print(f"unknown mutation: {', '.join(unknown)}", file=sys.stderr)
        return 2
    selected = [m for m in CATALOGUE if not chosen or m.mutation_id in chosen]
    incompatible = [m.mutation_id for m in selected if not m.applies_to(parsed.preset)]
    if chosen and incompatible:
        print(
            f"mutation is not available for {parsed.preset}: {', '.join(incompatible)}",
            file=sys.stderr,
        )
        return 2
    wanted = [m for m in selected if m.applies_to(parsed.preset)]
    if parsed.shard:
        try:
            wanted = select_shard(wanted, parsed.shard)
        except ValueError as error:
            print(str(error), file=sys.stderr)
            return 2
    if not wanted:
        print("no mutation matched", file=sys.stderr)
        return 2
    # Anything that reads the tree meanwhile, such as a commit or another
    # build, can catch a file mid-mutation.
    print(
        f"editing {len(wanted)} source(s) in place; do not commit or build "
        "from this tree until it finishes",
        file=sys.stderr,
    )
    baseline_cache: dict[tuple[str, str], str] = {}
    outcomes = [
        run(
            mutation,
            parsed.repository,
            parsed.preset,
            build_root=parsed.build_root,
            jobs=parsed.jobs,
            baseline_cache=baseline_cache,
        )
        for mutation in wanted
    ]
    print(report(outcomes))
    if not parsed.no_final_rebuild:
        # The last mutation's binary stays in the tree after its source is
        # restored, so rebuild once on the way out.
        restored = subprocess.run(
            ["cmake", "--build", "--preset", parsed.preset],
            cwd=parsed.build_root or parsed.repository,
            capture_output=True,
            check=False,
            text=True,
        )
        if restored.returncode != 0:
            diagnostic = restored.stderr.strip() or restored.stdout.strip()
            print("the restored tree did not build", file=sys.stderr)
            if diagnostic:
                print(diagnostic, file=sys.stderr)
            return 2
    return int(failed(outcomes))


if __name__ == "__main__":
    raise SystemExit(main())
