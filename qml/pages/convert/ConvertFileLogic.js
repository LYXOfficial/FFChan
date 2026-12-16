// File load/clear/batch-enqueue logic for the Convert page.
//
// Same shape as ConvertSubtitleLogic.js: (page, ...) plus `with (page)`.

function clearLoadedFile(page) {
    with (page) {
            ffmpegRef.stopLiveMixAudio()
            ffmpegRef.cancelCompatProxy()
            ffmpegRef.cancelPreview()
            firstFrameTimer.stop()
            seekDebounce.stop()
            liveMixDebounce.stop()
            mediaPlayer.stop()
            mediaPlayer.source = ""
            ffmpegRef.cleanupTempFiles()
            pendingFirstFrame = false
            videoFrameReady = false
            showOriginalVideo = false
            showingReversePreview = false
            reversePreviewPath = ""
            compatProxyPath = ""
            posterImagePath = ""
            compatFallbackTried = false
            inputPath = ""; outputPath = ""; userEditedOutputStem = false; lastExportedPath = ""; validationError = ""
            liveMixError = ""
            batchEntries = []; batchActiveIndex = 0
            hasUnsavedChanges = false
            mediaInfo = ({ valid: false, hasVideo: false, hasAudio: false, duration: 0 })
            syncMetadataFromMediaInfo()
            resetSubtitleTracks()

    }
}

function resolveBatchItemSize(page, info, targetW, targetH) {
    with (page) {
            if (targetW <= 0 && targetH <= 0) return { w: 0, h: 0 }
            if (!batchResFitNoUpscale) return { w: targetW, h: targetH }
            const sw = Number((info && (info.displayWidth || info.width)) || 0)
            const sh = Number((info && (info.displayHeight || info.height)) || 0)
            if (sw <= 0 || sh <= 0) return { w: targetW, h: targetH }
            const maxEdge = Math.max(targetW, targetH)
            const srcLong = Math.max(sw, sh)
            if (srcLong <= maxEdge) return { w: 0, h: 0 }
            const ratio = maxEdge / srcLong
            const outW = Math.max(2, Math.floor(Math.round(sw * ratio) / 2) * 2)
            const outH = Math.max(2, Math.floor(Math.round(sh * ratio) / 2) * 2)
            return { w: outW, h: outH }

    }
}

function resolveBatchItemFps(page, info, targetFps) {
    with (page) {
            if (targetFps <= 0) return 0
            const srcFps = Number((info && info.fps) || 0)
            if (batchFpsCapOnly && srcFps > 0 && srcFps <= targetFps + 0.05) return 0
            return targetFps

    }
}

function previewBatchItem(page, idx) {
    with (page) {
            if (idx < 0 || idx >= batchEntries.length) return
            const entry = batchEntries[idx]
            if (!entry || !entry.path) return
            validationError = ""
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
            ffmpegRef.stopLiveMixAudio()
            ffmpegRef.cancelCompatProxy()
            ffmpegRef.cancelPreview()
            ffmpegRef.cleanupTempFiles()

            batchActiveIndex = idx
            if (!bitrateUserEdited)
                vBitrateField.text = String(defaultVideoBitrateForInfo(entry.info))
            inputPath = entry.path
            mediaInfo = entry.info
            if (metaMode === "preserve") syncMetadataFromMediaInfo()
            refreshEmbeddedSubtitleStreams()
            startSec = 0; endSec = 0; frameTimestampSec = 0
            updateOutputSuggestion()

            if (ffmpegRef.needsCompatProxy(entry.path, entry.info)) {
                compatFallbackTried = true
                mediaPlayer.stop()
                mediaPlayer.source = ""
                ffmpegRef.prepareCompatProxy(entry.path, entry.info)
            } else {
                loadPlaybackSource(entry.path, 0, false)
            }
            resetVideoView()
            page.deferResetVideoView()

    }
}

function removeBatchItem(page, idx) {
    with (page) {
            if (idx < 0 || idx >= batchEntries.length) return
            let next = batchEntries.slice()
            next.splice(idx, 1)
            if (next.length === 0) {
                clearLoadedFile()
                return
            }
            if (next.length === 1) {
                // Removing one entry from a batch keeps the shared parameters: only
                // the preview source changes, nothing the user tuned is reset.
                const wasDirty = hasUnsavedChanges
                loadInputFile(next[0].path, true)
                hasUnsavedChanges = wasDirty
                return
            }
            batchEntries = next
            if (batchActiveIndex >= next.length) batchActiveIndex = next.length - 1
            if (!batchHasVideo && studioMode !== 0) studioMode = 0
            previewBatchItem(batchActiveIndex)

    }
}

function computeBatchOutputPath(page, srcPath, index) {
    with (page) {
            const ext = (studioMode === 2) ? "gif" : currentContainer()
            const dir = batchMediaOutputDir.length > 0 ? batchMediaOutputDir : sysfetchRef.dirPath(srcPath)
            // Shared multi-file numbering rule: stem transform first (single-file
            // naming), then the configured <stem>_{n} sequence.
            const stem = sysfetchRef.formatIndexedStem(sysfetchRef.formatOutputStem(sysfetchRef.baseName(srcPath)), index)
            return sysfetchRef.joinPath(dir, ext.length > 0 ? (stem + "." + ext) : stem)

    }
}

function pickFallbackCodec(page, codecList) {
    with (page) {
            for (let i = 0; i < codecList.length; i++) {
                const id = codecList[i] ? codecList[i].id : ""
                if (id && id !== "copy" && id !== "none") return id
            }
            return "none"

    }
}

function buildBatchArgsForEntry(page, entry, dstPath) {
    with (page) {
            const srcPath = entry.path
            const info = entry.info || {}
            const hasV = info.hasVideo === true
            const hasA = info.hasAudio === true
            if (studioMode === 2) {
                const algo = (scaleAlgoOptions[gifScaleBox.currentIndex] || { id: "lanczos" }).id
                return ffmpegRef.buildGifArgs(srcPath, dstPath, 0, 0, Math.round(gifFpsSlider.value), parseInt(gifWidthField.text) || 480, algo)
            }
            const cont = currentContainer()
            let vc = selectedVideoCodecId()
            let ac = selectedAudioCodecId()
            if (!hasV) {
                vc = "none"
            } else if (vc === "copy" && !ffmpegRef.canStreamCopy(cont, String(info.videoCodec || ""), true)) {
                vc = pickFallbackCodec(videoCodecOptions)
            }
            if (!hasA) {
                ac = "none"
            } else if (ac === "copy" && !ffmpegRef.canStreamCopy(cont, String(info.audioCodec || ""), false)) {
                ac = pickFallbackCodec(audioCodecOptions)
            }
            const rawSz = resolvedTargetSize()
            const sz = resolveBatchItemSize(info, rawSz.w, rawSz.h)
            const fpsVal = resolveBatchItemFps(info, resolvedFps())
            const sub = subtitlePayloadOptions(true)
            return ffmpegRef.buildTranscodeArgs({
                inputPath: srcPath,
                outputPath: dstPath,
                container: cont,
                hasVideo: hasV,
                durationSec: Number(info.duration || 0),
                videoCodec: vc,
                audioCodec: ac,
                hwDecode: useHwDecode && ffmpegRef.hwAccelAvailable && hasV,
                hwEncode: false,
                rateMode: rateModeBox.currentIndex === 0 ? "bitrate" : "crf",
                crf: Math.round(crfSlider.value),
                videoBitrateKbps: bitrateUserEdited ? (parseInt(vBitrateField.text) || 4000)
                                                    : defaultVideoBitrateForInfo(info),
                preset: (speedPresetBox.currentIndex >= 0 && speedPresetBox.currentIndex < presetOptions.length)
                        ? (presetOptions[speedPresetBox.currentIndex].id || "auto")
                        : "auto",
                width: sz.w,
                height: sz.h,
                scaleAlgo: selectedScaleAlgoId(),
                aspectMode: batchResFitNoUpscale ? "stretch" : aspectMode,
                padColor: padColor.toString(),
                cropX: 0,
                cropY: 0,
                cropW: 0,
                cropH: 0,
                sourceWidth: Number(info.displayWidth || info.width || 0),
                sourceHeight: Number(info.displayHeight || info.height || 0),
                rotateDeg: vRotateDeg,
                flipH: vFlipH,
                flipV: vFlipV,
                reverseVideo: reverseVideo,
                reverseAudio: reverseAudio,
                videoSpeed: videoSpeed,
                audioSpeed: audioSpeed,
                audioSpeedMode: audioSpeedMode,
                sourceSampleRate: Number(info.sampleRate || 0),
                brightness: vBrightness,
                contrast: vContrast,
                saturation: vSaturation,
                filterPreset: vFilterPreset,
                blurRadius: vBlurRadius,
                blurAlgo: vBlurAlgo,
                sharpen: vSharpen,
                fps: fpsVal,
                pixFmt: (pixFmtBox.currentIndex >= 0 && pixFmtBox.currentIndex < pixFmtOptions.length)
                        ? (pixFmtOptions[pixFmtBox.currentIndex].id || "auto") : "auto",
                threads: threadLimitVal,
                rowMt: encRowMt,
                tileCols: encTileCols,
                tileRows: encTileRows,
                rav1eTiles: encRav1eTiles,
                ffv1Slices: encFfv1Slices,
                audioBitrateKbps: resolvedAudioBitrate(),
                audioRateMode: (audioCap.supportsVbrQuality && audioRateModeIdx === 1) ? "vbr" : "cbr",
                audioVbrQuality: audioVbrVal,
                audioCompressionLevel: audioCap.supportsCompressionLevel ? audioCompLevel : -1,
                opusVbrMode: opusVbrMode,
                opusApplication: opusApplication,
                aacProfile: aacProfile,
                sampleRate: resolvedSampleRate(),
                channels: channelOptions[channelsBox.currentIndex].val,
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
                loudnormI: loudnormI,
                startTime: 0,
                endTime: 0,
                loopCount: sysfetchRef.fileExtension(srcPath) === "gif" ? gifLoopCount : 1,
                faststart: faststartSwitch.checked,
                stripMetadata: stripMetaSwitch.checked,
                metadataMode: metaMode,
                metadataFields: (metaMode === "edit") ? buildMetadataFieldsMap() : ({}),
                metadataClearedKeys: clearedMetadataKeys(),
                metadataRawEdits: (metaMode === "edit") ? buildMetadataRawEditsList() : [],
                // M-09: batch entries used to silently ignore the subtitle/HLS panels.
                // Embedded tracks are per-entry, so batch passes external files only.
                subtitleTracks: sub.tracks,
                subtitlePath: sub.path,
                subtitleMode: sub.mode,
                subtitleFont: sub.font,
                subtitleFontSize: sub.fontSize,
                subtitleLanguage: sub.language,
                hlsTime: hlsTimeField.value,
                hlsListSize: hlsListSizeField.value,
                hlsSegmentType: hlsSegmentTypeBox.currentIndex === 1 ? "fmp4" : "mpegts",
                hdrMode: hdrMode,
                extraArgs: extraArgsField.text
            })

    }
}

function reserveUniqueOutputPath(page, candidate, reserved) {
    with (page) {
            const key = candidate.toLowerCase()
            if (!reserved[key]) {
                reserved[key] = true
                return candidate
            }
            const dir = sysfetchRef.dirPath(candidate)
            const base = sysfetchRef.baseName(candidate)
            const ext = sysfetchRef.fileExtension(candidate)
            for (let n = 2; n < 10000; n++) {
                const alt = sysfetchRef.joinPath(dir, base + "_" + n + (ext.length > 0 ? ("." + ext) : ""))
                const altKey = alt.toLowerCase()
                if (!reserved[altKey]) {
                    reserved[altKey] = true
                    return alt
                }
            }
            return candidate

    }
}

function enqueueBatchTasks(page) {
    with (page) {
            const items = batchMeta.items
            const suffixLbl = studioMode === 2 ? " → GIF" : (" → " + currentContainer().toUpperCase())
            let reserved = ({})
            for (let k = 0; k < batchEntries.length; k++) {
                if (batchEntries[k] && batchEntries[k].path) {
                    reserved[batchEntries[k].path.toLowerCase()] = true
                }
            }
            for (let i = 0; i < batchEntries.length; i++) {
                if (items[i] && items[i].skipped) continue
                const entry = batchEntries[i]
                const dst = reserveUniqueOutputPath(computeBatchOutputPath(entry.path, i + 1), reserved)
                const args = buildBatchArgsForEntry(entry, dst)
                if (args.length === 0) continue
                let dur = Number((entry.info && entry.info.duration) || 0)
                if (studioMode === 0 && dur > 0) {
                    const hasV = entry.info && entry.info.hasVideo === true
                    const hasA = entry.info && entry.info.hasAudio === true
                    const cont = currentContainer()
                    const vc = selectedVideoCodecId()
                    const ac = selectedAudioCodecId()
                    const hasVOut = !ffmpegRef.isAudioOnlyContainer(cont) && hasV && vc !== "none"
                    const hasAOut = hasA && ac !== "none"
                    const vSpd = (hasVOut && vc !== "copy") ? Math.max(0.1, Math.min(16.0, videoSpeed)) : 1.0
                    const aSpd = (hasAOut && ac !== "copy") ? Math.max(0.1, Math.min(16.0, audioSpeed)) : 1.0
                    if (hasVOut && hasAOut) dur = Math.max(dur / vSpd, dur / aSpd)
                    else if (hasVOut) dur = dur / vSpd
                    else if (hasAOut) dur = dur / aSpd
                }
                taskQueueRef.enqueueFFmpegTask(sysfetchRef.fileName(entry.path) + suffixLbl, entry.path, dst, args, dur, cpuPriorityMode)
            }

    }
}

function applyPreset(page, presetId) {
    with (page) {
            studioMode = 0
            if (presetId === "mp4_h264") {
                selectContainer("mp4", true)
                selectVideoCodecById("libx264")
                selectAudioCodecById("aac")
                crfSlider.value = 23
            } else if (presetId === "mkv_h265") {
                selectContainer("mkv", true)
                selectVideoCodecById("libx265")
                selectAudioCodecById("aac")
                crfSlider.value = 26
            } else if (presetId === "remux") {
                selectContainer("mkv", true)
                selectVideoCodecById("copy")
                selectAudioCodecById("copy")
            } else if (presetId === "audio_mp3") {
                selectContainer("mp3", true)
            } else if (presetId === "extract_frame" && allowVideoTools) {
                studioMode = 1
            } else if (presetId === "gif_to_video") {
                selectContainer("mp4", true)
                selectVideoCodecById("libx264")
                const noAudioIdx = findCodecIndex(audioCodecOptions, "none")
                if (noAudioIdx >= 0) audioCodecBox.currentIndex = noAudioIdx
                crfSlider.value = 20
            }
            markParamsDirty()
            updateOutputSuggestion()

    }
}

function currentOutputExt(page) {
    with (page) {
            if (studioMode === 1) return frameFormats[frameFmtBox.currentIndex] || "png"
            if (studioMode === 2) return "gif"
            return currentContainer()

    }
}

function stripPathExt(page, fullPath) {
    with (page) {
            if (!fullPath || fullPath.length === 0) return ""
            const ext = sysfetchRef.fileExtension(fullPath)
            if (ext.length > 0 && fullPath.toLowerCase().endsWith("." + ext.toLowerCase())) {
                return fullPath.slice(0, fullPath.length - ext.length - 1)
            }
            return fullPath

    }
}

function applyOutputStem(page, stemText) {
    with (page) {
            const ext = currentOutputExt()
            let cleaned = stemText || ""
            if (ext.length > 0 && cleaned.toLowerCase().endsWith("." + ext.toLowerCase())) {
                cleaned = cleaned.slice(0, cleaned.length - ext.length - 1)
            }
            userEditedOutputStem = cleaned.length > 0
            outputPath = cleaned.length > 0 ? (cleaned + "." + ext) : ""

    }
}

function updateOutputSuggestion(page) {
    with (page) {
            if (inputPath.length === 0) return
            const ext = currentOutputExt()
            if (userEditedOutputStem && outputPath.length > 0) {
                outputPath = stripPathExt(outputPath) + "." + ext
            } else {
                outputPath = sysfetchRef.suggestOutputPath(inputPath, ext)
            }

    }
}
