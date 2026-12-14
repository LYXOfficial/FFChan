import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// EXIF tab summary card: container format, hints and quick actions.
Card {
    required property var page
    required property var tab

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        Label {
            Layout.fillWidth: true
            text: tab.hasExif
                  ? (i18n.locale, i18n.tr("pictures.exif.summaryHas")).replace("%1", String(tab.tagCount))
                  : (i18n.locale, i18n.tr("pictures.exif.summaryNone"))
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        Rectangle {
            visible: (tab.exifInfo.containerFormat || "").length > 0
            radius: 6
            color: theme.accentSoftColor
            implicitWidth: fmtPillLabel.implicitWidth + 12
            implicitHeight: 20

            Label {
                id: fmtPillLabel
                anchors.centerIn: parent
                text: tab.exifInfo.containerFormat || ""
                color: theme.accentTextColor
                font.pixelSize: 10
                font.weight: Font.DemiBold
            }
        }
    }

    Label {
        visible: !page.exifWritable
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("pictures.exif.readOnlyHint")).replace("%1", page.currentFormat().toUpperCase())
        color: theme.accentTextColor
        font.pixelSize: 11
    }

    Label {
        visible: tab.hasExif && !tab.hasEditableFields
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("pictures.exif.onlyBasicHint"))
        color: theme.mutedTextColor
        font.pixelSize: 11
    }

    Label {
        visible: page.batchMode && page.exifWritable
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("pictures.exif.batchHint"))
        color: theme.mutedTextColor
        font.pixelSize: 11
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6

        PillButton {
            iconName: "undo"
            text: (i18n.locale, i18n.tr("pictures.exif.reset"))
            verticalPadding: 4
            horizontalPadding: 9
            boldWhenActive: false
            enabled: page.exifWritable
            onClicked: page.syncExifFromService(false)
        }
        PillButton {
            iconName: "eraser"
            text: (i18n.locale, i18n.tr("pictures.exif.clearGps"))
            verticalPadding: 4
            horizontalPadding: 9
            boldWhenActive: false
            enabled: page.exifWritable && (page.batchMode || tab.hasAnyGps)
            onClicked: page.clearGpsFields()
        }
        PillButton {
            iconName: "trash"
            text: (i18n.locale, i18n.tr("pictures.exif.clearAll"))
            verticalPadding: 4
            horizontalPadding: 9
            boldWhenActive: false
            enabled: page.exifWritable && (page.batchMode || tab.hasExif || page.exifMode === "edit")
            onClicked: page.clearAllExifFields()
        }
    }
}
