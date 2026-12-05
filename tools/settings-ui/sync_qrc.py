#!/usr/bin/env python3
"""Keep src/qml.qrc in sync with the files under qml/pages/settings/.

Adds an entry for every existing settings QML/JS file and drops entries whose
file disappeared. The block is kept after the documents page entries, matching
the surrounding ordering.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
QRC = ROOT / "src/qml.qrc"
SETTINGS = ROOT / "qml/pages/settings"

ENTRY = re.compile(r'^(\s*)<file alias="(qml/pages/settings/[^"]+)">([^<]+)</file>\s*$')


def main() -> int:
    lines = QRC.read_text().splitlines()
    kept = [line for line in lines if not ENTRY.match(line)]

    files = sorted(p for p in SETTINGS.iterdir() if p.is_file())
    block = [
        f'    <file alias="qml/pages/settings/{p.name}">../qml/pages/settings/{p.name}</file>'
        for p in files
    ]

    # Insert after the last documents-page entry, otherwise before the first
    # remaining pages entry that sorts after "settings".
    insert_at = None
    for i, line in enumerate(kept):
        if 'alias="qml/pages/documents/' in line:
            insert_at = i + 1
    if insert_at is None:
        for i, line in enumerate(kept):
            if 'alias="qml/pages/' in line and "settings/" not in line:
                insert_at = i
                break
    if insert_at is None:
        raise SystemExit("cannot find an insertion point in src/qml.qrc")

    out = kept[:insert_at] + block + kept[insert_at:]
    QRC.write_text("\n".join(out) + "\n")
    print(f"qrc: {len(block)} settings entries")
    return 0


if __name__ == "__main__":
    sys.exit(main())
