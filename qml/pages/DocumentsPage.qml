import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "documents"
import "documents/DocPreviewApi.js" as DocPreviewApi
import "documents/DocFiles.js" as DocFiles

// lint:allow-long-file: document wizard page glue; split tracked with the documents page refactor

ColumnLayout {
    id: docsPage
    spacing: 0

    signal openSettings()

    // Special tabs next to the regular conversion wizard: "convert" (default),
    // "images-to-pdf" (one image per page) and "matrix-handout" (rows x cols
    // grid on standard paper).
    property string specialTab: "convert"

    property var confirmDialog: null
    // Context singletons cannot be resolved inside imported .js modules; bind them
    // to page properties so DocFiles.js / DocPreviewApi.js only ever touch `page`.
    readonly property var docServiceRef: docService
    readonly property var sysfetchRef: sysfetch
    property string inputPath: ""
    property string outputPath: ""
    property bool userEditedOutputStem: false
    property bool hasUnsavedChanges: false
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
    // Large Office/RTF inputs skip the slow engine → PDF round trip on load.
    // richPreviewSkipped drives the hint (with a "preview anyway" button) and
    // richPreviewForce keeps that choice for later page turns.
    property bool richPreviewSkipped: false
    property bool richPreviewForce: false
    // Debounced preview: pending flag drives the loading pill, lastPreviewKey
    // caches the file+page already parsed by docService.previewDocument().
    property bool previewPending: false
    property int previewPendingPage: 0
    property string lastPreviewKey: ""; property string previewPendingKey: ""
    property var lastPreviewData: ({})

    readonly property var previewChunks: DocPreviewApi.previewChunks(docsPage)
    property var targetFormats: docService.allTargetFormats()
    property int targetIndex: 0
    property bool showAllFormats: false

    // WPS private formats are only worth surfacing when an engine can actually
    // read/write them (Linux WPS / Wine WPS / WPS COM); otherwise they stay in
    // the collapsed “more formats” group.
    readonly property var primaryFormatSet: {
        let set = ["pdf", "docx", "pptx", "xlsx", "md", "html", "txt", "png", "jpg", "webp"]
        if (docService.hasWpsEngine)
            set = set.concat(["wps", "wpt", "et", "ett", "dps", "dpt"])
        return set
    }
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
    property int stitchMargin: 0
    property int stitchGap: 16
    property string stitchPaper: "auto"
    property string stitchOrientation: "auto"

    // PDF Metadata editor state ("preserve", "edit", "clear")
    property var pdfMetaInfo: ({})
    property var origPdfMetaFields: ({})
    property string pdfMetaMode: "preserve"
    property string pdfMetaTitle: ""
    property string pdfMetaAuthor: ""
    property string pdfMetaSubject: ""
    property string pdfMetaKeywords: ""
    property string pdfMetaCreator: ""
    property string pdfMetaProducer: ""
    property string pdfMetaCreationDate: ""
    property string pdfMetaModDate: ""
    property var pdfMetaRawEdits: ({})
    property var pdfMetaCustomTags: []
    property int pdfMetaSyncRevision: 0

    readonly property bool showPdfMetadataCard:
        inputPath.length > 0 && (sysfetch.fileExtension(inputPath).toLowerCase() === "pdf"
                                 || currentTargetExt().toLowerCase() === "pdf")

    function syncPdfMetadataFromFile() {
        const isPdf = inputPath.length > 0 && sysfetch.fileExtension(inputPath).toLowerCase() === "pdf"
        const info = isPdf ? (docService.readPdfMetadata(inputPath) || ({})) : ({})
        const f = info.fields || ({})
        pdfMetaInfo = info
        origPdfMetaFields = ({
            title: f.title || "",
            author: f.author || "",
            subject: f.subject || "",
            keywords: f.keywords || "",
            creator: f.creator || "",
            producer: f.producer || "",
            creationDate: f.creationDate || "",
            modDate: f.modDate || ""
        })
        pdfMetaTitle = origPdfMetaFields.title
        pdfMetaAuthor = origPdfMetaFields.author
        pdfMetaSubject = origPdfMetaFields.subject
        pdfMetaKeywords = origPdfMetaFields.keywords
        pdfMetaCreator = origPdfMetaFields.creator
        pdfMetaProducer = origPdfMetaFields.producer
        pdfMetaCreationDate = origPdfMetaFields.creationDate
        pdfMetaModDate = origPdfMetaFields.modDate
        pdfMetaRawEdits = ({})
        pdfMetaCustomTags = []
        pdfMetaSyncRevision = pdfMetaSyncRevision + 1
        pdfMetaMode = "preserve"
    }

    function markPdfMetaEdited() {
        pdfMetaMode = "edit"
        markParamsDirty()
    }

    function setPdfMetaRawEdit(key, value, removed) {
        if (!key || key.length === 0) return
        let next = Object.assign({}, pdfMetaRawEdits)
        next[key] = { key: key, value: value || "", removed: removed === true }
        pdfMetaRawEdits = next
        markPdfMetaEdited()
    }

    function restorePdfMetaRawEdit(key) {
        if (!key || !pdfMetaRawEdits[key]) return
        let next = Object.assign({}, pdfMetaRawEdits)
        delete next[key]
        pdfMetaRawEdits = next
        pdfMetaSyncRevision = pdfMetaSyncRevision + 1
    }

    function resetAllPdfMetaRawEdits() {
        pdfMetaRawEdits = ({})
        pdfMetaCustomTags = []
        pdfMetaSyncRevision = pdfMetaSyncRevision + 1
    }

    function addPdfMetaCustomTag(key, value) {
        const k = String(key || "").trim()
        const v = String(value || "").trim()
        if (k.length === 0) return false
        let next = pdfMetaCustomTags.slice()
        for (let i = 0; i < next.length; i++) {
            if (next[i].key === k) {
                next[i] = { key: k, value: v }
                pdfMetaCustomTags = next
                markPdfMetaEdited()
                return true
            }
        }
        next.push({ key: k, value: v })
        pdfMetaCustomTags = next
        markPdfMetaEdited()
        return true
    }

    function updatePdfMetaCustomTagValue(idx, value) {
        if (idx < 0 || idx >= pdfMetaCustomTags.length) return
        pdfMetaCustomTags[idx].value = value
        markPdfMetaEdited()
    }

    function removePdfMetaCustomTag(idx) {
        if (idx < 0 || idx >= pdfMetaCustomTags.length) return
        let next = pdfMetaCustomTags.slice()
        next.splice(idx, 1)
        pdfMetaCustomTags = next
        markPdfMetaEdited()
    }

    function buildPdfMetaRawEditsList() {
        let out = []
        const keys = Object.keys(pdfMetaRawEdits)
        for (let i = 0; i < keys.length; i++) {
            const e = pdfMetaRawEdits[keys[i]]
            if (e) out.push({ key: e.key, value: e.value || "", removed: e.removed === true })
        }
        for (let j = 0; j < pdfMetaCustomTags.length; j++) {
            const c = pdfMetaCustomTags[j]
            if (c && c.key) out.push({ key: c.key, value: c.value || "", removed: false })
        }
        return out
    }

    function buildPdfMetadataFieldsMap() {
        return {
            title: pdfMetaTitle,
            author: pdfMetaAuthor,
            subject: pdfMetaSubject,
            keywords: pdfMetaKeywords,
            creator: pdfMetaCreator,
            producer: pdfMetaProducer,
            creationDate: pdfMetaCreationDate,
            modDate: pdfMetaModDate,
            rawEdits: buildPdfMetaRawEditsList()
        }
    }

    function clearAllPdfMetadataFields() {
        pdfMetaTitle = ""
        pdfMetaAuthor = ""
        pdfMetaSubject = ""
        pdfMetaKeywords = ""
        pdfMetaCreator = ""
        pdfMetaProducer = ""
        pdfMetaCreationDate = ""
        pdfMetaModDate = ""
        pdfMetaRawEdits = ({})
        pdfMetaCustomTags = []
        pdfMetaSyncRevision = pdfMetaSyncRevision + 1
        pdfMetaMode = "clear"
        markParamsDirty()
    }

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
        function onTextPreviewReady(filePath, pageIndex, p) {
            if (filePath !== docsPage.inputPath) return
            const key = filePath + "|" + pageIndex
            if (key !== docsPage.previewPendingKey) return
            docsPage.previewPendingKey = ""
            docsPage.lastPreviewKey = key
            docsPage.lastPreviewData = p
            docsPage.applyPreviewResult(p)
            if (docService.hasPdfRender && docsPage.previewTableRows.length === 0
                    && (docsPage.richPreviewForce || !docsPage.richPreviewSkipped))
                docService.requestRichPreview(filePath, pageIndex, docsPage.richPreviewForce)
        }
        function onRichPreviewSkipped(filePath) {
            if (filePath !== docsPage.inputPath) return
            docsPage.richPreviewSkipped = true
        }
        function onRichPreviewReady(filePath, p) {
            if (filePath !== docsPage.inputPath) return
            if (p && p.mode === "image" && p.imageUrl && p.imageUrl.length > 0) {
                docsPage.richPreviewSkipped = false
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
    // Logic forwarded to DocPreviewApi.js / DocFiles.js (same signatures as before).
    function markParamsDirty() { if (inputPath.length > 0) hasUnsavedChanges = true }
    function restartPreviewCopyTimer() { previewCopyTimer.restart() }
    function restartPreviewTimer() { previewTimer.restart() }
    function resetPdfView() { DocPreviewApi.resetPdfView(docsPage) }
    function colLetters(idx) { return DocPreviewApi.colLetters(docsPage, idx) }
    function selectedCellText() { return DocPreviewApi.selectedCellText(docsPage) }
    function applyPreviewResult(p) { DocPreviewApi.applyPreviewResult(docsPage, p) }
    function refreshPreview(pageIdx) { DocPreviewApi.refreshPreview(docsPage, pageIdx) }
    function refreshPreviewNow(pageIdx) { DocPreviewApi.refreshPreviewNow(docsPage, pageIdx) }
    function rebuildBatchTargets(preserveCurrent) { DocFiles.rebuildBatchTargets(docsPage, preserveCurrent) }
    function previewBatchItem(idx) { DocFiles.previewBatchItem(docsPage, idx) }
    function loadInputFile(path, preserveParams) { DocFiles.loadInputFile(docsPage, path, preserveParams) }
    function loadInputFiles(paths, append) { DocFiles.loadInputFiles(docsPage, paths, append) }
    function removeBatchItem(idx) { DocFiles.removeBatchItem(docsPage, idx) }
    function reserveUniqueOutputPath(candidate, reserved) { return DocFiles.reserveUniqueOutputPath(docsPage, candidate, reserved) }
    function computeBatchOutputPath(srcPath, index) { return DocFiles.computeBatchOutputPath(docsPage, srcPath, index) }
    function stripPathExt(fullPath) { return DocFiles.stripPathExt(docsPage, fullPath) }
    function applyOutputStem(stemText) { DocFiles.applyOutputStem(docsPage, stemText) }
    function updateOutputSuggestion() { DocFiles.updateOutputSuggestion(docsPage) }
    function clearLoadedFile() { DocFiles.clearLoadedFile(docsPage) }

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
    function browseInput(append) {
        const chosen = sysfetch.openFiles(
            "Documents (*.docx *.docm *.dotx *.dotm *.doc *.dot *.odt *.ott *.fodt *.rtf *.wps *.wpt *.ofd *.xps *.oxps *.pptx *.pptm *.ppsx *.ppsm *.potx *.potm *.ppam *.sldx *.sldm *.ppt *.pps *.pot *.odp *.otp *.fodp *.dps *.dpt *.xlsx *.xlsm *.xltx *.xltm *.xlam *.xlsb *.xls *.xlt *.ods *.ots *.fods *.et *.ett *.pdf *.csv *.tsv *.md *.markdown *.txt *.html *.htm *.epub *.mobi *.azw *.azw3 *.rst *.tex *.org *.adoc *.json *.yaml *.yml *.xml);;All Files (*)",
            (i18n.locale, i18n.tr("docs.selectInput"))
        )
        if (chosen && chosen.length > 0) {
            loadInputFiles(chosen, append === true)
        }
    }

    // Drops routed from the window-wide drop handler while a special tab is
    // active go straight into that tab's input list.
    function addToCompose(paths) {
        if (specialTab === "images-to-pdf") imagesToPdfPanel.addFiles(paths, true)
        else if (specialTab === "matrix-handout") matrixHandoutPanel.addFiles(paths, true)
    }

    // Mode bar styled like the media page: bold title + mode pills, with the
    // right margin kept clear for the floating queue button.
    Rectangle {
        id: docsModeBar
        // M-9: narrow windows hide the title before anything reaches the queue button.
        readonly property bool compact: width < 860

        Layout.fillWidth: true
        Layout.preferredHeight: 62
        color: theme.surfaceColor

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 156
            spacing: 10

            Label {
                visible: !docsModeBar.compact
                text: (i18n.locale, i18n.tr("docs.title"))
                color: theme.textColor
                font.pixelSize: 16
                font.weight: Font.Bold
            }
            Item { Layout.preferredWidth: 8; visible: !docsModeBar.compact }

            PillButton {
                iconName: "exchange-alt"
                text: (i18n.locale, i18n.tr("docs.tab.convert"))
                active: docsPage.specialTab === "convert"
                verticalPadding: 6
                onClicked: docsPage.specialTab = "convert"
            }
            PillButton {
                iconName: "file-pdf"
                text: (i18n.locale, i18n.tr("docs.tab.imagesToPdf"))
                active: docsPage.specialTab === "images-to-pdf"
                verticalPadding: 6
                onClicked: docsPage.specialTab = "images-to-pdf"
            }
            PillButton {
                iconName: "th"
                text: (i18n.locale, i18n.tr("docs.tab.matrix"))
                active: docsPage.specialTab === "matrix-handout"
                verticalPadding: 6
                onClicked: docsPage.specialTab = "matrix-handout"
            }

            Item { Layout.fillWidth: true }
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    DocComposePanel {
        id: imagesToPdfPanel
        mode: "images-to-pdf"
        visible: docsPage.specialTab === "images-to-pdf"
        Layout.fillWidth: true
        Layout.fillHeight: true
    }

    DocComposePanel {
        id: matrixHandoutPanel
        mode: "matrix-handout"
        visible: docsPage.specialTab === "matrix-handout"
        Layout.fillWidth: true
        Layout.fillHeight: true
    }

    // Left: Document Drop & Live Text Preview
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0
        visible: docsPage.specialTab === "convert"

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
                    if (!drop.hasUrls) return
                    const paths = sysfetch.localPathsFromUrls(drop.urls)
                    if (paths.length > 0) {
                        appShell.recordRecentFiles(paths)
                        docsPage.loadInputFiles(paths, docsPage.batchMode)
                    }
                }
            }

            DocEmptyState {
                page: docsPage
                visible: docsPage.inputPath.length === 0
            }

            // Rendered PDF Page Preview (with zoom, pan & multi-page switcher)
            DocPdfPreview {
                page: docsPage
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "image" && docsPage.previewImageUrl.length > 0
                batchStripHeight: docsBatchStrip.height
            }

            // White-Background Native Excel-Style Spreadsheet Preview
            DocSheetPreview {
                page: docsPage
                visible: docsPage.inputPath.length > 0 && docsPage.previewTableRows.length > 0
                batchStripHeight: docsBatchStrip.height
            }

            // Unified Lightweight Read-Only Text / RichText / Markdown / Code Preview (zero TextArea scroll lag!)
            DocTextPreview {
                page: docsPage
                visible: docsPage.inputPath.length > 0
                         && docsPage.previewTableRows.length === 0
                         && (docsPage.previewMode === "markdown"
                             || docsPage.previewMode === "richtext"
                             || docsPage.previewMode === "plain"
                             || docsPage.previewMode === "code")
                         && docsPage.previewText.length > 0
                batchStripHeight: docsBatchStrip.height
            }

            // Subtle High-Fidelity Office Page Rendering Pill (or the large-file
            // "preview skipped" affordance)
            DocRenderHint {
                page: docsPage
                visible: docsPage.inputPath.length > 0
                         && (docService.previewLoading || docsPage.previewPending
                             || docsPage.richPreviewSkipped)
            }

            // Binary Document Fallback Card (when no native preview is available)
            DocBinaryCard {
                page: docsPage
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "none"
            }

            // Bottom Metadata Strip (single-file mode)
            DocMetadataBar {
                page: docsPage
                visible: docsPage.inputPath.length > 0 && !docsPage.batchMode
            }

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

                    // The mode bar already carries the page title and the active
                    // mode, so the inspector starts right with the options (the
                    // old 66 px band only existed to clear the floating queue
                    // button, which now sits in the mode bar).
                    Item { Layout.preferredHeight: 4 }

                    // Target Format Selection (primary formats visible; Office 97-2003 & sub-formats collapsed by default)
                    DocTargetFormatCard {
                        page: docsPage
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                    }

                    // Image Export Options (shown when target is PNG / JPG / WEBP!)
                    DocImageExportCard {
                        page: docsPage
                        visible: docService.isImageTarget(docsPage.currentTargetExt())
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                    }

                    // PDF Metadata Inspector & Editor (shown when input or target is PDF)
                    DocPdfMetadataCard {
                        page: docsPage
                        visible: docsPage.showPdfMetadataCard
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                    }

                    Item { Layout.preferredHeight: 8 }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            // Pinned Bottom Output & Action Footer
            DocExportFooter {
                page: docsPage
                Layout.fillWidth: true
                Layout.margins: 16
            }
        }
    }
    } // convert tab
}
