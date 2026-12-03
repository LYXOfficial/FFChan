import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    property var items: []
    property int activeIndex: 0
    property string outputDir: ""
    property int skippedCount: 0
    property string hintText: ""

    signal selectItem(int index)
    signal removeItem(int index)
    signal addFilesRequested()
    signal clearAllRequested()
    signal browseOutputDirRequested()
    signal resetOutputDirRequested()

    implicitHeight: stripCol.implicitHeight + 16
    radius: 12
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor

    ColumnLayout {
        id: stripCol
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                radius: 7
                color: theme.accentSoftColor
                implicitWidth: badgeRow.implicitWidth + 12
                implicitHeight: 22

                Row {
                    id: badgeRow
                    anchors.centerIn: parent
                    spacing: 5
                    FaIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "layer-group"
                        size: 11
                        color: theme.accentTextColor
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (i18n.locale, i18n.tr("batch.badge")) + " · " + root.items.length
                        color: theme.accentTextColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                }
            }

            Rectangle {
                visible: root.skippedCount > 0
                radius: 7
                color: theme.subtleColor
                border.width: 1
                border.color: theme.borderColor
                implicitWidth: skipLbl.implicitWidth + 10
                implicitHeight: 22

                Label {
                    id: skipLbl
                    anchors.centerIn: parent
                    text: (i18n.locale, i18n.tr("batch.skippedPrefix")) + " " + root.skippedCount
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
            }

            Label {
                visible: root.hintText.length > 0
                Layout.fillWidth: true
                text: root.hintText
                color: theme.mutedTextColor
                font.pixelSize: 11
                elide: Text.ElideRight
            }

            Item {
                visible: root.hintText.length === 0
                Layout.fillWidth: true
            }

            // Output folder selector pill
            Rectangle {
                radius: 7
                color: outDirHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                border.width: 1
                border.color: theme.borderColor
                implicitWidth: Math.min(220, outDirRow.implicitWidth + 12)
                implicitHeight: 24

                HoverHandler { id: outDirHover; cursorShape: Qt.PointingHandCursor }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.browseOutputDirRequested()
                }

                RowLayout {
                    id: outDirRow
                    anchors.fill: parent
                    anchors.leftMargin: 7
                    anchors.rightMargin: 5
                    spacing: 5

                    FaIcon {
                        name: "folder-open"
                        size: 11
                        color: theme.mutedTextColor
                    }

                    Label {
                        Layout.fillWidth: true
                        text: root.outputDir.length > 0
                              ? sysfetch.fileName(root.outputDir)
                              : (i18n.locale, i18n.tr("batch.sameAsSource"))
                        color: theme.textColor
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                    }

                    Item {
                        visible: root.outputDir.length > 0
                        Layout.preferredWidth: 16
                        Layout.preferredHeight: 16

                        FaIcon {
                            anchors.centerIn: parent
                            name: "times"
                            size: 10
                            color: theme.mutedTextColor
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.resetOutputDirRequested()
                        }
                    }
                }

                HelpToolTip {
                    visible: outDirHover.hovered
                    delay: 400
                    text: root.outputDir.length > 0
                              ? root.outputDir
                              : (i18n.locale, i18n.tr("batch.outputDirTip"))
                }
            }

            PillButton {
                verticalPadding: 4
                horizontalPadding: 9
                iconName: "plus"
                text: (i18n.locale, i18n.tr("batch.addFiles"))
                onClicked: root.addFilesRequested()
            }

            PillButton {
                verticalPadding: 4
                horizontalPadding: 9
                iconName: "trash"
                text: (i18n.locale, i18n.tr("batch.clear"))
                onClicked: root.clearAllRequested()
            }
        }

        ListView {
            id: chipList
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            orientation: ListView.Horizontal
            spacing: 6
            clip: true
            model: root.items
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.horizontal: ScrollBar {
                policy: ScrollBar.AsNeeded
                height: 4
            }

            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (event) => {
                    const maxX = Math.max(0, chipList.contentWidth - chipList.width)
                    if (maxX <= 0) return
                    const delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                    if (delta === 0) return
                    chipList.contentX = Math.max(0, Math.min(maxX, chipList.contentX - delta * 0.6))
                    event.accepted = true
                }
            }

            delegate: Rectangle {
                id: chip
                required property var modelData
                required property int index

                readonly property bool isActive: index === root.activeIndex
                readonly property bool isSkipped: modelData && modelData.skipped === true

                height: 30
                width: Math.min(220, chipRow.implicitWidth + 16)
                radius: 8
                opacity: isSkipped ? 0.55 : 1.0
                color: isActive
                       ? theme.accentSoftColor
                       : (chipHover.hovered ? theme.surfaceHoverColor : theme.subtleColor)
                border.width: 1
                border.color: isActive ? theme.color : theme.borderColor

                HoverHandler { id: chipHover; cursorShape: Qt.PointingHandCursor }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.selectItem(chip.index)
                }

                RowLayout {
                    id: chipRow
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 6
                    spacing: 5

                    Label {
                        Layout.maximumWidth: 130
                        text: chip.modelData ? String(chip.modelData.name || "") : ""
                        color: chip.isActive ? theme.accentTextColor : theme.textColor
                        font.pixelSize: 11
                        font.weight: chip.isActive ? Font.DemiBold : Font.Normal
                        elide: Text.ElideMiddle
                    }

                    Rectangle {
                        visible: chip.modelData && String(chip.modelData.tag || "").length > 0
                        radius: 4
                        color: chip.isSkipped ? theme.borderColor : theme.surfaceColor
                        implicitWidth: tagLbl.implicitWidth + 6
                        implicitHeight: 16

                        Label {
                            id: tagLbl
                            anchors.centerIn: parent
                            text: chip.modelData ? String(chip.modelData.tag || "") : ""
                            color: theme.mutedTextColor
                            font.pixelSize: 10
                        }
                    }

                    Item {
                        Layout.preferredWidth: 16
                        Layout.preferredHeight: 16

                        FaIcon {
                            anchors.centerIn: parent
                            name: "times"
                            size: 10
                            color: removeHover.hovered ? theme.textColor : theme.mutedTextColor
                        }

                        HoverHandler { id: removeHover; cursorShape: Qt.PointingHandCursor }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: root.removeItem(chip.index)
                        }
                    }
                }

                HelpToolTip {
                    visible: chipHover.hovered
                    delay: 450
                    text: {
                        if (!chip.modelData) return ""
                        const base = String(chip.modelData.path || chip.modelData.name || "")
                        const reason = String(chip.modelData.skipReason || "")
                        return reason.length > 0 ? (base + "\n" + reason) : base
                    }
                }
            }
        }
    }
}
