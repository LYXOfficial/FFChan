import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

RowLayout {
    id: docsPage
    spacing: 0

    signal openSettings()

    property var confirmDialog: null
    property string inputPath: ""
    property string outputPath: ""
    property bool userEditedOutputStem: false
    property string lastExportedPath: ""
    property var batchFiles: []
    property int batchActiveIndex: 0
    property string batchOutputDir: ""
    readonly property bool batchMode: batchFiles.length >= 2
    property string previewText: ""
    property string previewPlainText: ""
    property string previewPageText: ""
    property var previewTableRows: []
    property int previewTableCols: 0
    property int sheetSelRow: 0
    property int sheetSelCol: 0
    property string activeSelectedText: ""
    property bool previewCopied: false
    property string previewMode: "none"
    property string previewImageUrl: ""
    property int previewPageCount: 0
    property int previewPageIndex: 0
    property real pdfZoom: 1.0
    property real pdfPanX: 0.0
    property real pdfPanY: 0.0
    property bool pdfTextOverlay: false
    property bool richPreviewActive: false
    // Debounced preview: pending flag drives the loading pill, lastPreviewKey
    // caches the file+page already parsed by docService.previewDocument().
    property bool previewPending: false
    property int previewPendingPage: 0
    property string lastPreviewKey: ""
    property var lastPreviewData: ({})

    readonly property var previewChunks: {
        if (!previewText || previewText.length === 0) return []
        if (previewMode === "richtext") return [previewText]
        const lines = previewText.split("\n")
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
    property var targetFormats: docService.allTargetFormats()
    property int targetIndex: 0
    property bool showAllFormats: false

    readonly property var primaryFormatSet: ["pdf", "docx", "pptx", "xlsx", "md", "html", "txt", "png", "jpg", "webp"]
    readonly property var formatPartitions: {
        let primary = []
        let extra = []
        for (let i = 0; i < targetFormats.length; i++) {
            const f = targetFormats[i]
            if (primaryFormatSet.indexOf(f) >= 0) {
                primary.push({ ext: f, idx: i })
            } else {
                extra.push({ ext: f, idx: i })
            }
        }
        if (primary.length === 0) {
            for (let i = 0; i < targetFormats.length; i++) primary.push({ ext: targetFormats[i], idx: i })
            extra = []
        }
        return { primary: primary, extra: extra }
    }

    readonly property string missingEngineHint: {
        const uiLocale = i18n.locale
        void uiLocale
        // Bind to engine availability properties so QML re-evaluates after rescan/install
        void docService.hasLibreOffice
        void docService.hasPandoc
        void docService.hasOfficeCom
        void docService.hasWineOffice
        void docService.hasLinuxWps
        void docService.hasPdfRender
        if (inputPath.length === 0) return ""
        const missing = docService.missingEngineFor(inputPath, currentTargetExt())
        if (missing === "office") return (i18n.locale, i18n.tr("docs.missingEngineLibre"))
        if (missing === "pandoc") return (i18n.locale, i18n.tr("docs.missingEnginePandoc"))
        if (missing === "pdfrender") return (i18n.locale, i18n.tr("docs.missingEnginePdfRender"))
        return ""
    }

    onTargetIndexChanged: updateOutputSuggestion()

    // Document-to-Image export options
    property int renderDpi: 150
    property bool stitchLongImage: true
    property int stitchCols: 1
    property int stitchRows: 0

    readonly property var dpiPresets: [100, 150, 200, 300, 450, 600]
    readonly property var gridPresets: [
        { c: 1, r: 0, label: "1×N" },
        { c: 2, r: 0, label: "2×N" },
        { c: 3, r: 0, label: "3×N" },
        { c: 2, r: 2, label: "2×2" },
        { c: 3, r: 3, label: "3×3" }
    ]

    function currentTargetExt() {
        if (targetFormats.length === 0) return "pdf"
        return targetFormats[Math.min(targetIndex, targetFormats.length - 1)]
    }

    readonly property var batchMeta: {
        // Explicit locale dependency: option/tag labels must refresh on language switch.
        const uiLocale = i18n.locale
        void uiLocale
        const ext = currentTargetExt()
        let items = []
        let skipped = 0
        for (let i = 0; i < batchFiles.length; i++) {
            const p = batchFiles[i]
            const compat = docService.compatibleTargets(p)
            const ok = compat.indexOf(ext) >= 0
            if (!ok) skipped++
            items.push({
                path: p,
                name: sysfetch.fileName(p),
                tag: ok ? "" : (i18n.locale, i18n.tr("batch.tagSkip")),
                skipped: !ok,
                skipReason: ok ? "" : (i18n.locale, i18n.tr("batch.skipIncompatible"))
            })
        }
        return { items: items, skipped: skipped, eligible: items.length - skipped }
    }

    Connections {
        target: docService
        function onEnginesChanged() {
            docsPage.lastPreviewKey = ""
            docsPage.lastPreviewData = ({})
            if (docsPage.batchMode) {
                docsPage.rebuildBatchTargets(true)
            } else if (docsPage.inputPath.length > 0) {
                const prev = docsPage.currentTargetExt()
                docsPage.targetFormats = docService.compatibleTargets(docsPage.inputPath)
                const idx = docsPage.targetFormats.indexOf(prev)
                docsPage.targetIndex = idx >= 0 ? idx : 0
                docsPage.updateOutputSuggestion()
            } else {
                docsPage.targetFormats = docService.allTargetFormats()
            }
        }
        function onRichPreviewReady(filePath, p) {
            if (filePath !== docsPage.inputPath) return
            if (p && p.mode === "image" && p.imageUrl && p.imageUrl.length > 0) {
                docsPage.richPreviewActive = true
                docsPage.resetPdfView()
                docsPage.previewMode = "image"
                docsPage.previewImageUrl = p.imageUrl
                docsPage.previewPageCount = p.pageCount || 1
                docsPage.previewPageIndex = p.pageIndex || 0
                docsPage.previewPageText = p.pageText || ""
            }
        }
    }

    Connections {
        target: taskQueue
        function onTaskCompleted(id, success, outPath, msg) {
            if (success && outPath.length > 0 && outPath === docsPage.outputPath) {
                docsPage.lastExportedPath = outPath
            }
        }
    }

    function resetPdfView() {
        pdfZoom = 1.0
        pdfPanX = 0.0
        pdfPanY = 0.0
    }

    Timer {
        id: previewCopyTimer
        interval: 1500
        onTriggered: docsPage.previewCopied = false
    }

    // Coalesce rapid loadInputFile()/page-turn bursts into one preview parse.
    Timer {
        id: previewTimer
        interval: 90
        repeat: false
        onTriggered: docsPage.refreshPreviewNow(docsPage.previewPendingPage)
    }

    function colLetters(idx) {
        let out = ""
        let n = idx + 1
        while (n > 0) {
            const rem = (n - 1) % 26
            out = String.fromCharCode(65 + rem) + out
            n = Math.floor((n - 1) / 26)
        }
        return out
    }

    function selectedCellText() {
        if (sheetSelRow < 0 || sheetSelRow >= previewTableRows.length) return ""
        const row = previewTableRows[sheetSelRow]
        if (!row || sheetSelCol < 0 || sheetSelCol >= row.length) return ""
        return String(row[sheetSelCol] || "")
    }

    function applyPreviewResult(p) {
        previewMode = p.mode || "none"
        previewText = p.text || ""
        previewPlainText = p.plainText || ""
        previewPageText = p.pageText || ""
        previewTableRows = p.tableRows || []
        previewTableCols = p.tableCols || 0
        sheetSelRow = 0
        sheetSelCol = 0
        previewImageUrl = p.imageUrl || ""
        previewPageCount = p.pageCount || 0
        previewPageIndex = p.pageIndex || 0
    }

    // Debounced entry point: a burst of loadInputFile()/page changes collapses
    // into a single (still synchronous) docService.previewDocument() call, and
    // the loading pill gets painted in between.
    function refreshPreview(pageIdx) {
        previewPendingPage = (pageIdx === undefined || pageIdx < 0) ? 0 : pageIdx
        previewPending = true
        previewTimer.restart()
    }

    function refreshPreviewNow(pageIdx) {
        previewPending = false
        resetPdfView()
        previewCopied = false
        activeSelectedText = ""
        if (inputPath.length === 0) {
            richPreviewActive = false
            pdfTextOverlay = false
            previewMode = "none"
            previewText = ""
            previewPlainText = ""
            previewPageText = ""
            previewTableRows = []
            previewTableCols = 0
            sheetSelRow = 0
            sheetSelCol = 0
            previewImageUrl = ""
            previewPageCount = 0
            previewPageIndex = 0
            lastPreviewKey = ""
            lastPreviewData = ({})
            return
        }
        if (richPreviewActive && pageIdx !== undefined && pageIdx >= 0) {
            docService.requestRichPreview(inputPath, pageIdx)
            return
        }
        const page = (pageIdx === undefined || pageIdx < 0) ? 0 : pageIdx
        const key = inputPath + "|" + page
        if (key === lastPreviewKey) {
            // Same file/page already parsed (e.g. page back-and-forth): reuse it
            // instead of re-parsing the document a second time.
            applyPreviewResult(lastPreviewData)
            return
        }
        richPreviewActive = false
        const p = docService.previewDocument(inputPath, page, 16000)
        lastPreviewKey = key
        lastPreviewData = p
        applyPreviewResult(p)
        if (docService.hasPdfRender && previewTableRows.length === 0) {
            docService.requestRichPreview(inputPath, page)
        }
    }

    function rebuildBatchTargets(preserveCurrent) {
        const prevExt = preserveCurrent ? currentTargetExt() : ""
        let union = []
        let seen = ({})
        for (let i = 0; i < batchFiles.length; i++) {
            const list = docService.compatibleTargets(batchFiles[i])
            for (let j = 0; j < list.length; j++) {
                if (!seen[list[j]]) {
                    seen[list[j]] = true
                    union.push(list[j])
                }
            }
        }
        targetFormats = union.length > 0 ? union : docService.allTargetFormats()
        const idx = prevExt.length > 0 ? targetFormats.indexOf(prevExt) : -1
        targetIndex = idx >= 0 ? idx : 0
    }

    function previewBatchItem(idx) {
        if (idx < 0 || idx >= batchFiles.length) return
        batchActiveIndex = idx
        inputPath = batchFiles[idx]
        richPreviewActive = false
        pdfTextOverlay = false
        refreshPreview(0)
        updateOutputSuggestion()
    }

    function loadInputFile(path, preserveParams) {
        if (!path || path.length === 0) return
        const previousTarget = targetIndex
        batchFiles = [path]
        batchActiveIndex = 0
        inputPath = path
        richPreviewActive = false
        pdfTextOverlay = false
        userEditedOutputStem = false
        lastExportedPath = ""
        targetFormats = docService.compatibleTargets(path)
        targetIndex = preserveParams
                       ? Math.max(0, Math.min(previousTarget, targetFormats.length - 1))
                       : 0
        refreshPreview(0)
        updateOutputSuggestion()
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
            loadInputFile(next[0])
            return
        }
        const hadBatch = batchFiles.length >= 2
        batchFiles = next
        if (!append || batchActiveIndex >= next.length) batchActiveIndex = 0
        lastExportedPath = ""
        rebuildBatchTargets(hadBatch || append)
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
        rebuildBatchTargets(true)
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

    function computeBatchOutputPath(srcPath, index) {
        if (!srcPath || srcPath.length === 0) return ""
        const dir = batchOutputDir.length > 0 ? batchOutputDir : sysfetch.dirPath(srcPath)
        // Keep the single-file naming rule, then apply the shared sequence rule so
        // batch outputs are numbered consistently with document/code-shot pages.
        const base = sysfetch.formatOutputStem(sysfetch.baseName(srcPath))
        const stem = sysfetch.formatIndexedStem(base, index > 0 ? index : 1)
        const ext = currentTargetExt()
        return sysfetch.joinPath(dir, ext.length > 0 ? (stem + "." + ext) : stem)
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
        const ext = currentTargetExt()
        let cleaned = stemText || ""
        if (ext.length > 0 && cleaned.toLowerCase().endsWith("." + ext.toLowerCase())) {
            cleaned = cleaned.slice(0, cleaned.length - ext.length - 1)
        }
        userEditedOutputStem = cleaned.length > 0
        outputPath = cleaned.length > 0 ? (cleaned + "." + ext) : ""
    }

    function updateOutputSuggestion() {
        if (inputPath.length > 0 && targetFormats.length > 0) {
            const ext = currentTargetExt()
            if (userEditedOutputStem && outputPath.length > 0) {
                outputPath = stripPathExt(outputPath) + "." + ext
            } else {
                outputPath = sysfetch.suggestOutputPath(inputPath, ext)
            }
        }
    }

    function requestClearLoadedFile() {
        if (inputPath.length === 0) return
        if (confirmDialog) {
            confirmDialog.ask(
                (i18n.locale, i18n.tr("confirm.clearTitle")),
                (i18n.locale, i18n.tr("confirm.clearBody")),
                (i18n.locale, i18n.tr("confirm.clearAction")),
                function() { docsPage.clearLoadedFile() }
            )
        } else {
            clearLoadedFile()
        }
    }

    function clearLoadedFile() {
        batchFiles = []
        batchActiveIndex = 0
        inputPath = ""
        outputPath = ""
        userEditedOutputStem = false
        lastExportedPath = ""
        previewText = ""
        previewMode = "none"
        previewImageUrl = ""
        previewPageCount = 0
        previewPageIndex = 0
        previewPending = false
        lastPreviewKey = ""
        lastPreviewData = ({})
        targetFormats = docService.allTargetFormats()
        targetIndex = 0
    }

    function browseInput(append) {
        const chosen = sysfetch.openFiles(
            "Documents (*.docx *.docm *.dotx *.dotm *.doc *.dot *.odt *.ott *.fodt *.rtf *.wps *.wpt *.ofd *.xps *.oxps *.pptx *.pptm *.ppsx *.ppsm *.potx *.potm *.ppam *.sldx *.sldm *.ppt *.pps *.pot *.odp *.otp *.fodp *.dps *.dpt *.xlsx *.xlsm *.xltx *.xltm *.xlam *.xlsb *.xls *.xlt *.ods *.ots *.fods *.et *.ett *.pdf *.csv *.tsv *.md *.markdown *.txt *.html *.htm *.epub *.rst *.tex *.org *.adoc *.json *.yaml *.yml *.xml);;All Files (*)",
            (i18n.locale, i18n.tr("docs.selectInput"))
        )
        if (chosen && chosen.length > 0) {
            loadInputFiles(chosen, append === true)
        }
    }

    // Left: Document Drop & Live Text Preview
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true

        Rectangle {
            anchors.fill: parent
            anchors.margins: 18
            radius: 16
            color: docDropArea.containsDrag ? theme.accentSoftColor : theme.subtleColor
            border.width: docDropArea.containsDrag ? 2 : 1
            border.color: docDropArea.containsDrag ? theme.color : theme.borderColor
            clip: true

            Behavior on color { ColorAnimation { duration: 140 } }

            DropArea {
                id: docDropArea
                anchors.fill: parent
                onDropped: (drop) => {
                    if (drop.hasUrls && drop.urls.length > 0) {
                        let paths = []
                        for (let i = 0; i < drop.urls.length; i++) {
                            const p = sysfetch.urlToLocalPath(drop.urls[i])
                            if (p && p.length > 0) paths.push(p)
                        }
                        if (paths.length > 0) {
                            docsPage.loadInputFiles(paths, docsPage.batchMode)
                        }
                    }
                }
            }

            ColumnLayout {
                visible: docsPage.inputPath.length === 0
                anchors.centerIn: parent
                spacing: 12

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 56; Layout.preferredHeight: 56; radius: 28
                    color: theme.accentSoftColor
                    FaIcon { anchors.centerIn: parent; name: "file-alt"; size: 22; color: theme.accentTextColor }
                }

                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: (i18n.locale, i18n.tr("docs.dropTitle"))
                    color: theme.textColor
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: (i18n.locale, i18n.tr("docs.dropSubtitle"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                }

                PillButton {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4
                    iconName: "folder-open"
                    text: (i18n.locale, i18n.tr("common.browse"))
                    onClicked: docsPage.browseInput()
                }
            }

            // Rendered PDF Page Preview (with zoom, pan & multi-page switcher)
            Item {
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "image" && docsPage.previewImageUrl.length > 0
                anchors.fill: parent
                anchors.margins: 16
                anchors.bottomMargin: docsPage.batchMode ? (docsBatchStrip.height + 20) : 64

                Rectangle {
                    id: pdfViewport
                    anchors.fill: parent
                    radius: 10
                    color: theme.surfaceColor
                    border.width: 1
                    border.color: theme.borderColor
                    clip: true

                    Item {
                        visible: !docsPage.pdfTextOverlay
                        anchors.fill: parent
                        anchors.margins: 12
                        anchors.bottomMargin: 46
                        clip: true

                        Image {
                            id: pdfImg
                            anchors.fill: parent
                            source: pdfViewport.parent.visible ? docsPage.previewImageUrl : ""
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            mipmap: true
                            cache: false
                            transform: [
                                Scale {
                                    xScale: docsPage.pdfZoom
                                    yScale: docsPage.pdfZoom
                                    origin.x: pdfImg.width / 2
                                    origin.y: pdfImg.height / 2
                                },
                                Translate {
                                    x: docsPage.pdfPanX
                                    y: docsPage.pdfPanY
                                }
                            ]
                        }

                        MouseArea {
                            anchors.fill: parent
                            property real lastX: 0
                            property real lastY: 0
                            cursorShape: pressed ? Qt.ClosedHandCursor : (docsPage.pdfZoom > 1.01 ? Qt.OpenHandCursor : Qt.ArrowCursor)
                            onPressed: (mouse) => {
                                lastX = mouse.x
                                lastY = mouse.y
                            }
                            onPositionChanged: (mouse) => {
                                if (!pressed) return
                                docsPage.pdfPanX += mouse.x - lastX
                                docsPage.pdfPanY += mouse.y - lastY
                                lastX = mouse.x
                                lastY = mouse.y
                            }
                            onDoubleClicked: {
                                if (docsPage.pdfZoom > 1.05 || Math.abs(docsPage.pdfPanX) > 2 || Math.abs(docsPage.pdfPanY) > 2) {
                                    docsPage.resetPdfView()
                                } else {
                                    docsPage.pdfZoom = 2.0
                                }
                            }
                            onWheel: (wheel) => {
                                const factor = wheel.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15)
                                const next = Math.max(0.5, Math.min(5.0, docsPage.pdfZoom * factor))
                                docsPage.pdfZoom = next
                                if (next <= 1.01) {
                                    docsPage.pdfPanX = 0
                                    docsPage.pdfPanY = 0
                                }
                            }
                        }
                    }

                    // Selectable Text Mode for Current PDF / Office Page
                    Flickable {
                        id: pdfPageTextFlick
                        visible: docsPage.pdfTextOverlay
                        anchors.fill: parent
                        anchors.margins: 12
                        anchors.bottomMargin: 46
                        contentWidth: width
                        contentHeight: pdfPageTextEdit.implicitHeight + 24
                        clip: true
                        interactive: false
                        flickDeceleration: 2800
                        maximumFlickVelocity: 4500
                        boundsBehavior: Flickable.StopAtBounds
                        flickableDirection: Flickable.VerticalFlick

                        WheelHandler {
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: (event) => {
                                if (event.pixelDelta.y !== 0) {
                                    const maxY = Math.max(0, pdfPageTextFlick.contentHeight - pdfPageTextFlick.height)
                                    pdfPageTextFlick.contentY = Math.max(0, Math.min(maxY, pdfPageTextFlick.contentY - event.pixelDelta.y * 1.6))
                                } else {
                                    const nextVel = Math.max(-4500, Math.min(4500, -pdfPageTextFlick.verticalVelocity + event.angleDelta.y * 10))
                                    pdfPageTextFlick.flick(0, nextVel)
                                }
                                event.accepted = true
                            }
                        }

                        ScrollBar.vertical: ScrollBar {
                            policy: ScrollBar.AsNeeded
                        }

                        TextEdit {
                            id: pdfPageTextEdit
                            x: 8
                            y: 8
                            width: Math.max(40, pdfPageTextFlick.width - 20)
                            readOnly: true
                            selectByMouse: true
                            selectionColor: theme.accentSoftColor
                            selectedTextColor: theme.textColor
                            textFormat: TextEdit.PlainText
                            text: docsPage.pdfTextOverlay ? docsPage.previewPageText : ""
                            color: theme.textColor
                            font.family: Qt.application.font.family
                            font.pixelSize: 14
                            wrapMode: TextEdit.Wrap
                        }
                    }

                    RowLayout {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 8
                        spacing: 6

                        PillButton {
                            visible: docsPage.previewPageCount > 1
                            iconName: "chevron-left"
                            horizontalPadding: 9; verticalPadding: 4
                            enabled: docsPage.previewPageIndex > 0
                            onClicked: docsPage.refreshPreview(docsPage.previewPageIndex - 1)
                        }
                        Label {
                            visible: docsPage.previewPageCount > 1
                            text: (docsPage.previewPageIndex + 1) + " / " + docsPage.previewPageCount
                            color: theme.textColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                        PillButton {
                            visible: docsPage.previewPageCount > 1
                            iconName: "chevron-right"
                            horizontalPadding: 9; verticalPadding: 4
                            enabled: docsPage.previewPageIndex + 1 < docsPage.previewPageCount
                            onClicked: docsPage.refreshPreview(docsPage.previewPageIndex + 1)
                        }

                        Rectangle {
                            visible: docsPage.previewPageCount > 1 && !docsPage.pdfTextOverlay
                            Layout.preferredWidth: 1
                            Layout.preferredHeight: 16
                            color: theme.borderColor
                        }

                        PillButton {
                            visible: !docsPage.pdfTextOverlay
                            iconName: "search-minus"
                            horizontalPadding: 8; verticalPadding: 4
                            enabled: docsPage.pdfZoom > 0.51
                            onClicked: {
                                docsPage.pdfZoom = Math.max(0.5, docsPage.pdfZoom / 1.25)
                                if (docsPage.pdfZoom <= 1.01) { docsPage.pdfPanX = 0; docsPage.pdfPanY = 0 }
                            }
                        }
                        PillButton {
                            visible: !docsPage.pdfTextOverlay
                            text: Math.round(docsPage.pdfZoom * 100) + "%"
                            horizontalPadding: 8; verticalPadding: 4
                            onClicked: docsPage.resetPdfView()
                        }
                        PillButton {
                            visible: !docsPage.pdfTextOverlay
                            iconName: "search-plus"
                            horizontalPadding: 8; verticalPadding: 4
                            enabled: docsPage.pdfZoom < 4.99
                            onClicked: docsPage.pdfZoom = Math.min(5.0, docsPage.pdfZoom * 1.25)
                        }

                        Rectangle {
                            visible: docsPage.previewPageText.length > 0
                            Layout.preferredWidth: 1
                            Layout.preferredHeight: 16
                            color: theme.borderColor
                        }

                        PillButton {
                            visible: docsPage.previewPageText.length > 0
                            active: docsPage.pdfTextOverlay
                            iconName: docsPage.pdfTextOverlay ? "image" : "file-alt"
                            text: docsPage.pdfTextOverlay
                                  ? (i18n.locale, i18n.tr("docs.pdfPageMode"))
                                  : (i18n.locale, i18n.tr("docs.pdfTextMode"))
                            horizontalPadding: 9; verticalPadding: 4
                            onClicked: docsPage.pdfTextOverlay = !docsPage.pdfTextOverlay
                        }

                        PillButton {
                            visible: docsPage.previewPageText.length > 0
                            iconName: docsPage.previewCopied ? "check" : "copy"
                            text: docsPage.previewCopied
                                  ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                                  : (i18n.locale, i18n.tr("docs.copyPreview"))
                            horizontalPadding: 9; verticalPadding: 4
                            onClicked: {
                                const sel = docsPage.pdfTextOverlay ? pdfPageTextEdit.selectedText : ""
                                docService.copyToClipboard(sel.length > 0 ? sel : docsPage.previewPageText)
                                docsPage.previewCopied = true
                                previewCopyTimer.restart()
                            }
                        }
                    }
                }
            }

            // White-Background Native Excel-Style Spreadsheet Preview
            Rectangle {
                visible: docsPage.inputPath.length > 0 && docsPage.previewTableRows.length > 0
                anchors.fill: parent
                anchors.margins: 16
                anchors.bottomMargin: docsPage.batchMode ? (docsBatchStrip.height + 20) : 64
                radius: 10
                color: "#FFFFFF"
                border.width: 1
                border.color: "#D0D7DE"
                clip: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // Excel Formula Bar
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        color: "#F6F8FA"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 8
                            spacing: 8

                            Rectangle {
                                Layout.preferredWidth: 48
                                Layout.preferredHeight: 22
                                radius: 4
                                color: "#FFFFFF"
                                border.width: 1
                                border.color: "#D0D7DE"
                                Label {
                                    anchors.centerIn: parent
                                    text: docsPage.colLetters(docsPage.sheetSelCol) + (docsPage.sheetSelRow + 1)
                                    color: "#217346"
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                }
                            }

                            Label {
                                text: "fx"
                                color: "#6E7781"
                                font.pixelSize: 12
                                font.italic: true
                                font.weight: Font.DemiBold
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 22
                                radius: 4
                                color: "#FFFFFF"
                                border.width: 1
                                border.color: "#D8DEE4"
                                clip: true

                                TextEdit {
                                    id: formulaEdit
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
                                    verticalAlignment: TextEdit.AlignVCenter
                                    readOnly: true
                                    selectByMouse: true
                                    selectionColor: "#B7E4C7"
                                    selectedTextColor: "#1F2328"
                                    color: "#1F2328"
                                    font.pixelSize: 12
                                    text: docsPage.selectedCellText()
                                }
                            }

                            PillButton {
                                iconName: docsPage.previewCopied ? "check" : "copy"
                                text: docsPage.previewCopied
                                      ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                                      : (i18n.locale, i18n.tr("docs.copyPreview"))
                                horizontalPadding: 8
                                verticalPadding: 3
                                onClicked: {
                                    const sel = formulaEdit.selectedText
                                    const txt = sel.length > 0 ? sel : docsPage.selectedCellText()
                                    docService.copyToClipboard(txt.length > 0 ? txt : docsPage.previewPlainText)
                                    docsPage.previewCopied = true
                                    previewCopyTimer.restart()
                                }
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                            height: 1; color: "#D0D7DE"
                        }
                    }

                    // 2D Excel Grid (Horizontal Flickable + Virtualized Vertical ListView)
                    Flickable {
                        id: sheetHFlick
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: Math.max(width, 44 + docsPage.previewTableCols * 124)
                        contentHeight: height
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        clip: true

                        ScrollBar.horizontal: ScrollBar {
                            policy: ScrollBar.AsNeeded
                        }

                        // Wheel on the whole grid area: vertical scroll rows, Shift+wheel scroll columns.
                        // contentY is assigned directly (not flick()) because flick() is a no-op while a
                        // Flickable is not interactive.
                        WheelHandler {
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: (event) => {
                                const dx = event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.angleDelta.y
                                if (event.modifiers & Qt.ShiftModifier) {
                                    const maxX = Math.max(0, sheetHFlick.contentWidth - sheetHFlick.width)
                                    sheetHFlick.contentX = Math.max(0, Math.min(maxX, sheetHFlick.contentX - dx))
                                } else {
                                    const maxY = Math.max(0, sheetVList.contentHeight - sheetVList.height)
                                    sheetVList.contentY = Math.max(0, Math.min(maxY, sheetVList.contentY - dx * 1.6))
                                }
                                event.accepted = true
                            }
                        }

                        // Sticky Column Header Row (A, B, C...)
                        Row {
                            id: sheetHeaderRow
                            x: 0; y: 0
                            width: sheetHFlick.contentWidth
                            height: 26

                            Rectangle {
                                width: 44; height: 26
                                color: "#EBEEF2"
                                border.width: 1; border.color: "#D0D7DE"
                            }

                            Repeater {
                                model: docsPage.previewTableCols
                                delegate: Rectangle {
                                    required property int index
                                    width: 124; height: 26
                                    color: index === docsPage.sheetSelCol ? "#DCEFE3" : "#F3F4F6"
                                    border.width: 1; border.color: "#D0D7DE"
                                    Label {
                                        anchors.centerIn: parent
                                        text: docsPage.colLetters(index)
                                        color: index === docsPage.sheetSelCol ? "#217346" : "#57606A"
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }

                        // Virtualized Data Rows
                        ListView {
                            id: sheetVList
                            x: 0
                            y: sheetHeaderRow.height
                            width: sheetHFlick.contentWidth
                            height: Math.max(0, sheetHFlick.height - sheetHeaderRow.height)
                            clip: true
                            interactive: true
                            flickableDirection: Flickable.VerticalFlick
                            flickDeceleration: 2800
                            maximumFlickVelocity: 4500
                            cacheBuffer: 420
                            boundsBehavior: Flickable.StopAtBounds
                            model: docsPage.previewTableRows

                            ScrollBar.vertical: ScrollBar {
                                policy: ScrollBar.AsNeeded
                            }

                            delegate: Row {
                                id: sheetRowItem
                                required property var modelData
                                required property int index
                                height: 28
                                width: sheetHFlick.contentWidth

                                // Row Number Gutter
                                Rectangle {
                                    width: 44; height: 28
                                    color: sheetRowItem.index === docsPage.sheetSelRow ? "#DCEFE3" : "#F3F4F6"
                                    border.width: 1; border.color: "#D0D7DE"
                                    Label {
                                        anchors.centerIn: parent
                                        text: String(sheetRowItem.index + 1)
                                        color: sheetRowItem.index === docsPage.sheetSelRow ? "#217346" : "#57606A"
                                        font.pixelSize: 11
                                        font.weight: sheetRowItem.index === docsPage.sheetSelRow ? Font.Bold : Font.Normal
                                    }
                                }

                                // Cells
                                Repeater {
                                    model: docsPage.previewTableCols
                                    delegate: Rectangle {
                                        required property int index
                                        readonly property bool isSelected: sheetRowItem.index === docsPage.sheetSelRow && index === docsPage.sheetSelCol
                                        readonly property string cellVal: (sheetRowItem.modelData && index < sheetRowItem.modelData.length)
                                                                          ? String(sheetRowItem.modelData[index])
                                                                          : ""
                                        width: 124; height: 28
                                        color: isSelected ? "#EDF7F1" : (sheetRowItem.index === 0 ? "#F8FAFC" : "#FFFFFF")
                                        border.width: isSelected ? 2 : 1
                                        border.color: isSelected ? "#217346" : "#E5E7EB"
                                        z: isSelected ? 2 : 0

                                        Label {
                                            anchors.fill: parent
                                            anchors.leftMargin: 6
                                            anchors.rightMargin: 6
                                            verticalAlignment: Text.AlignVCenter
                                            text: parent.cellVal
                                            color: "#1F2328"
                                            font.pixelSize: 12
                                            font.weight: sheetRowItem.index === 0 ? Font.DemiBold : Font.Normal
                                            elide: Text.ElideRight
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            onClicked: {
                                                docsPage.sheetSelRow = sheetRowItem.index
                                                docsPage.sheetSelCol = parent.index
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Unified Lightweight Read-Only Text / RichText / Markdown / Code Preview (zero TextArea scroll lag!)
            Rectangle {
                visible: docsPage.inputPath.length > 0
                         && docsPage.previewTableRows.length === 0
                         && (docsPage.previewMode === "markdown"
                             || docsPage.previewMode === "richtext"
                             || docsPage.previewMode === "plain"
                             || docsPage.previewMode === "code")
                         && docsPage.previewText.length > 0
                anchors.fill: parent
                anchors.margins: 16
                anchors.bottomMargin: docsPage.batchMode ? (docsBatchStrip.height + 20) : 64
                radius: 10
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.borderColor
                clip: true

                ListView {
                    id: docTextList
                    anchors.fill: parent
                    anchors.margins: 2
                    topMargin: 14
                    bottomMargin: 16
                    leftMargin: 14
                    rightMargin: 14
                    spacing: 2
                    clip: true
                    interactive: false
                    flickDeceleration: 2800
                    maximumFlickVelocity: 4500
                    cacheBuffer: 480
                    boundsBehavior: Flickable.StopAtBounds
                    model: parent.visible ? docsPage.previewChunks : []

                    WheelHandler {
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        onWheel: (event) => {
                            if (event.pixelDelta.y !== 0) {
                                const maxY = Math.max(0, docTextList.contentHeight - docTextList.height)
                                docTextList.contentY = Math.max(0, Math.min(maxY, docTextList.contentY - event.pixelDelta.y * 1.6))
                            } else {
                                const nextVel = Math.max(-4500, Math.min(4500, -docTextList.verticalVelocity + event.angleDelta.y * 10))
                                docTextList.flick(0, nextVel)
                            }
                            event.accepted = true
                        }
                    }

                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }

                    delegate: TextEdit {
                        required property string modelData
                        width: Math.max(40, docTextList.width - 28)
                        readOnly: true
                        selectByMouse: true
                        selectionColor: theme.accentSoftColor
                        selectedTextColor: theme.textColor
                        textFormat: docsPage.previewMode === "richtext"
                                    ? TextEdit.RichText
                                    : (docsPage.previewMode === "markdown" ? TextEdit.MarkdownText : TextEdit.PlainText)
                        text: modelData
                        color: theme.textColor
                        font.family: docsPage.previewMode === "code" ? "monospace" : Qt.application.font.family
                        font.pixelSize: docsPage.previewMode === "code" ? 12 : 14
                        wrapMode: TextEdit.Wrap
                        onSelectedTextChanged: {
                            if (selectedText.length > 0) docsPage.activeSelectedText = selectedText
                        }
                    }
                }

                // Floating Copy Preview Button (copies selection if any, otherwise full preview)
                PillButton {
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.topMargin: 10
                    anchors.rightMargin: 14
                    iconName: docsPage.previewCopied ? "check" : "copy"
                    text: docsPage.previewCopied
                          ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                          : (i18n.locale, i18n.tr("docs.copyPreview"))
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: {
                        const sel = docsPage.activeSelectedText
                        const txt = sel.length > 0
                                    ? sel
                                    : (docsPage.previewPlainText.length > 0 ? docsPage.previewPlainText : docsPage.previewText)
                        docService.copyToClipboard(txt)
                        docsPage.previewCopied = true
                        previewCopyTimer.restart()
                    }
                }
            }

            // Subtle High-Fidelity Office Page Rendering Pill
            Rectangle {
                visible: docsPage.inputPath.length > 0 && (docService.previewLoading || docsPage.previewPending)
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.topMargin: 24
                z: 10
                radius: 14
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.accentBorderColor
                implicitWidth: renderHintLbl.implicitWidth + 24
                implicitHeight: 28

                Label {
                    id: renderHintLbl
                    anchors.centerIn: parent
                    text: (i18n.locale, i18n.tr("docs.renderingPreview"))
                    color: theme.accentTextColor
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
            }

            // Binary Document Fallback Card (when no native preview is available)
            ColumnLayout {
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "none"
                anchors.centerIn: parent
                spacing: 10

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 72; Layout.preferredHeight: 72; radius: 20
                    color: theme.accentSoftColor
                    border.width: 1; border.color: theme.accentBorderColor
                    FaIcon {
                        anchors.centerIn: parent
                        name: {
                            const ext = sysfetch.fileExtension(docsPage.inputPath)
                            if (ext === "pdf") return "file-pdf"
                            if (ext === "ppt" || ext === "pptx" || ext === "odp") return "file-powerpoint"
                            if (ext === "xls" || ext === "xlsx" || ext === "ods") return "file-excel"
                            return "file-word"
                        }
                        size: 30
                        color: theme.accentTextColor
                    }
                }

                Label {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 340
                    text: sysfetch.fileName(docsPage.inputPath)
                    color: theme.textColor
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    elide: Text.ElideMiddle
                }

                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: sysfetch.fileExtension(docsPage.inputPath).toUpperCase()
                    color: theme.accentTextColor
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
            }

            // Bottom Metadata Strip (single-file mode)
            Rectangle {
                visible: docsPage.inputPath.length > 0 && !docsPage.batchMode
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 12
                height: 44; radius: 12
                color: theme.surfaceColor
                border.width: 1; border.color: theme.borderColor

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14; anchors.rightMargin: 8
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        text: sysfetch.fileName(docsPage.inputPath)
                        color: theme.textColor
                        font.pixelSize: 12; font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                    }

                    PillButton {
                        iconName: "plus"
                        text: (i18n.locale, i18n.tr("batch.addFiles"))
                        verticalPadding: 5; horizontalPadding: 10
                        onClicked: docsPage.browseInput(true)
                    }

                    PillButton {
                        iconName: "times"
                        text: (i18n.locale, i18n.tr("common.clear"))
                        verticalPadding: 5; horizontalPadding: 10
                        onClicked: docsPage.requestClearLoadedFile()
                    }

                    PillButton {
                        iconName: "folder-open"
                        text: (i18n.locale, i18n.tr("common.replace"))
                        verticalPadding: 5; horizontalPadding: 10
                        onClicked: docsPage.browseInput(false)
                    }
                }
            }

            // Batch File Strip (shown automatically when >= 2 files are loaded)
            BatchFileStrip {
                id: docsBatchStrip
                visible: docsPage.batchMode
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 12
                items: docsPage.batchMeta.items
                activeIndex: docsPage.batchActiveIndex
                outputDir: docsPage.batchOutputDir
                skippedCount: docsPage.batchMeta.skipped
                onSelectItem: (idx) => docsPage.previewBatchItem(idx)
                onRemoveItem: (idx) => docsPage.removeBatchItem(idx)
                onAddFilesRequested: docsPage.browseInput(true)
                onClearAllRequested: docsPage.clearLoadedFile()
                onBrowseOutputDirRequested: {
                    const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr("batch.selectOutputDir")))
                    if (folder && folder.length > 0) docsPage.batchOutputDir = folder
                }
                onResetOutputDirRequested: docsPage.batchOutputDir = ""
            }
        }
    }

    Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

    // Right: Scrollable Document Conversion Inspector (zero clipping!)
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
                    spacing: 16

                    Item { Layout.preferredHeight: 66 }

                    Label {
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                        text: (i18n.locale, i18n.tr("docs.title"))
                        color: theme.textColor
                        font.pixelSize: 17
                        font.weight: Font.Bold
                    }

                    // Target Format Selection (primary formats visible; Office 97-2003 & sub-formats collapsed by default)
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: (i18n.locale, i18n.tr("docs.targetFormat"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            HelpTip {
                                Layout.alignment: Qt.AlignVCenter
                                text: (i18n.locale, i18n.tr("docs.help.targetFormat"))
                            }
                            Item { Layout.fillWidth: true }
                            PillButton {
                                visible: docsPage.formatPartitions.extra.length > 0
                                text: docsPage.showAllFormats
                                      ? ((i18n.locale, i18n.tr("docs.lessFormats")) + " ▴")
                                      : ((i18n.locale, i18n.tr("docs.moreFormats")) + " (+" + docsPage.formatPartitions.extra.length + ") ▾")
                                horizontalPadding: 8
                                verticalPadding: 3
                                onClicked: docsPage.showAllFormats = !docsPage.showAllFormats
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Repeater {
                                model: docsPage.formatPartitions.primary
                                delegate: PillButton {
                                    text: modelData.ext.toUpperCase()
                                    active: docsPage.targetIndex === modelData.idx
                                    horizontalPadding: 10
                                    verticalPadding: 4
                                    onClicked: {
                                        docsPage.targetIndex = modelData.idx
                                        docsPage.updateOutputSuggestion()
                                    }
                                }
                            }
                        }

                        Flow {
                            visible: docsPage.showAllFormats && docsPage.formatPartitions.extra.length > 0
                            Layout.fillWidth: true
                            spacing: 6

                            Repeater {
                                model: docsPage.formatPartitions.extra
                                delegate: PillButton {
                                    text: modelData.ext.toUpperCase()
                                    active: docsPage.targetIndex === modelData.idx
                                    horizontalPadding: 10
                                    verticalPadding: 4
                                    onClicked: {
                                        docsPage.targetIndex = modelData.idx
                                        docsPage.updateOutputSuggestion()
                                    }
                                }
                            }
                        }
                        // Contextual Missing Engine Hint (only shown when the selected format pair benefits from an external engine)
                        Rectangle {
                            visible: docsPage.missingEngineHint.length > 0
                            Layout.fillWidth: true
                            implicitHeight: hintRow.implicitHeight + 14
                            radius: 10
                            color: theme.accentSoftColor
                            border.width: 1
                            border.color: theme.accentBorderColor

                            RowLayout {
                                id: hintRow
                                anchors.left: parent.left; anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 10; anchors.rightMargin: 8
                                spacing: 8
                                Label {
                                    Layout.fillWidth: true
                                    text: docsPage.missingEngineHint
                                    color: theme.accentTextColor
                                    font.pixelSize: 11
                                    wrapMode: Text.Wrap
                                }
                                PillButton {
                                    text: (i18n.locale, i18n.tr("docs.goToSettings"))
                                    horizontalPadding: 8
                                    verticalPadding: 3
                                    onClicked: docsPage.openSettings()
                                }
                            }
                        }
                    }

                    // Image Export Options (shown when target is PNG / JPG / WEBP!)
                    ColumnLayout {
                        visible: docService.isImageTarget(docsPage.currentTargetExt())
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                        spacing: 12

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Label {
                                text: (i18n.locale, i18n.tr("docs.imageMode"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            HelpTip {
                                Layout.alignment: Qt.AlignVCenter
                                text: (i18n.locale, i18n.tr("docs.help.imageMode"))
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                PillButton {
                                    Layout.fillWidth: true
                                    iconName: "arrows-alt-v"
                                    text: (i18n.locale, i18n.tr("docs.longImage"))
                                    active: docsPage.stitchLongImage
                                    verticalPadding: 6
                                    onClicked: docsPage.stitchLongImage = true
                                }
                                PillButton {
                                    Layout.fillWidth: true
                                    iconName: "copy"
                                    text: (i18n.locale, i18n.tr("docs.perPage"))
                                    active: !docsPage.stitchLongImage
                                    verticalPadding: 6
                                    onClicked: docsPage.stitchLongImage = false
                                }
                            }
                        }

                        // Grid Stitching Layout (C x R, shown in stitched long-image mode)
                        ColumnLayout {
                            visible: docsPage.stitchLongImage
                            Layout.fillWidth: true
                            spacing: 6
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Label {
                                    text: (i18n.locale, i18n.tr("docs.stitchGrid"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }
                                HelpTip {
                                    Layout.alignment: Qt.AlignVCenter
                                    text: (i18n.locale, i18n.tr("docs.help.stitchGrid"))
                                }
                                Item { Layout.fillWidth: true }
                                AppTextField {
                                    Layout.preferredWidth: 46
                                    text: String(docsPage.stitchCols)
                                    horizontalAlignment: Text.AlignHCenter
                                    validator: IntValidator { bottom: 1; top: 10 }
                                    onEditingFinished: {
                                        const v = parseInt(text)
                                        if (!isNaN(v)) docsPage.stitchCols = Math.max(1, Math.min(10, v))
                                        else text = String(docsPage.stitchCols)
                                    }
                                }
                                Label {
                                    text: "×"
                                    color: theme.mutedTextColor
                                    font.pixelSize: 13
                                }
                                AppTextField {
                                    Layout.preferredWidth: 46
                                    text: docsPage.stitchRows > 0 ? String(docsPage.stitchRows) : ""
                                    placeholderText: "N"
                                    horizontalAlignment: Text.AlignHCenter
                                    validator: IntValidator { bottom: 0; top: 50 }
                                    onEditingFinished: {
                                        if (text.trim().length === 0) {
                                            docsPage.stitchRows = 0
                                            return
                                        }
                                        const v = parseInt(text)
                                        if (!isNaN(v)) docsPage.stitchRows = Math.max(0, Math.min(50, v))
                                        else text = docsPage.stitchRows > 0 ? String(docsPage.stitchRows) : ""
                                    }
                                }
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: docsPage.gridPresets
                                    delegate: PillButton {
                                        text: modelData.label
                                        active: docsPage.stitchCols === modelData.c && docsPage.stitchRows === modelData.r
                                        horizontalPadding: 9
                                        verticalPadding: 4
                                        onClicked: {
                                            docsPage.stitchCols = modelData.c
                                            docsPage.stitchRows = modelData.r
                                        }
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    text: (i18n.locale, i18n.tr("docs.renderDpi"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }
                                HelpTip {
                                    Layout.alignment: Qt.AlignVCenter
                                    text: (i18n.locale, i18n.tr("docs.help.renderDpi"))
                                }
                                Item { Layout.fillWidth: true }
                                AppTextField {
                                    Layout.preferredWidth: 74
                                    text: String(docsPage.renderDpi)
                                    horizontalAlignment: Text.AlignHCenter
                                    validator: IntValidator { bottom: 72; top: 1200 }
                                    onEditingFinished: {
                                        const v = parseInt(text)
                                        if (!isNaN(v)) docsPage.renderDpi = Math.max(72, Math.min(1200, v))
                                        else text = String(docsPage.renderDpi)
                                    }
                                }
                                Label {
                                    text: "DPI"
                                    color: theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: docsPage.dpiPresets
                                    delegate: PillButton {
                                        text: modelData + " DPI"
                                        active: docsPage.renderDpi === modelData
                                        horizontalPadding: 9
                                        verticalPadding: 4
                                        onClicked: docsPage.renderDpi = modelData
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.preferredHeight: 8 }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            // Pinned Bottom Output & Action Footer
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 16
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    AppTextField {
                        Layout.fillWidth: true
                        text: docsPage.batchMode ? docsPage.batchOutputDir : docsPage.stripPathExt(docsPage.outputPath)
                        placeholderText: docsPage.batchMode
                                         ? (i18n.locale, i18n.tr("batch.sameAsSource"))
                                         : (i18n.locale, i18n.tr("convert.outputPlaceholder"))
                        onTextEdited: {
                            if (docsPage.batchMode) docsPage.batchOutputDir = text
                            else docsPage.applyOutputStem(text)
                        }
                    }
                    HelpTip {
                        Layout.alignment: Qt.AlignVCenter
                        // Only meaningful in batch mode; the empty text hides it otherwise.
                        text: docsPage.batchMode ? (i18n.locale, i18n.tr("docs.help.batchOutput")) : ""
                    }
                    Rectangle {
                        visible: !docsPage.batchMode
                        radius: 8
                        color: theme.subtleColor
                        border.width: 1
                        border.color: theme.borderColor
                        implicitWidth: docExtBadge.implicitWidth + 14
                        implicitHeight: 34
                        Label {
                            id: docExtBadge
                            anchors.centerIn: parent
                            text: "." + docsPage.currentTargetExt().toLowerCase()
                            color: theme.accentTextColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                    PillButton {
                        iconName: "folder-open"
                        horizontalPadding: 10
                        onClicked: {
                            const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr(docsPage.batchMode ? "batch.selectOutputDir" : "convert.selectOutputDir")))
                            if (folder && folder.length > 0) {
                                if (docsPage.batchMode) {
                                    docsPage.batchOutputDir = folder
                                } else if (docsPage.inputPath.length > 0) {
                                    const stem = sysfetch.baseName(docsPage.outputPath.length > 0 ? docsPage.outputPath : docsPage.inputPath)
                                    docsPage.userEditedOutputStem = true
                                    docsPage.outputPath = sysfetch.joinPath(folder, stem + "." + docsPage.currentTargetExt())
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    visible: !docsPage.batchMode && docsPage.lastExportedPath.length > 0 && sysfetch.resolveOutputPath(docsPage.lastExportedPath).length > 0
                    Layout.fillWidth: true
                    spacing: 6
                    PillButton {
                        visible: sysfetch.pathExists(docsPage.lastExportedPath)
                        Layout.fillWidth: true; verticalPadding: 5
                        iconName: "external-link-alt"
                        text: (i18n.locale, i18n.tr("common.openFile"))
                        onClicked: sysfetch.openInDefaultApp(docsPage.lastExportedPath)
                    }
                    PillButton {
                        Layout.fillWidth: true; verticalPadding: 5
                        iconName: "folder-open"
                        text: (i18n.locale, i18n.tr("common.revealFile"))
                        onClicked: sysfetch.revealInFileManager(docsPage.lastExportedPath)
                    }
                }

                PillButton {
                    Layout.fillWidth: true
                    primary: true
                    enabled: docsPage.batchMode
                             ? docsPage.batchMeta.eligible > 0
                             : (docsPage.inputPath.length > 0 && docsPage.outputPath.length > 0)
                    iconName: docService.isImageTarget(docsPage.currentTargetExt()) ? "image" : "exchange-alt"
                    text: docsPage.batchMode
                          ? ((i18n.locale, i18n.tr("batch.enqueueAll")) + " (" + docsPage.batchMeta.eligible + ")")
                          : (docService.isImageTarget(docsPage.currentTargetExt())
                             ? (i18n.locale, i18n.tr("docs.exportAsImage"))
                             : (i18n.locale, i18n.tr("docs.convertNow")))
                    onClicked: {
                        const ext = docsPage.currentTargetExt().toUpperCase()
                        const opts = {
                            dpi: docsPage.renderDpi,
                            stitchLongImage: docsPage.stitchLongImage,
                            stitchCols: docsPage.stitchCols,
                            stitchRows: docsPage.stitchRows,
                            // Shared page/sequence naming rule for per-page image export.
                            pageIndexRegex: settings.get("output/index-regex", "(.+)"),
                            pageIndexReplace: settings.get("output/index-replace", "\\1_{n}")
                        }
                        if (docsPage.batchMode) {
                            const items = docsPage.batchMeta.items
                            let reserved = ({})
                            for (let k = 0; k < items.length; k++) {
                                reserved[items[k].path.toLowerCase()] = true
                            }
                            let sequence = 0
                            for (let i = 0; i < items.length; i++) {
                                if (items[i].skipped) continue
                                const src = items[i].path
                                const dst = docsPage.reserveUniqueOutputPath(
                                    docsPage.computeBatchOutputPath(src, ++sequence), reserved)
                                taskQueue.enqueueDocumentTask(
                                    sysfetch.fileName(src) + " → " + ext,
                                    src,
                                    dst,
                                    opts
                                )
                            }
                        } else {
                            taskQueue.enqueueDocumentTask(
                                sysfetch.fileName(docsPage.inputPath) + " → " + ext,
                                docsPage.inputPath,
                                docsPage.outputPath,
                                opts
                            )
                        }
                    }
                }
            }
        }
    }
}
