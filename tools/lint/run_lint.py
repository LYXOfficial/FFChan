#!/usr/bin/env python3
"""FFChan lint runner.

Checks
  qml        qmllint on every QML file, qmlformat parser check
  i18n       translations/en.json <-> zh_CN.json <-> i18n.tr() usage
  qrc        qml.qrc lists every QML file and every referenced resource exists
  shell      bash -n on every repository shell script
  size       file length budget (.cpp/.h <= 600, .qml <= 400) with inline
             `// lint:allow-long-file: <reason>` opt-outs and a ratcheting
             tools/lint/long-file-baseline.txt for files still being split
  cpp        GCC -Wall -Wextra -Wpedantic (syntax-only, via compile_commands)
             and clang-tidy with the correctness profile in .clang-tidy
  format     optional clang-format drift report (never fails unless --strict-format)

Usage
  python3 tools/lint/run_lint.py                # all checks, strict
  python3 tools/lint/run_lint.py --no-strict    # report findings, exit 0
  python3 tools/lint/run_lint.py --qml --i18n   # selected checks
  python3 tools/lint/run_lint.py --cpp --jobs 8

Environment
  FFCHAN_TEST_BUILD   build dir holding compile_commands.json (default: build-tests, then build)
  QT_QML_IMPORT_PATH  Qt QML import path (default: qmake6 -query QT_INSTALL_QML)
  CLANG_TIDY          clang-tidy executable (default: clang-tidy)
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

GREEN = "\033[32m"
RED = "\033[31m"
YELLOW = "\033[33m"
BOLD = "\033[1m"
RESET = "\033[0m"


def color(text: str, code: str, enabled: bool) -> str:
    return f"{code}{text}{RESET}" if enabled and sys.stdout.isatty() else text


@dataclass
class SectionResult:
    name: str
    ok: bool = True
    findings: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)

    def add(self, message: str) -> None:
        self.ok = False
        self.findings.append(message)

    def note(self, message: str) -> None:
        self.notes.append(message)


def run(cmd: list[str], cwd: Path | None = None, timeout: int = 600) -> subprocess.CompletedProcess:
    return subprocess.run(
        cmd,
        cwd=str(cwd or ROOT),
        text=True,
        capture_output=True,
        timeout=timeout,
    )


def tool_exists(name: str) -> bool:
    return shutil.which(name) is not None


def qt_qml_import_path() -> str:
    env = os.environ.get("QT_QML_IMPORT_PATH")
    if env:
        return env
    for probe in ("qmake6", "qmake", "qtpaths6"):
        if not tool_exists(probe):
            continue
        try:
            r = run([probe, "-query", "QT_INSTALL_QML"], timeout=30)
            path = r.stdout.strip()
            if r.returncode == 0 and path and Path(path).is_dir():
                return path
        except Exception:
            pass
    for guess in (
        "/usr/lib/qt6/qml",
        "/usr/lib/x86_64-linux-gnu/qt6/qml",
        "/usr/local/Qt/6.8.0/gcc_64/qml",
    ):
        if Path(guess).is_dir():
            return guess
    return ""


# ---------------------------------------------------------------------------
# QML
# ---------------------------------------------------------------------------
def lint_qml(args) -> SectionResult:
    res = SectionResult("qml")
    files = sorted((ROOT / "qml").rglob("*.qml"))
    if not files:
        res.add("no QML files found under qml/")
        return res
    if not tool_exists("qmllint"):
        res.add("qmllint not found in PATH (install qt6-declarative / Qt QML tools)")
        return res

    import_path = qt_qml_import_path()
    base = ["qmllint"]
    if import_path:
        base += ["-I", import_path]

    def check(path: Path) -> tuple[Path, subprocess.CompletedProcess]:
        return path, run(base + [str(path)], timeout=120)

    # FFChan exposes its services as QML context properties (settings, ffmpeg,
    # theme, i18n, ...) and uses a few deliberately dynamic objects. Qt 6.8's
    # qmllint reports those as unqualified/missing-property warnings and exits
    # non-zero, while Qt 6.12 only does so with --check-unqualified. Drop only
    # the known false-positive categories below; every other diagnostic stays
    # fatal. Qt's informational "pragma ComponentBehavior" hints are not
    # defects either.
    KNOWN_MISSING_PROPERTY = (
        'Member "WhatHandCursor" not found on type "QtObject"',
        'Member "contentY" not found on type "QQuickItem"',
        'Member "isActionButton" not found on type "QQuickItem"',
        'Member "isBatchDir" not found on type "QQuickItem"',
        'Member "font" not found on type "QQmlApplication"',
        # widget.screen is a QScreen (its virtualX/virtualY are real Qt 6.7+
        # properties) but qmllint types QQuickWindow.screen as plain QObject.
        'Member "virtualX" not found on type "QObject"',
        'Member "virtualY" not found on type "QObject"',
        # TextContextMenuArea.editor is an untyped Item; the actual TextArea or
        # TextEdit it points at does have selectionStart/selectionEnd.
        'Member "selectionStart" not found on type "QQuickItem"',
        'Member "selectionEnd" not found on type "QQuickItem"',
    )

    def ignored_qmllint_warning(line: str, block: list[str]) -> bool:
        if "[unqualified]" in line:
            return True
        if "[with]" in line and "qml/pages/convert/" in line:
            # The Convert*Logic helpers deliberately bind `with (page)` so their
            # short property names resolve against the page. qmllint warns that
            # this style may confuse its unqualified-identifier analysis; the
            # files are pure helpers and the warning is informational only.
            return True
        if "[Quick.layout-positioning]" in line:
            # Qt 6.8 reports this for Popups (not Items and never laid out by
            # the enclosing layout); the real width/height cases were fixed.
            return True
        if "[missing-property]" in line:
            if "qml/components/AppContextMenu.qml" in line:
                return True  # target is a dynamically typed text editor
            if 'Member "show" not found on type "QObject"' in line and any(
                "Qt.inputMethod.show()" in src for src in block[1:]
            ):
                # Qt.inputMethod is a QInputMethod (show() is a real public
                # slot), but Qt 6.8 qmllint types it as plain QObject.
                return True
            return any(pattern in line for pattern in KNOWN_MISSING_PROPERTY)
        return False

    def filter_qmllint(text: str) -> tuple[str, int]:
        lines = text.splitlines()
        kept: list[str] = []
        ignored = 0
        i = 0
        while i < len(lines):
            line = lines[i]
            is_diag = "Warning:" in line or "Error:" in line
            if is_diag:
                block = [line]
                i += 1
                while i < len(lines) and "Warning:" not in lines[i] and "Error:" not in lines[i] \
                        and "Info:" not in lines[i]:
                    block.append(lines[i])
                    i += 1
                if ignored_qmllint_warning(line, block):
                    ignored += 1
                else:
                    kept.extend(block)
                continue
            if line.strip().startswith("Info:"):
                i += 1
                while i < len(lines) and "Warning:" not in lines[i] and "Error:" not in lines[i] \
                        and "Info:" not in lines[i]:
                    i += 1
                continue
            kept.append(line)
            i += 1
        return "\n".join(kept).strip(), ignored

    unqualified_ignored = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for path, proc in pool.map(check, files):
            rel = path.relative_to(ROOT)
            detail, ignored = filter_qmllint((proc.stdout + proc.stderr).strip())
            unqualified_ignored += ignored
            if proc.returncode != 0:
                if detail:
                    res.add(f"{rel}: qmllint failed (exit {proc.returncode})\n{detail}")
                elif ignored == 0:
                    res.add(f"{rel}: qmllint failed (exit {proc.returncode}, syntax error)")
            elif detail:
                # Future Qt versions may print warnings with exit 0.
                res.add(f"{rel}: qmllint reported:\n{detail}")

    # qmlformat is a second, independent parser. It must accept every file.
    if tool_exists("qmlformat"):
        for path in files:
            proc = run(["qmlformat", "-n", str(path)], timeout=120)
            if proc.returncode != 0:
                res.add(f"{path.relative_to(ROOT)}: qmlformat could not parse the file\n"
                        f"{(proc.stdout + proc.stderr).strip()}")

    if res.ok:
        suffix = f" ({unqualified_ignored} known Qt 6.8 qmllint false positives ignored)" if unqualified_ignored else ""
        res.note(f"{len(files)} QML files parsed cleanly{suffix}")
    return res


# ---------------------------------------------------------------------------
# i18n
# ---------------------------------------------------------------------------
TR_CALL_RE = re.compile(r'i18n\.tr\(\s*"([^"]+)"')

# Layout suffixes that are intentionally empty in one language: the Chinese
# 2-step bridge sentence needs the trailing word after the second picker, while
# the English sentence already ends at the previous fragment. Keeping them empty
# avoids visible punctuation between the picker and the end of the row.
EMPTY_TRANSLATION_ALLOWED = {
    "textCodec.bridge.mojibakeEnd",
    "textCodec.bridge.transcodeEnd",
}


def lint_i18n(_args) -> SectionResult:
    res = SectionResult("i18n")
    en_path = ROOT / "translations" / "en.json"
    zh_path = ROOT / "translations" / "zh_CN.json"
    for p in (en_path, zh_path):
        if not p.is_file():
            res.add(f"missing catalogue: {p.relative_to(ROOT)}")
            return res
    try:
        en = json.loads(en_path.read_text(encoding="utf-8"))
        zh = json.loads(zh_path.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001
        res.add(f"invalid JSON in translations: {exc}")
        return res

    if not isinstance(en, dict) or not isinstance(zh, dict):
        res.add("translation catalogues must be JSON objects")
        return res

    for name, data in (("en.json", en), ("zh_CN.json", zh)):
        for key, value in data.items():
            empty_ok = name == "en.json" and key in EMPTY_TRANSLATION_ALLOWED
            if not isinstance(value, str) or (value.strip() == "" and not empty_ok):
                res.add(f"{name}: empty or non-string value for key {key!r}")

    only_en = sorted(set(en) - set(zh))
    only_zh = sorted(set(zh) - set(en))
    if only_en:
        res.add(f"keys only in en.json: {only_en[:20]}{' ...' if len(only_en) > 20 else ''}")
    if only_zh:
        res.add(f"keys only in zh_CN.json: {only_zh[:20]}{' ...' if len(only_zh) > 20 else ''}")

    used: set[str] = set()
    for path in sorted((ROOT / "qml").rglob("*.qml")):
        used.update(TR_CALL_RE.findall(path.read_text(encoding="utf-8")))

    # Some call sites build the key dynamically, e.g. i18n.tr("status." + s).
    # Expand the known prefixes and verify every concrete key exists.
    dynamic_prefixes = {
        "language.": ["en", "zh_CN"],
        "status.": ["queued", "running", "paused", "completed", "failed", "cancelled"],
        "wizard.theme.mode.": ["auto", "light", "dark"],
        "settings.shellBackend.": ["kde", "gnome", "nemo", "thunar", "caja"],
    }
    unresolved: set[str] = set()
    for key in list(used):
        if key.endswith("."):
            suffixes = dynamic_prefixes.get(key)
            if suffixes is None:
                res.note(f"unknown dynamic i18n prefix ignored: {key!r}")
                continue
            for suffix in suffixes:
                used.add(key + suffix)
            unresolved.add(key)
    used -= unresolved

    missing = sorted(used - set(en))
    if missing:
        res.add(f"i18n.tr() keys missing from catalogues: {missing[:20]}")

    # Placeholders such as %1 / {0} should survive translation.
    placeholder_re = re.compile(r"%\d+|\{\d+\}")
    for key in sorted(set(en) & set(zh)):
        a = sorted(placeholder_re.findall(str(en[key])))
        b = sorted(placeholder_re.findall(str(zh[key])))
        if a != b:
            res.add(f"placeholder mismatch for {key!r}: en={a} zh={b}")

    if res.ok:
        res.note(f"{len(en)} keys, {len(used)} referenced by QML")
    return res


# ---------------------------------------------------------------------------
# qrc
# ---------------------------------------------------------------------------
QRC_FILE_RE = re.compile(r"<file(?:\s+alias=\"([^\"]*)\")?\s*>([^<]+)</file>")


def lint_qrc(_args) -> SectionResult:
    res = SectionResult("qrc")
    qrc = ROOT / "src" / "qml.qrc"
    if not qrc.is_file():
        res.add("src/qml.qrc not found")
        return res
    text = qrc.read_text(encoding="utf-8")
    listed: set[Path] = set()
    for m in QRC_FILE_RE.finditer(text):
        raw = m.group(2).strip()
        listed.add((qrc.parent / raw).resolve())

    qml_files = {p.resolve() for p in (ROOT / "qml").rglob("*.qml")}
    missing_from_qrc = sorted(qml_files - listed)
    for p in missing_from_qrc:
        res.add(f"{p.relative_to(ROOT)} is not listed in src/qml.qrc")

    for p in sorted(listed - qml_files):
        if not p.exists():
            res.add(f"src/qml.qrc references missing file: {p}")

    required = [
        ROOT / "icon.png",
        ROOT / "translations" / "en.json",
        ROOT / "translations" / "zh_CN.json",
    ]
    required_set = {p.resolve() for p in required}
    for p in required_set - listed:
        res.add(f"{p.relative_to(ROOT)} is not bundled in src/qml.qrc")

    if res.ok:
        res.note(f"{len(listed)} resources, {len(qml_files)} QML files")
    return res


# ---------------------------------------------------------------------------
# Shell
# ---------------------------------------------------------------------------
def lint_shell(_args) -> SectionResult:
    res = SectionResult("shell")
    scripts = sorted(
        list((ROOT / "tests").rglob("*.sh"))
        + list((ROOT / "tools").rglob("*.sh"))
        + list((ROOT / "packaging").rglob("*.sh"))
    )
    if not scripts:
        res.note("no shell scripts")
        return res
    for script in scripts:
        proc = run(["bash", "-n", str(script)], timeout=60)
        if proc.returncode != 0:
            res.add(f"{script.relative_to(ROOT)}: bash -n failed\n{(proc.stdout + proc.stderr).strip()}")
        if not os.access(script, os.X_OK):
            res.note(f"{script.relative_to(ROOT)} is not executable (chmod +x recommended)")
    if res.ok:
        res.note(f"{len(scripts)} scripts")
    return res


# ---------------------------------------------------------------------------
# File length (module health)
# ---------------------------------------------------------------------------
# Long files hide coupling and make review hard. Keep translation units and QML
# components reviewable; a file that genuinely must stay long opts out with an
# inline marker in its first lines:
#     // lint:allow-long-file: <reason>
# Files that predate the rule are ratcheted down through the baseline file, so
# every refactor commit removes its own entries and lint stays green on the way.
SIZE_LIMITS = {
    ".cpp": 600,
    ".cc": 600,
    ".cxx": 600,
    ".h": 600,
    ".hpp": 600,
    ".qml": 400,
}
SIZE_ALLOW_RE = re.compile(r"lint:allow-long-file\s*:\s*(\S.*)$")
SIZE_ALLOW_SEARCH_LINES = 12
SIZE_BASELINE_PATH = ROOT / "tools" / "lint" / "long-file-baseline.txt"


def size_files() -> list[Path]:
    files: list[Path] = []
    for top in ("src", "qml"):
        base = ROOT / top
        if not base.is_dir():
            continue
        files.extend(path for path in sorted(base.rglob("*"))
                     if path.is_file() and path.suffix in SIZE_LIMITS)
    return files


def size_baseline() -> set[str]:
    if not SIZE_BASELINE_PATH.is_file():
        return set()
    entries: set[str] = set()
    for line in SIZE_BASELINE_PATH.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            entries.add(line)
    return entries


def size_allow_reason(path: Path) -> str:
    try:
        with path.open(encoding="utf-8", errors="replace") as handle:
            for index, line in enumerate(handle):
                if index >= SIZE_ALLOW_SEARCH_LINES:
                    break
                match = SIZE_ALLOW_RE.search(line)
                if match:
                    return match.group(1).strip()
    except OSError:
        return ""
    return ""


def lint_size(_args) -> SectionResult:
    res = SectionResult("size")
    baseline = size_baseline()
    checked = 0
    allowed = 0
    for path in size_files():
        checked += 1
        rel = path.relative_to(ROOT).as_posix()
        limit = SIZE_LIMITS[path.suffix]
        with path.open("rb") as handle:
            lines = sum(1 for _ in handle)
        if lines <= limit:
            continue
        reason = size_allow_reason(path)
        if reason:
            allowed += 1
            res.note(f"{rel}: {lines} lines > {limit} (allowed: {reason})")
        elif rel in baseline:
            res.note(f"{rel}: {lines} lines > {limit} (baseline; pending refactor)")
        else:
            res.add(f"{rel}: {lines} lines exceeds the {limit}-line limit "
                    f"(split it, or declare `lint:allow-long-file: <reason>`)")
    if res.ok:
        res.note(f"{checked} files within the length budget"
                 f" ({allowed} allowed, {len(baseline)} baseline entries)")
    return res


# ---------------------------------------------------------------------------
# C++: compile_commands based checks
# ---------------------------------------------------------------------------
def find_compile_db() -> Path | None:
    candidates = []
    env = os.environ.get("FFCHAN_TEST_BUILD")
    if env:
        candidates.append(ROOT / env)
    candidates += [ROOT / "build-tests", ROOT / "build"]
    for cand in candidates:
        db = cand / "compile_commands.json"
        if db.is_file():
            return db
    return None


def load_db(db_path: Path) -> list[dict]:
    with db_path.open(encoding="utf-8") as fh:
        entries = json.load(fh)
    out = []
    for e in entries:
        file_path = Path(e.get("file", "")).resolve()
        if file_path.suffix not in (".cpp", ".cc", ".cxx"):
            continue
        try:
            file_path.relative_to((ROOT / "src").resolve())
        except ValueError:
            continue
        cmd = e.get("command") or " ".join(e.get("arguments", []))
        if not cmd:
            continue
        out.append({"directory": e.get("directory", str(ROOT)), "file": str(file_path), "command": cmd})
    return sorted(out, key=lambda x: x["file"])


STRIPPED_FLAGS = {
    "-mno-direct-extern-access",  # GCC 16 / Qt, unknown to clang-tidy
    "-fno-direct-extern-access",
}


def argv_without_unknown_flags(command: str) -> list[str]:
    """Compile command with GCC-only flags clang-tidy does not understand removed."""
    return [arg for arg in shlex.split(command) if arg not in STRIPPED_FLAGS]


def sanitized_argv(command: str) -> list[str]:
    """Compile command reduced to a pure syntax check (drops -c / -o output)."""
    argv = argv_without_unknown_flags(command)
    out: list[str] = []
    skip_next = False
    for arg in argv:
        if skip_next:
            skip_next = False
            continue
        if arg in ("-o", "-MF", "-MT", "-MQ"):
            skip_next = True
            continue
        if arg == "-c":
            continue
        out.append(arg)
    return out


DIAG_RE = re.compile(r"^(?P<file>.+?):(?P<line>\d+):(?P<col>\d+):\s+(?P<sev>warning|error|note):\s+(?P<msg>.*)$")


def lint_cpp_warnings(entries: list[dict], args) -> SectionResult:
    res = SectionResult("cpp:warnings")
    if not entries:
        res.add("no C++ sources found in compile_commands.json")
        return res

    def check(entry: dict) -> tuple[dict, subprocess.CompletedProcess]:
        argv = sanitized_argv(entry["command"])
        argv += ["-fsyntax-only", "-Wall", "-Wextra", "-Wpedantic"]
        try:
            proc = subprocess.run(
                argv,
                cwd=entry["directory"],
                text=True,
                capture_output=True,
                timeout=args.timeout,
                env={**os.environ, "LC_ALL": "C", "LANG": "C"},
            )
        except Exception as exc:  # noqa: BLE001
            proc = subprocess.CompletedProcess(argv, 99, "", str(exc))
        return entry, proc

    seen: set[tuple[str, int, str]] = set()
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for entry, proc in pool.map(check, entries):
            output = proc.stdout + proc.stderr
            for line in output.splitlines():
                m = DIAG_RE.match(line.strip())
                if not m:
                    continue
                if "/_deps/" in m.group("file") or "/usr/" in m.group("file"):
                    continue
                rel = m.group("file")
                try:
                    rel = str(Path(rel).resolve().relative_to(ROOT))
                except ValueError:
                    pass
                key = (rel, int(m.group("line")), m.group("msg"))
                if key in seen:
                    continue
                seen.add(key)
                res.add(f"{rel}:{m.group('line')}:{m.group('col')}: "
                        f"{m.group('sev')}: {m.group('msg')}")
            if proc.returncode != 0 and not output.strip():
                res.add(f"{entry['file']}: compiler exited {proc.returncode} without diagnostics")

    if res.ok:
        res.note(f"{len(entries)} translation units clean")
    return res


def lint_clang_tidy(entries: list[dict], args) -> SectionResult:
    res = SectionResult("cpp:clang-tidy")
    clang_tidy = os.environ.get("CLANG_TIDY", "clang-tidy")
    if not tool_exists(clang_tidy):
        res.add(f"{clang_tidy} not found in PATH")
        return res
    if not entries:
        res.add("no C++ sources found")
        return res

    # clang-tidy needs one compile_commands.json whose directory matches.
    tmp_dir = ROOT / "build-tests" / "lint-db"
    tmp_dir.mkdir(parents=True, exist_ok=True)
    db_path = tmp_dir / "compile_commands.json"
    tidy_entries = [
        {
            "directory": e["directory"],
            "file": e["file"],
            "command": shlex.join(argv_without_unknown_flags(e["command"])),
        }
        for e in entries
    ]
    db_path.write_text(json.dumps(tidy_entries, indent=1), encoding="utf-8")

    def check(entry: dict) -> tuple[dict, subprocess.CompletedProcess]:
        try:
            proc = subprocess.run(
                [clang_tidy, "-p", str(tmp_dir), entry["file"]],
                cwd=str(ROOT),
                text=True,
                capture_output=True,
                timeout=args.timeout,
                env={**os.environ, "LC_ALL": "C", "LANG": "C"},
            )
        except Exception as exc:  # noqa: BLE001
            proc = subprocess.CompletedProcess([], 99, "", str(exc))
        return entry, proc

    seen: set[tuple[str, int, str]] = set()
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for entry, proc in pool.map(check, entries):
            output = proc.stdout + proc.stderr
            for line in output.splitlines():
                m = DIAG_RE.match(line.strip())
                if not m:
                    continue
                if "/_deps/" in m.group("file") or "/usr/" in m.group("file"):
                    continue
                rel = m.group("file")
                try:
                    rel = str(Path(rel).resolve().relative_to(ROOT))
                except ValueError:
                    pass
                key = (rel, int(m.group("line")), m.group("msg"))
                if key in seen:
                    continue
                seen.add(key)
                res.add(f"{rel}:{m.group('line')}:{m.group('col')}: "
                        f"{m.group('sev')}: {m.group('msg')}")
            if "error:" in output and "clang-diagnostic-error" in output:
                first = next((ln for ln in output.splitlines() if "clang-diagnostic-error" in ln), "")
                res.add(f"{entry['file']}: clang-tidy could not build the AST: {first.strip()}")

    if res.ok:
        res.note(f"{len(entries)} translation units clean")
    return res


def lint_format(entries: list[dict], args) -> SectionResult:
    res = SectionResult("format")
    clang_format = os.environ.get("CLANG_FORMAT", "clang-format")
    if not tool_exists(clang_format):
        res.note("clang-format not installed, skipped")
        return res
    style = "{BasedOnStyle: LLVM, IndentWidth: 2, TabWidth: 2, ColumnLimit: 120, SortIncludes: false}"
    drift = 0
    for entry in entries:
        proc = run([clang_format, "--dry-run", "--Werror", f"--style={style}", entry["file"]],
                   timeout=args.timeout)
        if proc.returncode != 0:
            drift += 1
    if drift and args.strict_format:
        res.add(f"{drift} file(s) are not clang-formatted (run clang-format -i)")
    elif drift:
        res.note(f"{drift} file(s) would be reformatted (non-blocking; use --strict-format to enforce)")
    else:
        res.note(f"{len(entries)} files formatted")
    return res


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
ALL_CHECKS = ["qml", "i18n", "qrc", "shell", "size", "cpp", "format"]


def main() -> int:
    parser = argparse.ArgumentParser(description="FFChan lint runner")
    parser.add_argument("--qml", action="store_true", help="QML syntax/lint")
    parser.add_argument("--i18n", action="store_true", help="translation catalogue consistency")
    parser.add_argument("--qrc", action="store_true", help="qrc resource coverage")
    parser.add_argument("--shell", action="store_true", help="shell script syntax")
    parser.add_argument("--size", action="store_true", help="file length budget")
    parser.add_argument("--cpp", action="store_true", help="C++ compiler warnings + clang-tidy")
    parser.add_argument("--format", action="store_true", help="clang-format drift report")
    parser.add_argument("--all", action="store_true", help="run every check (default)")
    parser.add_argument("--no-strict", action="store_true", help="exit 0 even when findings exist")
    parser.add_argument("--strict-format", action="store_true", help="make clang-format drift fatal")
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) // 2),
                        help="parallelism (default: half the CPUs)")
    parser.add_argument("--timeout", type=int, default=300, help="per-file timeout in seconds")
    args = parser.parse_args()

    selected = [c for c in ALL_CHECKS if getattr(args, c)]
    if not selected or args.all:
        selected = ALL_CHECKS

    results: list[SectionResult] = []
    db = find_compile_db()
    entries: list[dict] = []
    if any(c in selected for c in ("cpp", "format")):
        if db is None:
            print(color("warning: no compile_commands.json found; run `make configure-tests` first. "
                        "Skipping C++ checks.", YELLOW, True))
        else:
            entries = load_db(db)

    if "qml" in selected:
        results.append(lint_qml(args))
    if "i18n" in selected:
        results.append(lint_i18n(args))
    if "qrc" in selected:
        results.append(lint_qrc(args))
    if "shell" in selected:
        results.append(lint_shell(args))
    if "size" in selected:
        results.append(lint_size(args))
    if "cpp" in selected and entries:
        results.append(lint_cpp_warnings(entries, args))
        results.append(lint_clang_tidy(entries, args))
    if "format" in selected and entries:
        results.append(lint_format(entries, args))

    print(f"\n{BOLD}FFChan lint{RESET}")
    failed = 0
    for res in results:
        status = color("PASS", GREEN, True) if res.ok else color("FAIL", RED, True)
        if not res.ok:
            failed += 1
        print(f"  [{status}] {res.name}")
        for note in res.notes:
            print(f"         {note}")
        for finding in res.findings:
            for line in finding.splitlines():
                print(f"    {line}")

    total = sum(len(r.findings) for r in results)
    print(f"\n{len(results)} checks, {failed} failed, {total} finding(s)")
    if failed and not args.no_strict:
        print(color("Lint failed. Fix the findings above or rerun with --no-strict.", RED, True))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
