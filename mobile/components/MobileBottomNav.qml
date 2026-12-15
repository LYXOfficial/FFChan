import QtQuick

// Compact-phone navigation bar, hidden while the IME is open.
Rectangle {
    id: root

    property var items: []
    property int currentPage: 0

    signal selected(int index)

    color: theme.surfaceColor

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: theme.borderColor
    }

    Row {
        anchors.fill: parent
        anchors.topMargin: 1

        Repeater {
            model: root.items

            delegate: Item {
                id: navItem

                required property var modelData
                required property int index

                readonly property bool active: root.currentPage === index

                width: root.width / Math.max(1, root.items.length)
                height: parent.height

                Rectangle {
                    width: 48
                    height: 28
                    radius: 14
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 8
                    color: navItem.active ? theme.accentSoftColor : (tap.pressed ? theme.surfaceHoverColor : "transparent")

                    Behavior on color {
                        ColorAnimation { duration: 130 }
                    }

                    MobileIcon {
                        anchors.centerIn: parent
                        name: navItem.modelData.icon
                        size: 21
                        color: navItem.active ? theme.accentTextColor : theme.mutedTextColor
                    }
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 8
                    width: Math.max(0, parent.width - 8)
                    text: navItem.modelData.label
                    color: navItem.active ? theme.accentTextColor : theme.mutedTextColor
                    font.pixelSize: 11
                    font.weight: navItem.active ? Font.DemiBold : Font.Normal
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                }

                TapHandler {
                    id: tap
                    onTapped: root.selected(navItem.index)
                }

                Accessible.role: Accessible.Button
                Accessible.name: navItem.modelData.label
                Accessible.onPressAction: root.selected(navItem.index)
            }
        }
    }
}
