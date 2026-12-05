# ---------------------------------------------------------------------------
# File length (module health)
# ---------------------------------------------------------------------------
# Long files hide coupling and make review hard. Keep translation units and QML
# components to a reviewable size; a file that genuinely has to stay long may
# opt out with an inline marker in its first lines:
#     // lint:allow-long-file: <reason>
# Files that predate the rule are ratcheted down through the baseline file, so
# every refactor commit removes its own entries and `make lint` stays green.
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


def _size_files():
    for top in ("src", "qml"):
        base = ROOT / top
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if not path.is_file() or path.suffix not in SIZE_LIMITS:
                continue
            yield path


def _size_baseline() -> set[str]:
    if not SIZE_BASELINE_PATH.is_file():
        return set()
    entries: set[str] = set()
    for line in SIZE_BASELINE_PATH.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            entries.add(line)
    return entries


def _size_allow_reason(path: Path) -> str:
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
    baseline = _size_baseline()
    checked = 0
    allowed = 0
    for path in _size_files():
        checked += 1
        rel = str(path.relative_to(ROOT))
        limit = SIZE_LIMITS[path.suffix]
        with path.open("rb") as handle:
            lines = sum(1 for _ in handle)
        if lines <= limit:
            continue
        reason = _size_allow_reason(path)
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
