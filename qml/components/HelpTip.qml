import QtQuick

// Small "?" icon that explains a non-obvious parameter on hover. Use it next to
// labels of encoder/format options that ordinary users cannot be expected to
// know. The tooltip text should be plain language, not encoder jargon.
Item {
    id: root

    property string text: ""
    implicitWidth: visible ? 16 : 0
    implicitHeight: visible ? 16 : 0
    visible: text.length > 0

    FaIcon {
        anchors.centerIn: parent
        name: "question-circle"
        size: 12
        color: hover.hovered ? theme.accentTextColor : theme.mutedTextColor
        opacity: hover.hovered ? 1.0 : 0.72

        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on opacity { NumberAnimation { duration: 120 } }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.WhatsThisCursor
    }

    HelpToolTip { visible: hover.hovered; text: root.text }
}
