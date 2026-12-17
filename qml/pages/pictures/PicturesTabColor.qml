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

    ResettableSlider {
        label: (i18n.locale, i18n.tr("pictures.brightness"))
        from: -100; to: 100; value: page.brightness
        onEdited: (v) => { page.brightness = v; page.schedulePreview(true) }
    }
    ResettableSlider {
        label: (i18n.locale, i18n.tr("pictures.contrast"))
        from: -100; to: 100; value: page.contrast
        onEdited: (v) => { page.contrast = v; page.schedulePreview(true) }
    }
    ResettableSlider {
        label: (i18n.locale, i18n.tr("pictures.saturation"))
        from: -100; to: 100; value: page.saturation
        onEdited: (v) => { page.saturation = v; page.schedulePreview(true) }
    }
    ResettableSlider {
        label: (i18n.locale, i18n.tr("pictures.hue"))
        from: -180; to: 180; value: page.hueShift; valueSuffix: "°"
        onEdited: (v) => { page.hueShift = v; page.schedulePreview(true) }
    }
}
