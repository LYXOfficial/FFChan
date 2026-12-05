import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import "../../components"

// Transport / trim timeline / live-mix A/B bar under the preview.
Card {
    required property var page
    readonly property alias seekBar: seekSlider
    readonly property alias volumeBar: previewVolSlider

    Layout.fillWidth: true
    visible: page.inputPath.length > 0
    contentPadding: 12; contentSpacing: 10

    RowLayout {
        Layout.fillWidth: true; spacing: 10
        PillButton {
            primary: true; horizontalPadding: 12; verticalPadding: 6
            enabled: !ffmpeg.compatProxyBusy
            iconName: page.mediaPlayer && page.mediaPlayer.playbackState === MediaPlayer.PlayingState ? "pause" : "play"
            onClicked: page.togglePlayback()
        }
        Label {
            text: ffmpeg.formatTime((seekSlider.pressed ? (seekSlider.value * page.playerDurMs) : (page.mediaPlayer ? page.mediaPlayer.position : 0)) / 1000.0)
            color: theme.textColor; font.family: "monospace"; font.pixelSize: 12
        }
        AppSlider {
            id: seekSlider; Layout.fillWidth: true; from: 0; to: 1
            enabled: !ffmpeg.compatProxyBusy && page.playerDurMs > 0
            onMoved: page.seekToMs(value * page.playerDurMs, false)
            onPressedChanged: {
                if (!pressed && page.playerDurMs > 0) {
                    page.seekToMs(value * page.playerDurMs, true)
                }
            }
        }
        Label { text: ffmpeg.formatTime(page.playerDurMs / 1000.0); color: theme.mutedTextColor; font.family: "monospace"; font.pixelSize: 12 }
        PillButton { horizontalPadding: 9; verticalPadding: 6; iconName: page.previewMuted ? "volume-mute" : "volume-up"; onClicked: page.previewMuted = !page.previewMuted }
        AppSlider {
            id: previewVolSlider; Layout.preferredWidth: 68; from: 0; to: 1; value: 0.8
            onValueChanged: ffmpeg.setLiveMixVolume(page.effectiveMixOutVolume())
        }
    }

    // Clean Single-Range Visual Timeline (supports click AND smooth drag scrubbing!)
    Rectangle {
        id: visualTimeline
        visible: !page.showingReversePreview
        Layout.fillWidth: true
        Layout.preferredHeight: 20
        radius: 6
        color: theme.subtleColor
        border.width: 1; border.color: theme.borderColor
        clip: true

        readonly property double totalDur: Math.max(0.1, page.playerDurMs / 1000.0)

        Rectangle {
            visible: page.startSec > 0 || page.endSec > 0
            x: (page.startSec / visualTimeline.totalDur) * parent.width
            width: Math.max(4, (((page.endSec > page.startSec ? page.endSec : visualTimeline.totalDur) - page.startSec) / visualTimeline.totalDur) * parent.width)
            height: parent.height
            color: theme.accentSoftColor
            border.width: 1; border.color: theme.accentTextColor
        }

        Rectangle {
            width: 2; height: parent.height
            color: theme.accentTextColor
            x: Math.max(0, Math.min(parent.width - 2, (((page.mediaPlayer ? page.mediaPlayer.position : 0) / 1000.0) / visualTimeline.totalDur) * parent.width))
        }

        MouseArea {
            anchors.fill: parent
            enabled: !ffmpeg.compatProxyBusy && page.playerDurMs > 0
            cursorShape: Qt.PointingHandCursor
            function scrubAt(mx, immediate) {
                const ratio = Math.max(0.0, Math.min(1.0, mx / Math.max(1, width)))
                seekSlider.value = ratio
                page.seekToMs(ratio * page.playerDurMs, immediate)
            }
            onPressed: (m) => scrubAt(m.x, true)
            onPositionChanged: (m) => { if (pressed) scrubAt(m.x, false) }
            onReleased: (m) => scrubAt(m.x, true)
        }
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 6
        PillButton { visible: !page.showingReversePreview; horizontalPadding: 9; verticalPadding: 5; iconName: "step-backward"; text: (i18n.locale, i18n.tr("convert.setStart")); onClicked: { page.startSec = Number((page.mediaPlayer.position / 1000.0).toFixed(2)); page.hasUnsavedChanges = true } }
        PillButton { visible: !page.showingReversePreview; horizontalPadding: 9; verticalPadding: 5; iconName: "step-forward"; text: (i18n.locale, i18n.tr("convert.setEnd")); onClicked: { page.endSec = Number((page.mediaPlayer.position / 1000.0).toFixed(2)); page.hasUnsavedChanges = true } }
        PillButton {
            visible: !page.showingReversePreview && (page.startSec > 0 || page.endSec > 0)
            horizontalPadding: 9; verticalPadding: 5; iconName: "undo"; text: (i18n.locale, i18n.tr("convert.clearTrim"))
            onClicked: { page.startSec = 0; page.endSec = 0 }
        }
        Item { Layout.fillWidth: true }
        // Preview Clip button (shown when non-streamable Reverse or mismatched A/V speeds are active)
        PillButton {
            readonly property bool hasReverse: page.reverseVideo || page.reverseAudio
            readonly property bool hasSpeedMismatch: page.allowVideoFx && page.selectedVideoCodecId() !== "none"
                                                     && (page.mediaInfo.hasAudio === true) && page.selectedAudioCodecId() !== "none"
                                                     && Math.abs(page.videoSpeed - page.audioSpeed) > 0.001
            visible: page.studioMode === 0 && (hasReverse || hasSpeedMismatch || page.showingReversePreview)
            active: page.showingReversePreview
            enabled: !ffmpeg.previewBusy
            horizontalPadding: 10; verticalPadding: 5
            iconName: page.showingReversePreview ? "undo" : "history"
            text: ffmpeg.previewBusy
                  ? (i18n.locale, i18n.tr("convert.previewRendering"))
                  : (page.showingReversePreview
                     ? (i18n.locale, i18n.tr("convert.backToSource"))
                     : (hasReverse ? (i18n.locale, i18n.tr("convert.previewReverse")) : (i18n.locale, i18n.tr("convert.previewSpeedSync"))))
            onClicked: {
                if (page.showingReversePreview) page.exitReversePreview()
                else page.renderReversePreview()
            }
        }
        PillButton {
            visible: page.mediaInfo.hasVideo && !page.showingReversePreview && !page.batchMode
            active: page.studioMode === 1
            horizontalPadding: 9; verticalPadding: 5; iconName: "camera"; text: (i18n.locale, i18n.tr("convert.captureFrame"))
            onClicked: { page.frameTimestampSec = Number((page.mediaPlayer.position / 1000.0).toFixed(2)); page.batchFrameMode = false; page.studioMode = 1; page.updateOutputSuggestion() }
        }
    }
}
