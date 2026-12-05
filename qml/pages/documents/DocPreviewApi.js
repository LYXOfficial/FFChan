function previewChunks(page) {
    if (!page.previewText || page.previewText.length === 0) return []
    if (page.previewMode === "richtext") return [page.previewText]
    const lines = page.previewText.split("\n")
    let chunks = []
    let buf = []
    let charCount = 0
    for (let i = 0; i < lines.length; i++) {
        buf.push(lines[i])
        charCount += lines[i].length + 1
        if (buf.length >= 12 || charCount >= 600) {
            chunks.push(buf.join("\n"))
            buf = []
            charCount = 0
        }
    }
    if (buf.length > 0) chunks.push(buf.join("\n"))
    return chunks
}

function resetPdfView(page) {
    page.pdfZoom = 1.0
    page.pdfPanX = 0.0
    page.pdfPanY = 0.0
}

function colLetters(page, idx) {
    let out = ""
    let n = idx + 1
    while (n > 0) {
        const rem = (n - 1) % 26
        out = String.fromCharCode(65 + rem) + out
        n = Math.floor((n - 1) / 26)
    }
    return out
}

function selectedCellText(page) {
    if (page.sheetSelRow < 0 || page.sheetSelRow >= page.previewTableRows.length) return ""
    const row = page.previewTableRows[page.sheetSelRow]
    if (!row || page.sheetSelCol < 0 || page.sheetSelCol >= row.length) return ""
    return String(row[page.sheetSelCol] || "")
}

function applyPreviewResult(page, p) {
    page.previewMode = p.mode || "none"
    page.previewText = p.text || ""
    page.previewPlainText = p.plainText || ""
    page.previewPageText = p.pageText || ""
    page.previewTableRows = p.tableRows || []
    page.previewTableCols = p.tableCols || 0
    page.sheetSelRow = 0
    page.sheetSelCol = 0
    page.previewImageUrl = p.imageUrl || ""
    page.previewPageCount = p.pageCount || 0
    page.previewPageIndex = p.pageIndex || 0
}

// Debounced entry point: a burst of loadInputFile()/page changes collapses
// into a single (still synchronous) page.docServiceRef.previewDocument() call, and
// the loading pill gets painted in between.
function refreshPreview(page, pageIdx) {
    page.previewPendingPage = (pageIdx === undefined || pageIdx < 0) ? 0 : pageIdx
    page.previewPending = true
    page.restartPreviewTimer()
}

function refreshPreviewNow(page, pageIdx) {
    page.previewPending = false
    resetPdfView(page)
    page.previewCopied = false
    page.activeSelectedText = ""
    if (page.inputPath.length === 0) {
        page.richPreviewActive = false
        page.richPreviewSkipped = false
        page.richPreviewForce = false
        page.pdfTextOverlay = false
        page.previewMode = "none"
        page.previewText = ""
        page.previewPlainText = ""
        page.previewPageText = ""
        page.previewTableRows = []
        page.previewTableCols = 0
        page.sheetSelRow = 0
        page.sheetSelCol = 0
        page.previewImageUrl = ""
        page.previewPageCount = 0
        page.previewPageIndex = 0
        page.lastPreviewKey = ""
        page.lastPreviewData = ({})
        page.previewPendingKey = ""
        return
    }
    if (page.richPreviewActive && pageIdx !== undefined && pageIdx >= 0) {
        page.docServiceRef.requestRichPreview(page.inputPath, pageIdx, page.richPreviewForce)
        return
    }
    const pageNo = (pageIdx === undefined || pageIdx < 0) ? 0 : pageIdx
    const key = page.inputPath + "|" + pageNo
    if (key === page.lastPreviewKey) {
        // Same file/page already parsed (e.g. page back-and-forth): reuse it
        // instead of re-parsing the document a second time.
        applyPreviewResult(page, page.lastPreviewData)
        return
    }
    if (key === page.previewPendingKey)
        return
    // P2-10: parsing runs in DocumentService's preview pool; the callback applies
    // the result only while it still matches the newest request.
    page.richPreviewActive = false
    page.previewPendingKey = key
    page.docServiceRef.requestTextPreview(page.inputPath, pageNo, 16000)
}
