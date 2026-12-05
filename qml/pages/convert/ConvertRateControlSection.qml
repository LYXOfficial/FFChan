import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Rate control mode, CRF quality slider and target video bitrate.
ColumnLayout {
    required property var page
    readonly property bool encodingVideo: {
        const vc = page.selectedVideoCodecId()
        return vc !== "none" && vc !== "copy" && !ffmpeg.isAudioOnlyContainer(page.currentContainer())
    }
    Layout.fillWidth: true
    spacing: 12
    visible: encodingVideo && (page.videoCap.supportsRateControl === true
                               || (page.videoCap.supportsCrf === true && rateModeBox.currentIndex === 1))
    ColumnLayout {
        visible: encodingVideo && page.videoCap.supportsRateControl === true && page.videoCap.supportsCrf === true
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.rateControl")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.rateControl")) }
        }
        AppComboBox {
            id: rateModeBox
            Layout.fillWidth: true
            model: [(i18n.locale, i18n.tr("convert.rateMode.bitrate")),
                    (page.videoCap.crfLabel || "CRF") + " "
                    + (i18n.locale, i18n.tr("convert.rateMode.crf"))]
            onActivated: page.markParamsDirty()
        }
    }

    ColumnLayout {
        visible: encodingVideo && page.videoCap.supportsCrf === true && rateModeBox.currentIndex === 1
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (page.videoCap.crfLabel || "CRF"); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.crf")) }
            Item { Layout.fillWidth: true }
            Label {
                text: Math.round(crfSlider.value) + " · " + (Math.round(crfSlider.value) <= (crfSlider.from + (crfSlider.to - crfSlider.from) * 0.3) ? (i18n.locale, i18n.tr("convert.crf.high")) : Math.round(crfSlider.value) <= (crfSlider.from + (crfSlider.to - crfSlider.from) * 0.65) ? (i18n.locale, i18n.tr("convert.crf.balanced")) : (i18n.locale, i18n.tr("convert.crf.compact")))
                color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
            }
        }
        AppSlider { id: crfSlider; Layout.fillWidth: true; from: 14; to: 35; stepSize: 1; value: 23; onMoved: page.hasUnsavedChanges = true }
    }

    ColumnLayout {
        visible: encodingVideo && page.videoCap.supportsRateControl === true && (rateModeBox.currentIndex === 0 || page.videoCap.supportsCrf !== true)
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.videoBitrate")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.bitrate")) }
        }
        AppTextField {
            id: vBitrateField
            objectName: "videoBitrateField"
            Layout.fillWidth: true
            text: "4000"
            validator: IntValidator { bottom: 100; top: 200000 }
            onTextEdited: {
                page.bitrateUserEdited = true
                page.markParamsDirty()
            }
        }
    }

    Component.onCompleted: {
        page.rateModeBox = rateModeBox
        page.crfSlider = crfSlider
        page.vBitrateField = vBitrateField
    }
}
