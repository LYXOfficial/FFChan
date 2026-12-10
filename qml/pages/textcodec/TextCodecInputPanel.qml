import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Rectangle {
    id: root

    required property var page

    radius: 14
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor
    clip: true

    function reloadForCharset() {
        const res = textCodec.loadFile(root.page.loadedPath, root.page.sourceCharset)
        if (!res.ok) {
            root.page.setStatus(root.page.errorText(res), true)
            return
        }
        root.page.loadedKind = res.kind
        root.page.loadedEncoding = res.charset ? res.charset : ""
        root.page.loadedWarning = res.warningCode ? root.page.warningFor(res.warningCode) : ""
        root.page.detectedCharset = res.charset ? res.charset : ""
        if (res.kind === "raw") {
            root.page.rawInput = true
            root.page.setInputText(res.hexPreview ? res.hexPreview : "")
            root.page.setStatus((i18n.locale, i18n.tr("textCodec.status.reloadedRaw")), false)
        } else {
            root.page.rawInput = false
            root.page.setInputText(res.text ? res.text : "")
            root.page.setStatus(i18n.tr("textCodec.status.reloaded")
                                .replace("%1", root.page.formatCatalog.charsetName(res.charset)), false)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                text: (i18n.locale, i18n.tr("textCodec.input"))
                color: theme.textColor
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }

            SubMenuComboBox {
                id: sourceBox
                visible: !root.page.rawInput
                Layout.preferredWidth: 158
                leftWidth: 190
                rightWidth: 210
                currentId: root.page.sourceFormat
                currentLabel: root.page.formatCatalog.nameFor(root.page.sourceFormat)
                groups: root.page.formatCatalog.sourceGroups
                onSelected: (id) => root.page.sourceFormat = id
            }

            Rectangle {
                visible: root.page.rawInput
                Layout.preferredHeight: 22
                Layout.preferredWidth: rawLabel.implicitWidth + 14
                radius: 6
                color: theme.subtleColor
                border.width: 1
                border.color: theme.borderColor

                Label {
                    id: rawLabel
                    anchors.centerIn: parent
                    text: (i18n.locale, i18n.tr("textCodec.rawInputChip"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
            }

            Item { Layout.fillWidth: true }

            PillButton {
                visible: root.page.hasFile
                iconName: "times"
                text: ""
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 8
                onClicked: root.page.closeFile()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: theme.borderColor
        }

        ScrollView {
            id: inputScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            TextArea {
                id: editor
                width: root.page.rawInput
                       ? Math.max(inputScroll.availableWidth, implicitWidth)
                       : inputScroll.availableWidth
                height: Math.max(implicitHeight, inputScroll.availableHeight)
                text: root.page.inputText
                readOnly: root.page.rawInput
                wrapMode: root.page.rawInput ? TextEdit.NoWrap : TextEdit.WrapAtWordBoundaryOrAnywhere
                selectByMouse: true
                persistentSelection: true
                padding: 12
                color: theme.textColor
                selectionColor: theme.color
                selectedTextColor: theme.onAccentColor
                placeholderText: (i18n.locale, i18n.tr("textCodec.inputPlaceholder"))
                placeholderTextColor: theme.mutedTextColor
                font.family: "monospace"
                font.pixelSize: 13
                background: null
                textFormat: TextEdit.PlainText

                onTextChanged: {
                    if (root.page.inputText !== text)
                        root.page.inputText = text
                }

                TextContextMenuArea {
                    editor: editor
                    contextMenu: inputMenu
                }

                AppContextMenu {
                    id: inputMenu
                    editor: editor
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                visible: root.page.hasFile
                Layout.fillWidth: true
                text: root.page.loadedName
                      + (root.page.loadedKind === "raw"
                         ? " · " + (i18n.locale, i18n.tr("textCodec.rawFile"))
                         : (root.page.loadedEncoding.length > 0
                            ? " · " + root.page.formatCatalog.charsetName(root.page.loadedEncoding) : ""))
                      + " · " + root.page.formatCatalog.formatBytes(root.page.loadedSize)
                color: theme.mutedTextColor
                font.pixelSize: 10
                elide: Text.ElideMiddle
            }

            Label {
                visible: !root.page.hasFile
                text: root.page.inputText.length + " " + (i18n.locale, i18n.tr("textCodec.chars"))
                      + (root.page.inputByteCount > 0
                         ? " · " + root.page.formatCatalog.formatBytes(root.page.inputByteCount) : "")
                color: theme.mutedTextColor
                font.pixelSize: 10
            }

            Label {
                visible: root.page.loadedWarning.length > 0
                text: root.page.loadedWarning
                color: theme.accentTextColor
                font.pixelSize: 10
                elide: Text.ElideRight
                Layout.maximumWidth: 220
            }

            Item { Layout.fillWidth: true }

            PillButton {
                iconName: "folder-open"
                text: (i18n.locale, i18n.tr("textCodec.openFile"))
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.openFile()
            }

            PillButton {
                iconName: "eraser"
                text: (i18n.locale, i18n.tr("textCodec.clear"))
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.clearInput()
            }
        }

        Label {
            Layout.fillWidth: true
            visible: root.page.rawInput
            text: (i18n.locale, i18n.tr("textCodec.rawInputHint"))
            color: theme.mutedTextColor
            font.pixelSize: 10
            elide: Text.ElideRight
        }
    }

    Connections {
        target: root.page

        function onInputTextChanged() {
            // The declarative text binding is dropped once the user edits the
            // TextArea, so programmatic loads/swaps/clears must push the value
            // back explicitly.
            if (editor.text !== root.page.inputText)
                editor.text = root.page.inputText
        }

        function onSourceCharsetChanged() {
            if (root.page.suppressCharsetReload)
                return
            // Reload even when the previous attempt fell back to the binary
            // preview: switching back to Auto/GBK must be able to recover.
            if (root.page.hasFile && root.page.loadedPath.length > 0)
                root.reloadForCharset()
            else
                root.page.refresh()
        }
    }
}
