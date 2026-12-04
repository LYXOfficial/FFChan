import QtQuick
import QtQuick.Controls

// Shared styled tooltip for parameter help and "not recommended" reasons.
// The default Qt Quick Controls tooltip is a cramped grey box; this one is a
// compact, theme-aware popover with wrapped, readable text.
ToolTip {
    id: root

    property int maxTextWidth: 260

    delay: 300
    timeout: 10000
    padding: 0

    background: Rectangle {
        implicitWidth: body.implicitWidth + 20
        implicitHeight: body.implicitHeight + 14
        radius: 7
        color: theme.dark ? "#262C35" : "#FFFFFF"
        border.width: 1
        border.color: theme.dark ? "#3A4350" : "#E2E6EA"
    }

    contentItem: Text {
        id: body
        text: root.text
        color: theme.dark ? "#ECEEF1" : "#1F2329"
        font.pixelSize: 11
        lineHeight: 1.25
        wrapMode: Text.WordWrap
        width: Math.min(tm.advanceWidth, root.maxTextWidth)

        TextMetrics {
            id: tm
            font: body.font
            text: root.text
        }
    }
}
