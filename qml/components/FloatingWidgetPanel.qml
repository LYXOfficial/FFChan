import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Expanded body of the floating widget: a real drop zone, the files dropped
// last and the one-click actions that route them into FFChan.
Rectangle {
    id: panel

    property bool dragActive: false
    property var recentFiles: []
    property Item windowRoot: null

    signal collapseRequested()
    signal mainWindowRequested()
    signal settingsRequested()
    signal recentFileClicked(string path)
    signal menuRequested()
    signal moveRequested()
    signal dragStarted(real winX, real winY)
    signal dragUpdated(real winX, real winY)
    signal dragEnded()

    implicitWidth: 320
    implicitHeight: column.implicitHeight + 24
    radius: 16
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onPressed: panel.menuRequested()
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                implicitWidth: 22
                implicitHeight: 22

                FaIcon {
                    anchors.centerIn: parent
                    name: "grip-vertical"
                    size: 16
                    color: theme.mutedTextColor
                }
                MouseArea {
                    id: gripArea
                    anchors.fill: parent
                    cursorShape: Qt.OpenHandCursor
                    onPressed: event => {
                        if (!appShell.layerShellActive && appShell.waylandSession) {
                            panel.moveRequested()
                            return
                        }
                        const pt = panel.windowRoot ? gripArea.mapToItem(panel.windowRoot, event.x, event.y)
                                                    : Qt.point(event.x, event.y)
                        panel.dragStarted(pt.x, pt.y)
                    }
                    onPositionChanged: event => {
                        if (!(pressedButtons & Qt.LeftButton))
                            return
                        if (!appShell.layerShellActive && appShell.waylandSession)
                            return
                        const pt = panel.windowRoot ? gripArea.mapToItem(panel.windowRoot, event.x, event.y)
                                                    : Qt.point(event.x, event.y)
                        panel.dragUpdated(pt.x, pt.y)
                    }
                    onReleased: panel.dragEnded()
                    onCanceled: panel.dragEnded()
                }
            }

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("tray.widget"))
                color: theme.textColor
                font.pixelSize: 14
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            PillButton {
                iconName: "chevron-up"
                text: (i18n.locale, i18n.tr("widget.collapse"))
                onClicked: panel.collapseRequested()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 112
            radius: 12
            color: panel.dragActive
                   ? theme.accentSoftColor
                   : Qt.rgba(theme.accentSoftColor.r, theme.accentSoftColor.g, theme.accentSoftColor.b, 0.0)

            Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

            DashedFrame {
                objectName: "panelDropDashedFrame"
                anchors.fill: parent
                radius: 12
                frameColor: panel.dragActive ? theme.color : theme.accentBorderColor
                solid: panel.dragActive
            }

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 4

                FaIcon {
                    Layout.alignment: Qt.AlignHCenter
                    name: "cloud-upload-alt"
                    size: 26
                    color: theme.color
                    scale: panel.dragActive ? 1.12 : 1.0
                    transform: Translate {
                        y: panel.dragActive ? -4 : 0
                        Behavior on y { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                    }
                    Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: (i18n.locale, i18n.tr("widget.dropTitle"))
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: (i18n.locale, i18n.tr("widget.dropSubtitle"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("widget.recentTitle"))
                  + (panel.recentFiles.length > 0 ? " · " + panel.recentFiles.length : "")
            color: theme.mutedTextColor
            font.pixelSize: 11
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            visible: panel.recentFiles.length > 0

            Repeater {
                model: panel.recentFiles
                delegate: Rectangle {
                    required property var modelData
                    readonly property color transparentHover: Qt.rgba(
                        theme.surfaceHoverColor.r, theme.surfaceHoverColor.g, theme.surfaceHoverColor.b, 0)
                    readonly property color transparentBorder: Qt.rgba(
                        theme.accentBorderColor.r, theme.accentBorderColor.g, theme.accentBorderColor.b, 0)

                    Layout.fillWidth: true
                    implicitHeight: 28
                    radius: 8
                    color: itemHover.hovered ? theme.surfaceHoverColor : transparentHover
                    border.width: 1
                    border.color: itemHover.hovered ? theme.accentBorderColor : transparentBorder

                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                    Behavior on border.color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                    HoverHandler {
                        id: itemHover
                        cursorShape: Qt.PointingHandCursor
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        spacing: 6

                        FaIcon {
                            name: "file-alt"
                            size: 12
                            color: itemHover.hovered ? theme.accentTextColor : theme.mutedTextColor
                            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.name
                            color: itemHover.hovered ? theme.accentTextColor : theme.textColor
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: panel.recentFileClicked(modelData.path)
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: panel.recentFiles.length === 0
            text: (i18n.locale, i18n.tr("widget.recentEmpty"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            PillButton {
                Layout.fillWidth: true
                iconName: "external-link-alt"
                text: (i18n.locale, i18n.tr("tray.show"))
                onClicked: panel.mainWindowRequested()
            }
            PillButton {
                Layout.fillWidth: true
                iconName: "cog"
                text: (i18n.locale, i18n.tr("widget.openSettings"))
                onClicked: panel.settingsRequested()
            }
        }
    }
}
