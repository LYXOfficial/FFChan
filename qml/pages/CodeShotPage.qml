import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "codeshot"

RowLayout {
    id: codeShotPage
    spacing: 0

    property string currentLanguageId: "cpp"
    property string currentThemeId: "one-dark"
    property string currentFrameId: "window"
    property string fontFamily: codeShot.defaultFontFamily()
    // "" = auto-pick a CJK fallback, "none" = disabled, otherwise an explicit family.
    property string fallbackFontFamily: ""
    readonly property string resolvedFallbackFont: codeShot.resolvedFallbackFont(fontFamily, fallbackFontFamily)
    property int fontSize: 15
    property int padding: 26
    property bool lineNumbers: true
    property bool highlight: true
    // Pagination / horizontal-overflow options (mirrors CodeShotService).
    property string pageMode: "off"
    property int pageHeight: 5120
    property int pageLines: 100
    property string wrapMode: "wrap"
    property int maxLineWidth: 1600
    property string highlightedHtml: ""
    property string widthText: ""
    property string heightText: ""
    property bool aspectLocked: true
    property string canvasDriver: "auto"
    property string windowTitle: "main.cpp"
    property string openedFileName: ""
    property bool hasUnsavedChanges: false
    property bool loadingCodeFile: false
    property string statusText: ""
    property bool statusOk: true
    property string lastExportedPath: ""

    readonly property var languageModel: codeShot.languages()
    readonly property var themeModel: codeShot.themes()
    readonly property var frameModel: [
        { id: "plain", name: (i18n.locale, i18n.tr("codeShot.frame.plain")) },
        { id: "rounded", name: (i18n.locale, i18n.tr("codeShot.frame.rounded")) },
        { id: "window", name: (i18n.locale, i18n.tr("codeShot.frame.window")) }
    ]
    readonly property var pageModeModel: [
        { id: "off", name: (i18n.locale, i18n.tr("codeShot.pageMode.off")) },
        { id: "height", name: (i18n.locale, i18n.tr("codeShot.pageMode.height")) },
        { id: "lines", name: (i18n.locale, i18n.tr("codeShot.pageMode.lines")) }
    ]
    readonly property var activeTheme: themeModel.length > 0
        ? themeModel[Math.max(0, Math.min(optionsSection.themeCombo.currentIndex, themeModel.length - 1))]
        : ({ background: "#282c34", foreground: "#abb2bf", comment: "#5c6370",
             keyword: "#c678dd", string: "#98c379", function: "#61afef",
             accent: "#61afef", lineNumber: "#4b5263" })

    function indexOfId(model, id) {
        for (let i = 0; i < model.length; ++i) {
            if (model[i].id === id) return i
        }
        return 0
    }

    function idAt(model, index) {
        if (index >= 0 && index < model.length && model[index].id !== undefined)
            return model[index].id
        return ""
    }

    function intOrZero(text) {
        const parsed = parseInt(text)
        return isNaN(parsed) ? 0 : parsed
    }

    function buildOptions() {
        return {
            code: editorPane.codeEditor.text,
            language: idAt(languageModel, editorPane.languageCombo.currentIndex),
            theme: idAt(themeModel, optionsSection.themeCombo.currentIndex),
            frame: idAt(frameModel, optionsSection.frameCombo.currentIndex),
            fontFamily: codeShotPage.fontFamily,
            fallbackFontFamily: codeShotPage.fallbackFontFamily,
            fontSize: codeShotPage.fontSize,
            lineNumbers: codeShotPage.lineNumbers,
            highlight: codeShotPage.highlight,
            padding: codeShotPage.padding,
            width: intOrZero(codeShotPage.widthText),
            height: intOrZero(codeShotPage.heightText),
            title: codeShotPage.windowTitle,
            tabSize: codeShotPage.currentTabSize(),
            pageMode: codeShotPage.pageMode,
            pageHeight: codeShotPage.pageHeight,
            pageLines: codeShotPage.pageLines,
            wrapMode: codeShotPage.wrapMode,
            maxLineWidthPx: codeShotPage.maxLineWidth
        }
    }

    function currentTabSize() {
        return editorPane.tabSizeCombo.currentIndex === 0 ? 2
               : editorPane.tabSizeCombo.currentIndex === 1 ? 4 : 8
    }

    function refreshHighlight() {
        codeShotPage.highlightedHtml = codeShot.highlightHtml(
            editorPane.codeEditor.text,
            codeShotPage.idAt(codeShotPage.languageModel, editorPane.languageCombo.currentIndex),
            codeShotPage.idAt(codeShotPage.themeModel, optionsSection.themeCombo.currentIndex),
            codeShotPage.highlight,
            codeShotPage.currentTabSize())
    }

    // Debounced re-highlight requested by the editor as the user types.
    function requestHighlight() {
        highlightTimer.restart()
    }

    // Canvas sides are hard-clamped to 5120 px; a clamped value must be written
    // back into the field so the UI never shows a size that is not used.
    function clampCanvasSide(value) {
        const parsed = intOrZero(value)
        return Math.max(0, Math.min(5120, parsed))
    }

    function setCanvasSize(width, height) {
        const w = width > 0 ? clampCanvasSide(width) : 0
        const h = height > 0 ? clampCanvasSide(height) : 0
        codeShotPage.widthText = w > 0 ? String(w) : ""
        codeShotPage.heightText = h > 0 ? String(h) : ""
        canvasSection.canvasWidthField.text = codeShotPage.widthText
        canvasSection.canvasHeightField.text = codeShotPage.heightText
        codeShotPage.canvasDriver = w > 0 ? "width" : (h > 0 ? "height" : "auto")
        codeShotPage.requestPreview()
    }

    function setCanvasWidth(width) {
        codeShotPage.widthText = String(clampCanvasSide(width))
        canvasSection.canvasWidthField.text = codeShotPage.widthText
        codeShotPage.canvasDriver = "width"
        if (codeShotPage.aspectLocked) {
            codeShotPage.syncCanvasFrom("width")
        } else {
            codeShotPage.heightText = ""
            canvasSection.canvasHeightField.text = ""
        }
        codeShotPage.requestPreview()
    }

    function resetCanvasSize() {
        codeShotPage.canvasDriver = "auto"
        setCanvasSize(0, 0)
    }

    // Keep width/height proportional to the natural rendered card. Returns true
    // when a field was actually rewritten (so the caller can schedule a render).
    function syncCanvasFrom(driver) {
        if (!codeShotPage.aspectLocked) return false
        const naturalWidth = codeShot.naturalWidth
        const naturalHeight = codeShot.naturalHeight
        if (naturalWidth <= 0 || naturalHeight <= 0) return false

        if (driver === "width") {
            let width = intOrZero(codeShotPage.widthText)
            if (width <= 0) return false
            if (width > 5120) {
                width = 5120
                const clampedString = String(width)
                if (codeShotPage.widthText !== clampedString) {
                    codeShotPage.widthText = clampedString
                    canvasSection.canvasWidthField.text = clampedString
                }
            }
            let height = Math.max(1, Math.round(width * naturalHeight / naturalWidth))
            if (height > 5120) {
                height = 5120
                width = Math.max(1, Math.round(5120 * naturalWidth / naturalHeight))
                const widthString = String(width)
                if (codeShotPage.widthText !== widthString) {
                    codeShotPage.widthText = widthString
                    canvasSection.canvasWidthField.text = widthString
                }
            }
            const heightString = String(height)
            if (codeShotPage.heightText !== heightString) {
                codeShotPage.heightText = heightString
                canvasSection.canvasHeightField.text = heightString
                return true
            }
            return false
        }

        if (driver === "height") {
            let height = intOrZero(codeShotPage.heightText)
            if (height <= 0) return false
            if (height > 5120) {
                height = 5120
                const clampedString = String(height)
                if (codeShotPage.heightText !== clampedString) {
                    codeShotPage.heightText = clampedString
                    canvasSection.canvasHeightField.text = clampedString
                }
            }
            let width = Math.max(1, Math.round(height * naturalWidth / naturalHeight))
            if (width > 5120) {
                width = 5120
                height = Math.max(1, Math.round(5120 * naturalHeight / naturalWidth))
                const heightString = String(height)
                if (codeShotPage.heightText !== heightString) {
                    codeShotPage.heightText = heightString
                    canvasSection.canvasHeightField.text = heightString
                }
            }
            const widthString = String(width)
            if (codeShotPage.widthText !== widthString) {
                codeShotPage.widthText = widthString
                canvasSection.canvasWidthField.text = widthString
                return true
            }
            return false
        }
        return false
    }

    function refreshCanvasRatio() {
        if (!codeShotPage.aspectLocked) return
        if (codeShotPage.canvasDriver === "auto") return
        if (syncCanvasFrom(codeShotPage.canvasDriver))
            codeShotPage.requestPreview()
    }

    // Load a local text/code file into the editor. Used by the "Open Code File"
    // button and by drag-and-drop routing from MainWindow (which prefers this
    // page when a dropped file is also an office document).
    function openCodePath(path) {
        if (!path || path.length === 0) return false
        const result = codeShot.readCodeFile(path)
        if (!result.ok) {
            showStatus(false, (i18n.locale, i18n.tr("codeShot.openFailed")) + ": "
                             + (i18n.locale, i18n.tr(result.errorKey)))
            return false
        }
        codeShotPage.loadingCodeFile = true
        editorPane.codeEditor.text = result.text
        const languageId = result.language
        editorPane.languageCombo.currentIndex = codeShotPage.indexOfId(codeShotPage.languageModel, languageId)
        codeShotPage.currentLanguageId = languageId
        codeShotPage.windowTitle = result.fileName
        codeShotPage.openedFileName = result.fileName
        codeShotPage.hasUnsavedChanges = false
        codeShotPage.loadingCodeFile = false
        codeShotPage.refreshHighlight()
        codeShotPage.requestPreview()
        showStatus(true, (i18n.locale, i18n.tr("codeShot.opened")) + " " + result.fileName)
        return true
    }

    function openCodeFile() {
        const path = sysfetch.openFile((i18n.locale, i18n.tr("codeShot.codeFilter")),
                                       (i18n.locale, i18n.tr("codeShot.openFile")))
        if (!path || path.length === 0) return
        openCodePath(path)
    }

    function openPreviewLightbox() {
        previewLightbox.open()
    }

    function closePreviewLightbox() {
        previewLightbox.close()
    }

    function requestPreview() {
        previewTimer.restart()
    }

    function renderPreviewNow() {
        codeShot.updatePreview(buildOptions())
    }

    function showStatus(ok, text) {
        codeShotPage.statusOk = ok
        codeShotPage.statusText = text
        statusTimer.restart()
    }

    Component.onCompleted: {
        editorPane.languageCombo.currentIndex = indexOfId(languageModel, "cpp")
        optionsSection.themeCombo.currentIndex = indexOfId(themeModel, "one-dark")
        optionsSection.frameCombo.currentIndex = indexOfId(frameModel, "window")
        optionsSection.pageModeCombo.currentIndex = indexOfId(pageModeModel, "off")
        codeShotPage.fontFamily = codeShot.defaultFontFamily()
        codeShotPage.refreshHighlight()
        Qt.callLater(codeShotPage.renderPreviewNow)
    }

    Timer {
        id: previewTimer
        interval: 160
        repeat: false
        onTriggered: codeShotPage.renderPreviewNow()
    }

    Timer {
        id: statusTimer
        interval: 4200
        repeat: false
        onTriggered: codeShotPage.statusText = ""
    }

    Timer {
        id: highlightTimer
        interval: 120
        repeat: false
        onTriggered: codeShotPage.refreshHighlight()
    }

    Connections {
        target: codeShot
        function onPreviewChanged() {
            codeShotPage.refreshCanvasRatio()
        }
    }

    // ================= LEFT: CODE EDITOR =================
    CodeShotEditorPane {
        id: editorPane
        page: codeShotPage
        Layout.fillWidth: true
        Layout.fillHeight: true
    }

    Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

    // ================= RIGHT: PREVIEW + EXPORT OPTIONS =================
    Rectangle {
        Layout.preferredWidth: 366
        Layout.fillHeight: true
        color: theme.surfaceColor

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            CodeShotPreviewPane {
                id: previewPane
                page: codeShotPage
                Layout.fillWidth: true
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    width: parent.width
                    spacing: 14

                    Item { Layout.preferredHeight: 2 }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        spacing: 13

                        CodeShotEditorOptions {
                            id: optionsSection
                            page: codeShotPage
                            Layout.fillWidth: true
                        }

                        CodeShotFontSection {
                            id: fontSection
                            page: codeShotPage
                            Layout.fillWidth: true
                        }

                        CodeShotCanvasSection {
                            id: canvasSection
                            page: codeShotPage
                            Layout.fillWidth: true
                        }
                    }
                }
            }

            CodeShotExportFooter {
                id: exportFooter
                page: codeShotPage
                Layout.fillWidth: true
            }
        }
    }

    readonly property bool lightboxOpen: previewLightbox.opened

    CodeShotLightbox {
        id: previewLightbox
        previewImageItem: previewPane.previewImageItem
    }
}
