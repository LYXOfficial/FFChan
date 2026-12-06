import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

// Click-through LayerShell preview shown on another monitor while the primary
// floating widget surface keeps Wayland's implicit pointer grab on the source
// monitor during a cross-screen drag.
Window {
    id: ghost

    property bool expandedPreview: false
    readonly property int orbMargin: 14

    flags: Qt.FramelessWindowHint | Qt.WindowTransparentForInput
    color: "transparent"
    title: "FFChanWidgetGhost"
    visible: false
    width: 78
    height: 78

    Item {
        anchors.fill: parent
        visible: !ghost.expandedPreview

        MultiEffect {
            source: ghostPlate
            anchors.fill: ghostPlate
            autoPaddingEnabled: true
            blurMax: 12
            shadowEnabled: true
            shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.35)
            shadowBlur: 0.7
            shadowVerticalOffset: 3
            shadowHorizontalOffset: 0
        }

        Rectangle {
            id: ghostPlate
            anchors.fill: parent
            anchors.margins: ghost.orbMargin
            radius: width / 2
            color: theme.surfaceHoverColor
            border.width: 1
            border.color: theme.borderColor

            DashedFrame {
                anchors.fill: parent
                anchors.margins: 4
                radius: width / 2
                lineWidth: 1.5
                frameColor: theme.accentBorderColor
                solid: false
            }

            FaIcon {
                anchors.centerIn: parent
                name: "download"
                size: 20
                color: theme.textColor
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: ghost.expandedPreview
        radius: 16
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
        opacity: 0.94

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FaIcon {
                    name: "grip-vertical"
                    size: 16
                    color: theme.mutedTextColor
                }
                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("tray.widget"))
                    color: theme.textColor
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 12
                color: "transparent"

                DashedFrame {
                    anchors.fill: parent
                    radius: 12
                    frameColor: theme.accentBorderColor
                    solid: false
                }
            }
        }
    }
}
