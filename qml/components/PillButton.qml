import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    property string text: ""
    property string iconName: ""
    property bool active: false
    property bool primary: false
    // Idle text weight is used for inactive pills. When false the label keeps
    // the idle weight while active, so the pill size never changes with
    // `active` — required for pills living in a wrapping Flow (a bold label is
    // wider and would re-flow the row while the user drags a slider).
    property bool boldWhenActive: true
    // Marks focusable action buttons so window-level Space shortcuts can defer
    // to the focused button instead of hijacking the key.
    readonly property bool isActionButton: true
    property int horizontalPadding: 14
    property int verticalPadding: 7

    signal clicked()

    // Keyboard / screen-reader reachability (Tab traversal + Space/Enter).
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: if (enabled) root.clicked()

    Keys.onSpacePressed: (event) => {
        if (root.enabled) { root.clicked(); event.accepted = true }
    }
    Keys.onReturnPressed: (event) => {
        if (root.enabled) { root.clicked(); event.accepted = true }
    }
    Keys.onEnterPressed: (event) => {
        if (root.enabled) { root.clicked(); event.accepted = true }
    }

    implicitHeight: row.implicitHeight + verticalPadding * 2
    implicitWidth: row.implicitWidth + horizontalPadding * 2
    radius: height / 2
    opacity: enabled ? 1.0 : 0.45
    scale: (mouseArea.pressed && enabled) ? 0.96 : 1.0

    Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: 140 } }

    color: {
        if (primary) {
            return mouseArea.pressed ? Qt.darker(theme.color, 1.10)
                 : hoverHandler.hovered ? Qt.lighter(theme.color, 1.06)
                 : theme.color
        }
        if (active) {
            return hoverHandler.hovered ? Qt.rgba(theme.color.r, theme.color.g, theme.color.b, theme.dark ? 0.26 : 0.22)
                                        : theme.accentSoftColor
        }
        return hoverHandler.hovered ? theme.surfaceHoverColor : theme.subtleColor
    }

    border.width: (primary && !root.activeFocus) ? 0 : 1
    border.color: root.activeFocus
                  ? theme.accentTextColor
                  : active
                    ? theme.accentBorderColor
                    : (hoverHandler.hovered ? theme.accentBorderColor : theme.borderColor)

    Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
    Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

    readonly property color fgColor: primary
                                     ? theme.onAccentColor
                                     : (active ? theme.accentTextColor : theme.textColor)

    HoverHandler {
        id: hoverHandler
        enabled: root.enabled
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        enabled: root.enabled
        onClicked: root.clicked()
    }

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 7

        FaIcon {
            visible: root.iconName.length > 0
            name: root.iconName
            size: 13
            color: root.fgColor

            Behavior on color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
        }

        Label {
            visible: root.text.length > 0
            text: root.text
            color: root.fgColor
            font.pixelSize: 13
            font.weight: (root.primary || (root.active && root.boldWhenActive)) ? Font.DemiBold : Font.Medium

            Behavior on color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
        }
    }
}
