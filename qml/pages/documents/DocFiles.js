function rebuildBatchTargets(page, preserveCurrent) {
    const prevExt = preserveCurrent ? page.currentTargetExt() : ""
    let union = []
    let seen = ({})
    for (let i = 0; i < page.batchFiles.length; i++) {
        const list = page.docServiceRef.compatibleTargets(page.batchFiles[i])
        for (let j = 0; j < list.length; j++) {
            if (!seen[list[j]]) {
                seen[list[j]] = true
                union.push(list[j])
            }
        }
    }
    page.targetFormats = union.length > 0 ? union : page.docServiceRef.allTargetFormats()
    const idx = prevExt.length > 0 ? page.targetFormats.indexOf(prevExt) : -1
    page.targetIndex = idx >= 0 ? idx : 0
}

function previewBatchItem(page, idx) {
    if (idx < 0 || idx >= page.batchFiles.length) return
    page.batchActiveIndex = idx
    page.inputPath = page.batchFiles[idx]
    page.richPreviewActive = false
    page.richPreviewSkipped = false
    page.richPreviewForce = false
    page.pdfTextOverlay = false
    if (page.pdfMetaMode === "preserve") page.syncPdfMetadataFromFile()
    page.refreshPreview(0)
    updateOutputSuggestion(page)
}

function loadInputFile(page, path, preserveParams) {
    if (!path || path.length === 0) return
    const previousTarget = page.targetIndex
    page.batchFiles = [path]
    page.batchActiveIndex = 0
    page.inputPath = path
    page.richPreviewActive = false
    page.richPreviewSkipped = false
    page.richPreviewForce = false
    page.pdfTextOverlay = false
    page.userEditedOutputStem = false
    page.lastExportedPath = ""
    page.targetFormats = page.docServiceRef.compatibleTargets(path)
    page.targetIndex = preserveParams
                   ? Math.max(0, Math.min(previousTarget, page.targetFormats.length - 1))
                   : 0
    page.syncPdfMetadataFromFile()
    page.hasUnsavedChanges = false
    page.refreshPreview(0)
    updateOutputSuggestion(page)
}

function loadInputFiles(page, paths, append) {
    if (!paths || paths.length === 0) return
    let next = append ? page.batchFiles.slice() : []
    let seen = ({})
    for (let i = 0; i < next.length; i++) seen[next[i]] = true
    for (let i = 0; i < paths.length; i++) {
        const p = paths[i]
        if (p && p.length > 0 && !seen[p]) {
            seen[p] = true
            next.push(p)
        }
    }
    if (next.length === 0) return
    if (next.length === 1) {
        loadInputFile(page, next[0])
        return
    }
    const hadBatch = page.batchFiles.length >= 2
    page.batchFiles = next
    if (!append || page.batchActiveIndex >= next.length) page.batchActiveIndex = 0
    page.lastExportedPath = ""
    page.hasUnsavedChanges = false
    rebuildBatchTargets(page, hadBatch || append)
    previewBatchItem(page, page.batchActiveIndex)
}

function removeBatchItem(page, idx) {
    if (idx < 0 || idx >= page.batchFiles.length) return
    let next = page.batchFiles.slice()
    next.splice(idx, 1)
    if (next.length === 0) {
        clearLoadedFile(page)
        return
    }
    if (next.length === 1) {
        loadInputFile(page, next[0])
        return
    }
    page.batchFiles = next
    if (page.batchActiveIndex >= next.length) page.batchActiveIndex = next.length - 1
    rebuildBatchTargets(page, true)
    previewBatchItem(page, page.batchActiveIndex)
}

function reserveUniqueOutputPath(page, candidate, reserved) {
    const key = candidate.toLowerCase()
    if (!reserved[key]) {
        reserved[key] = true
        return candidate
    }
    const dir = page.sysfetchRef.dirPath(candidate)
    const base = page.sysfetchRef.baseName(candidate)
    const ext = page.sysfetchRef.fileExtension(candidate)
    for (let n = 2; n < 10000; n++) {
        const alt = page.sysfetchRef.joinPath(dir, base + "_" + n + (ext.length > 0 ? ("." + ext) : ""))
        const altKey = alt.toLowerCase()
        if (!reserved[altKey]) {
            reserved[altKey] = true
            return alt
        }
    }
    return candidate
}

function computeBatchOutputPath(page, srcPath, index) {
    if (!srcPath || srcPath.length === 0) return ""
    const dir = page.batchOutputDir.length > 0 ? page.batchOutputDir : page.sysfetchRef.dirPath(srcPath)
    // Keep the single-file naming rule, then apply the shared sequence rule so
    // batch outputs are numbered consistently with document/code-shot pages.
    const base = page.sysfetchRef.formatOutputStem(page.sysfetchRef.baseName(srcPath))
    const stem = page.sysfetchRef.formatIndexedStem(base, index > 0 ? index : 1)
    const ext = page.currentTargetExt()
    return page.sysfetchRef.joinPath(dir, ext.length > 0 ? (stem + "." + ext) : stem)
}

function stripPathExt(page, fullPath) {
    if (!fullPath || fullPath.length === 0) return ""
    const ext = page.sysfetchRef.fileExtension(fullPath)
    if (ext.length > 0 && fullPath.toLowerCase().endsWith("." + ext.toLowerCase())) {
        return fullPath.slice(0, fullPath.length - ext.length - 1)
    }
    return fullPath
}

function applyOutputStem(page, stemText) {
    const ext = page.currentTargetExt()
    let cleaned = stemText || ""
    if (ext.length > 0 && cleaned.toLowerCase().endsWith("." + ext.toLowerCase())) {
        cleaned = cleaned.slice(0, cleaned.length - ext.length - 1)
    }
    page.userEditedOutputStem = cleaned.length > 0
    page.outputPath = cleaned.length > 0 ? (cleaned + "." + ext) : ""
}

function updateOutputSuggestion(page) {
    if (page.inputPath.length > 0 && page.targetFormats.length > 0) {
        const ext = page.currentTargetExt()
        if (page.userEditedOutputStem && page.outputPath.length > 0) {
            page.outputPath = stripPathExt(page, page.outputPath) + "." + ext
        } else {
            page.outputPath = page.sysfetchRef.suggestOutputPath(page.inputPath, ext)
        }
    }
}

function clearLoadedFile(page) {
    page.batchFiles = []
    page.batchActiveIndex = 0
    page.inputPath = ""
    page.outputPath = ""
    page.userEditedOutputStem = false
    page.lastExportedPath = ""
    page.previewText = ""
    page.previewMode = "none"
    page.previewImageUrl = ""
    page.previewPageCount = 0
    page.previewPageIndex = 0
    page.previewPending = false
    page.lastPreviewKey = ""
    page.lastPreviewData = ({})
    page.richPreviewActive = false
    page.richPreviewSkipped = false
    page.richPreviewForce = false
    page.targetFormats = page.docServiceRef.allTargetFormats()
    page.targetIndex = 0
    page.syncPdfMetadataFromFile()
    page.hasUnsavedChanges = false
}
