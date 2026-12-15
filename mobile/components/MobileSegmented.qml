import QtQuick
import QtQuick.Layouts

// Segmented control for short, mutually exclusive choices.
Item {
    id: root

    property var options: []
    property string currentId: ""

    signal selected(string id)

    implicitHeight: 46
    implicitWidth: 240

    Rectangle {
        anchors.fill: parent
        radius: 14
        color: theme.subtleColor
        border.width: 1
        border.color: theme.borderColor
    }

    Row {
        id: row
        anchors.fill: parent
        anchors.margins: 4
        spacing: 4

        Repeater {
            model: root.options

            delegate: Rectangle {
                id: segment

                required property var modelData

                readonly property bool active: root.currentId === modelData.id

                width: Math.max(0, (row.width - row.spacing * Math.max(0, root.options.length - 1))
                                   / Math.max(1, root.options.length))
                height: row.height
                radius: 10
                color: active ? theme.surfaceColor : (tap.pressed ? theme.surfaceHoverColor : "transparent")
                border.width: active ? 1 : 0
                border.color: theme.borderColor
                scale: tap.pressed ? 0.98 : 1.0

                Behavior on color {
                    ColorAnimation { duration: 130 }
                }
                Behavior on scale {
                    NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
                }

                Text {
                    anchors.centerIn: parent
                    width: Math.max(0, parent.width - 12)
                    text: segment.modelData.label
                    color: segment.active ? theme.accentTextColor : theme.mutedTextColor
                    font.pixelSize: 14
                    font.weight: segment.active ? Font.DemiBold : Font.Medium
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                }

                TapHandler {
                    id: tap
                    onTapped: root.selected(segment.modelData.id)
                }

                Accessible.role: Accessible.Button
                Accessible.name: segment.modelData.label
                Accessible.onPressAction: root.selected(segment.modelData.id)
            }
        }
    }
}
