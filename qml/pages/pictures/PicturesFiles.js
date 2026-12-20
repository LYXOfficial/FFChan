// File loading, batch naming and edit reset for the Pictures page.
//
// Every function takes the page object as its first argument; `with (page)` keeps
// the moved bodies identical to the original inline methods (see PicturesViewMath.js).

function formatFileSize(page, bytes) {
    with (page) {
        const b = Number(bytes || 0)
        if (b <= 0) return ""
        if (b < 1024) return b + " B"
        if (b < 1024 * 1024) return (b / 1024.0).toFixed(1) + " KB"
        return (b / (1024.0 * 1024.0)).toFixed(2) + " MB"
    }
}

function previewBatchItem(page, idx) {
    with (page) {
        if (idx < 0 || idx >= batchFiles.length) return
        const path = batchFiles[idx]
        if (imageServiceRef.loadImage(path)) {
            batchActiveIndex = idx
            inputPath = path
            imageMeta = imageServiceRef.sourceInfo()
            updateOutputSuggestion()
            resetViewToFit()
            deferResetViewToFit()
            schedulePreview(false)
        }
    }
}

function loadInputFile(page, path, preserveParams) {
    with (page) {
        if (!path || path.length === 0) return
        if (imageServiceRef.loadImage(path)) {
            batchFiles = [path]
            batchActiveIndex = 0
            inputPath = path
            userEditedOutputStem = false
            imageMeta = imageServiceRef.sourceInfo()
            lastExportedPath = ""
            if (imageServiceRef.isAnimated && inspectorTab === 2) {
                inspectorTab = 0
            }
            if (!preserveParams) resetEdits(false)
            // Target format & dimensions automatically follow imported image!
            if (!preserveParams) {
                let ext = sysfetchRef.fileExtension(path)
                if (ext === "jpeg" || ext === "jfif") ext = "jpg"
                else if (ext === "heif" || ext === "hif") ext = "heic"
                else if (ext === "livp" || ext === "pvt") ext = (imageMeta.innerFormat || "heic")
                const idx = formatModel.indexOf(ext)
                if (idx >= 0) formatIndex = idx
                syncExportSizeToCrop()
            }
            updateOutputSuggestion()
            resetViewToFit()
            deferResetViewToFit()
            hasUnsavedChanges = false
            schedulePreview(false)
        }
    }
}

function loadInputFiles(page, paths, append) {
    with (page) {
        if (!paths || paths.length === 0) return
        let next = append ? batchFiles.slice() : []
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
            requestLoadInputFile(next[0])
            return
        }
        const enteringBatch = batchFiles.length < 2
        batchFiles = next
        if (!append || batchActiveIndex >= next.length) batchActiveIndex = 0
        lastExportedPath = ""
        if (enteringBatch) {
            cropEnabled = false
            mattingMode = "none"
            useRegionBox = false
            canvasTool = "none"
            batchExifEdits = ({})
            exifRawEdits = ({})
            exifCustomTags = []
            exifMode = "preserve"
            imageServiceRef.clearStrokes()
            if (inspectorTab === 1 || inspectorTab === 2) inspectorTab = 0
        }
        previewBatchItem(batchActiveIndex)
    }
}

function removeBatchItem(page, idx) {
    with (page) {
        if (idx < 0 || idx >= batchFiles.length) return
        let next = batchFiles.slice()
        next.splice(idx, 1)
        if (next.length === 0) {
            clearLoadedFile()
            return
        }
        if (next.length === 1) {
            loadInputFile(next[0])
            return
        }
        batchFiles = next
        if (batchActiveIndex >= next.length) batchActiveIndex = next.length - 1
        previewBatchItem(batchActiveIndex)
    }
}

function reserveUniqueOutputPath(page, candidate, reserved) {
    with (page) {
        const key = candidate.toLowerCase()
        if (!reserved[key]) {
            reserved[key] = true
            return candidate
        }
        const dir = sysfetchRef.dirPath(candidate)
        const base = sysfetchRef.baseName(candidate)
        const ext = sysfetchRef.fileExtension(candidate)
        for (let n = 2; n < 10000; n++) {
            const alt = sysfetchRef.joinPath(dir, base + "_" + n + (ext.length > 0 ? ("." + ext) : ""))
            const altKey = alt.toLowerCase()
            if (!reserved[altKey]) {
                reserved[altKey] = true
                return alt
            }
        }
        return candidate
    }
}

function computeBatchOutputPath(page, srcPath) {
    with (page) {
        const fmt = losslessCopyStream ? sysfetchRef.fileExtension(srcPath).toLowerCase() : currentFormat()
        return sysfetchRef.suggestOutputPath(srcPath, fmt, batchOutputDir)
    }
}

function clearLoadedFile(page) {
    with (page) {
        batchFiles = []
        batchActiveIndex = 0
        inputPath = ""
        imageMeta = ({})
        outputPath = ""
        userEditedOutputStem = false
        lastExportedPath = ""
        hasUnsavedChanges = false
        imageServiceRef.clearImage()
        resetEdits(false)
    }
}

function selectFormat(page, ext) {
    with (page) {
        const idx = formatModel.indexOf(ext.toLowerCase())
        if (idx >= 0) {
            formatIndex = idx
            updateOutputSuggestion()
        }
    }
}

function stripPathExt(page, fullPath) {
    with (page) {
        if (!fullPath || fullPath.length === 0) return ""
        const ext = sysfetchRef.fileExtension(fullPath)
        if (ext.length > 0 && fullPath.toLowerCase().endsWith("." + ext.toLowerCase())) {
            return fullPath.slice(0, fullPath.length - ext.length - 1)
        }
        return fullPath
    }
}

function applyOutputStem(page, stemText) {
    with (page) {
        const ext = (losslessCopyStream && inputPath.length > 0) ? sysfetchRef.fileExtension(inputPath).toLowerCase() : currentFormat()
        let cleaned = stemText || ""
        if (ext.length > 0 && cleaned.toLowerCase().endsWith("." + ext.toLowerCase())) {
            cleaned = cleaned.slice(0, cleaned.length - ext.length - 1)
        }
        userEditedOutputStem = cleaned.length > 0
        outputPath = cleaned.length > 0 ? (cleaned + "." + ext) : ""
    }
}

function updateOutputSuggestion(page) {
    with (page) {
        if (inputPath.length > 0) {
            const fmt = (losslessCopyStream && !batchMode) ? sysfetchRef.fileExtension(inputPath).toLowerCase() : currentFormat()
            if (userEditedOutputStem && outputPath.length > 0) {
                outputPath = stripPathExt(outputPath) + "." + fmt
            } else {
                outputPath = sysfetchRef.suggestOutputPath(inputPath, fmt)
            }
        }
    }
}

function resetEdits(page, doPreview) {
    with (page) {
        preLosslessFormatIndex = -1
        losslessCopyStream = false
        exifOnlyDirty = false
        cropEnabled = false; cropX = 0; cropY = 0; cropW = 1; cropH = 1
        cropAngle = 0; showCropFrame = true
        rotateDeg = 0; flipH = false; flipV = false; cornerRadius = 0
        rotateScale = false; rotateCropOverflow = true; rotateAlgo = "supersample"; cornerFollowRotation = true
        userEditedExportSize = false; userScaleX = 1.0; userScaleY = 1.0
        mattingMode = "none"; useRegionBox = false
        regionX = 0.0; regionY = 0.0; regionW = 1.0; regionH = 1.0
        keyColor = "#ffffff"; mattingTolerance = 22; mattingFeather = 10
        alphaFillMode = "color"; alphaFillColor = "#ffffff"
        filterPreset = "none"; blurRadius = 0; blurAlgo = "gaussian"; sharpen = 0; tintStrength = 0; vignette = 0
        brightness = 0; contrast = 0; saturation = 0; hueShift = 0
        canvasTool = "none"
        brushSizePx = 24
        brushSmartMode = true
        brushSensitivity = 50
        userPickedKeyColorInPpt = false
        activeStrokePoints = []
        strokeDrawing = false
        imageServiceRef.clearStrokes()
        syncExifFromService()
        syncExportSizeToCrop()
        if (doPreview !== false) {
            hasUnsavedChanges = false
            schedulePreview(false)
        }
    }
}
