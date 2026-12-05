import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Top mode bar (transcode / extract frames / GIF + batch actions).
Rectangle {
    required property var page

    Layout.fillWidth: true
    implicitHeight: 62
    color: theme.surfaceColor

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 22
        anchors.rightMargin: 156
        spacing: 10

        Label { text: (i18n.locale, i18n.tr("convert.title")); color: theme.textColor; font.pixelSize: 16; font.weight: Font.Bold }
        Item { Layout.preferredWidth: 8 }

        PillButton { iconName: "exchange-alt"; text: (i18n.locale, i18n.tr("convert.mode.transcode")); active: page.studioMode === 0; verticalPadding: 6; onClicked: { page.studioMode = 0; page.updateOutputSuggestion() } }
        PillButton { iconName: "camera"; enabled: page.allowVideoTools && !page.batchMode; text: (i18n.locale, i18n.tr("convert.mode.frames")); active: page.studioMode === 1; verticalPadding: 6; onClicked: { page.studioMode = 1; page.updateOutputSuggestion() } }
        PillButton { iconName: "film"; enabled: page.allowVideoTools; text: (i18n.locale, i18n.tr("convert.mode.gif")); active: page.studioMode === 2; verticalPadding: 6; onClicked: { page.studioMode = 2; page.updateOutputSuggestion() } }

        Item { Layout.fillWidth: true }

        PillButton { visible: page.inputPath.length > 0 && !page.batchMode; iconName: "plus"; text: (i18n.locale, i18n.tr("batch.addFiles")); verticalPadding: 5; onClicked: page.browseInput(true) }
        PillButton { visible: page.inputPath.length > 0; iconName: "times"; text: (i18n.locale, i18n.tr("common.clear")); verticalPadding: 5; onClicked: page.requestClearLoadedFile() }
        PillButton { visible: page.inputPath.length > 0; iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.replace")); verticalPadding: 5; onClicked: page.browseInput(false) }
    }
}