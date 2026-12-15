import QtQuick
import QtQuick.Layouts

// Tablet / unfolded-foldable navigation rail.
Rectangle {
    id: root

    property var items: []
    property int currentPage: 0

    signal selected(int index)

    color: theme.sidebarColor

    Column {
        anchors.top: parent.top
        anchors.topMargin: 22
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 42
            height: 42
            source: "qrc:/icon.png"
            sourceSize: Qt.size(84, 84)
            fillMode: Image.PreserveAspectFit
            smooth: true
        }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 28
            height: 1
            color: theme.borderColor
        }

        Repeater {
            model: root.items

            delegate: Item {
                id: navItem

                required property var modelData
                required property int index

                readonly property bool active: root.currentPage === index

                width: 72
                height: 70

                Rectangle {
                    anchors.fill: parent
                    radius: 20
                    color: navItem.active ? theme.accentSoftColor : (tap.pressed ? theme.sidebarHoverColor : "transparent")
                    border.width: navItem.active ? 1 : 0
                    border.color: theme.accentBorderColor

                    Behavior on color {
                        ColorAnimation { duration: 130 }
                    }
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 5

                    MobileIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: navItem.modelData.icon
                        size: 22
                        color: navItem.active ? theme.accentTextColor : theme.mutedTextColor
                    }

                    Text {
                        width: 62
                        text: navItem.modelData.label
                        color: navItem.active ? theme.accentTextColor : theme.mutedTextColor
                        font.pixelSize: 11
                        font.weight: navItem.active ? Font.DemiBold : Font.Normal
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }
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
