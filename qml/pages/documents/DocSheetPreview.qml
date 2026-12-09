import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Rectangle {
    property var page: null
    property real batchStripHeight: 0
    anchors.fill: parent
    anchors.margins: 16
    anchors.bottomMargin: page.batchMode ? (batchStripHeight + 20) : 64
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
                        text: page.colLetters(page.sheetSelCol) + (page.sheetSelRow + 1)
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
                        text: page.selectedCellText()

                        TextContextMenuArea {
                            editor: formulaEdit
                            contextMenu: formulaMenu
                        }
                        AppContextMenu {
                            id: formulaMenu
                            editor: formulaEdit
                        }
                    }
                }

                PillButton {
                    iconName: page.previewCopied ? "check" : "copy"
                    text: page.previewCopied
                          ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                          : (i18n.locale, i18n.tr("docs.copyPreview"))
                    horizontalPadding: 8
                    verticalPadding: 3
                    onClicked: {
                        const sel = formulaEdit.selectedText
                        const txt = sel.length > 0 ? sel : page.selectedCellText()
                        docService.copyToClipboard(txt.length > 0 ? txt : page.previewPlainText)
                        page.previewCopied = true
                        page.restartPreviewCopyTimer()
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
            contentWidth: Math.max(width, 44 + page.previewTableCols * 124)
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
                    model: page.previewTableCols
                    delegate: Rectangle {
                        required property int index
                        width: 124; height: 26
                        color: index === page.sheetSelCol ? "#DCEFE3" : "#F3F4F6"
                        border.width: 1; border.color: "#D0D7DE"
                        Label {
                            anchors.centerIn: parent
                            text: page.colLetters(index)
                            color: index === page.sheetSelCol ? "#217346" : "#57606A"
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
                model: page.previewTableRows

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
                        color: sheetRowItem.index === page.sheetSelRow ? "#DCEFE3" : "#F3F4F6"
                        border.width: 1; border.color: "#D0D7DE"
                        Label {
                            anchors.centerIn: parent
                            text: String(sheetRowItem.index + 1)
                            color: sheetRowItem.index === page.sheetSelRow ? "#217346" : "#57606A"
                            font.pixelSize: 11
                            font.weight: sheetRowItem.index === page.sheetSelRow ? Font.Bold : Font.Normal
                        }
                    }

                    // Cells
                    Repeater {
                        model: page.previewTableCols
                        delegate: Rectangle {
                            required property int index
                            readonly property bool isSelected: sheetRowItem.index === page.sheetSelRow && index === page.sheetSelCol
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
                                    page.sheetSelRow = sheetRowItem.index
                                    page.sheetSelCol = parent.index
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
