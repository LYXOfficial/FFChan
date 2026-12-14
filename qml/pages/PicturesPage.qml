import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/ScaleAlgoLabels.js" as ScaleAlgoLabels
import "pictures"
import "pictures/PicturesViewMath.js" as PicturesViewMath
import "pictures/PicturesOptions.js" as PicturesOptions
import "pictures/PicturesFiles.js" as PicturesFiles

RowLayout {
    id: picturesPage
    spacing: 0

    property var confirmDialog: null
    signal convertToVideo(string path)

    // 6 clean tabs: 0=Format, 1=Crop&Rotate, 2=Matting, 3=Filters, 4=Color, 5=EXIF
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
            out.push({ id: item.id, label: key.length > 0 ? (i18n.locale, i18n.tr(key)) : item.label })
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
    // EXIF editor state ("preserve", "edit", "clear")
    property string exifMode: "preserve"
    property bool exifOnlyDirty: false
    property var origExifFields: ({})
    property var batchExifEdits: ({})
    property string exifMake: ""
    property string exifModel: ""
    property string exifLensModel: ""
    property string exifDateTime: ""
    property string exifDateTimeDigitized: ""
    property string exifDateTimeModified: ""
    property string exifExposureTime: ""
    property string exifFNumber: ""
    property string exifIso: ""
    property string exifFocalLength: ""
    property string exifArtist: ""
    property string exifCopyright: ""
    property string exifDescription: ""
    property string exifUserComment: ""
    property string exifSoftware: ""
    property int exifOrientation: 0
    property string exifGpsLat: ""
    property string exifGpsLon: ""
    property string exifGpsAlt: ""
    property var exifRawEdits: ({})
    property var exifCustomTags: []
    property int exifSyncRevision: 0

    // Lossless image stream copy mode (no pixel re-encoding; locks format, compression, scale & all pixel edits)
    property bool losslessCopyStream: false
    property int preLosslessFormatIndex: -1
    readonly property bool canLosslessCopyStream: {
        if (inputPath.length === 0) return false
        const okExts = ["jpg", "jpeg", "png", "webp", "tif", "tiff"]
        if (batchMode) {
            if (batchFiles.length === 0) return false
            for (let i = 0; i < batchFiles.length; i++) {
                const e = sysfetch.fileExtension(batchFiles[i]).toLowerCase()
                if (okExts.indexOf(e) === -1) return false
            }
            return true
        }
        const ext = sysfetch.fileExtension(inputPath).toLowerCase()
        return okExts.indexOf(ext) !== -1
    }
    onCanLosslessCopyStreamChanged: {
        if (!canLosslessCopyStream && losslessCopyStream) {
            losslessCopyStream = false
        }
    }
    onLosslessCopyStreamChanged: {
        if (losslessCopyStream) {
            if (preLosslessFormatIndex < 0) {
                preLosslessFormatIndex = formatIndex
            }
            if (inputPath.length > 0) {
                let ext = sysfetch.fileExtension(inputPath).toLowerCase()
                if (ext === "jpeg") ext = "jpg"
                if (ext === "tif") ext = "tiff"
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

    readonly property bool inputSupportsExif: {
        if (inputPath.length === 0) return false
        const info = imageService.exifInfo || ({})
        if (info.hasExif === true) return true
        const ext = sysfetch.fileExtension(inputPath).toLowerCase()
        return ["jpg", "jpeg", "png", "webp", "tif", "tiff", "avif", "avifs", "heic", "heif", "hif", "jxl"].indexOf(ext) !== -1
    }
    readonly property bool outputSupportsExif: {
        const fmt = currentFormat().toLowerCase()
        return ["jpg", "jpeg", "png", "webp", "tiff", "tif"].indexOf(fmt) !== -1
    }
    readonly property bool exifTabSupported: inputPath.length > 0 && (inputSupportsExif || outputSupportsExif)
    readonly property bool exifWritable: inputPath.length > 0 && (losslessCopyStream ? canLosslessCopyStream : outputSupportsExif)
    onExifTabSupportedChanged: {
        if (!exifTabSupported && inspectorTab === 5) {
            inspectorTab = 0
        }
    }
    property int avifSpeed: 6
    property int avifBitDepth: 8
    property string tiffCompression: "deflate"
    property bool tgaRle: true
    property bool jp2Lossless: false
    property string exrCompression: "zip1"

    // ColorPicker target tag: "tint", "keyColor", "alphaFill"
    property string colorPickerTarget: ""

    // --- Split wiring -------------------------------------------------------
    // Context singletons and the moved widgets the extracted page blocks need.
    // `.js` modules cannot see QML context properties, so they go through these.
    readonly property var imageServiceRef: imageService
    readonly property var sysfetchRef: sysfetch
    readonly property var taskQueueRef: taskQueue
    // Geometry sources the page math used to read straight from the old ids.
    readonly property var singleViewport: canvasPane.viewport
    readonly property var previewFrame: canvasPane.frame
    readonly property var widthField: inspector.widthFieldItem
    readonly property var heightField: inspector.heightFieldItem
    readonly property var qualitySlider: inspector.qualitySliderItem
    readonly property var scaleAlgoBox: inspector.scaleAlgoBoxItem
    readonly property string currentScaleAlgoId: {
        const idx = scaleAlgoBox ? scaleAlgoBox.currentIndex : -1
        const opt = (idx >= 0 && idx < scaleAlgoOptions.length) ? scaleAlgoOptions[idx] : null
        return opt ? opt.id : "lanczos"
    }

    // Export format helpers / option assembly / file loading all live in the
    // .js modules now; these one-line forwarders keep the exact same QML API
    // (name, argument count and return value) as before the split.
    function currentFormat() { return PicturesOptions.currentFormat(picturesPage) }
    function supportsAnimatedFormat() { return PicturesOptions.supportsAnimatedFormat(picturesPage) }
    function isNonAlphaFormat() { return PicturesOptions.isNonAlphaFormat(picturesPage) }
    function buildOptions() { return PicturesOptions.buildOptions(picturesPage) }
    function exportCommand() { return PicturesOptions.exportCommand(picturesPage) }
    function buildBatchOptions(srcPath, dstPath) { return PicturesOptions.buildBatchOptions(picturesPage, srcPath, dstPath) }
    function enqueueImageExport(title, srcPath, dstPath, opts) { PicturesOptions.enqueueImageExport(picturesPage, title, srcPath, dstPath, opts) }

    function computeFitScale(viewW, viewH) { return PicturesViewMath.computeFitScale(picturesPage, viewW, viewH) }
    function currentBrushRadiusNorm() { return PicturesViewMath.currentBrushRadiusNorm(picturesPage) }
    function currentBrushDisplayDiameter() { return PicturesViewMath.currentBrushDisplayDiameter(picturesPage) }
    function mapToSourceNorm(nx, ny) { return PicturesViewMath.mapToSourceNorm(picturesPage, nx, ny) }
    function handleCanvasWheel(wheel) { PicturesViewMath.handleCanvasWheel(picturesPage, wheel) }
    function resetViewToFit() { PicturesViewMath.resetViewToFit(picturesPage) }
    function setZoom(newScale) { PicturesViewMath.setZoom(picturesPage, newScale) }
    function selectedScaleAlgoId() { return PicturesViewMath.selectedScaleAlgoId(picturesPage) }
    function addIcoSize(sz) { PicturesViewMath.addIcoSize(picturesPage, sz) }
    function removeIcoSize(sz) { PicturesViewMath.removeIcoSize(picturesPage, sz) }
    function applyCropRatio(ratio) { PicturesViewMath.applyCropRatio(picturesPage, ratio) }
    function effectivePostCropWidth() { return PicturesViewMath.effectivePostCropWidth(picturesPage) }
    function effectivePostCropHeight() { return PicturesViewMath.effectivePostCropHeight(picturesPage) }
    function effectiveWholeRotateDeg() { return PicturesViewMath.effectiveWholeRotateDeg(picturesPage) }
    function stepQuarterRotation(delta) { PicturesViewMath.stepQuarterRotation(picturesPage, delta) }
    function rotatedSizeFor(w, h, deg, scaleToFit, cropOverflow) { return PicturesViewMath.rotatedSizeFor(picturesPage, w, h, deg, scaleToFit, cropOverflow) }
    function effectiveBaseWidth() { return PicturesViewMath.effectiveBaseWidth(picturesPage) }
    function effectiveBaseHeight() { return PicturesViewMath.effectiveBaseHeight(picturesPage) }
    function syncExportSizeToCrop() { PicturesViewMath.syncExportSizeToCrop(picturesPage) }

    function formatFileSize(bytes) { return PicturesFiles.formatFileSize(picturesPage, bytes) }
    function previewBatchItem(idx) { return PicturesFiles.previewBatchItem(picturesPage, idx) }
    function loadInputFile(path, preserveParams) { return PicturesFiles.loadInputFile(picturesPage, path, preserveParams) }
    function loadInputFiles(paths, append) { return PicturesFiles.loadInputFiles(picturesPage, paths, append) }
    function removeBatchItem(idx) { return PicturesFiles.removeBatchItem(picturesPage, idx) }
    function reserveUniqueOutputPath(candidate, reserved) { return PicturesFiles.reserveUniqueOutputPath(picturesPage, candidate, reserved) }
    function computeBatchOutputPath(srcPath) { return PicturesFiles.computeBatchOutputPath(picturesPage, srcPath) }
    function clearLoadedFile() { return PicturesFiles.clearLoadedFile(picturesPage) }
    function selectFormat(ext) { return PicturesFiles.selectFormat(picturesPage, ext) }
    function stripPathExt(fullPath) { return PicturesFiles.stripPathExt(picturesPage, fullPath) }
    function applyOutputStem(stemText) { return PicturesFiles.applyOutputStem(picturesPage, stemText) }
    function updateOutputSuggestion() { return PicturesFiles.updateOutputSuggestion(picturesPage) }
    function resetEdits(doPreview) { return PicturesFiles.resetEdits(picturesPage, doPreview) }

    // Deferred second fit (was `Qt.callLater(resetViewToFit)` inside the page).
    function deferResetViewToFit() { Qt.callLater(picturesPage.resetViewToFit) }

    // Shared color picker entry point for the extracted cards.
    function openColorPicker(target, color) {
        picturesPage.colorPickerTarget = target
        imgColorPicker.openWithColor(color)
    }

    // Footer "command copied" badge timer (the Timer lives in PicturesGlue.qml).
    function restartCommandCopyTimer() { pageGlue.commandCopyTimer.restart() }

    function exifFieldValueFor(fieldKey) {
        switch (fieldKey) {
        case "make": return exifMake
        case "model": return exifModel
        case "lensModel": return exifLensModel
        case "dateTimeOriginal": return exifDateTime
        case "dateTimeDigitized": return exifDateTimeDigitized
        case "dateTime": return exifDateTimeModified
        case "exposureTime": return exifExposureTime
        case "fNumber": return exifFNumber
        case "iso": return exifIso
        case "focalLength": return exifFocalLength
        case "artist": return exifArtist
        case "copyright": return exifCopyright
        case "description": return exifDescription
        case "userComment": return exifUserComment
        case "software": return exifSoftware
        case "orientation": return exifOrientation
        case "gpsLatitude": return exifGpsLat
        case "gpsLongitude": return exifGpsLon
        case "gpsAltitude": return exifGpsAlt
        default: return ""
        }
    }

    function applyExifPropValue(fieldKey, val) {
        switch (fieldKey) {
        case "make": exifMake = String(val || ""); break
        case "model": exifModel = String(val || ""); break
        case "lensModel": exifLensModel = String(val || ""); break
        case "dateTimeOriginal": exifDateTime = String(val || ""); break
        case "dateTimeDigitized": exifDateTimeDigitized = String(val || ""); break
        case "dateTime": exifDateTimeModified = String(val || ""); break
        case "exposureTime": exifExposureTime = String(val || ""); break
        case "fNumber": exifFNumber = String(val || ""); break
        case "iso": exifIso = String(val || ""); break
        case "focalLength": exifFocalLength = String(val || ""); break
        case "artist": exifArtist = String(val || ""); break
        case "copyright": exifCopyright = String(val || ""); break
        case "description": exifDescription = String(val || ""); break
        case "userComment": exifUserComment = String(val || ""); break
        case "software": exifSoftware = String(val || ""); break
        case "orientation": exifOrientation = Number(val || 0); break
        case "gpsLatitude": exifGpsLat = String(val || ""); break
        case "gpsLongitude": exifGpsLon = String(val || ""); break
        case "gpsAltitude": exifGpsAlt = String(val || ""); break
        }
    }

    readonly property var exifStructuredKeys: [
        "make", "model", "lensModel",
        "dateTimeOriginal", "dateTimeDigitized", "dateTime",
        "exposureTime", "fNumber", "iso", "focalLength",
        "artist", "copyright", "description", "userComment",
        "software", "orientation",
        "gpsLatitude", "gpsLongitude", "gpsAltitude"
    ]

    function origExifFieldValue(fieldKey) {
        if (fieldKey === "orientation") return Number(origExifFields.orientation || 0)
        return String(origExifFields[fieldKey] || "")
    }

    function isExifFieldDirty(fieldKey) {
        if (exifMode === "clear") return true
        if (batchMode) return Object.prototype.hasOwnProperty.call(batchExifEdits, fieldKey)
        return exifFieldValueFor(fieldKey) !== origExifFieldValue(fieldKey)
    }

    function hasAnyExifEdits() {
        if (Object.keys(exifRawEdits).length > 0 || exifCustomTags.length > 0) return true
        if (batchMode) return Object.keys(batchExifEdits).length > 0
        for (let i = 0; i < exifStructuredKeys.length; i++) {
            const k = exifStructuredKeys[i]
            if (exifFieldValueFor(k) !== origExifFieldValue(k)) return true
        }
        return false
    }

    function recomputeExifMode() {
        if (hasAnyExifEdits()) {
            if (!hasUnsavedChanges && inputPath.length > 0) exifOnlyDirty = true
            exifMode = "edit"
            if (inputPath.length > 0) hasUnsavedChanges = true
        } else {
            exifMode = "preserve"
            if (exifOnlyDirty) {
                hasUnsavedChanges = false
                exifOnlyDirty = false
            }
        }
    }

    function setExifField(fieldKey, val) {
        const normalized = (fieldKey === "orientation") ? Number(val || 0) : String(val || "")
        applyExifPropValue(fieldKey, normalized)
        if (batchMode) {
            let next = Object.assign({}, batchExifEdits)
            next[fieldKey] = normalized
            batchExifEdits = next
        }
        recomputeExifMode()
    }

    function resetExifField(fieldKey) {
        applyExifPropValue(fieldKey, origExifFieldValue(fieldKey))
        if (batchMode && Object.prototype.hasOwnProperty.call(batchExifEdits, fieldKey)) {
            let next = Object.assign({}, batchExifEdits)
            delete next[fieldKey]
            batchExifEdits = next
        }
        recomputeExifMode()
    }

    function syncExifFromService(preserveBatchEdits) {
        const info = imageService.exifInfo || ({})
        const f = info.fields || ({})
        origExifFields = ({
            make: f.make || "",
            model: f.model || "",
            lensModel: f.lensModel || "",
            dateTimeOriginal: f.dateTimeOriginal || "",
            dateTimeDigitized: f.dateTimeDigitized || "",
            dateTime: f.dateTime || "",
            exposureTime: f.exposureTime || "",
            fNumber: f.fNumber || "",
            iso: f.iso || "",
            focalLength: f.focalLength || "",
            artist: f.artist || "",
            copyright: f.copyright || "",
            description: f.description || "",
            userComment: f.userComment || "",
            software: f.software || "",
            orientation: Number(f.orientation || 0),
            gpsLatitude: f.gpsLatitude || "",
            gpsLongitude: f.gpsLongitude || "",
            gpsAltitude: f.gpsAltitude || ""
        })
        if (preserveBatchEdits === true && batchMode) {
            for (let i = 0; i < exifStructuredKeys.length; i++) {
                const k = exifStructuredKeys[i]
                if (exifMode === "clear") {
                    applyExifPropValue(k, k === "orientation" ? 0 : "")
                } else if (Object.prototype.hasOwnProperty.call(batchExifEdits, k)) {
                    applyExifPropValue(k, batchExifEdits[k])
                } else {
                    applyExifPropValue(k, origExifFieldValue(k))
                }
            }
            exifSyncRevision = exifSyncRevision + 1
            return
        }
        for (let i = 0; i < exifStructuredKeys.length; i++) {
            const k = exifStructuredKeys[i]
            applyExifPropValue(k, origExifFieldValue(k))
        }
        batchExifEdits = ({})
        exifRawEdits = ({})
        exifCustomTags = []
        exifSyncRevision = exifSyncRevision + 1
        exifMode = "preserve"
        if (exifOnlyDirty) {
            hasUnsavedChanges = false
            exifOnlyDirty = false
        }
    }

    function setExifRawEdit(ifd, tagHex, type, value, removed) {
        const key = (ifd || "IFD0") + ":" + (tagHex || "")
        if (key.length <= 1) return
        let next = Object.assign({}, exifRawEdits)
        if (removed !== true) {
            const all = (imageService.exifInfo && imageService.exifInfo.allTags) ? imageService.exifInfo.allTags : []
            for (let i = 0; i < all.length; i++) {
                const row = all[i]
                const rk = (row.ifd || "IFD0") + ":" + (row.tagHex || "")
                if (rk === key) {
                    const origRaw = String(row.rawValue !== undefined ? row.rawValue : (row.value || ""))
                    if (String(value || "") === origRaw) {
                        delete next[key]
                        exifRawEdits = next
                        recomputeExifMode()
                        return
                    }
                    break
                }
            }
        }
        next[key] = {
            ifd: ifd || "IFD0",
            tagHex: tagHex || "",
            type: type || "ASCII",
            value: value || "",
            removed: removed === true
        }
        exifRawEdits = next
        recomputeExifMode()
    }

    function restoreExifRawEdit(rowKey) {
        if (!rowKey || !exifRawEdits[rowKey]) return
        let next = Object.assign({}, exifRawEdits)
        delete next[rowKey]
        exifRawEdits = next
        exifSyncRevision = exifSyncRevision + 1
        recomputeExifMode()
    }

    function resetAllExifRawEdits() {
        exifRawEdits = ({})
        exifCustomTags = []
        exifSyncRevision = exifSyncRevision + 1
        recomputeExifMode()
    }

    function addExifCustomTag(ifd, tagSpec, type, value) {
        const t = String(tagSpec || "").trim()
        const v = String(value || "").trim()
        if (t.length === 0) return false
        const targetIfd = ifd || "IFD0"
        const targetType = type || "ASCII"
        let next = exifCustomTags.slice()
        for (let i = 0; i < next.length; i++) {
            if (next[i].ifd === targetIfd && next[i].tagHex.toLowerCase() === t.toLowerCase()) {
                next[i] = { ifd: targetIfd, tagHex: t, type: targetType, value: v }
                exifCustomTags = next
                recomputeExifMode()
                return true
            }
        }
        next.push({ ifd: targetIfd, tagHex: t, type: targetType, value: v })
        exifCustomTags = next
        recomputeExifMode()
        return true
    }

    function updateExifCustomTagValue(idx, value) {
        if (idx < 0 || idx >= exifCustomTags.length) return
        exifCustomTags[idx].value = value
        recomputeExifMode()
    }

    function removeExifCustomTag(idx) {
        if (idx < 0 || idx >= exifCustomTags.length) return
        let next = exifCustomTags.slice()
        next.splice(idx, 1)
        exifCustomTags = next
        recomputeExifMode()
    }

    function buildExifRawEditsList() {
        let out = []
        const keys = Object.keys(exifRawEdits)
        for (let i = 0; i < keys.length; i++) {
            const e = exifRawEdits[keys[i]]
            if (e) {
                out.push({
                    ifd: e.ifd,
                    tagHex: e.tagHex,
                    type: e.type,
                    value: e.value || "",
                    removed: e.removed === true
                })
            }
        }
        for (let j = 0; j < exifCustomTags.length; j++) {
            const c = exifCustomTags[j]
            if (c && c.tagHex) {
                out.push({
                    ifd: c.ifd || "IFD0",
                    tagHex: c.tagHex,
                    type: c.type || "ASCII",
                    value: c.value || "",
                    removed: false
                })
            }
        }
        return out
    }

    function buildExifFieldsMap() {
        let out = {}
        if (batchMode) {
            const keys = Object.keys(batchExifEdits)
            for (let i = 0; i < keys.length; i++) {
                const k = keys[i]
                out[k] = batchExifEdits[k]
            }
            if (Object.prototype.hasOwnProperty.call(batchExifEdits, "software") &&
                String(batchExifEdits.software || "").trim().length === 0) {
                out.softwareCleared = true
            }
        } else {
            for (let i = 0; i < exifStructuredKeys.length; i++) {
                const k = exifStructuredKeys[i]
                const cur = exifFieldValueFor(k)
                if (cur !== origExifFieldValue(k)) {
                    out[k] = cur
                }
            }
            if (exifSoftware.trim().length === 0 && (origExifFields.software || "").trim().length > 0) {
                out.softwareCleared = true
            }
        }
        out.rawEdits = buildExifRawEditsList()
        return out
    }

    function markExifEdited() {
        recomputeExifMode()
    }

    function clearGpsFields() {
        exifGpsLat = ""
        exifGpsLon = ""
        exifGpsAlt = ""
        if (batchMode) {
            let next = Object.assign({}, batchExifEdits)
            next.gpsLatitude = ""
            next.gpsLongitude = ""
            next.gpsAltitude = ""
            batchExifEdits = next
        }
        recomputeExifMode()
    }

    function clearAllExifFields() {
        for (let i = 0; i < exifStructuredKeys.length; i++) {
            const k = exifStructuredKeys[i]
            applyExifPropValue(k, k === "orientation" ? 0 : "")
        }
        batchExifEdits = ({})
        exifRawEdits = ({})
        exifCustomTags = []
        exifSyncRevision = exifSyncRevision + 1
        if (!hasUnsavedChanges && inputPath.length > 0) exifOnlyDirty = true
        exifMode = "clear"
        if (inputPath.length > 0) hasUnsavedChanges = true
    }

    // Alpha replacement only matters when the exported picture can actually
    // contain transparency. An opaque photo going to JPG/BMP hides the whole
    // section; matting, rounded corners or a free rotation can introduce
    // transparency later, so the section comes back as soon as it is needed.
    readonly property bool outputMayHaveTransparency:
        imageService.sourceHasAlphaPixels
        || mattingMode !== "none"
        || cornerRadius > 0
        || ((rotateDeg % 90) !== 0)
        || (cropEnabled && !batchMode && (cropAngle % 360) !== 0)

    readonly property var previewSizeInfo: PicturesViewMath.computePreviewSizeInfo(picturesPage)
    readonly property int stageImgW: previewSizeInfo.w
    readonly property int stageImgH: previewSizeInfo.h

    onStageImgWChanged: if (autoFit && singleViewport.width > 40 && singleViewport.height > 40) zoomScale = computeFitScale(singleViewport.width, singleViewport.height)
    onStageImgHChanged: if (autoFit && singleViewport.width > 40 && singleViewport.height > 40) zoomScale = computeFitScale(singleViewport.width, singleViewport.height)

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

    // The debounce timer itself lives in PicturesGlue.qml; the immediate /
    // debounced refresh entry points stay here (they are tiny).
    function refreshPreviewImmediate() {
        if (inputPath.length > 0) {
            pageGlue.previewDebounce.stop()
            imageService.updatePreview(buildOptions())
        }
    }

    function schedulePreview(markDirty) {
        if (markDirty !== false && inputPath.length > 0) {
            hasUnsavedChanges = true
            exifOnlyDirty = false
        }
        if (inputPath.length > 0) pageGlue.previewDebounce.restart()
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
        if (largeImageMode && inspectorTab !== 0 && !(inspectorTab === 5 && exifTabSupported)) {
            inspectorTab = 0
            return
        }
        if (losslessCopyStream && inspectorTab !== 0 && inspectorTab !== 5) {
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


    // Non-visual glue (shortcuts / taskQueue hook / timers) and the shared popup.
    PicturesGlue {
        id: pageGlue
        page: picturesPage
    }

    Component.onCompleted: {
        if (imageService.sourcePath.length > 0) {
            syncExifFromService()
        }
    }

    PicturesColorPicker {
        id: imgColorPicker
        page: picturesPage
    }

    // ================= LEFT: INTERACTIVE ZOOM/PAN CANVAS =================
    PicturesCanvasPane {
        id: canvasPane
        page: picturesPage
        Layout.fillWidth: true
        Layout.fillHeight: true
    }

    Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

    // ================= RIGHT: 6-TAB PRO IMAGE INSPECTOR =================
    PicturesInspector {
        id: inspector
        page: picturesPage
        Layout.preferredWidth: 360
        Layout.fillHeight: true
    }
}
