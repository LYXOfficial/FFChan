import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Video FX: rotate, flip, crop, filter, colour, blur and sharpen.
ColumnLayout {
    required property var page
    visible: page.inspectorTab === 3
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; spacing: 12

    ColumnLayout {
        Layout.fillWidth: true; spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.transform")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.transform")) }
        }
        Flow {
            Layout.fillWidth: true; spacing: 6
            PillButton { text: "0°"; active: page.vRotateDeg === 0; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.vRotateDeg = 0; page.hasUnsavedChanges = true } }
            PillButton { text: "+90°"; active: page.vRotateDeg === 90; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.vRotateDeg = 90; page.hasUnsavedChanges = true } }
            PillButton { text: "180°"; active: page.vRotateDeg === 180; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.vRotateDeg = 180; page.hasUnsavedChanges = true } }
            PillButton { text: "-90°"; active: page.vRotateDeg === -90; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.vRotateDeg = -90; page.hasUnsavedChanges = true } }
            PillButton { iconName: "arrows-alt-h"; text: (i18n.locale, i18n.tr("pictures.flipH")); active: page.vFlipH; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.vFlipH = !page.vFlipH; page.hasUnsavedChanges = true } }
            PillButton { iconName: "arrows-alt-v"; text: (i18n.locale, i18n.tr("pictures.flipV")); active: page.vFlipV; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.vFlipV = !page.vFlipV; page.hasUnsavedChanges = true } }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 6
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("convert.videoCrop")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.crop")) }
            Item { Layout.fillWidth: true }
            PillButton {
                visible: page.sourceDispW > 0 && page.sourceDispH > 0
                active: (parseInt(vCropW.text) || 0) > 0 && (parseInt(vCropH.text) || 0) > 0
                iconName: "crop-alt"
                verticalPadding: 3; horizontalPadding: 8
                text: ((parseInt(vCropW.text) || 0) > 0 && (parseInt(vCropH.text) || 0) > 0)
                      ? (i18n.locale, i18n.tr("convert.clearCropBox"))
                      : (i18n.locale, i18n.tr("convert.enableCropBox"))
                onClicked: {
                    if ((parseInt(vCropW.text) || 0) > 0 && (parseInt(vCropH.text) || 0) > 0) {
                        vCropX.text = "0"; vCropY.text = "0"; vCropW.text = "0"; vCropH.text = "0"
                    } else {
                        const sw = Math.round(page.sourceDispW)
                        const sh = Math.round(page.sourceDispH)
                        const cw = Math.max(16, Math.round(sw * 0.7))
                        const ch = Math.max(16, Math.round(sh * 0.7))
                        vCropX.text = String(Math.round((sw - cw) / 2))
                        vCropY.text = String(Math.round((sh - ch) / 2))
                        vCropW.text = String(cw)
                        vCropH.text = String(ch)
                    }
                    page.hasUnsavedChanges = true
                }
            }
        }
        GridLayout {
            Layout.fillWidth: true; columns: 2; columnSpacing: 8; rowSpacing: 6
            AppTextField { id: vCropX; Layout.fillWidth: true; text: "0"; placeholderText: "X"; validator: IntValidator { bottom: 0; top: 15360 } onTextEdited: page.hasUnsavedChanges = true }
            AppTextField { id: vCropY; Layout.fillWidth: true; text: "0"; placeholderText: "Y"; validator: IntValidator { bottom: 0; top: 8640 } onTextEdited: page.hasUnsavedChanges = true }
            AppTextField { id: vCropW; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("convert.cropWidthPlaceholder")); validator: IntValidator { bottom: 0; top: 15360 } onTextEdited: page.hasUnsavedChanges = true }
            AppTextField { id: vCropH; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("convert.cropHeightPlaceholder")); validator: IntValidator { bottom: 0; top: 8640 } onTextEdited: page.hasUnsavedChanges = true }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 6
        Label { text: (i18n.locale, i18n.tr("pictures.filterPresets")); color: theme.mutedTextColor; font.pixelSize: 12 }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Repeater {
                model: page.vFilterList
                delegate: PillButton {
                    text: modelData.label
                    active: page.vFilterPreset === modelData.id
                    horizontalPadding: 10; verticalPadding: 4
                    onClicked: { page.vFilterPreset = modelData.id; page.hasUnsavedChanges = true }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.brightness")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.vBrightness; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: page.vBrightness; onMoved: { page.vBrightness = Math.round(value); page.hasUnsavedChanges = true } }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.contrast")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.vContrast; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: page.vContrast; onMoved: { page.vContrast = Math.round(value); page.hasUnsavedChanges = true } }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.saturation")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.vSaturation; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: page.vSaturation; onMoved: { page.vSaturation = Math.round(value); page.hasUnsavedChanges = true } }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.blur")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.vBlurRadius; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 20; stepSize: 1; value: page.vBlurRadius; onMoved: { page.vBlurRadius = Math.round(value); page.hasUnsavedChanges = true } }
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            enabled: page.vBlurRadius > 0
            Label { text: (i18n.locale, i18n.tr("common.blurAlgo")); color: theme.mutedTextColor; font.pixelSize: 11 }
            AppComboBox {
                Layout.fillWidth: true
                textRole: "label"
                model: [
                    { id: "gaussian", label: (i18n.locale, i18n.tr("blurAlgo.gaussian")) },
                    { id: "box", label: (i18n.locale, i18n.tr("blurAlgo.box")) },
                    { id: "avg", label: (i18n.locale, i18n.tr("blurAlgo.avg")) }
                ]
                currentIndex: page.vBlurAlgo === "box" ? 1 : (page.vBlurAlgo === "avg" ? 2 : 0)
                onActivated: (idx) => {
                    page.vBlurAlgo = model[idx].id
                    page.hasUnsavedChanges = true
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
            Label { text: page.vSharpen + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: page.vSharpen; onMoved: { page.vSharpen = Math.round(value); page.hasUnsavedChanges = true } }
    }

    Component.onCompleted: {
        page.vCropX = vCropX
        page.vCropY = vCropY
        page.vCropW = vCropW
        page.vCropH = vCropH
    }
}
