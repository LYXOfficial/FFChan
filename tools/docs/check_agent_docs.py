#!/usr/bin/env python3
"""检查 Agent 文档约定是否仍然成立（AGENTS.md + .agents/）。

为什么需要它：AGENTS.md 是每个 Agent 会话唯一自动加载的说明，`.agents/` 是证据与台账。
这两处一旦漂移（链接失效、根目录重新堆满旧报告、台账被绕过），后来的 Agent 就会按错的信息干活。
本脚本把 `.agents/README.md` 里的约定变成可执行检查，建议接进 `make lint` 或 CI 的 lint job。

用法：
    python3 tools/docs/check_agent_docs.py            # 只报错
    python3 tools/docs/check_agent_docs.py --verbose  # 连通过项也打印

退出码：0 = 通过；1 = 有违规。
零依赖，只读，不修改任何文件。
"""

from __future__ import annotations

import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
AGENTS = os.path.join(ROOT, "AGENTS.md")
AGENTS_DIR = os.path.join(ROOT, ".agents")
DOCS_DIR = os.path.join(ROOT, "docs")
ARCH_DIR = os.path.join(DOCS_DIR, "arch")

# AGENTS.md 体积预算：它每次会话都会被完整注入，超过就说明又该往外挪了。
AGENTS_LINES_WARN, AGENTS_BYTES_WARN = 180, 18 * 1024
AGENTS_LINES_FAIL, AGENTS_BYTES_FAIL = 240, 26 * 1024

# `.agents/` 根目录只允许放「当前有效」的东西；历史一律进 archive/。
# 新增一类根目录条目时，请同时更新 `.agents/README.md` 的目录地图。
ALLOWED_ROOT = {
    "README.md",
    "OPEN_ISSUES.md",
    "TEST_METHODOLOGY.md",
    "archive",
    "screenshots",          # 本地证据（gitignored）
    "screenshots-round2",   # 本地证据（gitignored）
    "_work",                # 暂存（gitignored）
}
ALLOWED_ROOT_RE = (
    re.compile(r"REGRESSION_ROUND\d+\.md$"),   # 当前轮总报告
    re.compile(r"HANDOFF_.*\.md$"),            # 进行中的交接单
    re.compile(r"r\d+-findings$"),             # 当前轮分片
    re.compile(r"r\d+-tools$"),                # 当前轮工具
)
ALLOWED_ARCHIVE_RE = re.compile(r"^(round\d+(-\d+)?|reports|refactor)$")

# 文档里出现这些写法说明又在写死会过期的事实
ROT_PATTERNS = [
    (re.compile(r"\b(?:ctest|make test)\b[^\n]{0,24}?\b\d+/\d+\b"), "写死了测试通过数（改成「以实跑为准」）"),
    (re.compile(r"\b\d+\s*条\s*(?:用例|测试)\b"), "写死了用例条数（改成「以实跑为准」）"),
]


def rel(path: str) -> str:
    return os.path.relpath(path, ROOT)


def check_agents_links(errors: list[str]) -> None:
    """AGENTS.md 里的本地 Markdown 链接必须能打开。"""
    text = open(AGENTS, encoding="utf-8").read()
    base = os.path.dirname(AGENTS)
    for m in re.finditer(r"\[[^\]]*\]\(([^)]+)\)", text):
        target = m.group(1).strip()
        if target.startswith(("http://", "https://", "#", "mailto:")):
            continue
        target = target.split("#")[0]
        if not os.path.exists(os.path.normpath(os.path.join(base, target))):
            errors.append("AGENTS.md 链接失效：%s" % m.group(1))


def check_cross_refs(errors: list[str]) -> None:
    """文档里以 `.agents/...` 写的路径必须存在（允许 `{a,b}`、`*`、`<...>` 占位）。"""
    for dirpath, dirnames, filenames in os.walk(AGENTS_DIR):
        dirnames[:] = [d for d in dirnames if d not in {"screenshots", "screenshots-round2", "_work", "__pycache__"}]
        for name in filenames:
            if not name.endswith(".md"):
                continue
            path = os.path.join(dirpath, name)
            text = open(path, encoding="utf-8", errors="replace").read()
            for m in re.finditer(r"\.agents/[A-Za-z0-9_][A-Za-z0-9_./{}-]*", text):
                ref = m.group(0).rstrip(".,;:)`")
                nxt = text[m.end():m.end() + 1]
                if nxt in {"*", "{", "<"} or ref.endswith("-"):
                    continue  # 通配 / 占位 / 被截断的写法
                if any(ch in ref for ch in ("{", "}", "*", "<", ">")):
                    continue
                if ref.startswith(".agents/archive/roundN"):
                    continue  # 文档里的轮次模板
                if ref == ".agents/archive/closed-issues.md":
                    continue  # 台账里约定的「未来收容文件」
                full = os.path.join(ROOT, ref)
                if not (os.path.exists(full) or os.path.exists(full + ".md")):
                    errors.append("%s 引用了不存在的路径：%s" % (rel(path), ref))


def check_layout(errors: list[str], warnings: list[str]) -> None:
    """`.agents/` 根目录与 archive/ 只放约定好的东西。"""
    if not os.path.isdir(AGENTS_DIR):
        errors.append(".agents/ 不存在")
        return
    for entry in sorted(os.listdir(AGENTS_DIR)):
        if entry in ALLOWED_ROOT:
            continue
        if any(rx.match(entry) for rx in ALLOWED_ROOT_RE):
            continue
        warnings.append(
            ".agents/%s 不在根目录白名单内：当前轮材料请在下一轮开始时移进 .agents/archive/roundN/" % entry
        )

    archive = os.path.join(AGENTS_DIR, "archive")
    if not os.path.isdir(archive):
        errors.append(".agents/archive/ 不存在（历史报告应归档到这里）")
        return
    for entry in sorted(os.listdir(archive)):
        if not ALLOWED_ARCHIVE_RE.match(entry):
            warnings.append(".agents/archive/%s 命名不符（应为 roundN/ 或 reports/、refactor/）" % entry)

    for required in ("OPEN_ISSUES.md", "README.md"):
        if not os.path.isfile(os.path.join(AGENTS_DIR, required)):
            errors.append(".agents/%s 缺失（见 AGENTS.md §5「文档与证据维护」）" % required)


def check_agents_size(errors: list[str], warnings: list[str]) -> None:
    """AGENTS.md 必须保持精简（细节应放进 docs/arch/）。"""
    lines = sum(1 for _ in open(AGENTS, encoding="utf-8"))
    size = os.path.getsize(AGENTS)
    msg = "AGENTS.md 目前 %d 行 / %.1f KB" % (lines, size / 1024.0)
    if lines > AGENTS_LINES_FAIL or size > AGENTS_BYTES_FAIL:
        errors.append(msg + "：超过硬上限（%d 行 / %d KB），把模块细节挪进 docs/arch/" % (AGENTS_LINES_FAIL, AGENTS_BYTES_FAIL // 1024))
    elif lines > AGENTS_LINES_WARN or size > AGENTS_BYTES_WARN:
        warnings.append(msg + "：超过建议预算（%d 行 / %d KB），考虑再往外挪一块" % (AGENTS_LINES_WARN, AGENTS_BYTES_WARN // 1024))


def check_docs_links(errors: list[str]) -> None:
    """docs/ 下的本地 Markdown 链接必须能打开。"""
    if not os.path.isdir(DOCS_DIR):
        return
    for dirpath, _dirnames, filenames in os.walk(DOCS_DIR):
        for name in filenames:
            if not name.endswith(".md"):
                continue
            path = os.path.join(dirpath, name)
            text = open(path, encoding="utf-8", errors="replace").read()
            for m in re.finditer(r"\[[^\]]*\]\(([^)]+)\)", text):
                target = m.group(1).strip()
                if target.startswith(("http://", "https://", "#", "mailto:")):
                    continue
                target = target.split("#")[0]
                if not os.path.exists(os.path.normpath(os.path.join(dirpath, target))):
                    errors.append("%s 链接失效：%s" % (rel(path), m.group(1)))


def check_arch_index(errors: list[str]) -> None:
    """docs/arch/ 里每个文件都必须被索引引用，避免出现没人知道的孤儿文档。"""
    index = os.path.join(ARCH_DIR, "README.md")
    if not os.path.isdir(ARCH_DIR) or not os.path.isfile(index):
        errors.append("docs/arch/README.md 缺失（模块文档必须有索引）")
        return
    index_text = open(index, encoding="utf-8").read()
    agents_text = open(AGENTS, encoding="utf-8").read()
    for name in sorted(os.listdir(ARCH_DIR)):
        if not name.endswith(".md") or name == "README.md":
            continue
        if name not in index_text and name not in agents_text:
            errors.append("docs/arch/%s 没有被 docs/arch/README.md 或 AGENTS.md 引用（孤儿文档）" % name)


def check_rot(warnings: list[str]) -> None:
    """AGENTS.md 里不要写死会过期的数字。"""
    text = open(AGENTS, encoding="utf-8").read()
    for lineno, line in enumerate(text.splitlines(), 1):
        for rx, why in ROT_PATTERNS:
            if rx.search(line):
                warnings.append("AGENTS.md:%d %s" % (lineno, why))


def main() -> int:
    ap = argparse.ArgumentParser(description="检查 AGENTS.md / .agents 的维护约定")
    ap.add_argument("--verbose", action="store_true", help="连通过的检查项也打印")
    args = ap.parse_args()

    errors: list[str] = []
    warnings: list[str] = []
    checks = [
        ("AGENTS.md 本地链接", lambda: check_agents_links(errors)),
        ("跨文档 .agents/ 引用", lambda: check_cross_refs(errors)),
        ("目录结构与白名单", lambda: check_layout(errors, warnings)),
        ("写死数字检查", lambda: check_rot(warnings)),
        ("AGENTS.md 体积预算", lambda: check_agents_size(errors, warnings)),
        ("docs/ 内链接", lambda: check_docs_links(errors)),
        ("docs/arch 索引完整性", lambda: check_arch_index(errors)),
    ]
    for title, fn in checks:
        fn()
        if args.verbose:
            print("✓ 已检查：%s" % title)

    for w in warnings:
        print("WARN %s" % w)
    for e in errors:
        print("FAIL %s" % e)
    print("docs check: %d error(s), %d warning(s)" % (len(errors), len(warnings)))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
