import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- TAB 1: CROP & ROTATE (merged crop frame, rotate box and whole-image rotation) ---

ColumnLayout {
    required property var page
    visible: page.inspectorTab === 1 && !page.batchMode
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
    spacing: 14

    Label {
        text: (i18n.locale, i18n.tr("pictures.tab.crop"))
        color: theme.accentTextColor
        font.pixelSize: 13
        font.weight: Font.DemiBold
    }

    RowLayout {
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.enableCrop")); color: theme.textColor; font.pixelSize: 13; font.weight: Font.Medium }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("pictures.cropTip"))
        }
        AppSwitch {
            checked: page.cropEnabled
            onToggled: {
                page.cropEnabled = checked
                if (checked && page.cropW >= 0.99 && page.cropH >= 0.99) {
                    page.cropX = 0.1; page.cropY = 0.1; page.cropW = 0.8; page.cropH = 0.8
                }
                page.schedulePreview(true)
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 6
        Label { text: (i18n.locale, i18n.tr("pictures.cropRatios")); color: theme.mutedTextColor; font.pixelSize: 12 }
        Flow {
            Layout.fillWidth: true; spacing: 6
            PillButton { text: (i18n.locale, i18n.tr("pictures.cropNone")); active: !page.cropEnabled; horizontalPadding: 10; verticalPadding: 4; onClicked: page.applyCropRatio(0) }
            PillButton { text: "1:1"; horizontalPadding: 10; verticalPadding: 4; onClicked: page.applyCropRatio(1.0) }
            PillButton { text: "16:9"; horizontalPadding: 10; verticalPadding: 4; onClicked: page.applyCropRatio(16.0 / 9.0) }
            PillButton { text: "4:3"; horizontalPadding: 10; verticalPadding: 4; onClicked: page.applyCropRatio(4.0 / 3.0) }
            PillButton { text: "3:2"; horizontalPadding: 10; verticalPadding: 4; onClicked: page.applyCropRatio(1.5) }
            PillButton { text: "9:16"; horizontalPadding: 10; verticalPadding: 4; onClicked: page.applyCropRatio(9.0 / 16.0) }
        }
    }

    ColumnLayout {
        visible: page.cropEnabled && imageService.sourceWidth > 0
        Layout.fillWidth: true
        spacing: 3
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("pictures.cropResult")) + ": "
                      + Math.round(page.cropW * imageService.sourceWidth) + " × "
                      + Math.round(page.cropH * imageService.sourceHeight) + " px"
                color: theme.accentTextColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("pictures.help.cropResultNote"))
            }
            Item { Layout.fillWidth: true }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("pictures.cropResultNote"))
                  + ((page.rotateDeg !== 0 || page.userEditedExportSize)
                     ? (" (" + (i18n.locale, i18n.tr("pictures.cropFinalOutput")) + ": "
                        + Math.max(1, Math.round(page.effectiveBaseWidth() * (page.userEditedExportSize ? page.userScaleX : 1.0)))
                        + " × "
                        + Math.max(1, Math.round(page.effectiveBaseHeight() * (page.userEditedExportSize ? page.userScaleY : 1.0)))
                        + " px)")
                     : "")
            color: theme.mutedTextColor
            font.pixelSize: 11
        }
    }

    RowLayout {
        visible: page.cropEnabled
        Layout.fillWidth: true
        spacing: 6
        PillButton {
            text: (i18n.locale, i18n.tr("pictures.cropAdjust"))
            active: page.showCropFrame
            horizontalPadding: 10; verticalPadding: 4
            onClicked: { page.showCropFrame = true; page.schedulePreview(true) }
        }
        PillButton {
            text: (i18n.locale, i18n.tr("pictures.cropPreview"))
            active: !page.showCropFrame
            horizontalPadding: 10; verticalPadding: 4
            onClicked: { page.showCropFrame = false; page.schedulePreview(true) }
        }
        Item { Layout.fillWidth: true }
    }

    ColumnLayout {
        visible: page.cropEnabled
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.cropAngle")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.cropAngle")) }
            Item { Layout.fillWidth: true }
            Label { text: Math.round(page.cropAngle) + "°"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider {
            Layout.fillWidth: true; from: -180; to: 180; stepSize: 1
            value: page.cropAngle
            onMoved: { page.cropAngle = Math.round(value); page.schedulePreview(true) }
        }
        Flow {
            Layout.fillWidth: true; spacing: 6
            PillButton { text: "0°"; active: page.cropAngle === 0; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.cropAngle = 0; page.schedulePreview(true) } }
            PillButton { text: "-90°"; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.cropAngle = ((page.cropAngle - 90 + 180) % 360 + 360) % 360 - 180; page.schedulePreview(true) } }
            PillButton { text: "+90°"; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.cropAngle = ((page.cropAngle + 90 + 180) % 360 + 360) % 360 - 180; page.schedulePreview(true) } }
        }
    }

}
