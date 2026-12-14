import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// PDF metadata card: structured document properties.
Card {
    required property var page
    required property var card

    visible: card.isPdfTarget && !card.isEncrypted
    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        Label {
            text: (i18n.locale, i18n.tr("docs.pdfMeta.fieldsSection"))
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.help.pdfMetaFields"))
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.title")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            DocPdfMetaResetButton { dirty: page.pdfMetaTitle !== (page.origPdfMetaFields.title || ""); onTriggered: { page.pdfMetaTitle = page.origPdfMetaFields.title || ""; page.markPdfMetaEdited() } }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            text: page.pdfMetaTitle
            onTextEdited: { page.pdfMetaTitle = text; page.markPdfMetaEdited() }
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.artist")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                DocPdfMetaResetButton { dirty: page.pdfMetaAuthor !== (page.origPdfMetaFields.author || ""); onTriggered: { page.pdfMetaAuthor = page.origPdfMetaFields.author || ""; page.markPdfMetaEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.pdfMetaAuthor
                onTextEdited: { page.pdfMetaAuthor = text; page.markPdfMetaEdited() }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("docs.pdfMeta.subject")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                DocPdfMetaResetButton { dirty: page.pdfMetaSubject !== (page.origPdfMetaFields.subject || ""); onTriggered: { page.pdfMetaSubject = page.origPdfMetaFields.subject || ""; page.markPdfMetaEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.pdfMetaSubject
                onTextEdited: { page.pdfMetaSubject = text; page.markPdfMetaEdited() }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("docs.pdfMeta.keywords")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            DocPdfMetaResetButton { dirty: page.pdfMetaKeywords !== (page.origPdfMetaFields.keywords || ""); onTriggered: { page.pdfMetaKeywords = page.origPdfMetaFields.keywords || ""; page.markPdfMetaEdited() } }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            text: page.pdfMetaKeywords
            onTextEdited: { page.pdfMetaKeywords = text; page.markPdfMetaEdited() }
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("docs.pdfMeta.creator")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                DocPdfMetaResetButton { dirty: page.pdfMetaCreator !== (page.origPdfMetaFields.creator || ""); onTriggered: { page.pdfMetaCreator = page.origPdfMetaFields.creator || ""; page.markPdfMetaEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.pdfMetaCreator
                onTextEdited: { page.pdfMetaCreator = text; page.markPdfMetaEdited() }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("docs.pdfMeta.producer")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                DocPdfMetaResetButton { dirty: page.pdfMetaProducer !== (page.origPdfMetaFields.producer || ""); onTriggered: { page.pdfMetaProducer = page.origPdfMetaFields.producer || ""; page.markPdfMetaEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.pdfMetaProducer
                onTextEdited: { page.pdfMetaProducer = text; page.markPdfMetaEdited() }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { text: (i18n.locale, i18n.tr("docs.pdfMeta.creationDate")); color: theme.mutedTextColor; font.pixelSize: 11 }
            Item { Layout.fillWidth: true }
            DocPdfMetaResetButton { dirty: page.pdfMetaCreationDate !== (page.origPdfMetaFields.creationDate || ""); onTriggered: { page.pdfMetaCreationDate = page.origPdfMetaFields.creationDate || ""; page.markPdfMetaEdited() } }
            PillButton {
                iconName: "clock"
                text: (i18n.locale, i18n.tr("pictures.exif.now"))
                verticalPadding: 1
                horizontalPadding: 6
                onClicked: {
                    page.pdfMetaCreationDate = Qt.formatDateTime(new Date(), "yyyy-MM-dd HH:mm:ss")
                    page.markPdfMetaEdited()
                }
            }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            text: page.pdfMetaCreationDate
            placeholderText: "2026-12-14 14:00:00"
            onTextEdited: { page.pdfMetaCreationDate = text; page.markPdfMetaEdited() }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { text: (i18n.locale, i18n.tr("docs.pdfMeta.modDate")); color: theme.mutedTextColor; font.pixelSize: 11 }
            Item { Layout.fillWidth: true }
            DocPdfMetaResetButton { dirty: page.pdfMetaModDate !== (page.origPdfMetaFields.modDate || ""); onTriggered: { page.pdfMetaModDate = page.origPdfMetaFields.modDate || ""; page.markPdfMetaEdited() } }
            PillButton {
                iconName: "clock"
                text: (i18n.locale, i18n.tr("pictures.exif.now"))
                verticalPadding: 1
                horizontalPadding: 6
                onClicked: {
                    page.pdfMetaModDate = Qt.formatDateTime(new Date(), "yyyy-MM-dd HH:mm:ss")
                    page.markPdfMetaEdited()
                }
            }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            text: page.pdfMetaModDate
            placeholderText: "2026-12-14 14:00:00"
            onTextEdited: { page.pdfMetaModDate = text; page.markPdfMetaEdited() }
        }
    }
}
