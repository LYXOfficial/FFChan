import QtQuick
import QtQuick.Controls
import QtMultimedia

// Non-visual page glue: the Space shortcut, property-change handlers, service
// connections and the deferred startup sync that used to live on the page root.
Item {
    id: glue
    required property var page

    Shortcut {
        sequences: ["Space"]
        enabled: page.isActivePage && page.inputPath.length > 0 &&
                 !(page.Window.activeFocusItem &&
                   (page.Window.activeFocusItem.hasOwnProperty("cursorPosition") ||
                    page.Window.activeFocusItem.isActionButton === true))
        onActivated: page.togglePlayback()
    }

    Connections {
        target: i18n
        function onLocaleChanged() { page.refreshLocalizedOptions() }
    }

    Connections {
        target: page.mediaPlayer
        function onPositionChanged() { page.updateSubtitlePreviewText() }
    }

    Connections {
        target: taskQueue
        function onTaskCompleted(id, success, outPath, msg) {
            if (success && outPath.length > 0 && (outPath === page.outputPath || outPath === page.batchOutputDir)) {
                page.lastExportedPath = outPath
                page.hasUnsavedChanges = false
            }
        }
    }

    Connections {
        target: ffmpeg
        function onPreviewReady(filePath, success, error) {
            if (success && filePath.length > 0) {
                page.savedPosBeforeReverse = Math.max(0, page.mediaPlayer.position)
                page.reversePreviewPath = filePath
                page.showingReversePreview = true
                page.validationError = ""
                ffmpeg.stopLiveMixAudio()
                page.mediaPlayer.stop()
                page.pendingFirstFrame = false
                page.mediaPlayer.source = sysfetch.localPathToUrl(filePath)
                page.mediaPlayer.play()
            } else if (!success && error.length > 0) {
                page.validationError = error
            }
        }
        function onCompatProxyPosterReady(imagePath) {
            if (page.inputPath.length > 0 && imagePath.length > 0) {
                page.posterImagePath = imagePath
                if (page.videoAutoFit) {
                    Qt.callLater(page.resetVideoView)
                }
            }
        }
        function onLiveMixError(message) {
            page.liveMixError = message.length > 0
                                ? message
                                : (i18n.locale, i18n.tr("convert.liveMixFailed"))
            page.liveMixErrorTimer.restart()
        }
        function onHwEncodersChanged() {
            page.syncCodecsForContainer(page.hasUnsavedChanges)
        }
        function onCompatProxyReady(proxyPath, success, error) {
            if (page.inputPath.length === 0) return
            if (success && proxyPath.length > 0) {
                page.compatProxyPath = proxyPath
                page.validationError = ""
                page.loadPlaybackSource(proxyPath, 0, false)
            } else if (!success) {
                page.validationError = error.length > 0 ? error : (i18n.locale, i18n.tr("convert.compatProxyFailed"))
            }
        }
    }

    // The page root's former `onXxxChanged` handlers: the old media player must
    // pause and the live mix must stop whenever the workbench loses focus.
    Connections {
        target: page
        function onIsActivePageChanged() {
            if (!page.isActivePage) {
                page.pendingFirstFrame = false
                page.firstFrameTimer.stop()
                ffmpeg.stopLiveMixAudio()
                if (page.mediaPlayer.playbackState === MediaPlayer.PlayingState) {
                    page.mediaPlayer.pause()
                }
            }
        }
        function onVRotateDegChanged() {
            if (page.videoAutoFit) {
                page.videoZoom = page.computeVideoFitScale(page.videoViewport.width, page.videoViewport.height)
            }
        }
        function onShowOriginalVideoChanged() {
            if (page.videoAutoFit) {
                page.videoZoom = page.computeVideoFitScale(page.videoViewport.width, page.videoViewport.height)
            }
        }
        function onSourceDispWChanged() {
            if (page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(page.videoViewport.width, page.videoViewport.height)
        }
        function onSourceDispHChanged() {
            if (page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(page.videoViewport.width, page.videoViewport.height)
        }
        function onInputPathChanged() { page.scheduleSubtitlePreviewRefresh() }
        function onSelectedContainerChanged() { page.refreshSubtitlePlanState() }
        function onAudioMixActiveChanged() { page.syncLiveMixAudio() }
        function onVideoSpeedChanged() {
            if (page.audioMixActive && page.mediaPlayer && page.mediaPlayer.playbackState === MediaPlayer.PlayingState && !page.pendingFirstFrame) {
                page.scheduleMixUpdate()
            }
        }
        function onAudioSpeedChanged() { page.scheduleMixUpdate() }
        function onAudioSpeedModeChanged() { page.scheduleMixUpdate() }
        function onPreviewMutedChanged() { ffmpeg.setLiveMixVolume(page.effectiveMixOutVolume()) }
        function onEqBandsChanged() { page.scheduleMixUpdate() }
        function onReverbPresetChanged() { page.scheduleMixUpdate() }
        function onReverbWetChanged() { if (page.reverbPreset !== "none") page.scheduleMixUpdate() }
        function onReverbDelayMsChanged() { if (page.reverbPreset === "custom") page.scheduleMixUpdate() }
        function onReverbDecayChanged() { if (page.reverbPreset === "custom") page.scheduleMixUpdate() }
        function onCompEnabledChanged() { page.scheduleMixUpdate() }
        function onCompThresholdDbChanged() { if (page.compEnabled) page.scheduleMixUpdate() }
        function onCompRatioChanged() { if (page.compEnabled) page.scheduleMixUpdate() }
        function onCompAttackMsChanged() { if (page.compEnabled) page.scheduleMixUpdate() }
        function onCompReleaseMsChanged() { if (page.compEnabled) page.scheduleMixUpdate() }
        function onCompMakeupDbChanged() { if (page.compEnabled) page.scheduleMixUpdate() }
        function onLimiterEnabledChanged() { page.scheduleMixUpdate() }
        function onLimiterCeilingDbChanged() { if (page.limiterEnabled) page.scheduleMixUpdate() }
        function onLoudnormEnabledChanged() { page.scheduleMixUpdate() }
        function onLoudnormIChanged() { if (page.loudnormEnabled) page.scheduleMixUpdate() }
    }

    Component.onCompleted: {
        // Deferred until every extracted section has registered its widgets.
        Qt.callLater(function() { page.syncCodecsForContainer(false) })
    }
}
