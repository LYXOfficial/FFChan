import QtQuick
import QtQuick.Controls

// Small "?" icon that explains a non-obvious parameter on hover (desktop) or
// tap (touchscreens). Use it next to labels of encoder/format options that
// ordinary users cannot be expected to know. The tooltip text should be plain
// language, not encoder jargon.
Item {
    id: root

    property string text: ""
    property bool tappedOpen: false
    readonly property bool activeVisual: hover.hovered || tappedOpen

    implicitWidth: visible ? 16 : 0
    implicitHeight: visible ? 16 : 0
    visible: text.length > 0

    onVisibleChanged: {
        if (!visible) {
            tappedOpen = false
            tip.close()
        }
    }

    FaIcon {
        anchors.centerIn: parent
        name: "question-circle"
        size: 12
        color: root.activeVisual ? theme.accentTextColor : theme.mutedTextColor
        opacity: root.activeVisual ? 1.0 : 0.72
        scale: tap.pressed ? 0.88 : (root.activeVisual ? 1.12 : 1.0)

        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.WhatsThisCursor
        onHoveredChanged: {
            if (hovered) {
                if (!tip.visible)
                    tip.open()
            } else if (!root.tappedOpen) {
                tip.close()
            }
        }
    }

    TapHandler {
        id: tap
        // Expand hit area to 32x32 px for touchscreens without affecting layout.
        margin: 8
        onTapped: {
            if (root.tappedOpen) {
                root.tappedOpen = false
                tip.close()
            } else {
                root.tappedOpen = true
                tip.open()
            }
        }
    }

    HelpToolTip {
        id: tip
        text: root.text
        delay: root.tappedOpen ? 0 : 350
        closePolicy: root.tappedOpen
                     ? (Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent)
                     : Popup.NoAutoClose
        onClosed: root.tappedOpen = false
    }
}
