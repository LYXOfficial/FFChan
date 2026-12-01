import QtQuick
import QtQuick.Controls

Slider {
    id: control

    implicitHeight: 28
    implicitWidth: 160

    background: Rectangle {
        x: control.leftPadding
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: control.availableWidth
        height: 5
        radius: 2.5
        color: theme.subtleColor

        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: 2.5
            color: control.enabled ? theme.color : theme.borderColor
        }
    }

    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: control.pressed ? 18 : (control.hovered ? 17 : 15)
        height: width
        radius: width / 2
        color: theme.surfaceColor
        border.width: 2.5
        border.color: control.enabled ? theme.accentTextColor : theme.borderColor

        Behavior on width { NumberAnimation { duration: 100 } }

        Rectangle {
            anchors.centerIn: parent
            width: 5
            height: 5
            radius: 2.5
            color: control.enabled ? theme.color : theme.borderColor
        }
    }
}
