import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Top-level grouping of the settings page. A short title with an accent bar,
// then the cards belonging to that group.
ColumnLayout {
    id: section

    property string title: ""
    property string description: ""

    default property alias content: sectionBody.data

    Layout.fillWidth: true
    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Rectangle {
            Layout.alignment: Qt.AlignVCenter
            width: 3
            height: 13
            radius: 1.5
            color: theme.accentTextColor
        }

        Label {
            text: section.title
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }

        Label {
            visible: section.description.length > 0
            text: section.description
            color: theme.mutedTextColor
            font.pixelSize: 11
        }

        Item { Layout.fillWidth: true }
    }

    ColumnLayout {
        id: sectionBody
        Layout.fillWidth: true
        spacing: 12
    }
}
