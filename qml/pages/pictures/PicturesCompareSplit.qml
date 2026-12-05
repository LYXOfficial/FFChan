import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// -------- SIDE-BY-SIDE ORIGINAL VS EDITED COMPARISON --------

// Side-by-side original vs processed comparison.
RowLayout {
    required property var page
    // Height of the batch strip living in PicturesCanvasPane.qml.
    required property real batchStripHeight
    visible: page.inputPath.length > 0 && page.compareSideBySide
    anchors.fill: parent
    anchors.topMargin: 56
    anchors.bottomMargin: page.batchMode ? (batchStripHeight + 20) : 60
    anchors.leftMargin: 14
    anchors.rightMargin: 14
    spacing: 12

    // Left: Original
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true
        radius: 12; color: theme.surfaceColor
        border.width: 1; border.color: theme.borderColor
        clip: true

        Image {
            anchors.fill: parent; anchors.margins: 12; anchors.topMargin: 32
            fillMode: Image.PreserveAspectFit; smooth: true; cache: false
            source: page.inputPath.length > 0 ? ("image://imgpreview/original?rev=" + imageService.previewRevision) : ""
        }
        Rectangle {
            anchors.top: parent.top; anchors.left: parent.left; anchors.margins: 8
            radius: 6; height: 22; width: origLbl.implicitWidth + 14
            color: theme.subtleColor
            Label { id: origLbl; anchors.centerIn: parent; text: (i18n.locale, i18n.tr("pictures.originalLabel")); color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
        }
    }

    // Right: Processed
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true
        radius: 12; color: theme.surfaceColor
        border.width: 1; border.color: theme.accentBorderColor
        clip: true

        Image {
            anchors.fill: parent; anchors.margins: 12; anchors.topMargin: 32
            fillMode: Image.PreserveAspectFit; smooth: true; cache: false
            source: page.inputPath.length > 0 ? ("image://imgpreview/processed?rev=" + imageService.previewRevision) : ""
        }
        Rectangle {
            anchors.top: parent.top; anchors.left: parent.left; anchors.margins: 8
            radius: 6; height: 22; width: edLbl.implicitWidth + 14
            color: theme.accentSoftColor
            Label { id: edLbl; anchors.centerIn: parent; text: (i18n.locale, i18n.tr("pictures.editedLabel")); color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.DemiBold }
        }
    }
}
