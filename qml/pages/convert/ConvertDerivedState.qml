import QtQuick

// Derived page state (batch summary / preview size / codec constraints / combination error).
QtObject {
    id: logic
    required property var page

    readonly property bool batchHasVideo: compute_batchHasVideo()
    function compute_batchHasVideo() {
        with (page) {
                    for (let i = 0; i < batchEntries.length; i++) {
                        if (batchEntries[i] && batchEntries[i].info && batchEntries[i].info.hasVideo === true) return true
                    }
                    return false
        }
    }

    readonly property var previewSizeInfo: compute_previewSizeInfo()
    function compute_previewSizeInfo() {
        with (page) {
                    const sw = sourceDispW
                    const sh = sourceDispH
                    const synthPreview = syntheticVideoActive && !bypassVisualFx && studioMode === 0
                    if (!resPresetBox || !customWidthField || !customHeightField)
                        return { w: sw, h: sh, resized: false }
                    if (bypassVisualFx || studioMode !== 0 || (!synthPreview && (sw <= 0 || sh <= 0))) {
                        return { w: sw, h: sh, resized: false }
                    }
                    if (synthPreview) {
                        const preset = resPresets[resPresetBox.currentIndex]
                        let tw = (preset && preset.w > 0) ? preset.w : (preset && preset.w < 0 ? (parseInt(customWidthField.text) || 0) : 0)
                        let th = (preset && preset.h > 0) ? preset.h : (preset && preset.h < 0 ? (parseInt(customHeightField.text) || 0) : 0)
                        if (tw < 2 || th < 2) { tw = 1280; th = 720 }
                        tw -= tw % 2
                        th -= th % 2
                        return { w: Math.max(2, tw), h: Math.max(2, th), resized: false }
                    }
                    if (resPresetBox.currentIndex <= 0) {
                        return { w: sw, h: sh, resized: false }
                    }
                    const preset = resPresets[resPresetBox.currentIndex]
                    if (!preset || preset.w === 0) return { w: sw, h: sh, resized: false }
                    let tw = preset.w > 0 ? preset.w : (parseInt(customWidthField.text) || 0)
                    let th = preset.h > 0 ? preset.h : (parseInt(customHeightField.text) || 0)
                    if (tw <= 0 && th <= 0) return { w: sw, h: sh, resized: false }
                    if (batchMode && batchResFitNoUpscale) {
                        const fitted = resolveBatchItemSize(mediaInfo, tw, th)
                        if (fitted.w <= 0 || fitted.h <= 0) return { w: sw, h: sh, resized: false }
                        return { w: fitted.w, h: fitted.h, resized: true }
                    }
                    if (tw > 0 && th <= 0) th = Math.max(16, Math.round(tw * sh / sw))
                    else if (th > 0 && tw <= 0) tw = Math.max(16, Math.round(th * sw / sh))
                    return { w: tw, h: th, resized: true }
        }
    }

    readonly property var batchMeta: compute_batchMeta()
    function compute_batchMeta() {
        with (page) {
                    const cont = currentContainer()
                    const isAudioCont = ffmpeg.isAudioOnlyContainer(cont)
                    const vCodecs = ffmpeg.compatibleVideoCodecs(cont)
                    let containerAllowsNoVideo = isAudioCont
                    if (!containerAllowsNoVideo) {
                        for (let k = 0; k < vCodecs.length; k++) {
                            if (vCodecs[k] && vCodecs[k].id === "none") {
                                containerAllowsNoVideo = true
                                break
                            }
                        }
                    }
                    let items = []
                    let skipped = 0
                    for (let i = 0; i < batchEntries.length; i++) {
                        const e = batchEntries[i]
                        const info = e.info || {}
                        const hasV = info.hasVideo === true
                        const hasA = info.hasAudio === true
                        let skip = false
                        let tag = ""
                        let reason = ""
                        if (studioMode === 2) {
                            if (!hasV) {
                                skip = true
                                tag = (i18n.locale, i18n.tr("batch.tagSkip"))
                                reason = (i18n.locale, i18n.tr("batch.skipAudioOnly"))
                            }
                        } else if (studioMode === 0) {
                            if (isAudioCont) {
                                if (!hasA) {
                                    skip = true
                                    tag = (i18n.locale, i18n.tr("batch.tagSkip"))
                                    reason = (i18n.locale, i18n.tr("batch.skipNoAudio"))
                                }
                            } else if (!hasV) {
                                if (containerAllowsNoVideo && hasA) {
                                    tag = (i18n.locale, i18n.tr("batch.tagAudio"))
                                } else {
                                    skip = true
                                    tag = (i18n.locale, i18n.tr("batch.tagSkip"))
                                    reason = (i18n.locale, i18n.tr("batch.skipAudioOnly"))
                                }
                            }
                        }
                        if (skip) skipped++
                        items.push({
                            path: e.path,
                            name: sysfetch.fileName(e.path),
                            tag: tag,
                            skipped: skip,
                            skipReason: reason
                        })
                    }
                    return { items: items, skipped: skipped, eligible: items.length - skipped }
        }
    }

    readonly property var codecConstraints: compute_codecConstraints()
    function compute_codecConstraints() {
        with (page) {
                    if (typeof ffmpeg === "undefined" || typeof ffmpeg.codecSpecConstraints !== "function")
                        return ({})
                    const cont = currentContainer()
                    const options = videoCodecOptions
                    const idx = videoCodecBox ? videoCodecBox.currentIndex : -1
                    const codec = (idx >= 0 && idx < options.length) ? String(options[idx].id || "") : ""
                    const constraints = ffmpeg.codecSpecConstraints(cont, codec)
                    return (constraints && typeof constraints === "object") ? constraints : ({})
        }
    }

    readonly property string codecConstraintHint: compute_codecConstraintHint()
    function compute_codecConstraintHint() {
        with (page) {
                    const localized = retroSpecHint()
                    if (localized.length > 0)
                        return localized
                    const constraints = codecConstraints
                    const hint = (constraints && constraints.hint !== undefined) ? String(constraints.hint) : ""
                    return hint
        }
    }

    readonly property bool codecResolutionLocked: compute_codecResolutionLocked()
    function compute_codecResolutionLocked() {
        with (page) {
                    const c = codecConstraints
                    return !!c && (Number(c.maxWidth || 0) > 0 || Number(c.maxHeight || 0) > 0)
        }
    }

    readonly property bool codecFpsLocked: compute_codecFpsLocked()
    function compute_codecFpsLocked() {
        with (page) {
                    const c = codecConstraints
                    return !!c && Number(c.maxFps || 0) > 0
        }
    }

    readonly property bool codecAudioLocked: compute_codecAudioLocked()
    function compute_codecAudioLocked() {
        with (page) {
                    const c = codecConstraints
                    return !!c && (Number(c.audioRate || 0) > 0 || Number(c.audioChannels || 0) > 0)
        }
    }

    readonly property string combinationError: compute_combinationError()
    function compute_combinationError() {
        with (page) {
                    // ListModel mutations and locale changes must re-evaluate this error.
                    if (subtitleRevision < 0 || !i18n.locale)
                        return ""
                    if (studioMode !== 0 || inputPath.length === 0)
                        return ""
                    if (typeof ffmpeg === "undefined")
                        return ""
                    try {
                        const opts = combinationValidationOpts()
                        if (typeof ffmpeg.validateCombinationItems === "function") {
                            const items = ffmpeg.validateCombinationItems(opts)
                            if (!items || items.length === 0)
                                return ""
                            let parts = []
                            for (let i = 0; i < items.length; i++) {
                                const text = localizedCombinationIssue(items[i])
                                if (text.length > 0 && parts.indexOf(text) < 0)
                                    parts.push(text)
                            }
                            return parts.join("; ")
                        }
                        if (typeof ffmpeg.validateCombination === "function") {
                            const reason = ffmpeg.validateCombination(opts)
                            return reason ? String(reason) : ""
                        }
                        return ""
                    } catch (error) {
                        return ""
                    }
        }
    }

}
