import QtQuick
import QtQuick.Controls

Switch {
    id: control

    implicitWidth: 42
    implicitHeight: 24

    // A disabled switch must read as unavailable: an accent-pink "on" track looks
    // fully active, so greys win over state colours while disabled, while keeping
    // clear track/knob/border contrast in both dark and light themes.
    opacity: enabled ? 1.0 : 0.78
    Behavior on opacity { NumberAnimation { duration: 120 } }

    indicator: Rectangle {
        implicitWidth: 42
        implicitHeight: 24
        x: control.leftPadding
        y: parent.height / 2 - height / 2
        radius: 12
        color: !control.enabled
               ? (control.checked ? (theme.dark ? "#3D4357" : "#BFC7D8")
                                  : (theme.dark ? "#252935" : "#E5EAF4"))
               : (control.checked ? theme.color : theme.subtleColor)
        border.width: (!control.enabled || !control.checked) ? 1 : 0
        border.color: !control.enabled
                      ? (theme.dark ? "#5A627C" : "#9FA9BD")
                      : theme.borderColor

        Behavior on color { ColorAnimation { duration: 130 } }

        Rectangle {
            x: control.checked ? parent.width - width - 3 : 3
            y: (parent.height - height) / 2
            width: (control.enabled && control.down) ? 21 : 18
            height: 18
            radius: 9
            color: !control.enabled
                   ? (theme.dark ? (control.checked ? "#C7CFE0" : "#9BA4B8") : "#FFFFFF")
                   : (control.checked ? theme.onAccentColor : theme.surfaceColor)
            border.width: (!control.enabled || !control.checked) ? 1 : 0
            border.color: !control.enabled
                          ? (theme.dark ? "#76809C" : "#909AB0")
                          : theme.borderColor

            Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
            Behavior on width { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
            Behavior on border.color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
        }
    }

    contentItem: Text {
        visible: control.text.length > 0
        text: control.text
        font.pixelSize: 13
        color: control.enabled ? theme.textColor : theme.mutedTextColor
        verticalAlignment: Text.AlignVCenter
        leftPadding: control.indicator.width + 8
    }
}
