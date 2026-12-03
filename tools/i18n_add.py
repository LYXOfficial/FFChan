#!/usr/bin/env python3
"""Add/remove translation keys in en.json + zh_CN.json under a single lock.

Multiple agents edit the same two translation catalogues in parallel, so every
edit must go through this helper instead of hand-editing the JSON files.

Input (stdin, JSON):
  {"add": {"key.name": {"en": "English text", "zh_CN": "中文文案"}},
   "remove": ["obsolete.key"]}

Both catalogues are rewritten atomically and their key sets are verified to be
identical. Existing keys are overwritten (use this for copy changes too).
"""

import json
import os
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CATALOGUES = {"en": ROOT / "translations" / "en.json", "zh_CN": ROOT / "translations" / "zh_CN.json"}
LOCK_PATH = Path(tempfile.gettempdir()) / "ffchan-i18n.lock"

try:  # POSIX agents only; Windows falls back to no lock (single-writer usage).
    import fcntl
except ImportError:  # pragma: no cover
    fcntl = None


def main() -> int:
    payload = json.load(sys.stdin)
    adds = payload.get("add") or {}
    removes = payload.get("remove") or []

    lock_file = open(LOCK_PATH, "w", encoding="utf-8")
    try:
        if fcntl is not None:
            fcntl.flock(lock_file, fcntl.LOCK_EX)

        data = {name: json.loads(path.read_text(encoding="utf-8")) for name, path in CATALOGUES.items()}
        for key, pair in adds.items():
            for name in CATALOGUES:
                if name not in pair or not isinstance(pair[name], str) or not pair[name]:
                    print(f"missing translation for {key!r} in {name}", file=sys.stderr)
                    return 2
                data[name][key] = pair[name]
        for key in removes:
            for name in CATALOGUES:
                data[name].pop(key, None)

        if set(data["en"]) != set(data["zh_CN"]):
            only_en = sorted(set(data["en"]) - set(data["zh_CN"]))[:10]
            only_zh = sorted(set(data["zh_CN"]) - set(data["en"]))[:10]
            print(f"catalogue key sets diverged: en-only={only_en} zh-only={only_zh}", file=sys.stderr)
            return 3

        for name, path in CATALOGUES.items():
            tmp = path.with_suffix(".json.tmp")
            tmp.write_text(json.dumps(data[name], ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
            os.replace(tmp, path)

        print(f"i18n: {len(data['en'])} keys (+{len(adds)}/-{len(removes)})")
        return 0
    finally:
        if fcntl is not None:
            fcntl.flock(lock_file, fcntl.LOCK_UN)
        lock_file.close()


if __name__ == "__main__":
    sys.exit(main())
