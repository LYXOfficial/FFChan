import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Single-segment trim, independent reverse/speed and advanced parameters.
ColumnLayout {
    id: trimSection
    required property var page
    visible: page.inspectorTab === 4
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; spacing: 12

    RowLayout {
        Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.startTime")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.trimStart")) }
            }
            AppTextField { Layout.fillWidth: true; text: page.startSec > 0 ? String(page.startSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
            onEditingFinished: page.applyTrimStart(text) }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.endTime")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.trimEnd")) }
            }
            AppTextField { Layout.fillWidth: true; text: page.endSec > 0 ? String(page.endSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
            onEditingFinished: page.applyTrimEnd(text) }
        }
    }

    Label {
        visible: page.inputPath.length > 0 && page.effectiveDuration() > 0.05
                 && (page.startSec > 0 || page.endSec > 0
                     || Math.abs(page.videoSpeed - 1.0) > 0.001
                     || Math.abs(page.audioSpeed - 1.0) > 0.001)
        Layout.fillWidth: true
        color: theme.accentTextColor
        font.pixelSize: 11
        font.weight: Font.Medium
        text: {
            const total = Number(page.mediaInfo.duration || 0)
            const s = Math.max(0, page.startSec)
            const mult = page.isGifInput ? Math.max(1, page.gifLoopCount) : 1
            const loopedTotal = total * mult
            const e = (total > 0 && page.endSec > 0) ? Math.min(total, page.endSec) : page.endSec
            let baseDur = loopedTotal
            if (e > s && e > 0) baseDur = e - s
            else if (s > 0 && loopedTotal > s) baseDur = loopedTotal - s
            const vc = page.selectedVideoCodecId()
            const ac = page.selectedAudioCodecId()
            const hasVOut = !page.audioOnlyOutput && vc !== "none" && vc.length > 0
                            && (page.mediaInfo.hasVideo === true || page.syntheticVideoActive)
            const hasAOut = (page.mediaInfo.valid ? page.mediaInfo.hasAudio === true : true)
                            && ac !== "none" && ac.length > 0
            const vDur = hasVOut ? (baseDur / (vc === "copy" ? 1.0 : page.videoSpeed)) : 0
            const aDur = hasAOut ? (baseDur / (ac === "copy" ? 1.0 : page.audioSpeed)) : 0
            if (hasVOut && hasAOut && Math.abs(vDur - aDur) > 0.05) {
                return (i18n.locale, i18n.tr("convert.expectedOutDurationSplit"))
                    .replace("%1", ffmpeg.formatTime(vDur))
                    .replace("%2", ffmpeg.formatTime(aDur))
            }
            return (i18n.locale, i18n.tr("convert.expectedOutDuration"))
                .replace("%1", ffmpeg.formatTime(page.effectiveDuration()))
        }
    }

    // Independent Video & Audio Reverse toggles
    RowLayout {
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.reverseVideo")); color: theme.textColor; font.pixelSize: 13 }
        AppSwitch { checked: page.reverseVideo; onToggled: { page.reverseVideo = checked; page.hasUnsavedChanges = true } }
    }
    RowLayout {
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.reverseAudio")); color: theme.textColor; font.pixelSize: 13 }
        AppSwitch { checked: page.reverseAudio; onToggled: { page.reverseAudio = checked; page.hasUnsavedChanges = true } }
    }
    ConvertSpeedCard { page: trimSection.page }
    RowLayout {
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.stripMeta")); color: theme.textColor; font.pixelSize: 13 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.stripMeta")) }
        AppSwitch { id: stripMetaSwitch; checked: false; onToggled: page.markParamsDirty() }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.extraArgs")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.extraArgs")) }
        }
        AppTextField { id: extraArgsField; Layout.fillWidth: true; placeholderText: "-tune animation"; onTextEdited: page.markParamsDirty() }
    }

    Component.onCompleted: {
        page.stripMetaSwitch = stripMetaSwitch
        page.extraArgsField = extraArgsField
    }
}
