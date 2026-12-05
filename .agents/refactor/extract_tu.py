#!/usr/bin/env python3
"""Extract contiguous line ranges of a C++ TU into staged split files.

Reads a spec JSON and writes the resulting files under --out (never into src/).
The original file's "keep" remainder is written to <out>/<basename>.keep.cpp so
the final copy is a plain file replacement.

Spec format:
{
  "source": "src/core/TaskQueueManager.cpp",
  "include_ranges": [[1, 16], [30, 35]],   # copied verbatim into every new TU
  "extra_includes": ["core/queue/QueueLimits.h"],
  "namespace": "FFChan",
  "targets": [
    {"file": "core/queue/QueueApi.cpp", "ranges": [[574, 758], [777, 873]]},
    ...
  ],
  "write_keep": true
}
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def brace_delta(lines: list[str]) -> int:
    delta = 0
    for line in lines:
        delta += line.count("{") - line.count("}")
    return delta


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("spec")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()

    spec = json.loads(Path(args.spec).read_text(encoding="utf-8"))
    source = ROOT / spec["source"]
    lines = source.read_text(encoding="utf-8").splitlines(keepends=True)
    includes: list[str] = []
    for a, b in spec.get("include_ranges", []):
        includes.extend(lines[a - 1:b])
    extra_includes = spec.get("extra_includes", [])
    ns = spec.get("namespace", "FFChan")
    out_root = Path(args.out)
    out_root.mkdir(parents=True, exist_ok=True)

    covered: set[int] = set()
    rc = 0
    for target in spec["targets"]:
        dest = out_root / target["file"]
        dest.parent.mkdir(parents=True, exist_ok=True)
        helper_chunks: list[str] = []
        member_chunks: list[str] = []
        for key, sink in (("ranges", member_chunks), ("helper_ranges", helper_chunks),
                          ("member_ranges", member_chunks)):
            for a, b in target.get(key, []):
                chunk = lines[a - 1:b]
                covered.update(range(a - 1, b))
                delta = brace_delta(chunk)
                if delta != 0:
                    print(f"WARN {target['file']}: range {a}-{b} has brace delta {delta}", file=sys.stderr)
                    rc = 1
                sink.extend(chunk)
        body = "".join(includes)
        if body and not body.endswith("\n"):
            body += "\n"
        if extra_includes:
            body += "".join(f'#include "{name}"\n' for name in extra_includes)
        body += f"\nnamespace {ns} {{\n"
        if target.get("using_helper_namespace"):
            body += "\nusing namespace document;\n"
        if helper_chunks:
            body += "\nnamespace document {\n\n" + "".join(helper_chunks)
            if not body.endswith("\n"):
                body += "\n"
            body += "\n} // namespace document\n"
        if member_chunks:
            body += "\n" + "".join(member_chunks)
        if not body.endswith("\n"):
            body += "\n"
        body += f"\n}} // namespace {ns}\n"
        dest.write_text(body, encoding="utf-8")
        print(f"wrote {dest} ({len(body.splitlines())} lines)")

    if spec.get("write_keep", True):
        dropped: set[int] = set()
        for a, b in spec.get("delete_ranges", []):
            dropped.update(range(a - 1, b))
        keep_lines = [
            line for index, line in enumerate(lines) if index not in covered and index not in dropped
        ]
        text_out = "".join(keep_lines)
        keep_extra = spec.get("keep_extra_includes", [])
        if keep_extra:
            anchor = "namespace " + ns + " {"
            insert = "".join(f'#include "{name}"\n' for name in keep_extra) + "\n"
            if anchor in text_out:
                text_out = text_out.replace(anchor, insert + anchor, 1)
            else:
                text_out = insert + text_out
        keep_path = out_root / (Path(spec["source"]).stem + ".keep.cpp")
        keep_path.write_text(text_out, encoding="utf-8")
        print(f"wrote {keep_path} ({len(text_out.splitlines())} lines)")
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
