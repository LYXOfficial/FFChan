import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// One label/description on the left, one control on the right. `controlWidth`
// keeps combo boxes and text fields on a shared column so their right edges
// line up; switches and buttons leave it at 0 and hug their own size.
ColumnLayout {
    id: row

    property string title: ""
    property string description: ""
    property string helpText: ""
    property int controlWidth: 0

    default property alias controls: controlHost.data

    Layout.fillWidth: true
    spacing: 0

    SettingsDivider { Layout.fillWidth: true }

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 12
        spacing: 16

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignVCenter
            spacing: 3

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Label {
                    text: row.title
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                HelpTip {
                    Layout.alignment: Qt.AlignVCenter
                    text: row.helpText
                }

                Item { Layout.fillWidth: true }
            }

            Label {
                Layout.fillWidth: true
                visible: row.description.length > 0
                text: row.description
                color: theme.mutedTextColor
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }

        RowLayout {
            id: controlHost
            Layout.alignment: Qt.AlignVCenter
            // Nested layouts default to filling; the label column must be the
            // only item that absorbs the leftover width.
            Layout.fillWidth: false
            Layout.preferredWidth: row.controlWidth > 0 ? row.controlWidth : -1
            spacing: 8
        }
    }
}
