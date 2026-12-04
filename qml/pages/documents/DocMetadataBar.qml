import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Rectangle {
    property var page: null
    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
    anchors.margins: 12
    height: 44; radius: 12
    color: theme.surfaceColor
    border.width: 1; border.color: theme.borderColor

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14; anchors.rightMargin: 8
        spacing: 10

        Label {
            Layout.fillWidth: true
            text: sysfetch.fileName(page.inputPath)
            color: theme.textColor
            font.pixelSize: 12; font.weight: Font.DemiBold
            elide: Text.ElideMiddle
        }

        PillButton {
            iconName: "plus"
            text: (i18n.locale, i18n.tr("batch.addFiles"))
            verticalPadding: 5; horizontalPadding: 10
            onClicked: page.browseInput(true)
        }

        PillButton {
            iconName: "times"
            text: (i18n.locale, i18n.tr("common.clear"))
            verticalPadding: 5; horizontalPadding: 10
            onClicked: page.requestClearLoadedFile()
        }

        PillButton {
            iconName: "folder-open"
            text: (i18n.locale, i18n.tr("common.replace"))
            verticalPadding: 5; horizontalPadding: 10
            onClicked: page.browseInput(false)
        }
    }
}
