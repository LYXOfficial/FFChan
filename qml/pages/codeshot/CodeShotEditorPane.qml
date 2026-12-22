import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Left column: the code editor card (language / tab width header, transparent
// TextArea over the rich-text highlight layer).
Item {
    id: codeShotEditorPane
    required property var page

    readonly property alias codeEditor: editor
    readonly property alias languageCombo: languageBox
    readonly property alias tabSizeCombo: tabSizeBox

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
                onClicked: page.openCodeFile()
            }

            PillButton {
                iconName: "undo"
                text: page.width > 860
                      ? (i18n.locale, i18n.tr("codeShot.resetSample")) : ""
                verticalPadding: 6
                horizontalPadding: 11
                onClicked: {
                    page.loadingCodeFile = true
                    editor.text = codeShotEditorPane.sampleCode
                    page.openedFileName = ""
                    page.hasUnsavedChanges = false
                    page.loadingCodeFile = false
                    page.requestPreview()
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
                        model: page.languageModel
                        textRole: "name"
                        onActivated: {
                            page.currentLanguageId = page.idAt(page.languageModel, currentIndex)
                            page.refreshHighlight()
                            page.requestPreview()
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
                            page.refreshHighlight()
                            page.requestPreview()
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Label {
                        visible: page.width > 900
                        Layout.maximumWidth: 160
                        text: page.openedFileName.length > 0
                              ? page.openedFileName
                              : editor.lineCount + " " + (i18n.locale, i18n.tr("codeShot.lines"))
                                + " · " + editor.length + " " + (i18n.locale, i18n.tr("codeShot.chars"))
                        color: page.openedFileName.length > 0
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
                        color: page.activeTheme.background || "#282c34"
                    }

                    TapHandler {
                        id: codeEditorTap
                        acceptedButtons: Qt.LeftButton
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: (eventPoint) => {
                            const isTouch = !!(eventPoint.device && eventPoint.device.type === PointerDevice.TouchScreen)
                            const pt = codeEditorTap.parent.mapToItem(editor, eventPoint.position.x, eventPoint.position.y)
                            const outsideEditor = pt.y < 0 || pt.y > editor.height
                            if (!editor.activeFocus)
                                editor.forceActiveFocus()
                            if (outsideEditor)
                                editor.cursorPosition = editor.length
                            else if (isTouch && codeEditorTap.tapCount === 1 && editor.selectedText.length === 0)
                                editor.cursorPosition = editor.positionAt(pt.x, pt.y)
                            if (isTouch)
                                Qt.inputMethod.show()
                        }
                    }

                    TextArea {
                        id: editor
                        objectName: "codeEditor"
                        width: Math.max(editorScroll.availableWidth, implicitWidth)
                        text: codeShotEditorPane.sampleCode
                        wrapMode: TextEdit.NoWrap
                        selectByMouse: true
                        persistentSelection: true
                        padding: 16
                        color: page.highlightedHtml.length > 0
                               ? "transparent"
                               : (page.activeTheme.foreground || "#abb2bf")
                        selectionColor: Qt.rgba(0.38, 0.55, 0.95, 0.35)
                        selectedTextColor: "transparent"
                        placeholderText: (i18n.locale, i18n.tr("codeShot.editorHint"))
                        placeholderTextColor: page.activeTheme.comment || "#5c6370"
                        font.family: page.fontFamily
                        font.pixelSize: 13
                        tabStopDistance: editorMetrics.advanceWidth(" ")
                                         * page.currentTabSize()
                        background: null
                        onTextChanged: {
                            if (page.openedFileName.length > 0 && !page.loadingCodeFile)
                                page.hasUnsavedChanges = true
                            page.requestPreview()
                            // Debounce the full-document lexer pass: running it
                            // synchronously per keystroke made large files stutter.
                            page.requestHighlight()
                        }

                        // Token layer painted underneath the transparent text.
                        Text {
                            id: highlightedCode
                            x: editor.leftPadding
                            y: editor.topPadding
                            width: Math.max(0, editor.width - editor.leftPadding - editor.rightPadding)
                            text: page.highlightedHtml
                            textFormat: Text.RichText
                            wrapMode: Text.NoWrap
                            font: editor.font
                            color: page.activeTheme.foreground || "#abb2bf"
                            visible: page.highlightedHtml.length > 0
                        }

                        cursorDelegate: Rectangle {
                            width: 1
                            color: page.activeTheme.foreground || "#abb2bf"
                        }

                        Keys.onTabPressed: (event) => {
                            const position = editor.cursorPosition
                            const spaces = " ".repeat(page.currentTabSize())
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

    FontMetrics {
        id: editorMetrics
        font: editor.font
    }
}
