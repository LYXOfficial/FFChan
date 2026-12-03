import QtQuick
import QtQuick.Controls

// Shared styled tooltip for parameter help and "not recommended" reasons.
// The default Qt Quick Controls tooltip is a cramped grey box; this one is a
// theme-aware rounded card with wrapped, readable text.
ToolTip {
    id: root

    property int maxTextWidth: 300

    delay: 300
    timeout: 12000
    padding: 0

    background: Rectangle {
        implicitWidth: body.implicitWidth + 22
        implicitHeight: body.implicitHeight + 16
        radius: 10
        color: theme.dark ? "#242b34" : "#FFFFFF"
        border.width: 1
        border.color: theme.dark ? "#3b4652" : theme.borderColor
    }

    contentItem: Text {
        id: body
        text: root.text
        color: theme.dark ? "#E8EAED" : theme.textColor
        font.pixelSize: 11
        lineHeight: 1.15
        wrapMode: Text.WordWrap
        width: Math.min(tm.advanceWidth, root.maxTextWidth)

        TextMetrics {
            id: tm
            font: body.font
            text: root.text
        }
    }
}
