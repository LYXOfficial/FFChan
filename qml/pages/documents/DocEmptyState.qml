import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    property var page: null
    anchors.centerIn: parent
    spacing: 12

    Rectangle {
        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: 56; Layout.preferredHeight: 56; radius: 28
        color: theme.accentSoftColor
        FaIcon { anchors.centerIn: parent; name: "file-alt"; size: 22; color: theme.accentTextColor }
    }

    Label {
        Layout.alignment: Qt.AlignHCenter
        text: (i18n.locale, i18n.tr("docs.dropTitle"))
        color: theme.textColor
        font.pixelSize: 15
        font.weight: Font.DemiBold
    }

    Label {
        Layout.alignment: Qt.AlignHCenter
        Layout.maximumWidth: 420
        text: (i18n.locale, i18n.tr("docs.dropSubtitle"))
        color: theme.mutedTextColor
        font.pixelSize: 12
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }

    PillButton {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 4
        iconName: "folder-open"
        text: (i18n.locale, i18n.tr("common.browse"))
        onClicked: page.browseInput()
    }
}
