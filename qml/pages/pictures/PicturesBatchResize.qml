import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Batch resize strategy (original / percentage / max long edge without upscaling).

ColumnLayout {
    required property var page
    visible: page.currentFormat() !== "ico" && page.batchMode
    Layout.fillWidth: true; spacing: 8
    Label { text: (i18n.locale, i18n.tr("batch.imgScaleMode")); color: theme.mutedTextColor; font.pixelSize: 12 }
    Flow {
        Layout.fillWidth: true; spacing: 6
        PillButton {
            text: (i18n.locale, i18n.tr("batch.imgScaleOriginal"))
            active: page.batchScaleMode === "original"
            horizontalPadding: 10; verticalPadding: 4
            onClicked: page.batchScaleMode = "original"
        }
        PillButton {
            text: (i18n.locale, i18n.tr("batch.imgScalePercent"))
            active: page.batchScaleMode === "percent"
            horizontalPadding: 10; verticalPadding: 4
            onClicked: page.batchScaleMode = "percent"
        }
        PillButton {
            text: (i18n.locale, i18n.tr("batch.imgScaleMaxEdge"))
            active: page.batchScaleMode === "maxLongEdge"
            horizontalPadding: 10; verticalPadding: 4
            onClicked: page.batchScaleMode = "maxLongEdge"
        }
    }
    ColumnLayout {
        visible: page.batchScaleMode === "percent"
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("batch.imgPercentLabel")); color: theme.mutedTextColor; font.pixelSize: 11 }
            Item { Layout.fillWidth: true }
            Label { text: page.batchScalePercent + "%"; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
        }
        AppSlider {
            Layout.fillWidth: true; from: 10; to: 200; stepSize: 5
            value: page.batchScalePercent
            onMoved: page.batchScalePercent = Math.round(value)
        }
    }
    RowLayout {
        visible: page.batchScaleMode === "maxLongEdge"
        Layout.fillWidth: true; spacing: 8
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("batch.imgMaxEdgeLabel")); color: theme.mutedTextColor; font.pixelSize: 11 }
        AppTextField {
            Layout.preferredWidth: 100
            text: String(page.batchMaxLongEdge)
            validator: IntValidator { bottom: 64; top: 16384 }
            onEditingFinished: page.batchMaxLongEdge = Math.max(64, parseInt(text) || 1920)
        }
        Label { text: "px"; color: theme.mutedTextColor; font.pixelSize: 11 }
    }
}
