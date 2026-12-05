import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// GIF mode panel (start/end, fps, width, scaling).
ColumnLayout {
    required property var page
    visible: page.studioMode === 2
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
    spacing: 12

    RowLayout {
        Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.startTime")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.trimStart")) }
            }
            AppTextField { Layout.fillWidth: true; text: page.startSec > 0 ? String(page.startSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
                onEditingFinished: page.applyTrimStart(text) }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.endTime")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.trimEnd")) }
            }
            AppTextField { Layout.fillWidth: true; text: page.endSec > 0 ? String(page.endSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
                onEditingFinished: page.applyTrimEnd(text) }
        }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("gif.fps")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: Math.round(gifFpsSlider.value) + " fps"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { id: gifFpsSlider; Layout.fillWidth: true; from: 5; to: 30; stepSize: 1; value: 15 }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("gif.width")); color: theme.mutedTextColor; font.pixelSize: 12 }
        AppTextField { id: gifWidthField; Layout.fillWidth: true; text: "480"; validator: IntValidator { bottom: 64; top: 3840 } }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("common.scaleAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("common.help.scaleAlgo")) }
        }
        AppComboBox { id: gifScaleBox; Layout.fillWidth: true; model: page.scaleAlgoOptions; textRole: "label" }
    }

    Component.onCompleted: {
        page.gifFpsSlider = gifFpsSlider
        page.gifWidthField = gifWidthField
        page.gifScaleBox = gifScaleBox
    }
}
