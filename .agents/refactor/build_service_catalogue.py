#!/usr/bin/env python3
"""Build translations/services_en.json from the ordered service-string inventory.

The English entries below are aligned with the sorted inventory order produced
by service_i18n.py; the script asserts the counts match and writes a flat
{"<chinese source>": "<english>"} catalogue.
"""

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
INVENTORY = ROOT / ".agents/refactor/service-strings.json"
OUT = ROOT / "translations/services_en.json"

ENGLISH = [
    "\n\n... (preview truncated)",  # 0
    "\n... (preview limited to the first 100 lines)\n",  # 1
    "%1 failed (exit code %2)",  # 2
    "%1 timed out",  # 3
    "<FFChan temporary frame sequence>",  # 4
    "FFmpeg failed (exit code %1)",  # 5
    "Could not write the ICO file",  # 6
    "Could not allocate the ICO image",  # 7
    "Could not scale the ICO image",  # 8
    "Could not encode the ICO frame as PNG",  # 9
    "Could not write the ICO data",  # 10
    "Could not write the ICO data (out of disk space?)",  # 11
    "The ICO source image is empty",  # 12
    "ICO encoding failed",  # 13
    "Could not create the ICO encoding buffer",  # 14
    "JPG encoding failed",  # 15
    "Invalid JSON",  # 16
    "LibreOffice did not produce the expected output file (it may be locked by a running instance). Close LibreOffice and retry.",  # 17
    "Install LibreOffice through your package manager",  # 18
    "LibreOffice conversion failed (exit=%1)",  # 19
    "LibreOffice conversion failed (exit=%1): %2",  # 20
    "LibreOffice conversion timed out (60 s); the process was terminated",  # 21
    "LibreOffice crashed",  # 22
    "LibreOffice crashed: %1",  # 23
    "Linux WPS failed; fell back to another engine (see the log)",  # 24
    "Linux WPS conversion failed (exit=%1)",  # 25
    "Linux WPS conversion timed out (60 s); the process was terminated",  # 26
    "The Linux WPS conversion process crashed",  # 27
    "Converting OFD to .%1 is not supported (fixed-layout rendering needs a dedicated OFD engine). Convert to DOCX/TXT/Markdown/HTML first, or export PDF/images with an OFD reader such as WPS.",  # 28
    "OFD conversion failed",  # 29
    "Office COM conversion failed (exit=%1)",  # 30
    "Office COM conversion timed out (%1 s); the process was terminated",  # 31
    "The PDF page pixels exceed the export limit (about 100 MP). Lower the DPI, use fewer pages, or export in batches.",  # 32
    "The PDF page rendered empty; cannot create XPS",  # 33
    "PNG encoding failed",  # 34
    "Pandoc did not produce an output file",  # 35
    "Pandoc conversion failed (exit=%1)",  # 36
    "Pandoc conversion failed (exit=%1): %2",  # 37
    "Pandoc conversion timed out (60 s); the process was terminated",  # 38
    "Pandoc crashed",  # 39
    "Pandoc crashed: %1",  # 40
    "Wine Office failed; fell back to another engine (see the log)",  # 41
    "Wine Office conversion failed (exit=%1): %2",  # 42
    "Wine Office conversion failed (exit=%1, prefix=%2)",  # 43
    "Wine cscript timed out (90 s)",  # 44
    "Download or extraction failed",  # 45
    "Not a valid OFD file (the ZIP container is damaged, truncated, or missing OFD.xml)",  # 46
    "Could not write the temporary image",  # 47
    "Only image formats are supported here; audio, video and documents cannot be imported",  # 48
    "Invalid task type; cannot re-run",  # 49
    "Portable package extracted and installed",  # 50
    "Could not write the target file (out of disk space or the file is locked): %1",  # 51
    "Could not save the page image",  # 52
    "An animation frame is too large (%1×%2) and exceeds the %3 MB memory budget",  # 53
    "Animation exported · %1 frames",  # 54
    "Too many animation frames: only the first %1 of %2 frames were loaded (memory limit %3 MB)",  # 55
    "Could not write animation frame %1 to the temporary file",  # 56
    "Could not process animation frame %1 (out of memory or parameters too large)",  # 57
    "Image processing failed (out of memory or parameters too large)",  # 58
    "Could not save the image",  # 59
    "Could not write the image",  # 60
    "Image exported",  # 61
    "The image is too large (%1×%2); it exceeds the %3 megapixel limit",  # 62
    "The image file does not exist",  # 63
    "The image service is unavailable",  # 64
    "Processing failed",  # 65
    "Done",  # 66
    "Installation complete",  # 67
    "Installation did not complete or was cancelled",  # 68
    "Installer error: %1\n",  # 69
    "No image loaded yet",  # 70
    "Interrupted",  # 71
    "Cancelled",  # 72
    "Exported as a long image",  # 73
    "Exported as a long image · PDF Render",  # 74
    "Exported page images",  # 75
    "Exported page images · PDF Render",  # 76
    "Paused",  # 77
    "Multi-size ICO created · %1 sizes",  # 78
    "Skipped",  # 79
    "This build has no Qt6::Pdf, so XPS cannot be created",  # 80
    "This format does not support exporting very large images",  # 81
    "No package manager was detected. Copy the command or install from the official site.",  # 82
    "Portable installation is not supported on this system; use the package manager",  # 83
    "Could not save the stitched page image",  # 84
    "Document-to-image export failed",  # 85
    "The document service is unavailable",  # 86
    "Could not save the ICO file: %1",  # 87
    "Could not write the ICO file: %1",  # 88
    "Could not write the animation frame sequence",  # 89
    "Could not write the target file: %1",  # 90
    "Could not write the target file (missing directory or permission denied): %1",  # 91
    "Could not write the target output path: %1",  # 92
    "Could not write the output file",  # 93
    "Could not write the %1 file: %2",  # 94
    "Could not create the LibreOffice temporary directory",  # 95
    "Could not create a temporary file",  # 96
    "Could not create a temporary directory",  # 97
    "Could not create the temporary file for the large-image preview",  # 98
    "Could not start %1; check the path in Settings",  # 99
    "Could not start %1: %2",  # 100
    "Could not start LibreOffice (%1): %2",  # 101
    "Could not start the Linux WPS conversion process: %1",  # 102
    "Could not start Pandoc (%1): %2",  # 103
    "Could not start PowerShell: %1",  # 104
    "Could not start Wine: %1",  # 105
    "Could not start the installer: %1",  # 106
    "Could not create a temporary file in the target directory: %1",  # 107
    "Could not copy the input file to the Wine temporary directory: %1",  # 108
    "Could not render the PDF as images",  # 109
    "Could not move the Wine conversion result to the target path: %1",  # 110
    "Could not parse the OFD structure (Document.xml or a page part is missing, or the XML is damaged)",  # 111
    "Could not parse the document (the file may be damaged, truncated or encrypted)",  # 112
    "Could not parse the spreadsheet (the file may be damaged or encrypted)",  # 113
    "Could not decode the image: %1%2",  # 114
    "Could not decode the image file",  # 115
    "Could not read the PDF to create XPS",  # 116
    "Could not read the source file: %1",  # 117
    "Converting directly from .%1 to .%2 is not supported yet",  # 118
    "Unknown task type",  # 119
    "Unknown error",  # 120
    "No text could be extracted from the PDF (it may be a scan, an empty document or encrypted)",  # 121
    "Fell back from local Office (see the log)",  # 122
    "There are no animation frames to export",  # 123
    "The source file no longer exists; cannot re-run",  # 124
    "The source file is too large (64 MB limit); split it before converting",  # 125
    "Could not generate the large-image preview: %1",  # 126
    "Generating the large-image preview timed out",  # 127
    "The target size is too large (%1×%2, about %3 megapixels); a single image supports at most %4 megapixels. Reduce the export size.",  # 128
    "The target file already exists",  # 129
    "This OFD contains no extractable text (pure image/vector layout), so it cannot be converted to text yet. Export a PDF with an OFD reader such as WPS and retry.",  # 130
    "This OFD is encrypted (password/certificate protected), so its content cannot be read. Open it in an OFD reader and save an unencrypted copy first.",  # 131
    "This OFD stores text as glyph indexes (no Unicode text), so the text cannot be extracted yet",  # 132
    "This PDF is encrypted or permission protected, so its content cannot be read. Remove the protection in a PDF reader and “Save As” a password-free copy, then retry.",  # 133
    "This PDF has no text layer (a scan or pure images), so Word/WPS cannot extract text either. Export the pages as images (PNG/JPG) and run OCR, or process the PDF with OCR software and retry.",  # 134
    "This legacy Office binary format requires LibreOffice or Office/WPS",  # 135
    "Could not decode the large-image preview",  # 136
    "Very large image (%1×%2, %3 megapixels): editing is disabled; only format conversion and output size changes are available",  # 137
    "Conversion complete · %1",  # 138
    "Conversion complete · LibreOffice",  # 139
    "Conversion complete · Linux WPS",  # 140
    "Conversion complete · Native XPS",  # 141
    "Conversion complete · Pandoc",  # 142
    "Conversion complete · Pandoc + PDF",  # 143
    "Conversion complete · built-in engine",  # 144
    "Conversion complete · built-in engine (text only; layout is not preserved)",  # 145
    "The conversion engine did not create an output file",  # 146
    "The conversion engine created an empty output file",  # 147
    "The input document does not exist",  # 148
    "The output is not a valid HTML file",  # 149
    "The output is not a valid OOXML/ODF/EPUB archive (it may be truncated)",  # 150
    "The output is not a valid PDF file (it may be truncated or the engine never wrote it)",  # 151
    "The output is not a valid RTF/OLE document",  # 152
    "The output file was not created",  # 153
    "The output path must differ from the input file; choose another file name",  # 154
    "The output path cannot be empty",  # 155
    "The output path equals the input file; the task was refused",  # 156
    "Could not start the process",  # 157
    "Could not start the process: %1",  # 158
    "Alpha compositing failed (out of memory)",  # 159
    "Stitching the long image failed: the required canvas exceeds the allocatable size or pixel limit",  # 160
    "Another queued task already uses the same output path",  # 161
]


def main() -> int:
    inventory = json.loads(INVENTORY.read_text(encoding="utf-8"))
    keys = list(inventory.keys())
    if len(keys) != len(ENGLISH):
        raise SystemExit(f"count mismatch: {len(keys)} strings vs {len(ENGLISH)} translations")
    catalogue = dict(zip(keys, ENGLISH))
    OUT.write_text(json.dumps(catalogue, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {OUT} ({len(catalogue)} entries)")

    # Sanity: placeholders must survive translation.
    import re
    placeholder = re.compile(r"%\d+")
    for zh, en in catalogue.items():
        if sorted(placeholder.findall(zh)) != sorted(placeholder.findall(en)):
            raise SystemExit(f"placeholder mismatch:\n  zh={zh!r}\n  en={en!r}")
    print("placeholders OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
