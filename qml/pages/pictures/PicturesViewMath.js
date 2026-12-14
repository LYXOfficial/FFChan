// Geometry / view math for the Pictures page.
//
// Every function takes the page object as its first argument. The body sits in a
// `with (page)` block so the moved code keeps reading/writing the exact same page
// properties (and the same child widgets exposed as page properties) as the
// original inline methods; only the context singletons are renamed via the
// imageServiceRef/sysfetchRef/taskQueueRef page properties, because imported .js
// modules cannot see QML context properties.

function computeFitScale(page, viewW, viewH) {
    with (page) {
        if (stageImgW <= 0 || stageImgH <= 0 || viewW <= 40 || viewH <= 40)
            return 1.0
        const availW = Math.max(40, viewW - 28)
        const availH = Math.max(40, viewH - 28)
        return Math.min(availW / stageImgW, availH / stageImgH)
    }
}

function currentBrushRadiusNorm(page) {
    with (page) {
        const minDim = Math.max(1, Math.min(singleViewport.dispW, singleViewport.dispH))
        return Math.max(0.0005, Math.min(0.35, (brushSizePx * 0.5) / minDim))
    }
}

function currentBrushDisplayDiameter(page) {
    with (page) {
        const minDim = Math.max(1, Math.min(singleViewport.dispW, singleViewport.dispH))
        return Math.max(3, currentBrushRadiusNorm() * minDim * 2.0)
    }
}

function mapToSourceNorm(page, nx, ny) {
    with (page) {
        if (cropEnabled && !cropFrameEditing) {
            return {
                x: Math.max(0, Math.min(1, cropX + nx * cropW)),
                y: Math.max(0, Math.min(1, cropY + ny * cropH))
            }
        }
        return { x: nx, y: ny }
    }
}

function handleCanvasWheel(page, wheel) {
    with (page) {
        const factor = wheel.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15)
        setZoom(zoomScale * factor)
    }
}

function resetViewToFit(page) {
    with (page) {
        autoFit = true
        panX = 0
        panY = 0
        const vw = singleViewport.width > 40 ? singleViewport.width : (previewFrame.width - 20)
        const vh = singleViewport.height > 40 ? singleViewport.height : (previewFrame.height - 120)
        zoomScale = computeFitScale(vw, vh)
    }
}

function setZoom(page, newScale) {
    with (page) {
        autoFit = false
        zoomScale = Math.max(0.05, Math.min(16.0, newScale))
    }
}

function selectedScaleAlgoId(page) {
    with (page) {
        const opt = scaleAlgoOptions[scaleAlgoBox.currentIndex]
        return opt ? opt.id : "lanczos"
    }
}

function computePreviewSizeInfo(page) {
    with (page) {
        const sw = imageServiceRef.sourceWidth
        const sh = imageServiceRef.sourceHeight
        if (sw <= 0 || sh <= 0)
            return { w: 0, h: 0, resized: false }
        if (losslessCopyStream)
            return { w: sw, h: sh, resized: false }
        if (cropFrameEditing)
            return { w: sw, h: sh, resized: false }
        const bw = Math.max(1, effectiveBaseWidth())
        const bh = Math.max(1, effectiveBaseHeight())
        if (currentFormat() === "ico")
            return { w: bw, h: bh, resized: false }
        if (batchMode) {
            if (batchScaleMode === "percent") {
                const pct = Math.max(1, Math.min(800, batchScalePercent))
                if (pct !== 100) {
                    return {
                        w: Math.max(1, Math.round(bw * pct / 100.0)),
                        h: Math.max(1, Math.round(bh * pct / 100.0)),
                        resized: true
                    }
                }
            } else if (batchScaleMode === "maxLongEdge") {
                const maxEdge = batchMaxLongEdge
                const curLong = Math.max(bw, bh)
                if (maxEdge > 0 && curLong > maxEdge) {
                    const ratio = maxEdge / curLong
                    return {
                        w: Math.max(1, Math.round(bw * ratio)),
                        h: Math.max(1, Math.round(bh * ratio)),
                        resized: true
                    }
                }
            }
            return { w: bw, h: bh, resized: false }
        }
        if (userEditedExportSize && widthField && heightField) {
            let tw = parseInt(widthField.text) || 0
            let th = parseInt(heightField.text) || 0
            if (tw > 0 && th <= 0)
                th = Math.max(1, Math.round(bh * tw / bw))
            else if (th > 0 && tw <= 0)
                tw = Math.max(1, Math.round(bw * th / bh))
            if (tw > 0 && th > 0)
                return { w: tw, h: th, resized: (tw !== bw || th !== bh) }
        }
        return { w: bw, h: bh, resized: false }
    }
}

function addIcoSize(page, sz) {
    with (page) {
        const val = parseInt(sz)
        if (isNaN(val) || val < 16 || val > 256 || icoSizesList.indexOf(val) !== -1) return
        let arr = icoSizesList.slice()
        arr.push(val)
        arr.sort(function(a, b) { return a - b })
        icoSizesList = arr
        hasUnsavedChanges = true
    }
}

function removeIcoSize(page, sz) {
    with (page) {
        let arr = icoSizesList.filter(function(item) { return item !== sz })
        if (arr.length > 0) { icoSizesList = arr; hasUnsavedChanges = true }
    }
}

function applyCropRatio(page, ratio) {
    with (page) {
        if (ratio <= 0) {
            cropX = 0; cropY = 0; cropW = 1; cropH = 1; cropEnabled = false
        } else {
            cropEnabled = true
            const imgRatio = imageServiceRef.sourceHeight > 0 ? (imageServiceRef.sourceWidth / imageServiceRef.sourceHeight) : 1.0
            if (imgRatio > ratio) {
                cropH = 1.0
                cropW = Math.min(1.0, ratio / imgRatio)
                cropX = (1.0 - cropW) / 2.0
                cropY = 0.0
            } else {
                cropW = 1.0
                cropH = Math.min(1.0, imgRatio / ratio)
                cropX = 0.0
                cropY = (1.0 - cropH) / 2.0
            }
        }
        schedulePreview(true)
    }
}

function effectivePostCropWidth(page) {
    with (page) {
        if (imageServiceRef.sourceWidth <= 0) return 0
        return (cropEnabled && !batchMode && !largeImageMode && !losslessCopyStream) ? Math.max(1, Math.round(cropW * imageServiceRef.sourceWidth)) : imageServiceRef.sourceWidth
    }
}

function effectivePostCropHeight(page) {
    with (page) {
        if (imageServiceRef.sourceHeight <= 0) return 0
        return (cropEnabled && !batchMode && !largeImageMode && !losslessCopyStream) ? Math.max(1, Math.round(cropH * imageServiceRef.sourceHeight)) : imageServiceRef.sourceHeight
    }
}

function effectiveWholeRotateDeg(page) {
    with (page) {
        if (losslessCopyStream) return 0
        if (!largeImageMode) return rotateDeg
        const nearestQuarter = Math.round(rotateDeg / 90.0) * 90.0
        if (Math.abs(rotateDeg - nearestQuarter) >= 1e-6) return 0
        const q = (((Math.round(nearestQuarter / 90.0) % 4) + 4) % 4)
        return q === 3 ? -90 : q * 90
    }
}

function stepQuarterRotation(page, delta) {
    with (page) {
        const q = (((Math.round(rotateDeg / 90.0) * 90 + delta) % 360) + 360) % 360
        rotateDeg = (q === 270) ? -90 : q
        schedulePreview(true)
    }
}

function rotatedSizeFor(page, w, h, deg, scaleToFit, cropOverflow) {
    with (page) {
        if (w <= 0 || h <= 0) return { w: 0, h: 0 }
        if (Math.abs(deg) < 1e-6) return { w: w, h: h }
        const nearestQuarter = Math.round(deg / 90.0) * 90.0
        if (Math.abs(deg - nearestQuarter) < 1e-6) {
            const odd = (Math.abs(Math.round(deg / 90.0)) % 2) === 1
            return odd ? { w: h, h: w } : { w: w, h: h }
        }
        if (!scaleToFit && !cropOverflow) {
            const rad = deg * Math.PI / 180.0
            const c = Math.abs(Math.cos(rad))
            const s = Math.abs(Math.sin(rad))
            return {
                w: Math.max(1, Math.ceil(w * c + h * s)),
                h: Math.max(1, Math.ceil(w * s + h * c))
            }
        }
        return { w: w, h: h }
    }
}

function effectiveBaseWidth(page) {
    with (page) {
        return rotatedSizeFor(effectivePostCropWidth(), effectivePostCropHeight(), effectiveWholeRotateDeg(), rotateScale, rotateCropOverflow).w
    }
}

function effectiveBaseHeight(page) {
    with (page) {
        return rotatedSizeFor(effectivePostCropWidth(), effectivePostCropHeight(), effectiveWholeRotateDeg(), rotateScale, rotateCropOverflow).h
    }
}

function syncExportSizeToCrop(page) {
    with (page) {
        if (imageServiceRef.sourceWidth <= 0) return
        const bw = effectiveBaseWidth()
        const bh = effectiveBaseHeight()
        if (userEditedExportSize && bw > 0 && bh > 0) {
            widthField.text = String(Math.max(1, Math.round(bw * userScaleX)))
            heightField.text = String(Math.max(1, Math.round(bh * userScaleY)))
        } else {
            userScaleX = 1.0
            userScaleY = 1.0
            widthField.text = String(bw)
            heightField.text = String(bh)
        }
    }
}
