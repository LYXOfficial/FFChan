import QtQuick
import QtQuick.Controls

Switch {
    id: control

    implicitWidth: 42
    implicitHeight: 24

    // A disabled switch must read as unavailable: an accent-pink "on" track looks
    // fully active, so greys win over state colours while disabled.
    opacity: enabled ? 1.0 : 0.45
    Behavior on opacity { NumberAnimation { duration: 120 } }

    indicator: Rectangle {
        implicitWidth: 42
        implicitHeight: 24
        x: control.leftPadding
        y: parent.height / 2 - height / 2
        radius: 12
        color: !control.enabled ? theme.subtleColor : (control.checked ? theme.color : theme.subtleColor)
        border.width: control.checked ? 0 : 1
        border.color: theme.borderColor

        Behavior on color { ColorAnimation { duration: 130 } }

        Rectangle {
            x: control.checked ? parent.width - width - 3 : 3
            y: (parent.height - height) / 2
            width: 18
            height: 18
            radius: 9
            color: !control.enabled ? theme.borderColor
                                     : (control.checked ? theme.onAccentColor : theme.surfaceColor)
            border.width: control.checked ? 0 : 1
            border.color: theme.borderColor

            Behavior on x { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }
        }
    }

    contentItem: Text {
        visible: control.text.length > 0
        text: control.text
        font.pixelSize: 13
        color: theme.textColor
        verticalAlignment: Text.AlignVCenter
        leftPadding: control.indicator.width + 8
    }
}
