import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- TAB 2: PPT-STYLE MATTING ---

ColumnLayout {
    required property var page
    visible: page.inspectorTab === 2
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
    spacing: 12

    Flow {
        Layout.fillWidth: true; spacing: 6
        PillButton { text: (i18n.locale, i18n.tr("pictures.mattingOff")); active: page.mattingMode === "none"; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.mattingMode = "none"; page.schedulePreview(true) } }
        PillButton { iconName: "object-group"; text: (i18n.locale, i18n.tr("pictures.mattingPpt")); active: page.mattingMode === "ppt"; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.mattingMode = "ppt"; page.useRegionBox = true; page.userPickedKeyColorInPpt = false; page.schedulePreview(true) } }
        PillButton { iconName: "magic"; text: (i18n.locale, i18n.tr("pictures.mattingFlood")); active: page.mattingMode === "flood"; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.mattingMode = "flood"; page.schedulePreview(true) } }
        PillButton { iconName: "fill-drip"; text: (i18n.locale, i18n.tr("pictures.mattingGlobal")); active: page.mattingMode === "global"; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.mattingMode = "global"; page.schedulePreview(true) } }
    }

    // Everything below only works once a matting mode is chosen:
    // with "Off" selected the whole control group is greyed out.
    ColumnLayout {
        objectName: "mattingControls"
        Layout.fillWidth: true
        enabled: page.mattingMode !== "none"
        // Dim the whole group so labels/sliders/switches all read
        // as unavailable, not just the widgets that style enabled.
        opacity: enabled ? 1.0 : 0.5
        Behavior on opacity { NumberAnimation { duration: 140 } }
        spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.regionBox")); color: theme.textColor; font.pixelSize: 13 }
        AppSwitch { checked: page.useRegionBox; onToggled: { page.useRegionBox = checked; page.schedulePreview(true) } }
    }

    RowLayout {
        Layout.fillWidth: true
        enabled: page.mattingMode !== "none" || page.useRegionBox || imageService.strokeCount > 0
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.pptOverlay")); color: theme.textColor; font.pixelSize: 13 }
        AppSwitch { checked: page.showPptOverlay; onToggled: { page.showPptOverlay = checked; page.schedulePreview(false) } }
    }

    Flow {
        Layout.fillWidth: true; spacing: 6
        PillButton { iconName: "paint-brush"; text: (i18n.locale, i18n.tr("pictures.brushKeep")); active: page.canvasTool === "keepBrush"; horizontalPadding: 10; verticalPadding: 5; onClicked: page.canvasTool = (page.canvasTool === "keepBrush") ? "none" : "keepBrush" }
        PillButton { iconName: "eraser"; text: (i18n.locale, i18n.tr("pictures.brushRemove")); active: page.canvasTool === "removeBrush"; horizontalPadding: 10; verticalPadding: 5; onClicked: page.canvasTool = (page.canvasTool === "removeBrush") ? "none" : "removeBrush" }
        PillButton { iconName: "undo"; enabled: imageService.strokeCount > 0; text: (i18n.locale, i18n.tr("pictures.undoStroke")); horizontalPadding: 10; verticalPadding: 5; onClicked: { imageService.undoStroke(); page.schedulePreview(true) } }
        PillButton { iconName: "trash"; enabled: imageService.strokeCount > 0; text: (i18n.locale, i18n.tr("pictures.clearStrokes")); horizontalPadding: 10; verticalPadding: 5; onClicked: { imageService.clearStrokes(); page.schedulePreview(true) } }
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 6
        PillButton {
            Layout.fillWidth: true
            iconName: "magic"
            text: (i18n.locale, i18n.tr("pictures.brushModeSmart"))
            active: page.brushSmartMode
            horizontalPadding: 8; verticalPadding: 4
            onClicked: page.brushSmartMode = true
        }
        PillButton {
            Layout.fillWidth: true
            iconName: "paint-brush"
            text: (i18n.locale, i18n.tr("pictures.brushModeExact"))
            active: !page.brushSmartMode
            horizontalPadding: 8; verticalPadding: 4
            onClicked: page.brushSmartMode = false
        }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.brushMode")) }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.brushSize")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.brushSizePx + " px"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 4; to: 120; stepSize: 1; value: page.brushSizePx; onMoved: page.brushSizePx = Math.round(value) }
    }

    ColumnLayout {
        visible: page.brushSmartMode
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.brushSensitivity")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.brushSensitivity + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 10; to: 100; stepSize: 1; value: page.brushSensitivity; onMoved: page.brushSensitivity = Math.round(value) }
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("pictures.brushHint"))
        color: theme.mutedTextColor
        font.pixelSize: 11
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 8
        Label { text: (i18n.locale, i18n.tr("pictures.keyColor")); color: theme.mutedTextColor; font.pixelSize: 12 }
        Rectangle {
            Layout.preferredWidth: 24; Layout.preferredHeight: 24; radius: 6
            color: page.keyColor; border.width: 1; border.color: theme.borderColor
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: page.openColorPicker("keyColor", page.keyColor)
            }
        }
        Item { Layout.fillWidth: true }
        PillButton { iconName: "eye-dropper"; text: (i18n.locale, i18n.tr("pictures.eyedropper")); active: page.canvasTool === "eyedropper"; horizontalPadding: 9; verticalPadding: 4; onClicked: page.canvasTool = (page.canvasTool === "eyedropper") ? "none" : "eyedropper" }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.tolerance")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.tolerance")) }
            Item { Layout.fillWidth: true }
            Label { text: page.mattingTolerance; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: page.mattingTolerance; onMoved: { page.mattingTolerance = Math.round(value); page.schedulePreview(true) } }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.feather")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.feather")) }
            Item { Layout.fillWidth: true }
            Label { text: page.mattingFeather; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 40; stepSize: 1; value: page.mattingFeather; onMoved: { page.mattingFeather = Math.round(value); page.schedulePreview(true) } }
    }
    }
}
