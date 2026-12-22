// Subtitle helper logic for the Convert page.
//
// Every function takes the page object as its first argument; the body sits in a
// `with (page)` block so the moved code keeps reading/writing the same page
// properties as the original inline methods. Imported .js modules cannot see QML
// context properties, so the page exposes ffmpegRef/sysfetchRef/taskQueueRef/i18nRef.

function defaultSubtitleStyle(page) {
    with (page) {
            return {
                font: "", fontSize: 24, color: "#FFFFFF", outlineColor: "#000000",
                outlineWidth: 1.5, shadow: 0, backColor: "",
                marginH: 10, marginV: 20, alignment: 2, bold: false, italic: false
            }

    }
}

function normalizeSubtitleStyle(page, style) {
    with (page) {
            const base = defaultSubtitleStyle()
            const src = style || ({})
            for (const key in base) {
                if (src[key] !== undefined && src[key] !== null)
                    base[key] = src[key]
            }
            return base

    }
}

function parseSubtitleStyleJson(page, raw) {
    with (page) {
            try {
                const text = String(raw || "")
                if (text.length > 0) {
                    const parsed = JSON.parse(text)
                    if (parsed && typeof parsed === "object")
                        return normalizeSubtitleStyle(parsed)
                }
            } catch (error) {
                // Fall through to defaults on a malformed row.
            }
            return defaultSubtitleStyle()

    }
}

function subtitleTrackStyle(page, index) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return defaultSubtitleStyle()
            return parseSubtitleStyleJson(subtitleTrackModel.get(index).styleJson)

    }
}

function uiSubtitleLanguage(page) {
    with (page) {
            return i18nRef.locale === "zh_CN" ? "zho" : "eng"

    }
}

function resolveSubtitleLanguage(page, path, explicitLang) {
    with (page) {
            const raw = String(explicitLang || "").trim()
            if (raw.length > 0) {
                if (typeof ffmpeg !== "undefined" && typeof ffmpegRef.normalizeSubtitleLanguageCode === "function")
                    return ffmpegRef.normalizeSubtitleLanguageCode(raw)
                return raw
            }
            const p = String(path || "").trim()
            if (p.length > 0 && typeof ffmpeg !== "undefined" && typeof ffmpegRef.detectSubtitleLanguageFromPath === "function") {
                const guessed = String(ffmpegRef.detectSubtitleLanguageFromPath(p) || "").trim()
                if (guessed.length > 0)
                    return guessed
            }
            return uiSubtitleLanguage()

    }
}

function findSubtitleMainTrackIndex(page) {
    with (page) {
            if (subtitlePanelMode !== 2)
                return -1
            for (let i = 0; i < subtitleTrackModel.count; i++) {
                if (subtitleTrackModel.get(i).mode === "burnMain")
                    return i
            }
            return -1

    }
}

function findSubtitleSubTrackIndex(page) {
    with (page) {
            if (subtitlePanelMode !== 2)
                return -1
            for (let i = 0; i < subtitleTrackModel.count; i++) {
                if (subtitleTrackModel.get(i).mode === "burnSub")
                    return i
            }
            return -1

    }
}

function subtitleMainTrackMarginV(page) {
    with (page) {
            for (let i = 0; i < subtitleTrackModel.count; i++) {
                const track = subtitleTrackModel.get(i)
                if (track.mode === "burnMain") {
                    const style = parseSubtitleStyleJson(track.styleJson)
                    return { marginV: Number(style.marginV), fontSize: Number(style.fontSize) }
                }
            }
            return { marginV: 20, fontSize: 24 }

    }
}

function subtitleAutoSubMarginV(page) {
    with (page) {
            const main = subtitleMainTrackMarginV()
            return Math.max(0, main.marginV) + Math.max(4, main.fontSize) + 2

    }
}

function subtitleLanguageIndex(page, current, options) {
    with (page) {
            const cur = String(current || "")
            for (let i = 0; i < options.length; i++) {
                if (options[i].id === cur)
                    return i
            }
            return options.length - 1

    }
}

function subtitleLanguageIsCustom(page, current) {
    with (page) {
            const cur = String(current || "")
            return cur.length > 0 && subtitleLanguageCodes.indexOf(cur) < 0

    }
}

function subtitleModeIndex(page, mode) {
    with (page) {
            const options = subtitleModeOptions()
            for (let i = 0; i < options.length; i++) {
                if (options[i].id === mode)
                    return i
            }
            return options.length - 1

    }
}

function subtitleMainBurnStyle(page) {
    with (page) {
            for (let i = 0; i < subtitleTrackModel.count; i++) {
                if (subtitleTrackModel.get(i).mode === "burnMain")
                    return subtitleTrackStyle(i)
            }
            return defaultSubtitleStyle()

    }
}

function applySubtitleSubDefaults(page, style) {
    with (page) {
            const base = style
            const untouched = String(base.font || "").trim().length === 0
                              && Number(base.fontSize || 24) === 24
                              && String(base.color || "#FFFFFF").toUpperCase() === "#FFFFFF"
            if (untouched) {
                const mainSize = Number(subtitleMainBurnStyle().fontSize || 24)
                base.fontSize = Math.max(12, Math.min(mainSize - 1, Math.round(mainSize * 0.8)))
                base.color = "#FFFFFF"
            }
            if (Number(base.marginV === undefined ? 20 : base.marginV) === 20)
                base.marginV = subtitleAutoSubMarginV()
            return base

    }
}

function applySubtitleMainDefaults(page, style) {
    with (page) {
            const base = style
            const wasAutoSub = String(base.font || "").trim().length === 0
                               && String(base.color || "#FFFFFF").toUpperCase() === "#FFFFFF"
                               && Number(base.fontSize || 24) < 24
                               && Number(base.marginV || 20) > 20
            if (wasAutoSub) {
                base.fontSize = 24
                base.marginV = 20
            }
            return base

    }
}

function scrollSubtitleTrackIntoView(page, item) {
    with (page) {
            if (!item || !inspectorScroll)
                return
            const flick = inspectorScroll.contentItem
            if (!flick || flick.contentY === undefined || !flick.contentItem)
                return
            const pos = item.mapToItem(flick.contentItem, 0, 0)
            const top = pos.y
            const bottom = top + item.height
            const viewTop = flick.contentY
            const viewBottom = viewTop + flick.height
            const maxY = Math.max(0, flick.contentHeight - flick.height)
            let nextY = viewTop
            if (bottom > viewBottom - 8)
                nextY = bottom - flick.height + 12
            if (item.height <= flick.height - 20 && top < nextY + 8)
                nextY = top - 8
            flick.contentY = Math.max(0, Math.min(maxY, nextY))

    }
}

function setSubtitleStyleEditorExpanded(page, index, expanded) {
    with (page) {
            if (index < 0 || index >= subtitleTrackRepeater.count)
                return false
            const row = subtitleTrackRepeater.itemAt(index)
            if (!row)
                return false
            row.styleExpanded = (expanded === true)
            return true

    }
}

function openSubtitleStyleEditor(page, index) {
    with (page) {
            return setSubtitleStyleEditorExpanded(index, true)

    }
}

function addSubtitleTrack(page, track) {
    with (page) {
            const src = track || ({})
            const isEmbedded = src.source === "embedded"
            const trackPath = String(src.path || "")
            const resolvedLang = isEmbedded
                                 ? resolveSubtitleLanguage("", src.language)
                                 : resolveSubtitleLanguage(trackPath, src.language)
            const lowerTrackPath = trackPath.toLowerCase()
            const assSource = !isEmbedded &&
                              (lowerTrackPath.endsWith(".ass") || lowerTrackPath.endsWith(".ssa"))
            const entry = {
                source: isEmbedded ? "embedded" : "external",
                path: trackPath,
                followSourceStyle: assSource ? src.followSourceStyle !== false : false,
                streamIndex: Number(src.streamIndex === undefined || src.streamIndex === null ? -1 : src.streamIndex),
                language: resolvedLang,
                title: String(src.title || ""),
                isDefault: src.default === true,
                forced: src.forced === true,
                mode: String(src.mode || ""),
                styleJson: JSON.stringify(normalizeSubtitleStyle(src.style))
            }
            if (entry.mode !== "soft" && entry.mode !== "burnMain" && entry.mode !== "burnSub" && entry.mode !== "none") {
                entry.mode = subtitlePanelMode === 2
                             ? (findSubtitleMainTrackIndex() < 0 ? "burnMain" : "burnSub")
                             : "soft"
            }
            if (entry.mode === "burnSub") {
                const entryStyle = applySubtitleSubDefaults(parseSubtitleStyleJson(entry.styleJson))
                entry.styleJson = JSON.stringify(entryStyle)
            }
            subtitleTrackModel.append(entry)
            if (subtitlePanelMode === 0 && subtitleModeBox) {
                subtitleModeBox.requestedMode = 1
                subtitleModeBox.currentIndex = 1
            }
            subtitleRevision++
            refreshSubtitlePreviewState()
            refreshSubtitlePlanState()
            markParamsDirty()

    }
}

function appendSubtitleFile(page, filePath) {
    with (page) {
            if (!filePath || filePath.length === 0)
                return false
            if (inputPath.length === 0 || batchMode)
                return false
            if (!ffmpegRef.isSubtitleFile(filePath))
                return false
            if (!ffmpegRef.softSubtitleSupported(currentContainer()))
                return false
            for (let i = 0; i < subtitleTrackModel.count; i++) {
                const existing = subtitleTrackModel.get(i)
                if (existing.source === "external" && existing.path === filePath)
                    return false
            }
            if (subtitlePanelMode === 0)
                setSubtitlePanelMode(1)
            addSubtitleTrack({
                source: "external",
                path: filePath,
                language: resolveSubtitleLanguage(filePath, "")
            })
            return true

    }
}

function addEmbeddedSubtitleTrack(page, stream) {
    with (page) {
            if (!stream)
                return
            const rawLang = String(stream.language || "").trim()
            const normalized = rawLang.length > 0 ? resolveSubtitleLanguage("", rawLang) : "und"
            addSubtitleTrack({
                source: "embedded",
                path: inputPath,
                streamIndex: Number(stream.index === undefined ? -1 : stream.index),
                language: normalized.length > 0 ? normalized : "und",
                title: String(stream.title || ""),
                default: stream.default === true,
                forced: stream.forced === true
            })

    }
}

function removeSubtitleTrack(page, index) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return
            const wasMain = subtitleTrackModel.get(index).mode === "burnMain"
            subtitleTrackModel.remove(index)
            if (wasMain) {
                for (let i = 0; i < subtitleTrackModel.count; i++) {
                    if (subtitleTrackModel.get(i).mode === "burnSub") {
                        const mainStyle = applySubtitleMainDefaults(subtitleTrackStyle(i))
                        subtitleTrackModel.setProperty(i, "mode", "burnMain")
                        subtitleTrackModel.setProperty(i, "styleJson", JSON.stringify(mainStyle))
                        break
                    }
                }
            }
            subtitleRevision++
            refreshSubtitlePreviewState()
            refreshSubtitlePlanState()
            markParamsDirty()

    }
}

function setSubtitleTrackField(page, index, key, value) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return
            subtitleTrackModel.setProperty(index, key === "default" ? "isDefault" : key, value)
            subtitleRevision++
            refreshSubtitlePreviewState()
            refreshSubtitlePlanState()
            markParamsDirty()

    }
}

function setSubtitleTrackMode(page, index, mode) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return
            if (mode === "burnMain") {
                // Only one primary burn track: demote the previous one.
                for (let i = 0; i < subtitleTrackModel.count; i++) {
                    if (i !== index && subtitleTrackModel.get(i).mode === "burnMain")
                        subtitleTrackModel.setProperty(i, "mode", "burnSub")
                }
            } else if (mode === "burnSub") {
                // Keep one primary burn track when swapping a two-track bilingual pair.
                let hasMain = false
                let otherSub = -1
                for (let i = 0; i < subtitleTrackModel.count; i++) {
                    if (i === index)
                        continue
                    const m = subtitleTrackModel.get(i).mode
                    if (m === "burnMain")
                        hasMain = true
                    else if (m === "burnSub" && otherSub < 0)
                        otherSub = i
                }
                if (!hasMain && otherSub >= 0) {
                    const promoted = applySubtitleMainDefaults(subtitleTrackStyle(otherSub))
                    subtitleTrackModel.setProperty(otherSub, "mode", "burnMain")
                    subtitleTrackModel.setProperty(otherSub, "styleJson", JSON.stringify(promoted))
                }
            }
            subtitleTrackModel.setProperty(index, "mode", mode)
            if (mode === "burnMain") {
                const mainStyle = applySubtitleMainDefaults(subtitleTrackStyle(index))
                subtitleTrackModel.setProperty(index, "styleJson", JSON.stringify(mainStyle))
            } else if (mode === "burnSub") {
                const style = applySubtitleSubDefaults(subtitleTrackStyle(index))
                subtitleTrackModel.setProperty(index, "styleJson", JSON.stringify(style))
            }
            subtitleRevision++
            refreshSubtitlePreviewState()
            refreshSubtitlePlanState()
            markParamsDirty()

    }
}

function setSubtitleTrackFollowSourceStyle(page, index, value) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return
            subtitleTrackModel.setProperty(index, "followSourceStyle", value === true)
            subtitleRevision++
            markParamsDirty()

    }
}

function setSubtitleTrackStyle(page, index, key, value) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return
            const style = subtitleTrackStyle(index)
            style[key] = value
            subtitleTrackModel.setProperty(index, "styleJson", JSON.stringify(style))
            subtitleRevision++
            refreshSubtitlePreviewState()
            refreshSubtitlePlanState()
            markParamsDirty()

    }
}

function setSubtitlePanelMode(page, index) {
    with (page) {
            if (!subtitleModeBox || index < 0 || index > 2)
                return
            // Note: QML ComboBox updates currentIndex BEFORE emitting onActivated, so
            // do not early-return on `subtitleModeBox.currentIndex === index` — always
            // reconcile the track list with the requested panel mode.
            if (index === 1) {
                for (let i = 0; i < subtitleTrackModel.count; i++) {
                    if (subtitleTrackModel.get(i).mode !== "none")
                        subtitleTrackModel.setProperty(i, "mode", "soft")
                }
            } else if (index === 2) {
                let hasMain = false
                for (let j = 0; j < subtitleTrackModel.count; j++) {
                    if (subtitleTrackModel.get(j).mode === "burnMain") {
                        hasMain = true
                        break
                    }
                }
                for (let j = 0; j < subtitleTrackModel.count; j++) {
                    const m = subtitleTrackModel.get(j).mode
                    if (m === "none")
                        continue
                    if (m !== "burnMain" && m !== "burnSub") {
                        subtitleTrackModel.setProperty(j, "mode", hasMain ? "burnSub" : "burnMain")
                        hasMain = true
                    }
                }
                if (hasMain) {
                    for (let k = 0; k < subtitleTrackModel.count; k++) {
                        if (subtitleTrackModel.get(k).mode === "burnSub") {
                            const style = applySubtitleSubDefaults(subtitleTrackStyle(k))
                            subtitleTrackModel.setProperty(k, "styleJson", JSON.stringify(style))
                        }
                    }
                }
            }
            subtitleModeBox.requestedMode = index
            subtitleModeBox.currentIndex = index
            subtitleRevision++
            refreshSubtitlePreviewState()
            refreshSubtitlePlanState()
            markParamsDirty()

    }
}

function resetSubtitleTracks(page) {
    with (page) {
            subtitleTrackModel.clear()
            embeddedSubtitleStreams = []
            subtitleCues = []
            subtitleCueKey = ""
            subtitleSubCues = []
            subtitleSubCueKey = ""
            subtitlePreviewText = ""
            subtitlePreviewSubText = ""
            subtitleMainTrackIndex = -1
            subtitleSubTrackIndex = -1
            subtitlePreviewStyle = defaultSubtitleStyle()
            subtitlePreviewSubStyle = defaultSubtitleStyle()
            subtitlePlanReasonTokens = []
            subtitleRevision++
            if (subtitleModeBox) {
                subtitleModeBox.requestedMode = 0
                subtitleModeBox.currentIndex = 0
            }

    }
}

function refreshEmbeddedSubtitleStreams(page) {
    with (page) {
            embeddedSubtitleStreams = []
            if (batchMode || inputPath.length === 0)
                return
            if (typeof ffmpeg === "undefined" || typeof ffmpegRef.probeSubtitleStreams !== "function")
                return
            try {
                const streams = ffmpegRef.probeSubtitleStreams(inputPath)
                if (streams && streams.length !== undefined) {
                    let list = []
                    for (let i = 0; i < streams.length; i++)
                        list.push(streams[i])
                    embeddedSubtitleStreams = list
                }
            } catch (error) {
                embeddedSubtitleStreams = []
            }

    }
}

function subtitleTracksPayload(page, externalOnly) {
    with (page) {
            if (subtitleModeBox.currentIndex === 0)
                return []
            const panel = subtitleModeBox.currentIndex
            let out = []
            for (let i = 0; i < subtitleTrackModel.count; i++) {
                const track = subtitleTrackModel.get(i)
                if (!track)
                    continue
                if (externalOnly === true && track.source !== "external")
                    continue
                let effective = "none"
                if (panel === 1) {
                    effective = track.mode === "none" ? "none" : "soft"
                } else if (panel === 2) {
                    effective = (track.mode === "burnMain" || track.mode === "burnSub") ? track.mode : "none"
                }
                if (effective === "none")
                    continue
                const path = track.source === "embedded" ? inputPath : String(track.path || "")
                if (path.length === 0)
                    continue
                out.push({
                    source: track.source === "embedded" ? "embedded" : "external",
                    path: path,
                    streamIndex: track.source === "embedded" ? Number(track.streamIndex) : -1,
                    language: String(track.language || "und"),
                    title: String(track.title || ""),
                    default: track.isDefault === true,
                    forced: track.forced === true,
                    mode: effective,
                    followSourceStyle: track.followSourceStyle === true,
                    style: parseSubtitleStyleJson(track.styleJson)
                })
            }
            return out

    }
}

function subtitleTracksPayloadForBatch(page) {
    with (page) {
            return subtitleTracksPayload(true)

    }
}

function subtitlePayloadOptions(page, externalOnly) {
    with (page) {
            const tracks = subtitleTracksPayload(externalOnly === true)
            let main = null
            for (let i = 0; i < tracks.length; i++) {
                if (tracks[i].mode === "burnMain") {
                    main = tracks[i]
                    break
                }
            }
            if (!main) {
                for (let j = 0; j < tracks.length; j++) {
                    if (tracks[j].source === "external") {
                        main = tracks[j]
                        break
                    }
                }
            }
            if (!main && tracks.length > 0)
                main = tracks[0]
            const burnMain = main && (main.mode === "burnMain" || main.mode === "burnSub")
            return {
                tracks: tracks,
                path: (main && main.source === "external") ? String(main.path || "") : "",
                mode: tracks.length === 0 ? "none" : (burnMain ? "burn" : "soft"),
                font: main ? String(main.style.font || "") : "",
                fontSize: main ? Number(main.style.fontSize || 24) : 24,
                language: main ? String(main.language || "und") : uiSubtitleLanguage()
            }

    }
}

function combinationValidationOpts(page) {
    with (page) {
            const tracks = subtitleTracksPayload(false)
            const size = resolvedTargetSize()
            const mode = subtitleModeBox.currentIndex
            return {
                inputPath: inputPath,
                outputPath: outputPath,
                container: currentContainer(),
                hasVideo: mediaInfo.hasVideo === true,
                videoCodec: selectedVideoCodecId(),
                audioCodec: selectedAudioCodecId(),
                width: size.w,
                height: size.h,
                fps: resolvedFps(),
                rateMode: rateModeBox.currentIndex === 0 ? "bitrate" : "crf",
                crf: Math.round(crfSlider.value),
                videoBitrateKbps: parseInt(vBitrateField.text) || 4000,
                sampleRate: resolvedSampleRate(),
                channels: channelOptions[channelsBox.currentIndex] ? channelOptions[channelsBox.currentIndex].val : 0,
                pixFmt: (pixFmtBox.currentIndex >= 0 && pixFmtBox.currentIndex < pixFmtOptions.length)
                        ? String(pixFmtOptions[pixFmtBox.currentIndex].id || "auto") : "auto",
                hdrMode: hdrMode,
                startTime: startSec,
                endTime: endSec,
                videoSpeed: videoSpeed,
                audioSpeed: audioSpeed,
                audioSpeedMode: audioSpeedMode,
                subtitleMode: mode === 0 ? "none" : (mode === 1 ? "soft" : "burn"),
                subtitleTracks: tracks,
                hlsTime: hlsTimeField.value,
                hlsListSize: hlsListSizeField.value,
                hlsSegmentType: hlsSegmentTypeBox.currentIndex === 1 ? "fmp4" : "mpegts"
            }

    }
}

function refreshSubtitlePlanState(page) {
    with (page) {
            if (!subtitlePanelActive || inputPath.length === 0) {
                subtitlePlanReasonTokens = []
                return
            }
            if (typeof ffmpeg === "undefined" || typeof ffmpegRef.resolveSubtitlePlan !== "function") {
                subtitlePlanReasonTokens = []
                return
            }
            let reasons = []
            try {
                const plan = ffmpegRef.resolveSubtitlePlan(combinationValidationOpts())
                const pushReason = function(raw) {
                    const token = String(raw || "").trim()
                    if (token.length > 0 && reasons.indexOf(token) < 0)
                        reasons.push(token)
                }
                if (plan && plan.reasons !== undefined && plan.reasons !== null) {
                    if (plan.reasons.length !== undefined) {
                        for (let i = 0; i < plan.reasons.length; i++)
                            pushReason(plan.reasons[i])
                    } else {
                        pushReason(plan.reasons)
                    }
                }
                if (plan && plan.tracks && plan.tracks.length !== undefined) {
                    for (let t = 0; t < plan.tracks.length; t++) {
                        const entry = plan.tracks[t]
                        if (entry && entry.reason !== undefined)
                            pushReason(entry.reason)
                    }
                }
            } catch (error) {
                reasons = []
            }
            subtitlePlanReasonTokens = reasons

    }
}

function formatComboMessage(page, template, args) {
    with (page) {
            let out = String(template || "")
            if (!args || args.length === undefined)
                return out
            for (let i = 0; i < args.length; i++)
                out = out.replace("%" + String(i + 1), String(args[i]))
            return out

    }
}

function refreshSubtitlePreviewState(page) {
    with (page) {
            subtitleMainTrackIndex = findSubtitleMainTrackIndex()
            subtitleSubTrackIndex = findSubtitleSubTrackIndex()
            subtitlePreviewStyle = subtitleMainTrackIndex >= 0
                                   ? subtitleTrackStyle(subtitleMainTrackIndex)
                                   : defaultSubtitleStyle()
            subtitlePreviewSubStyle = subtitleSubTrackIndex >= 0
                                      ? subtitleTrackStyle(subtitleSubTrackIndex)
                                      : defaultSubtitleStyle()
            reloadSubtitleCues()
            updateSubtitlePreviewText()

    }
}

function parseSubtitleCueList(page, raw) {
    with (page) {
            let list = []
            if (raw && raw.length !== undefined) {
                for (let i = 0; i < raw.length; i++) {
                    const cue = raw[i]
                    const start = Number(cue.start === undefined ? 0 : cue.start)
                    const end = Number(cue.end === undefined ? 0 : cue.end)
                    const text = String(cue.text === undefined ? "" : cue.text)
                    if (end > start && text.length > 0)
                        list.push({ start: start, end: end, text: text })
                }
            }
            return list

    }
}

function loadSubtitleCuesForTrack(page, track) {
    with (page) {
            if (!track || typeof ffmpeg === "undefined" || typeof ffmpegRef.subtitleCues !== "function")
                return []
            const path = track.source === "embedded" ? inputPath : String(track.path || "")
            if (path.length === 0)
                return []
            const key = path + "|" + (track.source === "embedded" ? String(track.streamIndex) : "-1")
            const cached = subtitleCueCache[key]
            if (cached !== undefined)
                return cached
            try {
                const raw = ffmpegRef.subtitleCues(path, track.source === "embedded" ? Number(track.streamIndex) : -1, 2000)
                const list = parseSubtitleCueList(raw)
                let cache = Object.assign({}, subtitleCueCache)
                if (Object.keys(cache).length >= 48)
                    cache = ({})
                cache[key] = list
                subtitleCueCache = cache
                return list
            } catch (error) {
                return []
            }

    }
}

function reloadSubtitleCues(page) {
    with (page) {
            subtitleCueKey = ""
            subtitleSubCueKey = ""
            subtitleCues = []
            subtitleSubCues = []
            if (!subtitleBurnMode || inputPath.length === 0 || mediaInfo.hasVideo !== true)
                return
            if (subtitleMainTrackIndex >= 0 && subtitleMainTrackIndex < subtitleTrackModel.count) {
                const mainTrack = subtitleTrackModel.get(subtitleMainTrackIndex)
                subtitleCueKey = (mainTrack.source === "embedded" ? inputPath : String(mainTrack.path || "")) + "|"
                                 + (mainTrack.source === "embedded" ? String(mainTrack.streamIndex) : "-1")
                subtitleCues = loadSubtitleCuesForTrack(mainTrack)
            }
            if (subtitleSubTrackIndex >= 0 && subtitleSubTrackIndex < subtitleTrackModel.count) {
                const subTrack = subtitleTrackModel.get(subtitleSubTrackIndex)
                subtitleSubCueKey = (subTrack.source === "embedded" ? inputPath : String(subTrack.path || "")) + "|"
                                    + (subTrack.source === "embedded" ? String(subTrack.streamIndex) : "-1")
                subtitleSubCues = loadSubtitleCuesForTrack(subTrack)
            }
            updateSubtitlePreviewText()

    }
}

function subtitleCueAtIn(page, cues, positionMs) {
    with (page) {
            const positionSec = Math.max(0, Number(positionMs || 0)) / 1000.0
            if (!cues || cues.length === 0)
                return ""
            let lo = 0
            let hi = cues.length - 1
            while (lo <= hi) {
                const mid = (lo + hi) >> 1
                const cue = cues[mid]
                if (positionSec < Number(cue.start))
                    hi = mid - 1
                else if (positionSec >= Number(cue.end))
                    lo = mid + 1
                else
                    return String(cue.text || "")
            }
            return ""

    }
}

function subtitleCueAt(page, positionMs) {
    with (page) {
            return subtitleCueAtIn(subtitleCues, positionMs)

    }
}

function updateSubtitlePreviewText(page) {
    with (page) {
            const text = subtitleCueAt(mediaPlayer.position)
            if (text !== subtitlePreviewText)
                subtitlePreviewText = text
            const subText = subtitleCueAtIn(subtitleSubCues, mediaPlayer.position)
            if (subText !== subtitlePreviewSubText)
                subtitlePreviewSubText = subText

    }
}

function scheduleSubtitlePreviewRefresh(page) {
    with (page) {
            subtitlePreviewTimer.restart()

    }
}

function openSubtitleColor(page, index, field) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return
            subtitleColorTarget = { index: index, field: field }
            const style = subtitleTrackStyle(index)
            let initial = style[field]
            if (!initial || String(initial).length === 0)
                initial = field === "backColor" ? "#CC000000" : (field === "outlineColor" ? "#000000" : "#FFFFFF")
            subtitleColorPicker.openWithColor(initial)

    }
}

function resolvedSubtitleFontName(page, index) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return ""
            const style = subtitleTrackStyle(index)
            const explicit = String(style.font || "").trim()
            if (explicit.length > 0)
                return explicit
            const row = subtitleTrackModel.get(index)
            const lang = String(row.language || "").trim() || uiSubtitleLanguage()
            return (typeof ffmpegRef !== "undefined" && typeof ffmpegRef.defaultSubtitleFontForLanguage === "function")
                   ? String(ffmpegRef.defaultSubtitleFontForLanguage(lang) || "")
                   : ""
    }
}

function openSubtitleFont(page, index) {
    with (page) {
            if (index < 0 || index >= subtitleTrackModel.count)
                return
            subtitleColorTarget = { index: index, field: "font" }
            const autoFont = resolvedSubtitleFontName(page, index)
            fontPicker.autoLabel = autoFont.length > 0 ? autoFont : i18nRef.tr("convert.subtitleFontAuto")
            fontPicker.openWithFont(String(subtitleTrackStyle(index).font || ""))

    }
}

function refreshLocalizedOptions(page) {
    with (page) {
            // Codec/container/rate-control lists were captured at creation time;
            // rebuild them so label text follows i18nRef.locale immediately.
            syncCodecsForContainer(true)
            refreshSubtitlePlanState()

    }
}
