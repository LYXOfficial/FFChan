import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Compact swatch + hex field used by the inline subtitle style editor.
Rectangle {
    id: colorField
    property string value: "#FFFFFF"
    signal clicked()

    implicitHeight: 28
    radius: 7
    color: colorFieldHover.hovered ? theme.surfaceHoverColor : theme.inputColor
    border.width: 1
    border.color: colorFieldHover.hovered ? theme.accentBorderColor : theme.borderColor

    Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
    Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

    HoverHandler { id: colorFieldHover; cursorShape: Qt.PointingHandCursor }
    MouseArea { anchors.fill: parent; onClicked: colorField.clicked() }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        spacing: 6
        Rectangle {
            implicitWidth: 16
            implicitHeight: 16
            radius: 4
            color: colorField.value
            border.width: 1
            border.color: theme.borderColor
        }
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: String(colorField.value || "").toUpperCase()
            color: theme.textColor
            font.pixelSize: 11
            font.family: "monospace"
            elide: Text.ElideRight
        }
    }
}
