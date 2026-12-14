import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// EXIF tab: author, rights and description fields.
Card {
    required property var page
    required property var tab

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 8

    Label {
        text: (i18n.locale, i18n.tr("pictures.exif.authorSection"))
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.artist")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("artist"); onTriggered: page.resetExifField("artist") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifArtist
                onTextEdited: if (page.exifWritable) page.setExifField("artist", text)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.copyright")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("copyright"); onTriggered: page.resetExifField("copyright") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifCopyright
                onTextEdited: if (page.exifWritable) page.setExifField("copyright", text)
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.description")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("description"); onTriggered: page.resetExifField("description") }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            readOnly: !page.exifWritable
            text: page.exifDescription
            onTextEdited: if (page.exifWritable) page.setExifField("description", text)
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.userComment")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("userComment"); onTriggered: page.resetExifField("userComment") }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            readOnly: !page.exifWritable
            text: page.exifUserComment
            onTextEdited: if (page.exifWritable) page.setExifField("userComment", text)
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.software")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("software"); onTriggered: page.resetExifField("software") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifSoftware
                onTextEdited: if (page.exifWritable) page.setExifField("software", text)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("pictures.exif.orientation")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.exifOrientation")) }
                Item { Layout.fillWidth: true }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("orientation"); onTriggered: page.resetExifField("orientation") }
            }
            AppComboBox {
                Layout.fillWidth: true
                enabled: page.exifWritable
                model: tab.orientationOptions
                textRole: "label"
                currentIndex: tab.orientationIndexFor(page.exifOrientation)
                onActivated: (idx) => {
                    if (page.exifWritable) page.setExifField("orientation", tab.orientationOptions[idx].id)
                }
            }
        }
    }
}
