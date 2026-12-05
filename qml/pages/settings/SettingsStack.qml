import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Label on its own line, full-width content underneath. Used by rows whose
// control cannot live in the narrow right column (mode tiles, colour swatches,
// regex field pairs, chip flows).
ColumnLayout {
    id: stack

    property string title: ""
    property string description: ""
    property string helpText: ""
    property bool showDivider: true

    default property alias content: contentHost.data

    Layout.fillWidth: true
    spacing: 0

    SettingsDivider {
        Layout.fillWidth: true
        visible: stack.showDivider
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 12
        visible: stack.title.length > 0
        spacing: 6

        Label {
            text: stack.title
            color: theme.textColor
            font.pixelSize: 13
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: stack.helpText
        }

        Item { Layout.fillWidth: true }
    }

    Label {
        Layout.fillWidth: true
        Layout.topMargin: stack.title.length > 0 ? 3 : 0
        visible: stack.description.length > 0
        text: stack.description
        color: theme.mutedTextColor
        font.pixelSize: 11
        wrapMode: Text.WordWrap
    }

    ColumnLayout {
        id: contentHost
        Layout.fillWidth: true
        Layout.topMargin: stack.title.length > 0 ? 10 : 12
        spacing: 8
    }

}
