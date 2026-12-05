import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- TAB 4: COLOR ADJUSTMENTS ---

ColumnLayout {
    required property var page
    visible: page.inspectorTab === 4
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
    spacing: 14

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.brightness")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.brightness; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: page.brightness; onMoved: { page.brightness = Math.round(value); page.schedulePreview(true) } }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.contrast")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.contrast; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: page.contrast; onMoved: { page.contrast = Math.round(value); page.schedulePreview(true) } }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.saturation")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.saturation; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: page.saturation; onMoved: { page.saturation = Math.round(value); page.schedulePreview(true) } }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.hue")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.hueShift + "°"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: -180; to: 180; stepSize: 1; value: page.hueShift; onMoved: { page.hueShift = Math.round(value); page.schedulePreview(true) } }
    }
}
