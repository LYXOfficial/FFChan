import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/ScaleAlgoLabels.js" as ScaleAlgoLabels

RowLayout {
    id: picturesPage
    spacing: 0

    property var confirmDialog: null
    signal convertToVideo(string path)

    // 6 clean tabs: 0=Format/Scale/ICO, 1=Crop, 2=Rotate/Corner, 3=Matting, 4=Filters, 5=Color
    property int inspectorTab: 0
    property string inputPath: ""
    property string outputPath: ""
    property bool userEditedOutputStem: false
    property string lastExportedPath: ""
    property var batchFiles: []
    property int batchActiveIndex: 0
    property string batchOutputDir: ""
    readonly property bool batchMode: batchFiles.length >= 2
    property string batchScaleMode: "original" // "original", "percent", "maxLongEdge"
    property int batchScalePercent: 50
    property int batchMaxLongEdge: 1920
    property var imageMeta: ({})
    // Sources above the editable budget (>144 MP) run in conversion-only mode:
    // no crop/rotate/matting/filters/color, export goes through FFmpeg.
    readonly property bool largeImageMode: imageService.largeSource
    property int formatIndex: 0
    property bool compareSideBySide: false
    property bool hasUnsavedChanges: false
    property bool commandCopied: false

    // Viewport Zoom (1.0 = true 1:1 pixel on screen) & Pan
    property bool autoFit: true
    property real zoomScale: 1.0
    property real panX: 0
    property real panY: 0

    // Interactive tools: "none", "eyedropper", "keepBrush", "removeBrush"
    property string canvasTool: "none"
    property int brushSizePx: 24
    property bool brushSmartMode: true
    property int brushSensitivity: 50
    property bool userPickedKeyColorInPpt: false
    property var activeStrokePoints: []
    property bool activeStrokeKeep: true
    property bool strokeDrawing: false
    property color hoverSampleColor: "#ffffff"

    // Independent Crop (separate from Matting!)
    property bool cropEnabled: false
    property real cropX: 0.0
    property real cropY: 0.0
    property real cropW: 1.0
    property real cropH: 1.0
    // "Crop-frame rotation": the crop rectangle itself turns by cropAngle on
    // the upright source image, and the export cuts that tilted region upright.
    property real cropAngle: 0.0
    // In the merged Crop & Rotate tab: show the editable crop frame (source
    // picture) or the final result preview.
    property bool showCropFrame: true
    readonly property bool cropFrameEditing: cropEnabled && !batchMode && inspectorTab === 1 && showCropFrame

    // PPT Region Box for Matting (defaults to the entire image)
    property bool useRegionBox: false
    property real regionX: 0.0
    property real regionY: 0.0
    property real regionW: 1.0
    property real regionH: 1.0
    property bool showPptOverlay: true

    // Transform & Corner
    property real rotateDeg: 0
    property bool flipH: false
    property bool flipV: false
    property int cornerRadius: 0
    // Rotate + scale at once: ON = keep the canvas size and shrink the rotated
    // picture to fit inside. OFF (default) = rotate at 1:1 scale, either
    // cropping overflow to original size (rotateCropOverflow=true) or expanding
    // the canvas (rotateCropOverflow=false).
    property bool rotateScale: false
    property bool rotateCropOverflow: true
    property string rotateAlgo: "supersample"
    // Rounded corners rotate with the picture; off = round the final canvas.
    property bool cornerFollowRotation: true

    // Matting
    property string mattingMode: "none"
    property color keyColor: "#ffffff"
    property int mattingTolerance: 22
    property int mattingFeather: 10

    // Alpha replacement for non-alpha formats (JPG/BMP/PPM)
    property string alphaFillMode: "color" // "color" or "checker"
    property color alphaFillColor: "#ffffff"

    // Filters
    property string filterPreset: "none"
    property int blurRadius: 0
    property string blurAlgo: "gaussian"
    property int sharpen: 0
    property color tintColor: "#f5b1c3"
    property int tintStrength: 0
    property int vignette: 0

    // Color
    property int brightness: 0
    property int contrast: 0
    property int saturation: 0
    property int hueShift: 0

    // Resize, Custom ICO & Per-Format Detailed Encoding Options
    property bool keepAspect: true
    property bool userEditedExportSize: false
    property real userScaleX: 1.0
    property real userScaleY: 1.0
    property bool exportAnimated: true
    property var formatModel: imageService.availableFormats()
    readonly property var scaleAlgoOptions: {
        const localeTick = i18n.locale
        void localeTick
        const raw = ffmpeg.scalingAlgorithms()
        let out = []
        for (let i = 0; i < raw.length; i++) {
            const item = raw[i]
            const key = ScaleAlgoLabels.key(item.id)
            out.push({ id: item.id, label: key.length > 0 ? i18n.tr(key) : item.label })
        }
        return out
    }
    property var icoSizesList: [16, 32, 48, 64, 128, 256]

    // GIF color palette & dithering options
    property string gifStatsMode: "diff" // "full", "diff", "single"
    property int gifMaxColors: 256
    property string gifDither: "bayer" // "bayer", "floyd_steinberg", "sierra2_4a", "heckbert", "none"
    property int gifBayerScale: 3
    property bool gifReserveTransparent: true
    property int gifLoop: 0

    // PNG / WebP / JPG / AVIF / TIFF / TGA / JP2 / EXR options
    property int pngCompression: 6
    property string pngColorMode: "auto" // "auto", "rgb24", "indexed8"
    property bool webpLossless: false
    property int webpMethod: 4
    property string jpgSubsampling: "420" // "420", "422", "444"
    property bool jpgProgressive: false
    // Privacy: strip EXIF/GPS/XMP and other container metadata on export.
    property bool stripMetadata: false
    property int avifSpeed: 6
    property int avifBitDepth: 8
    property string tiffCompression: "deflate"
    property bool tgaRle: true
    property bool jp2Lossless: false
    property string exrCompression: "zip1"

    readonly property var gifStatsOptions: [
        { id: "full", label: (i18n.locale, i18n.tr("pictures.gifStats.full")) },
        { id: "diff", label: (i18n.locale, i18n.tr("pictures.gifStats.diff")) },
        { id: "single", label: (i18n.locale, i18n.tr("pictures.gifStats.single")) }
    ]
    readonly property var gifDitherOptions: [
        { id: "bayer", label: (i18n.locale, i18n.tr("pictures.gifDither.bayer")) },
        { id: "floyd_steinberg", label: (i18n.locale, i18n.tr("pictures.gifDither.fs")) },
        { id: "sierra2_4a", label: (i18n.locale, i18n.tr("pictures.gifDither.sierra")) },
        { id: "heckbert", label: "Heckbert" },
        { id: "none", label: (i18n.locale, i18n.tr("pictures.gifDither.none")) }
    ]
    readonly property var pngColorOptions: [
        { id: "auto", label: (i18n.locale, i18n.tr("pictures.pngColor.auto")) },
        { id: "rgb24", label: (i18n.locale, i18n.tr("pictures.pngColor.rgb24")) },
        { id: "indexed8", label: (i18n.locale, i18n.tr("pictures.pngColor.indexed8")) }
    ]
    readonly property var jpgSubOptions: [
        { id: "420", label: (i18n.locale, i18n.tr("pictures.jpgSub.420")) },
        { id: "422", label: (i18n.locale, i18n.tr("pictures.jpgSub.422")) },
        { id: "444", label: (i18n.locale, i18n.tr("pictures.jpgSub.444")) }
    ]
    readonly property var tiffCompOptions: [
        { id: "deflate", label: (i18n.locale, i18n.tr("pictures.tiff.deflate")) },
        { id: "lzw", label: (i18n.locale, i18n.tr("pictures.tiff.lzw")) },
        { id: "packbits", label: "PackBits" },
        { id: "raw", label: (i18n.locale, i18n.tr("pictures.tiff.raw")) }
    ]
    readonly property var exrCompOptions: [
        { id: "zip1", label: (i18n.locale, i18n.tr("pictures.exr.zip1")) },
        { id: "piz", label: (i18n.locale, i18n.tr("pictures.exr.piz")) },
        { id: "rle", label: "RLE" },
        { id: "none", label: (i18n.locale, i18n.tr("pictures.exr.none")) }
    ]

    // ColorPicker target tag: "tint", "keyColor", "alphaFill"
    property string colorPickerTarget: ""

    readonly property var presetFilterList: [
        { id: "none", label: (i18n.locale, i18n.tr("pictures.filterPreset.none")) },
        { id: "grayscale", label: (i18n.locale, i18n.tr("pictures.filterPreset.grayscale")) },
        { id: "sepia", label: (i18n.locale, i18n.tr("pictures.filterPreset.sepia")) },
        { id: "invert", label: (i18n.locale, i18n.tr("pictures.filterPreset.invert")) },
        { id: "cool", label: (i18n.locale, i18n.tr("pictures.filterPreset.cool")) },
        { id: "warm", label: (i18n.locale, i18n.tr("pictures.filterPreset.warm")) },
        { id: "vintage", label: (i18n.locale, i18n.tr("pictures.filterPreset.vintage")) },
        { id: "cyber", label: (i18n.locale, i18n.tr("pictures.filterPreset.cyber")) }
    ]

    function currentFormat() {
        return formatModel[formatIndex] || "png"
    }

    function supportsAnimatedFormat() {
        const f = currentFormat()
        return f === "gif" || f === "webp"
    }

    function isNonAlphaFormat() {
        const f = currentFormat()
        return f === "jpg" || f === "jpeg" || f === "bmp" || f === "ppm"
               || (f === "gif" && !gifReserveTransparent)
               || (f === "png" && pngColorMode === "rgb24")
    }

    // The alpha background replacement only matters when the exported picture can
    // actually contain transparency. An opaque photo going to JPG/BMP hides the
    // whole section; matting, rounded corners or a free rotation can introduce
    // transparency later, so the section comes back as soon as it is needed.
    readonly property bool outputMayHaveTransparency:
        imageService.sourceHasAlphaPixels
        || mattingMode !== "none"
        || cornerRadius > 0
        || ((rotateDeg % 90) !== 0)
        || (cropEnabled && !batchMode && (cropAngle % 360) !== 0)

    readonly property int stageImgW: (cropFrameEditing || imageService.sourceWidth <= 0)
                                     ? imageService.sourceWidth
                                     : effectiveBaseWidth()
    readonly property int stageImgH: (cropFrameEditing || imageService.sourceHeight <= 0)
                                     ? imageService.sourceHeight
                                     : effectiveBaseHeight()

    onStageImgWChanged: if (autoFit && singleViewport.width > 40 && singleViewport.height > 40) zoomScale = computeFitScale(singleViewport.width, singleViewport.height)
    onStageImgHChanged: if (autoFit && singleViewport.width > 40 && singleViewport.height > 40) zoomScale = computeFitScale(singleViewport.width, singleViewport.height)

    function computeFitScale(viewW, viewH) {
        if (stageImgW <= 0 || stageImgH <= 0 || viewW <= 40 || viewH <= 40)
            return 1.0
        const availW = Math.max(40, viewW - 28)
        const availH = Math.max(40, viewH - 28)
        return Math.min(availW / stageImgW, availH / stageImgH)
    }

    function currentBrushRadiusNorm() {
        const minDim = Math.max(1, Math.min(singleViewport.dispW, singleViewport.dispH))
        return Math.max(0.0005, Math.min(0.35, (picturesPage.brushSizePx * 0.5) / minDim))
    }

    function currentBrushDisplayDiameter() {
        const minDim = Math.max(1, Math.min(singleViewport.dispW, singleViewport.dispH))
        return Math.max(3, currentBrushRadiusNorm() * minDim * 2.0)
    }

    function mapToSourceNorm(nx, ny) {
        if (cropEnabled && !cropFrameEditing) {
            return {
                x: Math.max(0, Math.min(1, cropX + nx * cropW)),
                y: Math.max(0, Math.min(1, cropY + ny * cropH))
            }
        }
        return { x: nx, y: ny }
    }

    function handleCanvasWheel(wheel) {
        const factor = wheel.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15)
        setZoom(zoomScale * factor)
    }

    Shortcut {
        // StandardKey.Undo carries several key bindings; `sequences` binds all of
        // them without the "only binding to one of multiple key bindings" warning.
        sequences: [ StandardKey.Undo ]
        enabled: picturesPage.visible && picturesPage.inspectorTab === 2
                 && picturesPage.inputPath.length > 0 && !picturesPage.batchMode
                 && imageService.strokeCount > 0
        onActivated: {
            imageService.undoStroke()
            picturesPage.schedulePreview(true)
        }
    }

    Shortcut {
        sequence: "["
        enabled: picturesPage.visible && picturesPage.inspectorTab === 2
                 && picturesPage.inputPath.length > 0 && !picturesPage.batchMode
        onActivated: picturesPage.brushSizePx = Math.max(4, picturesPage.brushSizePx - 4)
    }

    Shortcut {
        sequence: "]"
        enabled: picturesPage.visible && picturesPage.inspectorTab === 2
                 && picturesPage.inputPath.length > 0 && !picturesPage.batchMode
        onActivated: picturesPage.brushSizePx = Math.min(120, picturesPage.brushSizePx + 4)
    }

    Shortcut {
        sequence: "Escape"
        enabled: picturesPage.visible && picturesPage.canvasTool !== "none"
        onActivated: picturesPage.canvasTool = "none"
    }

    function resetViewToFit() {
        autoFit = true
        panX = 0
        panY = 0
        const vw = singleViewport.width > 40 ? singleViewport.width : (previewFrame.width - 20)
        const vh = singleViewport.height > 40 ? singleViewport.height : (previewFrame.height - 120)
        zoomScale = computeFitScale(vw, vh)
    }

    function setZoom(newScale) {
        autoFit = false
        zoomScale = Math.max(0.05, Math.min(16.0, newScale))
    }

    Connections {
        target: taskQueue
        function onTaskCompleted(id, success, outPath, msg) {
            if (success && outPath.length > 0 && outPath === picturesPage.outputPath) {
                picturesPage.lastExportedPath = outPath
                picturesPage.hasUnsavedChanges = false
            }
        }
    }

    Timer {
        id: commandCopyTimer
        interval: 1500
        onTriggered: picturesPage.commandCopied = false
    }

    Timer {
        id: previewDebounce
        interval: 24
        repeat: false
        onTriggered: {
            if (picturesPage.inputPath.length > 0) {
                imageService.updatePreview(picturesPage.buildOptions())
            }
        }
    }

    function refreshPreviewImmediate() {
        if (inputPath.length > 0) {
            previewDebounce.stop()
            imageService.updatePreview(buildOptions())
        }
    }

    function schedulePreview(markDirty) {
        if (markDirty !== false && inputPath.length > 0) hasUnsavedChanges = true
        if (inputPath.length > 0) previewDebounce.restart()
    }

    function selectedScaleAlgoId() {
        const opt = scaleAlgoOptions[scaleAlgoBox.currentIndex]
        return opt ? opt.id : "lanczos"
    }

    function addIcoSize(sz) {
        const val = parseInt(sz)
        if (isNaN(val) || val < 16 || val > 256 || icoSizesList.indexOf(val) !== -1) return
        let arr = icoSizesList.slice()
        arr.push(val)
        arr.sort(function(a, b) { return a - b })
        icoSizesList = arr
        hasUnsavedChanges = true
    }

    function removeIcoSize(sz) {
        let arr = icoSizesList.filter(function(item) { return item !== sz })
        if (arr.length > 0) { icoSizesList = arr; hasUnsavedChanges = true }
    }

    function applyCropRatio(ratio) {
        if (ratio <= 0) {
            cropX = 0; cropY = 0; cropW = 1; cropH = 1; cropEnabled = false
        } else {
            cropEnabled = true
            const imgRatio = imageService.sourceHeight > 0 ? (imageService.sourceWidth / imageService.sourceHeight) : 1.0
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

    function effectivePostCropWidth() {
        if (imageService.sourceWidth <= 0) return 0
        return (cropEnabled && !batchMode && !largeImageMode) ? Math.max(1, Math.round(cropW * imageService.sourceWidth)) : imageService.sourceWidth
    }

    function effectivePostCropHeight() {
        if (imageService.sourceHeight <= 0) return 0
        return (cropEnabled && !batchMode && !largeImageMode) ? Math.max(1, Math.round(cropH * imageService.sourceHeight)) : imageService.sourceHeight
    }

    function effectiveWholeRotateDeg() {
        if (!largeImageMode) return rotateDeg
        const nearestQuarter = Math.round(rotateDeg / 90.0) * 90.0
        if (Math.abs(rotateDeg - nearestQuarter) >= 1e-6) return 0
        const q = (((Math.round(nearestQuarter / 90.0) % 4) + 4) % 4)
        return q === 3 ? -90 : q * 90
    }

    function stepQuarterRotation(delta) {
        const q = (((Math.round(rotateDeg / 90.0) * 90 + delta) % 360) + 360) % 360
        rotateDeg = (q === 270) ? -90 : q
        schedulePreview(true)
    }

    function rotatedSizeFor(w, h, deg, scaleToFit, cropOverflow) {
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

    function effectiveBaseWidth() {
        return rotatedSizeFor(effectivePostCropWidth(), effectivePostCropHeight(), effectiveWholeRotateDeg(), rotateScale, rotateCropOverflow).w
    }

    function effectiveBaseHeight() {
        return rotatedSizeFor(effectivePostCropWidth(), effectivePostCropHeight(), effectiveWholeRotateDeg(), rotateScale, rotateCropOverflow).h
    }

    function syncExportSizeToCrop() {
        if (imageService.sourceWidth <= 0) return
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

    onCropEnabledChanged: {
        syncExportSizeToCrop()
        refreshPreviewImmediate()
    }
    onCropWChanged: if (cropEnabled) syncExportSizeToCrop()
    onCropHChanged: if (cropEnabled) syncExportSizeToCrop()
    onCropFrameEditingChanged: refreshPreviewImmediate()
    onCropAngleChanged: if (!cropFrameEditing && inputPath.length > 0) schedulePreview(false)
    onCompareSideBySideChanged: if (cropEnabled && inspectorTab === 1 && showCropFrame) refreshPreviewImmediate()
    onRotateDegChanged: syncExportSizeToCrop()
    onRotateScaleChanged: syncExportSizeToCrop()
    onRotateCropOverflowChanged: syncExportSizeToCrop()

    readonly property var batchDisplayItems: {
        let items = []
        for (let i = 0; i < batchFiles.length; i++) {
            const p = batchFiles[i]
            const ext = sysfetch.fileExtension(p)
            items.push({
                path: p,
                name: sysfetch.fileName(p),
                tag: (ext === "gif") ? (i18n.locale, i18n.tr("batch.tagAnim")) : "",
                skipped: false,
                skipReason: ""
            })
        }
        return items
    }

    function buildOptions() {
        const opts = {
            inputPath: inputPath,
            outputPath: outputPath,
            format: currentFormat(),
            quality: Math.round(qualitySlider.value),
            scaleMode: batchMode ? (batchScaleMode === "original" ? "exact" : batchScaleMode) : "exact",
            scalePercent: batchScalePercent,
            maxLongEdge: batchMaxLongEdge,
            // Only resize on export if user explicitly edited output size; otherwise export exact cropped dimensions!
            width: (!batchMode && userEditedExportSize) ? (parseInt(widthField.text) || 0) : 0,
            height: (!batchMode && userEditedExportSize) ? (parseInt(heightField.text) || 0) : 0,
            scaleAlgo: selectedScaleAlgoId(),
            cropEnabled: batchMode ? false : cropEnabled,
            cropX: cropX,
            cropY: cropY,
            cropW: cropW,
            cropH: cropH,
            cropAngle: cropAngle,
            editingCropOverlay: !batchMode && !compareSideBySide && cropEnabled && inspectorTab === 1 && showCropFrame,
            rotateDeg: rotateDeg,
            flipH: flipH,
            flipV: flipV,
            cornerRadius: cornerRadius,
            rotateScale: rotateScale,
            rotateCropOverflow: rotateCropOverflow,
            rotateAlgo: rotateAlgo,
            cornerFollowRotation: cornerFollowRotation,
            mattingMode: batchMode ? "none" : mattingMode,
            useRegionBox: batchMode ? false : useRegionBox,
            ignoreStrokes: batchMode,
            regionX: regionX,
            regionY: regionY,
            regionW: regionW,
            regionH: regionH,
            showPptOverlay: !batchMode && showPptOverlay && inspectorTab === 2,
            autoBorderColor: !userPickedKeyColorInPpt,
            keyColor: keyColor.toString(),
            mattingTolerance: mattingTolerance,
            mattingFeather: mattingFeather,
            alphaFillMode: alphaFillMode,
            alphaFillColor: alphaFillColor.toString(),
            // The FFmpeg conversion path needs to know whether it must flatten
            // transparency onto the chosen background before encoding.
            flattenAlpha: isNonAlphaFormat() && outputMayHaveTransparency,
            filterPreset: filterPreset,
            blurRadius: blurRadius,
            blurAlgo: blurAlgo,
            sharpen: sharpen,
            tintColor: tintColor.toString(),
            tintStrength: tintStrength,
            vignette: vignette,
            brightness: brightness,
            contrast: contrast,
            saturation: saturation,
            hueShift: hueShift,
            icoSizes: icoSizesList,
            exportAnimated: imageService.isAnimated && supportsAnimatedFormat() && exportAnimated,
            selectedFrame: imageService.currentFrame,
            gifStatsMode: gifStatsMode,
            gifMaxColors: gifMaxColors,
            gifDither: gifDither,
            gifBayerScale: gifBayerScale,
            gifReserveTransparent: gifReserveTransparent,
            gifLoop: gifLoop,
            pngCompression: pngCompression,
            pngColorMode: pngColorMode,
            webpLossless: webpLossless,
            webpMethod: webpMethod,
            jpgSubsampling: jpgSubsampling,
            jpgProgressive: jpgProgressive,
            stripMetadata: stripMetadata,
            avifSpeed: avifSpeed,
            avifBitDepth: avifBitDepth,
            tiffCompression: tiffCompression,
            tgaRle: tgaRle,
            jp2Lossless: jp2Lossless,
            exrCompression: exrCompression
        }
        if (imageService.largeSource) {
            // Large sources only support ±90°/180° quarter-turns and H/V flips;
            // all other edit parameters stay off so preview and FFmpeg agree.
            opts.cropEnabled = false
            opts.cropAngle = 0
            opts.editingCropOverlay = false
            opts.rotateDeg = effectiveWholeRotateDeg()
            // Keep opts.flipH and opts.flipV!
            opts.cornerRadius = 0
            opts.rotateScale = false
            opts.rotateCropOverflow = true
            opts.rotateAlgo = "supersample"
            opts.mattingMode = "none"
            opts.useRegionBox = false
            opts.ignoreStrokes = true
            opts.showPptOverlay = false
            opts.alphaFillMode = "color"
            opts.filterPreset = "none"
            opts.blurRadius = 0
            opts.blurAlgo = "gaussian"
            opts.sharpen = 0
            opts.tintStrength = 0
            opts.vignette = 0
            opts.brightness = 0
            opts.contrast = 0
            opts.saturation = 0
            opts.hueShift = 0
            opts.exportAnimated = false
        }
        return opts
    }

    function exportCommand() {
        if (batchMode || inputPath.length === 0 || outputPath.length === 0) return ""
        return imageService.previewExportCommand(buildOptions())
    }

    function buildBatchOptions(srcPath, dstPath) {
        let opts = buildOptions()
        opts.inputPath = srcPath
        opts.outputPath = dstPath
        opts.exportAnimated = supportsAnimatedFormat() && exportAnimated
        opts.selectedFrame = 0
        opts.ignoreStrokes = true
        return opts
    }

    // Large sources (>144 MP) export through FFmpeg so the queue gets real
    // process stats/cancel and the full bitmap never enters this process.
    function enqueueImageExport(title, srcPath, dstPath, opts) {
        const large = imageService.isLargeImage(srcPath)
                      || (srcPath === inputPath && imageService.largeSource)
        if (large) {
            const args = imageService.largeExportArguments(opts)
            if (args.length > 0) {
                taskQueue.enqueueImageFfmpegTask(title, srcPath, dstPath, args)
                return
            }
        }
        taskQueue.enqueueImageTask(title, srcPath, dstPath, opts)
    }

    function requestLoadInputFile(path, preserveParams, skipConfirm) {
        if (!path || path.length === 0) return
        if (inputPath.length > 0 && hasUnsavedChanges && confirmDialog
                && !preserveParams && !skipConfirm) {
            confirmDialog.ask(
                (i18n.locale, i18n.tr("confirm.discardTitle")),
                (i18n.locale, i18n.tr("confirm.discardImageBody")),
                (i18n.locale, i18n.tr("confirm.discardAction")),
                function() { loadInputFile(path, preserveParams === true) }
            )
        } else {
            loadInputFile(path, preserveParams === true)
        }
    }

    function formatFileSize(bytes) {
        const b = Number(bytes || 0)
        if (b <= 0) return ""
        if (b < 1024) return b + " B"
        if (b < 1024 * 1024) return (b / 1024.0).toFixed(1) + " KB"
        return (b / (1024.0 * 1024.0)).toFixed(2) + " MB"
    }

    function previewBatchItem(idx) {
        if (idx < 0 || idx >= batchFiles.length) return
        const path = batchFiles[idx]
        if (imageService.loadImage(path)) {
            batchActiveIndex = idx
            inputPath = path
            imageMeta = imageService.sourceInfo()
            updateOutputSuggestion()
            resetViewToFit()
            Qt.callLater(resetViewToFit)
            schedulePreview(false)
        }
    }

    function loadInputFile(path, preserveParams) {
        if (!path || path.length === 0) return
        if (imageService.loadImage(path)) {
            batchFiles = [path]
            batchActiveIndex = 0
            inputPath = path
            userEditedOutputStem = false
            imageMeta = imageService.sourceInfo()
            lastExportedPath = ""
            if (imageService.isAnimated && inspectorTab === 2) {
                inspectorTab = 0
            }
            if (!preserveParams) resetEdits(false)
            // Target format & dimensions automatically follow imported image!
            if (!preserveParams) {
                let ext = sysfetch.fileExtension(path)
                if (ext === "jpeg") ext = "jpg"
                const idx = formatModel.indexOf(ext)
                if (idx >= 0) formatIndex = idx
                syncExportSizeToCrop()
            }
            updateOutputSuggestion()
            resetViewToFit()
            Qt.callLater(resetViewToFit)
            hasUnsavedChanges = false
            schedulePreview(false)
        }
    }

    function loadInputFiles(paths, append) {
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
            imageService.clearStrokes()
            if (inspectorTab === 1 || inspectorTab === 2) inspectorTab = 0
        }
        previewBatchItem(batchActiveIndex)
    }

    function removeBatchItem(idx) {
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

    function reserveUniqueOutputPath(candidate, reserved) {
        const key = candidate.toLowerCase()
        if (!reserved[key]) {
            reserved[key] = true
            return candidate
        }
        const dir = sysfetch.dirPath(candidate)
        const base = sysfetch.baseName(candidate)
        const ext = sysfetch.fileExtension(candidate)
        for (let n = 2; n < 10000; n++) {
            const alt = sysfetch.joinPath(dir, base + "_" + n + (ext.length > 0 ? ("." + ext) : ""))
            const altKey = alt.toLowerCase()
            if (!reserved[altKey]) {
                reserved[altKey] = true
                return alt
            }
        }
        return candidate
    }

    function computeBatchOutputPath(srcPath) {
        return sysfetch.suggestOutputPath(srcPath, currentFormat(), batchOutputDir)
    }

    function requestClearLoadedFile() {
        if (inputPath.length === 0) return
        if (confirmDialog) {
            confirmDialog.ask(
                (i18n.locale, i18n.tr("confirm.clearTitle")),
                (i18n.locale, i18n.tr("confirm.clearBody")),
                (i18n.locale, i18n.tr("confirm.clearAction")),
                function() { picturesPage.clearLoadedFile() }
            )
        } else {
            clearLoadedFile()
        }
    }

    function clearLoadedFile() {
        batchFiles = []
        batchActiveIndex = 0
        inputPath = ""
        imageMeta = ({})
        outputPath = ""
        userEditedOutputStem = false
        lastExportedPath = ""
        hasUnsavedChanges = false
        imageService.clearImage()
        resetEdits(false)
    }

    function selectFormat(ext) {
        const idx = formatModel.indexOf(ext.toLowerCase())
        if (idx >= 0) {
            formatIndex = idx
            updateOutputSuggestion()
        }
    }

    function stripPathExt(fullPath) {
        if (!fullPath || fullPath.length === 0) return ""
        const ext = sysfetch.fileExtension(fullPath)
        if (ext.length > 0 && fullPath.toLowerCase().endsWith("." + ext.toLowerCase())) {
            return fullPath.slice(0, fullPath.length - ext.length - 1)
        }
        return fullPath
    }

    function applyOutputStem(stemText) {
        const ext = currentFormat()
        let cleaned = stemText || ""
        if (ext.length > 0 && cleaned.toLowerCase().endsWith("." + ext.toLowerCase())) {
            cleaned = cleaned.slice(0, cleaned.length - ext.length - 1)
        }
        userEditedOutputStem = cleaned.length > 0
        outputPath = cleaned.length > 0 ? (cleaned + "." + ext) : ""
    }

    function updateOutputSuggestion() {
        if (inputPath.length > 0) {
            const fmt = currentFormat()
            if (userEditedOutputStem && outputPath.length > 0) {
                outputPath = stripPathExt(outputPath) + "." + fmt
            } else {
                outputPath = sysfetch.suggestOutputPath(inputPath, fmt)
            }
        }
    }

    function resetEdits(doPreview) {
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
        imageService.clearStrokes()
        syncExportSizeToCrop()
        if (doPreview !== false) {
            hasUnsavedChanges = false
            schedulePreview(false)
        }
    }

    function browseInput(append) {
        const chosen = sysfetch.openFiles(
            "Images (*.png *.jpg *.jpeg *.webp *.avif *.bmp *.gif *.tiff *.tif *.tga *.ico *.ppm *.jp2 *.qoi *.hdr *.exr *.heic);;All Files (*)",
            (i18n.locale, i18n.tr("pictures.selectInput"))
        )
        if (!chosen || chosen.length === 0) return
        if (append === true || chosen.length >= 2) {
            loadInputFiles(chosen, append === true)
        } else {
            requestLoadInputFile(chosen[0])
        }
    }

    onInspectorTabChanged: {
        if (largeImageMode && inspectorTab !== 0) {
            inspectorTab = 0
            return
        }
        if (inspectorTab !== 2 && (canvasTool === "keepBrush" || canvasTool === "removeBrush" || canvasTool === "eyedropper")) {
            canvasTool = "none"
        }
        refreshPreviewImmediate()
    }

    onLargeImageModeChanged: {
        if (!largeImageMode) return
        // A previous image may have left edits armed; drop them and return to
        // the only tab that still works for conversion-only sources.
        resetEdits(false)
        inspectorTab = 0
        canvasTool = "none"
        strokeDrawing = false
        activeStrokePoints = []
    }

    onMattingModeChanged: {
        // Turning matting off also puts the brush/eyedropper away: otherwise the
        // WYSIWYG brush ring stays on the canvas (and keeps accepting clicks) until
        // the user happens to switch tabs.
        if (mattingMode === "none") {
            if (canvasTool === "keepBrush" || canvasTool === "removeBrush" || canvasTool === "eyedropper")
                canvasTool = "none"
            strokeDrawing = false
            activeStrokePoints = []
        }
    }

    // Shared Custom Color Picker Popup
    ColorPickerPopup {
        id: imgColorPicker
        onColorAccepted: (chosen) => {
            if (picturesPage.colorPickerTarget === "tint") {
                picturesPage.tintColor = chosen
                if (picturesPage.tintStrength === 0) picturesPage.tintStrength = 30
            } else if (picturesPage.colorPickerTarget === "keyColor") {
                picturesPage.keyColor = chosen
                if (picturesPage.mattingMode === "none") picturesPage.mattingMode = "flood"
                else if (picturesPage.mattingMode === "ppt") picturesPage.userPickedKeyColorInPpt = true
            } else if (picturesPage.colorPickerTarget === "alphaFill") {
                picturesPage.alphaFillColor = chosen
                picturesPage.alphaFillMode = "color"
            }
            picturesPage.schedulePreview(true)
        }
    }

    // ================= LEFT: INTERACTIVE ZOOM/PAN CANVAS =================
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true

        Rectangle {
            id: previewFrame
            anchors.fill: parent
            anchors.margins: 18
            radius: 16
            color: theme.subtleColor
            border.width: 1
            border.color: theme.borderColor
            clip: true

            // Empty drop prompt
            ColumnLayout {
                visible: picturesPage.inputPath.length === 0
                anchors.centerIn: parent
                spacing: 12

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 56; Layout.preferredHeight: 56; radius: 28
                    color: theme.accentSoftColor
                    FaIcon { anchors.centerIn: parent; name: "image"; size: 22; color: theme.accentTextColor }
                }
                Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("pictures.dropTitle")); color: theme.textColor; font.pixelSize: 15; font.weight: Font.DemiBold }
                Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("pictures.dropSubtitle")); color: theme.mutedTextColor; font.pixelSize: 12 }
                PillButton { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 4; iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.browse")); onClicked: picturesPage.browseInput() }
                Label {
                    visible: !imageService.lastSuccess && imageService.lastMessage.length > 0
                    Layout.alignment: Qt.AlignHCenter
                    text: imageService.lastMessage
                    color: "#E54D42"
                    font.pixelSize: 12
                }
            }

            // -------- SINGLE INTERACTIVE VIEWPORT (Zoom + Pan + Seamless Checker Behind Image Only!) --------
            Item {
                id: singleViewport
                visible: picturesPage.inputPath.length > 0 && !picturesPage.compareSideBySide
                anchors.fill: parent
                anchors.topMargin: 52
                anchors.bottomMargin: picturesPage.batchMode ? (picturesBatchStrip.height + 20) : 56
                clip: true

                onWidthChanged: if (picturesPage.autoFit && width > 40 && height > 40) picturesPage.zoomScale = picturesPage.computeFitScale(width, height)
                onHeightChanged: if (picturesPage.autoFit && width > 40 && height > 40) picturesPage.zoomScale = picturesPage.computeFitScale(width, height)

                readonly property real dispW: Math.max(1, picturesPage.stageImgW * picturesPage.zoomScale)
                readonly property real dispH: Math.max(1, picturesPage.stageImgH * picturesPage.zoomScale)

                // Seamless checkerboard behind the visible image area. It is drawn
                // on the viewport (clipped to the image rect) instead of on imgStage,
                // so the canvas backing surface stays bounded by the window even at
                // 16x zoom instead of growing with the image dimensions.
                Canvas {
                    id: seamlessChecker
                    anchors.fill: parent
                    // Palette comes from Settings (one pair of colours for light and dark).
                    readonly property color baseColor: theme.dark ? settings.checkerDarkBase : settings.checkerLightBase
                    readonly property color altColor: theme.dark ? settings.checkerDarkAlt : settings.checkerLightAlt
                    property real imgX: imgStage.x
                    property real imgY: imgStage.y
                    property real imgW: imgStage.width
                    property real imgH: imgStage.height
                    onBaseColorChanged: requestPaint()
                    onAltColorChanged: requestPaint()
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onImgXChanged: requestPaint()
                    onImgYChanged: requestPaint()
                    onImgWChanged: requestPaint()
                    onImgHChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d")
                        const step = 12
                        const c1 = baseColor.toString()
                        const c2 = altColor.toString()
                        const x0 = Math.max(0, Math.floor(imgX))
                        const y0 = Math.max(0, Math.floor(imgY))
                        const x1 = Math.min(width, Math.ceil(imgX + imgW))
                        const y1 = Math.min(height, Math.ceil(imgY + imgH))
                        ctx.clearRect(0, 0, width, height)
                        if (x1 <= x0 || y1 <= y0) return
                        ctx.save()
                        ctx.beginPath()
                        ctx.rect(x0, y0, x1 - x0, y1 - y0)
                        ctx.clip()
                        // Fill solid base first -> zero subpixel hairline seams at any HiDPI scale!
                        ctx.fillStyle = c1
                        ctx.fillRect(x0, y0, x1 - x0, y1 - y0)
                        ctx.fillStyle = c2
                        // Anchor the grid phase to the VIEWPORT origin, never to imgX/imgY:
                        // panning then only moves the visible window, so the squares stay
                        // perfectly still instead of wobbling along with the drag.
                        const startX = Math.floor(x0 / step) * step - step
                        const startY = Math.floor(y0 / step) * step - step
                        for (let y = startY; y < y1 + step; y += step) {
                            const rowOdd = Math.floor(y / step) % 2
                            for (let x = startX + (rowOdd ? step : 0); x < x1 + step; x += step * 2) {
                                ctx.fillRect(x, y, step, step)
                            }
                        }
                        ctx.restore()
                    }
                }

                // Mouse Wheel Zoom + Pan (Left-drag when no tool active; Right/Middle-drag always pans!)
                MouseArea {
                    id: panZoomMouseArea
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                    cursorShape: picturesPage.canvasTool !== "none" ? Qt.CrossCursor
                                 : (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor)

                    property real dragStartX: 0
                    property real dragStartY: 0
                    property real initPanX: 0
                    property real initPanY: 0
                    property bool panning: false

                    onWheel: (wheel) => picturesPage.handleCanvasWheel(wheel)

                    onPressed: (mouse) => {
                        const isPanButton = (mouse.button === Qt.MiddleButton || mouse.button === Qt.RightButton)
                                            || (mouse.button === Qt.LeftButton && picturesPage.canvasTool === "none")
                        if (isPanButton) {
                            panning = true
                            dragStartX = mouse.x
                            dragStartY = mouse.y
                            initPanX = picturesPage.panX
                            initPanY = picturesPage.panY
                        }
                    }

                    onPositionChanged: (mouse) => {
                        if (pressed && panning) {
                            picturesPage.panX = initPanX + (mouse.x - dragStartX)
                            picturesPage.panY = initPanY + (mouse.y - dragStartY)
                        }
                    }

                    onReleased: panning = false
                    onCanceled: panning = false
                }

                // Image Container (centered + panX/panY, exact true-pixel scale!)
                Item {
                    id: imgStage
                    width: singleViewport.dispW
                    height: singleViewport.dispH
                    x: (singleViewport.width - width) / 2 + picturesPage.panX
                    y: (singleViewport.height - height) / 2 + picturesPage.panY

                    Image {
                        id: previewImg
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectFit
                        smooth: picturesPage.zoomScale < 2.5
                        cache: false
                        source: picturesPage.inputPath.length > 0
                                ? ("image://imgpreview/processed?rev=" + imageService.previewRevision)
                                : ""
                    }

                    // Brush & Eyedropper interaction directly on the image coordinates
                    MouseArea {
                        id: toolMouseArea
                        anchors.fill: parent
                        enabled: picturesPage.canvasTool !== "none"
                        acceptedButtons: Qt.LeftButton
                        hoverEnabled: true
                        cursorShape: (picturesPage.canvasTool === "keepBrush" || picturesPage.canvasTool === "removeBrush")
                                     && containsMouse
                                     ? Qt.BlankCursor
                                     : Qt.CrossCursor

                        property real hoverX: 0
                        property real hoverY: 0
                        property bool altHeld: false

                        function updateHoverSample(nx, ny) {
                            if (picturesPage.canvasTool === "eyedropper") {
                                const mapped = picturesPage.mapToSourceNorm(nx, ny)
                                picturesPage.hoverSampleColor = imageService.pickColorAt(mapped.x, mapped.y)
                            }
                        }

                        onWheel: (wheel) => picturesPage.handleCanvasWheel(wheel)

                        onPressed: (mouse) => {
                            const nx = Math.max(0, Math.min(1, mouse.x / width))
                            const ny = Math.max(0, Math.min(1, mouse.y / height))
                            hoverX = mouse.x
                            hoverY = mouse.y
                            altHeld = (mouse.modifiers & Qt.AltModifier) !== 0
                            if (picturesPage.canvasTool === "eyedropper") {
                                const mapped = picturesPage.mapToSourceNorm(nx, ny)
                                picturesPage.keyColor = imageService.pickColorAt(mapped.x, mapped.y)
                                if (picturesPage.mattingMode === "none") picturesPage.mattingMode = "flood"
                                else if (picturesPage.mattingMode === "ppt") picturesPage.userPickedKeyColorInPpt = true
                                picturesPage.canvasTool = "none"
                                picturesPage.schedulePreview(true)
                            } else if (picturesPage.canvasTool === "keepBrush" || picturesPage.canvasTool === "removeBrush") {
                                const effectiveKeep = altHeld ? (picturesPage.canvasTool !== "keepBrush")
                                                              : (picturesPage.canvasTool === "keepBrush")
                                const rNorm = picturesPage.currentBrushRadiusNorm()
                                picturesPage.activeStrokeKeep = effectiveKeep
                                picturesPage.activeStrokePoints = [{ x: nx, y: ny }]
                                picturesPage.strokeDrawing = true
                                imageService.beginStroke(effectiveKeep, nx, ny, rNorm,
                                                         picturesPage.brushSmartMode,
                                                         picturesPage.brushSensitivity / 100.0)
                                liveStrokeCanvas.requestPaint()
                            }
                        }

                        onPositionChanged: (mouse) => {
                            hoverX = mouse.x
                            hoverY = mouse.y
                            altHeld = (mouse.modifiers & Qt.AltModifier) !== 0
                            const nx = Math.max(0, Math.min(1, mouse.x / width))
                            const ny = Math.max(0, Math.min(1, mouse.y / height))
                            updateHoverSample(nx, ny)
                            if (!pressed || !picturesPage.strokeDrawing) return
                            if (picturesPage.canvasTool === "keepBrush" || picturesPage.canvasTool === "removeBrush") {
                                imageService.addStrokePoint(nx, ny)
                                const pts = picturesPage.activeStrokePoints
                                pts.push({ x: nx, y: ny })
                                picturesPage.activeStrokePoints = pts
                                liveStrokeCanvas.requestPaint()
                            }
                        }

                        onReleased: {
                            if (picturesPage.strokeDrawing) {
                                picturesPage.strokeDrawing = false
                                picturesPage.activeStrokePoints = []
                                liveStrokeCanvas.requestPaint()
                                picturesPage.schedulePreview(true)
                            }
                        }

                        onCanceled: {
                            if (picturesPage.strokeDrawing) {
                                picturesPage.strokeDrawing = false
                                picturesPage.activeStrokePoints = []
                                liveStrokeCanvas.requestPaint()
                            }
                        }
                    }

                    // Independent Interactive CROP Overlay (Tab 1) — Rotating Crop Box + Dimmed Mask + Rule-of-Thirds Grid!
                    Item {
                        id: cropOverlay
                        visible: picturesPage.cropFrameEditing
                        anchors.fill: parent

                        readonly property real rx: picturesPage.cropX * width
                        readonly property real ry: picturesPage.cropY * height
                        readonly property real rw: picturesPage.cropW * width
                        readonly property real rh: picturesPage.cropH * height

                        // Clipped dimmed curtains surrounding the rotated crop rectangle
                        Item {
                            anchors.fill: parent
                            clip: true
                            Item {
                                x: cropOverlay.rx
                                y: cropOverlay.ry
                                width: cropOverlay.rw
                                height: cropOverlay.rh
                                rotation: picturesPage.cropAngle
                                readonly property real pad: Math.hypot(imgStage.width, imgStage.height) + 200
                                Rectangle { x: -parent.pad; y: -parent.pad; width: parent.width + parent.pad * 2; height: parent.pad; color: Qt.rgba(0, 0, 0, 0.56) }
                                Rectangle { x: -parent.pad; y: parent.height; width: parent.width + parent.pad * 2; height: parent.pad; color: Qt.rgba(0, 0, 0, 0.56) }
                                Rectangle { x: -parent.pad; y: 0; width: parent.pad; height: parent.height; color: Qt.rgba(0, 0, 0, 0.56) }
                                Rectangle { x: parent.width; y: 0; width: parent.pad; height: parent.height; color: Qt.rgba(0, 0, 0, 0.56) }
                            }
                        }

                        Rectangle {
                            id: cropFrameBox
                            objectName: "cropFrameBox"
                            x: cropOverlay.rx
                            y: cropOverlay.ry
                            width: cropOverlay.rw
                            height: cropOverlay.rh
                            rotation: picturesPage.cropAngle
                            color: "transparent"
                            border.width: 2
                            border.color: theme.color

                            // Subtle rule-of-thirds guides inside active crop window
                            Rectangle { x: parent.width / 3; y: 0; width: 1; height: parent.height; color: Qt.rgba(1, 1, 1, 0.35) }
                            Rectangle { x: parent.width * 2 / 3; y: 0; width: 1; height: parent.height; color: Qt.rgba(1, 1, 1, 0.35) }
                            Rectangle { x: 0; y: parent.height / 3; width: parent.width; height: 1; color: Qt.rgba(1, 1, 1, 0.35) }
                            Rectangle { x: 0; y: parent.height * 2 / 3; width: parent.width; height: 1; color: Qt.rgba(1, 1, 1, 0.35) }
                            // Top-edge orientation tick so 90°/180° turns of the crop box stay clear
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 2
                                width: Math.min(28, parent.width * 0.35)
                                height: 3
                                radius: 1.5
                                color: theme.color
                            }

                            // Drag entire crop box (in imgStage coordinates regardless of cropAngle)
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.SizeAllCursor
                                property real startStageX: 0
                                property real startStageY: 0
                                property real initCropX: 0
                                property real initCropY: 0
                                onPressed: (m) => {
                                    const pt = mapToItem(imgStage, m.x, m.y)
                                    startStageX = pt.x
                                    startStageY = pt.y
                                    initCropX = picturesPage.cropX
                                    initCropY = picturesPage.cropY
                                }
                                onPositionChanged: (m) => {
                                    if (!pressed) return
                                    const pt = mapToItem(imgStage, m.x, m.y)
                                    const dx = (pt.x - startStageX) / Math.max(1, imgStage.width)
                                    const dy = (pt.y - startStageY) / Math.max(1, imgStage.height)
                                    picturesPage.cropX = Math.max(0, Math.min(1.0 - picturesPage.cropW, initCropX + dx))
                                    picturesPage.cropY = Math.max(0, Math.min(1.0 - picturesPage.cropH, initCropY + dy))
                                    picturesPage.hasUnsavedChanges = true
                                }
                            }

                            // 4 corner handles (Hold Ctrl / Shift / Alt to preserve current crop aspect ratio!)
                            Repeater {
                                model: [
                                    { sx: -1, sy: -1, diag: 0 },
                                    { sx:  1, sy: -1, diag: 1 },
                                    { sx: -1, sy:  1, diag: 1 },
                                    { sx:  1, sy:  1, diag: 0 }
                                ]
                                delegate: Rectangle {
                                    width: 14; height: 14; radius: 7
                                    x: (modelData.sx < 0 ? 0 : cropFrameBox.width) - 7
                                    y: (modelData.sy < 0 ? 0 : cropFrameBox.height) - 7
                                    color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: {
                                            const a = Math.abs(picturesPage.cropAngle % 180)
                                            const flip = (a > 45 && a < 135)
                                            return (modelData.diag === 0) !== flip ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                                        }
                                        property real lockRatio: 1.0
                                        property real oppX: 0
                                        property real oppY: 0
                                        property real rad: 0
                                        onPressed: {
                                            const W = Math.max(1, imgStage.width)
                                            const H = Math.max(1, imgStage.height)
                                            const hw = picturesPage.cropW * W * 0.5
                                            const hh = picturesPage.cropH * H * 0.5
                                            const cx = (picturesPage.cropX + picturesPage.cropW * 0.5) * W
                                            const cy = (picturesPage.cropY + picturesPage.cropH * 0.5) * H
                                            rad = picturesPage.cropAngle * Math.PI / 180.0
                                            const c = Math.cos(rad)
                                            const s = Math.sin(rad)
                                            const ox = -modelData.sx * hw
                                            const oy = -modelData.sy * hh
                                            oppX = cx + ox * c - oy * s
                                            oppY = cy + ox * s + oy * c
                                            lockRatio = (hw * 2.0) / Math.max(1.0, hh * 2.0)
                                        }
                                        onPositionChanged: (m) => {
                                            if (!pressed) return
                                            const W = Math.max(1, imgStage.width)
                                            const H = Math.max(1, imgStage.height)
                                            const pt = mapToItem(imgStage, m.x, m.y)
                                            const vx = pt.x - oppX
                                            const vy = pt.y - oppY
                                            const c = Math.cos(rad)
                                            const s = Math.sin(rad)
                                            const ux = vx * c + vy * s
                                            const uy = -vx * s + vy * c
                                            const minW = Math.max(4, 0.05 * W)
                                            const minH = Math.max(4, 0.05 * H)
                                            let nwPx = Math.max(minW, Math.min(W, modelData.sx * ux))
                                            let nhPx = Math.max(minH, Math.min(H, modelData.sy * uy))
                                            const keepProp = (m.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.AltModifier)) !== 0
                                            if (keepProp && lockRatio > 0.01) {
                                                nhPx = Math.max(minH, Math.min(H, nwPx / lockRatio))
                                                nwPx = Math.max(minW, Math.min(W, nhPx * lockRatio))
                                            }
                                            const hx = modelData.sx * nwPx * 0.5
                                            const hy = modelData.sy * nhPx * 0.5
                                            const ncx = oppX + hx * c - hy * s
                                            const ncy = oppY + hx * s + hy * c
                                            const newW = nwPx / W
                                            const newH = nhPx / H
                                            picturesPage.cropW = newW
                                            picturesPage.cropH = newH
                                            picturesPage.cropX = Math.max(0, Math.min(1.0 - newW, ncx / W - newW * 0.5))
                                            picturesPage.cropY = Math.max(0, Math.min(1.0 - newH, ncy / H - newH * 0.5))
                                            picturesPage.hasUnsavedChanges = true
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // PPT-Style Matting Bounding Box Overlay (Tab 3)
                    // "Off" means off: the box and the magenta mask stay out of the
                    // preview until a matting mode is selected (ImageService agrees).
                    Rectangle {
                        objectName: "mattingRegionOverlay"
                        visible: picturesPage.inspectorTab === 2 && picturesPage.useRegionBox
                                 && picturesPage.mattingMode !== "none"
                        x: picturesPage.regionX * parent.width
                        y: picturesPage.regionY * parent.height
                        width: picturesPage.regionW * parent.width
                        height: picturesPage.regionH * parent.height
                        color: "transparent"
                        border.width: 2
                        border.color: theme.accentTextColor

                        Rectangle {
                            width: 14; height: 14; radius: 7; x: -7; y: -7
                            color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.SizeFDiagCursor
                                onPositionChanged: (m) => {
                                    if (!pressed) return
                                    const nx = Math.max(0, Math.min(picturesPage.regionX + picturesPage.regionW - 0.1, picturesPage.regionX + m.x / imgStage.width))
                                    const ny = Math.max(0, Math.min(picturesPage.regionY + picturesPage.regionH - 0.1, picturesPage.regionY + m.y / imgStage.height))
                                    picturesPage.regionW += (picturesPage.regionX - nx)
                                    picturesPage.regionH += (picturesPage.regionY - ny)
                                    picturesPage.regionX = nx; picturesPage.regionY = ny
                                    picturesPage.schedulePreview(true)
                                }
                            }
                        }
                        Rectangle {
                            width: 14; height: 14; radius: 7; x: parent.width - 7; y: -7
                            color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.SizeBDiagCursor
                                onPositionChanged: (m) => {
                                    if (!pressed) return
                                    const nw = Math.max(0.1, Math.min(1.0 - picturesPage.regionX, picturesPage.regionW + m.x / imgStage.width))
                                    const ny = Math.max(0, Math.min(picturesPage.regionY + picturesPage.regionH - 0.1, picturesPage.regionY + m.y / imgStage.height))
                                    picturesPage.regionH += (picturesPage.regionY - ny)
                                    picturesPage.regionY = ny
                                    picturesPage.regionW = nw
                                    picturesPage.schedulePreview(true)
                                }
                            }
                        }
                        Rectangle {
                            width: 14; height: 14; radius: 7; x: -7; y: parent.height - 7
                            color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.SizeBDiagCursor
                                onPositionChanged: (m) => {
                                    if (!pressed) return
                                    const nx = Math.max(0, Math.min(picturesPage.regionX + picturesPage.regionW - 0.1, picturesPage.regionX + m.x / imgStage.width))
                                    const nh = Math.max(0.1, Math.min(1.0 - picturesPage.regionY, picturesPage.regionH + m.y / imgStage.height))
                                    picturesPage.regionW += (picturesPage.regionX - nx)
                                    picturesPage.regionX = nx
                                    picturesPage.regionH = nh
                                    picturesPage.schedulePreview(true)
                                }
                            }
                        }
                        Rectangle {
                            width: 14; height: 14; radius: 7; x: parent.width - 7; y: parent.height - 7
                            color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.SizeFDiagCursor
                                onPositionChanged: (m) => {
                                    if (!pressed) return
                                    picturesPage.regionW = Math.max(0.1, Math.min(1.0 - picturesPage.regionX, picturesPage.regionW + m.x / imgStage.width))
                                    picturesPage.regionH = Math.max(0.1, Math.min(1.0 - picturesPage.regionY, picturesPage.regionH + m.y / imgStage.height))
                                    picturesPage.schedulePreview(true)
                                }
                            }
                        }
                    }
                }

                // Live Stroke Trail Overlay (bounded to singleViewport size, safe at 16x zoom!)
                Canvas {
                    id: liveStrokeCanvas
                    anchors.fill: parent
                    visible: picturesPage.strokeDrawing && picturesPage.activeStrokePoints.length > 0
                    z: 20
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        const pts = picturesPage.activeStrokePoints
                        if (!picturesPage.strokeDrawing || !pts || pts.length === 0) return
                        const diam = picturesPage.currentBrushDisplayDiameter()
                        ctx.save()
                        ctx.lineCap = "round"
                        ctx.lineJoin = "round"
                        ctx.lineWidth = diam
                        ctx.strokeStyle = picturesPage.activeStrokeKeep
                                          ? "rgba(34, 197, 94, 0.45)"
                                          : "rgba(239, 68, 68, 0.45)"
                        ctx.fillStyle = ctx.strokeStyle
                        if (pts.length === 1) {
                            const px = imgStage.x + pts[0].x * imgStage.width
                            const py = imgStage.y + pts[0].y * imgStage.height
                            ctx.beginPath()
                            ctx.arc(px, py, diam * 0.5, 0, Math.PI * 2)
                            ctx.fill()
                        } else {
                            ctx.beginPath()
                            ctx.moveTo(imgStage.x + pts[0].x * imgStage.width,
                                       imgStage.y + pts[0].y * imgStage.height)
                            for (let i = 1; i < pts.length; i++) {
                                ctx.lineTo(imgStage.x + pts[i].x * imgStage.width,
                                           imgStage.y + pts[i].y * imgStage.height)
                            }
                            ctx.stroke()
                        }
                        ctx.restore()
                    }
                }

                // WYSIWYG Brush Cursor Ring (exact painted size & Keep/Remove color indicator)
                Item {
                    id: brushCursorOverlay
                    z: 25
                    readonly property bool isBrush: picturesPage.canvasTool === "keepBrush"
                                                    || picturesPage.canvasTool === "removeBrush"
                    readonly property bool effectiveKeep: toolMouseArea.altHeld
                                                          ? (picturesPage.canvasTool !== "keepBrush")
                                                          : (picturesPage.canvasTool === "keepBrush")
                    visible: isBrush && toolMouseArea.containsMouse && !panZoomMouseArea.panning
                    readonly property real diam: picturesPage.currentBrushDisplayDiameter()
                    width: diam
                    height: diam
                    x: imgStage.x + toolMouseArea.hoverX - width * 0.5
                    y: imgStage.y + toolMouseArea.hoverY - height * 0.5

                    Rectangle {
                        anchors.fill: parent
                        radius: width * 0.5
                        color: brushCursorOverlay.effectiveKeep
                               ? Qt.rgba(0.13, 0.77, 0.37, 0.10)
                               : Qt.rgba(0.94, 0.27, 0.27, 0.10)
                        border.width: 2
                        border.color: "#FFFFFF"
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 1
                        radius: width * 0.5
                        color: "transparent"
                        border.width: 1.5
                        border.color: brushCursorOverlay.effectiveKeep ? "#22C55E" : "#EF4444"
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 4; height: 4; radius: 2
                        color: brushCursorOverlay.effectiveKeep ? "#22C55E" : "#EF4444"
                        border.width: 1; border.color: "#FFFFFF"
                    }
                }

                // Eyedropper Live Color Swatch Preview
                Rectangle {
                    z: 25
                    visible: picturesPage.canvasTool === "eyedropper" && toolMouseArea.containsMouse
                    x: Math.min(singleViewport.width - width - 6, imgStage.x + toolMouseArea.hoverX + 16)
                    y: Math.min(singleViewport.height - height - 6, imgStage.y + toolMouseArea.hoverY + 16)
                    width: 24; height: 24; radius: 6
                    color: picturesPage.hoverSampleColor
                    border.width: 2; border.color: "#FFFFFF"
                    Rectangle {
                        anchors.fill: parent; anchors.margins: -1; radius: 7
                        color: "transparent"; border.width: 1; border.color: theme.borderColor
                    }
                }
            }

            // -------- SIDE-BY-SIDE ORIGINAL VS EDITED COMPARISON --------
            RowLayout {
                visible: picturesPage.inputPath.length > 0 && picturesPage.compareSideBySide
                anchors.fill: parent
                anchors.topMargin: 56
                anchors.bottomMargin: picturesPage.batchMode ? (picturesBatchStrip.height + 20) : 60
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 12

                // Left: Original
                Rectangle {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    radius: 12; color: theme.surfaceColor
                    border.width: 1; border.color: theme.borderColor
                    clip: true

                    Image {
                        anchors.fill: parent; anchors.margins: 12; anchors.topMargin: 32
                        fillMode: Image.PreserveAspectFit; smooth: true; cache: false
                        source: picturesPage.inputPath.length > 0 ? ("image://imgpreview/original?rev=" + imageService.previewRevision) : ""
                    }
                    Rectangle {
                        anchors.top: parent.top; anchors.left: parent.left; anchors.margins: 8
                        radius: 6; height: 22; width: origLbl.implicitWidth + 14
                        color: theme.subtleColor
                        Label { id: origLbl; anchors.centerIn: parent; text: (i18n.locale, i18n.tr("pictures.originalLabel")); color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                    }
                }

                // Right: Processed
                Rectangle {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    radius: 12; color: theme.surfaceColor
                    border.width: 1; border.color: theme.accentBorderColor
                    clip: true

                    Image {
                        anchors.fill: parent; anchors.margins: 12; anchors.topMargin: 32
                        fillMode: Image.PreserveAspectFit; smooth: true; cache: false
                        source: picturesPage.inputPath.length > 0 ? ("image://imgpreview/processed?rev=" + imageService.previewRevision) : ""
                    }
                    Rectangle {
                        anchors.top: parent.top; anchors.left: parent.left; anchors.margins: 8
                        radius: 6; height: 22; width: edLbl.implicitWidth + 14
                        color: theme.accentSoftColor
                        Label { id: edLbl; anchors.centerIn: parent; text: (i18n.locale, i18n.tr("pictures.editedLabel")); color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                    }
                }
            }

            // Top Floating Canvas Bar (Side-by-Side Compare, Brushes, Zoom Controls, Reset)
            RowLayout {
                visible: picturesPage.inputPath.length > 0
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 10
                spacing: 6

                PillButton {
                    iconName: "columns"
                    text: (i18n.locale, i18n.tr("pictures.compareOriginal"))
                    active: picturesPage.compareSideBySide
                    verticalPadding: 5; horizontalPadding: 10
                    onClicked: picturesPage.compareSideBySide = !picturesPage.compareSideBySide
                }

                PillButton {
                    visible: !picturesPage.compareSideBySide && picturesPage.inspectorTab === 2 && !imageService.isAnimated
                    iconName: "paint-brush"
                    text: (i18n.locale, i18n.tr("pictures.brushKeep"))
                    active: picturesPage.canvasTool === "keepBrush"
                    verticalPadding: 5; horizontalPadding: 10
                    onClicked: {
                        picturesPage.canvasTool = (picturesPage.canvasTool === "keepBrush") ? "none" : "keepBrush"
                    }
                }

                PillButton {
                    visible: !picturesPage.compareSideBySide && picturesPage.inspectorTab === 2 && !imageService.isAnimated
                    iconName: "eraser"
                    text: (i18n.locale, i18n.tr("pictures.brushRemove"))
                    active: picturesPage.canvasTool === "removeBrush"
                    verticalPadding: 5; horizontalPadding: 10
                    onClicked: {
                        picturesPage.canvasTool = (picturesPage.canvasTool === "removeBrush") ? "none" : "removeBrush"
                    }
                }

                PillButton {
                    visible: !picturesPage.compareSideBySide && picturesPage.inspectorTab === 2 && !imageService.isAnimated && imageService.strokeCount > 0
                    iconName: "undo"
                    text: (i18n.locale, i18n.tr("pictures.undoStroke"))
                    verticalPadding: 5; horizontalPadding: 10
                    onClicked: {
                        imageService.undoStroke()
                        picturesPage.schedulePreview(true)
                    }
                }

                Item { Layout.fillWidth: true }

                PillButton {
                    iconName: "undo"
                    text: (i18n.locale, i18n.tr("common.reset"))
                    verticalPadding: 5; horizontalPadding: 10
                    onClicked: picturesPage.resetEdits(true)
                }
            }

            // Dedicated Floating Zoom & Reset Toolbar (Bottom-Right above metadata bar, never clipped!)
            Rectangle {
                visible: picturesPage.inputPath.length > 0 && !picturesPage.compareSideBySide
                z: 30
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: 12
                anchors.bottomMargin: picturesPage.batchMode ? (picturesBatchStrip.height + 20) : 60
                height: 36
                width: zoomPillRow.implicitWidth + 12
                radius: 18
                color: theme.surfaceColor
                border.width: 1; border.color: theme.borderColor

                RowLayout {
                    id: zoomPillRow
                    anchors.centerIn: parent
                    spacing: 4
                    PillButton { iconName: "search-minus"; verticalPadding: 4; horizontalPadding: 8; onClicked: picturesPage.setZoom(picturesPage.zoomScale / 1.25) }
                    PillButton {
                        text: Math.round(picturesPage.zoomScale * 100) + "%"
                        active: Math.abs(picturesPage.zoomScale - 1.0) < 0.01
                        verticalPadding: 4; horizontalPadding: 9
                        onClicked: { picturesPage.setZoom(1.0); picturesPage.panX = 0; picturesPage.panY = 0 }
                    }
                    PillButton { iconName: "search-plus"; verticalPadding: 4; horizontalPadding: 8; onClicked: picturesPage.setZoom(picturesPage.zoomScale * 1.25) }
                    PillButton {
                        iconName: "compress"
                        active: picturesPage.autoFit && picturesPage.panX === 0 && picturesPage.panY === 0
                        verticalPadding: 4; horizontalPadding: 8
                        onClicked: picturesPage.resetViewToFit()
                    }
                }
            }

            // Bottom Metadata Bar (with Add + Clear + Replace, single-file mode)
            Rectangle {
                visible: picturesPage.inputPath.length > 0 && !picturesPage.batchMode
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 10
                height: 42; radius: 12
                color: theme.surfaceColor
                border.width: 1; border.color: theme.borderColor

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14; anchors.rightMargin: 8
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: sysfetch.fileName(picturesPage.inputPath)
                        color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                    }

                    Label {
                        text: {
                            const m = picturesPage.imageMeta || {}
                            let parts = []
                            if (m.format) parts.push(m.format)
                            parts.push(imageService.sourceWidth + "×" + imageService.sourceHeight)
                            const sz = picturesPage.formatFileSize(m.fileSize)
                            if (sz.length > 0) parts.push(sz)
                            if (m.depth) parts.push(m.depth + "-bit " + (m.hasAlpha ? "RGBA" : "RGB"))
                            if (imageService.isAnimated) {
                                const durSec = Number(m.totalDurationMs || 0) / 1000.0
                                parts.push(imageService.frameCount + " " + (i18n.locale, i18n.tr("pictures.infoFrames"))
                                           + (durSec > 0 ? (" · " + durSec.toFixed(1) + "s") : ""))
                            }
                            return parts.join(" · ")
                        }
                        color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium
                        elide: Text.ElideRight
                    }

                    PillButton {
                        iconName: "plus"
                        text: (i18n.locale, i18n.tr("batch.addFiles"))
                        verticalPadding: 4; horizontalPadding: 9
                        onClicked: picturesPage.browseInput(true)
                    }

                    PillButton {
                        iconName: "times"
                        text: (i18n.locale, i18n.tr("common.clear"))
                        verticalPadding: 4; horizontalPadding: 9
                        onClicked: picturesPage.requestClearLoadedFile()
                    }

                    PillButton {
                        iconName: "folder-open"
                        text: (i18n.locale, i18n.tr("common.replace"))
                        verticalPadding: 4; horizontalPadding: 9
                        onClicked: picturesPage.browseInput(false)
                    }
                }
            }

            // Source load warning (truncated animation, fallback decode). Large
            // images use the localized inspector notice instead of a second banner.
            Rectangle {
                visible: picturesPage.inputPath.length > 0 && imageService.loadWarning.length > 0
                         && !picturesPage.largeImageMode
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                anchors.bottom: parent.bottom
                // Sit above the floating zoom pill (bottomMargin 60 + height 36)
                // so the two never overlap and the warning tail stays readable.
                anchors.bottomMargin: picturesPage.batchMode
                                      ? (parent.height - picturesBatchStrip.top + 44)
                                      : 104
                height: picturesLoadWarning.implicitHeight + 14
                radius: 10
                z: 6
                color: Qt.rgba(0.95, 0.65, 0.15, 0.16)
                border.width: 1
                border.color: Qt.rgba(0.95, 0.65, 0.15, 0.45)

                Label {
                    id: picturesLoadWarning
                    anchors.fill: parent
                    anchors.margins: 7
                    wrapMode: Text.WordWrap
                    text: {
                        const key = imageService.loadWarningKey
                        if (key.length === 0)
                            return imageService.loadWarning
                        i18n.locale // re-evaluate when the interface language changes
                        let out = i18n.tr(key)
                        const args = imageService.loadWarningArgs
                        for (let i = 0; i < args.length; ++i)
                            out = out.replace("%" + String(i + 1), String(args[i]))
                        return out
                    }
                    color: theme.textColor
                    font.pixelSize: 11
                }
            }

            // Batch File Strip (shown automatically when >= 2 images are loaded)
            BatchFileStrip {
                id: picturesBatchStrip
                visible: picturesPage.batchMode
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 12
                items: picturesPage.batchDisplayItems
                activeIndex: picturesPage.batchActiveIndex
                outputDir: picturesPage.batchOutputDir
                onSelectItem: (idx) => picturesPage.previewBatchItem(idx)
                onRemoveItem: (idx) => picturesPage.removeBatchItem(idx)
                onAddFilesRequested: picturesPage.browseInput(true)
                onClearAllRequested: picturesPage.clearLoadedFile()
                onBrowseOutputDirRequested: {
                    const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr("batch.selectOutputDir")))
                    if (folder && folder.length > 0) picturesPage.batchOutputDir = folder
                }
                onResetOutputDirRequested: picturesPage.batchOutputDir = ""
            }
        }
    }

    Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

    // ================= RIGHT: 6-TAB PRO IMAGE INSPECTOR =================
    Rectangle {
        Layout.preferredWidth: 360
        Layout.fillHeight: true
        color: theme.surfaceColor

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Generous Top Spacer so inspector tabs NEVER collide with the Top-Right Floating Queue FAB!
            Item { Layout.preferredHeight: 66 }

            Flow {
                Layout.fillWidth: true
                Layout.leftMargin: 12; Layout.rightMargin: 12; Layout.bottomMargin: 10
                spacing: 6

                Repeater {
                    model: [
                        { key: "pictures.tab.format", icon: "expand-arrows-alt" },
                        { key: "pictures.tab.cropAndRotate", icon: "crop-alt" },
                        { key: "pictures.tab.matting", icon: "magic" },
                        { key: "pictures.tab.filters", icon: "swatchbook" },
                        { key: "pictures.tab.color", icon: "sliders-h" }
                    ]
                    delegate: PillButton {
                        verticalPadding: 5; horizontalPadding: 9
                        iconName: modelData.icon
                        text: (i18n.locale, i18n.tr(modelData.key))
                        enabled: !picturesPage.largeImageMode
                                 && !(index === 2 && (imageService.isAnimated || picturesPage.batchMode))
                        active: picturesPage.inspectorTab === index
                        onClicked: picturesPage.inspectorTab = index
                    }
                }
            }

            // Conversion-only notice for >144 MP sources.
            Rectangle {
                visible: picturesPage.largeImageMode
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                Layout.bottomMargin: 2
                Layout.preferredHeight: largeModeNotice.implicitHeight + 14
                radius: 8
                color: Qt.rgba(0.95, 0.65, 0.15, 0.14)
                border.width: 1
                border.color: Qt.rgba(0.95, 0.65, 0.15, 0.4)

                Label {
                    id: largeModeNotice
                    x: 7
                    y: 7
                    width: parent.width - 14
                    wrapMode: Text.WordWrap
                    text: (i18n.locale, i18n.tr("pictures.largeMode.notice"))
                    color: theme.textColor
                    font.pixelSize: 11
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    width: parent.width
                    spacing: 14

                    Item { Layout.preferredHeight: 2 }

                    // --- TAB 0: FORMAT, ALPHA REPLACEMENT, RESIZE, SCALING ALGO, ICO ---
                    ColumnLayout {
                        visible: picturesPage.inspectorTab === 0
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                        spacing: 14

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 6
                            Label { text: (i18n.locale, i18n.tr("pictures.outputFormat")); color: theme.mutedTextColor; font.pixelSize: 12 }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                Repeater {
                                    model: picturesPage.formatModel
                                    delegate: PillButton {
                                        text: modelData.toUpperCase()
                                        active: picturesPage.formatIndex === index
                                        horizontalPadding: 10; verticalPadding: 4
                                        onClicked: { picturesPage.formatIndex = index; picturesPage.updateOutputSuggestion() }
                                    }
                                }
                            }
                        }

                        // Quick ±90° / 180° Rotate & Flip for >144 MP sources
                        Card {
                            visible: picturesPage.largeImageMode
                            Layout.fillWidth: true
                            subtle: true; contentPadding: 11; contentSpacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.largeMode.rotateTitle")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                Item { Layout.fillWidth: true }
                                Label {
                                    visible: picturesPage.effectiveWholeRotateDeg() !== 0
                                    text: Math.round(picturesPage.effectiveWholeRotateDeg()) + "°"
                                    color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.DemiBold
                                }
                            }

                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                PillButton { iconName: "undo"; text: "-90°"; horizontalPadding: 10; verticalPadding: 5; onClicked: picturesPage.stepQuarterRotation(-90) }
                                PillButton { iconName: "redo"; text: "+90°"; horizontalPadding: 10; verticalPadding: 5; onClicked: picturesPage.stepQuarterRotation(90) }
                                PillButton { text: "180°"; active: Math.abs(picturesPage.effectiveWholeRotateDeg()) === 180; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.rotateDeg = Math.abs(picturesPage.effectiveWholeRotateDeg()) === 180 ? 0 : 180; picturesPage.schedulePreview(true) } }
                                PillButton { iconName: "arrows-alt-h"; text: (i18n.locale, i18n.tr("pictures.flipH")); active: picturesPage.flipH; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.flipH = !picturesPage.flipH; picturesPage.schedulePreview(true) } }
                                PillButton { iconName: "arrows-alt-v"; text: (i18n.locale, i18n.tr("pictures.flipV")); active: picturesPage.flipV; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.flipV = !picturesPage.flipV; picturesPage.schedulePreview(true) } }
                            }
                        }

                        // Animated Image Mode & Frame Picker (shown whenever source is multi-frame GIF/WebP!)
                        Card {
                            visible: imageService.isAnimated
                            Layout.fillWidth: true
                            subtle: true
                            contentPadding: 11; contentSpacing: 9

                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.animControl")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                Item { Layout.fillWidth: true }
                                Label {
                                    text: (imageService.currentFrame + 1) + " / " + imageService.frameCount
                                    color: theme.accentTextColor; font.family: "monospace"; font.pixelSize: 11; font.weight: Font.DemiBold
                                }
                            }

                            // Static vs Animated choice for dual-capable formats (GIF / WebP)
                            RowLayout {
                                visible: picturesPage.supportsAnimatedFormat()
                                Layout.fillWidth: true; spacing: 6
                                PillButton {
                                    Layout.fillWidth: true
                                    iconName: "film"
                                    text: (i18n.locale, i18n.tr("pictures.exportAnimated"))
                                    active: picturesPage.exportAnimated
                                    verticalPadding: 5
                                    onClicked: { picturesPage.exportAnimated = true; picturesPage.hasUnsavedChanges = true }
                                }
                                PillButton {
                                    Layout.fillWidth: true
                                    iconName: "image"
                                    text: (i18n.locale, i18n.tr("pictures.exportStaticFrame"))
                                    active: !picturesPage.exportAnimated
                                    verticalPadding: 5
                                    onClicked: {
                                        picturesPage.exportAnimated = false
                                        imageService.setAnimPlaying(false)
                                        picturesPage.hasUnsavedChanges = true
                                    }
                                }
                            }

                            // Frame playback & exact frame scrubber
                            RowLayout {
                                Layout.fillWidth: true; spacing: 8
                                PillButton {
                                    horizontalPadding: 9; verticalPadding: 4
                                    iconName: imageService.animPlaying ? "pause" : "play"
                                    onClicked: imageService.setAnimPlaying(!imageService.animPlaying)
                                }
                                AppSlider {
                                    Layout.fillWidth: true
                                    from: 0; to: Math.max(1, imageService.frameCount - 1); stepSize: 1
                                    value: imageService.currentFrame
                                    onMoved: imageService.setCurrentFrame(Math.round(value))
                                }
                            }

                            Label {
                                visible: !picturesPage.supportsAnimatedFormat() || !picturesPage.exportAnimated
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                text: (i18n.locale, i18n.tr("pictures.staticFrameHint")) + " #" + (imageService.currentFrame + 1)
                                color: theme.mutedTextColor; font.pixelSize: 11
                            }

                            PillButton {
                                visible: sysfetch.fileExtension(picturesPage.inputPath) === "gif"
                                Layout.fillWidth: true
                                iconName: "video"
                                text: (i18n.locale, i18n.tr("pictures.convertToVideo"))
                                verticalPadding: 5
                                onClicked: picturesPage.convertToVideo(picturesPage.inputPath)
                            }
                        }

                        // ==================== PER-FORMAT DETAILED PARAMETERS ====================

                        // 1. GIF Detailed Color & Palette Card
                        Card {
                            visible: picturesPage.currentFormat() === "gif"
                            Layout.fillWidth: true
                            subtle: true; contentPadding: 11; contentSpacing: 9

                            Label { text: (i18n.locale, i18n.tr("pictures.gifParams")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }

                            ColumnLayout {
                                visible: imageService.isAnimated && picturesPage.exportAnimated
                                Layout.fillWidth: true; spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Label { text: (i18n.locale, i18n.tr("pictures.gifPaletteMode")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifPalette")) }
                                }
                                AppComboBox {
                                    Layout.fillWidth: true; model: picturesPage.gifStatsOptions; textRole: "label"; currentIndex: 1
                                    onActivated: (idx) => { picturesPage.gifStatsMode = picturesPage.gifStatsOptions[idx].id; picturesPage.hasUnsavedChanges = true }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("pictures.gifMaxColors")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifColors")) }
                                    Item { Layout.fillWidth: true }
                                    Label { text: picturesPage.gifMaxColors + (i18n.locale, i18n.tr("pictures.colorsSuffix")); color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                }
                                AppSlider { Layout.fillWidth: true; from: 16; to: 256; stepSize: 16; value: picturesPage.gifMaxColors; onMoved: { picturesPage.gifMaxColors = Math.round(value); picturesPage.hasUnsavedChanges = true } }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Label { text: (i18n.locale, i18n.tr("pictures.gifDither")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifDither")) }
                                }
                                AppComboBox {
                                    Layout.fillWidth: true; model: picturesPage.gifDitherOptions; textRole: "label"; currentIndex: 0
                                    onActivated: (idx) => { picturesPage.gifDither = picturesPage.gifDitherOptions[idx].id; picturesPage.hasUnsavedChanges = true }
                                }
                            }

                            ColumnLayout {
                                visible: picturesPage.gifDither === "bayer"
                                Layout.fillWidth: true; spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("pictures.gifBayerScale")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifBayer")) }
                                    Item { Layout.fillWidth: true }
                                    Label { text: picturesPage.gifBayerScale; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                }
                                AppSlider { Layout.fillWidth: true; from: 0; to: 5; stepSize: 1; value: picturesPage.gifBayerScale; onMoved: { picturesPage.gifBayerScale = Math.round(value); picturesPage.hasUnsavedChanges = true } }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.gifReserveAlpha")); color: theme.textColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifTransparency")) }
                                AppSwitch { checked: picturesPage.gifReserveTransparent; onToggled: { picturesPage.gifReserveTransparent = checked; picturesPage.hasUnsavedChanges = true } }
                            }

                            RowLayout {
                                visible: imageService.isAnimated && picturesPage.exportAnimated
                                Layout.fillWidth: true; spacing: 8
                                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.animLoop")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifLoop")) }
                                AppTextField {
                                    Layout.preferredWidth: 88; text: String(picturesPage.gifLoop)
                                    validator: IntValidator { bottom: 0; top: 999 }
                                    onEditingFinished: { picturesPage.gifLoop = parseInt(text) || 0; picturesPage.hasUnsavedChanges = true }
                                }
                            }
                        }

                        // 2. PNG Detailed Options
                        Card {
                            visible: picturesPage.currentFormat() === "png"
                            Layout.fillWidth: true
                            subtle: true; contentPadding: 11; contentSpacing: 9

                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Label { text: (i18n.locale, i18n.tr("pictures.pngColorMode")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.pngColorMode")) }
                                }
                                AppComboBox {
                                    Layout.fillWidth: true; model: picturesPage.pngColorOptions; textRole: "label"; currentIndex: 0
                                    onActivated: (idx) => { picturesPage.pngColorMode = picturesPage.pngColorOptions[idx].id; picturesPage.hasUnsavedChanges = true }
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("pictures.pngCompression")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.pngCompression")) }
                                    Item { Layout.fillWidth: true }
                                    Label { text: picturesPage.pngCompression; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                }
                                AppSlider { Layout.fillWidth: true; from: 0; to: 9; stepSize: 1; value: picturesPage.pngCompression; onMoved: { picturesPage.pngCompression = Math.round(value); picturesPage.hasUnsavedChanges = true } }
                            }
                        }

                        // 3. WebP Detailed Options
                        Card {
                            visible: picturesPage.currentFormat() === "webp"
                            Layout.fillWidth: true
                            subtle: true; contentPadding: 11; contentSpacing: 9

                            RowLayout {
                                Layout.fillWidth: true
                                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.lossless")); color: theme.textColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.webpLossless")) }
                                AppSwitch { checked: picturesPage.webpLossless; onToggled: { picturesPage.webpLossless = checked; picturesPage.hasUnsavedChanges = true } }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("pictures.webpMethod")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.webpEffort")) }
                                    Item { Layout.fillWidth: true }
                                    Label { text: picturesPage.webpMethod; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                }
                                AppSlider { Layout.fillWidth: true; from: 0; to: 6; stepSize: 1; value: picturesPage.webpMethod; onMoved: { picturesPage.webpMethod = Math.round(value); picturesPage.hasUnsavedChanges = true } }
                            }
                            RowLayout {
                                visible: imageService.isAnimated && picturesPage.exportAnimated
                                Layout.fillWidth: true; spacing: 8
                                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.animLoop")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifLoop")) }
                                AppTextField {
                                    Layout.preferredWidth: 88; text: String(picturesPage.gifLoop)
                                    validator: IntValidator { bottom: 0; top: 999 }
                                    onEditingFinished: { picturesPage.gifLoop = parseInt(text) || 0; picturesPage.hasUnsavedChanges = true }
                                }
                            }
                        }

                        // Shared export options (all formats)
                        Card {
                            visible: picturesPage.inputPath.length > 0
                            Layout.fillWidth: true
                            subtle: true; contentPadding: 11; contentSpacing: 9

                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("pictures.stripMetadata"))
                                    color: theme.textColor
                                    font.pixelSize: 12
                                }
                                HelpTip {
                                    Layout.alignment: Qt.AlignVCenter
                                    text: (i18n.locale, i18n.tr("pictures.help.stripMetadata"))
                                }
                                AppSwitch {
                                    checked: picturesPage.stripMetadata
                                    onToggled: {
                                        picturesPage.stripMetadata = checked
                                        picturesPage.hasUnsavedChanges = true
                                    }
                                }
                            }
                        }

                        // 4. JPG Detailed Options
                        Card {
                            visible: picturesPage.currentFormat() === "jpg"
                            Layout.fillWidth: true
                            subtle: true; contentPadding: 11; contentSpacing: 9

                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Label { text: (i18n.locale, i18n.tr("pictures.jpgSubsampling")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.jpgSubsampling")) }
                                }
                                AppComboBox {
                                    Layout.fillWidth: true; model: picturesPage.jpgSubOptions; textRole: "label"; currentIndex: 0
                                    onActivated: (idx) => { picturesPage.jpgSubsampling = picturesPage.jpgSubOptions[idx].id; picturesPage.hasUnsavedChanges = true }
                                }
                            }
                            RowLayout {
                                visible: picturesPage.jpgSubsampling === "420"
                                Layout.fillWidth: true
                                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.jpgProgressive")); color: theme.textColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.jpgProgressive")) }
                                AppSwitch { checked: picturesPage.jpgProgressive; onToggled: { picturesPage.jpgProgressive = checked; picturesPage.hasUnsavedChanges = true } }
                            }
                        }

                        // 5. AVIF Detailed Options
                        Card {
                            visible: picturesPage.currentFormat() === "avif"
                            Layout.fillWidth: true
                            subtle: true; contentPadding: 11; contentSpacing: 9

                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("pictures.avifSpeed")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.avifSpeed")) }
                                    Item { Layout.fillWidth: true }
                                    Label { text: picturesPage.avifSpeed; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                }
                                AppSlider { Layout.fillWidth: true; from: 0; to: 8; stepSize: 1; value: picturesPage.avifSpeed; onMoved: { picturesPage.avifSpeed = Math.round(value); picturesPage.hasUnsavedChanges = true } }
                            }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 6
                                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.bitDepth")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.avifBitDepth")) }
                                PillButton { text: "8-bit"; active: picturesPage.avifBitDepth === 8; verticalPadding: 3; horizontalPadding: 9; onClicked: picturesPage.avifBitDepth = 8 }
                                PillButton { text: "10-bit"; active: picturesPage.avifBitDepth === 10; verticalPadding: 3; horizontalPadding: 9; onClicked: picturesPage.avifBitDepth = 10 }
                            }
                        }

                        // 6. TIFF / TGA / JP2 / EXR Detailed Options
                        ColumnLayout {
                            visible: picturesPage.currentFormat() === "tiff"
                            Layout.fillWidth: true; spacing: 5
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label { text: (i18n.locale, i18n.tr("pictures.compressionAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.tiffCompression")) }
                            }
                            AppComboBox {
                                Layout.fillWidth: true; model: picturesPage.tiffCompOptions; textRole: "label"; currentIndex: 0
                                onActivated: (idx) => { picturesPage.tiffCompression = picturesPage.tiffCompOptions[idx].id; picturesPage.hasUnsavedChanges = true }
                            }
                        }

                        RowLayout {
                            visible: picturesPage.currentFormat() === "tga"
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.tgaRle")); color: theme.textColor; font.pixelSize: 12 }
                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.tgaRle")) }
                            AppSwitch { checked: picturesPage.tgaRle; onToggled: { picturesPage.tgaRle = checked; picturesPage.hasUnsavedChanges = true } }
                        }

                        RowLayout {
                            visible: picturesPage.currentFormat() === "jp2"
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.lossless")); color: theme.textColor; font.pixelSize: 12 }
                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.jp2Lossless")) }
                            AppSwitch { checked: picturesPage.jp2Lossless; onToggled: { picturesPage.jp2Lossless = checked; picturesPage.hasUnsavedChanges = true } }
                        }

                        ColumnLayout {
                            visible: picturesPage.currentFormat() === "exr"
                            Layout.fillWidth: true; spacing: 5
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label { text: (i18n.locale, i18n.tr("pictures.compressionAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.exrCompression")) }
                            }
                            AppComboBox {
                                Layout.fillWidth: true; model: picturesPage.exrCompOptions; textRole: "label"; currentIndex: 0
                                onActivated: (idx) => { picturesPage.exrCompression = picturesPage.exrCompOptions[idx].id; picturesPage.hasUnsavedChanges = true }
                            }
                        }

                        // Transparent Alpha Replacement (shown when converting to non-alpha JPG/BMP/PPM/no-alpha GIF/RGB24 PNG)
                        ColumnLayout {
                            visible: picturesPage.isNonAlphaFormat() && picturesPage.outputMayHaveTransparency
                            Layout.fillWidth: true; spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label { text: (i18n.locale, i18n.tr("pictures.alphaFill")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.alphaFill")) }
                            }

                            RowLayout {
                                Layout.fillWidth: true; spacing: 6
                                PillButton {
                                    text: (i18n.locale, i18n.tr("pictures.alphaSolid"))
                                    active: picturesPage.alphaFillMode === "color"
                                    verticalPadding: 5; horizontalPadding: 10
                                    onClicked: { picturesPage.alphaFillMode = "color"; picturesPage.hasUnsavedChanges = true }
                                }
                                PillButton {
                                    text: (i18n.locale, i18n.tr("pictures.alphaChecker"))
                                    active: picturesPage.alphaFillMode === "checker"
                                    verticalPadding: 5; horizontalPadding: 10
                                    onClicked: { picturesPage.alphaFillMode = "checker"; picturesPage.hasUnsavedChanges = true }
                                }
                                Item { Layout.fillWidth: true }
                                Rectangle {
                                    visible: picturesPage.alphaFillMode === "color"
                                    Layout.preferredWidth: 26; Layout.preferredHeight: 26; radius: 7
                                    color: picturesPage.alphaFillColor
                                    border.width: 1; border.color: theme.borderColor
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            picturesPage.colorPickerTarget = "alphaFill"
                                            imgColorPicker.openWithColor(picturesPage.alphaFillColor)
                                        }
                                    }
                                }
                            }
                        }

                        // Custom Multi-Size ICO Builder
                        ColumnLayout {
                            visible: picturesPage.currentFormat() === "ico"
                            Layout.fillWidth: true; spacing: 8
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label { text: (i18n.locale, i18n.tr("pictures.icoSizes")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.icoSizes")) }
                            }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                Repeater {
                                    model: picturesPage.icoSizesList
                                    delegate: PillButton {
                                        text: modelData + "×" + modelData + " ×"
                                        active: true; horizontalPadding: 10; verticalPadding: 4
                                        onClicked: picturesPage.removeIcoSize(modelData)
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 6
                                AppTextField {
                                    id: customIcoField; Layout.fillWidth: true
                                    placeholderText: "16 ~ 256"
                                    validator: IntValidator { bottom: 16; top: 256 }
                                    onAccepted: { picturesPage.addIcoSize(text); text = "" }
                                }
                                PillButton { iconName: "plus"; text: (i18n.locale, i18n.tr("common.add")); onClicked: { picturesPage.addIcoSize(customIcoField.text); customIcoField.text = "" } }
                            }
                        }

                        ColumnLayout {
                            visible: (["webp", "jpg", "avif"].indexOf(picturesPage.currentFormat()) !== -1 && !(picturesPage.currentFormat() === "webp" && picturesPage.webpLossless))
                                     || (picturesPage.currentFormat() === "jp2" && !picturesPage.jp2Lossless)
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.quality")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: Math.round(qualitySlider.value) + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { id: qualitySlider; Layout.fillWidth: true; from: 10; to: 100; stepSize: 1; value: 88 }
                        }

                        ColumnLayout {
                            visible: picturesPage.currentFormat() !== "ico" && !picturesPage.batchMode
                            Layout.fillWidth: true; spacing: 8
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.resize")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Label {
                                    visible: picturesPage.userEditedExportSize
                                    text: "(" + (Math.abs(picturesPage.userScaleX - picturesPage.userScaleY) < 0.005
                                                 ? (Math.round(picturesPage.userScaleX * 100) + "%")
                                                 : (Math.round(picturesPage.userScaleX * 100) + "%×" + Math.round(picturesPage.userScaleY * 100) + "%")) + ")"
                                    color: theme.accentTextColor
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                                Item { Layout.fillWidth: true }
                                Label { text: (i18n.locale, i18n.tr("pictures.keepAspect")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                AppSwitch {
                                    checked: picturesPage.keepAspect
                                    onToggled: {
                                        picturesPage.keepAspect = checked
                                        if (checked && picturesPage.userEditedExportSize) {
                                            picturesPage.userScaleY = picturesPage.userScaleX
                                            picturesPage.syncExportSizeToCrop()
                                        }
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 8
                                AppTextField {
                                    id: widthField; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("pictures.placeholderWidth"))
                                    validator: IntValidator { bottom: 0; top: 16384 }
                                    onTextEdited: {
                                        picturesPage.hasUnsavedChanges = true
                                        const bw = picturesPage.effectiveBaseWidth()
                                        const bh = picturesPage.effectiveBaseHeight()
                                        const w = parseInt(text) || 0
                                        if (w > 0 && bw > 0) {
                                            picturesPage.userEditedExportSize = true
                                            picturesPage.userScaleX = w / bw
                                            if (picturesPage.keepAspect) {
                                                picturesPage.userScaleY = picturesPage.userScaleX
                                                heightField.text = bh > 0 ? String(Math.max(1, Math.round(bh * picturesPage.userScaleY))) : "0"
                                            }
                                        } else {
                                            picturesPage.userEditedExportSize = false
                                            picturesPage.userScaleX = 1.0
                                            picturesPage.userScaleY = 1.0
                                        }
                                    }
                                }
                                Label { text: "×"; color: theme.mutedTextColor }
                                AppTextField {
                                    id: heightField; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("pictures.placeholderHeight"))
                                    validator: IntValidator { bottom: 0; top: 16384 }
                                    onTextEdited: {
                                        picturesPage.hasUnsavedChanges = true
                                        const bw = picturesPage.effectiveBaseWidth()
                                        const bh = picturesPage.effectiveBaseHeight()
                                        const h = parseInt(text) || 0
                                        if (h > 0 && bh > 0) {
                                            picturesPage.userEditedExportSize = true
                                            picturesPage.userScaleY = h / bh
                                            if (picturesPage.keepAspect) {
                                                picturesPage.userScaleX = picturesPage.userScaleY
                                                widthField.text = bw > 0 ? String(Math.max(1, Math.round(bw * picturesPage.userScaleX))) : "0"
                                            }
                                        } else {
                                            picturesPage.userEditedExportSize = false
                                            picturesPage.userScaleX = 1.0
                                            picturesPage.userScaleY = 1.0
                                        }
                                    }
                                }
                            }
                        }

                        // Batch Resize Strategy (Original / Percentage / Max Long Edge without upscaling)
                        ColumnLayout {
                            visible: picturesPage.currentFormat() !== "ico" && picturesPage.batchMode
                            Layout.fillWidth: true; spacing: 8
                            Label { text: (i18n.locale, i18n.tr("batch.imgScaleMode")); color: theme.mutedTextColor; font.pixelSize: 12 }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                PillButton {
                                    text: (i18n.locale, i18n.tr("batch.imgScaleOriginal"))
                                    active: picturesPage.batchScaleMode === "original"
                                    horizontalPadding: 10; verticalPadding: 4
                                    onClicked: picturesPage.batchScaleMode = "original"
                                }
                                PillButton {
                                    text: (i18n.locale, i18n.tr("batch.imgScalePercent"))
                                    active: picturesPage.batchScaleMode === "percent"
                                    horizontalPadding: 10; verticalPadding: 4
                                    onClicked: picturesPage.batchScaleMode = "percent"
                                }
                                PillButton {
                                    text: (i18n.locale, i18n.tr("batch.imgScaleMaxEdge"))
                                    active: picturesPage.batchScaleMode === "maxLongEdge"
                                    horizontalPadding: 10; verticalPadding: 4
                                    onClicked: picturesPage.batchScaleMode = "maxLongEdge"
                                }
                            }
                            ColumnLayout {
                                visible: picturesPage.batchScaleMode === "percent"
                                Layout.fillWidth: true; spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("batch.imgPercentLabel")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                    Item { Layout.fillWidth: true }
                                    Label { text: picturesPage.batchScalePercent + "%"; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                }
                                AppSlider {
                                    Layout.fillWidth: true; from: 10; to: 200; stepSize: 5
                                    value: picturesPage.batchScalePercent
                                    onMoved: picturesPage.batchScalePercent = Math.round(value)
                                }
                            }
                            RowLayout {
                                visible: picturesPage.batchScaleMode === "maxLongEdge"
                                Layout.fillWidth: true; spacing: 8
                                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("batch.imgMaxEdgeLabel")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                AppTextField {
                                    Layout.preferredWidth: 100
                                    text: String(picturesPage.batchMaxLongEdge)
                                    validator: IntValidator { bottom: 64; top: 16384 }
                                    onEditingFinished: picturesPage.batchMaxLongEdge = Math.max(64, parseInt(text) || 1920)
                                }
                                Label { text: "px"; color: theme.mutedTextColor; font.pixelSize: 11 }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 5
                            RowLayout {
                                spacing: 4
                                Label { text: (i18n.locale, i18n.tr("common.scaleAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("common.help.scaleAlgo")) }
                            }
                            AppComboBox { id: scaleAlgoBox; Layout.fillWidth: true; model: picturesPage.scaleAlgoOptions; textRole: "label" }
                        }
                    }

                    // --- TAB 1: CROP & ROTATE (merged crop frame, rotate box and whole-image rotation) ---
                    ColumnLayout {
                        visible: picturesPage.inspectorTab === 1 && !picturesPage.batchMode
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                        spacing: 14

                        Label {
                            text: (i18n.locale, i18n.tr("pictures.tab.crop"))
                            color: theme.accentTextColor
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.enableCrop")); color: theme.textColor; font.pixelSize: 13; font.weight: Font.Medium }
                            HelpTip {
                                Layout.alignment: Qt.AlignVCenter
                                text: (i18n.locale, i18n.tr("pictures.cropTip"))
                            }
                            AppSwitch {
                                checked: picturesPage.cropEnabled
                                onToggled: {
                                    picturesPage.cropEnabled = checked
                                    if (checked && picturesPage.cropW >= 0.99 && picturesPage.cropH >= 0.99) {
                                        picturesPage.cropX = 0.1; picturesPage.cropY = 0.1; picturesPage.cropW = 0.8; picturesPage.cropH = 0.8
                                    }
                                    picturesPage.schedulePreview(true)
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 6
                            Label { text: (i18n.locale, i18n.tr("pictures.cropRatios")); color: theme.mutedTextColor; font.pixelSize: 12 }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                PillButton { text: (i18n.locale, i18n.tr("pictures.cropNone")); active: !picturesPage.cropEnabled; horizontalPadding: 10; verticalPadding: 4; onClicked: picturesPage.applyCropRatio(0) }
                                PillButton { text: "1:1"; horizontalPadding: 10; verticalPadding: 4; onClicked: picturesPage.applyCropRatio(1.0) }
                                PillButton { text: "16:9"; horizontalPadding: 10; verticalPadding: 4; onClicked: picturesPage.applyCropRatio(16.0 / 9.0) }
                                PillButton { text: "4:3"; horizontalPadding: 10; verticalPadding: 4; onClicked: picturesPage.applyCropRatio(4.0 / 3.0) }
                                PillButton { text: "3:2"; horizontalPadding: 10; verticalPadding: 4; onClicked: picturesPage.applyCropRatio(1.5) }
                                PillButton { text: "9:16"; horizontalPadding: 10; verticalPadding: 4; onClicked: picturesPage.applyCropRatio(9.0 / 16.0) }
                            }
                        }

                        ColumnLayout {
                            visible: picturesPage.cropEnabled && imageService.sourceWidth > 0
                            Layout.fillWidth: true
                            spacing: 3
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Label {
                                    text: (i18n.locale, i18n.tr("pictures.cropResult")) + ": "
                                          + Math.round(picturesPage.cropW * imageService.sourceWidth) + " × "
                                          + Math.round(picturesPage.cropH * imageService.sourceHeight) + " px"
                                    color: theme.accentTextColor
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }
                                HelpTip {
                                    Layout.alignment: Qt.AlignVCenter
                                    text: (i18n.locale, i18n.tr("pictures.help.cropResultNote"))
                                }
                                Item { Layout.fillWidth: true }
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: (i18n.locale, i18n.tr("pictures.cropResultNote"))
                                      + ((picturesPage.rotateDeg !== 0 || picturesPage.userEditedExportSize)
                                         ? (" (" + (i18n.locale, i18n.tr("pictures.cropFinalOutput")) + ": "
                                            + Math.max(1, Math.round(picturesPage.effectiveBaseWidth() * (picturesPage.userEditedExportSize ? picturesPage.userScaleX : 1.0)))
                                            + " × "
                                            + Math.max(1, Math.round(picturesPage.effectiveBaseHeight() * (picturesPage.userEditedExportSize ? picturesPage.userScaleY : 1.0)))
                                            + " px)")
                                         : "")
                                color: theme.mutedTextColor
                                font.pixelSize: 11
                            }
                        }

                        RowLayout {
                            visible: picturesPage.cropEnabled
                            Layout.fillWidth: true
                            spacing: 6
                            PillButton {
                                text: (i18n.locale, i18n.tr("pictures.cropAdjust"))
                                active: picturesPage.showCropFrame
                                horizontalPadding: 10; verticalPadding: 4
                                onClicked: { picturesPage.showCropFrame = true; picturesPage.schedulePreview(true) }
                            }
                            PillButton {
                                text: (i18n.locale, i18n.tr("pictures.cropPreview"))
                                active: !picturesPage.showCropFrame
                                horizontalPadding: 10; verticalPadding: 4
                                onClicked: { picturesPage.showCropFrame = false; picturesPage.schedulePreview(true) }
                            }
                            Item { Layout.fillWidth: true }
                        }

                        ColumnLayout {
                            visible: picturesPage.cropEnabled
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.cropAngle")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.cropAngle")) }
                                Item { Layout.fillWidth: true }
                                Label { text: Math.round(picturesPage.cropAngle) + "°"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider {
                                Layout.fillWidth: true; from: -180; to: 180; stepSize: 1
                                value: picturesPage.cropAngle
                                onMoved: { picturesPage.cropAngle = Math.round(value); picturesPage.schedulePreview(true) }
                            }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                PillButton { text: "0°"; active: picturesPage.cropAngle === 0; horizontalPadding: 10; verticalPadding: 4; onClicked: { picturesPage.cropAngle = 0; picturesPage.schedulePreview(true) } }
                                PillButton { text: "-90°"; horizontalPadding: 10; verticalPadding: 4; onClicked: { picturesPage.cropAngle = ((picturesPage.cropAngle - 90 + 180) % 360 + 360) % 360 - 180; picturesPage.schedulePreview(true) } }
                                PillButton { text: "+90°"; horizontalPadding: 10; verticalPadding: 4; onClicked: { picturesPage.cropAngle = ((picturesPage.cropAngle + 90 + 180) % 360 + 360) % 360 - 180; picturesPage.schedulePreview(true) } }
                            }
                        }

                    }

                    // --- TAB 1 (continued): ROTATE, FLIP, ROUNDED CORNERS ---
                    ColumnLayout {
                        visible: picturesPage.inspectorTab === 1
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                        spacing: 14

                        Label {
                            text: (i18n.locale, i18n.tr("pictures.tab.transform"))
                            color: theme.accentTextColor
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Flow {
                            Layout.fillWidth: true; spacing: 6
                            PillButton { iconName: "undo"; text: "-90°"; horizontalPadding: 10; verticalPadding: 5; onClicked: picturesPage.stepQuarterRotation(-90) }
                            PillButton { iconName: "redo"; text: "+90°"; horizontalPadding: 10; verticalPadding: 5; onClicked: picturesPage.stepQuarterRotation(90) }
                            PillButton { text: "180°"; active: Math.abs(picturesPage.rotateDeg) === 180; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.rotateDeg = Math.abs(picturesPage.rotateDeg) === 180 ? 0 : 180; picturesPage.schedulePreview(true) } }
                            PillButton { iconName: "arrows-alt-h"; text: (i18n.locale, i18n.tr("pictures.flipH")); active: picturesPage.flipH; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.flipH = !picturesPage.flipH; picturesPage.schedulePreview(true) } }
                            PillButton { iconName: "arrows-alt-v"; text: (i18n.locale, i18n.tr("pictures.flipV")); active: picturesPage.flipV; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.flipV = !picturesPage.flipV; picturesPage.schedulePreview(true) } }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.angle")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: Math.round(picturesPage.rotateDeg) + "°"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: -180; to: 180; stepSize: 1; value: picturesPage.rotateDeg; onMoved: { picturesPage.rotateDeg = value; picturesPage.schedulePreview(true) } }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("pictures.rotateScale"))
                                color: theme.textColor
                                font.pixelSize: 12
                            }
                            HelpTip {
                                Layout.alignment: Qt.AlignVCenter
                                text: (i18n.locale, i18n.tr("pictures.help.rotateScale"))
                            }
                            AppSwitch {
                                checked: picturesPage.rotateScale
                                onToggled: {
                                    picturesPage.rotateScale = checked
                                    picturesPage.hasUnsavedChanges = true
                                    picturesPage.schedulePreview(true)
                                }
                            }
                        }

                        RowLayout {
                            visible: !picturesPage.rotateScale
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("pictures.rotateCropOverflow"))
                                color: theme.textColor
                                font.pixelSize: 12
                            }
                            HelpTip {
                                Layout.alignment: Qt.AlignVCenter
                                text: (i18n.locale, i18n.tr("pictures.help.rotateCropOverflow"))
                            }
                            AppSwitch {
                                checked: picturesPage.rotateCropOverflow
                                onToggled: {
                                    picturesPage.rotateCropOverflow = checked
                                    picturesPage.hasUnsavedChanges = true
                                    picturesPage.schedulePreview(true)
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 5
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label { text: (i18n.locale, i18n.tr("pictures.rotateAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.rotateAlgo")) }
                            }
                            AppComboBox {
                                Layout.fillWidth: true
                                textRole: "label"
                                model: [
                                    { id: "supersample", label: (i18n.locale, i18n.tr("rotateAlgo.supersample")) },
                                    { id: "bicubic", label: (i18n.locale, i18n.tr("rotateAlgo.bicubic")) },
                                    { id: "bilinear", label: (i18n.locale, i18n.tr("rotateAlgo.bilinear")) },
                                    { id: "neighbor", label: (i18n.locale, i18n.tr("rotateAlgo.neighbor")) }
                                ]
                                currentIndex: picturesPage.rotateAlgo === "bicubic" ? 1
                                              : (picturesPage.rotateAlgo === "bilinear" ? 2
                                                 : (picturesPage.rotateAlgo === "neighbor" ? 3 : 0))
                                onActivated: (idx) => {
                                    picturesPage.rotateAlgo = model[idx].id
                                    picturesPage.schedulePreview(true)
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 6
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.cornerRadius")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.cornerRadius + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 0; to: 50; stepSize: 1; value: picturesPage.cornerRadius; onMoved: { picturesPage.cornerRadius = Math.round(value); picturesPage.schedulePreview(true) } }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                PillButton { text: (i18n.locale, i18n.tr("pictures.cornerNone")); active: picturesPage.cornerRadius === 0; horizontalPadding: 10; verticalPadding: 4; onClicked: { picturesPage.cornerRadius = 0; picturesPage.schedulePreview(true) } }
                                PillButton { text: "12%"; active: picturesPage.cornerRadius === 12; horizontalPadding: 10; verticalPadding: 4; onClicked: { picturesPage.cornerRadius = 12; picturesPage.schedulePreview(true) } }
                                PillButton { text: "24%"; active: picturesPage.cornerRadius === 24; horizontalPadding: 10; verticalPadding: 4; onClicked: { picturesPage.cornerRadius = 24; picturesPage.schedulePreview(true) } }
                                PillButton { iconName: "circle"; text: (i18n.locale, i18n.tr("pictures.cornerCircle")); active: picturesPage.cornerRadius === 50; horizontalPadding: 10; verticalPadding: 4; onClicked: { picturesPage.cornerRadius = 50; picturesPage.schedulePreview(true) } }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("pictures.cornerFollow"))
                                    color: theme.textColor
                                    font.pixelSize: 12
                                }
                                HelpTip {
                                    Layout.alignment: Qt.AlignVCenter
                                    text: (i18n.locale, i18n.tr("pictures.help.cornerFollow"))
                                }
                                AppSwitch {
                                    checked: picturesPage.cornerFollowRotation
                                    onToggled: {
                                        picturesPage.cornerFollowRotation = checked
                                        picturesPage.hasUnsavedChanges = true
                                        picturesPage.schedulePreview(true)
                                    }
                                }
                            }
                        }
                    }

                    // --- TAB 2: PPT-STYLE MATTING ---
                    ColumnLayout {
                        visible: picturesPage.inspectorTab === 2
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                        spacing: 12

                        Flow {
                            Layout.fillWidth: true; spacing: 6
                            PillButton { text: (i18n.locale, i18n.tr("pictures.mattingOff")); active: picturesPage.mattingMode === "none"; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.mattingMode = "none"; picturesPage.schedulePreview(true) } }
                            PillButton { iconName: "object-group"; text: (i18n.locale, i18n.tr("pictures.mattingPpt")); active: picturesPage.mattingMode === "ppt"; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.mattingMode = "ppt"; picturesPage.useRegionBox = true; picturesPage.userPickedKeyColorInPpt = false; picturesPage.schedulePreview(true) } }
                            PillButton { iconName: "magic"; text: (i18n.locale, i18n.tr("pictures.mattingFlood")); active: picturesPage.mattingMode === "flood"; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.mattingMode = "flood"; picturesPage.schedulePreview(true) } }
                            PillButton { iconName: "fill-drip"; text: (i18n.locale, i18n.tr("pictures.mattingGlobal")); active: picturesPage.mattingMode === "global"; horizontalPadding: 10; verticalPadding: 5; onClicked: { picturesPage.mattingMode = "global"; picturesPage.schedulePreview(true) } }
                        }

                        // Everything below only works once a matting mode is chosen:
                        // with "Off" selected the whole control group is greyed out.
                        ColumnLayout {
                            objectName: "mattingControls"
                            Layout.fillWidth: true
                            enabled: picturesPage.mattingMode !== "none"
                            // Dim the whole group so labels/sliders/switches all read
                            // as unavailable, not just the widgets that style enabled.
                            opacity: enabled ? 1.0 : 0.5
                            Behavior on opacity { NumberAnimation { duration: 140 } }
                            spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.regionBox")); color: theme.textColor; font.pixelSize: 13 }
                            AppSwitch { checked: picturesPage.useRegionBox; onToggled: { picturesPage.useRegionBox = checked; picturesPage.schedulePreview(true) } }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            enabled: picturesPage.mattingMode !== "none" || picturesPage.useRegionBox || imageService.strokeCount > 0
                            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.pptOverlay")); color: theme.textColor; font.pixelSize: 13 }
                            AppSwitch { checked: picturesPage.showPptOverlay; onToggled: { picturesPage.showPptOverlay = checked; picturesPage.schedulePreview(false) } }
                        }

                        Flow {
                            Layout.fillWidth: true; spacing: 6
                            PillButton { iconName: "paint-brush"; text: (i18n.locale, i18n.tr("pictures.brushKeep")); active: picturesPage.canvasTool === "keepBrush"; horizontalPadding: 10; verticalPadding: 5; onClicked: picturesPage.canvasTool = (picturesPage.canvasTool === "keepBrush") ? "none" : "keepBrush" }
                            PillButton { iconName: "eraser"; text: (i18n.locale, i18n.tr("pictures.brushRemove")); active: picturesPage.canvasTool === "removeBrush"; horizontalPadding: 10; verticalPadding: 5; onClicked: picturesPage.canvasTool = (picturesPage.canvasTool === "removeBrush") ? "none" : "removeBrush" }
                            PillButton { iconName: "undo"; enabled: imageService.strokeCount > 0; text: (i18n.locale, i18n.tr("pictures.undoStroke")); horizontalPadding: 10; verticalPadding: 5; onClicked: { imageService.undoStroke(); picturesPage.schedulePreview(true) } }
                            PillButton { iconName: "trash"; enabled: imageService.strokeCount > 0; text: (i18n.locale, i18n.tr("pictures.clearStrokes")); horizontalPadding: 10; verticalPadding: 5; onClicked: { imageService.clearStrokes(); picturesPage.schedulePreview(true) } }
                        }

                        RowLayout {
                            Layout.fillWidth: true; spacing: 6
                            PillButton {
                                Layout.fillWidth: true
                                iconName: "magic"
                                text: (i18n.locale, i18n.tr("pictures.brushModeSmart"))
                                active: picturesPage.brushSmartMode
                                horizontalPadding: 8; verticalPadding: 4
                                onClicked: picturesPage.brushSmartMode = true
                            }
                            PillButton {
                                Layout.fillWidth: true
                                iconName: "paint-brush"
                                text: (i18n.locale, i18n.tr("pictures.brushModeExact"))
                                active: !picturesPage.brushSmartMode
                                horizontalPadding: 8; verticalPadding: 4
                                onClicked: picturesPage.brushSmartMode = false
                            }
                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.brushMode")) }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.brushSize")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.brushSizePx + " px"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 4; to: 120; stepSize: 1; value: picturesPage.brushSizePx; onMoved: picturesPage.brushSizePx = Math.round(value) }
                        }

                        ColumnLayout {
                            visible: picturesPage.brushSmartMode
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.brushSensitivity")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.brushSensitivity + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 10; to: 100; stepSize: 1; value: picturesPage.brushSensitivity; onMoved: picturesPage.brushSensitivity = Math.round(value) }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: (i18n.locale, i18n.tr("pictures.brushHint"))
                            color: theme.mutedTextColor
                            font.pixelSize: 11
                        }

                        RowLayout {
                            Layout.fillWidth: true; spacing: 8
                            Label { text: (i18n.locale, i18n.tr("pictures.keyColor")); color: theme.mutedTextColor; font.pixelSize: 12 }
                            Rectangle {
                                Layout.preferredWidth: 24; Layout.preferredHeight: 24; radius: 6
                                color: picturesPage.keyColor; border.width: 1; border.color: theme.borderColor
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: { picturesPage.colorPickerTarget = "keyColor"; imgColorPicker.openWithColor(picturesPage.keyColor) }
                                }
                            }
                            Item { Layout.fillWidth: true }
                            PillButton { iconName: "eye-dropper"; text: (i18n.locale, i18n.tr("pictures.eyedropper")); active: picturesPage.canvasTool === "eyedropper"; horizontalPadding: 9; verticalPadding: 4; onClicked: picturesPage.canvasTool = (picturesPage.canvasTool === "eyedropper") ? "none" : "eyedropper" }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.tolerance")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.tolerance")) }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.mattingTolerance; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: picturesPage.mattingTolerance; onMoved: { picturesPage.mattingTolerance = Math.round(value); picturesPage.schedulePreview(true) } }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.feather")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.feather")) }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.mattingFeather; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 0; to: 40; stepSize: 1; value: picturesPage.mattingFeather; onMoved: { picturesPage.mattingFeather = Math.round(value); picturesPage.schedulePreview(true) } }
                        }
                        }
                    }

                    // --- TAB 4: DEDICATED FILTERS (with Custom ColorPickerPopup for Tint!) ---
                    ColumnLayout {
                        visible: picturesPage.inspectorTab === 3
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                        spacing: 14

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 6
                            Label { text: (i18n.locale, i18n.tr("pictures.filterPresets")); color: theme.mutedTextColor; font.pixelSize: 12 }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                Repeater {
                                    model: picturesPage.presetFilterList
                                    delegate: PillButton {
                                        text: modelData.label
                                        active: picturesPage.filterPreset === modelData.id
                                        horizontalPadding: 10; verticalPadding: 5
                                        onClicked: { picturesPage.filterPreset = modelData.id; picturesPage.schedulePreview(true) }
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.blur")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.blurRadius; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 0; to: 20; stepSize: 1; value: picturesPage.blurRadius; onMoved: { picturesPage.blurRadius = Math.round(value); picturesPage.schedulePreview(true) } }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 8
                                enabled: picturesPage.blurRadius > 0
                                Label { text: (i18n.locale, i18n.tr("common.blurAlgo")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                AppComboBox {
                                    Layout.fillWidth: true
                                    textRole: "label"
                                    model: [
                                        { id: "gaussian", label: (i18n.locale, i18n.tr("blurAlgo.gaussian")) },
                                        { id: "box", label: (i18n.locale, i18n.tr("blurAlgo.box")) },
                                        { id: "motion", label: (i18n.locale, i18n.tr("blurAlgo.motion")) }
                                    ]
                                    currentIndex: picturesPage.blurAlgo === "box" ? 1 : (picturesPage.blurAlgo === "motion" ? 2 : 0)
                                    onActivated: (idx) => {
                                        picturesPage.blurAlgo = model[idx].id
                                        picturesPage.schedulePreview(true)
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.sharpen")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.sharpen + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: picturesPage.sharpen; onMoved: { picturesPage.sharpen = Math.round(value); picturesPage.schedulePreview(true) } }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 6
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label { text: (i18n.locale, i18n.tr("pictures.tint")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Rectangle {
                                    Layout.preferredWidth: 24; Layout.preferredHeight: 24; radius: 7
                                    color: picturesPage.tintColor
                                    border.width: 1; border.color: theme.borderColor
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: { picturesPage.colorPickerTarget = "tint"; imgColorPicker.openWithColor(picturesPage.tintColor) }
                                    }
                                }
                                PillButton {
                                    iconName: "palette"
                                    text: (i18n.locale, i18n.tr("common.customColor"))
                                    verticalPadding: 4; horizontalPadding: 9
                                    onClicked: { picturesPage.colorPickerTarget = "tint"; imgColorPicker.openWithColor(picturesPage.tintColor) }
                                }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.tintStrength + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: picturesPage.tintStrength; onMoved: { picturesPage.tintStrength = Math.round(value); picturesPage.schedulePreview(true) } }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.vignette")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.vignette + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: picturesPage.vignette; onMoved: { picturesPage.vignette = Math.round(value); picturesPage.schedulePreview(true) } }
                        }
                    }

                    // --- TAB 5: COLOR ADJUSTMENTS ---
                    ColumnLayout {
                        visible: picturesPage.inspectorTab === 4
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                        spacing: 14

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.brightness")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.brightness; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: picturesPage.brightness; onMoved: { picturesPage.brightness = Math.round(value); picturesPage.schedulePreview(true) } }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.contrast")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.contrast; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: picturesPage.contrast; onMoved: { picturesPage.contrast = Math.round(value); picturesPage.schedulePreview(true) } }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.saturation")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.saturation; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: picturesPage.saturation; onMoved: { picturesPage.saturation = Math.round(value); picturesPage.schedulePreview(true) } }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: (i18n.locale, i18n.tr("pictures.hue")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Label { text: picturesPage.hueShift + "°"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            }
                            AppSlider { Layout.fillWidth: true; from: -180; to: 180; stepSize: 1; value: picturesPage.hueShift; onMoved: { picturesPage.hueShift = Math.round(value); picturesPage.schedulePreview(true) } }
                        }
                    }

                    Item { Layout.preferredHeight: 10 }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            // Pinned Export Footer
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 14
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true; spacing: 6
                    AppTextField {
                        Layout.fillWidth: true
                        text: picturesPage.batchMode ? picturesPage.batchOutputDir : picturesPage.stripPathExt(picturesPage.outputPath)
                        placeholderText: picturesPage.batchMode
                                         ? (i18n.locale, i18n.tr("batch.sameAsSource"))
                                         : (i18n.locale, i18n.tr("convert.outputPlaceholder"))
                        onTextEdited: {
                            if (picturesPage.batchMode) picturesPage.batchOutputDir = text
                            else picturesPage.applyOutputStem(text)
                        }
                    }
                    Rectangle {
                        visible: !picturesPage.batchMode
                        radius: 8
                        color: theme.subtleColor
                        border.width: 1
                        border.color: theme.borderColor
                        implicitWidth: picExtBadge.implicitWidth + 14
                        implicitHeight: 34
                        Label {
                            id: picExtBadge
                            anchors.centerIn: parent
                            text: "." + picturesPage.currentFormat().toLowerCase()
                            color: theme.accentTextColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                    PillButton {
                        iconName: "folder-open"; horizontalPadding: 10
                        onClicked: {
                            const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr(picturesPage.batchMode ? "batch.selectOutputDir" : "convert.selectOutputDir")))
                            if (folder && folder.length > 0) {
                                if (picturesPage.batchMode) {
                                    picturesPage.batchOutputDir = folder
                                } else if (picturesPage.inputPath.length > 0) {
                                    const stem = sysfetch.baseName(picturesPage.outputPath.length > 0 ? picturesPage.outputPath : picturesPage.inputPath)
                                    picturesPage.userEditedOutputStem = true
                                    picturesPage.outputPath = sysfetch.joinPath(folder, stem + "." + picturesPage.currentFormat())
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    visible: !picturesPage.batchMode && picturesPage.lastExportedPath.length > 0 && sysfetch.pathExists(picturesPage.lastExportedPath)
                    Layout.fillWidth: true; spacing: 6
                    PillButton { Layout.fillWidth: true; verticalPadding: 5; iconName: "external-link-alt"; text: (i18n.locale, i18n.tr("common.openFile")); onClicked: sysfetch.openInDefaultApp(picturesPage.lastExportedPath) }
                    PillButton { Layout.fillWidth: true; verticalPadding: 5; iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.revealFile")); onClicked: sysfetch.revealInFileManager(picturesPage.lastExportedPath) }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Label {
                        Layout.fillWidth: true
                        text: picturesPage.exportCommand().length > 0
                              ? picturesPage.exportCommand()
                              : (i18n.locale, i18n.tr("pictures.commandPlaceholder"))
                        color: theme.mutedTextColor
                        font.family: "monospace"
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                    }
                    PillButton {
                        visible: picturesPage.exportCommand().length > 0
                        iconName: picturesPage.commandCopied ? "check" : "copy"
                        text: picturesPage.commandCopied
                              ? (i18n.locale, i18n.tr("common.copied"))
                              : (i18n.locale, i18n.tr("common.copyCommand"))
                        verticalPadding: 5
                        onClicked: {
                            sysfetch.copyToClipboard(picturesPage.exportCommand())
                            picturesPage.commandCopied = true
                            commandCopyTimer.restart()
                        }
                    }
                }

                PillButton {
                    Layout.fillWidth: true
                    primary: true
                    enabled: picturesPage.batchMode
                             ? picturesPage.batchFiles.length > 0
                             : (picturesPage.inputPath.length > 0 && picturesPage.outputPath.length > 0)
                    iconName: picturesPage.currentFormat() === "ico" ? "icons" : "save"
                    text: picturesPage.batchMode
                          ? ((i18n.locale, i18n.tr("batch.enqueueAll")) + " (" + picturesPage.batchFiles.length + ")")
                          : (picturesPage.currentFormat() === "ico"
                             ? (i18n.locale, i18n.tr("pictures.exportIco"))
                             : (i18n.locale, i18n.tr("pictures.export")))
                    onClicked: {
                        const fmtUpper = picturesPage.currentFormat().toUpperCase()
                        if (picturesPage.batchMode) {
                            let reserved = ({})
                            for (let k = 0; k < picturesPage.batchFiles.length; k++) {
                                reserved[picturesPage.batchFiles[k].toLowerCase()] = true
                            }
                            for (let i = 0; i < picturesPage.batchFiles.length; i++) {
                                const src = picturesPage.batchFiles[i]
                                const dst = picturesPage.reserveUniqueOutputPath(picturesPage.computeBatchOutputPath(src), reserved)
                                picturesPage.enqueueImageExport(
                                    sysfetch.fileName(src) + " → " + fmtUpper,
                                    src,
                                    dst,
                                    picturesPage.buildBatchOptions(src, dst)
                                )
                            }
                        } else {
                            picturesPage.enqueueImageExport(
                                sysfetch.fileName(picturesPage.inputPath) + " → " + fmtUpper,
                                picturesPage.inputPath,
                                picturesPage.outputPath,
                                picturesPage.buildOptions()
                            )
                        }
                    }
                }
            }
        }
    }
}
