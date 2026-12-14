import QtQuick

// Localized file loading/validation logic for the Convert page.
QtObject {
    id: logic
    required property var page

    function preferredContainerForSource(path, info) {
        with (page) {
            const isAudioOnly = info && info.valid && !info.hasVideo && info.hasAudio
            const fallback = isAudioOnly ? "mp3" : "mp4"
            const ext = sysfetch.fileExtension(path).toLowerCase()
            const aliases = {
                "m2ts": "ts",
                "mts": "ts",
                "oga": "ogg",
                "aif": "aiff",
                "m4b": "m4a",
                "f4v": "flv",
                "mpg": "mpeg",
                "m4v": "mp4"
            }
            const candidates = [ext]
            if (aliases[ext]) candidates.push(aliases[ext])
            for (let i = 0; i < candidates.length; i++) {
                const c = candidates[i]
                if (!c || containerList.indexOf(c) < 0) continue
                const cAudioOnly = ffmpeg.isAudioOnlyContainer(c)
                if (isAudioOnly ? cAudioOnly : !cAudioOnly) {
                    return c
                }
            }
            return fallback
        }
    }

    function loadInputFile(path, preserveParams) {
        with (page) {
                if (!path || path.length === 0) return
                if (!ffmpeg.isMediaFile(path)) {
                    validationError = (i18n.locale, i18n.tr("convert.errNotMedia"))
                    return
                }
                loadingFile = true
                validationError = ""
                liveMixError = ""
                lastExportedPath = ""
                hasUnsavedChanges = false
                if (compatProxyPath.length > 0 || reversePreviewPath.length > 0) {
                    mediaPlayer.stop()
                    mediaPlayer.source = ""
                }
                showingReversePreview = false
                reversePreviewPath = ""
                compatProxyPath = ""
                posterImagePath = ""
                compatFallbackTried = false
                videoFrameReady = false
                mixPreviewEnabled = true
                showOriginalVideo = false
                ffmpeg.stopLiveMixAudio()
                ffmpeg.cancelCompatProxy()
                ffmpeg.cancelPreview()
                ffmpeg.cleanupTempFiles()
                inputPath = path
                userEditedOutputStem = false
                mediaInfo = ffmpeg.probeMedia(path)
                batchEntries = [{ path: path, info: mediaInfo }]
                batchActiveIndex = 0
                if (!preserveParams) {
                    startSec = 0; endSec = 0; frameTimestampSec = 0; gifLoopCount = 1
                    vRotateDeg = 0; vFlipH = false; vFlipV = false
                    reverseVideo = false; reverseAudio = false
                    videoSpeed = 1.0; audioSpeed = 1.0; audioSpeedMode = "stretch"
                    vBrightness = 0; vContrast = 0; vSaturation = 0
                    vFilterPreset = "none"; vBlurRadius = 0; vBlurAlgo = "gaussian"; vSharpen = 0
                    eqBands = [0, 0, 0, 0, 0]
                    volumeSlider.value = 0
                    reverbPreset = "none"; reverbWet = 35; reverbDelayMs = 60; reverbDecay = 0.40
                    compEnabled = false; compThresholdDb = -18; compRatio = 4.0; compAttackMs = 20; compReleaseMs = 250; compMakeupDb = 2.0
                    limiterEnabled = false; limiterCeilingDb = -1.0
                    loudnormEnabled = false; loudnormI = -14.0
                    vCropX.text = "0"; vCropY.text = "0"; vCropW.text = "0"; vCropH.text = "0"

                    // "Clear parameters on drop" resets the output format to follow the
                    // source container when supported (falling back to mp4 / mp3), plus
                    // encoder, rate control, frame rate, HLS and subtitle settings.
                    selectedContainer = preferredContainerForSource(path, mediaInfo)
                    resPresetBox.currentIndex = 0
                    fpsBox.currentIndex = 0
                    customFpsField.text = "29.97"
                    rateModeBox.currentIndex = 0
                    crfSlider.value = 23
                    bitrateUserEdited = false
                    vBitrateField.text = String(defaultVideoBitrateForInfo(mediaInfo))
                    pixFmtBox.currentIndex = pixFmtOptions.length > 0 ? 0 : -1
                    aBitrateBox.currentIndex = 3 // 192 kbps default (see the combo's currentIndex)
                    sampleRateBox.currentIndex = 0
                    channelsBox.currentIndex = 0
                    customABitrateField.text = "256"
                    customSampleRateField.text = "48000"
                    audioRateModeIdx = 0
                    hlsTimeField.value = 2
                    hlsListSizeField.value = 0
                    hlsSegmentTypeBox.currentIndex = 0
                    resetSubtitleTracks()
                    refreshEmbeddedSubtitleStreams()
                    if (embeddedSubtitleStreams.length > 0 && !ffmpeg.isAudioOnlyContainer(currentContainer())) {
                        for (let si = 0; si < embeddedSubtitleStreams.length; si++)
                            addEmbeddedSubtitleTrack(embeddedSubtitleStreams[si])
                    }
                    faststartSwitch.checked = true
                    stripMetaSwitch.checked = false
                    extraArgsField.text = ""
                    syncMetadataFromMediaInfo()
                    threadLimitVal = 0
                    threadLimitSpin.value = 0
                    cpuPriorityMode = "normal"

                    const dw = Number(mediaInfo.displayWidth || mediaInfo.width || 0)
                    const dh = Number(mediaInfo.displayHeight || mediaInfo.height || 0)
                    if (mediaInfo.hasVideo && dw > 0 && dh > 0) {
                        customWidthField.text = String(dw)
                        customHeightField.text = String(dh)
                    } else {
                        customWidthField.text = "1920"
                        customHeightField.text = "1080"
                    }
                }

                // Frames/GIF modes need a picture stream, so audio-only inputs cannot use them.
                if (mediaInfo.valid && !mediaInfo.hasVideo && studioMode !== 0) {
                    studioMode = 0
                }

                if (mediaInfo.valid && !mediaInfo.hasVideo && mediaInfo.hasAudio) {
                    if (!ffmpeg.isAudioOnlyContainer(currentContainer())) {
                        selectContainer(preferredContainerForSource(path, mediaInfo), false)
                    }
                }
                if (preserveParams) {
                    refreshEmbeddedSubtitleStreams()
                    if (metaMode === "preserve") syncMetadataFromMediaInfo()
                }
                // Audio-only inputs *and* audio-only output containers grey out the
                // Video FX tab, so never leave the inspector on a disabled panel.
                if (inspectorTab === 3 && !allowVideoFx) inspectorTab = 1
                syncCodecsForContainer(preserveParams === true)
                batchOutputDir = sysfetch.dirPath(path)
                updateOutputSuggestion()
                // Programmatic sync above must never leave the page flagged dirty.
                hasUnsavedChanges = false
                loadingFile = false

                // Exotic/niche containers & codecs: auto-generate universal seekable preview proxy + instant poster frame
                if (ffmpeg.needsCompatProxy(path, mediaInfo)) {
                    compatFallbackTried = true
                    mediaPlayer.stop()
                    mediaPlayer.source = ""
                    ffmpeg.prepareCompatProxy(path, mediaInfo)
                } else {
                    loadPlaybackSource(path, 0, false)
                }

                resetVideoView()
                Qt.callLater(resetVideoView)

        }
    }

    function loadInputFiles(paths, append) {
        with (page) {
                if (!paths || paths.length === 0) return
                let next = append ? batchEntries.slice() : []
                let seen = ({})
                for (let i = 0; i < next.length; i++) seen[next[i].path] = true
                for (let i = 0; i < paths.length; i++) {
                    const p = paths[i]
                    if (p && p.length > 0 && !seen[p] && ffmpeg.isMediaFile(p)) {
                        seen[p] = true
                        next.push({ path: p, info: ffmpeg.probeMedia(p) })
                    }
                }
                if (next.length === 0) {
                    validationError = (i18n.locale, i18n.tr("convert.errNotMedia"))
                    return
                }
                if (next.length === 1) {
                    loadInputFile(next[0].path)
                    return
                }
                const enteringBatch = batchEntries.length < 2
                batchEntries = next
                if (!append || batchActiveIndex >= next.length) batchActiveIndex = 0
                lastExportedPath = ""
                if (enteringBatch) {
                    startSec = 0; endSec = 0
                    if (studioMode === 1) studioMode = 0
                    if (inspectorTab === 4) inspectorTab = 0
                    if (!append && next.length > 0) {
                        selectedContainer = preferredContainerForSource(next[0].path, next[0].info)
                    }
                    if (!batchHasVideo) {
                        if (!ffmpeg.isAudioOnlyContainer(currentContainer())) {
                            selectContainer(preferredContainerForSource(next[0].path, next[0].info), false)
                        }
                        if (studioMode !== 0) studioMode = 0
                        if (inspectorTab === 3) inspectorTab = 1
                    }
                    syncCodecsForContainer(true)
                }
                previewBatchItem(batchActiveIndex)

        }
    }

    // Open one file, asking before it replaces unsaved parameters. Shared by the
    // browse dialog, drag-and-drop and the main window's "open with" routing.
    function requestLoadInputFile(path, preserveParams, skipConfirm) {
        with (page) {
                if (!path || path.length === 0) return
                if (inputPath.length > 0 && hasUnsavedChanges && confirmDialog
                        && !preserveParams && !skipConfirm) {
                    confirmDialog.ask(
                        (i18n.locale, i18n.tr("confirm.discardTitle")),
                        (i18n.locale, i18n.tr("confirm.discardMediaBody")),
                        (i18n.locale, i18n.tr("confirm.discardAction")),
                        function() { loadInputFile(path, preserveParams === true) }
                    )
                } else {
                    loadInputFile(path, preserveParams === true)
                }

        }
    }

    function requestClearLoadedFile() {
        with (page) {
                if (inputPath.length === 0) return
                if (confirmDialog) {
                    confirmDialog.ask(
                        (i18n.locale, i18n.tr("confirm.clearTitle")),
                        (i18n.locale, i18n.tr("confirm.clearBody")),
                        (i18n.locale, i18n.tr("confirm.clearAction")),
                        function() { clearLoadedFile() }
                    )
                } else {
                    clearLoadedFile()
                }

        }
    }

    function browseInput(append) {
        with (page) {
                const chosen = sysfetch.openFiles(
                    "Media Files (*.mp4 *.mkv *.mov *.avi *.webm *.flv *.f4v *.ts *.m2ts *.mts *.m4v *.3gp *.3g2 *.ogv *.wmv *.asf *.mpg *.mpeg *.vob *.mxf *.rmvb *.rm *.divx *.nut *.y4m *.wtv *.gif *.mp3 *.mp2 *.wav *.flac *.aac *.m4a *.m4b *.ogg *.oga *.opus *.ac3 *.eac3 *.aiff *.aif *.wma *.wv *.ape *.mka *.amr *.caf *.au *.dts *.mpc *.tak *.tta *.dsf *.dff *.m3u *.m3u8 *.spx *.m1v *.m2v);;All Files (*)",
                    (i18n.locale, i18n.tr("convert.selectInput"))
                )
                if (!chosen || chosen.length === 0) return
                if (append === true || chosen.length >= 2) {
                    loadInputFiles(chosen, append === true)
                } else {
                    requestLoadInputFile(chosen[0])
                }

        }
    }

}
