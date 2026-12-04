import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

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
    property string statusText: ""
    property bool statusOk: true
    property string lastExportedPath: ""
    // C++ emits stable warning tokens; the visible copy is localised here instead
    // of showing the Chinese diagnostic string from CodeShotService.
    readonly property string previewWarningText: {
        const _locale = i18n.locale
        const codes = codeShot.previewWarningCodes
        if (!codes || codes.length === 0) return codeShot.previewWarning
        let parts = []
        for (let i = 0; i < codes.length; ++i) {
            const copy = codeShotPage.warningCopy(codes[i])
            if (copy.length > 0) parts.push(copy)
        }
        return parts.join("\n")
    }

    // Literal i18n keys (the lint pass verifies every key exists); C++ only sends
    // stable tokens such as "autoCanvasExpanded".
    function warningCopy(code) {
        if (code === "autoCanvasExpanded") return i18n.tr("codeShot.warning.autoCanvasExpanded")
        if (code === "longEdgeClamped") return i18n.tr("codeShot.warning.longEdgeClamped")
        if (code === "singleSideClamped") return i18n.tr("codeShot.warning.singleSideClamped")
        if (code === "pixelBudgetClamped") return i18n.tr("codeShot.warning.pixelBudgetClamped")
        return ""
    }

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
        ? themeModel[Math.max(0, Math.min(themeBox.currentIndex, themeModel.length - 1))]
        : ({ background: "#282c34", foreground: "#abb2bf", comment: "#5c6370",
             keyword: "#c678dd", string: "#98c379", function: "#61afef",
             accent: "#61afef", lineNumber: "#4b5263" })

    readonly property string sampleCode: "#include <QImage>\n" +
        "#include <QPainter>\n" +
        "\n" +
        "// Zero-dependency code screenshots, right inside FFChan.\n" +
        "struct Theme {\n" +
        "    QString name;\n" +
        "    QColor background;\n" +
        "};\n" +
        "\n" +
        "int main() {\n" +
        "    const QList<Theme> themes = {\n" +
        "        {\"One Dark\", QColor(\"#282c34\")},\n" +
        "        {\"Dracula\",  QColor(\"#282a36\")},\n" +
        "        {\"Nord\",     QColor(\"#2e3440\")}\n" +
        "    };\n" +
        "\n" +
        "    for (const auto &theme : themes)\n" +
        "        qInfo() << \"Rendering\" << theme.name;\n" +
        "\n" +
        "    return 0;\n" +
        "}\n"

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
            code: editor.text,
            language: idAt(languageModel, languageBox.currentIndex),
            theme: idAt(themeModel, themeBox.currentIndex),
            frame: idAt(frameModel, frameBox.currentIndex),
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
        return tabSizeBox.currentIndex === 0 ? 2
               : tabSizeBox.currentIndex === 1 ? 4 : 8
    }

    function refreshHighlight() {
        codeShotPage.highlightedHtml = codeShot.highlightHtml(
            editor.text,
            codeShotPage.idAt(codeShotPage.languageModel, languageBox.currentIndex),
            codeShotPage.idAt(codeShotPage.themeModel, themeBox.currentIndex),
            codeShotPage.highlight,
            codeShotPage.currentTabSize())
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
        widthField.text = codeShotPage.widthText
        heightField.text = codeShotPage.heightText
        codeShotPage.canvasDriver = w > 0 ? "width" : (h > 0 ? "height" : "auto")
        codeShotPage.requestPreview()
    }

    function setCanvasWidth(width) {
        codeShotPage.widthText = String(clampCanvasSide(width))
        widthField.text = codeShotPage.widthText
        codeShotPage.canvasDriver = "width"
        if (codeShotPage.aspectLocked) {
            codeShotPage.syncCanvasFrom("width")
        } else {
            codeShotPage.heightText = ""
            heightField.text = ""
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
                    widthField.text = clampedString
                }
            }
            let height = Math.max(1, Math.round(width * naturalHeight / naturalWidth))
            if (height > 5120) {
                height = 5120
                width = Math.max(1, Math.round(5120 * naturalWidth / naturalHeight))
                const widthString = String(width)
                if (codeShotPage.widthText !== widthString) {
                    codeShotPage.widthText = widthString
                    widthField.text = widthString
                }
            }
            const heightString = String(height)
            if (codeShotPage.heightText !== heightString) {
                codeShotPage.heightText = heightString
                heightField.text = heightString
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
                    heightField.text = clampedString
                }
            }
            let width = Math.max(1, Math.round(height * naturalWidth / naturalHeight))
            if (width > 5120) {
                width = 5120
                height = Math.max(1, Math.round(5120 * naturalHeight / naturalWidth))
                const heightString = String(height)
                if (codeShotPage.heightText !== heightString) {
                    codeShotPage.heightText = heightString
                    heightField.text = heightString
                }
            }
            const widthString = String(width)
            if (codeShotPage.widthText !== widthString) {
                codeShotPage.widthText = widthString
                widthField.text = widthString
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
        editor.text = result.text
        const languageId = result.language
        languageBox.currentIndex = codeShotPage.indexOfId(codeShotPage.languageModel, languageId)
        codeShotPage.currentLanguageId = languageId
        codeShotPage.windowTitle = result.fileName
        codeShotPage.openedFileName = result.fileName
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

    function exportPng() {
        const suggested = sysfetch.joinPath(sysfetch.picturesDir(), "code-screenshot.png")
        let path = sysfetch.saveFile((i18n.locale, i18n.tr("codeShot.pngFilter")),
                                     (i18n.locale, i18n.tr("codeShot.exportTitle")),
                                     suggested)
        if (!path || path.length === 0) return
        if (sysfetch.fileExtension(path).length === 0) path += ".png"
        const paths = codeShot.exportImages(buildOptions(), path)
        if (paths.length > 0) {
            codeShotPage.lastExportedPath = paths[0]
            if (paths.length > 1) {
                showStatus(true, (i18n.locale, i18n.tr("codeShot.savedPages"))
                                 .arg(paths.length).arg(codeShot.previewWidth).arg(codeShot.previewHeight))
            } else {
                showStatus(true, (i18n.locale, i18n.tr("codeShot.saved")) + " · "
                                 + codeShot.previewWidth + "×" + codeShot.previewHeight)
            }
        } else {
            showStatus(false, (i18n.locale, i18n.tr("codeShot.exportFailed"))
                             + (codeShot.lastMessage.length > 0 ? ": " + codeShot.lastMessage : ""))
        }
    }

    function copyImage() {
        if (codeShot.copyToClipboard(buildOptions())) {
            showStatus(true, (i18n.locale, i18n.tr("codeShot.copied")))
        } else {
            showStatus(false, (i18n.locale, i18n.tr("codeShot.copyFailed"))
                             + (codeShot.lastMessage.length > 0 ? ": " + codeShot.lastMessage : ""))
        }
    }

    Component.onCompleted: {
        languageBox.currentIndex = indexOfId(languageModel, "cpp")
        themeBox.currentIndex = indexOfId(themeModel, "one-dark")
        frameBox.currentIndex = indexOfId(frameModel, "window")
        pageModeBox.currentIndex = indexOfId(pageModeModel, "off")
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

    FontMetrics {
        id: editorMetrics
        font: editor.font
    }

    // ================= LEFT: CODE EDITOR =================
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 18
            anchors.rightMargin: 14
            anchors.topMargin: 18
            anchors.bottomMargin: 16
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3

                    Label {
                        text: (i18n.locale, i18n.tr("codeShot.title"))
                        color: theme.textColor
                        font.pixelSize: 22
                        font.weight: Font.Bold
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("codeShot.subtitle"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }

                PillButton {
                    iconName: "folder-open"
                    text: (i18n.locale, i18n.tr("codeShot.openFile"))
                    verticalPadding: 6
                    horizontalPadding: 11
                    onClicked: codeShotPage.openCodeFile()
                }

                PillButton {
                    iconName: "undo"
                    text: codeShotPage.width > 860
                          ? (i18n.locale, i18n.tr("codeShot.resetSample")) : ""
                    verticalPadding: 6
                    horizontalPadding: 11
                    onClicked: {
                        editor.text = codeShotPage.sampleCode
                        codeShotPage.openedFileName = ""
                        codeShotPage.requestPreview()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 14
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.borderColor
                clip: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 12
                        spacing: 8

                        Label {
                            text: (i18n.locale, i18n.tr("codeShot.language"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                        }

                        AppComboBox {
                            id: languageBox
                            Layout.preferredWidth: 148
                            model: codeShotPage.languageModel
                            textRole: "name"
                            onActivated: {
                                codeShotPage.currentLanguageId = codeShotPage.idAt(codeShotPage.languageModel, currentIndex)
                                codeShotPage.refreshHighlight()
                                codeShotPage.requestPreview()
                            }
                        }

                        Label {
                            text: (i18n.locale, i18n.tr("codeShot.tabSize"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                        }


                        AppComboBox {
                            id: tabSizeBox
                            Layout.preferredWidth: 78
                            model: ["2", "4", "8"]
                            currentIndex: 1
                            onActivated: {
                                codeShotPage.refreshHighlight()
                                codeShotPage.requestPreview()
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Label {
                            visible: codeShotPage.width > 900
                            Layout.maximumWidth: 160
                            text: codeShotPage.openedFileName.length > 0
                                  ? codeShotPage.openedFileName
                                  : editor.lineCount + " " + (i18n.locale, i18n.tr("codeShot.lines"))
                                    + " · " + editor.length + " " + (i18n.locale, i18n.tr("codeShot.chars"))
                            color: codeShotPage.openedFileName.length > 0
                                   ? theme.accentTextColor : theme.mutedTextColor
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: theme.borderColor
                    }

                    ScrollView {
                        id: editorScroll
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        background: Rectangle {
                            color: codeShotPage.activeTheme.background || "#282c34"
                        }

                        TextArea {
                            id: editor
                            objectName: "codeEditor"
                            width: Math.max(editorScroll.availableWidth, implicitWidth)
                            text: codeShotPage.sampleCode
                            wrapMode: TextEdit.NoWrap
                            selectByMouse: true
                            persistentSelection: true
                            padding: 16
                            color: codeShotPage.highlightedHtml.length > 0
                                   ? "transparent"
                                   : (codeShotPage.activeTheme.foreground || "#abb2bf")
                            selectionColor: Qt.rgba(0.38, 0.55, 0.95, 0.35)
                            selectedTextColor: "transparent"
                            placeholderText: (i18n.locale, i18n.tr("codeShot.editorHint"))
                            placeholderTextColor: codeShotPage.activeTheme.comment || "#5c6370"
                            font.family: codeShotPage.fontFamily
                            font.pixelSize: 13
                            tabStopDistance: editorMetrics.advanceWidth(" ")
                                             * codeShotPage.currentTabSize()
                            background: null
                            onTextChanged: {
                                codeShotPage.requestPreview()
                                // Debounce the full-document lexer pass: running it
                                // synchronously per keystroke made large files stutter.
                                highlightTimer.restart()
                            }

                            // Token layer painted underneath the transparent text.
                            Text {
                                id: highlightedCode
                                x: editor.leftPadding
                                y: editor.topPadding
                                width: Math.max(0, editor.width - editor.leftPadding - editor.rightPadding)
                                text: codeShotPage.highlightedHtml
                                textFormat: Text.RichText
                                wrapMode: Text.NoWrap
                                font: editor.font
                                color: codeShotPage.activeTheme.foreground || "#abb2bf"
                                visible: codeShotPage.highlightedHtml.length > 0
                            }

                            cursorDelegate: Rectangle {
                                width: 1
                                color: codeShotPage.activeTheme.foreground || "#abb2bf"
                            }

                            Keys.onTabPressed: (event) => {
                                const position = editor.cursorPosition
                                const spaces = " ".repeat(codeShotPage.currentTabSize())
                                editor.insert(position, spaces)
                                editor.cursorPosition = position + spaces.length
                                event.accepted = true
                            }

                            TextContextMenuArea {
                                editor: editor
                                contextMenu: codeMenu
                            }

                            AppContextMenu {
                                id: codeMenu
                                editor: editor
                            }
                        }
                    }
                }
            }
        }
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

            // Keep the inspector clear of the floating queue button.
            Item { Layout.preferredHeight: 62 }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 10
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("codeShot.preview"))
                    color: theme.textColor
                    font.pixelSize: 15
                    font.weight: Font.Bold
                }

                Label {
                    text: codeShot.previewRevision > 0
                          ? codeShot.previewWidth + " × " + codeShot.previewHeight
                          : "—"
                    color: theme.accentTextColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }

                // Multi-page shots preview only the first page; this badge
                // reports how many files the export will write.
                Rectangle {
                    objectName: "pageBadge"
                    visible: codeShot.pageCount > 1
                    implicitWidth: pageBadgeLabel.implicitWidth + 12
                    implicitHeight: 20
                    radius: 10
                    color: theme.accentSoftColor

                    Label {
                        id: pageBadgeLabel
                        anchors.centerIn: parent
                        text: (i18n.locale, i18n.tr("codeShot.pageBadge")).arg(codeShot.pageCount)
                        color: theme.accentTextColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 216
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                radius: 12
                color: theme.subtleColor
                border.width: 1
                border.color: theme.borderColor
                clip: true

                Image {
                    id: previewImage
                    anchors.fill: parent
                    anchors.margins: 10
                    source: codeShot.previewRevision > 0
                            ? "image://codeshot/preview?v=" + codeShot.previewRevision
                            : ""
                    cache: false
                    asynchronous: false
                    smooth: true
                    mipmap: true
                    fillMode: Image.PreserveAspectFit
                }

                Label {
                    visible: codeShot.previewRevision === 0
                    anchors.centerIn: parent
                    text: (i18n.locale, i18n.tr("codeShot.previewHint"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                }

                Rectangle {
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: 8
                    width: 26
                    height: 26
                    radius: 8
                    color: theme.surfaceColor
                    border.width: 1
                    border.color: theme.borderColor
                    opacity: previewHover.hovered ? 1.0 : 0.72

                    FaIcon {
                        anchors.centerIn: parent
                        name: "expand-arrows-alt"
                        size: 11
                        color: theme.accentTextColor
                    }
                }

                Label {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 8
                    visible: previewHover.hovered && codeShot.previewRevision > 0
                    text: (i18n.locale, i18n.tr("codeShot.enlarge"))
                    color: "#f0f0f0"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }

                HoverHandler {
                    id: previewHover
                    cursorShape: Qt.PointingHandCursor
                }

                TapHandler {
                    onTapped: codeShotPage.openPreviewLightbox()
                }
            }

            // Long files / clamped canvases report here instead of failing silently.
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 6
                visible: codeShotPage.previewWarningText.length > 0
                text: codeShotPage.previewWarningText
                color: "#E59400"
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }

            // A very tall auto canvas is intentionally kept readable, so the
            // scaled-down preview looks like a narrow strip.
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 2
                visible: codeShotPage.widthText.length === 0
                         && codeShotPage.heightText.length === 0
                         && codeShot.naturalHeight > 5120
                text: (i18n.locale, i18n.tr("codeShot.previewStripHint"))
                color: theme.mutedTextColor
                font.pixelSize: 10
                wrapMode: Text.WordWrap
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                Layout.topMargin: 12
                color: theme.borderColor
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

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                text: (i18n.locale, i18n.tr("codeShot.theme"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }

                            AppComboBox {
                                id: themeBox
                                Layout.fillWidth: true
                                model: codeShotPage.themeModel
                                textRole: "name"
                                onActivated: {
                                    codeShotPage.currentThemeId = codeShotPage.idAt(codeShotPage.themeModel, currentIndex)
                                    codeShotPage.refreshHighlight()
                                    codeShotPage.requestPreview()
                                }
                            }

                            Row {
                                spacing: 5

                                Repeater {
                                    model: [codeShotPage.activeTheme.background,
                                            codeShotPage.activeTheme.keyword,
                                            codeShotPage.activeTheme.string,
                                            codeShotPage.activeTheme.function,
                                            codeShotPage.activeTheme.comment]

                                    Rectangle {
                                        width: 22
                                        height: 14
                                        radius: 4
                                        color: modelData
                                        border.width: 1
                                        border.color: theme.borderColor
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                text: (i18n.locale, i18n.tr("codeShot.frame"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }

                            AppComboBox {
                                id: frameBox
                                Layout.fillWidth: true
                                model: codeShotPage.frameModel
                                textRole: "name"
                                onActivated: {
                                    codeShotPage.currentFrameId = codeShotPage.idAt(codeShotPage.frameModel, currentIndex)
                                    codeShotPage.requestPreview()
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: codeShotPage.currentFrameId === "window"

                            Label {
                                text: (i18n.locale, i18n.tr("codeShot.windowTitle"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }

                            AppTextField {
                                Layout.fillWidth: true
                                text: codeShotPage.windowTitle
                                placeholderText: (i18n.locale, i18n.tr("codeShot.windowTitlePlaceholder"))
                                onTextEdited: {
                                    codeShotPage.windowTitle = text
                                    codeShotPage.requestPreview()
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("codeShot.lineNumbers"))
                                color: theme.textColor
                                font.pixelSize: 13
                            }

                            AppSwitch {
                                id: lineNumbersSwitch
                                checked: codeShotPage.lineNumbers
                                onToggled: {
                                    codeShotPage.lineNumbers = checked
                                    codeShotPage.requestPreview()
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("codeShot.highlight"))
                                color: theme.textColor
                                font.pixelSize: 13
                            }

                            AppSwitch {
                                id: highlightSwitch
                                checked: codeShotPage.highlight
                                onToggled: {
                                    codeShotPage.highlight = checked
                                    codeShotPage.refreshHighlight()
                                    codeShotPage.requestPreview()
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label {
                                    text: (i18n.locale, i18n.tr("codeShot.pageMode"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }
                                HelpTip {
                                    Layout.alignment: Qt.AlignVCenter
                                    text: (i18n.locale, i18n.tr("codeShot.help.pageMode"))
                                }
                            }

                            AppComboBox {
                                id: pageModeBox
                                objectName: "pageModeBox"
                                Layout.fillWidth: true
                                model: codeShotPage.pageModeModel
                                textRole: "name"
                                onActivated: {
                                    codeShotPage.pageMode = codeShotPage.idAt(codeShotPage.pageModeModel, currentIndex)
                                    codeShotPage.requestPreview()
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: codeShotPage.pageMode === "height"

                                Label {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("codeShot.pageHeight"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }

                                AppSpinBox {
                                    id: pageHeightSpin
                                    objectName: "pageHeightSpin"
                                    Layout.preferredWidth: 140
                                    from: 200
                                    to: 5120
                                    stepSize: 64
                                    suffix: "px"
                                    value: codeShotPage.pageHeight
                                    onValueModified: (v) => {
                                        codeShotPage.pageHeight = v
                                        codeShotPage.requestPreview()
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: codeShotPage.pageMode === "lines"

                                Label {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("codeShot.pageLines"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }

                                AppSpinBox {
                                    id: pageLinesSpin
                                    objectName: "pageLinesSpin"
                                    Layout.preferredWidth: 140
                                    from: 10
                                    to: 1000
                                    stepSize: 5
                                    value: codeShotPage.pageLines
                                    onValueModified: (v) => {
                                        codeShotPage.pageLines = v
                                        codeShotPage.requestPreview()
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("codeShot.wrap"))
                                color: theme.textColor
                                font.pixelSize: 13
                            }

                            AppSwitch {
                                id: wrapSwitch
                                objectName: "wrapSwitch"
                                checked: codeShotPage.wrapMode === "wrap"
                                onToggled: {
                                    codeShotPage.wrapMode = checked ? "wrap" : "nowrap"
                                    codeShotPage.requestPreview()
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("codeShot.maxLineWidth"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            HelpTip {
                                Layout.alignment: Qt.AlignVCenter
                                text: (i18n.locale, i18n.tr("codeShot.help.maxLineWidth"))
                            }


                            AppSpinBox {
                                id: maxLineWidthSpin
                                objectName: "maxLineWidthSpin"
                                Layout.preferredWidth: 140
                                from: 200
                                to: 5120
                                stepSize: 100
                                suffix: "px"
                                value: codeShotPage.maxLineWidth
                                onValueModified: (v) => {
                                    codeShotPage.maxLineWidth = v
                                    codeShotPage.requestPreview()
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                text: (i18n.locale, i18n.tr("codeShot.font"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Label {
                                    Layout.fillWidth: true
                                    text: codeShotPage.fontFamily
                                    color: theme.textColor
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }

                                PillButton {
                                    iconName: "font"
                                    text: (i18n.locale, i18n.tr("codeShot.chooseFont"))
                                    horizontalPadding: 10
                                    verticalPadding: 4
                                    onClicked: codeFontPicker.openWithFont(codeShotPage.fontFamily)
                                }
                            }
                        }


                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Label {
                                    text: (i18n.locale, i18n.tr("codeShot.fallbackFont"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }

                                HelpTip {
                                    Layout.alignment: Qt.AlignVCenter
                                    text: (i18n.locale, i18n.tr("codeShot.help.fallbackFont"))
                                }

                                Item { Layout.fillWidth: true }

                                AppSwitch {
                                    id: fallbackFontSwitch
                                    objectName: "fallbackFontSwitch"
                                    checked: codeShotPage.fallbackFontFamily !== "none"
                                    onToggled: {
                                        codeShotPage.fallbackFontFamily = checked
                                                ? (codeShotPage.fallbackFontFamily === "none"
                                                   ? "" : codeShotPage.fallbackFontFamily)
                                                : "none"
                                        codeShotPage.requestPreview()
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                visible: codeShotPage.fallbackFontFamily !== "none"

                                Label {
                                    Layout.fillWidth: true
                                    text: {
                                        const _locale = i18n.locale
                                        if (codeShotPage.fallbackFontFamily === "") {
                                            const resolved = codeShotPage.resolvedFallbackFont
                                            return resolved.length > 0
                                                    ? i18n.tr("codeShot.fallbackFont.auto") + " · " + resolved
                                                    : i18n.tr("codeShot.fallbackFont.auto")
                                        }
                                        return codeShotPage.fallbackFontFamily
                                    }
                                    color: theme.textColor
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }

                                PillButton {
                                    text: (i18n.locale, i18n.tr("codeShot.fallbackFont.choose"))
                                    horizontalPadding: 10
                                    verticalPadding: 4
                                    onClicked: codeFallbackFontPicker.openWithFont(
                                                   codeShotPage.fallbackFontFamily !== ""
                                                   && codeShotPage.fallbackFontFamily !== "none"
                                                   ? codeShotPage.fallbackFontFamily
                                                   : codeShotPage.resolvedFallbackFont)
                                }

                                PillButton {
                                    visible: codeShotPage.fallbackFontFamily !== ""
                                    text: (i18n.locale, i18n.tr("codeShot.fallbackFont.auto"))
                                    horizontalPadding: 10
                                    verticalPadding: 4
                                    onClicked: {
                                        codeShotPage.fallbackFontFamily = ""
                                        codeShotPage.requestPreview()
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true

                                Label {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("codeShot.fontSize"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }

                                Label {
                                    text: codeShotPage.fontSize + " px"
                                    color: theme.accentTextColor
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                            }

                            AppSlider {
                                id: fontSizeSlider
                                Layout.fillWidth: true
                                from: 10
                                to: 40
                                stepSize: 1
                                value: codeShotPage.fontSize
                                onValueChanged: {
                                    codeShotPage.fontSize = Math.round(value)
                                    codeShotPage.requestPreview()
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true

                                Label {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("codeShot.padding"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }

                                Label {
                                    text: codeShotPage.padding + " px"
                                    color: theme.accentTextColor
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                            }

                            AppSlider {
                                id: paddingSlider
                                Layout.fillWidth: true
                                from: 8
                                to: 72
                                stepSize: 1
                                value: codeShotPage.padding
                                onValueChanged: {
                                    codeShotPage.padding = Math.round(value)
                                    codeShotPage.requestPreview()
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            Layout.topMargin: 2
                            color: theme.borderColor
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("codeShot.canvas"))
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            HelpTip {
                                Layout.alignment: Qt.AlignVCenter
                                text: (i18n.locale, i18n.tr("codeShot.help.canvas"))
                            }


                            Label {
                                text: (i18n.locale, i18n.tr("codeShot.lockAspect"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }

                            AppSwitch {
                                id: aspectLockSwitch
                                checked: codeShotPage.aspectLocked
                                onToggled: {
                                    codeShotPage.aspectLocked = checked
                                    if (checked) {
                                        if (codeShotPage.widthText.length > 0)
                                            codeShotPage.canvasDriver = "width"
                                        else if (codeShotPage.heightText.length > 0)
                                            codeShotPage.canvasDriver = "height"
                                        else
                                            codeShotPage.canvasDriver = "auto"
                                        if (codeShotPage.syncCanvasFrom(codeShotPage.canvasDriver))
                                            codeShotPage.requestPreview()
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 0
                                Layout.minimumWidth: 0
                                spacing: 6

                                Label {
                                    text: (i18n.locale, i18n.tr("codeShot.width")) + " (px)"
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }

                                AppTextField {
                                    id: widthField
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: codeShotPage.widthText
                                    placeholderText: (i18n.locale, i18n.tr("codeShot.auto"))
                                    validator: IntValidator { bottom: 0; top: 5120 }
                                    onTextEdited: {
                                        const clamped = codeShotPage.clampCanvasSide(text)
                                        if (text.length > 0 && String(clamped) !== text) {
                                            widthField.text = String(clamped)
                                        }
                                        codeShotPage.widthText = clamped > 0 ? String(clamped) : ""
                                        if (codeShotPage.widthText.length > 0) {
                                            codeShotPage.canvasDriver = "width"
                                            codeShotPage.syncCanvasFrom("width")
                                        } else {
                                            codeShotPage.canvasDriver = "auto"
                                        }
                                        codeShotPage.requestPreview()
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 0
                                Layout.minimumWidth: 0
                                spacing: 6

                                Label {
                                    text: (i18n.locale, i18n.tr("codeShot.height")) + " (px)"
                                    color: theme.mutedTextColor
                                    font.pixelSize: 12
                                }

                                AppTextField {
                                    id: heightField
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: codeShotPage.heightText
                                    placeholderText: (i18n.locale, i18n.tr("codeShot.auto"))
                                    validator: IntValidator { bottom: 0; top: 5120 }
                                    onTextEdited: {
                                        const clamped = codeShotPage.clampCanvasSide(text)
                                        if (text.length > 0 && String(clamped) !== text) {
                                            heightField.text = String(clamped)
                                        }
                                        codeShotPage.heightText = clamped > 0 ? String(clamped) : ""
                                        if (codeShotPage.heightText.length > 0) {
                                            codeShotPage.canvasDriver = "height"
                                            codeShotPage.syncCanvasFrom("height")
                                        } else {
                                            codeShotPage.canvasDriver = "auto"
                                        }
                                        codeShotPage.requestPreview()
                                    }
                                }
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            PillButton {
                                text: (i18n.locale, i18n.tr("codeShot.auto"))
                                active: codeShotPage.widthText.length === 0
                                        && codeShotPage.heightText.length === 0
                                horizontalPadding: 10
                                verticalPadding: 4
                                onClicked: codeShotPage.setCanvasSize(0, 0)
                            }

                            PillButton {
                                text: "1280 px"
                                horizontalPadding: 10
                                verticalPadding: 4
                                onClicked: codeShotPage.setCanvasWidth(1280)
                            }

                            PillButton {
                                text: "1920 px"
                                horizontalPadding: 10
                                verticalPadding: 4
                                onClicked: codeShotPage.setCanvasWidth(1920)
                            }

                            PillButton {
                                text: "2560 px"
                                horizontalPadding: 10
                                verticalPadding: 4
                                onClicked: codeShotPage.setCanvasWidth(2560)
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("codeShot.sizeHint"))
                            color: theme.mutedTextColor
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }

                        Item { Layout.preferredHeight: 4 }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 14
                spacing: 8

                RowLayout {
                    visible: codeShotPage.lastExportedPath.length > 0
                             && sysfetch.pathExists(codeShotPage.lastExportedPath)
                    Layout.fillWidth: true
                    spacing: 6

                    PillButton {
                        Layout.fillWidth: true
                        verticalPadding: 5
                        iconName: "external-link-alt"
                        text: (i18n.locale, i18n.tr("common.openFile"))
                        onClicked: sysfetch.openInDefaultApp(codeShotPage.lastExportedPath)
                    }

                    PillButton {
                        Layout.fillWidth: true
                        verticalPadding: 5
                        iconName: "folder-open"
                        text: (i18n.locale, i18n.tr("common.revealFile"))
                        onClicked: sysfetch.revealInFileManager(codeShotPage.lastExportedPath)
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: codeShotPage.statusText.length > 0
                    text: codeShotPage.statusText
                    color: codeShotPage.statusOk ? "#2EB872" : "#E54D42"
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    PillButton {
                        Layout.fillWidth: true
                        primary: true
                        iconName: "save"
                        text: (i18n.locale, i18n.tr("codeShot.export"))
                        onClicked: codeShotPage.exportPng()
                    }

                    PillButton {
                        iconName: "copy"
                        text: (i18n.locale, i18n.tr("codeShot.copy"))
                        onClicked: codeShotPage.copyImage()
                    }
                }
            }
        }
    }

    // Shared FontPicker component (searchable, previews the family, keeps
    // recent fonts in settings) replaces the old plain font combo.
    FontPicker {
        id: codeFontPicker
        objectName: "codeFontPicker"
        onFontSelected: (family) => {
            codeShotPage.fontFamily = family
            codeShotPage.requestPreview()
        }
    }

    FontPicker {
        id: codeFallbackFontPicker
        objectName: "codeFallbackFontPicker"
        onFontSelected: (family) => {
            codeShotPage.fallbackFontFamily = family
            codeShotPage.requestPreview()
        }
    }

    readonly property bool lightboxOpen: previewLightbox.opened

    Popup {
        id: previewLightbox
        parent: Overlay.overlay
        width: parent ? parent.width : 0
        height: parent ? parent.height : 0
        x: 0
        y: 0
        padding: 0
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape

        background: Rectangle {
            color: Qt.rgba(0, 0, 0, 0.84)
        }

        contentItem: Item {
            MouseArea {
                anchors.fill: parent
                onClicked: previewLightbox.close()
            }

            Image {
                anchors.fill: parent
                anchors.margins: 38
                source: previewImage.source
                cache: false
                asynchronous: false
                smooth: true
                mipmap: true
                fillMode: Image.PreserveAspectFit

                MouseArea {
                    anchors.fill: parent
                }
            }

            PillButton {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 18
                iconName: "times"
                text: (i18n.locale, i18n.tr("codeShot.close"))
                onClicked: previewLightbox.close()
            }

            Label {
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottomMargin: 14
                text: codeShot.previewWidth + " × " + codeShot.previewHeight + " px"
                color: "#e8e8e8"
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }
    }

}
