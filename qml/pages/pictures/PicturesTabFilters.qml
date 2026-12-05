import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- TAB 3: DEDICATED FILTERS (with the custom ColorPickerPopup for Tint!) ---

ColumnLayout {
    required property var page
    // Filter preset list (moved here with the presets grid that uses it).
    readonly property var presetFilterList: [
        { id: "none", label: (i18n.locale, i18n.tr("pictures.filterPreset.none")) },
        { id: "grayscale", label: (i18n.locale, i18n.tr("pictures.filterPreset.grayscale")) },
        { id: "sepia", label: (i18n.locale, i18n.tr("pictures.filterPreset.sepia")) },
        { id: "invert", label: (i18n.locale, i18n.tr("pictures.filterPreset.invert")) },
        { id: "cool", label: (i18n.locale, i18n.tr("pictures.filterPreset.cool")) },
        { id: "warm", label: (i18n.locale, i18n.tr("pictures.filterPreset.warm")) },
        { id: "vintage", label: (i18n.locale, i18n.tr("pictures.filterPreset.vintage")) },
        { id: "cyber", label: (i18n.locale, i18n.tr("pictures.filterPreset.cyber")) }
    ]

    visible: page.inspectorTab === 3
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
    spacing: 14

    ColumnLayout {
        Layout.fillWidth: true; spacing: 6
        Label { text: (i18n.locale, i18n.tr("pictures.filterPresets")); color: theme.mutedTextColor; font.pixelSize: 12 }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Repeater {
                model: presetFilterList
                delegate: PillButton {
                    text: modelData.label
                    active: page.filterPreset === modelData.id
                    horizontalPadding: 10; verticalPadding: 5
                    onClicked: { page.filterPreset = modelData.id; page.schedulePreview(true) }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.blur")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.blurRadius; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 20; stepSize: 1; value: page.blurRadius; onMoved: { page.blurRadius = Math.round(value); page.schedulePreview(true) } }
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            enabled: page.blurRadius > 0
            Label { text: (i18n.locale, i18n.tr("common.blurAlgo")); color: theme.mutedTextColor; font.pixelSize: 11 }
            AppComboBox {
                Layout.fillWidth: true
                textRole: "label"
                model: [
                    { id: "gaussian", label: (i18n.locale, i18n.tr("blurAlgo.gaussian")) },
                    { id: "box", label: (i18n.locale, i18n.tr("blurAlgo.box")) },
                    { id: "motion", label: (i18n.locale, i18n.tr("blurAlgo.motion")) }
                ]
                currentIndex: page.blurAlgo === "box" ? 1 : (page.blurAlgo === "motion" ? 2 : 0)
                onActivated: (idx) => {
                    page.blurAlgo = model[idx].id
                    page.schedulePreview(true)
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.sharpen")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.sharpen + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: page.sharpen; onMoved: { page.sharpen = Math.round(value); page.schedulePreview(true) } }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label { text: (i18n.locale, i18n.tr("pictures.tint")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Rectangle {
                Layout.preferredWidth: 24; Layout.preferredHeight: 24; radius: 7
                color: page.tintColor
                border.width: 1; border.color: theme.borderColor
                MouseArea {
                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                    onClicked: page.openColorPicker("tint", page.tintColor)
                }
            }
            PillButton {
                iconName: "palette"
                text: (i18n.locale, i18n.tr("common.customColor"))
                verticalPadding: 4; horizontalPadding: 9
                onClicked: page.openColorPicker("tint", page.tintColor)
            }
            Item { Layout.fillWidth: true }
            Label { text: page.tintStrength + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: page.tintStrength; onMoved: { page.tintStrength = Math.round(value); page.schedulePreview(true) } }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.vignette")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.vignette + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: page.vignette; onMoved: { page.vignette = Math.round(value); page.schedulePreview(true) } }
    }
}
