// File-loading confirmation, lossless-copy mode and preview scheduling actions
// for the Pictures page.
//
// Every function takes the page object as its first argument; `with (page)` keeps
// the moved bodies identical to the original inline methods (see PicturesViewMath.js).
// The ImageService and i18n are reached through the page's imageServiceRef/i18nRef
// properties because imported .js modules cannot see QML context properties.

function canLosslessCopyStreamChanged(page) {
    with (page) {
        if (!canLosslessCopyStream && losslessCopyStream) {
            losslessCopyStream = false
        }
    }
}

function losslessCopyStreamChanged(page) {
    with (page) {
        if (losslessCopyStream) {
            if (preLosslessFormatIndex < 0) {
                preLosslessFormatIndex = formatIndex
            }
            if (inputPath.length > 0) {
                let ext = sysfetchRef.fileExtension(inputPath).toLowerCase()
                if (ext === "jpeg" || ext === "jfif") ext = "jpg"
                else if (ext === "tif") ext = "tiff"
                else if (ext === "heif" || ext === "hif") ext = "heic"
                const idx = formatModel.indexOf(ext)
                if (idx >= 0) formatIndex = idx
                updateOutputSuggestion()
            }
            canvasTool = "none"
            strokeDrawing = false
            activeStrokePoints = []
            if (inspectorTab !== 0 && inspectorTab !== 5) {
                inspectorTab = 0
            }
        } else {
            if (preLosslessFormatIndex >= 0 && preLosslessFormatIndex < formatModel.length) {
                const restoreIdx = preLosslessFormatIndex
                preLosslessFormatIndex = -1
                if (formatIndex !== restoreIdx) {
                    formatIndex = restoreIdx
                }
                updateOutputSuggestion()
            } else {
                preLosslessFormatIndex = -1
            }
        }
        refreshPreviewImmediate()
    }
}

function refreshPreviewImmediate(page, glue) {
    with (page) {
        if (inputPath.length > 0) {
            glue.previewDebounce.stop()
            imageServiceRef.updatePreview(buildOptions())
        }
    }
}

function schedulePreview(page, glue, markDirty) {
    with (page) {
        if (markDirty !== false && inputPath.length > 0) {
            hasUnsavedChanges = true
            exifOnlyDirty = false
        }
        if (inputPath.length > 0) glue.previewDebounce.restart()
    }
}

function requestLoadInputFile(page, path, preserveParams, skipConfirm) {
    with (page) {
        if (!path || path.length === 0) return
        if (inputPath.length > 0 && hasUnsavedChanges && confirmDialog
                && !preserveParams && !skipConfirm) {
            confirmDialog.ask(
                (i18nRef.locale, i18nRef.tr("confirm.discardTitle")),
                (i18nRef.locale, i18nRef.tr("confirm.discardImageBody")),
                (i18nRef.locale, i18nRef.tr("confirm.discardAction")),
                function() { loadInputFile(path, preserveParams === true) }
            )
        } else {
            loadInputFile(path, preserveParams === true)
        }
    }
}

function requestClearLoadedFile(page) {
    with (page) {
        if (inputPath.length === 0) return
        if (confirmDialog) {
            confirmDialog.ask(
                (i18nRef.locale, i18nRef.tr("confirm.clearTitle")),
                (i18nRef.locale, i18nRef.tr("confirm.clearBody")),
                (i18nRef.locale, i18nRef.tr("confirm.clearAction")),
                function() { clearLoadedFile() }
            )
        } else {
            clearLoadedFile()
        }
    }
}

function browseInput(page, append) {
    with (page) {
        const chosen = sysfetchRef.openFiles(
            "Images (*.png *.jpg *.jpeg *.jfif *.webp *.avif *.heic *.heif *.hif *.livp *.bmp *.gif *.tiff *.tif *.tga *.ico *.ppm *.jp2 *.qoi *.hdr *.exr);;All Files (*)",
            (i18nRef.locale, i18nRef.tr("pictures.selectInput"))
        )
        if (!chosen || chosen.length === 0) return
        if (append === true || chosen.length >= 2) {
            loadInputFiles(chosen, append === true)
        } else {
            requestLoadInputFile(chosen[0])
        }
    }
}
