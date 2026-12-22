import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Rectangle {
    id: root

    required property var page

    radius: 14
    color: theme.surfaceColor
    border.width: editor.activeFocus ? 1.5 : 1
    border.color: editor.activeFocus ? theme.accentTextColor : theme.borderColor
    clip: true

    Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: (i18n.locale, i18n.tr("textCodec.input"))
                color: theme.textColor
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }

            SubMenuComboBox {
                id: sourceBox
                Layout.fillWidth: true
                Layout.minimumWidth: 96
                Layout.preferredWidth: 158
                Layout.maximumWidth: 158
                leftWidth: 190
                rightWidth: 210
                currentId: root.page.sourceFormat
                currentLabel: root.page.formatCatalog.nameFor(root.page.sourceFormat)
                groups: root.page.hasFile ? root.page.formatCatalog.sourceFileGroups
                                          : root.page.formatCatalog.sourceGroups
                onSelected: (id) => root.page.sourceFormat = id
            }

            Rectangle {
                Layout.preferredHeight: 22
                Layout.preferredWidth: kindLabel.implicitWidth + 12
                radius: 6
                color: theme.subtleColor
                border.width: 1
                border.color: theme.borderColor

                Label {
                    id: kindLabel
                    anchors.centerIn: parent
                    text: root.page.inputIsBytes
                          ? (i18n.locale, i18n.tr("textCodec.kind.bytes"))
                          : (i18n.locale, i18n.tr("textCodec.kind.text"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
            }

            Item { Layout.fillWidth: true }

            Label {
                visible: root.page.hasFile
                text: (i18n.locale, i18n.tr("textCodec.fileEncoding"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }

            CharsetMenu {
                visible: root.page.hasFile
                Layout.fillWidth: true
                Layout.minimumWidth: 104
                Layout.preferredWidth: 146
                Layout.maximumWidth: 168
                catalog: root.page.formatCatalog
                allowAuto: true
                currentId: root.page.fileCharset
                detectedId: root.page.loadedEncoding
                onSelected: (id) => root.page.fileCharset = id
            }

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

        Flickable {
            id: inputScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // Keep touch flicking disabled while everything fits on screen so
            // minor finger jitter on a tap never steals focus from the editor.
            interactive: contentHeight > height || contentWidth > width

            HoverHandler {
                cursorShape: root.page.rawInput ? Qt.ArrowCursor : Qt.IBeamCursor
            }

            // TextArea.flickable shrinks to the current text height when empty
            // or short; tapping anywhere in the open canvas below must still
            // focus the editor and bring up the touch keyboard.
            TapHandler {
                id: inputTap
                acceptedButtons: Qt.LeftButton
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: (eventPoint) => {
                    const isTouch = !!(eventPoint.device && eventPoint.device.type === PointerDevice.TouchScreen)
                    const pt = inputTap.parent.mapToItem(editor, eventPoint.position.x, eventPoint.position.y)
                    const outsideEditor = pt.y < 0 || pt.y > editor.height
                    if (!editor.activeFocus)
                        editor.forceActiveFocus()
                    if (!editor.readOnly) {
                        if (outsideEditor) {
                            editor.cursorPosition = editor.length
                        } else if (isTouch && inputTap.tapCount === 1 && editor.selectedText.length === 0) {
                            editor.cursorPosition = editor.positionAt(pt.x, pt.y)
                        }
                        if (isTouch)
                            Qt.inputMethod.show()
                    }
                }
            }

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                width: 8
            }
            ScrollBar.horizontal: ScrollBar {
                policy: root.page.rawInput ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                height: 8
            }

            TextArea.flickable: TextArea {
                id: editor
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
                    if (!activeFocus)
                        inputRepaintTimer.restart()
                }
                onVisibleChanged: if (visible) inputRepaintTimer.restart()

                Timer {
                    id: inputRepaintTimer
                    interval: 50
                    onTriggered: {
                        if (!editor.visible || editor.activeFocus || editor.length <= 0)
                            return
                        const cx = inputScroll.contentX
                        const cy = inputScroll.contentY
                        const selStart = editor.selectionStart
                        const selEnd = editor.selectionEnd
                        if (selStart !== selEnd) {
                            editor.select(selStart, selStart)
                            editor.select(selStart, selEnd)
                        } else {
                            const pos = editor.cursorPosition
                            editor.cursorPosition = pos === 0 ? 1 : 0
                            editor.cursorPosition = pos
                        }
                        inputScroll.contentX = cx
                        inputScroll.contentY = cy
                    }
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
    }
}
