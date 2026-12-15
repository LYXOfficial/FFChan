import QtQuick
import QtQuick.Layouts

// Touch-sized action button. TapHandler is used instead of MouseArea so a drag
// that starts on a button still scrolls the surrounding Flickable.
Rectangle {
    id: root

    property string text: ""
    property string iconName: ""
    property bool primary: false
    property bool active: false

    signal clicked()

    readonly property color fgColor: !enabled
                                        ? theme.mutedTextColor
                                        : primary
                                          ? theme.onAccentColor
                                          : active
                                            ? theme.accentTextColor
                                            : theme.textColor
    readonly property color bgColor: primary
                                      ? theme.color
                                      : active
                                        ? theme.accentSoftColor
                                        : theme.subtleColor

    implicitWidth: row.implicitWidth + 28
    implicitHeight: 44
    radius: 14
    color: bgColor
    border.width: 1
    border.color: primary ? "transparent" : (active ? theme.accentBorderColor : theme.borderColor)
    opacity: enabled ? 1.0 : 0.5
    scale: tap.pressed && enabled ? 0.97 : 1.0

    Behavior on color {
        ColorAnimation { duration: 130 }
    }
    Behavior on scale {
        NumberAnimation { duration: 110; easing.type: Easing.OutCubic }
    }

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 7

        MobileIcon {
            visible: root.iconName.length > 0
            name: root.iconName
            size: 18
            color: root.fgColor
        }

        Text {
            visible: root.text.length > 0
            text: root.text
            color: root.fgColor
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
    }

    TapHandler {
        id: tap
        enabled: root.enabled
        onTapped: root.clicked()
    }

    Accessible.role: Accessible.Button
    Accessible.name: root.text
    Accessible.onPressAction: if (root.enabled) root.clicked()
}
