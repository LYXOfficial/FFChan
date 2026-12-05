#!/usr/bin/env python3
"""Wrap Chinese service-message literals in localizeText(...) and dump their keys.

Scans the given C++ files for QStringLiteral("中文...") calls, concatenates
adjacent string literals into the runtime string, and (with --apply) wraps the
whole call in `localizeText(...)` plus adds the Localization include.

Without --apply it only reports and writes the runtime-string inventory JSON.
"""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path

CHINESE = re.compile(r"[\u4e00-\u9fff]")
LITERAL = re.compile(r"QStringLiteral\(")


def strip_comments(text: str) -> str:
    out = []
    i = 0
    n = len(text)
    while i < n:
        if text.startswith("//", i):
            while i < n and text[i] != "\n":
                out.append(" ")
                i += 1
        elif text.startswith("/*", i):
            while i < n and not text.startswith("*/", i):
                out.append("\n" if text[i] == "\n" else " ")
                i += 1
            for _ in range(2):
                if i < n:
                    out.append(" ")
                    i += 1
        elif text[i] == '"':
            # copy string literal verbatim (so // inside strings is preserved)
            out.append(text[i])
            i += 1
            while i < n:
                ch = text[i]
                out.append(ch)
                i += 1
                if ch == "\\" and i < n:
                    out.append(text[i])
                    i += 1
                elif ch == '"':
                    break
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def c_string_runtime(raw: str) -> str:
    """Convert the body of a C++ string literal (without quotes) to its runtime value."""
    out = []
    i = 0
    while i < len(raw):
        ch = raw[i]
        if ch != "\\":
            out.append(ch)
            i += 1
            continue
        i += 1
        if i >= len(raw):
            break
        esc = raw[i]
        mapping = {"n": "\n", "t": "\t", "r": "\r", "\\": "\\", '"': '"', "'": "'", "0": "\0"}
        if esc in mapping:
            out.append(mapping[esc])
            i += 1
        elif esc == "x":
            j = i + 1
            digits = ""
            while j < len(raw) and len(digits) < 2 and raw[j] in "0123456789abcdefABCDEF":
                digits += raw[j]
                j += 1
            if digits:
                out.append(chr(int(digits, 16)))
                i = j
            else:
                out.append("x")
                i += 1
        else:
            out.append(esc)
            i += 1
    return "".join(out)


def find_literal_calls(text: str) -> list[tuple[int, int, str]]:
    """Return (start, end_exclusive, runtime_string) for each QStringLiteral(...) call."""
    stripped = strip_comments(text)
    calls: list[tuple[int, int, str]] = []
    for match in LITERAL.finditer(stripped):
        start = match.start()
        i = match.end()
        # skip whitespace and collect string literals until the closing paren
        pieces: list[str] = []
        end = None
        while i < len(stripped):
            ch = stripped[i]
            if ch in " \t\r\n,":
                i += 1
                continue
            if ch == '"':
                j = i + 1
                body = []
                while j < len(stripped):
                    if stripped[j] == "\\":
                        body.append(stripped[j:j + 2])
                        j += 2
                        continue
                    if stripped[j] == '"':
                        break
                    body.append(stripped[j])
                    j += 1
                pieces.append(c_string_runtime("".join(body)))
                i = j + 1
                continue
            if ch == ")":
                end = i + 1
                break
            # unexpected token: bail out of this call
            end = None
            break
        if end is not None and pieces:
            calls.append((start, end, "".join(pieces)))
    return calls


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("files", nargs="+")
    parser.add_argument("--apply", action="store_true")
    parser.add_argument("--inventory", default="")
    args = parser.parse_args()

    inventory: dict[str, list[str]] = {}
    changed_files: list[str] = []
    total = 0
    for name in args.files:
        path = Path(name)
        original = path.read_text(encoding="utf-8")
        calls = find_literal_calls(original)
        targets = [c for c in calls if CHINESE.search(c[2])]
        if not targets:
            continue
        total += len(targets)
        for _, _, runtime in targets:
            inventory.setdefault(runtime, []).append(name)
        if not args.apply:
            continue
        # Wrap from the end so earlier offsets stay valid.
        text = original
        for start, end, _ in sorted(targets, key=lambda c: c[0], reverse=True):
            text = text[:end] + ")" + text[end:]
            text = text[:start] + "localizeText(" + text[start:]
        # Ensure the Localization include is present.
        if '#include "core/Localization.h"' not in text:
            anchor = '#include "services/DocumentService.h"\n' if '#include "services/DocumentService.h"' in text else None
            if anchor is None:
                # insert after the first include line
                m = re.search(r'^#include [^\n]+\n', text, re.M)
                assert m, name
                text = text[:m.end()] + '#include "core/Localization.h"\n' + text[m.end():]
            else:
                text = text.replace(anchor, anchor + '#include "core/Localization.h"\n', 1)
        path.write_text(text, encoding="utf-8")
        changed_files.append(f"{name} ({len(targets)})")

    print(f"wrapped {total} literals in {len(changed_files)} files")
    for line in changed_files:
        print("  ", line)
    print(f"unique runtime strings: {len(inventory)}")
    if args.inventory:
        Path(args.inventory).write_text(
            json.dumps({k: sorted(set(v)) for k, v in sorted(inventory.items())}, ensure_ascii=False, indent=1),
            encoding="utf-8")
        print("inventory written to", args.inventory)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
