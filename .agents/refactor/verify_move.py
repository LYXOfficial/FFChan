#!/usr/bin/env python3
"""Verify a verbatim "move" refactor.

Usage:
  python3 .agents/refactor/verify_move.py --old <path> --new <path> [<path> ...]

Compares the *line multiset* of the pre-refactor file (read from git HEAD, so
it works even after the split is staged) with the concatenation of the new
files plus the (shrunk) original file on disk.  A pure move refactor only
changes include blocks, namespace wrappers and `using` lines, so the multiset
delta is small and printable for review.
"""

from __future__ import annotations

import argparse
import collections
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def normalized_lines(text: str) -> list[str]:
    out = []
    for line in text.splitlines():
        stripped = line.strip()
        if stripped:
            out.append(stripped)
    return out


def git_head_text(path: Path) -> str:
    return subprocess.run(
        ["git", "show", f"HEAD:{path.relative_to(ROOT)}"],
        cwd=str(ROOT), text=True, capture_output=True, check=True,
    ).stdout


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--old", required=True, help="path of the pre-refactor file")
    parser.add_argument("--new", nargs="+", required=True, help="new files that receive moved code")
    parser.add_argument("--keep-current", action="store_true",
                        help="the old file still exists on disk (shrunk); include it")
    args = parser.parse_args()

    old_path = ROOT / args.old
    old_lines = collections.Counter(normalized_lines(git_head_text(old_path)))

    new_counter: collections.Counter[str] = collections.Counter()
    for new in args.new:
        path = ROOT / new
        if not path.is_file():
            print(f"missing new file: {new}", file=sys.stderr)
            return 2
        new_counter.update(normalized_lines(path.read_text(encoding="utf-8")))
    if args.keep_current and old_path.is_file():
        new_counter.update(normalized_lines(old_path.read_text(encoding="utf-8")))

    removed = old_lines - new_counter
    added = new_counter - old_lines

    print(f"old unique lines : {len(old_lines)}")
    print(f"new unique lines : {len(new_counter)}")
    print(f"removed (only in old): {sum(removed.values())}")
    for line, count in removed.items():
        print(f"  -{count}  {line[:160]}")
    print(f"added (only in new): {sum(added.values())}")
    for line, count in added.items():
        print(f"  +{count}  {line[:160]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
