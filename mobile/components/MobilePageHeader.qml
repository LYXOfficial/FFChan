import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root

    property string eyebrow: ""
    property string title: ""
    property string subtitle: ""
    property bool large: false

    spacing: 6

    Text {
        visible: root.eyebrow.length > 0
        Layout.fillWidth: true
        text: root.eyebrow
        color: theme.accentTextColor
        font.pixelSize: 12
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        elide: Text.ElideRight
    }

    Text {
        Layout.fillWidth: true
        text: root.title
        color: theme.textColor
        font.pixelSize: root.large ? 32 : 27
        font.weight: Font.DemiBold
        wrapMode: Text.WordWrap
    }

    Text {
        visible: root.subtitle.length > 0
        Layout.fillWidth: true
        text: root.subtitle
        color: theme.mutedTextColor
        font.pixelSize: 15
        lineHeight: 1.35
        wrapMode: Text.WordWrap
    }
}
