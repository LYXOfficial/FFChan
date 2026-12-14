import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Container metadata tab: rights and description fields.
Card {
    required property var page

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 8

    Label {
        text: (i18n.locale, i18n.tr("convert.meta.rightsSection"))
        color: theme.textColor
        font.pixelSize: 12
        font.weight: Font.DemiBold
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.copyright")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaCopyright !== (page.origMetaFields.copyright || ""); onTriggered: { page.metaCopyright = page.origMetaFields.copyright || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaCopyright
                onTextEdited: { page.metaCopyright = text; page.markMetadataEdited() }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.encoder")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaEncoder !== (page.origMetaFields.encoder || ""); onTriggered: { page.metaEncoder = page.origMetaFields.encoder || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaEncoder
                onTextEdited: { page.metaEncoder = text; page.markMetadataEdited() }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.description")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            ConvertMetadataResetButton { dirty: page.metaDescription !== (page.origMetaFields.description || ""); onTriggered: { page.metaDescription = page.origMetaFields.description || ""; page.markMetadataEdited() } }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            text: page.metaDescription
            onTextEdited: { page.metaDescription = text; page.markMetadataEdited() }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.userComment")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            ConvertMetadataResetButton { dirty: page.metaComment !== (page.origMetaFields.comment || ""); onTriggered: { page.metaComment = page.origMetaFields.comment || ""; page.markMetadataEdited() } }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            text: page.metaComment
            onTextEdited: { page.metaComment = text; page.markMetadataEdited() }
        }
    }
}
