import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Container metadata tab: location and device fields.
Card {
    required property var page

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        Label {
            text: (i18n.locale, i18n.tr("convert.meta.deviceSection"))
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.metaLocation")) }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.location")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            ConvertMetadataResetButton { dirty: page.metaLocation !== (page.origMetaFields.location || ""); onTriggered: { page.metaLocation = page.origMetaFields.location || ""; page.markMetadataEdited() } }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            text: page.metaLocation
            placeholderText: "+39.9042+116.4074/"
            onTextEdited: { page.metaLocation = text; page.markMetadataEdited() }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.make")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaMake !== (page.origMetaFields.make || ""); onTriggered: { page.metaMake = page.origMetaFields.make || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaMake
                onTextEdited: { page.metaMake = text; page.markMetadataEdited() }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.model")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaModel !== (page.origMetaFields.model || ""); onTriggered: { page.metaModel = page.origMetaFields.model || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaModel
                onTextEdited: { page.metaModel = text; page.markMetadataEdited() }
            }
        }
    }
}
