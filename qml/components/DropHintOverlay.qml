import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Translucent full-window drop hint shown while a drag hovers the window. The
// main window keeps the global DropArea and feeds its containsDrag state in.
Rectangle {
    id: root

    property bool dragActive: false

    z: 99
    anchors.fill: parent
    visible: opacity > 0.01
    opacity: dragActive ? 1.0 : 0.0
    color: Qt.rgba(theme.canvasColor.r, theme.canvasColor.g, theme.canvasColor.b, 0.78)
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

    Rectangle {
        anchors.centerIn: parent
        width: 360
        height: 140
        radius: 20
        color: theme.surfaceColor
        border.width: 2
        border.color: theme.accentTextColor
        scale: root.dragActive ? 1.0 : 0.94

        Behavior on scale { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 10
            FaIcon {
                Layout.alignment: Qt.AlignHCenter
                name: "cloud-upload-alt"
                size: 28
                color: theme.accentTextColor
                transform: Translate {
                    y: root.dragActive ? 0 : 6
                    Behavior on y { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                }
            }
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: (i18n.locale, i18n.tr("drop.globalHint"))
                color: theme.textColor
                font.pixelSize: 15
                font.weight: Font.Bold
            }
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: (i18n.locale, i18n.tr("home.smartDropSubtitle"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
        }
    }
}
