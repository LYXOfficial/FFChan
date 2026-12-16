// FFmpeg argument assembly and size/bitrate estimation for the Convert page.
//
// Same shape as ConvertSubtitleLogic.js: (page, ...) plus `with (page)`.

function currentArgs(page) {
    with (page) {
            if (inputPath.length === 0) return []
            if (studioMode === 0) {
                if (outputPath.length === 0) return []
                const sz = resolvedTargetSize()
                const sub = subtitlePayloadOptions(false)
                return ffmpegRef.buildTranscodeArgs({
                    inputPath: inputPath,
                    outputPath: outputPath,
                    container: currentContainer(),
                    hasVideo: mediaInfo.hasVideo === true,
                    durationSec: Number(mediaInfo.duration || 0),
                    videoCodec: selectedVideoCodecId(),
                    audioCodec: selectedAudioCodecId(),
                    hwDecode: useHwDecode && ffmpegRef.hwAccelAvailable && mediaInfo.hasVideo === true,
                    hwEncode: false,
                    rateMode: rateModeBox.currentIndex === 0 ? "bitrate" : "crf",
                    crf: Math.round(crfSlider.value),
                    videoBitrateKbps: parseInt(vBitrateField.text) || 4000,
                    preset: (speedPresetBox.currentIndex >= 0 && speedPresetBox.currentIndex < presetOptions.length)
                            ? (presetOptions[speedPresetBox.currentIndex].id || "auto")
                            : "auto",
                    width: sz.w,
                    height: sz.h,
                    scaleAlgo: selectedScaleAlgoId(),
                    aspectMode: aspectMode,
                    padColor: padColor.toString(),
                    cropX: parseInt(vCropX.text) || 0,
                    cropY: parseInt(vCropY.text) || 0,
                    cropW: parseInt(vCropW.text) || 0,
                    cropH: parseInt(vCropH.text) || 0,
                    sourceWidth: Number(mediaInfo.displayWidth || mediaInfo.width || 0),
                    sourceHeight: Number(mediaInfo.displayHeight || mediaInfo.height || 0),
                    rotateDeg: vRotateDeg,
                    flipH: vFlipH,
                    flipV: vFlipV,
                    reverseVideo: reverseVideo,
                    reverseAudio: reverseAudio,
                    videoSpeed: videoSpeed,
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
                    fps: resolvedFps(),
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
                    startTime: startSec,
                    endTime: endSec,
                    loopCount: isGifInput ? gifLoopCount : 1,
                    faststart: faststartSwitch.checked,
                    stripMetadata: stripMetaSwitch.checked,
                    metadataMode: metaMode,
                    metadataFields: (metaMode === "edit") ? buildMetadataFieldsMap() : ({}),
                    metadataClearedKeys: clearedMetadataKeys(),
                    metadataRawEdits: (metaMode === "edit") ? buildMetadataRawEditsList() : [],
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
            } else if (studioMode === 1) {
                const ext = frameFormats[frameFmtBox.currentIndex] || "png"
                const fw = parseInt(frameWField.text) || 0
                const fh = parseInt(frameHField.text) || 0
                const algo = (scaleAlgoOptions[frameScaleBox.currentIndex] || { id: "lanczos" }).id
                if (batchFrameMode) {
                    if (batchOutputDir.length === 0) return []
                    return ffmpegRef.buildBatchFramesArgs(inputPath, batchOutputDir, framePrefixField.text || "frame", ext, parseFloat(batchFpsField.text) || 1.0, startSec, endSec, fw, fh, algo)
                } else {
                    if (outputPath.length === 0) return []
                    return ffmpegRef.buildExtractFrameArgs(inputPath, outputPath, frameTimestampSec, fw, fh, algo, Math.round(frameQualitySlider.value))
                }
            } else {
                if (outputPath.length === 0) return []
                const algo = (scaleAlgoOptions[gifScaleBox.currentIndex] || { id: "lanczos" }).id
                return ffmpegRef.buildGifArgs(inputPath, outputPath, startSec, endSec, Math.round(gifFpsSlider.value), parseInt(gifWidthField.text) || 480, algo)
            }

    }
}

function effectiveDuration(page) {
    with (page) {
            const total = Number(mediaInfo.duration || 0)
            const s = Math.max(0, startSec)
            const mult = isGifInput ? Math.max(1, gifLoopCount) : 1
            const loopedTotal = total * mult
            const e = (total > 0 && endSec > 0) ? Math.min(total, endSec) : endSec
            let baseDur = loopedTotal
            if (e > s && e > 0) {
                baseDur = e - s
            } else if (s > 0 && loopedTotal > s) {
                baseDur = loopedTotal - s
            }
            if (studioMode !== 0 || baseDur <= 0) return baseDur
            const vc = selectedVideoCodecId()
            const ac = selectedAudioCodecId()
            const hasVOut = !audioOnlyOutput && vc !== "none" && vc.length > 0 && (mediaInfo.hasVideo === true || syntheticVideoActive)
            const hasAOut = (mediaInfo.valid ? mediaInfo.hasAudio === true : true) && ac !== "none" && ac.length > 0
            const vSpd = (hasVOut && vc !== "copy") ? Math.max(0.1, Math.min(16.0, videoSpeed)) : 1.0
            const aSpd = (hasAOut && ac !== "copy") ? Math.max(0.1, Math.min(16.0, audioSpeed)) : 1.0
            const vDur = hasVOut ? (baseDur / vSpd) : 0
            const aDur = hasAOut ? (baseDur / aSpd) : 0
            if (syntheticVideoActive && hasVOut && hasAOut) return Math.min(vDur, aDur)
            if (hasVOut && hasAOut) return Math.max(vDur, aDur)
            if (hasVOut) return vDur
            if (hasAOut) return aDur
            return baseDur

    }
}

function formatFileSize(page, bytes) {
    with (page) {
            const b = Number(bytes || 0)
            if (b <= 0) return ""
            if (b < 1024) return b + " B"
            if (b < 1024 * 1024) return (b / 1024.0).toFixed(1) + " KB"
            if (b < 1024 * 1024 * 1024) return (b / (1024.0 * 1024.0)).toFixed(2) + " MB"
            return (b / (1024.0 * 1024.0 * 1024.0)).toFixed(2) + " GB"

    }
}

function formatBitrate(page, bps) {
    with (page) {
            const v = Number(bps || 0)
            if (v <= 0) return ""
            if (v >= 1000000) return (v / 1000000.0).toFixed(2) + " Mbps"
            return Math.round(v / 1000.0) + " kbps"

    }
}

function isExplicitHwCodec(page, codec) {
    with (page) {
            if (!codec) return false
            return codec.endsWith("_vaapi") || codec.endsWith("_nvenc") ||
                   codec.endsWith("_qsv") || codec.endsWith("_amf") ||
                   codec.endsWith("_mf") ||
                   codec.endsWith("_vulkan") || codec.endsWith("_videotoolbox")

    }
}

function effectiveVideoCodecName(page) {
    with (page) {
            return selectedVideoCodecId()

    }
}

function estimateAudioBitrateKbps(page) {
    with (page) {
            const ac = selectedAudioCodecId()
            if (ac === "none") return 0
            if (ac === "copy") return 128
            const sr = resolvedSampleRate() > 0 ? resolvedSampleRate() : Math.max(8000, Number(mediaInfo.sampleRate || 48000))
            const ch = (channelsBox.currentIndex >= 0 && channelsBox.currentIndex < channelOptions.length && channelOptions[channelsBox.currentIndex].val > 0)
                       ? channelOptions[channelsBox.currentIndex].val
                       : Math.max(1, Number(mediaInfo.channels || 2))
            if (ac.startsWith("pcm_s16")) return Math.round(sr * ch * 16 / 1000.0)
            if (ac.startsWith("pcm_s24")) return Math.round(sr * ch * 24 / 1000.0)
            if (ac.startsWith("pcm_s32") || ac.startsWith("pcm_f32")) return Math.round(sr * ch * 32 / 1000.0)
            if (ac === "flac" || ac === "alac" || ac === "wavpack" || ac === "tta" || ac === "truehd" || ac === "mlp") {
                return Math.round(sr * ch * 9.0 / 1000.0)
            }
            if (ac === "libmp3lame" && audioRateModeIdx === 1) {
                return Math.max(64, Math.round(245 - audioVbrVal * 20))
            }
            if (ac === "libvorbis" && audioRateModeIdx === 1) {
                return Math.max(48, Math.round(64 + audioVbrVal * 32))
            }
            return Math.max(0, resolvedAudioBitrate())

    }
}

function estimateForTargetSize(page, targetMb) {
    with (page) {
            const mb = Number(targetMb || 0)
            const dur = Math.max(0.1, effectiveDuration())
            if (mb <= 0 || dur <= 0.1 || inputPath.length === 0 || videoCap.supportsRateControl !== true) {
                return { valid: false, tooSmall: false, videoKbps: 0, suggestedCrf: 23, outW: 0, outH: 0 }
            }
            // Leave 4% container/muxing overhead
            const totalKbps = (mb * 8192.0 * 0.96) / dur
            const audioKbps = estimateAudioBitrateKbps()
            const videoKbps = Math.floor(totalKbps - audioKbps)
            const cMin = Number(videoCap.crfMin || 14)
            const cMax = Number(videoCap.crfMax || 35)
            if (videoKbps < 100) {
                return { valid: true, tooSmall: true, videoKbps: Math.max(0, videoKbps), suggestedCrf: cMax, outW: 0, outH: 0 }
            }
            const sz = resolvedTargetSize()
            const cropW = parseInt(vCropW.text) || 0
            const cropH = parseInt(vCropH.text) || 0
            let baseW = cropW > 0 ? cropW : Math.max(16, Number(mediaInfo.displayWidth || mediaInfo.width || 1280))
            let baseH = cropH > 0 ? cropH : Math.max(16, Number(mediaInfo.displayHeight || mediaInfo.height || 720))
            if (Math.abs(vRotateDeg % 180) === 90) {
                const tmp = baseW; baseW = baseH; baseH = tmp
            }
            let w = baseW
            let h = baseH
            if (sz.w > 0 && sz.h > 0) {
                w = sz.w; h = sz.h
            } else if (sz.w > 0) {
                w = sz.w; h = Math.max(16, Math.round(sz.w * baseH / baseW))
            } else if (sz.h > 0) {
                h = sz.h; w = Math.max(16, Math.round(sz.h * baseW / baseH))
            }
            const fps = resolvedFps() > 0 ? resolvedFps() : Math.max(1, Number(mediaInfo.fps || 30))

            // Sub-linear perceptual complexity scaling relative to 1080p@30fps:
            // pixel count scales ~0.75 power (spatial redundancy), fps scales ~0.55 power (temporal redundancy).
            const scaleFactor = Math.pow((w * h) / (1920.0 * 1080.0), 0.75) * Math.pow(fps / 30.0, 0.55)
            const normKbps = videoKbps / Math.max(0.05, scaleFactor)

            // Codec-specific 1080p30 reference bitrate and quality-scale slope
            const vc = effectiveVideoCodecName().toLowerCase()
            let refKbps = 3500.0
            let baseQ = 23
            let slope = 5.5
            if (vc === "libvvenc") {
                refKbps = 1600.0; baseQ = 26; slope = 5.5
            } else if (vc === "librav1e") {
                refKbps = 1900.0; baseQ = 90; slope = 20.0
            } else if (vc === "libsvtav1" || vc === "libaom-av1") {
                refKbps = 1800.0; baseQ = 30; slope = 6.5
            } else if (vc.startsWith("av1_")) {
                refKbps = 2200.0; baseQ = 28; slope = 6.0
            } else if (vc === "libvpx-vp9" || vc.startsWith("vp9_")) {
                refKbps = 2100.0; baseQ = 30; slope = 6.5
            } else if (vc === "libvpx") {
                refKbps = 3800.0; baseQ = 26; slope = 6.0
            } else if (vc === "libx265") {
                refKbps = 2400.0; baseQ = 24; slope = 5.5
            } else if (vc.startsWith("hevc_")) {
                refKbps = 2900.0; baseQ = 24; slope = 5.5
            } else if (vc.startsWith("h264_")) {
                refKbps = 4300.0; baseQ = 23; slope = 5.5
            } else if (vc === "apv_vulkan") {
                refKbps = 25000.0; baseQ = 24; slope = 5.5
            }
            const rawQ = Math.round(baseQ - slope * (Math.log(Math.max(50.0, normKbps) / refKbps) / Math.LN2))
            const qVal = Math.max(cMin, Math.min(cMax, rawQ))
            return { valid: true, tooSmall: false, videoKbps: videoKbps, suggestedCrf: qVal, outW: w, outH: h }

    }
}
