import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Container metadata tab: summary, strip toggle and quick actions.
Card {
    required property var page
    required property var section

    readonly property alias stripMetaSwitch: stripMetaSwitch

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        Label {
            Layout.fillWidth: true
            text: section.metaTags.length > 0
                  ? (i18n.locale, i18n.tr("convert.meta.summaryHas")).replace("%1", String(section.metaTags.length))
                  : (i18n.locale, i18n.tr("convert.meta.summaryNone"))
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        Rectangle {
            radius: 6
            color: theme.accentSoftColor
            implicitWidth: contPillLabel.implicitWidth + 12
            implicitHeight: 20

            Label {
                id: contPillLabel
                anchors.centerIn: parent
                text: page.currentContainer().toUpperCase()
                color: theme.accentTextColor
                font.pixelSize: 10
                font.weight: Font.DemiBold
            }
        }
    }

    Label {
        visible: page.batchMode
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("convert.meta.batchHint"))
        color: theme.mutedTextColor
        font.pixelSize: 11
    }

    RowLayout {
        Layout.fillWidth: true
        enabled: page.batchMode || section.metaTags.length > 0
        opacity: enabled ? 1.0 : 0.45
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.stripMeta")); color: theme.textColor; font.pixelSize: 12 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.stripMeta")) }
        AppSwitch {
            id: stripMetaSwitch
            checked: false
            onToggled: {
                if (checked && page.metaMode === "preserve") {
                    page.metaMode = "clear"
                }
                page.markParamsDirty()
            }
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6

        PillButton {
            iconName: "undo"
            text: (i18n.locale, i18n.tr("convert.meta.reset"))
            verticalPadding: 4
            horizontalPadding: 9
            boldWhenActive: false
            onClicked: {
                stripMetaSwitch.checked = false
                page.syncMetadataFromMediaInfo()
                page.markParamsDirty()
            }
        }
        PillButton {
            iconName: "eraser"
            text: (i18n.locale, i18n.tr("convert.meta.clearDevice"))
            verticalPadding: 4
            horizontalPadding: 9
            boldWhenActive: false
            onClicked: page.clearDeviceAndLocationMetadata()
        }
        PillButton {
            iconName: "trash"
            text: (i18n.locale, i18n.tr("pictures.exif.clearAll"))
            verticalPadding: 4
            horizontalPadding: 9
            boldWhenActive: false
            onClicked: {
                if (stripMetaSwitch.enabled) stripMetaSwitch.checked = true
                page.clearAllMetadataFields()
            }
        }
    }
}
