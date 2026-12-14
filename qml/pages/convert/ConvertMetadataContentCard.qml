import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Container metadata tab: content metadata fields.
Card {
    required property var page

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 8

    Label {
        text: (i18n.locale, i18n.tr("convert.meta.contentSection"))
        color: theme.textColor
        font.pixelSize: 12
        font.weight: Font.DemiBold
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.title")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            ConvertMetadataResetButton { dirty: page.metaTitle !== (page.origMetaFields.title || ""); onTriggered: { page.metaTitle = page.origMetaFields.title || ""; page.markMetadataEdited() } }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            text: page.metaTitle
            onTextEdited: { page.metaTitle = text; page.markMetadataEdited() }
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.artist")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaArtist !== (page.origMetaFields.artist || ""); onTriggered: { page.metaArtist = page.origMetaFields.artist || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaArtist
                onTextEdited: { page.metaArtist = text; page.markMetadataEdited() }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.album")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaAlbum !== (page.origMetaFields.album || ""); onTriggered: { page.metaAlbum = page.origMetaFields.album || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaAlbum
                onTextEdited: { page.metaAlbum = text; page.markMetadataEdited() }
            }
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.albumArtist")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaAlbumArtist !== (page.origMetaFields.albumArtist || ""); onTriggered: { page.metaAlbumArtist = page.origMetaFields.albumArtist || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaAlbumArtist
                onTextEdited: { page.metaAlbumArtist = text; page.markMetadataEdited() }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.meta.date")); color: theme.mutedTextColor; font.pixelSize: 11 }
                Item { Layout.fillWidth: true }
                ConvertMetadataResetButton { dirty: page.metaDate !== (page.origMetaFields.date || ""); onTriggered: { page.metaDate = page.origMetaFields.date || ""; page.markMetadataEdited() } }
                PillButton {
                    iconName: "clock"
                    text: (i18n.locale, i18n.tr("pictures.exif.now"))
                    verticalPadding: 1
                    horizontalPadding: 6
                    onClicked: {
                        page.metaDate = Qt.formatDateTime(new Date(), "yyyy-MM-dd")
                        page.markMetadataEdited()
                    }
                }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaDate
                placeholderText: "2026-12-14"
                onTextEdited: { page.metaDate = text; page.markMetadataEdited() }
            }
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.genre")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaGenre !== (page.origMetaFields.genre || ""); onTriggered: { page.metaGenre = page.origMetaFields.genre || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaGenre
                onTextEdited: { page.metaGenre = text; page.markMetadataEdited() }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.track")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                ConvertMetadataResetButton { dirty: page.metaTrack !== (page.origMetaFields.track || ""); onTriggered: { page.metaTrack = page.origMetaFields.track || ""; page.markMetadataEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.metaTrack
                placeholderText: "1/12"
                onTextEdited: { page.metaTrack = text; page.markMetadataEdited() }
            }
        }
    }
}
