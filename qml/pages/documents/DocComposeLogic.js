// Helpers for the compose tabs (image -> PDF and matrix handout).
//
// Context singletons cannot be resolved inside imported .js modules, so every
// function only touches the panel passed in (the panel binds docService /
// sysfetch / taskQueue as ordinary properties).

function fileFilter(panel) {
    const images = "*.png *.jpg *.jpeg *.jpe *.jfif *.webp *.bmp *.gif *.tif *.tiff *.ico *.tga *.ppm *.pgm *.pbm"
                   + " *.avif *.heic *.heif *.jxl *.jp2 *.qoi *.exr *.hdr *.svg"
    if (!panel.isMatrix)
        return "Images (" + images + ");;All Files (*)"
    const docs = panel.docServiceRef.supportedInputExtensions()
    let patterns = images
    for (let i = 0; i < docs.length; i++)
        patterns += " *." + docs[i]
    return "Images & Documents (" + patterns + ");;All Files (*)"
}

function isImagePath(panel, path) {
    const ext = panel.sysfetchRef.fileExtension(path).toLowerCase()
    if (ext.length === 0)
        return false
    return panel.docServiceRef.composeImageExtensions().indexOf(ext) >= 0
}

function addFiles(panel, paths, append) {
    if (!paths || paths.length === 0)
        return
    let next = append ? panel.files.slice() : []
    const seen = ({})
    for (let i = 0; i < next.length; i++)
        seen[next[i].path] = true
    // "Images to PDF" is images only: a document dropped here would fail at
    // export time, so it is skipped here with a visible notice instead.
    let skipped = 0
    for (let i = 0; i < paths.length; i++) {
        const p = paths[i]
        if (!p || p.length === 0 || seen[p])
            continue
        if (!panel.isMatrix && !isImagePath(panel, p)) {
            skipped++
            continue
        }
        seen[p] = true
        next.push({ path: p, name: panel.sysfetchRef.fileName(p), rotation: 0 })
    }
    if (next.length === 0 && skipped === 0)
        return
    panel.files = next
    panel.noticeCount = skipped
    updateOutputSuggestion(panel)
}

function removeAt(panel, idx) {
    if (idx < 0 || idx >= panel.files.length)
        return
    const next = panel.files.slice()
    next.splice(idx, 1)
    panel.files = next
    updateOutputSuggestion(panel)
}

function moveItem(panel, idx, delta) {
    const target = idx + delta
    if (idx < 0 || idx >= panel.files.length || target < 0 || target >= panel.files.length)
        return
    const next = panel.files.slice()
    const item = next.splice(idx, 1)[0]
    next.splice(target, 0, item)
    panel.files = next
}

function rotateAt(panel, idx) {
    if (idx < 0 || idx >= panel.files.length)
        return
    const next = panel.files.slice()
    next[idx] = { path: next[idx].path, name: next[idx].name, rotation: (next[idx].rotation + 90) % 360 }
    panel.files = next
}

function clearFiles(panel) {
    panel.files = []
    panel.outputPath = ""
    panel.userEditedStem = false
    panel.lastExportedPath = ""
}

function stripPdfExt(panel, fullPath) {
    if (!fullPath || fullPath.length === 0)
        return ""
    return fullPath.toLowerCase().endsWith(".pdf") ? fullPath.slice(0, fullPath.length - 4) : fullPath
}

function updateOutputSuggestion(panel) {
    if (panel.files.length === 0) {
        panel.outputPath = ""
        return
    }
    if (panel.userEditedStem && panel.outputPath.length > 0)
        return
    panel.outputPath = panel.sysfetchRef.suggestOutputPath(panel.files[0].path, "pdf")
}

function applyOutputStem(panel, stemText) {
    const cleaned = stripPdfExt(panel, stemText || "")
    panel.userEditedStem = cleaned.length > 0
    panel.outputPath = cleaned.length > 0 ? (cleaned + ".pdf") : ""
}

function inputPaths(panel) {
    const list = []
    for (let i = 0; i < panel.files.length; i++)
        list.push(panel.files[i].path)
    return list
}

function buildOptions(panel) {
    const rotations = []
    for (let i = 0; i < panel.files.length; i++)
        rotations.push(panel.files[i].rotation)
    return {
        mode: panel.mode,
        paper: panel.paper,
        customWidthMm: panel.customWidthMm,
        customHeightMm: panel.customHeightMm,
        orientation: panel.orientation,
        marginMm: panel.marginMm,
        fit: panel.fit,
        upscale: panel.upscale,
        uniformScale: panel.uniformScale,
        rotation: panel.rotationDeg,
        autoRotate: panel.autoRotate,
        trimWhite: panel.trimWhite,
        trimThreshold: panel.trimThreshold,
        dpi: panel.dpi,
        maxDpi: panel.maxDpi,
        pageNumbers: panel.pageNumbers,
        headerText: panel.headerText,
        cols: panel.cols,
        rows: panel.rows,
        order: panel.order,
        gapMm: panel.gapMm,
        cellBorder: panel.cellBorder,
        labels: panel.labels,
        rotations: rotations
    }
}
