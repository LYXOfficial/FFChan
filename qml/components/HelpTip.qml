import QtQuick
import QtQuick.Controls

// Small "?" icon that explains a non-obvious parameter on hover. Use it next to
// labels of encoder/format options that ordinary users cannot be expected to
// know. The tooltip text should be plain language, not encoder jargon.
Item {
    id: root

    property string text: ""
    implicitWidth: visible ? 16 : 0
    implicitHeight: 16
    visible: text.length > 0

    FaIcon {
        anchors.centerIn: parent
        name: "question-circle"
        size: 11
        color: theme.mutedTextColor
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.WhatHandCursor
    }

    HelpToolTip { visible: hover.hovered; text: root.text }
}
