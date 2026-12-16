import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Resolution / custom size / aspect fit / scaling / frame rate / pixel format.
ColumnLayout {
    required property var page
    readonly property bool encodingVideo: {
        const vc = page.selectedVideoCodecId()
        return vc !== "none" && vc !== "copy" && !ffmpeg.isAudioOnlyContainer(page.currentContainer())
    }
    Layout.fillWidth: true
    spacing: 12
    visible: encodingVideo
    ColumnLayout {
        visible: encodingVideo; Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.resolution")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.resolution")) }
        }
        AppComboBox {
            id: resPresetBox
            enabled: !page.codecResolutionLocked
            Layout.fillWidth: true
            model: page.resPresets
            textRole: "label"
            onActivated: {
                page.hasUnsavedChanges = true
                page.resetVideoView()
            }
        }
    }

    RowLayout {
        visible: encodingVideo && resPresetBox.currentIndex === page.resPresets.length - 1
        Layout.fillWidth: true; spacing: 8
        AppTextField {
            id: customWidthField; Layout.fillWidth: true; text: "1920"; enabled: !page.codecResolutionLocked; placeholderText: (i18n.locale, i18n.tr("convert.placeholderWidth"))
            validator: IntValidator { bottom: 0; top: 15360 }
            onTextEdited: { page.hasUnsavedChanges = true; page.resetVideoView() }
        }
        Label { text: "×"; color: theme.mutedTextColor }
        AppTextField {
            id: customHeightField; Layout.fillWidth: true; text: "1080"; enabled: !page.codecResolutionLocked; placeholderText: (i18n.locale, i18n.tr("convert.placeholderHeight"))
            validator: IntValidator { bottom: 0; top: 8640 }
            onTextEdited: { page.hasUnsavedChanges = true; page.resetVideoView() }
        }
    }

    Label {
        readonly property int customW: parseInt(customWidthField.text) || 0
        readonly property int customH: parseInt(customHeightField.text) || 0
        readonly property string curPixFmt: (pixFmtBox.currentIndex >= 0 && pixFmtBox.currentIndex < page.pixFmtOptions.length)
                                            ? (page.pixFmtOptions[pixFmtBox.currentIndex].id || "auto") : "auto"
        visible: encodingVideo && resPresetBox.currentIndex === page.resPresets.length - 1
                 && ((customW > 0 && customW % 2 === 1) || (customH > 0 && customH % 2 === 1))
                 && ffmpeg.requiresEvenDimensions(page.selectedVideoCodecId(), curPixFmt)
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: 11
        color: theme.mutedTextColor
        text: (i18n.locale, i18n.tr("convert.oddDimEvenHint"))
    }

    RowLayout {
        visible: encodingVideo && page.batchMode && resPresetBox.currentIndex > 0
        Layout.fillWidth: true; spacing: 8
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("batch.resFitNoUpscale")); color: theme.textColor; font.pixelSize: 11; wrapMode: Text.Wrap }
        AppSwitch {
            checked: page.batchResFitNoUpscale
            onToggled: { page.batchResFitNoUpscale = checked; page.resetVideoView() }
        }
    }

    ColumnLayout {
        visible: encodingVideo && resPresetBox.currentIndex > 0 && !(page.batchMode && page.batchResFitNoUpscale) && page.isAspectMismatch()
        Layout.fillWidth: true; spacing: 6
        Label { text: (i18n.locale, i18n.tr("convert.aspectFit")); color: theme.mutedTextColor; font.pixelSize: 12 }
        RowLayout {
            Layout.fillWidth: true; spacing: 6
            PillButton { text: (i18n.locale, i18n.tr("convert.aspectStretch")); active: page.aspectMode === "stretch"; horizontalPadding: 9; verticalPadding: 4; onClicked: page.aspectMode = "stretch" }
            PillButton { text: (i18n.locale, i18n.tr("convert.aspectCrop")); active: page.aspectMode === "crop"; horizontalPadding: 9; verticalPadding: 4; onClicked: page.aspectMode = "crop" }
            PillButton { text: (i18n.locale, i18n.tr("convert.aspectPad")); active: page.aspectMode === "pad"; horizontalPadding: 9; verticalPadding: 4; onClicked: page.aspectMode = "pad" }
            Rectangle {
                visible: page.aspectMode === "pad"
                Layout.preferredWidth: 22; Layout.preferredHeight: 22; radius: 6
                color: page.padColor; border.width: 1; border.color: theme.borderColor
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.padColorPicker.openWithColor(page.padColor) }
            }
        }
    }

    ColumnLayout {
        visible: encodingVideo; Layout.fillWidth: true; spacing: 5
        RowLayout {
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("common.scaleAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("common.help.scaleAlgo")) }
        }
        AppComboBox { id: scaleAlgoBox; Layout.fillWidth: true; model: page.scaleAlgoOptions; textRole: "label" }
        Label {
            visible: resPresetBox.currentIndex <= 0 || (!page.previewSizeInfo.resized && !page.bypassVisualFx)
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pixelSize: 11
            color: theme.mutedTextColor
            text: (i18n.locale, i18n.tr("common.scaleAlgoPreviewOnlyHint"))
        }
    }

    RowLayout {
        visible: encodingVideo; Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true; spacing: 5
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.fps")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.fps")) }
            }
            AppComboBox { id: fpsBox; Layout.fillWidth: true; enabled: !page.codecFpsLocked; model: page.fpsOptions; textRole: "label"; onActivated: page.markParamsDirty() }
        }
        ColumnLayout {
            visible: page.presetOptions.length > 0
            Layout.fillWidth: true; spacing: 5
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.encoderPreset")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.preset")) }
            }
            AppComboBox { id: speedPresetBox; Layout.fillWidth: true; model: page.presetOptions; textRole: "label"; onActivated: page.markParamsDirty() }
        }
    }

    ColumnLayout {
        visible: encodingVideo && fpsBox.currentIndex === page.fpsOptions.length - 1
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("convert.customFps")); color: theme.mutedTextColor; font.pixelSize: 12 }
        AppTextField {
            id: customFpsField; Layout.fillWidth: true; text: "29.97"; enabled: !page.codecFpsLocked; placeholderText: "23.976 / 29.97 / 60"
            validator: DoubleValidator { bottom: 0.1; top: 240.0; decimals: 3 }
            onTextEdited: page.markParamsDirty()
        }
    }

    RowLayout {
        visible: encodingVideo && page.batchMode && fpsBox.currentIndex > 0
        Layout.fillWidth: true; spacing: 8
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("batch.fpsCapOnly")); color: theme.textColor; font.pixelSize: 11; wrapMode: Text.Wrap }
        AppSwitch {
            checked: page.batchFpsCapOnly
            onToggled: page.batchFpsCapOnly = checked
        }
    }

    ColumnLayout {
        visible: encodingVideo && page.pixFmtOptions.length > 0
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.pixFmt")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.pixfmt")) }
        }
        AppComboBox { id: pixFmtBox; Layout.fillWidth: true; model: page.pixFmtOptions; textRole: "label"; onActivated: page.markParamsDirty() }
    }

    ColumnLayout {
        id: hdrSection
        readonly property string sourceColor: (page.mediaInfo && page.mediaInfo.hasVideo && page.mediaInfo.colorSummary)
                                              ? String(page.mediaInfo.colorSummary) : ""
        readonly property bool sourceIsHdr: page.mediaInfo && page.mediaInfo.isHdr === true
        visible: encodingVideo
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.hdrMode")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hdrMode")) }
            Item { Layout.fillWidth: true }
            Label {
                visible: hdrSection.sourceColor.length > 0
                text: hdrSection.sourceColor
                color: hdrSection.sourceIsHdr ? theme.accentTextColor : theme.mutedTextColor
                font.pixelSize: 11
                font.weight: hdrSection.sourceIsHdr ? Font.DemiBold : Font.Medium
            }
        }
        AppComboBox {
            id: hdrModeBox
            readonly property var hdrOptions: [
                { id: "auto", label: (i18n.locale, i18n.tr("convert.hdr.auto"))
                                     + (hdrSection.sourceColor.length > 0 ? (" (" + hdrSection.sourceColor + ")") : "") },
                { id: "sdr", label: (i18n.locale, i18n.tr("convert.hdr.sdr")) },
                { id: "hdr10", label: (i18n.locale, i18n.tr("convert.hdr.hdr10")) },
                { id: "hlg", label: (i18n.locale, i18n.tr("convert.hdr.hlg")) },
                { id: "tonemap_hable", label: (i18n.locale, i18n.tr("convert.hdr.tonemapHable")) },
                { id: "tonemap_mobius", label: (i18n.locale, i18n.tr("convert.hdr.tonemapMobius")) },
                { id: "tonemap_reinhard", label: (i18n.locale, i18n.tr("convert.hdr.tonemapReinhard")) }
            ]
            Layout.fillWidth: true
            model: hdrOptions
            textRole: "label"
            currentIndex: {
                for (let i = 0; i < hdrOptions.length; ++i) {
                    if (hdrOptions[i].id === page.hdrMode) return i
                }
                return 0
            }
            onActivated: (idx) => {
                if (idx >= 0 && idx < hdrOptions.length) {
                    page.hdrMode = hdrOptions[idx].id
                    page.markParamsDirty()
                }
            }
        }
    }

    Component.onCompleted: {
        page.resPresetBox = resPresetBox
        page.customWidthField = customWidthField
        page.customHeightField = customHeightField
        page.fpsBox = fpsBox
        page.customFpsField = customFpsField
        page.scaleAlgoBox = scaleAlgoBox
        page.speedPresetBox = speedPresetBox
        page.pixFmtBox = pixFmtBox
    }
}
