import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Every settings card shares one anatomy:
//
//   [ title  ?  ][ status chip ][ header actions ]
//   [ description ]
//   ════════════════════════════════════════════
//   rows (each row draws its own top divider)
//
// `actions` takes a plain list of buttons, e.g.
//     actions: [ SettingsButton { ... }, SettingsButton { ... } ]
Card {
    id: root

    property string title: ""
    property string description: ""
    property string helpText: ""
    property string statusText: ""
    // accent | ok | danger | muted
    property string statusTone: "muted"

    property alias actions: actionsRow.data
    default property alias body: bodyColumn.data

    Layout.fillWidth: true
    contentPadding: 18
    contentSpacing: 0

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            visible: root.title.length > 0
            spacing: 8

            Label {
                Layout.maximumWidth: 380
                text: root.title
                color: theme.textColor
                font.pixelSize: 14
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: root.helpText
            }

            Item { Layout.fillWidth: true }

            SettingsChip {
                Layout.alignment: Qt.AlignVCenter
                text: root.statusText
                tone: root.statusTone
            }

            RowLayout {
                id: actionsRow
                // Nested layouts default to filling: an empty action row would
                // otherwise steal the slack and leave the status chip floating.
                Layout.fillWidth: false
                Layout.alignment: Qt.AlignVCenter
                spacing: 8
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: root.title.length > 0 ? 4 : 0
            visible: root.description.length > 0
            text: root.description
            color: theme.mutedTextColor
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }

        // Breathing room between the header and the first row divider.
        Item {
            Layout.preferredHeight: (root.title.length > 0 || root.description.length > 0) ? 12 : 0
        }

        ColumnLayout {
            id: bodyColumn
            Layout.fillWidth: true
            spacing: 12
        }
    }
}
