import QtQuick

Rectangle {
    id: root

    property real value: 0.0
    property bool indeterminate: false
    property bool paused: false

    implicitHeight: 7
    implicitWidth: 180
    radius: height / 2
    color: theme.dark ? "#353949" : "#DDE2EE"
    border.width: 1
    border.color: theme.borderColor
    clip: true

    Rectangle {
        visible: !root.indeterminate
        height: parent.height
        width: Math.max(root.value > 0 ? height : 0, parent.width * Math.max(0, Math.min(1, root.value)))
        radius: parent.radius
        color: root.paused ? "#E59400" : theme.accentTextColor

        Behavior on width { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        Behavior on color { ColorAnimation { duration: 140 } }
    }

    Rectangle {
        id: indBar
        visible: root.indeterminate
        width: parent.width * 0.35
        height: parent.height
        radius: parent.radius
        color: theme.accentTextColor

        SequentialAnimation on x {
            running: root.visible && root.indeterminate
            loops: Animation.Infinite
            NumberAnimation { from: -indBar.width; to: root.width; duration: 1100; easing.type: Easing.InOutCubic }
        }
    }
}
