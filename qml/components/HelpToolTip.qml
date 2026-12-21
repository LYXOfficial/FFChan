import QtQuick
import QtQuick.Controls

// Shared styled tooltip for parameter help and "not recommended" reasons.
ToolTip {
    id: root

    property int maxTextWidth: 250
    // Command previews are long single lines: monospace + break-anywhere keeps
    // them readable instead of overflowing the tooltip.
    property bool monospace: false
    property bool wrapAnywhere: false

    delay: 350
    timeout: 10000
    margins: 8
    leftPadding: 11
    rightPadding: 11
    topPadding: 7
    bottomPadding: 7

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 130; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 130; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 85; easing.type: Easing.InCubic }
            NumberAnimation { property: "scale"; from: 1.0; to: 0.97; duration: 85; easing.type: Easing.InCubic }
        }
    }

    background: Rectangle {
        radius: 6
        color: theme.dark ? "#252B34" : "#FFFFFF"
        border.width: 1
        border.color: theme.dark ? "#3D4655" : "#D0D7DE"
    }

    contentItem: Item {
        implicitWidth: Math.ceil(body.paintedWidth)
        implicitHeight: Math.ceil(body.paintedHeight)

        Text {
            id: body
            width: Math.min(Math.ceil(tm.advanceWidth), root.maxTextWidth)
            text: root.text
            color: theme.dark ? "#F0F2F5" : "#1F2329"
            font.pixelSize: 12
            font.family: root.monospace ? "monospace" : Qt.application.font.family
            wrapMode: root.wrapAnywhere ? Text.WrapAtWordBoundaryOrAnywhere : Text.Wrap
        }

        TextMetrics {
            id: tm
            font: body.font
            text: root.text
        }
    }
}
