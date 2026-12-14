import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// EXIF tab: camera and capture parameter fields.
Card {
    required property var page

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 8

    Label {
        text: (i18n.locale, i18n.tr("pictures.exif.cameraSection"))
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.make")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("make"); onTriggered: page.resetExifField("make") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifMake
                placeholderText: "Canon / Sony / Apple"
                onTextEdited: if (page.exifWritable) page.setExifField("make", text)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.model")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("model"); onTriggered: page.resetExifField("model") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifModel
                placeholderText: "EOS R5 / iPhone 16"
                onTextEdited: if (page.exifWritable) page.setExifField("model", text)
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.lensModel")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("lensModel"); onTriggered: page.resetExifField("lensModel") }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            readOnly: !page.exifWritable
            text: page.exifLensModel
            placeholderText: "RF 35mm F1.8"
            onTextEdited: if (page.exifWritable) page.setExifField("lensModel", text)
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("pictures.exif.dateTime")); color: theme.mutedTextColor; font.pixelSize: 11 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.exifDateTime")) }
            Item { Layout.fillWidth: true }
            PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("dateTimeOriginal"); onTriggered: page.resetExifField("dateTimeOriginal") }
            PillButton {
                iconName: "clock"
                text: (i18n.locale, i18n.tr("pictures.exif.now"))
                verticalPadding: 2
                horizontalPadding: 7
                enabled: page.exifWritable
                onClicked: page.setExifField("dateTimeOriginal", Qt.formatDateTime(new Date(), "yyyy:MM:dd HH:mm:ss"))
            }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            readOnly: !page.exifWritable
            text: page.exifDateTime
            placeholderText: "2026:12:14 13:00:00"
            onTextEdited: if (page.exifWritable) page.setExifField("dateTimeOriginal", text)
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.dateTimeDigitized")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("dateTimeDigitized"); onTriggered: page.resetExifField("dateTimeDigitized") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifDateTimeDigitized
                placeholderText: "2026:12:14 13:00:00"
                onTextEdited: if (page.exifWritable) page.setExifField("dateTimeDigitized", text)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.dateTimeModified")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("dateTime"); onTriggered: page.resetExifField("dateTime") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifDateTimeModified
                placeholderText: "2026:12:14 13:00:00"
                onTextEdited: if (page.exifWritable) page.setExifField("dateTime", text)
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
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.exposure")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("exposureTime"); onTriggered: page.resetExifField("exposureTime") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifExposureTime
                placeholderText: "1/250"
                onTextEdited: if (page.exifWritable) page.setExifField("exposureTime", text)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.fNumber")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("fNumber"); onTriggered: page.resetExifField("fNumber") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifFNumber
                placeholderText: "2.8"
                onTextEdited: if (page.exifWritable) page.setExifField("fNumber", text)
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
                Label { Layout.fillWidth: true; text: "ISO"; color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("iso"); onTriggered: page.resetExifField("iso") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifIso
                placeholderText: "400"
                validator: IntValidator { bottom: 1; top: 1000000 }
                onTextEdited: if (page.exifWritable) page.setExifField("iso", text)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.focalLength")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("focalLength"); onTriggered: page.resetExifField("focalLength") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifFocalLength
                placeholderText: "35"
                onTextEdited: if (page.exifWritable) page.setExifField("focalLength", text)
            }
        }
    }
}
