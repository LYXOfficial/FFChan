#!/usr/bin/env python3
"""Wrap bare i18n.tr(...) calls in QML with `(i18n.locale, ...)` dependencies."""
from __future__ import annotations
import re
from pathlib import Path

TR = re.compile(r"i18n\.tr\(")


def strip_comments(text: str) -> str:
    out = []
    i, n = 0, len(text)
    while i < n:
        if text.startswith("//", i):
            while i < n and text[i] != "\n":
                out.append(" "); i += 1
        elif text.startswith("/*", i):
            while i < n and not text.startswith("*/", i):
                out.append("\n" if text[i] == "\n" else " "); i += 1
            for _ in range(2):
                if i < n:
                    out.append(" "); i += 1
        elif text[i] == '"':
            out.append('"'); i += 1
            while i < n:
                ch = text[i]; out.append(ch); i += 1
                if ch == "\\" and i < n:
                    out.append(text[i]); i += 1
                elif ch == '"':
                    break
        else:
            out.append(text[i]); i += 1
    return "".join(out)


def already_wrapped(text: str, start: int) -> bool:
    i = start - 1
    while i >= 0 and text[i] in " \t\r\n":
        i -= 1
    if i < 0 or text[i] != ",":
        return False
    i -= 1
    while i >= 0 and text[i] in " \t\r\n":
        i -= 1
    end = i + 1
    while i >= 0 and (text[i].isalnum() or text[i] in "._"):
        i -= 1
    token = text[i + 1:end]
    if token != "i18n.locale":
        return False
    while i >= 0 and text[i] in " \t\r\n":
        i -= 1
    return i >= 0 and text[i] == "("


def call_end(text: str, start: int) -> int | None:
    depth = 0
    in_str = False
    esc = False
    for i in range(start, len(text)):
        ch = text[i]
        if in_str:
            if esc: esc = False
            elif ch == "\\": esc = True
            elif ch == '"': in_str = False
            continue
        if ch == '"':
            in_str = True
        elif ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                return i + 1
    return None


def main() -> int:
    total = 0
    files = sorted(Path("qml").rglob("*.qml"))
    for path in files:
        text = path.read_text(encoding="utf-8")
        stripped = strip_comments(text)
        spans = []
        for m in TR.finditer(stripped):
            if already_wrapped(stripped, m.start()):
                continue
            end = call_end(text, m.start())
            if end is None:
                continue
            spans.append((m.start(), end))
        if not spans:
            continue
        for start, end in sorted(spans, reverse=True):
            text = text[:end] + ")" + text[end:]
            text = text[:start] + "(i18n.locale, " + text[start:]
        path.write_text(text, encoding="utf-8")
        total += len(spans)
        print(f"{path}: {len(spans)}")
    print("total wrapped:", total)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
