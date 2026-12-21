import QtQuick
import QtQuick.Controls
import QtMultimedia

// Non-visual playback pipeline: the single MediaPlayer, its audio output and the
// six debounce/fallback timers used by the page logic.
Item {
    id: playback
    required property var page
    // Assigned by the page from the video stage's VideoOutput.
    property Item videoOutputItem: null

    readonly property alias player: mediaPlayer
    readonly property alias firstFrameTimerItem: firstFrameTimer
    readonly property alias seekDebounceItem: seekDebounce
    readonly property alias liveMixDebounceItem: liveMixDebounce
    readonly property alias liveMixErrorTimerItem: liveMixErrorTimer
    readonly property alias subtitlePreviewTimerItem: subtitlePreviewTimer

    Component.onCompleted: {
        page.mediaPlayer = mediaPlayer
        page.firstFrameTimer = firstFrameTimer
        page.seekDebounce = seekDebounce
        page.liveMixDebounce = liveMixDebounce
        page.liveMixErrorTimer = liveMixErrorTimer
        page.subtitlePreviewTimer = subtitlePreviewTimer
    }

    Timer {
        id: firstFrameTimer
        interval: 2200
        repeat: false
        onTriggered: {
            if (page.pendingFirstFrame) {
                // Pause BEFORE clearing pendingFirstFrame so AudioOutput stays
                // muted until playback stops and never leaks an opening blip.
                page.mediaPlayer.pause()
                page.pendingFirstFrame = false
                // If Qt MediaPlayer produced no video frame for a valid video, transparently build FFmpeg compat proxy!
                if (page.mediaInfo.hasVideo && !page.videoFrameReady &&
                    !page.compatFallbackTried && !page.showingReversePreview &&
                    page.inputPath.length > 0) {
                    page.compatFallbackTried = true
                    page.mediaPlayer.stop()
                    ffmpeg.prepareCompatProxy(page.inputPath, page.mediaInfo)
                }
            }
        }
    }

    // Smooth seek debouncer so dragging timeline never spams FFmpeg decode seeks
    Timer {
        id: seekDebounce
        interval: 45
        repeat: false
        onTriggered: {
            if (page.pendingSeekMs >= 0) {
                const target = page.pendingSeekMs
                page.pendingSeekMs = -1
                page.mediaPlayer.position = target
                if (page.studioMode === 1 && !page.batchFrameMode) {
                    page.frameTimestampSec = Number((target / 1000.0).toFixed(2))
                }
                if (page.mediaPlayer.playbackState === MediaPlayer.PlayingState && page.audioMixActive) {
                    page.syncLiveMixAudio(target)
                }
            }
        }
    }

    // Real-time live audio mixing update (150ms debounce, zero video interruption!)
    Timer {
        id: liveMixDebounce
        interval: 150
        repeat: false
        onTriggered: page.syncLiveMixAudio()
    }

    // Auto-dismiss the live-mix toast.
    Timer {
        id: liveMixErrorTimer
        interval: 5000
        repeat: false
        onTriggered: page.liveMixError = ""
    }

    // Subtitle cue reload debounce: track/style edits restart this instead of
    // hit-testing ffmpeg on every keystroke.
    Timer {
        id: subtitlePreviewTimer
        interval: 200
        repeat: false
        onTriggered: page.refreshSubtitlePreviewState()
    }

    MediaPlayer {
        id: mediaPlayer
        videoOutput: playback.videoOutputItem
        playbackRate: (page.studioMode !== 0 || page.showingReversePreview || page.showOriginalVideo || page.pendingFirstFrame)
                      ? 1.0
                      : ((page.allowVideoFx && page.selectedVideoCodecId() !== "none")
                         ? page.videoSpeed
                         : (page.mediaInfo.hasAudio ? page.audioSpeed : 1.0))
        audioOutput: AudioOutput {
            // Live Master Volume preview when playing dry source; keep muted
            // and zero-volume whenever not actively playing or decoding the
            // initial poster frame so opening media never emits a WASAPI blip.
            readonly property bool silent: page.previewMuted || page.pendingFirstFrame
                                           || page.audioMixActive
                                           || mediaPlayer.playbackState !== MediaPlayer.PlayingState
            volume: silent ? 0.0 : Math.max(0, Math.min(1.0, (page.previewVolSlider ? page.previewVolSlider.value : 0.8) * (page.bypassVisualFx ? 1.0 : (page.masterVolumeMuted ? 0.0 : Math.pow(10, page.masterVolumeDb / 20.0)))))
            muted: silent
        }
        onPlaybackStateChanged: {
            if (playbackState === MediaPlayer.PlayingState && !page.pendingFirstFrame) {
                page.syncLiveMixAudio()
            } else {
                ffmpeg.stopLiveMixAudio()
            }
        }
        onMediaStatusChanged: {
            if (page.pendingFirstFrame &&
                (mediaStatus === MediaPlayer.BufferedMedia || mediaStatus === MediaPlayer.LoadedMedia) &&
                page.videoSurface && page.videoSurface.sourceRect.width > 0) {
                page.videoFrameReady = true
                page.firstFrameTimer.stop()
                mediaPlayer.pause()
                page.pendingFirstFrame = false
            }
            if (mediaStatus === MediaPlayer.InvalidMedia &&
                !page.compatFallbackTried && !page.showingReversePreview &&
                page.inputPath.length > 0) {
                page.compatFallbackTried = true
                page.pendingFirstFrame = false
                page.firstFrameTimer.stop()
                ffmpeg.prepareCompatProxy(page.inputPath, page.mediaInfo)
            }
        }
        onErrorOccurred: (err, errStr) => {
            if (!page.compatFallbackTried && !page.showingReversePreview &&
                page.inputPath.length > 0 && page.mediaInfo.valid) {
                page.compatFallbackTried = true
                page.pendingFirstFrame = false
                page.firstFrameTimer.stop()
                ffmpeg.prepareCompatProxy(page.inputPath, page.mediaInfo)
            }
        }
        onPositionChanged: (position) => {
            if (page.pendingFirstFrame && position > 0 &&
                (page.videoSurface && (page.videoSurface.sourceRect.width > 0 || !page.mediaInfo.hasVideo))) {
                page.videoFrameReady = page.videoSurface && page.videoSurface.sourceRect.width > 0
                page.firstFrameTimer.stop()
                mediaPlayer.pause()
                page.pendingFirstFrame = false
                // Restore the saved playhead (hardware-decode toggle, reverse
                // preview exit) instead of snapping every reload to 0:00.
                const resumeMs = page.pendingResumeMs
                page.pendingResumeMs = 0
                if (resumeMs > 0 && Math.abs(position - resumeMs) > 150) {
                    mediaPlayer.position = resumeMs
                    return
                }
                if (resumeMs <= 0 && position > 200) mediaPlayer.position = 0
                return
            }
            if (!(page.seekSlider ? page.seekSlider.pressed : false) && page.playerDurMs > 0) {
                page.seekSlider.value = Math.max(0.0, Math.min(1.0, position / page.playerDurMs))
            }
        }
    }
}
