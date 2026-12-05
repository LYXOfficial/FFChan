#!/usr/bin/env python3
"""Draft of the file-length lint section for tools/lint/run_lint.py.

Thresholds
  .cpp/.cc/.cxx/.h/.hpp  <= 600 lines
  .qml                   <= 400 lines

Exemptions
  A file may opt out with an inline marker in its first 12 lines:
      // lint:allow-long-file: <reason>
  The reason must be non-empty. Vendored trees (third_party/, build*/,
  */_deps/*) and generated files are never scanned.
"""

from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

SIZE_LIMITS = {
    ".cpp": 600,
    ".cc": 600,
    ".cxx": 600,
    ".h": 600,
    ".hpp": 600,
    ".qml": 400,
}
ALLOW_MARKER_RE = re.compile(r"lint:allow-long-file\s*:\s*(\S.*)$")
MARKER_SEARCH_LINES = 12
EXCLUDED_DIR_NAMES = {"third_party", "_deps", "build", "build-tests", "node_modules"}


def iter_size_files():
    for top in ("src", "qml"):
        base = ROOT / top
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if not path.is_file() or path.suffix not in SIZE_LIMITS:
                continue
            rel = path.relative_to(ROOT)
            if any(part in EXCLUDED_DIR_NAMES for part in rel.parts):
                continue
            yield path, rel


def file_length(path: Path) -> int:
    with path.open("rb") as handle:
        return sum(1 for _ in handle)


def allow_reason(path: Path) -> str:
    try:
        with path.open(encoding="utf-8", errors="replace") as handle:
            for index, line in enumerate(handle):
                if index >= MARKER_SEARCH_LINES:
                    break
                match = ALLOW_MARKER_RE.search(line)
                if match:
                    return match.group(1).strip()
    except OSError:
        return ""
    return ""


def run_size_check() -> tuple[list[str], list[str], int]:
    findings: list[str] = []
    notes: list[str] = []
    checked = 0
    for path, rel in iter_size_files():
        checked += 1
        limit = SIZE_LIMITS[path.suffix]
        lines = file_length(path)
        if lines <= limit:
            continue
        reason = allow_reason(path)
        if reason:
            notes.append(f"{rel}: {lines} lines > {limit} (allowed: {reason})")
        else:
            findings.append(
                f"{rel}: {lines} lines exceeds the {limit}-line limit "
                f"(split it, or declare `// lint:allow-long-file: <reason>`)"
            )
    return findings, notes, checked


if __name__ == "__main__":
    findings, notes, checked = run_size_check()
    for note in notes:
        print("note:", note)
    for finding in findings:
        print("FAIL:", finding)
    print(f"{checked} files checked, {len(findings)} finding(s), {len(notes)} exemption(s)")
    raise SystemExit(1 if findings else 0)
