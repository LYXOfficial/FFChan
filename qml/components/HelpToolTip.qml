import QtQuick
import QtQuick.Controls

// Shared styled tooltip for parameter help and "not recommended" reasons.
ToolTip {
    id: root

    property int maxTextWidth: 260

    delay: 350
    timeout: 10000
    margins: 8
    leftPadding: 12
    rightPadding: 12
    topPadding: 8
    bottomPadding: 8

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 120; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 80; easing.type: Easing.InCubic }
    }

    background: Rectangle {
        radius: 8
        color: theme.dark ? "#242933" : "#FFFFFF"
        border.width: 1
        border.color: theme.dark ? "#3D4655" : "#D6DCE5"

        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: -1
            anchors.rightMargin: -1
            anchors.topMargin: 0
            anchors.bottomMargin: -2
            z: -1
            radius: 9
            color: theme.dark ? "#40000000" : "#14000000"
        }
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
            lineHeight: 1.35
            wrapMode: Text.Wrap
        }

        TextMetrics {
            id: tm
            font: body.font
            text: root.text
        }
    }
}
