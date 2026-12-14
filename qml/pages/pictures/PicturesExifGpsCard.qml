import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// EXIF tab: GPS coordinate fields.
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
            text: (i18n.locale, i18n.tr("pictures.exif.gpsSection"))
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.exifGps")) }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.latitude")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("gpsLatitude"); onTriggered: page.resetExifField("gpsLatitude") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifGpsLat
                placeholderText: "39.9042"
                onTextEdited: if (page.exifWritable) page.setExifField("gpsLatitude", text)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.longitude")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("gpsLongitude"); onTriggered: page.resetExifField("gpsLongitude") }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                readOnly: !page.exifWritable
                text: page.exifGpsLon
                placeholderText: "116.4074"
                onTextEdited: if (page.exifWritable) page.setExifField("gpsLongitude", text)
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true; spacing: 4
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.altitude")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
            PicturesExifResetButton { enabled: page.exifWritable; dirty: page.isExifFieldDirty("gpsAltitude"); onTriggered: page.resetExifField("gpsAltitude") }
        }
        AppTextField {
            Layout.fillWidth: true
            implicitHeight: 32
            font.pixelSize: 12
            readOnly: !page.exifWritable
            text: page.exifGpsAlt
            placeholderText: "45.5"
            onTextEdited: if (page.exifWritable) page.setExifField("gpsAltitude", text)
        }
    }
}
