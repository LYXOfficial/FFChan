import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

RowLayout {
    id: docsPage
    spacing: 0

    property string inputPath: ""
    property string outputPath: ""
    property string lastExportedPath: ""
    property string previewText: ""
    property string previewMode: "none"
    property string previewImageUrl: ""
    property int previewPageCount: 0
    property int previewPageIndex: 0
    property var targetFormats: docService.allTargetFormats()
    property int targetIndex: 0

    // Document-to-Image export options
    property int renderDpi: 150
    property bool stitchLongImage: true

    readonly property var dpiPresets: [100, 150, 200, 300]

    function currentTargetExt() {
        if (targetFormats.length === 0) return "pdf"
        return targetFormats[Math.min(targetIndex, targetFormats.length - 1)]
    }

    Connections {
        target: taskQueue
        function onTaskCompleted(id, success, outPath, msg) {
            if (success && outPath.length > 0 && outPath === docsPage.outputPath) {
                docsPage.lastExportedPath = outPath
            }
        }
    }

    function refreshPreview(pageIdx) {
        if (inputPath.length === 0) {
            previewMode = "none"
            previewText = ""
            previewImageUrl = ""
            previewPageCount = 0
            previewPageIndex = 0
            return
        }
        const p = docService.previewDocument(inputPath, pageIdx, 16000)
        previewMode = p.mode || "none"
        previewText = p.text || ""
        previewImageUrl = p.imageUrl || ""
        previewPageCount = p.pageCount || 0
        previewPageIndex = p.pageIndex || 0
    }

    function loadInputFile(path) {
        if (!path || path.length === 0) return
        inputPath = path
        lastExportedPath = ""
        targetFormats = docService.compatibleTargets(path)
        targetIndex = 0
        refreshPreview(0)
        updateOutputSuggestion()
    }

    function updateOutputSuggestion() {
        if (inputPath.length > 0 && targetFormats.length > 0) {
            outputPath = docService.suggestOutputPath(inputPath, currentTargetExt())
        }
    }

    function clearLoadedFile() {
        inputPath = ""
        outputPath = ""
        lastExportedPath = ""
        previewText = ""
        previewMode = "none"
        previewImageUrl = ""
        previewPageCount = 0
        previewPageIndex = 0
        targetFormats = docService.allTargetFormats()
        targetIndex = 0
    }

    function browseInput() {
        const chosen = sysfetch.openFile(
            "Documents (*.docx *.doc *.odt *.rtf *.pptx *.ppt *.odp *.xlsx *.xls *.ods *.pdf *.csv *.tsv *.md *.markdown *.txt *.html *.htm *.epub *.rst *.tex *.org *.adoc *.json *.yaml *.yml *.xml);;All Files (*)",
            (i18n.locale, i18n.tr("docs.selectInput"))
        )
        loadInputFile(chosen)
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
                        docsPage.loadInputFile(sysfetch.urlToLocalPath(drop.urls[0]))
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

            // Rendered PDF Page Preview (with multi-page switcher)
            Item {
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "image" && docsPage.previewImageUrl.length > 0
                anchors.fill: parent
                anchors.margins: 16
                anchors.bottomMargin: 64

                Rectangle {
                    anchors.fill: parent
                    radius: 10
                    color: theme.surfaceColor
                    border.width: 1
                    border.color: theme.borderColor
                    clip: true

                    Image {
                        anchors.fill: parent
                        anchors.margins: 12
                        anchors.bottomMargin: docsPage.previewPageCount > 1 ? 46 : 12
                        source: parent.parent.visible ? docsPage.previewImageUrl : ""
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        mipmap: true
                        cache: false
                    }

                    RowLayout {
                        visible: docsPage.previewPageCount > 1
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 8
                        spacing: 10

                        PillButton {
                            iconName: "chevron-left"
                            horizontalPadding: 10; verticalPadding: 4
                            enabled: docsPage.previewPageIndex > 0
                            onClicked: docsPage.refreshPreview(docsPage.previewPageIndex - 1)
                        }
                        Label {
                            text: (docsPage.previewPageIndex + 1) + " / " + docsPage.previewPageCount
                            color: theme.textColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                        PillButton {
                            iconName: "chevron-right"
                            horizontalPadding: 10; verticalPadding: 4
                            enabled: docsPage.previewPageIndex + 1 < docsPage.previewPageCount
                            onClicked: docsPage.refreshPreview(docsPage.previewPageIndex + 1)
                        }
                    }
                }
            }

            // Markdown / Spreadsheet Table Rendered Preview (MD, XLSX, CSV, TSV)
            ScrollView {
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "markdown" && docsPage.previewText.length > 0
                anchors.fill: parent
                anchors.margins: 16
                anchors.bottomMargin: 64
                clip: true

                TextArea {
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.MarkdownText
                    text: visible ? docsPage.previewText : ""
                    color: theme.textColor
                    font.pixelSize: 14
                    wrapMode: TextEdit.Wrap
                    padding: 16
                    background: Rectangle {
                        radius: 10
                        color: theme.surfaceColor
                        border.width: 1
                        border.color: theme.borderColor
                    }
                }
            }

            // Rich Text / Office Document Rendered Preview (HTML, DOCX, PPTX, ODT, ODP)
            ScrollView {
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "richtext" && docsPage.previewText.length > 0
                anchors.fill: parent
                anchors.margins: 16
                anchors.bottomMargin: 64
                clip: true

                TextArea {
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.RichText
                    text: visible ? docsPage.previewText : ""
                    color: theme.textColor
                    font.pixelSize: 14
                    wrapMode: TextEdit.Wrap
                    padding: 16
                    background: Rectangle {
                        radius: 10
                        color: theme.surfaceColor
                        border.width: 1
                        border.color: theme.borderColor
                    }
                }
            }

            // Plain Prose Preview (RTF, PDF text fallback)
            ScrollView {
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "plain" && docsPage.previewText.length > 0
                anchors.fill: parent
                anchors.margins: 16
                anchors.bottomMargin: 64
                clip: true

                TextArea {
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    text: visible ? docsPage.previewText : ""
                    color: theme.textColor
                    font.pixelSize: 14
                    wrapMode: TextEdit.Wrap
                    padding: 16
                    background: Rectangle {
                        radius: 10
                        color: theme.surfaceColor
                        border.width: 1
                        border.color: theme.borderColor
                    }
                }
            }

            // Monospace Code / Structured Text Preview (TXT, JSON, YAML, XML, RST, TEX, ORG, ADOC)
            ScrollView {
                visible: docsPage.inputPath.length > 0 && docsPage.previewMode === "code" && docsPage.previewText.length > 0
                anchors.fill: parent
                anchors.margins: 16
                anchors.bottomMargin: 64
                clip: true

                TextArea {
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    text: visible ? docsPage.previewText : ""
                    color: theme.textColor
                    font.family: "monospace"
                    font.pixelSize: 12
                    wrapMode: TextEdit.Wrap
                    padding: 12
                    background: Rectangle {
                        radius: 10
                        color: theme.surfaceColor
                        border.width: 1
                        border.color: theme.borderColor
                    }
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

            // Bottom Metadata Strip
            Rectangle {
                visible: docsPage.inputPath.length > 0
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
                        iconName: "times"
                        text: (i18n.locale, i18n.tr("common.clear"))
                        verticalPadding: 5; horizontalPadding: 10
                        onClicked: docsPage.clearLoadedFile()
                    }

                    PillButton {
                        iconName: "folder-open"
                        text: (i18n.locale, i18n.tr("common.replace"))
                        verticalPadding: 5; horizontalPadding: 10
                        onClicked: docsPage.browseInput()
                    }
                }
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

                    // Detected Conversion Engines (cleanly padded, never clips)
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                        implicitHeight: engCol.implicitHeight + 24
                        radius: 12
                        color: theme.subtleColor
                        border.width: 1
                        border.color: theme.borderColor

                        ColumnLayout {
                            id: engCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            Label {
                                text: (i18n.locale, i18n.tr("docs.engines"))
                                color: theme.mutedTextColor
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 10

                                Label { text: "● 内置库 · DOCX/PPTX/XLSX/ODF/PDF/CSV/MD"; color: "#2EB872"; font.pixelSize: 11 }
                                Label {
                                    text: docService.hasPdfRender ? "● PDF 导图" : "○ PDF 导图"
                                    color: docService.hasPdfRender ? "#2EB872" : theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                                Label {
                                    text: docService.hasPandoc ? "● Pandoc" : "○ Pandoc"
                                    color: docService.hasPandoc ? "#2EB872" : theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                                Label {
                                    text: docService.hasLibreOffice ? "● LibreOffice" : "○ LibreOffice 可选"
                                    color: docService.hasLibreOffice ? "#2EB872" : theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }

                    // Full Target Format Selection (Documents + Markup + Data + Images!)
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                        spacing: 8

                        Label {
                            text: (i18n.locale, i18n.tr("docs.targetFormat"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Repeater {
                                model: docsPage.targetFormats
                                delegate: PillButton {
                                    text: modelData.toUpperCase()
                                    active: docsPage.targetIndex === index
                                    horizontalPadding: 10
                                    verticalPadding: 4
                                    onClicked: {
                                        docsPage.targetIndex = index
                                        docsPage.updateOutputSuggestion()
                                    }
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

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Label {
                                text: (i18n.locale, i18n.tr("docs.renderDpi"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: docsPage.dpiPresets
                                    delegate: PillButton {
                                        Layout.fillWidth: true
                                        text: modelData + " DPI"
                                        active: docsPage.renderDpi === modelData
                                        horizontalPadding: 6
                                        verticalPadding: 5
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
                        text: docsPage.outputPath
                        placeholderText: (i18n.locale, i18n.tr("convert.outputPlaceholder"))
                        onTextEdited: docsPage.outputPath = text
                    }
                    PillButton {
                        iconName: "folder-open"
                        horizontalPadding: 10
                        onClicked: {
                            const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr("convert.selectOutputDir")))
                            if (folder && folder.length > 0 && docsPage.inputPath.length > 0) {
                                docsPage.outputPath = sysfetch.joinPath(folder, sysfetch.baseName(docsPage.inputPath) + "_out." + docsPage.currentTargetExt())
                            }
                        }
                    }
                }

                RowLayout {
                    visible: docsPage.lastExportedPath.length > 0 && sysfetch.pathExists(docsPage.lastExportedPath)
                    Layout.fillWidth: true
                    spacing: 6
                    PillButton {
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
                    enabled: docsPage.inputPath.length > 0 && docsPage.outputPath.length > 0
                    iconName: docService.isImageTarget(docsPage.currentTargetExt()) ? "image" : "exchange-alt"
                    text: docService.isImageTarget(docsPage.currentTargetExt())
                          ? (i18n.locale, i18n.tr("docs.exportAsImage"))
                          : (i18n.locale, i18n.tr("docs.convertNow"))
                    onClicked: {
                        const ext = docsPage.currentTargetExt().toUpperCase()
                        taskQueue.enqueueDocumentTask(
                            sysfetch.fileName(docsPage.inputPath) + " → " + ext,
                            docsPage.inputPath,
                            docsPage.outputPath,
                            {
                                dpi: docsPage.renderDpi,
                                stitchLongImage: docsPage.stitchLongImage
                            }
                        )
                    }
                }
            }
        }
    }
}
