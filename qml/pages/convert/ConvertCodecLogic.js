// Encoder/container/preview state logic for the Convert page.
//
// Same shape as ConvertSubtitleLogic.js: (page, ...) plus `with (page)`.

function setEqBand(page, idx, val) {
    with (page) {
            let arr = eqBands.slice()
            arr[idx] = Math.round(val * 2) / 2
            eqBands = arr
            hasUnsavedChanges = true

    }
}

function markParamsDirty(page) {
    with (page) {
            if (loadingFile || syncingCodecs || inputPath.length === 0) return
            hasUnsavedChanges = true

    }
}

function parseTimeInput(page, raw) {
    with (page) {
            const value = parseFloat(String(raw === undefined || raw === null ? "" : raw).replace(",", "."))
            return isNaN(value) ? 0 : value

    }
}

function trimTotalSec(page) {
    with (page) {
            return Math.max(0, Number(mediaInfo.duration || 0))

    }
}

function applyTrimStart(page, raw) {
    with (page) {
            const total = trimTotalSec()
            let value = parseTimeInput(raw)
            value = Math.max(0, total > 0 ? Math.min(total, value) : value)
            if (endSec > 0 && value >= endSec) {
                value = Math.max(0, Math.round((endSec - 0.05) * 100) / 100)
            }
            startSec = Math.round(value * 100) / 100
            markParamsDirty()

    }
}

function applyTrimEnd(page, raw) {
    with (page) {
            const total = trimTotalSec()
            const text = String(raw === undefined || raw === null ? "" : raw).trim()
            let value = text.length === 0 ? 0 : parseTimeInput(text)
            if (value > 0) {
                value = Math.max(0, total > 0 ? Math.min(total, value) : value)
                if (value <= startSec) {
                    value = Math.min(total > 0 ? total : startSec + 0.05,
                                     Math.round((startSec + 0.05) * 100) / 100)
                }
            }
            endSec = Math.round(value * 100) / 100
            markParamsDirty()

    }
}

function hasActiveMixingFx(page) {
    with (page) {
            if (reverbPreset !== "none" || compEnabled || limiterEnabled || loudnormEnabled) return true
            for (let i = 0; i < eqBands.length; i++) {
                if (Math.abs(eqBands[i]) > 0.05) return true
            }
            return false

    }
}

function currentMixOpts(page) {
    with (page) {
            return {
                inputPath: inputPath,
                audioSpeed: audioSpeed,
                audioSpeedMode: audioSpeedMode,
                sourceSampleRate: Number(mediaInfo.sampleRate || 0),
                volumeDb: masterVolumeDb,
                eqBands: eqBands,
                reverbPreset: reverbPreset,
                reverbWet: reverbWet,
                reverbDelayMs: reverbDelayMs,
                reverbDecay: reverbDecay,
                compEnabled: compEnabled,
                compThresholdDb: compThresholdDb,
                compRatio: compRatio,
                compAttackMs: compAttackMs,
                compReleaseMs: compReleaseMs,
                compMakeupDb: compMakeupDb,
                limiterEnabled: limiterEnabled,
                limiterCeilingDb: limiterCeilingDb,
                loudnormEnabled: loudnormEnabled,
                loudnormI: loudnormI
            }

    }
}

function effectiveMixOutVolume(page) {
    with (page) {
            return previewMuted ? 0.0 : Math.max(0.0, Math.min(1.0, previewVolSlider ? previewVolSlider.value : 0.8))

    }
}

function syncLiveMixAudio(page, overridePosMs) {
    with (page) {
            if (mediaPlayer && mediaPlayer.playbackState === MediaPlayer.PlayingState && !pendingFirstFrame && audioMixActive) {
                const posMs = (overridePosMs !== undefined && overridePosMs >= 0) ? overridePosMs : mediaPlayer.position
                ffmpegRef.startLiveMixAudio(currentMixOpts(), Math.max(0, posMs / 1000.0), effectiveMixOutVolume())
            } else {
                ffmpegRef.stopLiveMixAudio()
            }

    }
}

function seekToMs(page, ms, immediate) {
    with (page) {
            if (playerDurMs <= 0 || inputPath.length === 0) return
            const clamped = Math.max(0, Math.min(Math.round(playerDurMs), Math.round(ms)))
            if (immediate) {
                seekDebounce.stop()
                pendingSeekMs = -1
                mediaPlayer.position = clamped
                if (studioMode === 1 && !batchFrameMode) {
                    frameTimestampSec = Number((clamped / 1000.0).toFixed(2))
                }
                if (mediaPlayer.playbackState === MediaPlayer.PlayingState && audioMixActive) {
                    syncLiveMixAudio(clamped)
                }
            } else {
                pendingSeekMs = clamped
                if (!seekDebounce.running) seekDebounce.start()
            }

    }
}

function loadPlaybackSource(page, path, resumePosMs, autoPlay) {
    with (page) {
            ffmpegRef.stopLiveMixAudio()
            firstFrameTimer.stop()
            mediaPlayer.stop()
            videoFrameReady = false
            pendingFirstFrame = (!autoPlay && mediaInfo.hasVideo === true)
            pendingResumeMs = Math.max(0, Math.round(resumePosMs || 0))
            mediaPlayer.source = path.length > 0 ? sysfetchRef.localPathToUrl(path) : ""
            if (path.length === 0) return
            if (resumePosMs > 0) {
                mediaPlayer.position = resumePosMs
            }
            if (autoPlay || pendingFirstFrame) {
                mediaPlayer.play()
                if (pendingFirstFrame) firstFrameTimer.restart()
            }

    }
}

function renderReversePreview(page) {
    with (page) {
            if (inputPath.length === 0) return
            const posSec = showingReversePreview ? (savedPosBeforeReverse / 1000.0) : Math.max(0, mediaPlayer.position / 1000.0)
            const total = Number(mediaInfo.duration || 0)
            const pStart = (total > 2 && posSec > total - 1.5) ? 0 : posSec
            ffmpegRef.renderPreviewClip({
                inputPath: inputPath,
                audioOnlyPreview: !mediaInfo.hasVideo,
                hasVideo: mediaInfo.hasVideo === true,
                hasAudio: mediaInfo.hasAudio === true,
                previewStartSec: pStart,
                previewDurationSec: 8.0,
                cropX: parseInt(vCropX.text) || 0,
                cropY: parseInt(vCropY.text) || 0,
                cropW: parseInt(vCropW.text) || 0,
                cropH: parseInt(vCropH.text) || 0,
                rotateDeg: vRotateDeg,
                flipH: vFlipH,
                flipV: vFlipV,
                reverseVideo: reverseVideo,
                reverseAudio: reverseAudio,
                videoSpeed: allowVideoFx ? videoSpeed : 1.0,
                audioSpeed: audioSpeed,
                audioSpeedMode: audioSpeedMode,
                sourceSampleRate: Number(mediaInfo.sampleRate || 0),
                brightness: vBrightness,
                contrast: vContrast,
                saturation: vSaturation,
                filterPreset: vFilterPreset,
                blurRadius: vBlurRadius,
                blurAlgo: vBlurAlgo,
                sharpen: vSharpen,
                volumeDb: masterVolumeDb,
                eqBands: eqBands,
                reverbPreset: reverbPreset,
                reverbWet: reverbWet,
                reverbDelayMs: reverbDelayMs,
                reverbDecay: reverbDecay,
                compEnabled: compEnabled,
                compThresholdDb: compThresholdDb,
                compRatio: compRatio,
                compAttackMs: compAttackMs,
                compReleaseMs: compReleaseMs,
                compMakeupDb: compMakeupDb,
                limiterEnabled: limiterEnabled,
                limiterCeilingDb: limiterCeilingDb,
                loudnormEnabled: loudnormEnabled,
                loudnormI: loudnormI
            })

    }
}

function exitReversePreview(page) {
    with (page) {
            if (!showingReversePreview) return
            showingReversePreview = false
            const target = compatProxyPath.length > 0 ? compatProxyPath : inputPath
            if (target.length > 0) {
                loadPlaybackSource(target, savedPosBeforeReverse, false)
            }

    }
}

function computeVideoFitScale(page, vw, vh) {
    with (page) {
            const sw = previewSizeInfo.w
            const sh = previewSizeInfo.h
            if (sw <= 0 || sh <= 0 || vw <= 20 || vh <= 20) return 1.0
            const swapped = !bypassVisualFx && (Math.abs(vRotateDeg) % 180) === 90
            const dw = swapped ? sh : sw
            const dh = swapped ? sw : sh
            return Math.min(vw / dw, vh / dh)

    }
}

function resetVideoView(page) {
    with (page) {
            videoAutoFit = true; videoPanX = 0; videoPanY = 0
            videoZoom = computeVideoFitScale(videoViewport.width, videoViewport.height)

    }
}

function setVideoZoom(page, zoom) {
    with (page) {
            videoAutoFit = false
            videoZoom = Math.max(0.08, Math.min(8.0, zoom))

    }
}

function isAspectMismatch(page) {
    with (page) {
            const sz = resolvedTargetSize()
            const sw = sourceDispW
            const sh = sourceDispH
            if (sz.w <= 0 || sz.h <= 0 || sw <= 0 || sh <= 0) return false
            return Math.abs((sz.w / sz.h) - (sw / sh)) > 0.015

    }
}

function togglePlayback(page) {
    with (page) {
            if (inputPath.length === 0 || ffmpegRef.compatProxyBusy || !mediaPlayer) return
            pendingFirstFrame = false
            firstFrameTimer.stop()
            if (mediaPlayer.playbackState === MediaPlayer.PlayingState) {
                mediaPlayer.pause()
                ffmpegRef.stopLiveMixAudio()
            } else {
                if (mediaPlayer.mediaStatus === MediaPlayer.EndOfMedia) {
                    mediaPlayer.position = 0
                }
                mediaPlayer.play()
            }

    }
}

function currentContainer(page) {
    with (page) {
     return selectedContainer || "mp4" 
    }
}

function selectContainer(page, cont, syncNow) {
    with (page) {
            if (!cont || containerList.indexOf(cont) < 0) return
            if (selectedContainer !== cont) {
                selectedContainer = cont
                markParamsDirty()
                // Audio-only containers grey out the Video FX tab: never strand the
                // inspector on a panel that just became unavailable.
                if (ffmpegRef.isAudioOnlyContainer(cont) && inspectorTab === 3) inspectorTab = 1
                if (syncNow !== false) syncCodecsForContainer(false)
            } else if (syncNow === true) {
                syncCodecsForContainer(false)
            }

    }
}

function selectedVideoCodecId(page) {
    with (page) {
     const o = videoCodecOptions[videoCodecBox ? videoCodecBox.currentIndex : -1]; return o ? o.id : "none" 
    }
}

function selectedAudioCodecId(page) {
    with (page) {
     const o = audioCodecOptions[audioCodecBox ? audioCodecBox.currentIndex : -1]; return o ? o.id : "none" 
    }
}

function selectedScaleAlgoId(page) {
    with (page) {
     const o = scaleAlgoOptions[scaleAlgoBox ? scaleAlgoBox.currentIndex : -1]; return o ? o.id : "lanczos" 
    }
}

function resolvedFps(page) {
    with (page) {
            const opt = fpsOptions[fpsBox ? fpsBox.currentIndex : -1]
            if (!opt || opt.val === 0) return 0
            if (opt.val < 0) return parseFloat(customFpsField ? customFpsField.text : "") || 0
            return opt.val

    }
}

function presetIndexForSize(page, w, h) {
    with (page) {
            for (let i = 0; i < resPresets.length; i++) {
                if (resPresets[i].w === w && resPresets[i].h === h) return i
            }
            for (let i = 0; i < resPresets.length; i++) {
                if (resPresets[i].w > 0 && resPresets[i].h > 0 && resPresets[i].w === h && resPresets[i].h === w) return i
            }
            return -1

    }
}

function fpsIndexForValue(page, v) {
    with (page) {
            for (let i = 0; i < fpsOptions.length; i++) {
                if (Math.abs(Number(fpsOptions[i].val) - v) < 0.01) return i
            }
            return -1

    }
}

function applySyntheticVideoDefaults(page) {
    with (page) {
            // A pure audio source has no intrinsic picture size or frame rate, so
            // "keep original" resolves to nothing. Seed 720p60 as soon as video
            // encoding is enabled, then leave whatever the user picks alone.
            const vc = selectedVideoCodecId()
            syntheticVideoActive = mediaInfo.valid && !mediaInfo.hasVideo && !audioOnlyOutput &&
                                   vc !== "none" && vc !== "copy" && vc.length > 0
            if (!syntheticVideoActive) return
            if (resPresetBox.currentIndex <= 0) {
                const ri = presetIndexForSize(1280, 720)
                if (ri > 0) resPresetBox.currentIndex = ri
            }
            if (fpsBox.currentIndex <= 0) {
                const fi = fpsIndexForValue(60)
                if (fi > 0) fpsBox.currentIndex = fi
            }

    }
}

function defaultVideoBitrateForInfo(page, info) {
    with (page) {
            if (!info) return 4000
            const vbr = Number(info.videoBitRate || 0)
            const total = Number(info.bitRate || 0)
            const abr = Number(info.audioBitRate || 0)
            let estimate = vbr
            if (!(estimate > 0) && total > 0)
                estimate = Math.max(200000, total - (abr > 0 ? abr : (info.hasAudio === true ? 128000 : 0)))
            if (!(estimate > 0))
                return 4000
            // Snap to a 50 kbps grid and keep it inside a sane encoder range.
            return Math.max(200, Math.min(100000, Math.round(estimate / 1000.0 / 50.0) * 50))

    }
}

function effectiveBatchVideoBitrate(page, index) {
    with (page) {
            if (bitrateUserEdited)
                return parseInt(vBitrateField.text) || 4000
            const entry = (index >= 0 && index < batchEntries.length) ? batchEntries[index] : null
            return defaultVideoBitrateForInfo(entry ? entry.info : mediaInfo)

    }
}

function resolvedAudioBitrate(page) {
    with (page) {
            const opt = audioBitrateOptions[aBitrateBox.currentIndex]
            if (!opt) return 192
            if (opt.val < 0) return parseInt(customABitrateField.text) || 192
            return opt.val

    }
}

function resolvedSampleRate(page) {
    with (page) {
            const opt = sampleRateOptions[sampleRateBox.currentIndex]
            if (!opt || opt.val === 0) return 0
            if (opt.val < 0) return parseInt(customSampleRateField.text) || 0
            return opt.val

    }
}

function findCodecIndex(page, options, id) {
    with (page) {
            for (let i = 0; i < options.length; i++) if (options[i].id === id) return i
            return -1

    }
}

function defaultVideoCodecIndex(page, vList) {
    with (page) {
            if (!vList || vList.length === 0) return 0
            if (ffmpegRef.hwAccelAvailable) {
                const prefHw = ffmpegRef.resolveHwEncoder("libx264", ffmpegRef.activeHwApi())
                if (prefHw && prefHw !== "libx264") {
                    const idx = findCodecIndex(vList, prefHw)
                    if (idx >= 0) return idx
                }
                for (let i = 0; i < vList.length; i++) {
                    const id = vList[i].id || ""
                    if (id.startsWith("h264_") && isExplicitHwCodec(id)) return i
                }
                for (let j = 0; j < vList.length; j++) {
                    if (isExplicitHwCodec(vList[j].id || "")) return j
                }
            }
            return 0

    }
}

function applyCodecConstraints(page) {
    with (page) {
            const constraints = codecConstraints
            if (!constraints)
                return
            const maxWidth = Number(constraints.maxWidth || 0)
            const maxHeight = Number(constraints.maxHeight || 0)
            const maxFps = Number(constraints.maxFps || 0)
            const size = resolvedTargetSize()
            if (resPresetBox.currentIndex > 0 &&
                    ((maxWidth > 0 && size.w > maxWidth) || (maxHeight > 0 && size.h > maxHeight))) {
                resPresetBox.currentIndex = 0
                customWidthField.text = String(Number(mediaInfo.displayWidth || mediaInfo.width || 1920))
                customHeightField.text = String(Number(mediaInfo.displayHeight || mediaInfo.height || 1080))
            }
            if (maxFps > 0 && resolvedFps() > maxFps + 0.05)
                fpsBox.currentIndex = 0
            if (Number(constraints.audioRate || 0) > 0)
                sampleRateBox.currentIndex = 0
            if (Number(constraints.audioChannels || 0) > 0)
                channelsBox.currentIndex = 0

    }
}

function syncAudioCodecCapabilities(page) {
    with (page) {
            const ac = selectedAudioCodecId()
            const cap = ffmpegRef.audioCodecCapabilities(ac)
            audioCap = cap
            if (!cap.supportsVbrQuality) audioRateModeIdx = 0
            if (cap.supportsVbrQuality) audioVbrVal = Number(cap.vbrDefault || 2)
            if (cap.supportsCompressionLevel) audioCompLevel = Number(cap.compressionDefault || 5)

    }
}

function scheduleMixUpdate(page) {
    with (page) {
            if (inputPath.length === 0 || !mediaInfo.hasAudio) return
            if (mediaPlayer && mediaPlayer.playbackState === MediaPlayer.PlayingState && !pendingFirstFrame) {
                liveMixDebounce.restart()
            }

    }
}

function syncCodecsForContainer(page, preserveIfValid) {
    with (page) {
            syncingCodecs = true
            const cont = currentContainer()
            const prevV = preserveIfValid ? selectedVideoCodecId() : ""
            const prevA = preserveIfValid ? selectedAudioCodecId() : ""

            const rawVList = ffmpegRef.compatibleVideoCodecs(cont)
            const rawAList = ffmpegRef.compatibleAudioCodecs(cont)
            const srcVCodec = (mediaInfo.hasVideo && mediaInfo.videoCodec) ? String(mediaInfo.videoCodec).toUpperCase() : ""
            const srcACodec = (mediaInfo.hasAudio && mediaInfo.audioCodec) ? String(mediaInfo.audioCodec).toUpperCase() : ""
            let vList = []
            for (let vi = 0; vi < rawVList.length; vi++) {
                const item = rawVList[vi]
                // An audio-only source has no picture to stream-copy, and synthetic
                // black frames always have to be encoded.
                if (item.id === "copy" && mediaInfo.valid && !mediaInfo.hasVideo) continue
                // The target container cannot mux the source codec: never offer
                // "stream copy" instead of letting the muxer fail at encode time
                // (e.g. H.264 source -> WebM).
                if (item.id === "copy" && mediaInfo.valid && mediaInfo.hasVideo
                        && !ffmpegRef.canStreamCopy(cont, mediaInfo.videoCodec || "", true)) continue
                const vLabel = localizedCodecLabel(item)
                if (item.id === "copy" && srcVCodec.length > 0) {
                    vList.push({ id: item.id, label: vLabel + " (" + srcVCodec + ")",
                                 uncommon: item.uncommon === true,
                                 uncommonReason: item.uncommonReason })
                } else {
                    vList.push({ id: item.id, label: vLabel, uncommon: item.uncommon === true,
                                 uncommonReason: item.uncommonReason })
                }
            }
            let aList = []
            for (let ai = 0; ai < rawAList.length; ai++) {
                const item = rawAList[ai]
                // Same rule for audio: no "copy" when the container cannot hold it.
                if (item.id === "copy" && mediaInfo.valid && mediaInfo.hasAudio
                        && !ffmpegRef.canStreamCopy(cont, mediaInfo.audioCodec || "", false)) continue
                const aLabel = localizedCodecLabel(item)
                if (item.id === "copy" && srcACodec.length > 0) {
                    aList.push({ id: item.id, label: aLabel + " (" + srcACodec + ")",
                                 uncommon: item.uncommon === true,
                                 uncommonReason: item.uncommonReason })
                } else {
                    aList.push({ id: item.id, label: aLabel, uncommon: item.uncommon === true,
                                 uncommonReason: item.uncommonReason })
                }
            }
            videoCodecOptions = vList
            audioCodecOptions = aList

            let vIdx = defaultVideoCodecIndex(vList)
            if (ffmpegRef.isAudioOnlyContainer(cont) || (mediaInfo.valid && !mediaInfo.hasVideo)) {
                const noneIdx = findCodecIndex(vList, "none")
                vIdx = noneIdx >= 0 ? noneIdx : 0
            } else if (prevV.length > 0 && prevV !== "none") {
                let idx = findCodecIndex(vList, prevV)
                if (prevV === "copy" && mediaInfo.valid && !ffmpegRef.canStreamCopy(cont, mediaInfo.videoCodec || "", true)) idx = -1
                vIdx = idx >= 0 ? idx : defaultVideoCodecIndex(vList)
            }
            videoCodecBox.currentIndex = Math.max(0, Math.min(vIdx, vList.length - 1))

            let aIdx = 0
            if (mediaInfo.valid && !mediaInfo.hasAudio) {
                const noneIdx = findCodecIndex(aList, "none")
                aIdx = noneIdx >= 0 ? noneIdx : 0
            } else if (prevA.length > 0 && prevA !== "none") {
                let idx = findCodecIndex(aList, prevA)
                if (prevA === "copy" && mediaInfo.valid && !ffmpegRef.canStreamCopy(cont, mediaInfo.audioCodec || "", false)) idx = 0
                aIdx = idx >= 0 ? idx : 0
            }
            audioCodecBox.currentIndex = Math.max(0, Math.min(aIdx, aList.length - 1))

            // Keep syncingCodecs raised through the dependent sync calls so their
            // programmatic index/value writes never look like user parameter edits.
            syncPresetsForCodec()
            syncAudioCodecCapabilities()
            updateOutputSuggestion()
            syncingCodecs = false

    }
}

function resolvedTargetSize(page) {
    with (page) {
            const preset = resPresets[resPresetBox ? resPresetBox.currentIndex : -1]
            if (!preset || preset.w === 0) return { w: 0, h: 0 }
            if (preset.w > 0) return { w: preset.w, h: preset.h }
            return { w: parseInt(customWidthField ? customWidthField.text : "") || 0, h: parseInt(customHeightField ? customHeightField.text : "") || 0 }

    }
}
