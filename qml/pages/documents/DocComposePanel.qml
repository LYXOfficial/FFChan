import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "../../components"
import "DocComposeLogic.js" as ComposeLogic

// One compose tab: ordered input list on the left, paper / placement options and
// the export footer on the right. |mode| selects the pipeline:
// "images-to-pdf" (one image per page) or "matrix-handout" (rows x cols grid).
RowLayout {
    id: root
    spacing: 0

    property string mode: "images-to-pdf"
    readonly property var docServiceRef: docService
    readonly property var sysfetchRef: sysfetch
    readonly property var taskQueueRef: taskQueue
    readonly property bool isMatrix: mode === "matrix-handout"

    property var files: []
    property string outputPath: ""
    property bool userEditedStem: false
    property string lastExportedPath: ""
    // Non-image files skipped by the last add on the "images to PDF" tab.
    property int noticeCount: 0

    // Paper & page
    property string paper: "a4"
    property int customWidthMm: 210
    property int customHeightMm: 297
    property string orientation: "auto"
    property int marginMm: 10
    property bool pageNumbers: false
    property string headerText: ""

    // Image placement. Named rotationDeg on purpose: a plain `rotation`
    // property would shadow Item.rotation (Qt logs "overrides a member of the
    // base object" on startup and silently rotates the whole panel).
    property string fit: "contain"
    property bool upscale: true
    property bool uniformScale: false
    property int rotationDeg: 0
    property bool autoRotate: false
    property bool trimWhite: false
    property int trimThreshold: 245
    property int dpi: 300
    property int maxDpi: 300

    // Matrix grid
    property int cols: 2
    property int rows: 2
    property string order: "row"
    property int gapMm: 4
    property bool cellBorder: false
    property string labels: "none"

    // Live sheet preview state (driven by DocComposeFiles -> DocComposePreview)
    property int previewSheetIndex: 0
    property int previewSheetCount: 0
    property string previewImageUrl: ""
    property string previewError: ""
    property string previewPaperLabel: ""
    property bool previewLandscape: false
    property int previewCols: 2
    property int previewRows: 2
    property int previewTotalCells: 0
    property bool previewLoading: false
    property real previewZoom: 1.0
    property real previewPanX: 0
    property real previewPanY: 0
    property int previewViewportPx: 0

    function resetPreviewView() {
        previewZoom = 1.0
        previewPanX = 0
        previewPanY = 0
    }

    readonly property string previewMetaText: {
        const uiLocale = i18n.locale
        void uiLocale
        if (files.length === 0 || previewSheetCount <= 0)
            return ""
        const orient = previewPaperLabel === i18n.tr("docs.compose.paperImage")
                       ? ""
                       : (" · " + (previewLandscape
                                   ? i18n.tr("docs.compose.orientationLandscape")
                                   : i18n.tr("docs.compose.orientationPortrait")))
        if (!isMatrix)
            return previewPaperLabel + orient
        return previewPaperLabel + orient + " · " + previewCols + "×" + previewRows
               + " · " + i18n.tr("docs.compose.previewCells").arg(previewTotalCells)
    }

    Timer {
        id: previewDebounce
        interval: 90
        repeat: false
        onTriggered: root.requestPreviewNow()
    }

    function schedulePreview(resetPage) {
        if (resetPage)
            previewSheetIndex = 0
        if (files.length === 0) {
            previewDebounce.stop()
            previewSheetCount = 0
            previewImageUrl = ""
            previewError = ""
            previewLoading = false
            resetPreviewView()
            return
        }
        previewLoading = true
        previewDebounce.restart()
    }

    function goToPreviewSheet(targetIndex) {
        const next = Math.max(0, Math.min(Math.max(0, previewSheetCount - 1), targetIndex))
        if (next === previewSheetIndex)
            return
        previewSheetIndex = next
        schedulePreview(false)
    }

    function requestPreviewNow() {
        if (files.length === 0)
            return
        previewLoading = true
        const dpr = Math.max(1.0, Number(Screen.devicePixelRatio) || 1.0)
        const zoomHint = Math.max(0.5, previewZoom * dpr)
        docServiceRef.requestComposePreview(mode, ComposeLogic.inputPaths(root),
                                            ComposeLogic.buildOptions(root), previewSheetIndex,
                                            zoomHint, previewViewportPx)
    }

    onPreviewZoomChanged: {
        if (files.length > 0)
            previewDebounce.restart()
    }
    onPreviewViewportPxChanged: {
        if (files.length > 0)
            previewDebounce.restart()
    }

    onFilesChanged: schedulePreview(false)
    onPaperChanged: schedulePreview(false)
    onCustomWidthMmChanged: schedulePreview(false)
    onCustomHeightMmChanged: schedulePreview(false)
    onOrientationChanged: schedulePreview(false)
    onMarginMmChanged: schedulePreview(false)
    onPageNumbersChanged: schedulePreview(false)
    onHeaderTextChanged: schedulePreview(false)
    onFitChanged: schedulePreview(false)
    onUpscaleChanged: schedulePreview(false)
    onUniformScaleChanged: schedulePreview(false)
    onRotationChanged: schedulePreview(false)
    onAutoRotateChanged: schedulePreview(false)
    onTrimWhiteChanged: schedulePreview(false)
    onTrimThresholdChanged: schedulePreview(false)
    onDpiChanged: schedulePreview(false)
    onColsChanged: schedulePreview(false)
    onRowsChanged: schedulePreview(false)
    onOrderChanged: schedulePreview(false)
    onGapMmChanged: schedulePreview(false)
    onCellBorderChanged: schedulePreview(false)
    onLabelsChanged: schedulePreview(false)

    Component.onCompleted: {
        // Document pages are rasterized for the grid, so the handout default is
        // the render DPI rather than the "image pixel" DPI of the PDF tab.
        if (isMatrix)
            dpi = 150
    }

    readonly property string summaryText: {
        const uiLocale = i18n.locale
        void uiLocale
        if (files.length === 0)
            return ""
        if (!isMatrix)
            return i18n.tr("docs.compose.summaryImage").arg(files.length).arg(files.length)
        const perSheet = cols * Math.max(1, rows)
        return i18n.tr("docs.compose.summaryMatrix").arg(files.length).arg(cols).arg(Math.max(1, rows)).arg(perSheet)
    }

    function addFiles(paths, append) { ComposeLogic.addFiles(root, paths, append) }
    function removeAt(idx) { ComposeLogic.removeAt(root, idx) }
    function moveItem(idx, delta) { ComposeLogic.moveItem(root, idx, delta) }
    function rotateAt(idx) { ComposeLogic.rotateAt(root, idx) }
    function clearFiles() { ComposeLogic.clearFiles(root) }
    function isImagePath(path) { return ComposeLogic.isImagePath(root, path) }
    function stripPdfExt(fullPath) { return ComposeLogic.stripPdfExt(root, fullPath) }
    function applyOutputStem(stemText) { ComposeLogic.applyOutputStem(root, stemText) }

    function browseFiles() {
        const chosen = sysfetch.openFiles(ComposeLogic.fileFilter(root),
                                         (i18n.locale, i18n.tr("docs.compose.selectFiles")))
        if (chosen && chosen.length > 0) {
            appShell.recordRecentFiles(chosen)
            root.addFiles(chosen, true)
        }
    }

    function browseOutput() {
        const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr("convert.selectOutputDir")))
        if (!folder || folder.length === 0)
            return
        const stem = sysfetch.baseName(root.outputPath.length > 0
                                       ? root.outputPath
                                       : (root.files.length > 0 ? root.files[0].path : "output"))
        root.userEditedStem = true
        root.outputPath = sysfetch.joinPath(folder, stem + ".pdf")
    }

    function enqueue() {
        if (root.files.length === 0 || root.outputPath.length === 0)
            return
        const title = (root.isMatrix ? (i18n.locale, i18n.tr("docs.compose.matrixTitle"))
                                     : (i18n.locale, i18n.tr("docs.compose.imageTitle")))
                      + " · " + root.files.length
        root.taskQueueRef.enqueueDocumentComposeTask(title, ComposeLogic.inputPaths(root), root.outputPath,
                                                     ComposeLogic.buildOptions(root))
    }

    Connections {
        target: taskQueue
        function onTaskCompleted(id, success, outPath, msg) {
            if (success && outPath.length > 0 && outPath === root.outputPath)
                root.lastExportedPath = outPath
        }
    }

    Connections {
        target: docService
        function onComposePreviewReady(readyMode, preview) {
            if (readyMode !== root.mode)
                return
            root.previewLoading = false
            root.previewSheetCount = preview.sheetCount || 0
            if (preview.sheetCount > 0 && preview.sheetIndex !== undefined)
                root.previewSheetIndex = preview.sheetIndex
            if (preview.paperLabel !== undefined)
                root.previewPaperLabel = preview.paperLabel
            if (preview.landscape !== undefined)
                root.previewLandscape = preview.landscape
            if (preview.cols !== undefined)
                root.previewCols = preview.cols
            if (preview.rows !== undefined)
                root.previewRows = preview.rows
            if (preview.totalCells !== undefined)
                root.previewTotalCells = preview.totalCells
            if (preview.ok && preview.imageUrl) {
                root.previewError = ""
                root.previewImageUrl = preview.imageUrl
            } else {
                root.previewImageUrl = ""
                root.previewError = preview.error || ""
            }
        }
    }

    DocComposeFiles {
        panel: root
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.margins: 18
    }

    Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

    Rectangle {
        Layout.preferredWidth: 364
        Layout.fillHeight: true
        color: theme.surfaceColor

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    width: parent.width
                    spacing: 14

                    // The mode bar already names the active pipeline, so the
                    // inspector starts right with the options (like the media
                    // inspector) instead of leaving a blank band on top.
                    Item { Layout.preferredHeight: 4 }

                    DocComposePaperCard {
                        panel: root
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                    }

                    DocComposeImageOptions {
                        panel: root
                        visible: !root.isMatrix
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                    }

                    DocComposeMatrixOptions {
                        panel: root
                        visible: root.isMatrix
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                    }

                    Item { Layout.preferredHeight: 8 }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            DocComposeFooter {
                panel: root
                Layout.fillWidth: true
                Layout.margins: 16
            }
        }
    }
}
