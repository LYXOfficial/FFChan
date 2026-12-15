import QtQuick

// Label + switch in one tap target. Kept dependency-free so it can live inside a
// Flow while the parent scrolls without stealing drag gestures.
Item {
    id: root

    property string text: ""
    property bool checked: false

    signal toggled()

    implicitWidth: label.implicitWidth + 52
    implicitHeight: 32

    Text {
        id: label
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        text: root.text
        color: theme.textColor
        font.pixelSize: 14
    }

    Rectangle {
        id: track
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 44
        height: 26
        radius: 13
        color: root.checked ? theme.color : theme.subtleColor
        border.width: 1
        border.color: root.checked ? "transparent" : theme.borderColor

        Behavior on color {
            ColorAnimation { duration: 130 }
        }

        Rectangle {
            width: 20
            height: 20
            radius: 10
            y: 3
            x: root.checked ? parent.width - width - 3 : 3
            color: root.checked ? theme.onAccentColor : theme.surfaceColor
            border.width: root.checked ? 0 : 1
            border.color: theme.borderColor

            Behavior on x {
                NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
            }
        }
    }

    TapHandler {
        onTapped: root.toggled()
    }

    Accessible.role: Accessible.CheckBox
    Accessible.name: root.text
    Accessible.checked: root.checked
    Accessible.onToggleAction: root.toggled()
}
