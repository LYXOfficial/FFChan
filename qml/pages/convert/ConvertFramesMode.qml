import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Extract-frames mode panel (single frame / batch frames).
ColumnLayout {
    required property var page
    visible: page.studioMode === 1
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
    spacing: 12

    RowLayout {
        Layout.fillWidth: true; spacing: 8
        PillButton { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("frames.single")); active: !page.batchFrameMode; onClicked: page.batchFrameMode = false }
        PillButton { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("frames.batch")); active: page.batchFrameMode; onClicked: page.batchFrameMode = true }
    }
    ColumnLayout {
        visible: !page.batchFrameMode; Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("frames.timestamp")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            PillButton { horizontalPadding: 8; verticalPadding: 4; text: (i18n.locale, i18n.tr("frames.usePlayhead")); onClicked: page.frameTimestampSec = Number((page.mediaPlayer.position / 1000.0).toFixed(2)) }
        }
        AppTextField {
            Layout.fillWidth: true
            text: String(page.frameTimestampSec)
            onEditingFinished: {
                const sec = Math.max(0, parseFloat(text) || 0)
                page.frameTimestampSec = sec
                page.seekToMs(sec * 1000.0, true)
            }
        }
    }
    RowLayout {
        visible: page.batchFrameMode; Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            Label { text: (i18n.locale, i18n.tr("frames.fps")); color: theme.mutedTextColor; font.pixelSize: 12 }
            AppTextField { id: batchFpsField; Layout.fillWidth: true; text: "1"; validator: DoubleValidator { bottom: 0.01; top: 120; decimals: 3 } }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            Label { text: (i18n.locale, i18n.tr("frames.prefix")); color: theme.mutedTextColor; font.pixelSize: 12 }
            AppTextField { id: framePrefixField; Layout.fillWidth: true; text: "frame" }
        }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("pictures.outputFormat")); color: theme.mutedTextColor; font.pixelSize: 12 }
        AppComboBox { id: frameFmtBox; Layout.fillWidth: true; model: ["PNG", "JPG", "WebP"]; onCurrentIndexChanged: page.updateOutputSuggestion() }
    }
    ColumnLayout {
        visible: !page.batchFrameMode && frameFmtBox.currentIndex > 0; Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.quality")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: Math.round(frameQualitySlider.value) + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { id: frameQualitySlider; Layout.fillWidth: true; from: 10; to: 100; stepSize: 1; value: 92 }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("pictures.resize")); color: theme.mutedTextColor; font.pixelSize: 12 }
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            AppTextField { id: frameWField; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("convert.placeholderWidth")) }
            Label { text: "×"; color: theme.mutedTextColor }
            AppTextField { id: frameHField; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("convert.placeholderHeight")) }
        }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("common.scaleAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("common.help.scaleAlgo")) }
        }
        AppComboBox { id: frameScaleBox; Layout.fillWidth: true; model: page.scaleAlgoOptions; textRole: "label" }
    }

    Component.onCompleted: {
        page.batchFpsField = batchFpsField
        page.framePrefixField = framePrefixField
        page.frameFmtBox = frameFmtBox
        page.frameQualitySlider = frameQualitySlider
        page.frameWField = frameWField
        page.frameHField = frameHField
        page.frameScaleBox = frameScaleBox
    }
}
