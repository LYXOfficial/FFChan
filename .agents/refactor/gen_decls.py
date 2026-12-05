#!/usr/bin/env python3
"""Generate declarations for named namespace-scope functions of a C++ source file."""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

NAMES = """xmlEscapeText localAttribute stripRtfToPlainText stripMarkdownToPlainText
stripLatexToPlainText stripMarkupToPlainText renderTextDocToPdf parseDelimited
serializeDelimited rowsToHtmlTableFragment rowsToHtmlTable rowsToMarkdownTable
yamlToJson jsonToYaml mimeForImagePath isWordOoxml isPptOoxml isExcelOoxml
isOdfWord isOdfPpt isOdfExcel isLegacyOffice isSpreadsheetExt wordComFormatId
excelComFormatId pptComFormatId extractDocxToHtmlAndText extractPptxToHtmlAndText
extractXlsxSheets extractXlsxToRows extractOdfToHtmlAndText extractEpubToHtmlAndText
extractLegacyOfficeText extractXpsToHtmlAndText extractOfdToHtmlAndText
writeMinimalDocx writeTableDocx writeTableRtfDoc writeMinimalXlsx tryXpsToPdf
writePdfToXps probePdfTextLayer""".split()


def main() -> int:
    src = ROOT / "src/services/DocumentService.cpp"
    lines = src.read_text(encoding="utf-8").splitlines()
    out: list[str] = []
    missing: list[str] = []
    for name in NAMES:
        pat = re.compile(r"^[A-Za-z_][\w:<>,&\* ]*?\b" + re.escape(name) + r"\s*\(")
        found = None
        for i, line in enumerate(lines):
            if not pat.match(line):
                continue
            if line.rstrip().endswith(";"):
                continue
            found = i
            break
        if found is None:
            missing.append(name)
            continue
        block = []
        depth = 0
        j = found
        while j < len(lines):
            line = lines[j]
            block.append(line)
            depth += line.count("(") - line.count(")")
            if depth <= 0 and ("{" in line or line.rstrip().endswith("{")):
                break
            j += 1
        sig = " ".join(part.strip() for part in block)
        if "{" in sig:
            sig = sig.split("{", 1)[0]
        sig = re.sub(r"\s+", " ", sig).strip()
        if not sig.endswith(")"):
            # Defensive: a definition spread over lines that ended oddly.
            sig = sig.rstrip()
        out.append(sig + ";")
    print("\n".join(out))
    if missing:
        print("MISSING: " + " ".join(missing), file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
