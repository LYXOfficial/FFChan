import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Selectable radio-style row used inside FFmpegDownloadBody for package-manager
// and binary-download source choices.
Rectangle {
    id: rowRoot

    required property var entry
    required property bool selected
    required property bool rowEnabled
    required property bool busy

    signal triggered()

    Layout.fillWidth: true
    implicitHeight: rowText.implicitHeight + 14
    radius: 10
    opacity: rowEnabled ? 1.0 : 0.6
    color: selected ? theme.accentSoftColor
                    : (rowHover.hovered && rowEnabled ? theme.surfaceHoverColor : theme.canvasColor)
    border.width: 1
    border.color: selected ? theme.accentTextColor : theme.borderColor

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 9

        Rectangle {
            implicitWidth: 14
            implicitHeight: 14
            radius: 7
            color: "transparent"
            border.width: 1.5
            border.color: rowRoot.selected ? theme.accentTextColor : theme.borderColor

            Rectangle {
                anchors.centerIn: parent
                width: 6
                height: 6
                radius: 3
                visible: rowRoot.selected
                color: theme.accentTextColor
            }
        }

        ColumnLayout {
            id: rowText
            Layout.fillWidth: true
            spacing: 2

            Label {
                Layout.fillWidth: true
                text: rowRoot.entry.label
                color: rowRoot.selected ? theme.accentTextColor : theme.textColor
                font.pixelSize: 12
                font.weight: rowRoot.selected ? Font.DemiBold : Font.Medium
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                visible: rowRoot.entry.hint.length > 0
                text: rowRoot.entry.hint
                color: rowRoot.rowEnabled ? theme.mutedTextColor : "#E59400"
                font.pixelSize: 10
                wrapMode: Text.WordWrap
            }
        }
    }

    HoverHandler {
        id: rowHover
        enabled: rowRoot.rowEnabled
        cursorShape: rowRoot.rowEnabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
    TapHandler {
        enabled: rowRoot.rowEnabled && !rowRoot.busy
        onTapped: rowRoot.triggered()
    }
}
