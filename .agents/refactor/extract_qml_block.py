#!/usr/bin/env python3
"""Extract one top-level QML child block into a standalone component file.

Usage:
  python3 extract_qml_block.py SRC START END DEST --page-id picturesPage \
      [--page-prop page] [--extra-prop "required property int trackIndex"]

Behaviour
  * START..END is a complete QML object (its first line is `<Type> {` at some
    indentation, END is its matching `}`).
  * The block is dedented so the root object starts at column 0.
  * Only the QtQuick* imports, "../components" and JS imports actually used by
    the block are copied.
  * If the block references `<page-id>.`, a `property var <page-prop>: null` is
    inserted inside the root object and `<page-id>.` becomes `<page-prop>.`.
  * Every rewritten reference is reported so the caller can finish the wiring.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("src")
    parser.add_argument("start", type=int)
    parser.add_argument("end", type=int)
    parser.add_argument("dest")
    parser.add_argument("--page-id", required=True)
    parser.add_argument("--page-prop", default="page")
    parser.add_argument("--no-page-prop", action="store_true")
    parser.add_argument("--extra-prop", action="append", default=[])
    parser.add_argument("--parent-id", action="append", default=[],
                        help="parent-file ids to report when referenced (must be wired by hand)")
    args = parser.parse_args()

    src = Path(args.src)
    lines = src.read_text(encoding="utf-8").splitlines(keepends=True)
    block = lines[args.start - 1:args.end]
    first = block[0]
    indent = len(first) - len(first.lstrip(" "))
    if indent == 0:
        print("error: source line %d is not indented (not a child block)" % args.start, file=sys.stderr)
        return 2

    body: list[str] = []
    page_refs: list[tuple[int, str]] = []
    parent_refs: list[tuple[int, str]] = []
    joined_body = ""
    for offset, line in enumerate(block):
        stripped = line.rstrip("\n")
        if stripped.strip() == "":
            body.append("\n")
            continue
        dedented = stripped[indent:] if stripped.startswith(" " * indent) else stripped.lstrip(" ")
        if args.page_id + "." in dedented:
            count = dedented.count(args.page_id + ".")
            page_refs.append((args.start + offset, f"{count} x {args.page_id}."))
            if not args.no_page_prop:
                dedented = dedented.replace(args.page_id + ".", args.page_prop + ".")
        for parent_id in args.parent_id:
            if re.search(r"\b" + re.escape(parent_id) + r"\b", dedented):
                parent_refs.append((args.start + offset, parent_id))
        body.append(dedented + "\n")
    joined_body = "".join(body)

    wanted_imports: list[str] = []
    for line in lines:
        if not line.startswith("import "):
            continue
        stripped = line.rstrip("\n")
        module = stripped.split()[1] if len(stripped.split()) > 1 else ""
        if module.startswith("QtQuick") or module in ('"../components"', '"components"'):
            wanted_imports.append(stripped + "\n")
        elif module.endswith(".js"):
            alias = stripped.rsplit(" as ", 1)[-1].strip() if " as " in stripped else Path(module.strip('"')).stem
            if re.search(r"\b" + re.escape(alias) + r"\.", joined_body):
                wanted_imports.append(stripped + "\n")

    header = "".join(dict.fromkeys(wanted_imports))
    if header and not header.endswith("\n"):
        header += "\n"
    header += "\n"

    extra = []
    if not args.no_page_prop:
        extra.append(f"    property var {args.page_prop}: null")
    for prop in args.extra_prop:
        extra.append(f"    {prop}")

    # Insert the new properties right after the root object's opening line.
    out_lines = [body[0]]
    out_lines.extend(line + "\n" for line in extra)
    out_lines.extend(body[1:])
    text = header + "".join(out_lines)
    Path(args.dest).parent.mkdir(parents=True, exist_ok=True)
    Path(args.dest).write_text(text, encoding="utf-8")
    print(f"wrote {args.dest} ({len(text.splitlines())} lines)")
    if page_refs:
        print(f"{len(page_refs)} line(s) rewrote {args.page_id}. -> {args.page_prop}.")
    for line_no, parent_id in parent_refs:
        print(f"  WARN line {line_no}: references parent id '{parent_id}' (wire it explicitly)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
