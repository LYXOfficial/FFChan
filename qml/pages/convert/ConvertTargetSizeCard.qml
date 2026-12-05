import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Target file size -> suggested bitrate / quality estimator.
Card {
    required property var page
    readonly property bool encodingVideo: {
        const vc = page.selectedVideoCodecId()
        return vc !== "none" && vc !== "copy" && !ffmpeg.isAudioOnlyContainer(page.currentContainer())
    }
    id: targetSizeCard
    objectName: "targetSizeEstimator"
    // Bitrate/size estimation only makes sense for a real source picture;
    // synthetic black frames have no meaningful target size.
    visible: encodingVideo && !page.syntheticVideoActive &&
             page.videoCap.supportsRateControl === true &&
             page.inputPath.length > 0 && page.effectiveDuration() > 0.1
    Layout.fillWidth: true
    subtle: true
    contentPadding: 10; contentSpacing: 8

    readonly property var est: {
        // Depend on all reactive inputs (size, custom W/H, crop, rotation, fps, video/audio codecs, duration)
        void(page.mediaInfo)
        void(page.videoCap)
        void(page.startSec); void(page.endSec)
        void(page.gifLoopCount); void(page.videoCodecBox ? page.videoCodecBox.currentIndex : -1)
        void(page.audioCodecBox ? page.audioCodecBox.currentIndex : -1); void(page.aBitrateBox ? page.aBitrateBox.currentIndex : -1)
        void(page.audioRateModeIdx); void(page.audioVbrVal)
        void(page.sampleRateBox ? page.sampleRateBox.currentIndex : -1); void(page.channelsBox ? page.channelsBox.currentIndex : -1)
        void(page.resPresetBox ? page.resPresetBox.currentIndex : -1)
        void(page.customWidthField ? page.customWidthField.text : ""); void(page.customHeightField ? page.customHeightField.text : "")
        void(page.vCropW ? page.vCropW.text : ""); void(page.vCropH ? page.vCropH.text : ""); void(page.vRotateDeg)
        void(page.fpsBox ? page.fpsBox.currentIndex : -1); void(page.customFpsField ? page.customFpsField.text : "")
        return page.estimateForTargetSize(parseFloat(page.targetSizeMbText))
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 6
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("convert.targetSizeTitle"))
            color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
        }
        AppTextField {
            id: targetSizeField
            Layout.preferredWidth: 74
            text: page.targetSizeMbText
            placeholderText: "25"
            validator: DoubleValidator { bottom: 0.5; top: 100000.0; decimals: 1 }
            onTextEdited: page.targetSizeMbText = text
        }
        Label { text: "MB"; color: theme.mutedTextColor; font.pixelSize: 11 }
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 4
        Repeater {
            model: [8, 25, 50, 100]
            PillButton {
                required property int modelData
                Layout.fillWidth: true
                text: modelData + " MB"
                active: Number(page.targetSizeMbText) === modelData
                horizontalPadding: 4; verticalPadding: 3
                onClicked: {
                    page.targetSizeMbText = String(modelData)
                    targetSizeField.text = String(modelData)
                }
            }
        }
    }

    Label {
        visible: targetSizeCard.est.valid
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: targetSizeCard.est.tooSmall
              ? (i18n.locale, i18n.tr("convert.targetSizeTooSmall"))
              : (targetSizeCard.est.outW + "×" + targetSizeCard.est.outH + " · "
                 + (i18n.locale, i18n.tr("convert.suggestedBitrate")) + ": " + targetSizeCard.est.videoKbps + " kbps"
                 + (page.videoCap.supportsCrf === true
                    ? (" · " + (page.videoCap.crfLabel || "CRF") + ": " + targetSizeCard.est.suggestedCrf)
                    : ""))
        color: targetSizeCard.est.tooSmall ? "#E59400" : theme.accentTextColor
        font.pixelSize: 11; font.weight: Font.Medium
    }

    RowLayout {
        visible: targetSizeCard.est.valid && !targetSizeCard.est.tooSmall
        Layout.fillWidth: true; spacing: 6
        PillButton {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("convert.applyBitrate"))
            verticalPadding: 4; horizontalPadding: 8
            onClicked: {
                page.rateModeBox.currentIndex = 0
                page.vBitrateField.text = String(targetSizeCard.est.videoKbps)
                page.hasUnsavedChanges = true
            }
        }
        PillButton {
            visible: page.videoCap.supportsCrf === true
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("convert.applyQualityPrefix")) + " " + (page.videoCap.crfLabel || "CRF")
            verticalPadding: 4; horizontalPadding: 8
            onClicked: {
                page.rateModeBox.currentIndex = 1
                page.crfSlider.value = targetSizeCard.est.suggestedCrf
                page.hasUnsavedChanges = true
            }
        }
    }
}
