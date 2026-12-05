import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Audio codec, bitrate, sample rate, channels and per-codec options.
ColumnLayout {
    required property var page
    visible: page.inspectorTab === 1
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; spacing: 12

    ColumnLayout {
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("convert.audioCodec")); color: theme.mutedTextColor; font.pixelSize: 12 }
        AppComboBox {
            id: audioCodecBox
            Layout.fillWidth: true
            model: page.audioCodecOptions
            textRole: "label"
            onCurrentIndexChanged: {
                if (page.syncingCodecs) return
                page.syncAudioCodecCapabilities()
                page.markParamsDirty()
            }
        }
    }

    readonly property bool encodingAudio: page.selectedAudioCodecId() !== "none" && page.selectedAudioCodecId() !== "copy"

    // MP3 / Vorbis CBR vs VBR mode
    ColumnLayout {
        visible: encodingAudio && page.audioCap.supportsVbrQuality === true
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("convert.audioRateMode")); color: theme.mutedTextColor; font.pixelSize: 12 }
        AppComboBox {
            Layout.fillWidth: true
            model: [(i18n.locale, i18n.tr("convert.audioCbr")), (i18n.locale, i18n.tr("convert.audioVbr"))]
            currentIndex: page.audioRateModeIdx
            onActivated: (idx) => page.audioRateModeIdx = idx
        }
    }

    // VBR Quality slider (MP3 0..9 lower=better, Vorbis 0..10 higher=better)
    ColumnLayout {
        visible: encodingAudio && page.audioCap.supportsVbrQuality === true && page.audioRateModeIdx === 1
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("convert.audioVbrQuality")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: "q=" + page.audioVbrVal; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider {
            Layout.fillWidth: true
            from: Number(page.audioCap.vbrMin || 0)
            to: Number(page.audioCap.vbrMax || 9)
            stepSize: 1
            value: page.audioVbrVal
            onMoved: page.audioVbrVal = Math.round(value)
        }
    }

    ColumnLayout {
        visible: encodingAudio && page.audioCap.supportsBitrate === true &&
                 !(page.audioCap.supportsVbrQuality === true && page.audioRateModeIdx === 1)
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.audioBitrate")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.audioBitrate")) }
        }
        AppComboBox { id: aBitrateBox; Layout.fillWidth: true; model: page.audioBitrateOptions; textRole: "label"; currentIndex: 3; onActivated: page.markParamsDirty() }
    }

    ColumnLayout {
        visible: encodingAudio && page.audioCap.supportsBitrate === true &&
                 !(page.audioCap.supportsVbrQuality === true && page.audioRateModeIdx === 1) &&
                 aBitrateBox.currentIndex === page.audioBitrateOptions.length - 1
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("convert.customAudioBitrate")); color: theme.mutedTextColor; font.pixelSize: 12 }
        AppTextField {
            id: customABitrateField
            Layout.fillWidth: true
            text: "256"
            placeholderText: "32 ~ " + (page.audioCap.maxBitrate || 1536) + " kbps"
            validator: IntValidator { bottom: 32; top: page.audioCap.maxBitrate || 1536 }
            onTextEdited: page.markParamsDirty()
        }
    }

    // FLAC / WavPack Compression Level
    ColumnLayout {
        visible: encodingAudio && page.audioCap.supportsCompressionLevel === true
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("convert.audioCompLevel")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: String(page.audioCompLevel); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider {
            Layout.fillWidth: true
            from: 0
            to: Number(page.audioCap.compressionMax || 12)
            stepSize: 1
            value: page.audioCompLevel
            onMoved: page.audioCompLevel = Math.round(value)
        }
    }

    // Opus VBR Mode & Application
    RowLayout {
        visible: encodingAudio && page.audioCap.isOpus === true
        Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true; spacing: 5
            Label { text: (i18n.locale, i18n.tr("convert.opusVbr")); color: theme.mutedTextColor; font.pixelSize: 12 }
            AppComboBox {
                Layout.fillWidth: true
                model: [
                    { id: "on", label: "VBR" },
                    { id: "constrained", label: "CVBR" },
                    { id: "off", label: "CBR" }
                ]
                textRole: "label"
                onActivated: (idx) => page.opusVbrMode = model[idx].id
            }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 5
            Label { text: (i18n.locale, i18n.tr("convert.opusApp")); color: theme.mutedTextColor; font.pixelSize: 12 }
            AppComboBox {
                Layout.fillWidth: true
                model: [
                    { id: "audio", label: (i18n.locale, i18n.tr("convert.opusAudio")) },
                    { id: "voip", label: (i18n.locale, i18n.tr("convert.opusVoip")) },
                    { id: "lowdelay", label: (i18n.locale, i18n.tr("convert.opusLowDelay")) }
                ]
                textRole: "label"
                onActivated: (idx) => page.opusApplication = model[idx].id
            }
        }
    }

    // AAC Profile
    ColumnLayout {
        visible: encodingAudio && page.audioCap.isAac === true
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.aacProfile")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.aacProfile")) }
        }
        AppComboBox {
            Layout.fillWidth: true
            model: [
                { id: "auto", label: "auto" },
                { id: "aac_low", label: "AAC-LC" },
                { id: "aac_he", label: "HE-AAC" },
                { id: "aac_he_v2", label: "HE-AAC v2" }
            ]
            textRole: "label"
            onActivated: (idx) => page.aacProfile = model[idx].id
        }
    }

    RowLayout {
        visible: encodingAudio; Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true; spacing: 5
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.sampleRate")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.sampleRate")) }
            }
            AppComboBox { id: sampleRateBox; Layout.fillWidth: true; enabled: !page.codecAudioLocked; model: page.sampleRateOptions; textRole: "label"; onActivated: page.markParamsDirty() }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 5
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.channels")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.channels")) }
            }
            AppComboBox { id: channelsBox; Layout.fillWidth: true; enabled: !page.codecAudioLocked; model: page.channelOptions; textRole: "label"; onActivated: page.markParamsDirty() }
        }
    }

    ColumnLayout {
        visible: encodingAudio && sampleRateBox.currentIndex === page.sampleRateOptions.length - 1
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("convert.customSampleRate")); color: theme.mutedTextColor; font.pixelSize: 12 }
        AppTextField { id: customSampleRateField; Layout.fillWidth: true; text: "48000"; enabled: !page.codecAudioLocked; placeholderText: "8000 ~ 384000 Hz"; validator: IntValidator { bottom: 8000; top: 384000 }
            onTextEdited: page.markParamsDirty() }
    }

    Component.onCompleted: {
        page.audioCodecBox = audioCodecBox
        page.aBitrateBox = aBitrateBox
        page.customABitrateField = customABitrateField
        page.sampleRateBox = sampleRateBox
        page.customSampleRateField = customSampleRateField
        page.channelsBox = channelsBox
    }
}
