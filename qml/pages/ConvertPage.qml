import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtQml.Models
import "../components"
import "../components/ScaleAlgoLabels.js" as ScaleAlgoLabels
import "../components/UncommonReason.js" as UncommonReason

ColumnLayout {
    id: convertPage
    spacing: 0

    // Compact swatch + hex field used by the inline subtitle style editor.
    component SubtitleColorField: Rectangle {
        id: colorField
        property string value: "#FFFFFF"
        signal clicked()

        implicitHeight: 28
        radius: 7
        color: colorFieldHover.hovered ? theme.surfaceHoverColor : theme.inputColor
        border.width: 1
        border.color: colorFieldHover.hovered ? theme.accentBorderColor : theme.borderColor

        Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
        Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

        HoverHandler { id: colorFieldHover; cursorShape: Qt.PointingHandCursor }
        MouseArea { anchors.fill: parent; onClicked: colorField.clicked() }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 6
            anchors.rightMargin: 6
            spacing: 6
            Rectangle {
                implicitWidth: 16
                implicitHeight: 16
                radius: 4
                color: colorField.value
                border.width: 1
                border.color: theme.borderColor
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: String(colorField.value || "").toUpperCase()
                color: theme.textColor
                font.pixelSize: 11
                font.family: "monospace"
                elide: Text.ElideRight
            }
        }
    }

    property bool isActivePage: false
    property var confirmDialog: null

    property int studioMode: 0 // 0 = Transcode, 1 = Extract Frames, 2 = Video to GIF
    property int inspectorTab: 0 // 0 = Video, 1 = Audio, 2 = Mixing, 3 = Video FX, 4 = Trim & Splice

    property string inputPath: ""
    property string outputPath: ""
    property bool userEditedOutputStem: false
    // Target-bitrate field: untouched => follow each source video (single or per
    // batch entry); once the user edits/applies a value it wins for every entry.
    property bool bitrateUserEdited: false
    property string batchOutputDir: ""
    property var batchEntries: [] // array of { path, info }
    property int batchActiveIndex: 0
    property string batchMediaOutputDir: ""
    property bool batchResFitNoUpscale: true
    property bool batchFpsCapOnly: true
    readonly property bool batchMode: batchEntries.length >= 2
    readonly property bool batchHasVideo: {
        for (let i = 0; i < batchEntries.length; i++) {
            if (batchEntries[i] && batchEntries[i].info && batchEntries[i].info.hasVideo === true) return true
        }
        return false
    }
    property string validationError: ""
    // Transient live-mix failure message (AudioPreviewEngine/FFmpeg stderr), shown
    // as an amber toast instead of being swallowed.
    property string liveMixError: ""
    property string lastExportedPath: ""
    property bool hasUnsavedChanges: false
    // True while loadInputFile()/previewBatchItem() programmatically rewrites
    // the inspector controls; parameter-change handlers must not mark dirty then.
    property bool loadingFile: false
    property bool commandCopied: false
    property var mediaInfo: ({ valid: false, hasVideo: false, hasAudio: false, duration: 0 })

    // True 1:1 Pixel Video Zoom & Pan
    property bool videoAutoFit: true
    property real videoZoom: 1.0
    property real videoPanX: 0
    property real videoPanY: 0
    property bool pendingFirstFrame: false

    // Video FX & Reverse state
    property int vRotateDeg: 0
    property bool vFlipH: false
    property bool vFlipV: false
    property bool reverseVideo: false
    property bool reverseAudio: false
    property int vBrightness: 0
    property int vContrast: 0
    property int vSaturation: 0
    property string vFilterPreset: "none"
    property int vBlurRadius: 0
    property string vBlurAlgo: "gaussian"
    property int vSharpen: 0
    property string aspectMode: "pad"
    property color padColor: "#000000"

    // 5-Band Audio EQ gains (-12..+12 dB) for 60, 230, 910, 3600, 14000 Hz
    property var eqBands: [0, 0, 0, 0, 0]

    // Mixing: Simple Reverb & Dynamics state
    property string reverbPreset: "none"
    property int reverbWet: 35
    property int reverbDelayMs: 60
    property double reverbDecay: 0.40

    property bool compEnabled: false
    property double compThresholdDb: -18
    property double compRatio: 4.0
    property int compAttackMs: 20
    property int compReleaseMs: 250
    property double compMakeupDb: 2.0

    property bool limiterEnabled: false
    property double limiterCeilingDb: -1.0

    property bool loudnormEnabled: false
    property double loudnormI: -14.0

    // Single-segment Trim & Preview Pipeline state
    property double startSec: 0
    property double endSec: 0
    property bool mixPreviewEnabled: true
    property bool showOriginalVideo: false
    property string compatProxyPath: ""
    property string posterImagePath: ""
    property bool compatFallbackTried: false
    property bool videoFrameReady: false
    property bool showingReversePreview: false
    property string reversePreviewPath: ""
    property int savedPosBeforeReverse: 0
    property int pendingSeekMs: -1
    // Playhead position to restore once the first frame of a freshly loaded
    // source is available. Qt Multimedia ignores `position` written before the
    // media is loaded, so the seek is deferred to onPositionChanged.
    property int pendingResumeMs: 0
    property bool useHwDecode: ffmpeg.hwAccelAvailable
    property int gifLoopCount: 1
    property string targetSizeMbText: "25"

    readonly property bool isGifInput: sysfetch.fileExtension(inputPath) === "gif"
    readonly property bool bypassVisualFx: showingReversePreview || showOriginalVideo
    readonly property string activePlaybackPath: showingReversePreview
                                                 ? reversePreviewPath
                                                 : (compatProxyPath.length > 0 ? compatProxyPath : inputPath)
    readonly property real sourceDispW: videoSurface.sourceRect.width > 0
                                        ? videoSurface.sourceRect.width
                                        : Number(mediaInfo.displayWidth || mediaInfo.width || 0)
    readonly property real sourceDispH: videoSurface.sourceRect.height > 0
                                        ? videoSurface.sourceRect.height
                                        : Number(mediaInfo.displayHeight || mediaInfo.height || 0)
    readonly property var previewSizeInfo: {
        const sw = sourceDispW
        const sh = sourceDispH
        if (bypassVisualFx || studioMode !== 0 || sw <= 0 || sh <= 0 || resPresetBox.currentIndex <= 0) {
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
    readonly property bool audioMixActive: inputPath.length > 0 && mediaInfo.hasAudio === true &&
                                           !showingReversePreview && !showOriginalVideo &&
                                           hasActiveMixingFx() &&
                                           selectedAudioCodecId() !== "none" && selectedAudioCodecId() !== "copy"
    readonly property int vFilterModeInt: vFilterPreset === "grayscale" ? 1
                                          : vFilterPreset === "sepia" ? 2
                                          : vFilterPreset === "invert" ? 3
                                          : vFilterPreset === "cool" ? 4
                                          : vFilterPreset === "warm" ? 5 : 0

    property bool batchFrameMode: false
    property double frameTimestampSec: 0
    property bool previewMuted: false

    property var containerList: ffmpeg.availableContainers()
    property string selectedContainer: "mp4"
    readonly property var videoContainers: {
        let out = []
        for (let i = 0; i < containerList.length; i++) {
            if (!ffmpeg.isAudioOnlyContainer(containerList[i])) out.push(containerList[i])
        }
        return out
    }
    readonly property var audioContainers: {
        let out = []
        for (let i = 0; i < containerList.length; i++) {
            if (ffmpeg.isAudioOnlyContainer(containerList[i])) out.push(containerList[i])
        }
        return out
    }
    property var videoCodecOptions: []
    property var audioCodecOptions: []
    readonly property var scaleAlgoOptions: {
        const localeTick = i18n.locale
        void localeTick
        const raw = ffmpeg.scalingAlgorithms()
        let out = []
        for (let i = 0; i < raw.length; i++) {
            const item = raw[i]
            const key = ScaleAlgoLabels.key(item.id)
            out.push({ id: item.id, label: key.length > 0 ? i18n.tr(key) : item.label })
        }
        return out
    }
    property bool syncingCodecs: false

    readonly property bool allowVideoTools: batchMode ? batchHasVideo : (!mediaInfo.valid || mediaInfo.hasVideo === true)
    // An audio-only output container drops the picture stream entirely, so the
    // Video FX panel has nothing to act on and must be greyed out.
    readonly property bool audioOnlyOutput: ffmpeg.isAudioOnlyContainer(currentContainer())
    readonly property bool allowVideoFx: allowVideoTools && !audioOnlyOutput
    readonly property var batchMeta: {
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
    // The output container picker belongs to the media tabs only (Video/Audio).
    readonly property bool containerPickerVisible: inspectorTab === 0 || inspectorTab === 1
    // Audio-only source wrapped into a video container: FFmpeg synthesizes a
    // black picture track at the selected size/frame rate.
    property bool syntheticVideoActive: false
    // The master volume slider's bottom stop is a true mute (-∞ dB).
    readonly property bool masterVolumeMuted: volumeSlider.value <= -59.5
    readonly property double masterVolumeDb: masterVolumeMuted ? -60 : Math.round(volumeSlider.value * 2) / 2

    readonly property var resPresets: {
        const w = Number(mediaInfo.displayWidth || mediaInfo.width || 0)
        const h = Number(mediaInfo.displayHeight || mediaInfo.height || 0)
        const origLbl = (mediaInfo.hasVideo && w > 0 && h > 0)
                        ? ((i18n.locale, i18n.tr("convert.res.keepOriginal")) + " · " + w + "×" + h)
                        : (i18n.locale, i18n.tr("convert.res.keepOriginal"))
        return [
            { label: origLbl, w: 0, h: 0 },
            { label: "4K · 3840×2160", w: 3840, h: 2160 },
            { label: "2K · 2560×1440", w: 2560, h: 1440 },
            { label: "1080p · 1920×1080", w: 1920, h: 1080 },
            { label: "720p · 1280×720", w: 1280, h: 720 },
            { label: "480p · 854×480", w: 854, h: 480 },
            { label: (i18n.locale, i18n.tr("convert.res.custom")), w: -1, h: -1 }
        ]
    }
    readonly property var fpsOptions: {
        const fps = Number(mediaInfo.fps || 0)
        const origLbl = (mediaInfo.hasVideo && fps > 0)
                        ? ((i18n.locale, i18n.tr("convert.fps.keepOriginal")) + " · " + (Math.round(fps * 100) / 100) + " fps")
                        : (i18n.locale, i18n.tr("convert.fps.keepOriginal"))
        return [
            { label: origLbl, val: 0 },
            { label: "23.976 fps", val: 23.976 },
            { label: "24 fps", val: 24 },
            { label: "25 fps", val: 25 },
            { label: "29.97 fps", val: 29.97 },
            { label: "30 fps", val: 30 },
            { label: "59.94 fps", val: 59.94 },
            { label: "60 fps", val: 60 },
            { label: "120 fps", val: 120 },
            { label: (i18n.locale, i18n.tr("convert.fps.custom")), val: -1 }
        ]
    }
    property var presetOptions: []
    property var pixFmtOptions: []
    property var videoCap: ({})
    property var audioCap: ({})
    property int threadLimitVal: 0
    property string cpuPriorityMode: "normal"
    property bool encRowMt: true
    property int encTileCols: 0
    property int encTileRows: 0
    property int encRav1eTiles: 0
    property int encFfv1Slices: 0
    property int audioRateModeIdx: 0 // 0=CBR, 1=VBR
    property int audioVbrVal: 2
    property int audioCompLevel: 5
    property string opusVbrMode: "on"
    property string opusApplication: "audio"
    property string aacProfile: "auto"

    readonly property var threadLimitOptions: {
        const cores = ffmpeg.cpuCoreCount()
        const half = Math.max(1, Math.floor(cores / 2))
        let arr = [{ label: (i18n.locale, i18n.tr("convert.threadsAuto")) + " (" + cores + ")", val: 0 }]
        const nums = [1, 2, 4, half, 8, 12, 16]
        let seen = ({})
        for (let i = 0; i < nums.length; i++) {
            const n = nums[i]
            if (n > 0 && n <= cores && !seen[n]) {
                seen[n] = true
                arr.push({ label: n + (n === half && cores >= 4 ? (" · " + (i18n.locale, i18n.tr("convert.threadsHalf"))) : ""), val: n })
            }
        }
        return arr
    }
    readonly property var cpuPriorityOptions: [
        { id: "normal", label: (i18n.locale, i18n.tr("convert.prioNormal")) },
        { id: "low",    label: (i18n.locale, i18n.tr("convert.prioLow")) },
        { id: "idle",   label: (i18n.locale, i18n.tr("convert.prioIdle")) }
    ]
    readonly property var audioBitrateOptions: [
        { label: "64 kbps", val: 64 },
        { label: "96 kbps", val: 96 },
        { label: "128 kbps", val: 128 },
        { label: "192 kbps", val: 192 },
        { label: "256 kbps", val: 256 },
        { label: "320 kbps", val: 320 },
        { label: (i18n.locale, i18n.tr("convert.audioBitrate.custom")), val: -1 }
    ]
    readonly property var sampleRateOptions: {
        const sr = Number(mediaInfo.sampleRate || 0)
        const origLbl = (mediaInfo.hasAudio && sr > 0)
                        ? ((i18n.locale, i18n.tr("convert.sampleRate.keepOriginal")) + " · " + (sr / 1000.0).toFixed(1) + " kHz")
                        : (i18n.locale, i18n.tr("convert.sampleRate.keepOriginal"))
        return [
            { label: origLbl, val: 0 },
            { label: (i18n.locale, i18n.tr("convert.sampleRate.phone")), val: 8000 },
            { label: (i18n.locale, i18n.tr("convert.sampleRate.voice")), val: 16000 },
            { label: "22050 Hz", val: 22050 },
            { label: "32000 Hz", val: 32000 },
            { label: (i18n.locale, i18n.tr("convert.sampleRate.cd")), val: 44100 },
            { label: (i18n.locale, i18n.tr("convert.sampleRate.film")), val: 48000 },
            { label: "88200 Hz", val: 88200 },
            { label: "96000 Hz · Hi-Res", val: 96000 },
            { label: "176400 Hz", val: 176400 },
            { label: (i18n.locale, i18n.tr("convert.sampleRate.master")), val: 192000 },
            { label: (i18n.locale, i18n.tr("convert.sampleRate.custom")), val: -1 }
        ]
    }
    readonly property var channelOptions: {
        const ch = Number(mediaInfo.channels || 0)
        const origLbl = (mediaInfo.hasAudio && ch > 0)
                        ? ((i18n.locale, i18n.tr("convert.channels.keepOriginal")) + " · " + ch + "ch")
                        : (i18n.locale, i18n.tr("convert.channels.keepOriginal"))
        return [
            { label: origLbl, val: 0 },
            { label: (i18n.locale, i18n.tr("convert.channels.mono")), val: 1 },
            { label: (i18n.locale, i18n.tr("convert.channels.stereo")), val: 2 },
            { label: (i18n.locale, i18n.tr("convert.channels.surround51")), val: 6 }
        ]
    }
    readonly property var frameFormats: ["png", "jpg", "webp"]
    readonly property var eqLabels: ["60Hz", "230Hz", "910Hz", "3.6k", "14k"]
    readonly property var eqPresets: [
        { label: (i18n.locale, i18n.tr("convert.eqPreset.flat")), bands: [0, 0, 0, 0, 0] },
        { label: (i18n.locale, i18n.tr("convert.eqPreset.bass")), bands: [5, 3, 0, 0, 1] },
        { label: (i18n.locale, i18n.tr("convert.eqPreset.vocal")), bands: [-2, 1, 3.5, 4, 1.5] },
        { label: (i18n.locale, i18n.tr("convert.eqPreset.bright")), bands: [0, 0, 1, 3, 5] }
    ]
    readonly property var reverbPresets: [
        { id: "none", label: (i18n.locale, i18n.tr("convert.reverb.none")) },
        { id: "room", label: (i18n.locale, i18n.tr("convert.reverb.room")) },
        { id: "hall", label: (i18n.locale, i18n.tr("convert.reverb.hall")) },
        { id: "plate", label: (i18n.locale, i18n.tr("convert.reverb.plate")) },
        { id: "cathedral", label: (i18n.locale, i18n.tr("convert.reverb.cathedral")) },
        { id: "custom", label: (i18n.locale, i18n.tr("convert.reverb.custom")) }
    ]
    readonly property var vFilterList: [
        { id: "none", label: (i18n.locale, i18n.tr("convert.filter.none")) },
        { id: "grayscale", label: (i18n.locale, i18n.tr("convert.filter.grayscale")) },
        { id: "sepia", label: (i18n.locale, i18n.tr("convert.filter.sepia")) },
        { id: "invert", label: (i18n.locale, i18n.tr("convert.filter.invert")) },
        { id: "cool", label: (i18n.locale, i18n.tr("convert.filter.cool")) },
        { id: "warm", label: (i18n.locale, i18n.tr("convert.filter.warm")) }
    ]

    // ---- Subtitle overhaul: multi-track editor + realtime burn preview ----
    // Track rows live in a ListModel (not a JS array) so editing one field does
    // not reset the Repeater and collapse the expanded style editor.
    property int subtitleRevision: 0
    property var embeddedSubtitleStreams: []
    // Parsed cue lists keyed by "<path>|streamIndex".  Embedded extraction is an
    // ffmpeg call, so cues are parsed once per source track and reused for every
    // playhead tick; the realtime preview never spawns ffmpeg while scrubbing.
    property var subtitleCueCache: ({})
    property var subtitleCues: []
    property string subtitleCueKey: ""
    property var subtitleSubCues: []
    property string subtitleSubCueKey: ""
    property string subtitlePreviewText: ""
    property string subtitlePreviewSubText: ""
    property int subtitleMainTrackIndex: -1
    property int subtitleSubTrackIndex: -1
    property var subtitlePreviewStyle: ({})
    property var subtitlePreviewSubStyle: ({})
    property var subtitlePlanReasonTokens: []
    property var subtitleColorTarget: ({})
    readonly property bool subtitleApiReady: typeof ffmpeg !== "undefined" &&
                                              typeof ffmpeg.probeSubtitleStreams === "function"
    readonly property bool subtitleBurnMode: subtitleModeBox.currentIndex === 2
    readonly property bool subtitleSoftMode: subtitleModeBox.currentIndex === 1
    readonly property bool subtitlePanelActive: subtitleModeBox.currentIndex !== 0
    readonly property int subtitlePanelMode: subtitleModeBox.currentIndex
    readonly property int subtitleTrackCount: subtitleTrackModel.count
    readonly property var subtitleLanguageCodes: [
        "zho", "eng", "jpn", "kor", "fra", "deu", "spa", "rus", "por", "ita",
        "ara", "hin", "tha", "vie", "und"
    ]

    // ---- Encoder spec constraints (fixed-format codecs) ----
    readonly property var codecConstraints: {
        if (typeof ffmpeg === "undefined" || typeof ffmpeg.codecSpecConstraints !== "function")
            return ({})
        const cont = convertPage.currentContainer()
        const options = convertPage.videoCodecOptions
        const idx = videoCodecBox.currentIndex
        const codec = (idx >= 0 && idx < options.length) ? String(options[idx].id || "") : ""
        const constraints = ffmpeg.codecSpecConstraints(cont, codec)
        return (constraints && typeof constraints === "object") ? constraints : ({})
    }
    readonly property string codecConstraintHint: {
        const localized = retroSpecHint()
        if (localized.length > 0)
            return localized
        const constraints = codecConstraints
        const hint = (constraints && constraints.hint !== undefined) ? String(constraints.hint) : ""
        return hint
    }
    readonly property bool codecResolutionLocked: {
        const c = codecConstraints
        return !!c && (Number(c.maxWidth || 0) > 0 || Number(c.maxHeight || 0) > 0)
    }
    readonly property bool codecFpsLocked: {
        const c = codecConstraints
        return !!c && Number(c.maxFps || 0) > 0
    }
    readonly property bool codecAudioLocked: {
        const c = codecConstraints
        return !!c && (Number(c.audioRate || 0) > 0 || Number(c.audioChannels || 0) > 0)
    }

    // Non-empty when FFmpeg proven-failing combination is selected; enqueue is
    // disabled while this is set and the reason is shown in the UI.
    readonly property string combinationError: {
        // ListModel mutations and locale changes must re-evaluate this error.
        if (subtitleRevision < 0 || !i18n.locale)
            return ""
        if (studioMode !== 0 || inputPath.length === 0)
            return ""
        if (typeof ffmpeg === "undefined")
            return ""
        try {
            const opts = convertPage.combinationValidationOpts()
            if (typeof ffmpeg.validateCombinationItems === "function") {
                const items = ffmpeg.validateCombinationItems(opts)
                if (!items || items.length === 0)
                    return ""
                let parts = []
                for (let i = 0; i < items.length; i++) {
                    const text = convertPage.localizedCombinationIssue(items[i])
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

    Connections {
        target: i18n
        function onLocaleChanged() { convertPage.refreshLocalizedOptions() }
    }

    Connections {
        target: mediaPlayer
        function onPositionChanged() { convertPage.updateSubtitlePreviewText() }
    }

    Connections {
        target: taskQueue
        function onTaskCompleted(id, success, outPath, msg) {
            if (success && outPath.length > 0 && (outPath === convertPage.outputPath || outPath === convertPage.batchOutputDir)) {
                convertPage.lastExportedPath = outPath
                convertPage.hasUnsavedChanges = false
            }
        }
    }

    Connections {
        target: ffmpeg
        function onPreviewReady(filePath, success, error) {
            if (success && filePath.length > 0) {
                convertPage.savedPosBeforeReverse = Math.max(0, mediaPlayer.position)
                convertPage.reversePreviewPath = filePath
                convertPage.showingReversePreview = true
                convertPage.validationError = ""
                ffmpeg.stopLiveMixAudio()
                mediaPlayer.stop()
                pendingFirstFrame = false
                mediaPlayer.source = sysfetch.localPathToUrl(filePath)
                mediaPlayer.play()
            } else if (!success && error.length > 0) {
                convertPage.validationError = error
            }
        }
        function onCompatProxyPosterReady(imagePath) {
            if (convertPage.inputPath.length > 0 && imagePath.length > 0) {
                convertPage.posterImagePath = imagePath
                if (convertPage.videoAutoFit) {
                    Qt.callLater(convertPage.resetVideoView)
                }
            }
        }
        function onLiveMixError(message) {
            convertPage.liveMixError = message.length > 0
                                        ? message
                                        : (i18n.locale, i18n.tr("convert.liveMixFailed"))
            liveMixErrorTimer.restart()
        }
        function onCompatProxyReady(proxyPath, success, error) {
            if (convertPage.inputPath.length === 0) return
            if (success && proxyPath.length > 0) {
                convertPage.compatProxyPath = proxyPath
                convertPage.validationError = ""
                convertPage.loadPlaybackSource(proxyPath, 0, false)
            } else if (!success) {
                convertPage.validationError = error.length > 0 ? error : (i18n.locale, i18n.tr("convert.compatProxyFailed"))
            }
        }
    }

    onIsActivePageChanged: {
        if (!isActivePage) {
            pendingFirstFrame = false
            firstFrameTimer.stop()
            ffmpeg.stopLiveMixAudio()
            if (mediaPlayer.playbackState === MediaPlayer.PlayingState) {
                mediaPlayer.pause()
            }
        }
    }

    onVRotateDegChanged: {
        if (videoAutoFit) {
            videoZoom = computeVideoFitScale(videoViewport.width, videoViewport.height)
        }
    }

    onShowOriginalVideoChanged: {
        if (videoAutoFit) {
            videoZoom = computeVideoFitScale(videoViewport.width, videoViewport.height)
        }
    }

    onSourceDispWChanged: if (videoAutoFit) videoZoom = computeVideoFitScale(videoViewport.width, videoViewport.height)
    onSourceDispHChanged: if (videoAutoFit) videoZoom = computeVideoFitScale(videoViewport.width, videoViewport.height)
    onInputPathChanged: scheduleSubtitlePreviewRefresh()
    onSelectedContainerChanged: refreshSubtitlePlanState()

    Component.onCompleted: {
        syncCodecsForContainer(false)
    }

    // ---- Subtitle helpers -------------------------------------------------
    function defaultSubtitleStyle() {
        return {
            font: "", fontSize: 24, color: "#FFFFFF", outlineColor: "#000000",
            outlineWidth: 1.5, shadow: 0, backColor: "",
            marginH: 10, marginV: 20, alignment: 2, bold: false, italic: false
        }
    }

    function normalizeSubtitleStyle(style) {
        const base = defaultSubtitleStyle()
        const src = style || ({})
        for (const key in base) {
            if (src[key] !== undefined && src[key] !== null)
                base[key] = src[key]
        }
        return base
    }

    // ListModel only stores flat scalar roles reliably, so the nested style map
    // is serialised as JSON and parsed back by the delegates/payload builder.
    function parseSubtitleStyleJson(raw) {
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

    function subtitleTrackStyle(index) {
        if (index < 0 || index >= subtitleTrackModel.count)
            return defaultSubtitleStyle()
        return parseSubtitleStyleJson(subtitleTrackModel.get(index).styleJson)
    }

    function uiSubtitleLanguage() {
        return i18n.locale === "zh_CN" ? "zho" : "eng"
    }

    function resolveSubtitleLanguage(path, explicitLang) {
        const raw = String(explicitLang || "").trim()
        if (raw.length > 0) {
            if (typeof ffmpeg !== "undefined" && typeof ffmpeg.normalizeSubtitleLanguageCode === "function")
                return ffmpeg.normalizeSubtitleLanguageCode(raw)
            return raw
        }
        const p = String(path || "").trim()
        if (p.length > 0 && typeof ffmpeg !== "undefined" && typeof ffmpeg.detectSubtitleLanguageFromPath === "function") {
            const guessed = String(ffmpeg.detectSubtitleLanguageFromPath(p) || "").trim()
            if (guessed.length > 0)
                return guessed
        }
        return uiSubtitleLanguage()
    }

    function subtitleLanguageLabel(code) {
        const _locale = i18n.locale
        void _locale
        const c = String(code || "")
        if (c === "zho") return i18n.tr("convert.subtitleLang.zho")
        if (c === "eng") return i18n.tr("convert.subtitleLang.eng")
        if (c === "jpn") return i18n.tr("convert.subtitleLang.jpn")
        if (c === "kor") return i18n.tr("convert.subtitleLang.kor")
        if (c === "fra") return i18n.tr("convert.subtitleLang.fra")
        if (c === "deu") return i18n.tr("convert.subtitleLang.deu")
        if (c === "spa") return i18n.tr("convert.subtitleLang.spa")
        if (c === "rus") return i18n.tr("convert.subtitleLang.rus")
        if (c === "por") return i18n.tr("convert.subtitleLang.por")
        if (c === "ita") return i18n.tr("convert.subtitleLang.ita")
        if (c === "ara") return i18n.tr("convert.subtitleLang.ara")
        if (c === "hin") return i18n.tr("convert.subtitleLang.hin")
        if (c === "tha") return i18n.tr("convert.subtitleLang.tha")
        if (c === "vie") return i18n.tr("convert.subtitleLang.vie")
        if (c === "und") return i18n.tr("convert.subtitleLang.und")
        return c
    }

    function findSubtitleMainTrackIndex() {
        if (subtitlePanelMode !== 2)
            return -1
        for (let i = 0; i < subtitleTrackModel.count; i++) {
            if (subtitleTrackModel.get(i).mode === "burnMain")
                return i
        }
        return -1
    }

    function findSubtitleSubTrackIndex() {
        if (subtitlePanelMode !== 2)
            return -1
        for (let i = 0; i < subtitleTrackModel.count; i++) {
            if (subtitleTrackModel.get(i).mode === "burnSub")
                return i
        }
        return -1
    }

    function subtitleMainTrackMarginV() {
        for (let i = 0; i < subtitleTrackModel.count; i++) {
            const track = subtitleTrackModel.get(i)
            if (track.mode === "burnMain") {
                const style = parseSubtitleStyleJson(track.styleJson)
                return { marginV: Number(style.marginV), fontSize: Number(style.fontSize) }
            }
        }
        return { marginV: 20, fontSize: 24 }
    }

    function subtitleAutoSubMarginV() {
        const main = subtitleMainTrackMarginV()
        return Math.max(0, main.marginV) + Math.max(4, main.fontSize) + 2
    }

    function subtitleLanguageOptions(current) {
        const cur = String(current || "")
        let out = []
        if (cur.length > 0 && subtitleLanguageCodes.indexOf(cur) < 0)
            out.push({ id: cur, label: cur })
        for (let i = 0; i < subtitleLanguageCodes.length; i++) {
            const code = subtitleLanguageCodes[i]
            out.push({ id: code, label: subtitleLanguageLabel(code) })
        }
        out.push({ id: "custom", label: (i18n.locale, i18n.tr("convert.subtitleLanguageCustom")) })
        return out
    }

    function subtitleLanguageIndex(current, options) {
        const cur = String(current || "")
        for (let i = 0; i < options.length; i++) {
            if (options[i].id === cur)
                return i
        }
        return options.length - 1
    }

    function subtitleLanguageIsCustom(current) {
        const cur = String(current || "")
        return cur.length > 0 && subtitleLanguageCodes.indexOf(cur) < 0
    }

    function subtitleModeOptions() {
        let out = []
        if (subtitlePanelMode === 2) {
            out.push({ id: "burnMain", label: (i18n.locale, i18n.tr("convert.subtitleTrackMode.burnMain")) })
            out.push({ id: "burnSub", label: (i18n.locale, i18n.tr("convert.subtitleTrackMode.burnSub")) })
        } else if (subtitlePanelMode === 1) {
            out.push({ id: "soft", label: (i18n.locale, i18n.tr("convert.subtitleTrackMode.soft")) })
        }
        out.push({ id: "none", label: (i18n.locale, i18n.tr("convert.subtitleTrackMode.none")) })
        return out
    }

    function subtitleModeIndex(mode) {
        const options = subtitleModeOptions()
        for (let i = 0; i < options.length; i++) {
            if (options[i].id === mode)
                return i
        }
        return options.length - 1
    }

    function subtitleTrackLabel(track) {
        if (!track)
            return ""
        const title = String(track.title || "").trim()
        if (title.length > 0)
            return title
        if (track.source === "embedded")
            return (i18n.locale, i18n.tr("convert.subtitleEmbedded")) + " #" + Number(track.streamIndex)
        return sysfetch.fileName(String(track.path || ""))
    }

    function subtitleMainBurnStyle() {
        for (let i = 0; i < subtitleTrackModel.count; i++) {
            if (subtitleTrackModel.get(i).mode === "burnMain")
                return subtitleTrackStyle(i)
        }
        return defaultSubtitleStyle()
    }

    // Defaults for the secondary (bilingual) burn track: same white colour as the
    // main cue but clearly smaller, stacked snugly above it. Only auto-tune
    // untouched styles so an explicit user choice is never overwritten.
    function applySubtitleSubDefaults(style) {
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

    function applySubtitleMainDefaults(style) {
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

    function scrollSubtitleTrackIntoView(item) {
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

    function setSubtitleStyleEditorExpanded(index, expanded) {
        if (index < 0 || index >= subtitleTrackRepeater.count)
            return false
        const row = subtitleTrackRepeater.itemAt(index)
        if (!row)
            return false
        row.styleExpanded = (expanded === true)
        return true
    }

    function openSubtitleStyleEditor(index) {
        return setSubtitleStyleEditorExpanded(index, true)
    }

    function subtitleStyleSummary(index) {
        if (index < 0 || index >= subtitleTrackModel.count)
            return ""
        const style = subtitleTrackStyle(index)
        const font = String(style.font || "").trim()
        const fontLabel = font.length > 0 ? font : (i18n.locale, i18n.tr("convert.subtitleFontAuto"))
        return (i18n.locale, i18n.tr("convert.subtitleFont")) + ": " + fontLabel + " · "
               + Number(style.fontSize) + "pt · " + String(style.color)
    }

    function addSubtitleTrack(track) {
        const src = track || ({})
        const isEmbedded = src.source === "embedded"
        const trackPath = String(src.path || "")
        const resolvedLang = isEmbedded
                             ? resolveSubtitleLanguage("", src.language)
                             : resolveSubtitleLanguage(trackPath, src.language)
        const entry = {
            source: isEmbedded ? "embedded" : "external",
            path: trackPath,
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
        if (subtitlePanelMode === 0 && subtitleModeBox)
            subtitleModeBox.currentIndex = 1
        subtitleRevision++
        refreshSubtitlePreviewState()
        refreshSubtitlePlanState()
        markParamsDirty()
    }

    // A subtitle file dropped onto the workbench becomes another subtitle track
    // instead of replacing the video, as long as the target container can carry
    // subtitle streams (soft subs supported) and a video is being edited.
    function appendSubtitleFile(filePath) {
        if (!filePath || filePath.length === 0)
            return false
        if (inputPath.length === 0 || batchMode)
            return false
        if (!ffmpeg.isSubtitleFile(filePath))
            return false
        if (!ffmpeg.softSubtitleSupported(currentContainer()))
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

    function addEmbeddedSubtitleTrack(stream) {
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

    function removeSubtitleTrack(index) {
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

    function setSubtitleTrackField(index, key, value) {
        if (index < 0 || index >= subtitleTrackModel.count)
            return
        subtitleTrackModel.setProperty(index, key === "default" ? "isDefault" : key, value)
        subtitleRevision++
        refreshSubtitlePreviewState()
        refreshSubtitlePlanState()
        markParamsDirty()
    }

    function setSubtitleTrackMode(index, mode) {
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

    function setSubtitleTrackStyle(index, key, value) {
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

    function setSubtitlePanelMode(index) {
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
        subtitleModeBox.currentIndex = index
        subtitleRevision++
        refreshSubtitlePreviewState()
        refreshSubtitlePlanState()
        markParamsDirty()
    }

    function resetSubtitleTracks() {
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
        if (subtitleModeBox)
            subtitleModeBox.currentIndex = 0
    }

    function refreshEmbeddedSubtitleStreams() {
        embeddedSubtitleStreams = []
        if (batchMode || inputPath.length === 0)
            return
        if (typeof ffmpeg === "undefined" || typeof ffmpeg.probeSubtitleStreams !== "function")
            return
        try {
            const streams = ffmpeg.probeSubtitleStreams(inputPath)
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

    // Serialised `subtitleTracks` option (backend schema).  `externalOnly` is
    // used by batch mode: embedded streams are per-entry and cannot be shared.
    function subtitleTracksPayload(externalOnly) {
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
                style: parseSubtitleStyleJson(track.styleJson)
            })
        }
        return out
    }

    function subtitleTracksPayloadForBatch() {
        return subtitleTracksPayload(true)
    }

    // Legacy single-subtitle keys mirrored from the primary track so older
    // history entries and reruns stay meaningful.  New tasks always carry the
    // authoritative `subtitleTracks` list (non-empty wins in FFmpegService).
    function subtitlePayloadOptions(externalOnly) {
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

    // Small map shared by validateCombination()/resolveSubtitlePlan(); it must
    // read the reactive QML properties so their bindings re-evaluate.
    function combinationValidationOpts() {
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
            startTime: startSec,
            endTime: endSec,
            subtitleMode: mode === 0 ? "none" : (mode === 1 ? "soft" : "burn"),
            subtitleTracks: tracks,
            hlsTime: hlsTimeField.value,
            hlsListSize: hlsListSizeField.value,
            hlsSegmentType: hlsSegmentTypeBox.currentIndex === 1 ? "fmp4" : "mpegts"
        }
    }

    function refreshSubtitlePlanState() {
        if (!subtitlePanelActive || inputPath.length === 0) {
            subtitlePlanReasonTokens = []
            return
        }
        if (typeof ffmpeg === "undefined" || typeof ffmpeg.resolveSubtitlePlan !== "function") {
            subtitlePlanReasonTokens = []
            return
        }
        let reasons = []
        try {
            const plan = ffmpeg.resolveSubtitlePlan(combinationValidationOpts())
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

    function formatComboMessage(template, args) {
        let out = String(template || "")
        if (!args || args.length === undefined)
            return out
        for (let i = 0; i < args.length; i++)
            out = out.replace("%" + String(i + 1), String(args[i]))
        return out
    }

    function localizedCombinationIssue(item) {
        if (!item)
            return ""
        const code = String(item.code || "")
        const args = item.args || []
        if (code === "missingPaths")
            return (i18n.locale, i18n.tr("convert.comboError.missingPaths"))
        if (code === "noContainer")
            return (i18n.locale, i18n.tr("convert.comboError.noContainer"))
        if (code === "subtitleMissing")
            return formatComboMessage((i18n.locale, i18n.tr("convert.comboError.subtitleMissing")), args)
        if (code === "subtitleInvalidStream")
            return formatComboMessage((i18n.locale, i18n.tr("convert.comboError.subtitleInvalidStream")), args)
        if (code === "subtitleNoSoft")
            return formatComboMessage((i18n.locale, i18n.tr("convert.comboError.subtitleNoSoft")), args)
        if (code === "subtitleNoLibass") {
            const fallback = String(args.length > 1 ? args[1] : "") === "soft"
                             ? (i18n.locale, i18n.tr("convert.comboError.subtitleSoftFallback"))
                             : (i18n.locale, i18n.tr("convert.comboError.subtitleNoneFallback"))
            return formatComboMessage((i18n.locale, i18n.tr("convert.comboError.subtitleNoLibass")),
                                      [args.length > 0 ? args[0] : "", fallback])
        }
        if (code === "subtitleNoVideo")
            return formatComboMessage((i18n.locale, i18n.tr("convert.comboError.subtitleNoVideo")), args)
        if (code === "subtitleUnknownMode")
            return formatComboMessage((i18n.locale, i18n.tr("convert.comboError.subtitleUnknownMode")), args)
        if (code === "mxfVc2")
            return (i18n.locale, i18n.tr("convert.comboError.mxfVc2"))
        if (code === "m1vAudio")
            return (i18n.locale, i18n.tr("convert.comboError.m1vAudio"))
        if (code === "amvAudio")
            return formatComboMessage((i18n.locale, i18n.tr("convert.comboError.amvAudio")), args)
        if (code === "amvSize")
            return (i18n.locale, i18n.tr("convert.comboError.amvSize"))
        if (code === "amvFps")
            return (i18n.locale, i18n.tr("convert.comboError.amvFps"))
        if (code === "h261Size")
            return (i18n.locale, i18n.tr("convert.comboError.h261Size"))
        if (code === "h261Fps")
            return (i18n.locale, i18n.tr("convert.comboError.h261Fps"))
        if (code === "h263Size")
            return (i18n.locale, i18n.tr("convert.comboError.h263Size"))
        if (code === "h263Fps")
            return (i18n.locale, i18n.tr("convert.comboError.h263Fps"))
        if (code === "h263pSize")
            return (i18n.locale, i18n.tr("convert.comboError.h263pSize"))
        if (code === "h263pFps")
            return (i18n.locale, i18n.tr("convert.comboError.h263pFps"))
        if (code === "dnxhdPixFmt")
            return formatComboMessage((i18n.locale, i18n.tr("convert.comboError.dnxhdPixFmt")), args)
        if (code === "dnxhr444")
            return (i18n.locale, i18n.tr("convert.comboError.dnxhr444"))
        if (code === "vc2Mp4Mov")
            return (i18n.locale, i18n.tr("convert.comboError.vc2Mp4Mov"))
        if (code === "apvUnavailable")
            return (i18n.locale, i18n.tr("convert.comboError.apvUnavailable"))
        return String(item.message || "")
    }

    function subtitlePlanReasonText(token) {
        const t = String(token || "")
        if (t === "subtitle-file-missing")
            return (i18n.locale, i18n.tr("convert.subtitlePlan.fileMissing"))
        if (t === "no-soft-subtitle-codec")
            return (i18n.locale, i18n.tr("convert.subtitlePlan.noSoftCodec"))
        if (t === "libass-unavailable")
            return (i18n.locale, i18n.tr("convert.subtitlePlan.libassUnavailable"))
        if (t === "unknown-mode")
            return (i18n.locale, i18n.tr("convert.subtitlePlan.unknownMode"))
        if (t === "burn-track-limit")
            return (i18n.locale, i18n.tr("convert.subtitlePlan.burnTrackLimit"))
        if (t === "hls-multiple-subtitle-tracks-unsupported")
            return (i18n.locale, i18n.tr("convert.subtitlePlan.hlsMultiple"))
        return t
    }

    function refreshSubtitlePreviewState() {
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

    function parseSubtitleCueList(raw) {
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

    function loadSubtitleCuesForTrack(track) {
        if (!track || typeof ffmpeg === "undefined" || typeof ffmpeg.subtitleCues !== "function")
            return []
        const path = track.source === "embedded" ? inputPath : String(track.path || "")
        if (path.length === 0)
            return []
        const key = path + "|" + (track.source === "embedded" ? String(track.streamIndex) : "-1")
        const cached = subtitleCueCache[key]
        if (cached !== undefined)
            return cached
        try {
            const raw = ffmpeg.subtitleCues(path, track.source === "embedded" ? Number(track.streamIndex) : -1, 2000)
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

    function reloadSubtitleCues() {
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

    function subtitleCueAtIn(cues, positionMs) {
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

    function subtitleCueAt(positionMs) {
        return subtitleCueAtIn(subtitleCues, positionMs)
    }

    function updateSubtitlePreviewText() {
        const text = subtitleCueAt(mediaPlayer.position)
        if (text !== subtitlePreviewText)
            subtitlePreviewText = text
        const subText = subtitleCueAtIn(subtitleSubCues, mediaPlayer.position)
        if (subText !== subtitlePreviewSubText)
            subtitlePreviewSubText = subText
    }

    function scheduleSubtitlePreviewRefresh() {
        subtitlePreviewTimer.restart()
    }

    // ---- Codec/combination UX --------------------------------------------
    function openSubtitleColor(index, field) {
        if (index < 0 || index >= subtitleTrackModel.count)
            return
        subtitleColorTarget = { index: index, field: field }
        const style = subtitleTrackStyle(index)
        let initial = style[field]
        if (!initial || String(initial).length === 0)
            initial = field === "backColor" ? "#CC000000" : (field === "outlineColor" ? "#000000" : "#FFFFFF")
        subtitleColorPicker.openWithColor(initial)
    }

    function openSubtitleFont(index) {
        if (index < 0 || index >= subtitleTrackModel.count)
            return
        subtitleColorTarget = { index: index, field: "font" }
        fontPicker.openWithFont(String(subtitleTrackStyle(index).font || ""))
    }

    function refreshLocalizedOptions() {
        // Codec/container/rate-control lists were captured at creation time;
        // rebuild them so label text follows i18n.locale immediately.
        syncCodecsForContainer(true)
        refreshSubtitlePlanState()
    }

    function setEqBand(idx, val) {
        let arr = eqBands.slice()
        arr[idx] = Math.round(val * 2) / 2
        eqBands = arr
        hasUnsavedChanges = true
    }

    // Container/codec/bitrate/fps/HLS/subtitle choices also count as unsaved
    // parameter edits: dropping a new file (open/clear-params) would reset them.
    function markParamsDirty() {
        if (loadingFile || syncingCodecs || inputPath.length === 0) return
        hasUnsavedChanges = true
    }

    function parseTimeInput(raw) {
        const value = parseFloat(String(raw === undefined || raw === null ? "" : raw).replace(",", "."))
        return isNaN(value) ? 0 : value
    }

    function trimTotalSec() {
        return Math.max(0, Number(mediaInfo.duration || 0))
    }

    function trimValidationError() {
        const total = trimTotalSec()
        if (startSec < 0 || endSec < 0) return (i18n.locale, i18n.tr("convert.errTrimNegative"))
        if (startSec > 0 && total > 0 && startSec >= total) return (i18n.locale, i18n.tr("convert.errTrimBeyondDuration"))
        if (endSec > 0 && endSec > startSec && total > 0 && endSec > total + 0.05) {
            return (i18n.locale, i18n.tr("convert.errTrimBeyondDuration"))
        }
        if (endSec > 0 && endSec <= startSec) return (i18n.locale, i18n.tr("convert.errTrimOrder"))
        return ""
    }

    // Clamp manual trim input instead of feeding negative / out-of-range values
    // straight into ffmpeg's -ss/-to arguments.
    function applyTrimStart(raw) {
        const total = trimTotalSec()
        let value = parseTimeInput(raw)
        value = Math.max(0, total > 0 ? Math.min(total, value) : value)
        if (endSec > 0 && value >= endSec) {
            value = Math.max(0, Math.round((endSec - 0.05) * 100) / 100)
        }
        startSec = Math.round(value * 100) / 100
        markParamsDirty()
    }

    function applyTrimEnd(raw) {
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

    function requestClearLoadedFile() {
        if (inputPath.length === 0) return
        if (confirmDialog) {
            confirmDialog.ask(
                (i18n.locale, i18n.tr("confirm.clearTitle")),
                (i18n.locale, i18n.tr("confirm.clearBody")),
                (i18n.locale, i18n.tr("confirm.clearAction")),
                function() { convertPage.clearLoadedFile() }
            )
        } else {
            clearLoadedFile()
        }
    }

    function hasActiveMixingFx() {
        if (reverbPreset !== "none" || compEnabled || limiterEnabled || loudnormEnabled) return true
        for (let i = 0; i < eqBands.length; i++) {
            if (Math.abs(eqBands[i]) > 0.05) return true
        }
        return false
    }

    function currentMixOpts() {
        return {
            inputPath: inputPath,
            volumeDb: convertPage.masterVolumeDb,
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

    function effectiveMixOutVolume() {
        return previewMuted ? 0.0 : Math.max(0.0, Math.min(1.0, previewVolSlider.value))
    }

    function syncLiveMixAudio(overridePosMs) {
        if (mediaPlayer.playbackState === MediaPlayer.PlayingState && !pendingFirstFrame && audioMixActive) {
            const posMs = (overridePosMs !== undefined && overridePosMs >= 0) ? overridePosMs : mediaPlayer.position
            ffmpeg.startLiveMixAudio(currentMixOpts(), Math.max(0, posMs / 1000.0), effectiveMixOutVolume())
        } else {
            ffmpeg.stopLiveMixAudio()
        }
    }

    function seekToMs(ms, immediate) {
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

    function loadPlaybackSource(path, resumePosMs, autoPlay) {
        ffmpeg.stopLiveMixAudio()
        firstFrameTimer.stop()
        mediaPlayer.stop()
        videoFrameReady = false
        pendingFirstFrame = (!autoPlay && mediaInfo.hasVideo === true)
        pendingResumeMs = Math.max(0, Math.round(resumePosMs || 0))
        mediaPlayer.source = path.length > 0 ? sysfetch.localPathToUrl(path) : ""
        if (path.length === 0) return
        if (resumePosMs > 0) {
            mediaPlayer.position = resumePosMs
        }
        if (autoPlay || pendingFirstFrame) {
            mediaPlayer.play()
            if (pendingFirstFrame) firstFrameTimer.restart()
        }
    }

    function renderReversePreview() {
        if (inputPath.length === 0) return
        const posSec = showingReversePreview ? (savedPosBeforeReverse / 1000.0) : Math.max(0, mediaPlayer.position / 1000.0)
        const total = Number(mediaInfo.duration || 0)
        const pStart = (total > 2 && posSec > total - 1.5) ? 0 : posSec
        ffmpeg.renderPreviewClip({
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
            brightness: vBrightness,
            contrast: vContrast,
            saturation: vSaturation,
            filterPreset: vFilterPreset,
            blurRadius: vBlurRadius,
            blurAlgo: vBlurAlgo,
            sharpen: vSharpen,
            volumeDb: convertPage.masterVolumeDb,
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

    function exitReversePreview() {
        if (!showingReversePreview) return
        showingReversePreview = false
        const target = compatProxyPath.length > 0 ? compatProxyPath : inputPath
        if (target.length > 0) {
            loadPlaybackSource(target, savedPosBeforeReverse, false)
        }
    }

    function computeVideoFitScale(vw, vh) {
        const sw = previewSizeInfo.w
        const sh = previewSizeInfo.h
        if (sw <= 0 || sh <= 0 || vw <= 20 || vh <= 20) return 1.0
        const swapped = !bypassVisualFx && (Math.abs(vRotateDeg) % 180) === 90
        const dw = swapped ? sh : sw
        const dh = swapped ? sw : sh
        return Math.min(vw / dw, vh / dh)
    }

    Shortcut {
        sequences: ["Space"]
        enabled: convertPage.isActivePage && convertPage.inputPath.length > 0 &&
                 !(convertPage.Window.activeFocusItem &&
                   (convertPage.Window.activeFocusItem.hasOwnProperty("cursorPosition") ||
                    convertPage.Window.activeFocusItem.isActionButton === true))
        onActivated: convertPage.togglePlayback()
    }

    function resetVideoView() {
        videoAutoFit = true; videoPanX = 0; videoPanY = 0
        videoZoom = computeVideoFitScale(videoViewport.width, videoViewport.height)
    }

    function setVideoZoom(z) {
        videoAutoFit = false
        videoZoom = Math.max(0.08, Math.min(8.0, z))
    }

    function isAspectMismatch() {
        const sz = resolvedTargetSize()
        const sw = sourceDispW
        const sh = sourceDispH
        if (sz.w <= 0 || sz.h <= 0 || sw <= 0 || sh <= 0) return false
        return Math.abs((sz.w / sz.h) - (sw / sh)) > 0.015
    }

    function togglePlayback() {
        if (inputPath.length === 0 || ffmpeg.compatProxyBusy) return
        pendingFirstFrame = false
        firstFrameTimer.stop()
        if (mediaPlayer.playbackState === MediaPlayer.PlayingState) {
            mediaPlayer.pause()
            ffmpeg.stopLiveMixAudio()
        } else {
            if (mediaPlayer.mediaStatus === MediaPlayer.EndOfMedia) {
                mediaPlayer.position = 0
            }
            mediaPlayer.play()
        }
    }

    function currentContainer() { return selectedContainer || "mp4" }
    function selectContainer(cont, syncNow) {
        if (!cont || containerList.indexOf(cont) < 0) return
        if (selectedContainer !== cont) {
            selectedContainer = cont
            markParamsDirty()
            // Audio-only containers grey out the Video FX tab: never strand the
            // inspector on a panel that just became unavailable.
            if (ffmpeg.isAudioOnlyContainer(cont) && inspectorTab === 3) inspectorTab = 1
            if (syncNow !== false) syncCodecsForContainer(false)
        } else if (syncNow === true) {
            syncCodecsForContainer(false)
        }
    }
    function selectedVideoCodecId() { const o = videoCodecOptions[videoCodecBox.currentIndex]; return o ? o.id : "none" }
    function retroSpecHint() {
        const _locale = i18n.locale
        void _locale
        const vc = selectedVideoCodecId()
        if (vc === "dvvideo") return i18n.tr("convert.retroSpec.dv")
        if (vc === "h261") return i18n.tr("convert.retroSpec.h261")
        if (vc === "h263") return i18n.tr("convert.retroSpec.h263")
        if (vc === "amv") return i18n.tr("convert.retroSpec.amv")
        if (vc === "h263p") return i18n.tr("convert.retroSpec.h263p")
        if (vc === "svq1") return i18n.tr("convert.retroSpec.svq1")
        if (vc === "svq3") return i18n.tr("convert.retroSpec.svq3")
        if (vc === "rv10" || vc === "rv20") return i18n.tr("convert.retroSpec.realvideo")
        if (vc === "cinepak" || vc === "msvideo1") return i18n.tr("convert.retroSpec.align4")
        if (vc === "mpeg1video") return i18n.tr("convert.retroSpec.mpeg1")
        if (vc === "mpeg2video") return i18n.tr("convert.retroSpec.mpeg2")
        if (vc === "dnxhd") return i18n.tr("convert.retroSpec.dnxhd")
        if (currentContainer() === "mxf") return i18n.tr("convert.retroSpec.mxf")
        return ""
    }
    function selectedAudioCodecId() { const o = audioCodecOptions[audioCodecBox.currentIndex]; return o ? o.id : "none" }
    function selectedScaleAlgoId() { const o = scaleAlgoOptions[scaleAlgoBox.currentIndex]; return o ? o.id : "lanczos" }

    function resolvedFps() {
        const opt = fpsOptions[fpsBox.currentIndex]
        if (!opt || opt.val === 0) return 0
        if (opt.val < 0) return parseFloat(customFpsField.text) || 0
        return opt.val
    }

    function presetIndexForSize(w, h) {
        for (let i = 0; i < resPresets.length; i++) {
            if (resPresets[i].w === w && resPresets[i].h === h) return i
        }
        return -1
    }

    function fpsIndexForValue(v) {
        for (let i = 0; i < fpsOptions.length; i++) {
            if (Math.abs(Number(fpsOptions[i].val) - v) < 0.01) return i
        }
        return -1
    }

    function applySyntheticVideoDefaults() {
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

    function defaultVideoBitrateForInfo(info) {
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

    function effectiveBatchVideoBitrate(index) {
        if (bitrateUserEdited)
            return parseInt(vBitrateField.text) || 4000
        const entry = (index >= 0 && index < batchEntries.length) ? batchEntries[index] : null
        return defaultVideoBitrateForInfo(entry ? entry.info : mediaInfo)
    }

    function resolvedAudioBitrate() {
        const opt = audioBitrateOptions[aBitrateBox.currentIndex]
        if (!opt) return 192
        if (opt.val < 0) return parseInt(customABitrateField.text) || 192
        return opt.val
    }

    function resolvedSampleRate() {
        const opt = sampleRateOptions[sampleRateBox.currentIndex]
        if (!opt || opt.val === 0) return 0
        if (opt.val < 0) return parseInt(customSampleRateField.text) || 0
        return opt.val
    }

    function findCodecIndex(options, id) {
        for (let i = 0; i < options.length; i++) if (options[i].id === id) return i
        return -1
    }

    function defaultVideoCodecIndex(vList) {
        if (!vList || vList.length === 0) return 0
        if (ffmpeg.hwAccelAvailable) {
            const prefHw = ffmpeg.resolveHwEncoder("libx264", ffmpeg.activeHwApi())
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

    // Presets must never silently land on list index 0 when this FFmpeg build
    // lacks the requested encoder: fall back to the default and tell the user.
    function selectVideoCodecById(id) {
        const idx = findCodecIndex(videoCodecOptions, id)
        if (idx >= 0) {
            videoCodecBox.currentIndex = idx
            return true
        }
        videoCodecBox.currentIndex = defaultVideoCodecIndex(videoCodecOptions)
        validationError = (i18n.locale, i18n.tr("convert.presetCodecUnavailable"))
                          + " (" + id + ")"
        return false
    }

    function selectAudioCodecById(id) {
        const idx = findCodecIndex(audioCodecOptions, id)
        if (idx >= 0) {
            audioCodecBox.currentIndex = idx
            return true
        }
        audioCodecBox.currentIndex = 0
        validationError = (i18n.locale, i18n.tr("convert.presetCodecUnavailable"))
                          + " (" + id + ")"
        return false
    }

    // Fixed-format encoders cannot honour an explicit target above their caps,
    // and their resolution/fps/audio controls are disabled.  Reset such an
    // explicit choice back to "keep original" (the encoder applies its own
    // pinned spec) so validateCombination() does not report an un-fixable block.
    function applyCodecConstraints() {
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

    function syncPresetsForCodec() {
        const vc = selectedVideoCodecId()
        const cap = ffmpeg.videoCodecCapabilities(vc)
        videoCap = cap
        applySyntheticVideoDefaults()

        // Sync pixel formats to the encoder's supported list (annotate auto with source pixFmt)
        const pf = cap.pixFmts || []
        const prevPf = (pixFmtBox.currentIndex >= 0 && pixFmtBox.currentIndex < pixFmtOptions.length)
                       ? (pixFmtOptions[pixFmtBox.currentIndex].id || "auto") : "auto"
        const srcPf = (mediaInfo.hasVideo && mediaInfo.pixFmt) ? String(mediaInfo.pixFmt) : ""
        let pfList = []
        let pfIdx = 0
        for (let p = 0; p < pf.length; p++) {
            const id = pf[p]
            const autoLbl = (i18n.locale, i18n.tr("convert.pixFmt.auto"))
            const lbl = id === "auto" ? (srcPf.length > 0 ? (autoLbl + " · " + srcPf) : autoLbl) : id
            pfList.push({ id: id, label: lbl })
            if (id === prevPf) pfIdx = p
        }
        pixFmtOptions = pfList
        pixFmtBox.currentIndex = pfList.length > 0 ? pfIdx : -1

        // Sync rate-control & CRF/QP slider bounds
        if (cap.supportsRateControl && !cap.supportsCrf) {
            rateModeBox.currentIndex = 0
        }
        if (cap.supportsCrf) {
            const cMin = Number(cap.crfMin || 14)
            const cMax = Number(cap.crfMax || 35)
            const cDef = Number(cap.crfDefault || 23)
            crfSlider.from = cMin
            crfSlider.to = cMax
            if (crfSlider.value < cMin || crfSlider.value > cMax) {
                crfSlider.value = cDef
            }
        }

        // Sync encoder speed presets
        const rawPresets = ffmpeg.encoderPresets(vc)
        const prevPreset = (speedPresetBox.currentIndex >= 0 && speedPresetBox.currentIndex < presetOptions.length)
                           ? String(presetOptions[speedPresetBox.currentIndex].id || "") : ""
        let list = []
        for (let pi = 0; pi < rawPresets.length; pi++) {
            const item = rawPresets[pi]
            list.push({ id: item.id, label: localizedPresetLabel(item) })
        }
        presetOptions = list
        if (list.length === 0) {
            speedPresetBox.currentIndex = -1
            return
        }
        let defIdx = prevPreset.length > 0 ? findCodecIndex(list, prevPreset) : -1
        if (defIdx < 0) {
            defIdx = 0
            const preferred = ["medium", "p4", "balanced", "6", "4", "5", "2"]
            for (let i = 0; i < preferred.length; i++) {
                const idx = findCodecIndex(list, preferred[i])
                if (idx >= 0) { defIdx = idx; break }
            }
        }
        speedPresetBox.currentIndex = defIdx
        applyCodecConstraints()
    }

    function localizedPresetLabel(item) {
        const _locale = i18n.locale
        void _locale
        const id = String(item.id || "")
        if (id === "auto") return i18n.tr("convert.preset.auto")
        if (id === "ultrafast") return i18n.tr("convert.preset.ultrafast")
        if (id === "superfast") return i18n.tr("convert.preset.superfast")
        if (id === "veryfast") return i18n.tr("convert.preset.veryfast")
        if (id === "faster") return i18n.tr("convert.preset.faster")
        if (id === "fast") return i18n.tr("convert.preset.fast")
        if (id === "medium") return i18n.tr("convert.preset.medium")
        if (id === "slow") return i18n.tr("convert.preset.slow")
        if (id === "slower") return i18n.tr("convert.preset.slower")
        if (id === "veryslow") return i18n.tr("convert.preset.veryslow")
        let label = String(item.label || id)
        if (label.endsWith(" · fastest"))
            return label.slice(0, -10) + " · " + i18n.tr("convert.preset.fastest")
        if (label.endsWith(" · balanced"))
            return label.slice(0, -11) + " · " + i18n.tr("convert.preset.balanced")
        if (label.endsWith(" · best quality"))
            return label.slice(0, -15) + " · " + i18n.tr("convert.preset.bestQuality")
        if (label.endsWith(" · prefer speed"))
            return label.slice(0, -15) + " · " + i18n.tr("convert.preset.preferSpeed")
        if (label.endsWith(" · prefer quality"))
            return label.slice(0, -17) + " · " + i18n.tr("convert.preset.preferQuality")
        return label
    }

    function syncAudioCodecCapabilities() {
        const ac = selectedAudioCodecId()
        const cap = ffmpeg.audioCodecCapabilities(ac)
        audioCap = cap
        if (!cap.supportsVbrQuality) audioRateModeIdx = 0
        if (cap.supportsVbrQuality) audioVbrVal = Number(cap.vbrDefault || 2)
        if (cap.supportsCompressionLevel) audioCompLevel = Number(cap.compressionDefault || 5)
    }

    // Technical codec labels come from C++; only the "stream copy" / "no
    // stream" entries carry user-facing words, so localize those by id and
    // keep the rest as neutral technical tokens.
    function localizedCodecLabel(item) {
        const _locale = i18n.locale
        const id = String(item.id || "")
        if (id === "copy")
            return i18n.tr("convert.codec.copy")
        if (id === "none")
            return i18n.tr("convert.codec.none")
        let label = String(item.label || id)
        // Hardware/copy/lossless suffixes come from FFmpegService as language-neutral
        // tokens; localise the tail while keeping the codec names intact.
        if (label === "MPEG-2 Broadcast")
            return i18n.tr("convert.codec.broadcast")
        if (label.endsWith(" · HW"))
            label = label.slice(0, -5) + " · " + i18n.tr("convert.codec.hwSuffix")
        else if (label.endsWith(" · Copy"))
            label = label.slice(0, -7) + " · " + i18n.tr("convert.codec.copySuffix")
        else if (label.endsWith(" · lossless archive"))
            label = label.slice(0, -19) + " · " + i18n.tr("convert.codec.losslessArchive")
        else if (label.endsWith(" · lossless"))
            label = label.slice(0, -11) + " · " + i18n.tr("convert.codec.lossless")
        else if (label.endsWith(" lossless"))
            label = label.slice(0, -9) + " " + i18n.tr("convert.codec.lossless")
        else if (label.endsWith(" Float"))
            label = label.slice(0, -6) + " " + i18n.tr("convert.codec.float")
        return label
    }

    function syncCodecsForContainer(preserveIfValid) {
        syncingCodecs = true
        const cont = currentContainer()
        const prevV = preserveIfValid ? selectedVideoCodecId() : ""
        const prevA = preserveIfValid ? selectedAudioCodecId() : ""

        const rawVList = ffmpeg.compatibleVideoCodecs(cont)
        const rawAList = ffmpeg.compatibleAudioCodecs(cont)
        const srcVCodec = (mediaInfo.hasVideo && mediaInfo.videoCodec) ? String(mediaInfo.videoCodec).toUpperCase() : ""
        const srcACodec = (mediaInfo.hasAudio && mediaInfo.audioCodec) ? String(mediaInfo.audioCodec).toUpperCase() : ""
        let vList = []
        for (let vi = 0; vi < rawVList.length; vi++) {
            const item = rawVList[vi]
            // An audio-only source has no picture to stream-copy, and synthetic
            // black frames always have to be encoded.
            if (item.id === "copy" && mediaInfo.valid && !mediaInfo.hasVideo) continue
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
        if (ffmpeg.isAudioOnlyContainer(cont) || (mediaInfo.valid && !mediaInfo.hasVideo)) {
            const noneIdx = findCodecIndex(vList, "none")
            vIdx = noneIdx >= 0 ? noneIdx : 0
        } else if (prevV.length > 0 && prevV !== "none") {
            let idx = findCodecIndex(vList, prevV)
            if (prevV === "copy" && mediaInfo.valid && !ffmpeg.canStreamCopy(cont, mediaInfo.videoCodec || "", true)) idx = -1
            vIdx = idx >= 0 ? idx : defaultVideoCodecIndex(vList)
        }
        videoCodecBox.currentIndex = Math.max(0, Math.min(vIdx, vList.length - 1))

        let aIdx = 0
        if (mediaInfo.valid && !mediaInfo.hasAudio) {
            const noneIdx = findCodecIndex(aList, "none")
            aIdx = noneIdx >= 0 ? noneIdx : 0
        } else if (prevA.length > 0 && prevA !== "none") {
            let idx = findCodecIndex(aList, prevA)
            if (prevA === "copy" && mediaInfo.valid && !ffmpeg.canStreamCopy(cont, mediaInfo.audioCodec || "", false)) idx = 0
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

    function requestLoadInputFile(path, preserveParams, skipConfirm) {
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

    function loadInputFile(path, preserveParams) {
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
            vBrightness = 0; vContrast = 0; vSaturation = 0
            vFilterPreset = "none"; vBlurRadius = 0; vBlurAlgo = "gaussian"; vSharpen = 0
            eqBands = [0, 0, 0, 0, 0]
            volumeSlider.value = 0
            reverbPreset = "none"; reverbWet = 35; reverbDelayMs = 60; reverbDecay = 0.40
            compEnabled = false; compThresholdDb = -18; compRatio = 4.0; compAttackMs = 20; compReleaseMs = 250; compMakeupDb = 2.0
            limiterEnabled = false; limiterCeilingDb = -1.0
            loudnormEnabled = false; loudnormI = -14.0
            vCropX.text = "0"; vCropY.text = "0"; vCropW.text = "0"; vCropH.text = "0"

            // "Clear parameters on drop" must also reset the output format,
            // encoder, rate control, frame rate, HLS and subtitle settings.
            selectedContainer = "mp4"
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
                selectContainer("mp3", false)
            }
        }
        if (preserveParams)
            refreshEmbeddedSubtitleStreams()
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

    function clearLoadedFile() {
        ffmpeg.stopLiveMixAudio()
        ffmpeg.cancelCompatProxy()
        ffmpeg.cancelPreview()
        firstFrameTimer.stop()
        seekDebounce.stop()
        liveMixDebounce.stop()
        mediaPlayer.stop()
        mediaPlayer.source = ""
        ffmpeg.cleanupTempFiles()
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
        resetSubtitleTracks()
    }

    function resolveBatchItemSize(info, targetW, targetH) {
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

    function resolveBatchItemFps(info, targetFps) {
        if (targetFps <= 0) return 0
        const srcFps = Number((info && info.fps) || 0)
        if (batchFpsCapOnly && srcFps > 0 && srcFps <= targetFps + 0.05) return 0
        return targetFps
    }

    function previewBatchItem(idx) {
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
        ffmpeg.stopLiveMixAudio()
        ffmpeg.cancelCompatProxy()
        ffmpeg.cancelPreview()
        ffmpeg.cleanupTempFiles()

        batchActiveIndex = idx
        if (!bitrateUserEdited)
            vBitrateField.text = String(defaultVideoBitrateForInfo(entry.info))
        inputPath = entry.path
        mediaInfo = entry.info
        refreshEmbeddedSubtitleStreams()
        startSec = 0; endSec = 0; frameTimestampSec = 0
        updateOutputSuggestion()

        if (ffmpeg.needsCompatProxy(entry.path, entry.info)) {
            compatFallbackTried = true
            mediaPlayer.stop()
            mediaPlayer.source = ""
            ffmpeg.prepareCompatProxy(entry.path, entry.info)
        } else {
            loadPlaybackSource(entry.path, 0, false)
        }
        resetVideoView()
        Qt.callLater(resetVideoView)
    }

    function loadInputFiles(paths, append) {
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
            if (!batchHasVideo) {
                if (!ffmpeg.isAudioOnlyContainer(currentContainer())) {
                    selectContainer("mp3", false)
                }
                if (studioMode !== 0) studioMode = 0
                if (inspectorTab === 3) inspectorTab = 1
            }
            syncCodecsForContainer(true)
        }
        previewBatchItem(batchActiveIndex)
    }

    function removeBatchItem(idx) {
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

    function computeBatchOutputPath(srcPath, index) {
        const ext = (studioMode === 2) ? "gif" : currentContainer()
        const dir = batchMediaOutputDir.length > 0 ? batchMediaOutputDir : sysfetch.dirPath(srcPath)
        // Shared multi-file numbering rule: stem transform first (single-file
        // naming), then the configured <stem>_{n} sequence.
        const stem = sysfetch.formatIndexedStem(sysfetch.formatOutputStem(sysfetch.baseName(srcPath)), index)
        return sysfetch.joinPath(dir, ext.length > 0 ? (stem + "." + ext) : stem)
    }

    function pickFallbackCodec(codecList) {
        for (let i = 0; i < codecList.length; i++) {
            const id = codecList[i] ? codecList[i].id : ""
            if (id && id !== "copy" && id !== "none") return id
        }
        return "none"
    }

    function buildBatchArgsForEntry(entry, dstPath) {
        const srcPath = entry.path
        const info = entry.info || {}
        const hasV = info.hasVideo === true
        const hasA = info.hasAudio === true
        if (studioMode === 2) {
            const algo = (scaleAlgoOptions[gifScaleBox.currentIndex] || { id: "lanczos" }).id
            return ffmpeg.buildGifArgs(srcPath, dstPath, 0, 0, Math.round(gifFpsSlider.value), parseInt(gifWidthField.text) || 480, algo)
        }
        const cont = currentContainer()
        let vc = selectedVideoCodecId()
        let ac = selectedAudioCodecId()
        if (!hasV) {
            vc = "none"
        } else if (vc === "copy" && !ffmpeg.canStreamCopy(cont, String(info.videoCodec || ""), true)) {
            vc = pickFallbackCodec(videoCodecOptions)
        }
        if (!hasA) {
            ac = "none"
        } else if (ac === "copy" && !ffmpeg.canStreamCopy(cont, String(info.audioCodec || ""), false)) {
            ac = pickFallbackCodec(audioCodecOptions)
        }
        const rawSz = resolvedTargetSize()
        const sz = resolveBatchItemSize(info, rawSz.w, rawSz.h)
        const fpsVal = resolveBatchItemFps(info, resolvedFps())
        const sub = subtitlePayloadOptions(true)
        return ffmpeg.buildTranscodeArgs({
            inputPath: srcPath,
            outputPath: dstPath,
            container: cont,
            hasVideo: hasV,
            durationSec: Number(info.duration || 0),
            videoCodec: vc,
            audioCodec: ac,
            hwDecode: useHwDecode && ffmpeg.hwAccelAvailable && hasV,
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
            volumeDb: convertPage.masterVolumeDb,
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
            loopCount: sysfetch.fileExtension(srcPath) === "gif" ? gifLoopCount : 1,
            faststart: faststartSwitch.checked,
            stripMetadata: stripMetaSwitch.checked,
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
            extraArgs: extraArgsField.text
        })
    }

    function reserveUniqueOutputPath(candidate, reserved) {
        const key = candidate.toLowerCase()
        if (!reserved[key]) {
            reserved[key] = true
            return candidate
        }
        const dir = sysfetch.dirPath(candidate)
        const base = sysfetch.baseName(candidate)
        const ext = sysfetch.fileExtension(candidate)
        for (let n = 2; n < 10000; n++) {
            const alt = sysfetch.joinPath(dir, base + "_" + n + (ext.length > 0 ? ("." + ext) : ""))
            const altKey = alt.toLowerCase()
            if (!reserved[altKey]) {
                reserved[altKey] = true
                return alt
            }
        }
        return candidate
    }

    function enqueueBatchTasks() {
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
            const dur = Number((entry.info && entry.info.duration) || 0)
            taskQueue.enqueueFFmpegTask(sysfetch.fileName(entry.path) + suffixLbl, entry.path, dst, args, dur, cpuPriorityMode)
        }
    }

    function applyPreset(presetId) {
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

    function currentOutputExt() {
        if (studioMode === 1) return frameFormats[frameFmtBox.currentIndex] || "png"
        if (studioMode === 2) return "gif"
        return currentContainer()
    }

    function stripPathExt(fullPath) {
        if (!fullPath || fullPath.length === 0) return ""
        const ext = sysfetch.fileExtension(fullPath)
        if (ext.length > 0 && fullPath.toLowerCase().endsWith("." + ext.toLowerCase())) {
            return fullPath.slice(0, fullPath.length - ext.length - 1)
        }
        return fullPath
    }

    function applyOutputStem(stemText) {
        const ext = currentOutputExt()
        let cleaned = stemText || ""
        if (ext.length > 0 && cleaned.toLowerCase().endsWith("." + ext.toLowerCase())) {
            cleaned = cleaned.slice(0, cleaned.length - ext.length - 1)
        }
        userEditedOutputStem = cleaned.length > 0
        outputPath = cleaned.length > 0 ? (cleaned + "." + ext) : ""
    }

    function updateOutputSuggestion() {
        if (inputPath.length === 0) return
        const ext = currentOutputExt()
        if (userEditedOutputStem && outputPath.length > 0) {
            outputPath = stripPathExt(outputPath) + "." + ext
        } else {
            outputPath = sysfetch.suggestOutputPath(inputPath, ext)
        }
    }

    function resolvedTargetSize() {
        const preset = resPresets[resPresetBox.currentIndex]
        if (!preset || preset.w === 0) return { w: 0, h: 0 }
        if (preset.w > 0) return { w: preset.w, h: preset.h }
        return { w: parseInt(customWidthField.text) || 0, h: parseInt(customHeightField.text) || 0 }
    }

    function currentArgs() {
        if (inputPath.length === 0) return []
        if (studioMode === 0) {
            if (outputPath.length === 0) return []
            const sz = resolvedTargetSize()
            const sub = subtitlePayloadOptions(false)
            return ffmpeg.buildTranscodeArgs({
                inputPath: inputPath,
                outputPath: outputPath,
                container: currentContainer(),
                hasVideo: mediaInfo.hasVideo === true,
                durationSec: Number(mediaInfo.duration || 0),
                videoCodec: selectedVideoCodecId(),
                audioCodec: selectedAudioCodecId(),
                hwDecode: useHwDecode && ffmpeg.hwAccelAvailable && mediaInfo.hasVideo === true,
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
                volumeDb: convertPage.masterVolumeDb,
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
                subtitleTracks: sub.tracks,
                subtitlePath: sub.path,
                subtitleMode: sub.mode,
                subtitleFont: sub.font,
                subtitleFontSize: sub.fontSize,
                subtitleLanguage: sub.language,
                hlsTime: hlsTimeField.value,
                hlsListSize: hlsListSizeField.value,
                hlsSegmentType: hlsSegmentTypeBox.currentIndex === 1 ? "fmp4" : "mpegts",
                extraArgs: extraArgsField.text
            })
        } else if (studioMode === 1) {
            const ext = frameFormats[frameFmtBox.currentIndex] || "png"
            const fw = parseInt(frameWField.text) || 0
            const fh = parseInt(frameHField.text) || 0
            const algo = (scaleAlgoOptions[frameScaleBox.currentIndex] || { id: "lanczos" }).id
            if (batchFrameMode) {
                if (batchOutputDir.length === 0) return []
                return ffmpeg.buildBatchFramesArgs(inputPath, batchOutputDir, framePrefixField.text || "frame", ext, parseFloat(batchFpsField.text) || 1.0, startSec, endSec, fw, fh, algo)
            } else {
                if (outputPath.length === 0) return []
                return ffmpeg.buildExtractFrameArgs(inputPath, outputPath, frameTimestampSec, fw, fh, algo, Math.round(frameQualitySlider.value))
            }
        } else {
            if (outputPath.length === 0) return []
            const algo = (scaleAlgoOptions[gifScaleBox.currentIndex] || { id: "lanczos" }).id
            return ffmpeg.buildGifArgs(inputPath, outputPath, startSec, endSec, Math.round(gifFpsSlider.value), parseInt(gifWidthField.text) || 480, algo)
        }
    }

    function effectiveDuration() {
        const total = Number(mediaInfo.duration || 0)
        if (endSec > startSec && endSec > 0) return endSec - startSec
        const mult = isGifInput ? Math.max(1, gifLoopCount) : 1
        const loopedTotal = total * mult
        if (startSec > 0 && loopedTotal > startSec) return loopedTotal - startSec
        return loopedTotal
    }

    function formatFileSize(bytes) {
        const b = Number(bytes || 0)
        if (b <= 0) return ""
        if (b < 1024) return b + " B"
        if (b < 1024 * 1024) return (b / 1024.0).toFixed(1) + " KB"
        if (b < 1024 * 1024 * 1024) return (b / (1024.0 * 1024.0)).toFixed(2) + " MB"
        return (b / (1024.0 * 1024.0 * 1024.0)).toFixed(2) + " GB"
    }

    function formatBitrate(bps) {
        const v = Number(bps || 0)
        if (v <= 0) return ""
        if (v >= 1000000) return (v / 1000000.0).toFixed(2) + " Mbps"
        return Math.round(v / 1000.0) + " kbps"
    }

    function isExplicitHwCodec(codec) {
        if (!codec) return false
        return codec.endsWith("_vaapi") || codec.endsWith("_nvenc") ||
               codec.endsWith("_qsv") || codec.endsWith("_amf") ||
               codec.endsWith("_vulkan") || codec.endsWith("_videotoolbox")
    }

    function effectiveVideoCodecName() {
        return selectedVideoCodecId()
    }

    function estimateAudioBitrateKbps() {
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

    function estimateForTargetSize(targetMb) {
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

    function enqueueCurrentTask() {
        if (combinationError.length > 0) {
            validationError = combinationError
            return
        }
        if (batchMode) {
            enqueueBatchTasks()
            return
        }
        const trimError = trimValidationError()
        if (trimError.length > 0) {
            validationError = trimError
            return
        }
        validationError = ""
        const args = currentArgs()
        if (args.length === 0) return
        const target = (studioMode === 1 && batchFrameMode) ? batchOutputDir : outputPath
        const label = studioMode === 0
                      ? (sysfetch.fileName(inputPath) + " → " + currentContainer().toUpperCase())
                      : studioMode === 1
                        ? (sysfetch.fileName(inputPath) + " · " + (i18n.locale, i18n.tr("convert.taskFrames")))
                        : (sysfetch.fileName(inputPath) + " → GIF")
        const dur = (studioMode === 1 && !batchFrameMode) ? 0 : effectiveDuration()
        taskQueue.enqueueFFmpegTask(label, inputPath, target, args, dur, cpuPriorityMode)
    }

    function browseInput(append) {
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

    // Safety timer for first-frame decode & silent codec fallback on niche formats
    Timer {
        id: commandCopyTimer
        interval: 1500
        onTriggered: convertPage.commandCopied = false
    }

    Timer {
        id: firstFrameTimer
        interval: 2200
        repeat: false
        onTriggered: {
            if (convertPage.pendingFirstFrame) {
                convertPage.pendingFirstFrame = false
                mediaPlayer.pause()
                // If Qt MediaPlayer produced no video frame for a valid video, transparently build FFmpeg compat proxy!
                if (convertPage.mediaInfo.hasVideo && !convertPage.videoFrameReady &&
                    !convertPage.compatFallbackTried && !convertPage.showingReversePreview &&
                    convertPage.inputPath.length > 0) {
                    convertPage.compatFallbackTried = true
                    mediaPlayer.stop()
                    ffmpeg.prepareCompatProxy(convertPage.inputPath, convertPage.mediaInfo)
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
            if (convertPage.pendingSeekMs >= 0) {
                const target = convertPage.pendingSeekMs
                convertPage.pendingSeekMs = -1
                mediaPlayer.position = target
                if (convertPage.studioMode === 1 && !convertPage.batchFrameMode) {
                    convertPage.frameTimestampSec = Number((target / 1000.0).toFixed(2))
                }
                if (mediaPlayer.playbackState === MediaPlayer.PlayingState && convertPage.audioMixActive) {
                    convertPage.syncLiveMixAudio(target)
                }
            }
        }
    }

    // Real-time live audio mixing update (150ms debounce, zero video interruption!)
    Timer {
        id: liveMixDebounce
        interval: 150
        repeat: false
        onTriggered: convertPage.syncLiveMixAudio()
    }

    // Auto-dismiss the live-mix toast.
    Timer {
        id: liveMixErrorTimer
        interval: 5000
        repeat: false
        onTriggered: convertPage.liveMixError = ""
    }

    // Subtitle cue reload debounce: track/style edits restart this instead of
    // hit-testing ffmpeg on every keystroke.
    Timer {
        id: subtitlePreviewTimer
        interval: 200
        repeat: false
        onTriggered: convertPage.refreshSubtitlePreviewState()
    }

    // Backing store for the subtitle track editor.  A ListModel keeps the
    // Repeater delegates (and their expanded style editors) alive across edits.
    ListModel {
        id: subtitleTrackModel
        objectName: "subtitleTrackModel"
    }

    function scheduleMixUpdate() {
        if (inputPath.length === 0 || !mediaInfo.hasAudio) return
        if (mediaPlayer.playbackState === MediaPlayer.PlayingState && !pendingFirstFrame) {
            liveMixDebounce.restart()
        }
    }

    onAudioMixActiveChanged: syncLiveMixAudio()
    onPreviewMutedChanged: ffmpeg.setLiveMixVolume(effectiveMixOutVolume())
    onEqBandsChanged: scheduleMixUpdate()
    onReverbPresetChanged: scheduleMixUpdate()
    onReverbWetChanged: if (reverbPreset !== "none") scheduleMixUpdate()
    onReverbDelayMsChanged: if (reverbPreset === "custom") scheduleMixUpdate()
    onReverbDecayChanged: if (reverbPreset === "custom") scheduleMixUpdate()
    onCompEnabledChanged: scheduleMixUpdate()
    onCompThresholdDbChanged: if (compEnabled) scheduleMixUpdate()
    onCompRatioChanged: if (compEnabled) scheduleMixUpdate()
    onCompAttackMsChanged: if (compEnabled) scheduleMixUpdate()
    onCompReleaseMsChanged: if (compEnabled) scheduleMixUpdate()
    onCompMakeupDbChanged: if (compEnabled) scheduleMixUpdate()
    onLimiterEnabledChanged: scheduleMixUpdate()
    onLimiterCeilingDbChanged: if (limiterEnabled) scheduleMixUpdate()
    onLoudnormEnabledChanged: scheduleMixUpdate()
    onLoudnormIChanged: if (loudnormEnabled) scheduleMixUpdate()

    readonly property double playerDurMs: mediaPlayer.duration > 0
                                          ? mediaPlayer.duration
                                          : Math.round(Number(convertPage.mediaInfo.duration || 0) * 1000)

    MediaPlayer {
        id: mediaPlayer
        videoOutput: videoSurface
        audioOutput: AudioOutput {
            // Live Master Volume preview when playing dry source; muted when AudioPreviewEngine streams live FX!
            volume: Math.max(0, Math.min(1.0, previewVolSlider.value * (convertPage.bypassVisualFx ? 1.0 : (convertPage.masterVolumeMuted ? 0.0 : Math.pow(10, convertPage.masterVolumeDb / 20.0)))))
            muted: convertPage.previewMuted || convertPage.pendingFirstFrame || convertPage.audioMixActive
        }
        onPlaybackStateChanged: {
            if (playbackState === MediaPlayer.PlayingState && !convertPage.pendingFirstFrame) {
                convertPage.syncLiveMixAudio()
            } else {
                ffmpeg.stopLiveMixAudio()
            }
        }
        onMediaStatusChanged: {
            if (convertPage.pendingFirstFrame &&
                (mediaStatus === MediaPlayer.BufferedMedia || mediaStatus === MediaPlayer.LoadedMedia) &&
                videoSurface.sourceRect.width > 0) {
                convertPage.videoFrameReady = true
                convertPage.pendingFirstFrame = false
                firstFrameTimer.stop()
                mediaPlayer.pause()
            }
            if (mediaStatus === MediaPlayer.InvalidMedia &&
                !convertPage.compatFallbackTried && !convertPage.showingReversePreview &&
                convertPage.inputPath.length > 0) {
                convertPage.compatFallbackTried = true
                convertPage.pendingFirstFrame = false
                firstFrameTimer.stop()
                ffmpeg.prepareCompatProxy(convertPage.inputPath, convertPage.mediaInfo)
            }
        }
        onErrorOccurred: (err, errStr) => {
            if (!convertPage.compatFallbackTried && !convertPage.showingReversePreview &&
                convertPage.inputPath.length > 0 && convertPage.mediaInfo.valid) {
                convertPage.compatFallbackTried = true
                convertPage.pendingFirstFrame = false
                firstFrameTimer.stop()
                ffmpeg.prepareCompatProxy(convertPage.inputPath, convertPage.mediaInfo)
            }
        }
        onPositionChanged: (position) => {
            if (convertPage.pendingFirstFrame && position > 0 &&
                (videoSurface.sourceRect.width > 0 || !convertPage.mediaInfo.hasVideo)) {
                convertPage.videoFrameReady = videoSurface.sourceRect.width > 0
                convertPage.pendingFirstFrame = false
                firstFrameTimer.stop()
                mediaPlayer.pause()
                // Restore the saved playhead (hardware-decode toggle, reverse
                // preview exit) instead of snapping every reload to 0:00.
                const resumeMs = convertPage.pendingResumeMs
                convertPage.pendingResumeMs = 0
                if (resumeMs > 0 && Math.abs(position - resumeMs) > 150) {
                    mediaPlayer.position = resumeMs
                    return
                }
                if (resumeMs <= 0 && position > 200) mediaPlayer.position = 0
                return
            }
            if (!seekSlider.pressed && convertPage.playerDurMs > 0) {
                seekSlider.value = Math.max(0.0, Math.min(1.0, position / convertPage.playerDurMs))
            }
        }
    }

    ColorPickerPopup {
        id: padColorPicker
        onColorAccepted: (c) => { convertPage.padColor = c; convertPage.hasUnsavedChanges = true }
    }

    // Shared editors for the subtitle burn-in style tracks.
    ColorPickerPopup {
        id: subtitleColorPicker
        onColorAccepted: (chosenColor) => {
            if (!subtitleColorTarget || subtitleColorTarget.index === undefined || subtitleColorTarget.field === undefined)
                return
            if (subtitleColorTarget.field === "backColor") {
                convertPage.setSubtitleTrackStyle(subtitleColorTarget.index, "backColor",
                                                  Qt.rgba(chosenColor.r, chosenColor.g, chosenColor.b, 0.85).toString())
            } else {
                convertPage.setSubtitleTrackStyle(subtitleColorTarget.index, subtitleColorTarget.field,
                                                  chosenColor.toString())
            }
        }
    }

    FontPicker {
        id: fontPicker
        onFontSelected: (family) => {
            if (!subtitleColorTarget || subtitleColorTarget.index === undefined || subtitleColorTarget.field !== "font")
                return
            convertPage.setSubtitleTrackStyle(subtitleColorTarget.index, "font", family)
        }
    }

    // Top Mode Bar (Frames & GIF strictly disabled for audio-only files; rightMargin clears floating Queue FAB!)
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 62
        color: theme.surfaceColor

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 156
            spacing: 10

            Label { text: (i18n.locale, i18n.tr("convert.title")); color: theme.textColor; font.pixelSize: 16; font.weight: Font.Bold }
            Item { Layout.preferredWidth: 8 }

            PillButton { iconName: "exchange-alt"; text: (i18n.locale, i18n.tr("convert.mode.transcode")); active: convertPage.studioMode === 0; verticalPadding: 6; onClicked: { convertPage.studioMode = 0; convertPage.updateOutputSuggestion() } }
            PillButton { iconName: "camera"; enabled: convertPage.allowVideoTools && !convertPage.batchMode; text: (i18n.locale, i18n.tr("convert.mode.frames")); active: convertPage.studioMode === 1; verticalPadding: 6; onClicked: { convertPage.studioMode = 1; convertPage.updateOutputSuggestion() } }
            PillButton { iconName: "film"; enabled: convertPage.allowVideoTools; text: (i18n.locale, i18n.tr("convert.mode.gif")); active: convertPage.studioMode === 2; verticalPadding: 6; onClicked: { convertPage.studioMode = 2; convertPage.updateOutputSuggestion() } }

            Item { Layout.fillWidth: true }

            PillButton { visible: convertPage.inputPath.length > 0 && !convertPage.batchMode; iconName: "plus"; text: (i18n.locale, i18n.tr("batch.addFiles")); verticalPadding: 5; onClicked: convertPage.browseInput(true) }
            PillButton { visible: convertPage.inputPath.length > 0; iconName: "times"; text: (i18n.locale, i18n.tr("common.clear")); verticalPadding: 5; onClicked: convertPage.requestClearLoadedFile() }
            PillButton { visible: convertPage.inputPath.length > 0; iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.replace")); verticalPadding: 5; onClicked: convertPage.browseInput(false) }
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    // Main Split Studio
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0

        // LEFT: Preview Player + Visual Multi-Segment Timeline Editor
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 12

                Rectangle {
                    visible: convertPage.validationError.length > 0
                    Layout.fillWidth: true
                    implicitHeight: Math.max(36, errRow.implicitHeight + 14)
                    radius: 10
                    clip: true
                    color: Qt.rgba(0.90, 0.30, 0.25, 0.14)
                    border.width: 1; border.color: Qt.rgba(0.90, 0.30, 0.25, 0.45)
                    RowLayout {
                        id: errRow
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12; anchors.rightMargin: 12
                        spacing: 8
                        FaIcon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "exclamation-circle"; size: 13; color: "#E54D42" }
                        Label {
                            Layout.fillWidth: true
                            text: convertPage.validationError
                            color: "#E54D42"
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            maximumLineCount: 4
                            elide: Text.ElideRight
                        }
                    }
                }

                // Live-mix toast (transient): AudioPreviewEngine failures used to be silent.
                Rectangle {
                    visible: convertPage.liveMixError.length > 0
                    Layout.fillWidth: true
                    implicitHeight: Math.max(34, liveMixRow.implicitHeight + 12)
                    radius: 10
                    clip: true
                    color: Qt.rgba(0.95, 0.65, 0.15, 0.14)
                    border.width: 1; border.color: Qt.rgba(0.95, 0.65, 0.15, 0.45)
                    RowLayout {
                        id: liveMixRow
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12; anchors.rightMargin: 12
                        spacing: 8
                        FaIcon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "exclamation-triangle"; size: 13; color: "#E59400" }
                        Label {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("convert.liveMixFailed"))
                                  + (convertPage.liveMixError.length > 0 ? ": " + convertPage.liveMixError : "")
                            color: theme.textColor
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                        PillButton {
                            iconName: "times"
                            verticalPadding: 3; horizontalPadding: 6
                            onClicked: convertPage.liveMixError = ""
                        }
                    }
                }

                // Input Media Info Strip (Format, Size, Duration, Bitrate, Video & Audio Streams)
                Rectangle {
                    visible: convertPage.inputPath.length > 0 && convertPage.mediaInfo.valid === true
                    Layout.fillWidth: true
                    implicitHeight: infoFlow.implicitHeight + 14
                    radius: 10
                    color: theme.subtleColor
                    border.width: 1; border.color: theme.borderColor

                    Flow {
                        id: infoFlow
                        anchors.fill: parent
                        anchors.leftMargin: 12; anchors.rightMargin: 12
                        anchors.topMargin: 7; anchors.bottomMargin: 7
                        spacing: 12

                        Label {
                            text: {
                                const m = convertPage.mediaInfo || {}
                                let parts = []
                                const ext = sysfetch.fileExtension(convertPage.inputPath).toUpperCase()
                                if (ext.length > 0) parts.push(ext)
                                const sz = convertPage.formatFileSize(m.size)
                                if (sz.length > 0) parts.push(sz)
                                if (Number(m.duration || 0) > 0) parts.push(ffmpeg.formatTime(Number(m.duration)))
                                const br = convertPage.formatBitrate(m.bitRate)
                                if (br.length > 0) parts.push(br)
                                return parts.join(" · ")
                            }
                            color: theme.textColor
                            font.pixelSize: 11; font.weight: Font.DemiBold
                        }

                        Label {
                            visible: convertPage.mediaInfo.hasVideo === true
                            text: {
                                const m = convertPage.mediaInfo || {}
                                let parts = [(i18n.locale, i18n.tr("convert.infoVideo")) + ": " + String(m.videoCodec || "").toUpperCase()]
                                const w = Number(m.displayWidth || m.width || 0)
                                const h = Number(m.displayHeight || m.height || 0)
                                if (w > 0 && h > 0) parts.push(w + "×" + h)
                                const fps = Number(m.fps || 0)
                                if (fps > 0) parts.push((Math.round(fps * 100) / 100) + " fps")
                                if (m.pixFmt) parts.push(String(m.pixFmt))
                                return parts.join(" · ")
                            }
                            color: theme.accentTextColor
                            font.pixelSize: 11; font.weight: Font.Medium
                        }

                        Label {
                            visible: convertPage.mediaInfo.hasAudio === true
                            text: {
                                const m = convertPage.mediaInfo || {}
                                let parts = [(i18n.locale, i18n.tr("convert.infoAudio")) + ": " + String(m.audioCodec || "").toUpperCase()]
                                const sr = Number(m.sampleRate || 0)
                                if (sr > 0) parts.push((sr / 1000.0).toFixed(1) + " kHz")
                                const ch = Number(m.channels || 0)
                                if (ch > 0) parts.push(ch + "ch")
                                return parts.join(" · ")
                            }
                            color: theme.mutedTextColor
                            font.pixelSize: 11
                        }
                    }
                }

                Rectangle {
                    id: videoViewport
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 14
                    color: (convertPage.inputPath.length > 0 && convertPage.mediaInfo.hasVideo) ? "#0E1015" : theme.subtleColor
                    border.width: 1; border.color: theme.borderColor
                    clip: true

                    onWidthChanged: if (convertPage.videoAutoFit) convertPage.videoZoom = convertPage.computeVideoFitScale(width, height)
                    onHeightChanged: if (convertPage.videoAutoFit) convertPage.videoZoom = convertPage.computeVideoFitScale(width, height)

                    ColumnLayout {
                        visible: convertPage.inputPath.length === 0
                        anchors.centerIn: parent
                        spacing: 10
                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 54; Layout.preferredHeight: 54; radius: 27
                            color: theme.accentSoftColor
                            FaIcon { anchors.centerIn: parent; name: "play-circle"; size: 22; color: theme.accentTextColor }
                        }
                        Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("convert.dropTitle")); color: theme.textColor; font.pixelSize: 15; font.weight: Font.DemiBold }
                        Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("convert.dropSubtitle")); color: theme.mutedTextColor; font.pixelSize: 12 }
                        PillButton { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 4; iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.browse")); onClicked: convertPage.browseInput() }
                    }

                    // Background Pan, Wheel-Zoom & Click-to-Play (z: 1 so interactive crop handles inside videoStage win when active!)
                    MouseArea {
                        anchors.fill: parent
                        z: 1
                        enabled: convertPage.inputPath.length > 0
                        cursorShape: convertPage.mediaInfo.hasVideo ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.PointingHandCursor
                        property real sx: 0; property real sy: 0; property real px0: 0; property real py0: 0; property bool dragged: false

                        onWheel: (wheel) => {
                            if (!convertPage.mediaInfo.hasVideo) return
                            convertPage.setVideoZoom(convertPage.videoZoom * (wheel.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15)))
                        }
                        onPressed: (m) => { sx = m.x; sy = m.y; px0 = convertPage.videoPanX; py0 = convertPage.videoPanY; dragged = false }
                        onPositionChanged: (m) => {
                            if (!pressed || !convertPage.mediaInfo.hasVideo) return
                            if (Math.abs(m.x - sx) > 4 || Math.abs(m.y - sy) > 4) dragged = true
                            if (dragged) { convertPage.videoPanX = px0 + (m.x - sx); convertPage.videoPanY = py0 + (m.y - sy) }
                        }
                        onReleased: { if (!dragged) convertPage.togglePlayback() }
                    }

                    // Bounded-FBO 60 FPS GPU Video Stage (Zoom + Flip in outer container, Rotate + FX + Crop in inner!)
                    Item {
                        id: videoStage
                        z: 2
                        visible: convertPage.inputPath.length > 0 && convertPage.mediaInfo.hasVideo
                        readonly property real rawW: Math.max(1, convertPage.previewSizeInfo.w || videoViewport.width)
                        readonly property real rawH: Math.max(1, convertPage.previewSizeInfo.h || videoViewport.height)
                        // Cap internal VideoOutput FBO at <= 1920px so zooming 4K to 800% NEVER reallocates or explodes GPU memory!
                        readonly property real baseScale: Math.min(1.0, 1920.0 / Math.max(1, rawW, rawH))
                        readonly property real baseW: Math.max(1, Math.round(rawW * baseScale))
                        readonly property real baseH: Math.max(1, Math.round(rawH * baseScale))
                        readonly property real zoomRatio: convertPage.videoZoom / baseScale

                        width: baseW
                        height: baseH
                        x: (videoViewport.width - width) / 2 + convertPage.videoPanX
                        y: (videoViewport.height - height) / 2 + convertPage.videoPanY

                        // Outer screen-space Flip + Zoom (applied AFTER inner rotation to match FFmpeg transpose -> hflip/vflip!)
                        transform: Scale {
                            origin.x: videoStage.width / 2
                            origin.y: videoStage.height / 2
                            xScale: videoStage.zoomRatio * ((!convertPage.bypassVisualFx && convertPage.vFlipH) ? -1 : 1)
                            yScale: videoStage.zoomRatio * ((!convertPage.bypassVisualFx && convertPage.vFlipV) ? -1 : 1)
                        }

                        Item {
                            id: videoInner
                            anchors.fill: parent
                            clip: true
                            rotation: convertPage.bypassVisualFx ? 0 : convertPage.vRotateDeg

                            Rectangle {
                                visible: convertPage.previewSizeInfo.resized && !convertPage.bypassVisualFx && convertPage.aspectMode === "pad"
                                anchors.fill: parent
                                color: convertPage.padColor
                            }

                            // Unified 60 FPS GPU Shader Video FX directly on VideoOutput (always-on bounded layer = instant updates even when paused!)
                            VideoOutput {
                                id: videoSurface
                                anchors.fill: parent
                                fillMode: (convertPage.previewSizeInfo.resized && !convertPage.bypassVisualFx)
                                          ? (convertPage.aspectMode === "pad"
                                             ? VideoOutput.PreserveAspectFit
                                             : (convertPage.aspectMode === "crop"
                                                ? VideoOutput.PreserveAspectCrop
                                                : VideoOutput.Stretch))
                                          : VideoOutput.Stretch
                                onSourceRectChanged: {
                                    if (sourceRect.width > 0 && sourceRect.height > 0) {
                                        convertPage.videoFrameReady = true
                                        if (convertPage.pendingFirstFrame) {
                                            convertPage.pendingFirstFrame = false
                                            firstFrameTimer.stop()
                                            mediaPlayer.pause()
                                        }
                                    }
                                }
                                layer.enabled: true
                                layer.smooth: true
                                layer.effect: ShaderEffect {
                                    fragmentShader: "qrc:/shaders/video_fx.frag.qsb"
                                    property real uBrightness: convertPage.bypassVisualFx ? 0.0 : (convertPage.vBrightness / 100.0)
                                    property real uContrast: convertPage.bypassVisualFx ? 1.0 : Math.max(0.1, 1.0 + convertPage.vContrast / 100.0)
                                    property real uSaturation: convertPage.bypassVisualFx ? 1.0 : Math.max(0.0, 1.0 + convertPage.vSaturation / 100.0)
                                    property real uFilterMode: convertPage.bypassVisualFx ? 0 : convertPage.vFilterModeInt
                                    property real uBlur: convertPage.bypassVisualFx ? 0.0 : convertPage.vBlurRadius
                                    property real uBlurMode: convertPage.vBlurAlgo === "gaussian" ? 0.0 : 1.0
                                    property real uSharpen: convertPage.bypassVisualFx ? 0.0 : (convertPage.vSharpen / 100.0)
                                    property size uTexelSize: Qt.size(1.0 / Math.max(1, videoStage.baseW), 1.0 / Math.max(1, videoStage.baseH))
                                }
                            }

                            // Instant Poster Frame shown immediately while a niche format compat proxy is building
                            Image {
                                visible: !convertPage.videoFrameReady && convertPage.posterImagePath.length > 0
                                anchors.fill: parent
                                source: convertPage.posterImagePath.length > 0 ? sysfetch.localPathToUrl(convertPage.posterImagePath) : ""
                                fillMode: Image.Stretch
                                smooth: true
                                cache: false
                                layer.enabled: visible
                                layer.smooth: true
                                layer.effect: ShaderEffect {
                                    fragmentShader: "qrc:/shaders/video_fx.frag.qsb"
                                    property real uBrightness: convertPage.bypassVisualFx ? 0.0 : (convertPage.vBrightness / 100.0)
                                    property real uContrast: convertPage.bypassVisualFx ? 1.0 : Math.max(0.1, 1.0 + convertPage.vContrast / 100.0)
                                    property real uSaturation: convertPage.bypassVisualFx ? 1.0 : Math.max(0.0, 1.0 + convertPage.vSaturation / 100.0)
                                    property real uFilterMode: convertPage.bypassVisualFx ? 0 : convertPage.vFilterModeInt
                                    property real uBlur: convertPage.bypassVisualFx ? 0.0 : convertPage.vBlurRadius
                                    property real uBlurMode: convertPage.vBlurAlgo === "gaussian" ? 0.0 : 1.0
                                    property real uSharpen: convertPage.bypassVisualFx ? 0.0 : (convertPage.vSharpen / 100.0)
                                    property size uTexelSize: Qt.size(1.0 / Math.max(1, videoStage.baseW), 1.0 / Math.max(1, videoStage.baseH))
                                }
                            }

                            // Interactive Real-Time Video Crop Box Overlay (dimmed mask + drag + 4 aspect-lockable handles!)
                            Item {
                                id: videoCropOverlay
                                readonly property int cw: parseInt(vCropW.text) || 0
                                readonly property int ch: parseInt(vCropH.text) || 0
                                readonly property int cx: parseInt(vCropX.text) || 0
                                readonly property int cy: parseInt(vCropY.text) || 0
                                readonly property real sw: Math.max(1, convertPage.sourceDispW)
                                readonly property real sh: Math.max(1, convertPage.sourceDispH)
                                readonly property bool editable: convertPage.inspectorTab === 3 && convertPage.studioMode === 0
                                visible: !convertPage.bypassVisualFx && cw > 0 && ch > 0
                                anchors.fill: parent

                                readonly property real rx: Math.max(0, Math.min(width, (cx / sw) * width))
                                readonly property real ry: Math.max(0, Math.min(height, (cy / sh) * height))
                                readonly property real rw: Math.max(4, Math.min(width - rx, (cw / sw) * width))
                                readonly property real rh: Math.max(4, Math.min(height - ry, (ch / sh) * height))
                                readonly property real invScale: 1.0 / Math.max(0.15, videoStage.zoomRatio)

                                function applyCropPx(nx, ny, nw, nh) {
                                    const maxW = Math.round(sw)
                                    const maxH = Math.round(sh)
                                    const cW = Math.max(16, Math.min(maxW, Math.round(nw)))
                                    const cH = Math.max(16, Math.min(maxH, Math.round(nh)))
                                    const cX = Math.max(0, Math.min(maxW - cW, Math.round(nx)))
                                    const cY = Math.max(0, Math.min(maxH - cH, Math.round(ny)))
                                    vCropX.text = String(cX)
                                    vCropY.text = String(cY)
                                    vCropW.text = String(cW)
                                    vCropH.text = String(cH)
                                    convertPage.hasUnsavedChanges = true
                                }

                                // Dimmed outer mask
                                Rectangle { x: 0; y: 0; width: parent.width; height: parent.ry; color: Qt.rgba(0, 0, 0, 0.58) }
                                Rectangle { x: 0; y: parent.ry + parent.rh; width: parent.width; height: Math.max(0, parent.height - parent.ry - parent.rh); color: Qt.rgba(0, 0, 0, 0.58) }
                                Rectangle { x: 0; y: parent.ry; width: parent.rx; height: parent.rh; color: Qt.rgba(0, 0, 0, 0.58) }
                                Rectangle { x: parent.rx + parent.rw; y: parent.ry; width: Math.max(0, parent.width - parent.rx - parent.rw); height: parent.rh; color: Qt.rgba(0, 0, 0, 0.58) }

                                // Crop border + rule-of-thirds + draggable body
                                Rectangle {
                                    x: parent.rx; y: parent.ry; width: parent.rw; height: parent.rh
                                    color: "transparent"
                                    border.width: Math.max(1, 2 * videoCropOverlay.invScale)
                                    border.color: theme.color

                                    Rectangle { x: parent.width / 3; y: 0; width: Math.max(1, videoCropOverlay.invScale); height: parent.height; color: Qt.rgba(1, 1, 1, 0.30) }
                                    Rectangle { x: parent.width * 2 / 3; y: 0; width: Math.max(1, videoCropOverlay.invScale); height: parent.height; color: Qt.rgba(1, 1, 1, 0.30) }
                                    Rectangle { x: 0; y: parent.height / 3; width: parent.width; height: Math.max(1, videoCropOverlay.invScale); color: Qt.rgba(1, 1, 1, 0.30) }
                                    Rectangle { x: 0; y: parent.height * 2 / 3; width: parent.width; height: Math.max(1, videoCropOverlay.invScale); color: Qt.rgba(1, 1, 1, 0.30) }

                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: videoCropOverlay.editable
                                        cursorShape: Qt.SizeAllCursor
                                        property real startX: 0; property real startY: 0
                                        property real initCx: 0; property real initCy: 0
                                        onPressed: (m) => {
                                            const p = mapToItem(videoCropOverlay, m.x, m.y)
                                            startX = p.x; startY = p.y
                                            initCx = videoCropOverlay.cx; initCy = videoCropOverlay.cy
                                        }
                                        onPositionChanged: (m) => {
                                            if (!pressed) return
                                            const p = mapToItem(videoCropOverlay, m.x, m.y)
                                            const dxPx = ((p.x - startX) / videoCropOverlay.width) * videoCropOverlay.sw
                                            const dyPx = ((p.y - startY) / videoCropOverlay.height) * videoCropOverlay.sh
                                            videoCropOverlay.applyCropPx(initCx + dxPx, initCy + dyPx, videoCropOverlay.cw, videoCropOverlay.ch)
                                        }
                                    }
                                }

                                // 4 Corner Resize Handles (hold Ctrl / Shift / Alt to lock current aspect ratio)
                                Repeater {
                                    model: [
                                        { id: "tl", cx: 0, cy: 0, cur: Qt.SizeFDiagCursor },
                                        { id: "tr", cx: 1, cy: 0, cur: Qt.SizeBDiagCursor },
                                        { id: "bl", cx: 0, cy: 1, cur: Qt.SizeBDiagCursor },
                                        { id: "br", cx: 1, cy: 1, cur: Qt.SizeFDiagCursor }
                                    ]
                                    delegate: Rectangle {
                                        visible: videoCropOverlay.editable
                                        readonly property real hSz: Math.max(10, 14 * videoCropOverlay.invScale)
                                        width: hSz; height: hSz; radius: hSz / 2
                                        color: theme.color
                                        border.width: Math.max(1, 2 * videoCropOverlay.invScale)
                                        border.color: "#FFFFFF"
                                        x: videoCropOverlay.rx + modelData.cx * videoCropOverlay.rw - width / 2
                                        y: videoCropOverlay.ry + modelData.cy * videoCropOverlay.rh - height / 2

                                        MouseArea {
                                            anchors.fill: parent
                                            anchors.margins: -4 * videoCropOverlay.invScale
                                            cursorShape: modelData.cur
                                            property real startX: 0; property real startY: 0
                                            property real iX: 0; property real iY: 0; property real iW: 0; property real iH: 0
                                            property real iRatio: 1.0
                                            onPressed: (m) => {
                                                const p = mapToItem(videoCropOverlay, m.x, m.y)
                                                startX = p.x; startY = p.y
                                                iX = videoCropOverlay.cx; iY = videoCropOverlay.cy
                                                iW = videoCropOverlay.cw; iH = videoCropOverlay.ch
                                                iRatio = iH > 0 ? (iW / iH) : 1.0
                                            }
                                            onPositionChanged: (m) => {
                                                if (!pressed) return
                                                const p = mapToItem(videoCropOverlay, m.x, m.y)
                                                const dx = ((p.x - startX) / videoCropOverlay.width) * videoCropOverlay.sw
                                                const dy = ((p.y - startY) / videoCropOverlay.height) * videoCropOverlay.sh
                                                const lockAspect = (m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.AltModifier)) !== 0
                                                let nx = iX, ny = iY, nw = iW, nh = iH
                                                if (modelData.id === "br") {
                                                    nw = Math.max(16, Math.min(videoCropOverlay.sw - iX, iW + dx))
                                                    nh = lockAspect ? (nw / iRatio) : Math.max(16, Math.min(videoCropOverlay.sh - iY, iH + dy))
                                                    if (lockAspect && iY + nh > videoCropOverlay.sh) { nh = videoCropOverlay.sh - iY; nw = nh * iRatio }
                                                } else if (modelData.id === "tl") {
                                                    nw = Math.max(16, Math.min(iX + iW, iW - dx))
                                                    nh = lockAspect ? (nw / iRatio) : Math.max(16, Math.min(iY + iH, iH - dy))
                                                    if (lockAspect && nh > iY + iH) { nh = iY + iH; nw = nh * iRatio }
                                                    nx = iX + iW - nw; ny = iY + iH - nh
                                                } else if (modelData.id === "tr") {
                                                    nw = Math.max(16, Math.min(videoCropOverlay.sw - iX, iW + dx))
                                                    nh = lockAspect ? (nw / iRatio) : Math.max(16, Math.min(iY + iH, iH - dy))
                                                    if (lockAspect && nh > iY + iH) { nh = iY + iH; nw = nh * iRatio }
                                                    ny = iY + iH - nh
                                                } else if (modelData.id === "bl") {
                                                    nw = Math.max(16, Math.min(iX + iW, iW - dx))
                                                    nh = lockAspect ? (nw / iRatio) : Math.max(16, Math.min(videoCropOverlay.sh - iY, iH + dy))
                                                    if (lockAspect && iY + nh > videoCropOverlay.sh) { nh = videoCropOverlay.sh - iY; nw = nh * iRatio }
                                                    nx = iX + iW - nw
                                                }
                                                videoCropOverlay.applyCropPx(nx, ny, nw, nh)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        // Burn-in subtitle preview: QML approximations of libass.
                        // Main + optional secondary (bilingual) cue layers; text comes
                        // from the per-track cue cache (no ffmpeg on playhead ticks).
                        SubtitleCueOverlay {
                            id: subtitlePreviewOverlay
                            objectName: "subtitlePreviewOverlay"
                            anchors.fill: parent
                            z: 3
                            text: convertPage.subtitlePreviewText
                            style: convertPage.subtitlePreviewStyle
                            scaleFactor: Math.max(0.35, Math.min(4.0, height / 288.0))
                            visible: convertPage.subtitleBurnMode && text.length > 0
                                     && convertPage.inputPath.length > 0
                        }

                        SubtitleCueOverlay {
                            id: subtitlePreviewSubOverlay
                            objectName: "subtitlePreviewSubOverlay"
                            anchors.fill: parent
                            z: 3
                            text: convertPage.subtitlePreviewSubText
                            style: convertPage.subtitlePreviewSubStyle
                            scaleFactor: subtitlePreviewOverlay.scaleFactor
                            stackOffsetPx: (subtitlePreviewOverlay.visible
                                            && subtitlePreviewOverlay.verticalKind === "bottom"
                                            && verticalKind === "bottom")
                                           ? Math.max(0, (subtitlePreviewOverlay.verticalMargin
                                                          + subtitlePreviewOverlay.cueHeightPx
                                                          + 2 * scaleFactor) - verticalMargin)
                                           : 0
                            visible: convertPage.subtitleBurnMode && text.length > 0
                                     && convertPage.inputPath.length > 0
                        }
                    }

                    ColumnLayout {
                        visible: convertPage.inputPath.length > 0 && !convertPage.mediaInfo.hasVideo
                        z: 2
                        anchors.centerIn: parent
                        spacing: 10
                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 72; Layout.preferredHeight: 72; radius: 20
                            color: theme.accentSoftColor; border.width: 1; border.color: theme.accentBorderColor
                            FaIcon { anchors.centerIn: parent; name: "music"; size: 28; color: theme.accentTextColor }
                        }
                        Label { Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: 320; text: sysfetch.fileName(convertPage.inputPath); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideMiddle }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: (convertPage.mediaInfo.audioCodec || "").toUpperCase()
                                  + (convertPage.mediaInfo.sampleRate ? (" · " + convertPage.mediaInfo.sampleRate + " Hz") : "")
                                  + (convertPage.mediaInfo.channels ? (" · " + convertPage.mediaInfo.channels + "ch") : "")
                            color: theme.mutedTextColor; font.pixelSize: 12
                        }
                    }

                    // Unified Non-Intrusive Preview Status Pill (Top-Left: Compat Proxy / Live Mix / Reverse Clip)
                    Rectangle {
                        visible: ffmpeg.compatProxyBusy || convertPage.compatProxyPath.length > 0 ||
                                 convertPage.showingReversePreview || ffmpeg.previewBusy ||
                                 (convertPage.audioMixActive && ffmpeg.liveMixActive)
                        z: 30
                        anchors.top: parent.top; anchors.left: parent.left; anchors.margins: 10
                        height: 34; width: fxBannerRow.implicitWidth + 18; radius: 17
                        color: theme.surfaceColor
                        border.width: 1; border.color: theme.accentBorderColor

                        RowLayout {
                            id: fxBannerRow
                            anchors.centerIn: parent; spacing: 8
                            FaIcon {
                                name: (ffmpeg.compatProxyBusy || ffmpeg.previewBusy) ? "sync"
                                      : convertPage.showingReversePreview ? "history"
                                      : (convertPage.audioMixActive && ffmpeg.liveMixActive) ? "sliders-h" : "check-circle"
                                size: 12; color: theme.accentTextColor
                            }
                            Label {
                                text: ffmpeg.compatProxyBusy
                                      ? ((i18n.locale, i18n.tr("convert.compatProxyBuilding")) + (ffmpeg.compatProxyProgress > 0.01 ? (" " + Math.round(ffmpeg.compatProxyProgress * 100) + "%") : ""))
                                      : ffmpeg.previewBusy
                                        ? (i18n.locale, i18n.tr("convert.previewRendering"))
                                        : convertPage.showingReversePreview
                                          ? (i18n.locale, i18n.tr("convert.reversePreviewActive"))
                                          : (convertPage.audioMixActive && ffmpeg.liveMixActive)
                                            ? (i18n.locale, i18n.tr("convert.liveMixBadge"))
                                            : (i18n.locale, i18n.tr("convert.compatProxyActive"))
                                color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
                            }
                            PillButton {
                                visible: convertPage.showingReversePreview && !ffmpeg.previewBusy
                                text: (i18n.locale, i18n.tr("convert.backToSource"))
                                verticalPadding: 3; horizontalPadding: 8
                                onClicked: convertPage.exitReversePreview()
                            }
                        }
                    }

                    // Elevated Original Video Toggle + Zoom & Reset Bar (Top-Right, always clickable above MouseArea!)
                    Rectangle {
                        visible: convertPage.inputPath.length > 0
                        z: 30
                        anchors.top: parent.top; anchors.right: parent.right; anchors.margins: 10
                        height: 36; width: vZoomRow.implicitWidth + 12; radius: 18
                        color: theme.surfaceColor
                        border.width: 1; border.color: theme.borderColor

                        RowLayout {
                            id: vZoomRow
                            anchors.centerIn: parent; spacing: 4
                            PillButton {
                                iconName: "eye"
                                text: (i18n.locale, i18n.tr("convert.showOriginal"))
                                active: convertPage.showOriginalVideo
                                verticalPadding: 4; horizontalPadding: 9
                                onClicked: {
                                    if (convertPage.showingReversePreview) convertPage.exitReversePreview()
                                    convertPage.showOriginalVideo = !convertPage.showOriginalVideo
                                }
                            }
                            Rectangle {
                                visible: convertPage.mediaInfo.hasVideo === true
                                Layout.preferredWidth: 1
                                Layout.preferredHeight: 16
                                Layout.leftMargin: 2; Layout.rightMargin: 2
                                color: theme.borderColor
                            }
                            PillButton { visible: convertPage.mediaInfo.hasVideo === true; iconName: "search-minus"; verticalPadding: 4; horizontalPadding: 8; onClicked: convertPage.setVideoZoom(convertPage.videoZoom / 1.25) }
                            PillButton {
                                visible: convertPage.mediaInfo.hasVideo === true
                                text: Math.round(convertPage.videoZoom * 100) + "%"
                                active: Math.abs(convertPage.videoZoom - 1.0) < 0.01
                                verticalPadding: 4; horizontalPadding: 8
                                onClicked: { convertPage.setVideoZoom(1.0); convertPage.videoPanX = 0; convertPage.videoPanY = 0 }
                            }
                            PillButton { visible: convertPage.mediaInfo.hasVideo === true; iconName: "search-plus"; verticalPadding: 4; horizontalPadding: 8; onClicked: convertPage.setVideoZoom(convertPage.videoZoom * 1.25) }
                            PillButton {
                                visible: convertPage.mediaInfo.hasVideo === true
                                iconName: "compress"
                                active: convertPage.videoAutoFit && convertPage.videoPanX === 0 && convertPage.videoPanY === 0
                                verticalPadding: 4; horizontalPadding: 8
                                onClicked: convertPage.resetVideoView()
                            }
                        }
                    }
                }

                // Transport + Clean Single-Range Trim Bar + Live Mix A/B Toggle
                Card {
                    Layout.fillWidth: true
                    visible: convertPage.inputPath.length > 0
                    contentPadding: 12; contentSpacing: 10

                    RowLayout {
                        Layout.fillWidth: true; spacing: 10
                        PillButton {
                            primary: true; horizontalPadding: 12; verticalPadding: 6
                            enabled: !ffmpeg.compatProxyBusy
                            iconName: mediaPlayer.playbackState === MediaPlayer.PlayingState ? "pause" : "play"
                            onClicked: convertPage.togglePlayback()
                        }
                        Label {
                            text: ffmpeg.formatTime((seekSlider.pressed ? (seekSlider.value * convertPage.playerDurMs) : mediaPlayer.position) / 1000.0)
                            color: theme.textColor; font.family: "monospace"; font.pixelSize: 12
                        }
                        AppSlider {
                            id: seekSlider; Layout.fillWidth: true; from: 0; to: 1
                            enabled: !ffmpeg.compatProxyBusy && convertPage.playerDurMs > 0
                            onMoved: convertPage.seekToMs(value * convertPage.playerDurMs, false)
                            onPressedChanged: {
                                if (!pressed && convertPage.playerDurMs > 0) {
                                    convertPage.seekToMs(value * convertPage.playerDurMs, true)
                                }
                            }
                        }
                        Label { text: ffmpeg.formatTime(convertPage.playerDurMs / 1000.0); color: theme.mutedTextColor; font.family: "monospace"; font.pixelSize: 12 }
                        PillButton { horizontalPadding: 9; verticalPadding: 6; iconName: convertPage.previewMuted ? "volume-mute" : "volume-up"; onClicked: convertPage.previewMuted = !convertPage.previewMuted }
                        AppSlider {
                            id: previewVolSlider; Layout.preferredWidth: 68; from: 0; to: 1; value: 0.8
                            onValueChanged: ffmpeg.setLiveMixVolume(convertPage.effectiveMixOutVolume())
                        }
                    }

                    // Clean Single-Range Visual Timeline (supports click AND smooth drag scrubbing!)
                    Rectangle {
                        id: visualTimeline
                        visible: !convertPage.showingReversePreview
                        Layout.fillWidth: true
                        Layout.preferredHeight: 20
                        radius: 6
                        color: theme.subtleColor
                        border.width: 1; border.color: theme.borderColor
                        clip: true

                        readonly property double totalDur: Math.max(0.1, convertPage.playerDurMs / 1000.0)

                        Rectangle {
                            visible: convertPage.startSec > 0 || convertPage.endSec > 0
                            x: (convertPage.startSec / visualTimeline.totalDur) * parent.width
                            width: Math.max(4, (((convertPage.endSec > convertPage.startSec ? convertPage.endSec : visualTimeline.totalDur) - convertPage.startSec) / visualTimeline.totalDur) * parent.width)
                            height: parent.height
                            color: theme.accentSoftColor
                            border.width: 1; border.color: theme.accentTextColor
                        }

                        Rectangle {
                            width: 2; height: parent.height
                            color: theme.accentTextColor
                            x: Math.max(0, Math.min(parent.width - 2, ((mediaPlayer.position / 1000.0) / visualTimeline.totalDur) * parent.width))
                        }

                        MouseArea {
                            anchors.fill: parent
                            enabled: !ffmpeg.compatProxyBusy && convertPage.playerDurMs > 0
                            cursorShape: Qt.PointingHandCursor
                            function scrubAt(mx, immediate) {
                                const ratio = Math.max(0.0, Math.min(1.0, mx / Math.max(1, width)))
                                seekSlider.value = ratio
                                convertPage.seekToMs(ratio * convertPage.playerDurMs, immediate)
                            }
                            onPressed: (m) => scrubAt(m.x, true)
                            onPositionChanged: (m) => { if (pressed) scrubAt(m.x, false) }
                            onReleased: (m) => scrubAt(m.x, true)
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true; spacing: 6
                        PillButton { visible: !convertPage.showingReversePreview; horizontalPadding: 9; verticalPadding: 5; iconName: "step-backward"; text: (i18n.locale, i18n.tr("convert.setStart")); onClicked: { convertPage.startSec = Number((mediaPlayer.position / 1000.0).toFixed(2)); convertPage.hasUnsavedChanges = true } }
                        PillButton { visible: !convertPage.showingReversePreview; horizontalPadding: 9; verticalPadding: 5; iconName: "step-forward"; text: (i18n.locale, i18n.tr("convert.setEnd")); onClicked: { convertPage.endSec = Number((mediaPlayer.position / 1000.0).toFixed(2)); convertPage.hasUnsavedChanges = true } }
                        PillButton {
                            visible: !convertPage.showingReversePreview && (convertPage.startSec > 0 || convertPage.endSec > 0)
                            horizontalPadding: 9; verticalPadding: 5; iconName: "undo"; text: (i18n.locale, i18n.tr("convert.clearTrim"))
                            onClicked: { convertPage.startSec = 0; convertPage.endSec = 0 }
                        }
                        Item { Layout.fillWidth: true }
                        // Reverse Preview Clip button (only shown when non-streamable Reverse is enabled)
                        PillButton {
                            visible: convertPage.studioMode === 0 && (convertPage.reverseVideo || convertPage.reverseAudio || convertPage.showingReversePreview)
                            active: convertPage.showingReversePreview
                            enabled: !ffmpeg.previewBusy
                            horizontalPadding: 10; verticalPadding: 5
                            iconName: convertPage.showingReversePreview ? "undo" : "history"
                            text: ffmpeg.previewBusy
                                  ? (i18n.locale, i18n.tr("convert.previewRendering"))
                                  : (convertPage.showingReversePreview ? (i18n.locale, i18n.tr("convert.backToSource")) : (i18n.locale, i18n.tr("convert.previewReverse")))
                            onClicked: {
                                if (convertPage.showingReversePreview) convertPage.exitReversePreview()
                                else convertPage.renderReversePreview()
                            }
                        }
                        PillButton {
                            visible: convertPage.mediaInfo.hasVideo && !convertPage.showingReversePreview && !convertPage.batchMode
                            active: convertPage.studioMode === 1
                            horizontalPadding: 9; verticalPadding: 5; iconName: "camera"; text: (i18n.locale, i18n.tr("convert.captureFrame"))
                            onClicked: { convertPage.frameTimestampSec = Number((mediaPlayer.position / 1000.0).toFixed(2)); convertPage.batchFrameMode = false; convertPage.studioMode = 1; convertPage.updateOutputSuggestion() }
                        }
                    }
                }

                // Technical Probe Info Strip
                RowLayout {
                    Layout.fillWidth: true
                    visible: convertPage.mediaInfo.valid === true
                    spacing: 12
                    Label { Layout.fillWidth: true; text: sysfetch.fileName(convertPage.inputPath); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold; elide: Text.ElideMiddle }
                    Label { visible: convertPage.mediaInfo.hasVideo; text: (convertPage.mediaInfo.width || 0) + "×" + (convertPage.mediaInfo.height || 0) + (convertPage.mediaInfo.fps ? (" · " + Number(convertPage.mediaInfo.fps).toFixed(2) + "fps") : ""); color: theme.mutedTextColor; font.pixelSize: 11 }
                    Label { visible: (convertPage.mediaInfo.videoCodec || "").length > 0; text: "V: " + convertPage.mediaInfo.videoCodec; color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium }
                    Label { visible: (convertPage.mediaInfo.audioCodec || "").length > 0; text: "A: " + convertPage.mediaInfo.audioCodec; color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium }
                }

                // Batch File Strip (shown automatically when >= 2 media files are loaded)
                BatchFileStrip {
                    visible: convertPage.batchMode
                    Layout.fillWidth: true
                    items: convertPage.batchMeta.items
                    activeIndex: convertPage.batchActiveIndex
                    outputDir: convertPage.batchMediaOutputDir
                    skippedCount: convertPage.batchMeta.skipped
                    onSelectItem: (idx) => convertPage.previewBatchItem(idx)
                    onRemoveItem: (idx) => convertPage.removeBatchItem(idx)
                    onAddFilesRequested: convertPage.browseInput(true)
                    onClearAllRequested: convertPage.clearLoadedFile()
                    onBrowseOutputDirRequested: {
                        const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr("batch.selectOutputDir")))
                        if (folder && folder.length > 0) convertPage.batchMediaOutputDir = folder
                    }
                    onResetOutputDirRequested: convertPage.batchMediaOutputDir = ""
                }
            }
        }

        Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

        // RIGHT: 4-Tab Pro Media Inspector
        Rectangle {
            Layout.preferredWidth: 364
            Layout.fillHeight: true
            color: theme.surfaceColor

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Flow {
                    visible: convertPage.studioMode === 0
                    Layout.fillWidth: true
                    Layout.margins: 12
                    spacing: 6
                    PillButton { horizontalPadding: 9; verticalPadding: 5; iconName: "video"; text: (i18n.locale, i18n.tr("convert.tab.video")); active: convertPage.inspectorTab === 0; onClicked: convertPage.inspectorTab = 0 }
                    PillButton { horizontalPadding: 9; verticalPadding: 5; iconName: "volume-up"; text: (i18n.locale, i18n.tr("convert.tab.audio")); active: convertPage.inspectorTab === 1; onClicked: convertPage.inspectorTab = 1 }
                    PillButton { horizontalPadding: 9; verticalPadding: 5; iconName: "sliders-h"; text: (i18n.locale, i18n.tr("convert.tab.mix")); active: convertPage.inspectorTab === 2; onClicked: convertPage.inspectorTab = 2 }
                    PillButton { horizontalPadding: 9; verticalPadding: 5; iconName: "swatchbook"; enabled: convertPage.allowVideoFx; text: (i18n.locale, i18n.tr("convert.tab.fx")); active: convertPage.inspectorTab === 3; onClicked: convertPage.inspectorTab = 3 }
                    PillButton { horizontalPadding: 9; verticalPadding: 5; iconName: "cut"; enabled: !convertPage.batchMode; text: (i18n.locale, i18n.tr("convert.tab.output")); active: convertPage.inspectorTab === 4; onClicked: convertPage.inspectorTab = 4 }
                }

                Rectangle { visible: convertPage.studioMode === 0; Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

                ScrollView {
                    id: inspectorScroll
                    objectName: "inspectorScroll"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    clip: true

                    ColumnLayout {
                        width: inspectorScroll.availableWidth
                        spacing: 14
                        Item { Layout.preferredHeight: 2 }

                        // ================= MODE 0: TRANSCODE =================
                        ColumnLayout {
                            visible: convertPage.studioMode === 0
                            opacity: visible ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                            Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                            spacing: 14

                            // Output container picker: only the media tabs (Video/Audio)
                            // own the output format, so the other panels stay compact.
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 5
                                visible: convertPage.containerPickerVisible
                                onVisibleChanged: if (!visible) containerPopup.close()
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("convert.outputFormat")); color: theme.mutedTextColor; font.pixelSize: 12; font.weight: Font.Medium }
                                    Item { Layout.fillWidth: true }
                                    Label { visible: ffmpeg.isAudioOnlyContainer(convertPage.currentContainer()); text: (i18n.locale, i18n.tr("convert.audioOnlyTag")); color: theme.accentTextColor; font.pixelSize: 11 }
                                }
                                // Two-Column Container Selector (Video | Audio, ordered by popularity)
                                Rectangle {
                                    id: containerTrigger
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 36
                                    radius: 9
                                    color: containerPopup.visible
                                           ? theme.surfaceColor
                                           : containerTriggerHover.hovered
                                             ? theme.surfaceHoverColor
                                             : theme.inputColor
                                    border.width: containerPopup.visible ? 1.5 : 1
                                    border.color: containerPopup.visible
                                                  ? theme.accentTextColor
                                                  : containerTriggerHover.hovered
                                                    ? theme.accentBorderColor
                                                    : theme.borderColor

                                    Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                    Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

                                    HoverHandler { id: containerTriggerHover; cursorShape: Qt.PointingHandCursor }
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            if (containerPopup.opened || containerPopup.visible) {
                                                containerPopup.close()
                                            } else if (Date.now() - containerPopup.lastHideMs > 250) {
                                                containerPopup.open()
                                            }
                                        }
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 14; anchors.rightMargin: 11
                                        spacing: 8

                                        Label {
                                            text: convertPage.currentContainer().toUpperCase()
                                            color: theme.textColor
                                            font.pixelSize: 13; font.weight: Font.DemiBold
                                        }
                                        Label {
                                            text: ffmpeg.isAudioOnlyContainer(convertPage.currentContainer())
                                                  ? (i18n.locale, i18n.tr("convert.containerAudio"))
                                                  : (i18n.locale, i18n.tr("convert.containerVideo"))
                                            color: theme.mutedTextColor
                                            font.pixelSize: 11
                                        }
                                        Item { Layout.fillWidth: true }
                                        FaIcon {
                                            name: "chevron-down"
                                            size: 11
                                            color: (containerPopup.visible || containerTriggerHover.hovered) ? theme.accentTextColor : theme.mutedTextColor
                                            rotation: containerPopup.visible ? 180 : 0
                                            Behavior on rotation { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
                                        }
                                    }

                                    Popup {
                                        id: containerPopup
                                        property double lastHideMs: 0
                                        y: containerTrigger.height + 5
                                        width: Math.max(containerTrigger.width, 300)
                                        height: 310
                                        topMargin: 8; bottomMargin: 8
                                        padding: 8
                                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                                        onAboutToHide: lastHideMs = Date.now()

                                        enter: Transition {
                                            ParallelAnimation {
                                                NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
                                                NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
                                            }
                                        }
                                        exit: Transition {
                                            ParallelAnimation {
                                                NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 110; easing.type: Easing.InCubic }
                                                NumberAnimation { property: "scale"; from: 1.0; to: 0.97; duration: 110; easing.type: Easing.InCubic }
                                            }
                                        }

                                        background: Rectangle {
                                            radius: 12
                                            color: theme.surfaceColor
                                            border.width: 1
                                            border.color: theme.borderColor
                                        }

                                        RowLayout {
                                            anchors.fill: parent
                                            spacing: 8

                                            // Left Column: Video Containers
                                            ColumnLayout {
                                                Layout.fillWidth: true; Layout.fillHeight: true
                                                spacing: 6
                                                Label {
                                                    Layout.leftMargin: 6
                                                    text: (i18n.locale, i18n.tr("convert.containerVideo"))
                                                    color: theme.mutedTextColor
                                                    font.pixelSize: 11; font.weight: Font.DemiBold
                                                }
                                                ListView {
                                                    id: videoContList
                                                    Layout.fillWidth: true; Layout.fillHeight: true
                                                    clip: true
                                                    interactive: false
                                                    boundsBehavior: Flickable.StopAtBounds
                                                    spacing: 2
                                                    model: convertPage.videoContainers
                                                    ScrollBar.vertical: ScrollBar {
                                                        policy: videoContList.contentHeight > videoContList.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                                                        interactive: true
                                                        width: 6
                                                    }
                                                    WheelHandler {
                                                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                                        onWheel: (event) => {
                                                            const minY = videoContList.originY
                                                            const maxY = minY + Math.max(0, videoContList.contentHeight - videoContList.height)
                                                            if (maxY > minY) {
                                                                const delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y : (event.angleDelta.y / 120.0) * 64
                                                                videoContList.contentY = Math.max(minY, Math.min(maxY, videoContList.contentY - delta))
                                                            }
                                                            event.accepted = true
                                                        }
                                                    }
                                                    delegate: Rectangle {
                                                        required property string modelData
                                                        readonly property bool isSel: convertPage.selectedContainer === modelData
                                                        readonly property bool uncommonCont: ffmpeg.isUncommonContainer(modelData)
                                                        readonly property int badgeWidth: uncommonCont ? Math.max(30, vContBadgeText.implicitWidth + 6) : 0
                                                        width: videoContList.width - 8
                                                        height: 30; radius: 7
                                                        color: vDelHover.hovered
                                                               ? theme.surfaceHoverColor
                                                               : isSel ? theme.accentSoftColor : "transparent"
                                                        HoverHandler { id: vDelHover; cursorShape: Qt.PointingHandCursor }
                                                        MouseArea {
                                                            anchors.fill: parent
                                                            onClicked: {
                                                                convertPage.selectContainer(modelData, true)
                                                                containerPopup.close()
                                                            }
                                                        }
                                                        Rectangle {
                                                            visible: parent.isSel
                                                            width: 3; height: 14; radius: 1.5
                                                            color: theme.accentTextColor
                                                            anchors.left: parent.left; anchors.leftMargin: 4
                                                            anchors.verticalCenter: parent.verticalCenter
                                                        }
                                                        Label {
                                                            anchors.fill: parent; anchors.leftMargin: 13
                                                            anchors.rightMargin: parent.uncommonCont ? parent.badgeWidth + 12 : 8
                                                            verticalAlignment: Text.AlignVCenter
                                                            text: parent.modelData.toUpperCase()
                                                            color: parent.isSel ? theme.accentTextColor : theme.textColor
                                                            font.pixelSize: 12
                                                            font.weight: parent.isSel ? Font.DemiBold : Font.Normal
                                                            elide: Text.ElideRight
                                                        }
                                                        Rectangle {
                                                            id: vContBadge
                                                            visible: parent.uncommonCont
                                                            anchors.right: parent.right; anchors.rightMargin: 6
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            width: parent.badgeWidth
                                                            height: 14; radius: 3
                                                            color: theme.accentSoftColor
                                                            border.width: 1; border.color: theme.accentBorderColor

                                                            readonly property string reasonText: {
                                                                void i18n.locale
                                                                return parent.uncommonCont
                                                                       ? i18n.tr(UncommonReason.containerReason(parent.modelData))
                                                                       : ""
                                                            }

                                                            Text {
                                                                id: vContBadgeText
                                                                anchors.centerIn: parent
                                                                text: i18n.tr("common.notRecommendedShort")
                                                                color: theme.accentTextColor
                                                                font.pixelSize: 8; font.weight: Font.DemiBold
                                                            }

                                                            HoverHandler { id: vContBadgeHover; cursorShape: Qt.WhatHandCursor }
                                                            HelpToolTip { visible: vContBadgeHover.hovered; text: vContBadge.reasonText }
                                                        }
                                                    }
                                                }
                                            }

                                            Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

                                            // Right Column: Audio Containers
                                            ColumnLayout {
                                                Layout.fillWidth: true; Layout.fillHeight: true
                                                spacing: 6
                                                Label {
                                                    Layout.leftMargin: 6
                                                    text: (i18n.locale, i18n.tr("convert.containerAudio"))
                                                    color: theme.mutedTextColor
                                                    font.pixelSize: 11; font.weight: Font.DemiBold
                                                }
                                                ListView {
                                                    id: audioContList
                                                    Layout.fillWidth: true; Layout.fillHeight: true
                                                    clip: true
                                                    interactive: false
                                                    boundsBehavior: Flickable.StopAtBounds
                                                    spacing: 2
                                                    model: convertPage.audioContainers
                                                    ScrollBar.vertical: ScrollBar {
                                                        policy: audioContList.contentHeight > audioContList.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                                                        interactive: true
                                                        width: 6
                                                    }
                                                    WheelHandler {
                                                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                                        onWheel: (event) => {
                                                            const minY = audioContList.originY
                                                            const maxY = minY + Math.max(0, audioContList.contentHeight - audioContList.height)
                                                            if (maxY > minY) {
                                                                const delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y : (event.angleDelta.y / 120.0) * 64
                                                                audioContList.contentY = Math.max(minY, Math.min(maxY, audioContList.contentY - delta))
                                                            }
                                                            event.accepted = true
                                                        }
                                                    }
                                                    delegate: Rectangle {
                                                        required property string modelData
                                                        readonly property bool isSel: convertPage.selectedContainer === modelData
                                                        readonly property bool uncommonCont: ffmpeg.isUncommonContainer(modelData)
                                                        readonly property int badgeWidth: uncommonCont ? Math.max(30, aContBadgeText.implicitWidth + 6) : 0
                                                        width: audioContList.width - 8
                                                        height: 30; radius: 7
                                                        color: aDelHover.hovered
                                                               ? theme.surfaceHoverColor
                                                               : isSel ? theme.accentSoftColor : "transparent"
                                                        HoverHandler { id: aDelHover; cursorShape: Qt.PointingHandCursor }
                                                        MouseArea {
                                                            anchors.fill: parent
                                                            onClicked: {
                                                                convertPage.selectContainer(modelData, true)
                                                                containerPopup.close()
                                                            }
                                                        }
                                                        Rectangle {
                                                            visible: parent.isSel
                                                            width: 3; height: 14; radius: 1.5
                                                            color: theme.accentTextColor
                                                            anchors.left: parent.left; anchors.leftMargin: 4
                                                            anchors.verticalCenter: parent.verticalCenter
                                                        }
                                                        Label {
                                                            anchors.fill: parent; anchors.leftMargin: 13
                                                            anchors.rightMargin: parent.uncommonCont ? parent.badgeWidth + 12 : 8
                                                            verticalAlignment: Text.AlignVCenter
                                                            text: parent.modelData.toUpperCase()
                                                            color: parent.isSel ? theme.accentTextColor : theme.textColor
                                                            font.pixelSize: 12
                                                            font.weight: parent.isSel ? Font.DemiBold : Font.Normal
                                                            elide: Text.ElideRight
                                                        }
                                                        Rectangle {
                                                            id: aContBadge
                                                            visible: parent.uncommonCont
                                                            anchors.right: parent.right; anchors.rightMargin: 6
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            width: parent.badgeWidth
                                                            height: 14; radius: 3
                                                            color: theme.accentSoftColor
                                                            border.width: 1; border.color: theme.accentBorderColor

                                                            readonly property string reasonText: {
                                                                void i18n.locale
                                                                return parent.uncommonCont
                                                                       ? i18n.tr(UncommonReason.containerReason(parent.modelData))
                                                                       : ""
                                                            }

                                                            Text {
                                                                id: aContBadgeText
                                                                anchors.centerIn: parent
                                                                text: i18n.tr("common.notRecommendedShort")
                                                                color: theme.accentTextColor
                                                                font.pixelSize: 8; font.weight: Font.DemiBold
                                                            }

                                                            HoverHandler { id: aContBadgeHover; cursorShape: Qt.WhatHandCursor }
                                                            HelpToolTip { visible: aContBadgeHover.hovered; text: aContBadge.reasonText }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // --- Sub-tab 0: Video & Hardware Accel ---
                            ColumnLayout {
                                visible: convertPage.inspectorTab === 0
                                opacity: visible ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                Layout.fillWidth: true; spacing: 12

                                // Hardware Decode Toggle (Hardware Encoding is chosen directly in the Video Encoder dropdown below!)
                                Card {
                                    objectName: "hwDecodeCard"
                                    Layout.fillWidth: true
                                    // Audio-only sources have no picture stream to decode, so the
                                    // whole hardware-decode block is hidden for them.
                                    visible: !ffmpeg.isAudioOnlyContainer(convertPage.currentContainer()) &&
                                             convertPage.allowVideoTools
                                    subtle: true
                                    contentPadding: 10; contentSpacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 2
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 4
                                                Label {
                                                    text: (i18n.locale, i18n.tr("convert.hwDecodeToggle"))
                                                    color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
                                                }
                                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hwDecode")) }
                                            }
                                            Label {
                                                readonly property string activeApi: ffmpeg.activeHwApi()
                                                text: !ffmpeg.hwAccelAvailable
                                                      ? (i18n.locale, i18n.tr("settings.hwNone"))
                                                      : convertPage.useHwDecode
                                                        ? (activeApi.toUpperCase() + " · " + (i18n.locale, i18n.tr("convert.hwDecodeActive")))
                                                        : (i18n.locale, i18n.tr("convert.swDecodeActive"))
                                                color: (convertPage.useHwDecode && ffmpeg.hwAccelAvailable)
                                                       ? theme.accentTextColor : theme.mutedTextColor
                                                font.pixelSize: 11
                                            }
                                        }
                                        AppSwitch {
                                            objectName: "hwDecodeSwitch"
                                            enabled: ffmpeg.hwAccelAvailable
                                            checked: convertPage.useHwDecode && ffmpeg.hwAccelAvailable
                                            onToggled: {
                                                convertPage.useHwDecode = checked
                                                ffmpeg.applyPlaybackHwDecode(checked)
                                                if (convertPage.inputPath.length > 0 && convertPage.mediaInfo.hasVideo === true &&
                                                    convertPage.activePlaybackPath.length > 0) {
                                                    const wasPlaying = mediaPlayer.playbackState === MediaPlayer.PlayingState
                                                    const savedPos = mediaPlayer.position
                                                    const url = sysfetch.localPathToUrl(convertPage.activePlaybackPath)
                                                    mediaPlayer.stop()
                                                    mediaPlayer.source = ""
                                                    mediaPlayer.source = url
                                                    mediaPlayer.position = savedPos
                                                    // Keep the saved playhead authoritative: the
                                                    // first-frame callback must restore it, not 0:00.
                                                    convertPage.pendingResumeMs = wasPlaying ? 0 : savedPos
                                                    if (wasPlaying) {
                                                        mediaPlayer.play()
                                                    } else {
                                                        convertPage.pendingFirstFrame = true
                                                        mediaPlayer.play()
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    visible: convertPage.syntheticVideoActive
                                    wrapMode: Text.WordWrap
                                    text: (i18n.locale, i18n.tr("convert.syntheticVideoHint"))
                                    color: theme.accentTextColor; font.pixelSize: 11
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 5
                                    Label { text: (i18n.locale, i18n.tr("convert.videoCodec")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    AppComboBox {
                                        id: videoCodecBox
                                        Layout.fillWidth: true
                                        model: convertPage.videoCodecOptions
                                        textRole: "label"
                                        enabled: !ffmpeg.isAudioOnlyContainer(convertPage.currentContainer())
                                        onCurrentIndexChanged: {
                                            if (convertPage.syncingCodecs) return
                                            convertPage.syncPresetsForCodec()
                                            convertPage.refreshSubtitlePlanState()
                                            convertPage.markParamsDirty()
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    visible: convertPage.codecConstraintHint.length > 0
                                    wrapMode: Text.WordWrap
                                    text: convertPage.codecConstraintHint
                                    color: theme.accentTextColor; font.pixelSize: 11
                                }

                                readonly property bool encodingVideo: {
                                    const vc = convertPage.selectedVideoCodecId()
                                    return vc !== "none" && vc !== "copy" && !ffmpeg.isAudioOnlyContainer(convertPage.currentContainer())
                                }

                                // HLS playlist controls (m3u8/m3u only)
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    visible: ["m3u8", "m3u"].indexOf(convertPage.currentContainer()) >= 0
                                    Label {
                                        text: (i18n.locale, i18n.tr("convert.hlsOptions"))
                                        color: theme.mutedTextColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 4
                                                Label {
                                                    text: (i18n.locale, i18n.tr("convert.hlsSegmentDuration"))
                                                    color: theme.mutedTextColor
                                                    font.pixelSize: 11
                                                }
                                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hlsTime")) }
                                            }
                                            AppSpinBox {
                                                id: hlsTimeField
                                                Layout.fillWidth: true
                                                value: 2
                                                from: 1
                                                to: 60
                                                stepSize: 1
                                                suffix: "s"
                                                onValueModified: convertPage.markParamsDirty()
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 4
                                                Label {
                                                    text: (i18n.locale, i18n.tr("convert.hlsSegmentCount"))
                                                    color: theme.mutedTextColor
                                                    font.pixelSize: 11
                                                }
                                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hlsList")) }
                                            }
                                            AppSpinBox {
                                                id: hlsListSizeField
                                                Layout.fillWidth: true
                                                value: 0
                                                from: 0
                                                to: 1000
                                                stepSize: 1
                                                onValueModified: convertPage.markParamsDirty()
                                            }
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label {
                                                text: (i18n.locale, i18n.tr("convert.hlsSegmentType"))
                                                color: theme.mutedTextColor
                                                font.pixelSize: 11
                                            }
                                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hlsType")) }
                                        }
                                        AppComboBox {
                                            id: hlsSegmentTypeBox
                                            Layout.fillWidth: true
                                            model: [
                                                { id: "mpegts", label: "MPEG-TS" },
                                                { id: "fmp4", label: "fMP4" }
                                            ]
                                            textRole: "label"
                                            onActivated: convertPage.markParamsDirty()
                                        }
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: (i18n.locale, i18n.tr("convert.hlsSegmentHint"))
                                        color: theme.mutedTextColor
                                        font.pixelSize: 10
                                    }
                                }

                                // Subtitle track editor / burn-in styling
                                ColumnLayout {
                                    id: subtitlePanel
                                    Layout.fillWidth: true
                                    spacing: 6
                                    visible: !ffmpeg.isAudioOnlyContainer(convertPage.currentContainer()) &&
                                             convertPage.allowVideoTools

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Label {
                                            text: (i18n.locale, i18n.tr("convert.subtitle"))
                                            color: theme.mutedTextColor
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                        }
                                        HelpTip {
                                            Layout.alignment: Qt.AlignVCenter
                                            text: (i18n.locale, i18n.tr("convert.subtitleHint"))
                                        }
                                        Item { Layout.fillWidth: true }
                                        Label {
                                            visible: convertPage.subtitlePanelActive && convertPage.subtitleTrackCount > 0
                                            text: convertPage.subtitleTrackCount + " " + (i18n.locale, i18n.tr("convert.subtitleTrackUnit"))
                                            color: theme.mutedTextColor
                                            font.pixelSize: 10
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        AppComboBox {
                                            id: subtitleModeBox
                                            objectName: "subtitleModeBox"
                                            Layout.fillWidth: true
                                            textRole: "label"
                                            model: [
                                                { id: "none", label: (i18n.locale, i18n.tr("convert.subtitleMode.none")) },
                                                { id: "soft", label: (i18n.locale, i18n.tr("convert.subtitleMode.soft")) },
                                                { id: "burn", label: (i18n.locale, i18n.tr("convert.subtitleMode.burn")) }
                                            ]
                                            onActivated: convertPage.setSubtitlePanelMode(currentIndex)
                                        }
                                        PillButton {
                                            objectName: "subtitleAddFileButton"
                                            iconName: "plus"
                                            text: (i18n.locale, i18n.tr("convert.subtitleAddFile"))
                                            verticalPadding: 5
                                            enabled: convertPage.inputPath.length > 0 && convertPage.subtitlePanelMode > 0
                                            onClicked: {
                                                const chosen = sysfetch.openFile(
                                                    "Subtitle Files (*.srt *.ass *.ssa *.vtt *.sub);;All Files (*)",
                                                    i18n.tr("convert.subtitleAddFile"))
                                                if (chosen && chosen.length > 0) {
                                                    convertPage.addSubtitleTrack({
                                                        source: "external",
                                                        path: chosen,
                                                        language: convertPage.resolveSubtitleLanguage(chosen, "")
                                                    })
                                                }
                                            }
                                        }
                                        PillButton {
                                            visible: !convertPage.batchMode &&
                                                     convertPage.embeddedSubtitleStreams.length > 0
                                            enabled: convertPage.subtitlePanelMode > 0
                                            iconName: "layer-group"
                                            text: (i18n.locale, i18n.tr("convert.subtitleAddEmbedded"))
                                            verticalPadding: 5
                                            onClicked: embeddedSubtitlePopup.open()
                                        }
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        visible: convertPage.subtitleBurnMode && !ffmpeg.subtitleBurnAvailable
                                        wrapMode: Text.WordWrap
                                        text: (i18n.locale, i18n.tr("convert.subtitleBurnUnavailable"))
                                        color: "#E59400"
                                        font.pixelSize: 10
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: convertPage.subtitleSoftMode &&
                                                 !ffmpeg.softSubtitleSupported(convertPage.currentContainer())
                                        wrapMode: Text.WordWrap
                                        text: (i18n.locale, i18n.tr("convert.subtitleSoftUnsupported"))
                                        color: theme.accentTextColor
                                        font.pixelSize: 10
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: convertPage.subtitleBurnMode &&
                                                 convertPage.subtitleTrackCount > 0 &&
                                                 convertPage.selectedVideoCodecId() === "copy" &&
                                                 ffmpeg.subtitleBurnAvailable
                                        wrapMode: Text.WordWrap
                                        text: (i18n.locale, i18n.tr("convert.subtitleBurnReencode"))
                                        color: theme.accentTextColor
                                        font.pixelSize: 10
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: convertPage.batchMode && convertPage.subtitlePanelActive
                                        wrapMode: Text.WordWrap
                                        text: (i18n.locale, i18n.tr("convert.subtitleBatchHint"))
                                        color: theme.mutedTextColor
                                        font.pixelSize: 10
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        visible: convertPage.combinationError.length > 0
                                        wrapMode: Text.WordWrap
                                        text: convertPage.combinationError
                                        color: "#E54D42"
                                        font.pixelSize: 10
                                    }

                                    Repeater {
                                        model: convertPage.subtitlePlanReasonTokens
                                        delegate: Label {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            wrapMode: Text.WordWrap
                                            text: convertPage.subtitlePlanReasonText(modelData)
                                            color: "#E59400"
                                            font.pixelSize: 10
                                        }
                                    }

                                    Repeater {
                                        id: subtitleTrackRepeater
                                        objectName: "subtitleTrackRepeater"
                                        model: subtitleTrackModel
                                        delegate: Rectangle {
                                            id: trackCard
                                            objectName: "subtitleTrackRow"
                                            Layout.fillWidth: true
                                            implicitHeight: trackColumn.implicitHeight + 16
                                            radius: 9
                                            color: theme.inputColor
                                            border.width: 1
                                            border.color: theme.borderColor

                                            // The model roles are provided as delegate context
                                            // properties; capture the row index for callbacks.
                                            readonly property int trackIndex: index
                                            property bool styleExpanded: false
                                            property bool pendingStyleScroll: false
                                            property bool customLanguage: convertPage.subtitleLanguageIsCustom(language)
                                            readonly property var languageOptions: convertPage.subtitleLanguageOptions(language)
                                            readonly property var trackStyle: convertPage.parseSubtitleStyleJson(styleJson)
                                            readonly property bool burnTrack: mode === "burnMain" || mode === "burnSub"

                                            Timer {
                                                id: styleScrollTimer
                                                interval: 40
                                                repeat: false
                                                onTriggered: {
                                                    if (trackCard.pendingStyleScroll && trackCard.styleExpanded) {
                                                        trackCard.pendingStyleScroll = false
                                                        convertPage.scrollSubtitleTrackIntoView(trackCard)
                                                    }
                                                }
                                            }

                                            onStyleExpandedChanged: {
                                                if (styleExpanded) {
                                                    pendingStyleScroll = true
                                                    styleScrollTimer.restart()
                                                } else {
                                                    pendingStyleScroll = false
                                                    styleScrollTimer.stop()
                                                }
                                            }

                                            onHeightChanged: {
                                                if (pendingStyleScroll && styleExpanded)
                                                    styleScrollTimer.restart()
                                            }

                                            Component.onCompleted: {
                                                modeBox.currentIndex = convertPage.subtitleModeIndex(mode)
                                                languageBox.currentIndex = convertPage.subtitleLanguageIndex(language, languageOptions)
                                            }

                                            Connections {
                                                target: convertPage
                                                function onSubtitleRevisionChanged() {
                                                    trackCard.customLanguage = convertPage.subtitleLanguageIsCustom(language)
                                                    modeBox.currentIndex = convertPage.subtitleModeIndex(mode)
                                                    languageBox.currentIndex = convertPage.subtitleLanguageIndex(language, trackCard.languageOptions)
                                                    // Spin boxes lose their value bindings after a user edit;
                                                    // push external style changes back explicitly.
                                                    fontSizeSpin.value = Math.round(Number(trackCard.trackStyle.fontSize || 24))
                                                    outlineWidthSpin.value = Math.round(Number(trackCard.trackStyle.outlineWidth || 0))
                                                    shadowSpin.value = Math.round(Number(trackCard.trackStyle.shadow || 0))
                                                    marginHSpin.value = Math.round(Number(trackCard.trackStyle.marginH || 0))
                                                    marginVSpin.value = Math.round(Number(trackCard.trackStyle.marginV || 0))
                                                    if (!titleField.activeFocus)
                                                        titleField.text = title
                                                    if (!customLanguageField.activeFocus && trackCard.customLanguage)
                                                        customLanguageField.text = language
                                                }
                                            }

                                            ColumnLayout {
                                                id: trackColumn
                                                // Anchor only left/right/top: the card height is
                                                // driven by this layout's implicitHeight, so the
                                                // expanded style editor grows the row instead of
                                                // being clipped by the following sections.
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.top: parent.top
                                                anchors.margins: 8
                                                spacing: 6

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6
                                                    FaIcon {
                                                        name: source === "embedded" ? "layer-group" : "file-alt"
                                                        size: 11
                                                        color: theme.accentTextColor
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 0
                                                        text: convertPage.subtitleTrackLabel({
                                                            source: source, title: title, path: path, streamIndex: streamIndex
                                                        })
                                                        color: theme.textColor
                                                        font.pixelSize: 12
                                                        font.weight: Font.Medium
                                                        elide: Text.ElideRight
                                                    }
                                                    PillButton {
                                                        iconName: "times"
                                                        verticalPadding: 3
                                                        horizontalPadding: 6
                                                        onClicked: convertPage.removeSubtitleTrack(trackCard.trackIndex)
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6
                                                    AppComboBox {
                                                        id: languageBox
                                                        Layout.preferredWidth: 126
                                                        textRole: "label"
                                                        model: trackCard.languageOptions
                                                        onModelChanged: currentIndex = convertPage.subtitleLanguageIndex(language, trackCard.languageOptions)
                                                        onActivated: {
                                                            const picked = trackCard.languageOptions[currentIndex]
                                                            if (!picked) return
                                                            if (picked.id === "custom") {
                                                                trackCard.customLanguage = true
                                                            } else {
                                                                trackCard.customLanguage = false
                                                                convertPage.setSubtitleTrackField(trackCard.trackIndex, "language", picked.id)
                                                            }
                                                        }
                                                    }
                                                    AppTextField {
                                                        id: customLanguageField
                                                        Layout.preferredWidth: 70
                                                        visible: trackCard.customLanguage
                                                        text: language
                                                        placeholderText: "ISO 639-2"
                                                        onEditingFinished: {
                                                            const code = text.trim().toLowerCase()
                                                            if (code.length > 0)
                                                                convertPage.setSubtitleTrackField(trackCard.trackIndex, "language", code)
                                                        }
                                                    }
                                                    AppTextField {
                                                        id: titleField
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 0
                                                        text: title
                                                        placeholderText: (i18n.locale, i18n.tr("convert.subtitleTitle"))
                                                        onEditingFinished: convertPage.setSubtitleTrackField(trackCard.trackIndex, "title", text)
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6
                                                    AppComboBox {
                                                        id: modeBox
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 0
                                                        textRole: "label"
                                                        model: convertPage.subtitleModeOptions()
                                                        onModelChanged: currentIndex = convertPage.subtitleModeIndex(mode)
                                                        onActivated: {
                                                            const options = convertPage.subtitleModeOptions()
                                                            const picked = options[currentIndex]
                                                            if (picked)
                                                                convertPage.setSubtitleTrackMode(trackCard.trackIndex, picked.id)
                                                        }
                                                    }
                                                    PillButton {
                                                        text: (i18n.locale, i18n.tr("convert.subtitleDefault"))
                                                        active: isDefault === true
                                                        verticalPadding: 4
                                                        horizontalPadding: 8
                                                        onClicked: convertPage.setSubtitleTrackField(trackCard.trackIndex, "default", isDefault !== true)
                                                    }
                                                    PillButton {
                                                        text: (i18n.locale, i18n.tr("convert.subtitleForced"))
                                                        active: forced === true
                                                        verticalPadding: 4
                                                        horizontalPadding: 8
                                                        onClicked: convertPage.setSubtitleTrackField(trackCard.trackIndex, "forced", forced !== true)
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6
                                                    visible: convertPage.subtitlePanelMode === 2 && trackCard.burnTrack
                                                    PillButton {
                                                        active: trackCard.styleExpanded
                                                        iconName: "magic"
                                                        text: (i18n.locale, i18n.tr("convert.subtitleStyle"))
                                                        verticalPadding: 4
                                                        onClicked: trackCard.styleExpanded = !trackCard.styleExpanded
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 0
                                                        text: convertPage.subtitleStyleSummary(trackCard.trackIndex)
                                                        color: theme.mutedTextColor
                                                        font.pixelSize: 10
                                                        elide: Text.ElideRight
                                                    }
                                                }

                                                Rectangle {
                                                    id: styleEditorBox
                                                    objectName: "subtitleStyleEditor"
                                                    Layout.fillWidth: true
                                                    visible: trackCard.styleExpanded &&
                                                             convertPage.subtitlePanelMode === 2 &&
                                                             trackCard.burnTrack
                                                    implicitHeight: visible ? styleEditorCol.implicitHeight + 14 : 0
                                                    radius: 8
                                                    color: theme.surfaceColor
                                                    border.width: 1
                                                    border.color: theme.borderColor

                                                    ColumnLayout {
                                                        id: styleEditorCol
                                                        anchors.left: parent.left
                                                        anchors.right: parent.right
                                                        anchors.top: parent.top
                                                        anchors.margins: 7
                                                        spacing: 5

                                                        ColumnLayout {
                                                            Layout.fillWidth: true
                                                            spacing: 2
                                                            Label {
                                                                text: (i18n.locale, i18n.tr("convert.subtitleFont"))
                                                                color: theme.mutedTextColor
                                                                font.pixelSize: 10
                                                                font.weight: Font.Medium
                                                            }
                                                            Rectangle {
                                                                Layout.fillWidth: true
                                                                implicitHeight: 28
                                                                radius: 7
                                                                color: fontBtnHover.hovered ? theme.surfaceHoverColor : theme.inputColor
                                                                border.width: 1
                                                                border.color: fontBtnHover.hovered ? theme.accentBorderColor : theme.borderColor

                                                                Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
                                                                Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

                                                                HoverHandler { id: fontBtnHover; cursorShape: Qt.PointingHandCursor }
                                                                MouseArea {
                                                                    anchors.fill: parent
                                                                    onClicked: convertPage.openSubtitleFont(trackCard.trackIndex)
                                                                }

                                                                RowLayout {
                                                                    anchors.fill: parent
                                                                    anchors.leftMargin: 8
                                                                    anchors.rightMargin: 8
                                                                    spacing: 6
                                                                    FaIcon {
                                                                        name: "font"
                                                                        size: 11
                                                                        color: theme.accentTextColor
                                                                    }
                                                                    Label {
                                                                        Layout.fillWidth: true
                                                                        Layout.minimumWidth: 0
                                                                        text: String(trackCard.trackStyle.font || "").trim().length > 0
                                                                              ? String(trackCard.trackStyle.font)
                                                                              : (i18n.locale, i18n.tr("convert.subtitleFontAuto"))
                                                                        color: theme.textColor
                                                                        font.pixelSize: 12
                                                                        elide: Text.ElideRight
                                                                    }
                                                                    FaIcon {
                                                                        name: "chevron-right"
                                                                        size: 10
                                                                        color: theme.mutedTextColor
                                                                    }
                                                                }
                                                            }
                                                        }

                                                        RowLayout {
                                                            Layout.fillWidth: true
                                                            spacing: 6

                                                            ColumnLayout {
                                                                Layout.fillWidth: true
                                                                Layout.preferredWidth: 1
                                                                Layout.minimumWidth: 0
                                                                spacing: 2
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleColor"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                SubtitleColorField {
                                                                    Layout.fillWidth: true
                                                                    Layout.minimumWidth: 0
                                                                    value: String(trackCard.trackStyle.color || "#FFFFFF")
                                                                    onClicked: convertPage.openSubtitleColor(trackCard.trackIndex, "color")
                                                                }
                                                            }

                                                            ColumnLayout {
                                                                Layout.fillWidth: true
                                                                Layout.preferredWidth: 1
                                                                Layout.minimumWidth: 0
                                                                spacing: 2
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleOutlineColor"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                SubtitleColorField {
                                                                    Layout.fillWidth: true
                                                                    Layout.minimumWidth: 0
                                                                    value: String(trackCard.trackStyle.outlineColor || "#000000")
                                                                    onClicked: convertPage.openSubtitleColor(trackCard.trackIndex, "outlineColor")
                                                                }
                                                            }
                                                        }

                                                        GridLayout {
                                                            Layout.fillWidth: true
                                                            columns: 3
                                                            columnSpacing: 6
                                                            rowSpacing: 4

                                                            ColumnLayout {
                                                                Layout.fillWidth: true
                                                                Layout.preferredWidth: 1
                                                                Layout.minimumWidth: 0
                                                                spacing: 2
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleFontSize"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                AppSpinBox {
                                                                    id: fontSizeSpin
                                                                    compact: true
                                                                    Layout.fillWidth: true
                                                                    Layout.minimumWidth: 0
                                                                    value: Math.round(Number(trackCard.trackStyle.fontSize || 24))
                                                                    from: 4
                                                                    to: 200
                                                                    stepSize: 1
                                                                    suffix: "pt"
                                                                    onValueModified: (v) => convertPage.setSubtitleTrackStyle(trackCard.trackIndex, "fontSize", v)
                                                                }
                                                            }

                                                            ColumnLayout {
                                                                Layout.fillWidth: true
                                                                Layout.preferredWidth: 1
                                                                Layout.minimumWidth: 0
                                                                spacing: 2
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleOutlineWidth"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                AppSpinBox {
                                                                    id: outlineWidthSpin
                                                                    compact: true
                                                                    Layout.fillWidth: true
                                                                    Layout.minimumWidth: 0
                                                                    value: Math.round(Number(trackCard.trackStyle.outlineWidth || 0))
                                                                    from: 0
                                                                    to: 10
                                                                    stepSize: 1
                                                                    onValueModified: (v) => convertPage.setSubtitleTrackStyle(trackCard.trackIndex, "outlineWidth", v)
                                                                }
                                                            }

                                                            ColumnLayout {
                                                                Layout.fillWidth: true
                                                                Layout.preferredWidth: 1
                                                                Layout.minimumWidth: 0
                                                                spacing: 2
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleShadow"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                AppSpinBox {
                                                                    id: shadowSpin
                                                                    compact: true
                                                                    Layout.fillWidth: true
                                                                    Layout.minimumWidth: 0
                                                                    value: Math.round(Number(trackCard.trackStyle.shadow || 0))
                                                                    from: 0
                                                                    to: 10
                                                                    stepSize: 1
                                                                    onValueModified: (v) => convertPage.setSubtitleTrackStyle(trackCard.trackIndex, "shadow", v)
                                                                }
                                                            }
                                                        }

                                                        RowLayout {
                                                            Layout.fillWidth: true
                                                            spacing: 6

                                                            ColumnLayout {
                                                                Layout.fillWidth: true
                                                                Layout.preferredWidth: 1
                                                                Layout.minimumWidth: 0
                                                                spacing: 2
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleMarginH"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                AppSpinBox {
                                                                    id: marginHSpin
                                                                    compact: true
                                                                    Layout.fillWidth: true
                                                                    Layout.minimumWidth: 0
                                                                    value: Math.round(Number(trackCard.trackStyle.marginH || 0))
                                                                    from: 0
                                                                    to: 640
                                                                    stepSize: 2
                                                                    onValueModified: (v) => convertPage.setSubtitleTrackStyle(trackCard.trackIndex, "marginH", v)
                                                                }
                                                            }

                                                            ColumnLayout {
                                                                Layout.fillWidth: true
                                                                Layout.preferredWidth: 1
                                                                Layout.minimumWidth: 0
                                                                spacing: 2
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleMarginV"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                AppSpinBox {
                                                                    id: marginVSpin
                                                                    compact: true
                                                                    Layout.fillWidth: true
                                                                    Layout.minimumWidth: 0
                                                                    value: Math.round(Number(trackCard.trackStyle.marginV || 0))
                                                                    from: 0
                                                                    to: 640
                                                                    stepSize: 2
                                                                    onValueModified: (v) => convertPage.setSubtitleTrackStyle(trackCard.trackIndex, "marginV", v)
                                                                }
                                                            }
                                                        }

                                                        RowLayout {
                                                            Layout.fillWidth: true
                                                            spacing: 6

                                                            ColumnLayout {
                                                                id: backBoxSection
                                                                Layout.fillWidth: true
                                                                Layout.minimumWidth: 0
                                                                spacing: 2
                                                                readonly property bool hasBackBox: String(trackCard.trackStyle.backColor || "").length > 0
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleBackground"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                RowLayout {
                                                                    Layout.fillWidth: true
                                                                    spacing: 6
                                                                    PillButton {
                                                                        Layout.fillWidth: !backBoxSection.hasBackBox
                                                                        active: backBoxSection.hasBackBox
                                                                        iconName: backBoxSection.hasBackBox ? "check" : ""
                                                                        text: (i18n.locale, i18n.tr("convert.subtitleBackgroundBox"))
                                                                        verticalPadding: 4
                                                                        horizontalPadding: 8
                                                                        onClicked: {
                                                                            const enabled = backBoxSection.hasBackBox
                                                                            convertPage.setSubtitleTrackStyle(trackCard.trackIndex, "backColor", enabled ? "" : "#CC000000")
                                                                        }
                                                                    }
                                                                    SubtitleColorField {
                                                                        Layout.fillWidth: true
                                                                        Layout.minimumWidth: 0
                                                                        visible: backBoxSection.hasBackBox
                                                                        value: String(trackCard.trackStyle.backColor || "#CC000000")
                                                                        onClicked: convertPage.openSubtitleColor(trackCard.trackIndex, "backColor")
                                                                    }
                                                                }
                                                            }

                                                            ColumnLayout {
                                                                Layout.preferredWidth: 84
                                                                Layout.maximumWidth: 84
                                                                spacing: 2
                                                                Label {
                                                                    text: (i18n.locale, i18n.tr("convert.subtitleAlignment"))
                                                                    color: theme.mutedTextColor
                                                                    font.pixelSize: 10
                                                                }
                                                                Rectangle {
                                                                    Layout.fillWidth: true
                                                                    implicitHeight: 28
                                                                    radius: 7
                                                                    color: theme.inputColor
                                                                    border.width: 1
                                                                    border.color: theme.borderColor

                                                                    Grid {
                                                                        anchors.centerIn: parent
                                                                        columns: 3
                                                                        spacing: 2
                                                                        Repeater {
                                                                            // ASS numpad layout: 7-9 top, 4-6 middle, 1-3 bottom.
                                                                            model: [7, 8, 9, 4, 5, 6, 1, 2, 3]
                                                                            delegate: Rectangle {
                                                                                required property int modelData
                                                                                readonly property bool selected: Number(trackCard.trackStyle.alignment || 2) === modelData
                                                                                width: 16
                                                                                height: 6
                                                                                radius: 2
                                                                                color: selected
                                                                                       ? theme.accentTextColor
                                                                                       : (alignCellHover.hovered ? theme.accentSoftColor : theme.subtleColor)
                                                                                border.width: 1
                                                                                border.color: selected
                                                                                              ? theme.accentTextColor
                                                                                              : (alignCellHover.hovered ? theme.accentBorderColor : theme.borderColor)
                                                                                HoverHandler { id: alignCellHover; cursorShape: Qt.PointingHandCursor }
                                                                                MouseArea {
                                                                                    anchors.fill: parent
                                                                                    onClicked: convertPage.setSubtitleTrackStyle(trackCard.trackIndex, "alignment", modelData)
                                                                                }
                                                                            }
                                                                        }
                                                                    }
                                                                }
                                                            }
                                                        }

                                                        Label {
                                                            Layout.fillWidth: true
                                                            wrapMode: Text.WordWrap
                                                            text: (i18n.locale, i18n.tr("convert.subtitleStyleHint"))
                                                            color: theme.mutedTextColor
                                                            font.pixelSize: 10
                                                        }
                                                    }
                                                }

                                            }
                                        }
                                    }
                                }

                                Popup {
                                    id: embeddedSubtitlePopup
                                    modal: true
                                    focus: true
                                    anchors.centerIn: Overlay.overlay
                                    width: 340
                                    padding: 14

                                    enter: Transition {
                                        ParallelAnimation {
                                            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic }
                                            NumberAnimation { property: "scale"; from: 0.95; to: 1.0; duration: 170; easing.type: Easing.OutBack }
                                        }
                                    }
                                    exit: Transition {
                                        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110; easing.type: Easing.InQuad }
                                    }

                                    background: Rectangle {
                                        radius: 14
                                        color: theme.surfaceColor
                                        border.width: 1
                                        border.color: theme.borderColor
                                    }

                                    Overlay.modal: Rectangle {
                                        color: Qt.rgba(0, 0, 0, theme.dark ? 0.55 : 0.28)
                                    }

                                    ColumnLayout {
                                        anchors.fill: parent
                                        spacing: 8
                                        Label {
                                            text: (i18n.locale, i18n.tr("convert.subtitlePickEmbedded"))
                                            color: theme.textColor
                                            font.pixelSize: 14
                                            font.weight: Font.Bold
                                        }
                                        Repeater {
                                            model: convertPage.embeddedSubtitleStreams
                                            delegate: Rectangle {
                                                required property var modelData
                                                Layout.fillWidth: true
                                                implicitHeight: 38
                                                radius: 8
                                                color: streamHover.hovered ? theme.surfaceHoverColor : theme.inputColor
                                                border.width: 1
                                                border.color: theme.borderColor

                                                HoverHandler { id: streamHover; cursorShape: Qt.PointingHandCursor }
                                                MouseArea {
                                                    anchors.fill: parent
                                                    onClicked: {
                                                        convertPage.addEmbeddedSubtitleTrack(modelData)
                                                        embeddedSubtitlePopup.close()
                                                    }
                                                }
                                                Label {
                                                    anchors.left: parent.left
                                                    anchors.leftMargin: 10
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: {
                                                        const lang = String(modelData.language || "")
                                                        const title = String(modelData.title || "")
                                                        let label = "#" + Number(modelData.index) + " · " + String(modelData.codec || "")
                                                        if (lang.length > 0) label += " · " + lang
                                                        if (title.length > 0) label += " · " + title
                                                        return label
                                                    }
                                                    color: theme.textColor
                                                    font.pixelSize: 12
                                                }
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Item { Layout.fillWidth: true }
                                            PillButton {
                                                text: (i18n.locale, i18n.tr("common.cancel"))
                                                verticalPadding: 5
                                                onClicked: embeddedSubtitlePopup.close()
                                            }
                                        }
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo && convertPage.videoCap.supportsRateControl === true && convertPage.videoCap.supportsCrf === true
                                    Layout.fillWidth: true; spacing: 5
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.rateControl")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.rateControl")) }
                                    }
                                    AppComboBox {
                                        id: rateModeBox
                                        Layout.fillWidth: true
                                        model: [(i18n.locale, i18n.tr("convert.rateMode.bitrate")),
                                                (convertPage.videoCap.crfLabel || "CRF") + " "
                                                + (i18n.locale, i18n.tr("convert.rateMode.crf"))]
                                        onActivated: convertPage.markParamsDirty()
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo && convertPage.videoCap.supportsCrf === true && rateModeBox.currentIndex === 1
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (convertPage.videoCap.crfLabel || "CRF"); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.crf")) }
                                        Item { Layout.fillWidth: true }
                                        Label {
                                            text: Math.round(crfSlider.value) + " · " + (Math.round(crfSlider.value) <= (crfSlider.from + (crfSlider.to - crfSlider.from) * 0.3) ? (i18n.locale, i18n.tr("convert.crf.high")) : Math.round(crfSlider.value) <= (crfSlider.from + (crfSlider.to - crfSlider.from) * 0.65) ? (i18n.locale, i18n.tr("convert.crf.balanced")) : (i18n.locale, i18n.tr("convert.crf.compact")))
                                            color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
                                        }
                                    }
                                    AppSlider { id: crfSlider; Layout.fillWidth: true; from: 14; to: 35; stepSize: 1; value: 23; onMoved: convertPage.hasUnsavedChanges = true }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo && convertPage.videoCap.supportsRateControl === true && (rateModeBox.currentIndex === 0 || convertPage.videoCap.supportsCrf !== true)
                                    Layout.fillWidth: true; spacing: 5
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.videoBitrate")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.bitrate")) }
                                    }
                                    AppTextField {
                                        id: vBitrateField
                                        objectName: "videoBitrateField"
                                        Layout.fillWidth: true
                                        text: "4000"
                                        validator: IntValidator { bottom: 100; top: 200000 }
                                        onTextEdited: {
                                            convertPage.bitrateUserEdited = true
                                            convertPage.markParamsDirty()
                                        }
                                    }
                                }

                                // Target File Size -> Suggested Bitrate / Quality Estimator
                                Card {
                                    id: targetSizeCard
                                    objectName: "targetSizeEstimator"
                                    // Bitrate/size estimation only makes sense for a real source picture;
                                    // synthetic black frames have no meaningful target size.
                                    visible: parent.encodingVideo && !convertPage.syntheticVideoActive &&
                                             convertPage.videoCap.supportsRateControl === true &&
                                             convertPage.inputPath.length > 0 && convertPage.effectiveDuration() > 0.1
                                    Layout.fillWidth: true
                                    subtle: true
                                    contentPadding: 10; contentSpacing: 8

                                    readonly property var est: {
                                        // Depend on all reactive inputs (size, custom W/H, crop, rotation, fps, video/audio codecs, duration)
                                        void(convertPage.mediaInfo)
                                        void(convertPage.videoCap)
                                        void(convertPage.startSec); void(convertPage.endSec)
                                        void(convertPage.gifLoopCount); void(videoCodecBox.currentIndex)
                                        void(audioCodecBox.currentIndex); void(aBitrateBox.currentIndex)
                                        void(convertPage.audioRateModeIdx); void(convertPage.audioVbrVal)
                                        void(sampleRateBox.currentIndex); void(channelsBox.currentIndex)
                                        void(resPresetBox.currentIndex)
                                        void(customWidthField.text); void(customHeightField.text)
                                        void(vCropW.text); void(vCropH.text); void(convertPage.vRotateDeg)
                                        void(fpsBox.currentIndex); void(customFpsField.text)
                                        return convertPage.estimateForTargetSize(parseFloat(convertPage.targetSizeMbText))
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 6
                                        Label {
                                            Layout.fillWidth: true
                                            text: (i18n.locale, i18n.tr("convert.targetSizeTitle"))
                                            color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
                                        }
                                        AppTextField {
                                            id: targetSizeField
                                            Layout.preferredWidth: 74
                                            text: convertPage.targetSizeMbText
                                            placeholderText: "25"
                                            validator: DoubleValidator { bottom: 0.5; top: 100000.0; decimals: 1 }
                                            onTextEdited: convertPage.targetSizeMbText = text
                                        }
                                        Label { text: "MB"; color: theme.mutedTextColor; font.pixelSize: 11 }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 4
                                        Repeater {
                                            model: [8, 25, 50, 100]
                                            PillButton {
                                                required property int modelData
                                                Layout.fillWidth: true
                                                text: modelData + " MB"
                                                active: Number(convertPage.targetSizeMbText) === modelData
                                                horizontalPadding: 4; verticalPadding: 3
                                                onClicked: {
                                                    convertPage.targetSizeMbText = String(modelData)
                                                    targetSizeField.text = String(modelData)
                                                }
                                            }
                                        }
                                    }

                                    Label {
                                        visible: targetSizeCard.est.valid
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: targetSizeCard.est.tooSmall
                                              ? (i18n.locale, i18n.tr("convert.targetSizeTooSmall"))
                                              : (targetSizeCard.est.outW + "×" + targetSizeCard.est.outH + " · "
                                                 + (i18n.locale, i18n.tr("convert.suggestedBitrate")) + ": " + targetSizeCard.est.videoKbps + " kbps"
                                                 + (convertPage.videoCap.supportsCrf === true
                                                    ? (" · " + (convertPage.videoCap.crfLabel || "CRF") + ": " + targetSizeCard.est.suggestedCrf)
                                                    : ""))
                                        color: targetSizeCard.est.tooSmall ? "#E59400" : theme.accentTextColor
                                        font.pixelSize: 11; font.weight: Font.Medium
                                    }

                                    RowLayout {
                                        visible: targetSizeCard.est.valid && !targetSizeCard.est.tooSmall
                                        Layout.fillWidth: true; spacing: 6
                                        PillButton {
                                            Layout.fillWidth: true
                                            text: (i18n.locale, i18n.tr("convert.applyBitrate"))
                                            verticalPadding: 4; horizontalPadding: 8
                                            onClicked: {
                                                rateModeBox.currentIndex = 0
                                                vBitrateField.text = String(targetSizeCard.est.videoKbps)
                                                convertPage.hasUnsavedChanges = true
                                            }
                                        }
                                        PillButton {
                                            visible: convertPage.videoCap.supportsCrf === true
                                            Layout.fillWidth: true
                                            text: (i18n.locale, i18n.tr("convert.applyQualityPrefix")) + " " + (convertPage.videoCap.crfLabel || "CRF")
                                            verticalPadding: 4; horizontalPadding: 8
                                            onClicked: {
                                                rateModeBox.currentIndex = 1
                                                crfSlider.value = targetSizeCard.est.suggestedCrf
                                                convertPage.hasUnsavedChanges = true
                                            }
                                        }
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo; Layout.fillWidth: true; spacing: 5
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.resolution")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.resolution")) }
                                    }
                                    AppComboBox {
                                        id: resPresetBox
                                        enabled: !convertPage.codecResolutionLocked
                                        Layout.fillWidth: true
                                        model: convertPage.resPresets
                                        textRole: "label"
                                        onActivated: {
                                            convertPage.hasUnsavedChanges = true
                                            convertPage.resetVideoView()
                                        }
                                    }
                                }

                                RowLayout {
                                    visible: parent.encodingVideo && resPresetBox.currentIndex === convertPage.resPresets.length - 1
                                    Layout.fillWidth: true; spacing: 8
                                    AppTextField {
                                        id: customWidthField; Layout.fillWidth: true; text: "1920"; enabled: !convertPage.codecResolutionLocked; placeholderText: (i18n.locale, i18n.tr("convert.placeholderWidth"))
                                        validator: IntValidator { bottom: 0; top: 15360 }
                                        onTextEdited: { convertPage.hasUnsavedChanges = true; convertPage.resetVideoView() }
                                    }
                                    Label { text: "×"; color: theme.mutedTextColor }
                                    AppTextField {
                                        id: customHeightField; Layout.fillWidth: true; text: "1080"; enabled: !convertPage.codecResolutionLocked; placeholderText: (i18n.locale, i18n.tr("convert.placeholderHeight"))
                                        validator: IntValidator { bottom: 0; top: 8640 }
                                        onTextEdited: { convertPage.hasUnsavedChanges = true; convertPage.resetVideoView() }
                                    }
                                }

                                RowLayout {
                                    visible: parent.encodingVideo && convertPage.batchMode && resPresetBox.currentIndex > 0
                                    Layout.fillWidth: true; spacing: 8
                                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("batch.resFitNoUpscale")); color: theme.textColor; font.pixelSize: 11; wrapMode: Text.Wrap }
                                    AppSwitch {
                                        checked: convertPage.batchResFitNoUpscale
                                        onToggled: { convertPage.batchResFitNoUpscale = checked; convertPage.resetVideoView() }
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo && resPresetBox.currentIndex > 0 && !(convertPage.batchMode && convertPage.batchResFitNoUpscale) && convertPage.isAspectMismatch()
                                    Layout.fillWidth: true; spacing: 6
                                    Label { text: (i18n.locale, i18n.tr("convert.aspectFit")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 6
                                        PillButton { text: (i18n.locale, i18n.tr("convert.aspectStretch")); active: convertPage.aspectMode === "stretch"; horizontalPadding: 9; verticalPadding: 4; onClicked: convertPage.aspectMode = "stretch" }
                                        PillButton { text: (i18n.locale, i18n.tr("convert.aspectCrop")); active: convertPage.aspectMode === "crop"; horizontalPadding: 9; verticalPadding: 4; onClicked: convertPage.aspectMode = "crop" }
                                        PillButton { text: (i18n.locale, i18n.tr("convert.aspectPad")); active: convertPage.aspectMode === "pad"; horizontalPadding: 9; verticalPadding: 4; onClicked: convertPage.aspectMode = "pad" }
                                        Rectangle {
                                            visible: convertPage.aspectMode === "pad"
                                            Layout.preferredWidth: 22; Layout.preferredHeight: 22; radius: 6
                                            color: convertPage.padColor; border.width: 1; border.color: theme.borderColor
                                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: padColorPicker.openWithColor(convertPage.padColor) }
                                        }
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo && resPresetBox.currentIndex > 0; Layout.fillWidth: true; spacing: 5
                                    RowLayout {
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("common.scaleAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("common.help.scaleAlgo")) }
                                    }
                                    AppComboBox { id: scaleAlgoBox; Layout.fillWidth: true; model: convertPage.scaleAlgoOptions; textRole: "label" }
                                }

                                RowLayout {
                                    visible: parent.encodingVideo; Layout.fillWidth: true; spacing: 8
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 5
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label { text: (i18n.locale, i18n.tr("convert.fps")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.fps")) }
                                        }
                                        AppComboBox { id: fpsBox; Layout.fillWidth: true; enabled: !convertPage.codecFpsLocked; model: convertPage.fpsOptions; textRole: "label"; onActivated: convertPage.markParamsDirty() }
                                    }
                                    ColumnLayout {
                                        visible: convertPage.presetOptions.length > 0
                                        Layout.fillWidth: true; spacing: 5
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label { text: (i18n.locale, i18n.tr("convert.encoderPreset")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.preset")) }
                                        }
                                        AppComboBox { id: speedPresetBox; Layout.fillWidth: true; model: convertPage.presetOptions; textRole: "label"; onActivated: convertPage.markParamsDirty() }
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo && fpsBox.currentIndex === convertPage.fpsOptions.length - 1
                                    Layout.fillWidth: true; spacing: 5
                                    Label { text: (i18n.locale, i18n.tr("convert.customFps")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    AppTextField {
                                        id: customFpsField; Layout.fillWidth: true; text: "29.97"; enabled: !convertPage.codecFpsLocked; placeholderText: "23.976 / 29.97 / 60"
                                        validator: DoubleValidator { bottom: 0.1; top: 240.0; decimals: 3 }
                                        onTextEdited: convertPage.markParamsDirty()
                                    }
                                }

                                RowLayout {
                                    visible: parent.encodingVideo && convertPage.batchMode && fpsBox.currentIndex > 0
                                    Layout.fillWidth: true; spacing: 8
                                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("batch.fpsCapOnly")); color: theme.textColor; font.pixelSize: 11; wrapMode: Text.Wrap }
                                    AppSwitch {
                                        checked: convertPage.batchFpsCapOnly
                                        onToggled: convertPage.batchFpsCapOnly = checked
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo && convertPage.pixFmtOptions.length > 0
                                    Layout.fillWidth: true; spacing: 5
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.pixFmt")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.pixfmt")) }
                                    }
                                    AppComboBox { id: pixFmtBox; Layout.fillWidth: true; model: convertPage.pixFmtOptions; textRole: "label"; onActivated: convertPage.markParamsDirty() }
                                }

                                // Parallelism & CPU Resource Limits Card
                                Card {
                                    visible: parent.encodingVideo
                                    Layout.fillWidth: true
                                    subtle: true
                                    contentPadding: 10; contentSpacing: 8

                                    Label {
                                        text: (i18n.locale, i18n.tr("convert.parallelTitle"))
                                        color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 8
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.alignment: Qt.AlignTop
                                            spacing: 4
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 4
                                                Label { text: (i18n.locale, i18n.tr("convert.threadLimit")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.threads")) }
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 6
                                                AppSpinBox {
                                                    id: threadLimitSpin
                                                    objectName: "threadLimitSpin"
                                                    Layout.fillWidth: true
                                                    value: convertPage.threadLimitVal
                                                    from: 0
                                                    to: Math.max(1, ffmpeg.cpuCoreCount())
                                                    stepSize: 1
                                                    onValueModified: (v) => convertPage.threadLimitVal = v
                                                }
                                                Label {
                                                    text: (i18n.locale, i18n.tr("convert.threadAutoHint"))
                                                    color: theme.mutedTextColor
                                                    font.pixelSize: 9
                                                    Layout.alignment: Qt.AlignVCenter
                                                }
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.alignment: Qt.AlignTop
                                            spacing: 4
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 4
                                                Label { text: (i18n.locale, i18n.tr("convert.cpuPriority")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.priority")) }
                                            }
                                            AppComboBox {
                                                Layout.fillWidth: true
                                                model: convertPage.cpuPriorityOptions
                                                textRole: "label"
                                                onActivated: (idx) => {
                                                    if (idx >= 0 && idx < model.length) convertPage.cpuPriorityMode = model[idx].id
                                                }
                                            }
                                        }
                                    }

                                    // VP9 / VP8 / libaom-av1 Row-MT
                                    RowLayout {
                                        visible: convertPage.videoCap.parallelMode === "tile_rowmt"
                                        Layout.fillWidth: true
                                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.rowMt")); color: theme.textColor; font.pixelSize: 11 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.rowMt")) }
                                        AppSwitch {
                                            checked: convertPage.encRowMt
                                            onToggled: convertPage.encRowMt = checked
                                        }
                                    }

                                    // VP9 / VP8 / libaom-av1 / SVT-AV1 Tile Columns & Rows
                                    RowLayout {
                                        visible: convertPage.videoCap.parallelMode === "tile_rowmt" || convertPage.videoCap.parallelMode === "svt_tile"
                                        Layout.fillWidth: true; spacing: 8
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 4
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 4
                                                Label { text: (i18n.locale, i18n.tr("convert.tileCols")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.tileCols")) }
                                            }
                                            AppComboBox {
                                                Layout.fillWidth: true
                                                model: ["auto",
                                                        (i18n.locale, i18n.tr("convert.tileCols.1")),
                                                        (i18n.locale, i18n.tr("convert.tileCols.2")),
                                                        (i18n.locale, i18n.tr("convert.tileCols.3")),
                                                        (i18n.locale, i18n.tr("convert.tileCols.4"))]
                                                onActivated: (idx) => convertPage.encTileCols = idx
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 4
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 4
                                                Label { text: (i18n.locale, i18n.tr("convert.tileRows")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.tileRows")) }
                                            }
                                            AppComboBox {
                                                Layout.fillWidth: true
                                                model: ["auto",
                                                        (i18n.locale, i18n.tr("convert.tileRows.1")),
                                                        (i18n.locale, i18n.tr("convert.tileRows.2"))]
                                                onActivated: (idx) => convertPage.encTileRows = idx
                                            }
                                        }
                                    }

                                    // librav1e Tiles
                                    RowLayout {
                                        visible: convertPage.videoCap.parallelMode === "rav1e_tiles"
                                        Layout.fillWidth: true; spacing: 8
                                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.rav1eTiles")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.rav1eTiles")) }
                                        AppComboBox {
                                            Layout.preferredWidth: 120
                                            model: [
                                                { label: "auto", val: 0 }, { label: "2", val: 2 },
                                                { label: "4", val: 4 }, { label: "8", val: 8 }, { label: "16", val: 16 }
                                            ]
                                            textRole: "label"
                                            onActivated: (idx) => convertPage.encRav1eTiles = model[idx].val
                                        }
                                    }

                                    // FFV1 Slices
                                    RowLayout {
                                        visible: convertPage.videoCap.parallelMode === "ffv1_slices"
                                        Layout.fillWidth: true; spacing: 8
                                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.ffv1Slices")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.ffv1Slices")) }
                                        AppComboBox {
                                            Layout.preferredWidth: 120
                                            model: [
                                                { label: "auto", val: 0 }, { label: "4", val: 4 }, { label: "6", val: 6 },
                                                { label: "9", val: 9 }, { label: "12", val: 12 }, { label: "16", val: 16 },
                                                { label: "24", val: 24 }, { label: "30", val: 30 }
                                            ]
                                            textRole: "label"
                                            onActivated: (idx) => convertPage.encFfv1Slices = model[idx].val
                                        }
                                    }
                                }

                                // MP4 faststart: belongs with the MP4 encoder settings.
                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: convertPage.currentContainer() === "mp4"
                                    Label {
                                        Layout.fillWidth: true
                                        text: (i18n.locale, i18n.tr("convert.faststart"))
                                        color: theme.textColor
                                        font.pixelSize: 13
                                    }
                                    Item {
                                        id: faststartHelp
                                        implicitWidth: 16
                                        implicitHeight: 16
                                        FaIcon {
                                            anchors.centerIn: parent
                                            name: "question-circle"
                                            size: 11
                                            color: theme.mutedTextColor
                                        }
                                        HoverHandler {
                                            id: faststartHover
                                            cursorShape: Qt.WhatHandCursor
                                        }
                                        HelpToolTip {
                                            visible: faststartHover.hovered
                                            text: (i18n.locale, i18n.tr("convert.faststartHint"))
                                        }
                                    }
                                    AppSwitch { id: faststartSwitch; checked: true; onToggled: convertPage.markParamsDirty() }
                                }

                                ColumnLayout {
                                    visible: parent.encodingVideo && convertPage.isGifInput
                                    Layout.fillWidth: true; spacing: 6
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("convert.gifLoopCount")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        Item { Layout.fillWidth: true }
                                        Label { text: convertPage.gifLoopCount + "×"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 6
                                        Repeater {
                                            model: [1, 2, 3, 5, 10]
                                            PillButton {
                                                required property int modelData
                                                Layout.fillWidth: true
                                                text: modelData + "×"
                                                active: convertPage.gifLoopCount === modelData
                                                horizontalPadding: 6; verticalPadding: 4
                                                onClicked: { convertPage.gifLoopCount = modelData; convertPage.hasUnsavedChanges = true }
                                            }
                                        }
                                    }
                                }
                            }

                            // --- Sub-tab 1: Audio Codec, Bitrate, Sample Rate & Channels ---
                            ColumnLayout {
                                visible: convertPage.inspectorTab === 1
                                opacity: visible ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                Layout.fillWidth: true; spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 5
                                    Label { text: (i18n.locale, i18n.tr("convert.audioCodec")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    AppComboBox {
                                        id: audioCodecBox
                                        Layout.fillWidth: true
                                        model: convertPage.audioCodecOptions
                                        textRole: "label"
                                        onCurrentIndexChanged: {
                                            if (convertPage.syncingCodecs) return
                                            convertPage.syncAudioCodecCapabilities()
                                            convertPage.markParamsDirty()
                                        }
                                    }
                                }

                                readonly property bool encodingAudio: convertPage.selectedAudioCodecId() !== "none" && convertPage.selectedAudioCodecId() !== "copy"

                                // MP3 / Vorbis CBR vs VBR mode
                                ColumnLayout {
                                    visible: parent.encodingAudio && convertPage.audioCap.supportsVbrQuality === true
                                    Layout.fillWidth: true; spacing: 5
                                    Label { text: (i18n.locale, i18n.tr("convert.audioRateMode")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    AppComboBox {
                                        Layout.fillWidth: true
                                        model: [(i18n.locale, i18n.tr("convert.audioCbr")), (i18n.locale, i18n.tr("convert.audioVbr"))]
                                        currentIndex: convertPage.audioRateModeIdx
                                        onActivated: (idx) => convertPage.audioRateModeIdx = idx
                                    }
                                }

                                // VBR Quality slider (MP3 0..9 lower=better, Vorbis 0..10 higher=better)
                                ColumnLayout {
                                    visible: parent.encodingAudio && convertPage.audioCap.supportsVbrQuality === true && convertPage.audioRateModeIdx === 1
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("convert.audioVbrQuality")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        Item { Layout.fillWidth: true }
                                        Label { text: "q=" + convertPage.audioVbrVal; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                    }
                                    AppSlider {
                                        Layout.fillWidth: true
                                        from: Number(convertPage.audioCap.vbrMin || 0)
                                        to: Number(convertPage.audioCap.vbrMax || 9)
                                        stepSize: 1
                                        value: convertPage.audioVbrVal
                                        onMoved: convertPage.audioVbrVal = Math.round(value)
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingAudio && convertPage.audioCap.supportsBitrate === true &&
                                             !(convertPage.audioCap.supportsVbrQuality === true && convertPage.audioRateModeIdx === 1)
                                    Layout.fillWidth: true; spacing: 5
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.audioBitrate")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.audioBitrate")) }
                                    }
                                    AppComboBox { id: aBitrateBox; Layout.fillWidth: true; model: convertPage.audioBitrateOptions; textRole: "label"; currentIndex: 3; onActivated: convertPage.markParamsDirty() }
                                }

                                ColumnLayout {
                                    visible: parent.encodingAudio && convertPage.audioCap.supportsBitrate === true &&
                                             !(convertPage.audioCap.supportsVbrQuality === true && convertPage.audioRateModeIdx === 1) &&
                                             aBitrateBox.currentIndex === convertPage.audioBitrateOptions.length - 1
                                    Layout.fillWidth: true; spacing: 5
                                    Label { text: (i18n.locale, i18n.tr("convert.customAudioBitrate")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    AppTextField {
                                        id: customABitrateField
                                        Layout.fillWidth: true
                                        text: "256"
                                        placeholderText: "32 ~ " + (convertPage.audioCap.maxBitrate || 1536) + " kbps"
                                        validator: IntValidator { bottom: 32; top: convertPage.audioCap.maxBitrate || 1536 }
                                        onTextEdited: convertPage.markParamsDirty()
                                    }
                                }

                                // FLAC / WavPack Compression Level
                                ColumnLayout {
                                    visible: parent.encodingAudio && convertPage.audioCap.supportsCompressionLevel === true
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("convert.audioCompLevel")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        Item { Layout.fillWidth: true }
                                        Label { text: String(convertPage.audioCompLevel); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                    }
                                    AppSlider {
                                        Layout.fillWidth: true
                                        from: 0
                                        to: Number(convertPage.audioCap.compressionMax || 12)
                                        stepSize: 1
                                        value: convertPage.audioCompLevel
                                        onMoved: convertPage.audioCompLevel = Math.round(value)
                                    }
                                }

                                // Opus VBR Mode & Application
                                RowLayout {
                                    visible: parent.encodingAudio && convertPage.audioCap.isOpus === true
                                    Layout.fillWidth: true; spacing: 8
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 5
                                        Label { text: (i18n.locale, i18n.tr("convert.opusVbr")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        AppComboBox {
                                            Layout.fillWidth: true
                                            model: [
                                                { id: "on", label: "VBR" },
                                                { id: "constrained", label: "CVBR" },
                                                { id: "off", label: "CBR" }
                                            ]
                                            textRole: "label"
                                            onActivated: (idx) => convertPage.opusVbrMode = model[idx].id
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 5
                                        Label { text: (i18n.locale, i18n.tr("convert.opusApp")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        AppComboBox {
                                            Layout.fillWidth: true
                                            model: [
                                                { id: "audio", label: (i18n.locale, i18n.tr("convert.opusAudio")) },
                                                { id: "voip", label: (i18n.locale, i18n.tr("convert.opusVoip")) },
                                                { id: "lowdelay", label: (i18n.locale, i18n.tr("convert.opusLowDelay")) }
                                            ]
                                            textRole: "label"
                                            onActivated: (idx) => convertPage.opusApplication = model[idx].id
                                        }
                                    }
                                }

                                // AAC Profile
                                ColumnLayout {
                                    visible: parent.encodingAudio && convertPage.audioCap.isAac === true
                                    Layout.fillWidth: true; spacing: 5
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.aacProfile")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.aacProfile")) }
                                    }
                                    AppComboBox {
                                        Layout.fillWidth: true
                                        model: [
                                            { id: "auto", label: "auto" },
                                            { id: "aac_low", label: "AAC-LC" },
                                            { id: "aac_he", label: "HE-AAC" },
                                            { id: "aac_he_v2", label: "HE-AAC v2" }
                                        ]
                                        textRole: "label"
                                        onActivated: (idx) => convertPage.aacProfile = model[idx].id
                                    }
                                }

                                RowLayout {
                                    visible: parent.encodingAudio; Layout.fillWidth: true; spacing: 8
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 5
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label { text: (i18n.locale, i18n.tr("convert.sampleRate")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.sampleRate")) }
                                        }
                                        AppComboBox { id: sampleRateBox; Layout.fillWidth: true; enabled: !convertPage.codecAudioLocked; model: convertPage.sampleRateOptions; textRole: "label"; onActivated: convertPage.markParamsDirty() }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 5
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label { text: (i18n.locale, i18n.tr("convert.channels")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.channels")) }
                                        }
                                        AppComboBox { id: channelsBox; Layout.fillWidth: true; enabled: !convertPage.codecAudioLocked; model: convertPage.channelOptions; textRole: "label"; onActivated: convertPage.markParamsDirty() }
                                    }
                                }

                                ColumnLayout {
                                    visible: parent.encodingAudio && sampleRateBox.currentIndex === convertPage.sampleRateOptions.length - 1
                                    Layout.fillWidth: true; spacing: 5
                                    Label { text: (i18n.locale, i18n.tr("convert.customSampleRate")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    AppTextField { id: customSampleRateField; Layout.fillWidth: true; text: "48000"; enabled: !convertPage.codecAudioLocked; placeholderText: "8000 ~ 384000 Hz"; validator: IntValidator { bottom: 8000; top: 384000 }
                                        onTextEdited: convertPage.markParamsDirty() }
                                }
                            }

                            // --- Sub-tab 2: Mixing (Volume, 5-Band EQ, Simple Reverb, Dynamics) ---
                            ColumnLayout {
                                id: mixTabCol
                                visible: convertPage.inspectorTab === 2
                                opacity: visible ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                Layout.fillWidth: true; spacing: 12

                                readonly property bool encodingAudio: convertPage.selectedAudioCodecId() !== "none" && convertPage.selectedAudioCodecId() !== "copy"

                                Rectangle {
                                    visible: !mixTabCol.encodingAudio
                                    Layout.fillWidth: true
                                    implicitHeight: mixWarnLbl.implicitHeight + 16
                                    radius: 10
                                    color: Qt.rgba(0.95, 0.65, 0.15, 0.14)
                                    border.width: 1; border.color: Qt.rgba(0.95, 0.65, 0.15, 0.40)
                                    Label {
                                        id: mixWarnLbl
                                        anchors.fill: parent; anchors.margins: 8
                                        wrapMode: Text.WordWrap
                                        text: (i18n.locale, i18n.tr("mix.needEncodeHint"))
                                        color: theme.textColor; font.pixelSize: 11
                                    }
                                }

                                // 1. Master Volume & 5-Band Equalizer
                                Card {
                                    Layout.fillWidth: true
                                    enabled: mixTabCol.encodingAudio
                                    opacity: enabled ? 1.0 : 0.55
                                    subtle: true
                                    contentPadding: 12; contentSpacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("convert.eqTitle")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.eq")) }
                                        Item { Layout.fillWidth: true }
                                        PillButton {
                                            text: (i18n.locale, i18n.tr("common.reset"))
                                            verticalPadding: 3; horizontalPadding: 8
                                            onClicked: { convertPage.eqBands = [0, 0, 0, 0, 0]; volumeSlider.value = 0 }
                                        }
                                    }

                                    Flow {
                                        Layout.fillWidth: true; spacing: 5
                                        Repeater {
                                            model: convertPage.eqPresets
                                            delegate: PillButton {
                                                text: modelData.label
                                                verticalPadding: 3; horizontalPadding: 8
                                                onClicked: { convertPage.eqBands = modelData.bands.slice(); convertPage.hasUnsavedChanges = true }
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 3
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label { text: (i18n.locale, i18n.tr("convert.volumeGain")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.volume")) }
                                            Item { Layout.fillWidth: true }
                                            Label { text: convertPage.masterVolumeMuted ? "−∞ dB" : ((volumeSlider.value > 0 ? "+" : "") + (Math.round(volumeSlider.value * 2) / 2).toFixed(1) + " dB"); color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                        }
                                        AppSlider { id: volumeSlider; Layout.fillWidth: true; from: -60; to: 20; stepSize: 0.5; value: 0; onMoved: { convertPage.hasUnsavedChanges = true; convertPage.scheduleMixUpdate() } }
                                    }

                                    Repeater {
                                        model: 5
                                        delegate: RowLayout {
                                            Layout.fillWidth: true; spacing: 8
                                            Label { Layout.preferredWidth: 40; text: convertPage.eqLabels[index]; color: theme.mutedTextColor; font.pixelSize: 11 }
                                            AppSlider {
                                                Layout.fillWidth: true; from: -12; to: 12; stepSize: 0.5
                                                value: convertPage.eqBands[index]
                                                onMoved: convertPage.setEqBand(index, value)
                                            }
                                            Label {
                                                Layout.preferredWidth: 40; horizontalAlignment: Text.AlignRight
                                                text: (convertPage.eqBands[index] > 0 ? "+" : "") + convertPage.eqBands[index].toFixed(1)
                                                color: theme.textColor; font.pixelSize: 11; font.family: "monospace"
                                            }
                                        }
                                    }
                                }

                                // 2. Simple Reverb (简易混响)
                                Card {
                                    Layout.fillWidth: true
                                    enabled: mixTabCol.encodingAudio
                                    opacity: enabled ? 1.0 : 0.55
                                    subtle: true
                                    contentPadding: 12; contentSpacing: 9

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("mix.reverbTitle")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.reverb")) }
                                        Item { Layout.fillWidth: true }
                                        PillButton {
                                            visible: convertPage.reverbPreset !== "none"
                                            text: (i18n.locale, i18n.tr("common.reset"))
                                            verticalPadding: 3; horizontalPadding: 8
                                            onClicked: { convertPage.reverbPreset = "none"; convertPage.reverbWet = 35; convertPage.reverbDelayMs = 60; convertPage.reverbDecay = 0.40 }
                                        }
                                    }

                                    Flow {
                                        Layout.fillWidth: true; spacing: 6
                                        Repeater {
                                            model: convertPage.reverbPresets
                                            delegate: PillButton {
                                                text: modelData.label
                                                active: convertPage.reverbPreset === modelData.id
                                                verticalPadding: 4; horizontalPadding: 9
                                                onClicked: { convertPage.reverbPreset = modelData.id; convertPage.hasUnsavedChanges = true }
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        visible: convertPage.reverbPreset !== "none"
                                        Layout.fillWidth: true; spacing: 3
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label { text: (i18n.locale, i18n.tr("mix.reverbWet")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                            Item { Layout.fillWidth: true }
                                            Label { text: convertPage.reverbWet + "%"; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                        }
                                        AppSlider { Layout.fillWidth: true; from: 5; to: 100; stepSize: 1; value: convertPage.reverbWet; onMoved: { convertPage.reverbWet = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                    }

                                    ColumnLayout {
                                        visible: convertPage.reverbPreset === "custom"
                                        Layout.fillWidth: true; spacing: 3
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label { text: (i18n.locale, i18n.tr("mix.reverbDelay")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                            Item { Layout.fillWidth: true }
                                            Label { text: convertPage.reverbDelayMs + " ms"; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                        }
                                        AppSlider { Layout.fillWidth: true; from: 15; to: 250; stepSize: 5; value: convertPage.reverbDelayMs; onMoved: { convertPage.reverbDelayMs = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                    }

                                    ColumnLayout {
                                        visible: convertPage.reverbPreset === "custom"
                                        Layout.fillWidth: true; spacing: 3
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label { text: (i18n.locale, i18n.tr("mix.reverbDecay")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                            Item { Layout.fillWidth: true }
                                            Label { text: Math.round(convertPage.reverbDecay * 100) + "%"; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
                                        }
                                        AppSlider { Layout.fillWidth: true; from: 0.05; to: 0.85; stepSize: 0.05; value: convertPage.reverbDecay; onMoved: { convertPage.reverbDecay = Math.round(value * 20) / 20; convertPage.hasUnsavedChanges = true } }
                                    }
                                }

                                // 3. Dynamics (压缩器 / 限制器 / 响度标准化)
                                Card {
                                    Layout.fillWidth: true
                                    enabled: mixTabCol.encodingAudio
                                    opacity: enabled ? 1.0 : 0.55
                                    subtle: true
                                    contentPadding: 12; contentSpacing: 10

                                    Label { text: (i18n.locale, i18n.tr("mix.dynamicsTitle")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }

                                    // Compressor
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("mix.compressor")); color: theme.textColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.compressor")) }
                                        AppSwitch { checked: convertPage.compEnabled; onToggled: { convertPage.compEnabled = checked; convertPage.hasUnsavedChanges = true } }
                                    }

                                    ColumnLayout {
                                        visible: convertPage.compEnabled
                                        Layout.fillWidth: true; spacing: 6

                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 2
                                            RowLayout {
                                                Layout.fillWidth: true
                                                Label { text: (i18n.locale, i18n.tr("mix.threshold")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                Item { Layout.fillWidth: true }
                                                Label { text: convertPage.compThresholdDb.toFixed(0) + " dB"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
                                            }
                                            AppSlider { Layout.fillWidth: true; from: -40; to: 0; stepSize: 1; value: convertPage.compThresholdDb; onMoved: { convertPage.compThresholdDb = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 2
                                            RowLayout {
                                                Layout.fillWidth: true
                                                Label { text: (i18n.locale, i18n.tr("mix.ratio")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                Item { Layout.fillWidth: true }
                                                Label { text: convertPage.compRatio.toFixed(1) + ":1"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
                                            }
                                            AppSlider { Layout.fillWidth: true; from: 1.5; to: 20; stepSize: 0.5; value: convertPage.compRatio; onMoved: { convertPage.compRatio = Math.round(value * 2) / 2; convertPage.hasUnsavedChanges = true } }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true; spacing: 8
                                            ColumnLayout {
                                                Layout.fillWidth: true; spacing: 2
                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    Label { text: (i18n.locale, i18n.tr("mix.attack")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                    Item { Layout.fillWidth: true }
                                                    Label { text: convertPage.compAttackMs + "ms"; color: theme.textColor; font.pixelSize: 10; font.family: "monospace" }
                                                }
                                                AppSlider { Layout.fillWidth: true; from: 5; to: 100; stepSize: 5; value: convertPage.compAttackMs; onMoved: { convertPage.compAttackMs = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true; spacing: 2
                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    Label { text: (i18n.locale, i18n.tr("mix.release")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                    Item { Layout.fillWidth: true }
                                                    Label { text: convertPage.compReleaseMs + "ms"; color: theme.textColor; font.pixelSize: 10; font.family: "monospace" }
                                                }
                                                AppSlider { Layout.fillWidth: true; from: 50; to: 500; stepSize: 25; value: convertPage.compReleaseMs; onMoved: { convertPage.compReleaseMs = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                            }
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 2
                                            RowLayout {
                                                Layout.fillWidth: true
                                                Label { text: (i18n.locale, i18n.tr("mix.makeup")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                                Item { Layout.fillWidth: true }
                                                Label { text: "+" + convertPage.compMakeupDb.toFixed(1) + " dB"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
                                            }
                                            AppSlider { Layout.fillWidth: true; from: 0; to: 18; stepSize: 0.5; value: convertPage.compMakeupDb; onMoved: { convertPage.compMakeupDb = Math.round(value * 2) / 2; convertPage.hasUnsavedChanges = true } }
                                        }
                                    }

                                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

                                    // Limiter
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("mix.limiter")); color: theme.textColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.limiter")) }
                                        AppSwitch { checked: convertPage.limiterEnabled; onToggled: { convertPage.limiterEnabled = checked; convertPage.hasUnsavedChanges = true } }
                                    }

                                    ColumnLayout {
                                        visible: convertPage.limiterEnabled
                                        Layout.fillWidth: true; spacing: 2
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label { text: (i18n.locale, i18n.tr("mix.ceiling")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                            Item { Layout.fillWidth: true }
                                            Label { text: convertPage.limiterCeilingDb.toFixed(1) + " dB"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
                                        }
                                        AppSlider { Layout.fillWidth: true; from: -12; to: 0; stepSize: 0.5; value: convertPage.limiterCeilingDb; onMoved: { convertPage.limiterCeilingDb = Math.round(value * 2) / 2; convertPage.hasUnsavedChanges = true } }
                                    }

                                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

                                    // Loudness Normalization
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("mix.loudnorm")); color: theme.textColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.loudnorm")) }
                                        AppSwitch { checked: convertPage.loudnormEnabled; onToggled: { convertPage.loudnormEnabled = checked; convertPage.hasUnsavedChanges = true } }
                                    }

                                    ColumnLayout {
                                        visible: convertPage.loudnormEnabled
                                        Layout.fillWidth: true; spacing: 2
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label { text: (i18n.locale, i18n.tr("mix.targetLufs")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                            Item { Layout.fillWidth: true }
                                            Label { text: convertPage.loudnormI.toFixed(1) + " LUFS"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
                                        }
                                        AppSlider { Layout.fillWidth: true; from: -24; to: -9; stepSize: 0.5; value: convertPage.loudnormI; onMoved: { convertPage.loudnormI = Math.round(value * 2) / 2; convertPage.hasUnsavedChanges = true } }
                                    }
                                }
                            }

                            // --- Sub-tab 3: Video FX (Rotate, Flip, Crop, Color, Filters) ---
                            ColumnLayout {
                                visible: convertPage.inspectorTab === 3
                                opacity: visible ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                Layout.fillWidth: true; spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 6
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.transform")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.transform")) }
                                    }
                                    Flow {
                                        Layout.fillWidth: true; spacing: 6
                                        PillButton { text: "0°"; active: convertPage.vRotateDeg === 0; horizontalPadding: 10; verticalPadding: 4; onClicked: { convertPage.vRotateDeg = 0; convertPage.hasUnsavedChanges = true } }
                                        PillButton { text: "+90°"; active: convertPage.vRotateDeg === 90; horizontalPadding: 10; verticalPadding: 4; onClicked: { convertPage.vRotateDeg = 90; convertPage.hasUnsavedChanges = true } }
                                        PillButton { text: "180°"; active: convertPage.vRotateDeg === 180; horizontalPadding: 10; verticalPadding: 4; onClicked: { convertPage.vRotateDeg = 180; convertPage.hasUnsavedChanges = true } }
                                        PillButton { text: "-90°"; active: convertPage.vRotateDeg === -90; horizontalPadding: 10; verticalPadding: 4; onClicked: { convertPage.vRotateDeg = -90; convertPage.hasUnsavedChanges = true } }
                                        PillButton { iconName: "arrows-alt-h"; text: (i18n.locale, i18n.tr("pictures.flipH")); active: convertPage.vFlipH; horizontalPadding: 10; verticalPadding: 4; onClicked: { convertPage.vFlipH = !convertPage.vFlipH; convertPage.hasUnsavedChanges = true } }
                                        PillButton { iconName: "arrows-alt-v"; text: (i18n.locale, i18n.tr("pictures.flipV")); active: convertPage.vFlipV; horizontalPadding: 10; verticalPadding: 4; onClicked: { convertPage.vFlipV = !convertPage.vFlipV; convertPage.hasUnsavedChanges = true } }
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 6
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("convert.videoCrop")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.crop")) }
                                        Item { Layout.fillWidth: true }
                                        PillButton {
                                            visible: convertPage.sourceDispW > 0 && convertPage.sourceDispH > 0
                                            active: (parseInt(vCropW.text) || 0) > 0 && (parseInt(vCropH.text) || 0) > 0
                                            iconName: "crop-alt"
                                            verticalPadding: 3; horizontalPadding: 8
                                            text: ((parseInt(vCropW.text) || 0) > 0 && (parseInt(vCropH.text) || 0) > 0)
                                                  ? (i18n.locale, i18n.tr("convert.clearCropBox"))
                                                  : (i18n.locale, i18n.tr("convert.enableCropBox"))
                                            onClicked: {
                                                if ((parseInt(vCropW.text) || 0) > 0 && (parseInt(vCropH.text) || 0) > 0) {
                                                    vCropX.text = "0"; vCropY.text = "0"; vCropW.text = "0"; vCropH.text = "0"
                                                } else {
                                                    const sw = Math.round(convertPage.sourceDispW)
                                                    const sh = Math.round(convertPage.sourceDispH)
                                                    const cw = Math.max(16, Math.round(sw * 0.7))
                                                    const ch = Math.max(16, Math.round(sh * 0.7))
                                                    vCropX.text = String(Math.round((sw - cw) / 2))
                                                    vCropY.text = String(Math.round((sh - ch) / 2))
                                                    vCropW.text = String(cw)
                                                    vCropH.text = String(ch)
                                                }
                                                convertPage.hasUnsavedChanges = true
                                            }
                                        }
                                    }
                                    GridLayout {
                                        Layout.fillWidth: true; columns: 2; columnSpacing: 8; rowSpacing: 6
                                        AppTextField { id: vCropX; Layout.fillWidth: true; text: "0"; placeholderText: "X"; validator: IntValidator { bottom: 0; top: 15360 } onTextEdited: convertPage.hasUnsavedChanges = true }
                                        AppTextField { id: vCropY; Layout.fillWidth: true; text: "0"; placeholderText: "Y"; validator: IntValidator { bottom: 0; top: 8640 } onTextEdited: convertPage.hasUnsavedChanges = true }
                                        AppTextField { id: vCropW; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("convert.cropWidthPlaceholder")); validator: IntValidator { bottom: 0; top: 15360 } onTextEdited: convertPage.hasUnsavedChanges = true }
                                        AppTextField { id: vCropH; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("convert.cropHeightPlaceholder")); validator: IntValidator { bottom: 0; top: 8640 } onTextEdited: convertPage.hasUnsavedChanges = true }
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 6
                                    Label { text: (i18n.locale, i18n.tr("pictures.filterPresets")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    Flow {
                                        Layout.fillWidth: true; spacing: 6
                                        Repeater {
                                            model: convertPage.vFilterList
                                            delegate: PillButton {
                                                text: modelData.label
                                                active: convertPage.vFilterPreset === modelData.id
                                                horizontalPadding: 10; verticalPadding: 4
                                                onClicked: { convertPage.vFilterPreset = modelData.id; convertPage.hasUnsavedChanges = true }
                                            }
                                        }
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("pictures.brightness")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        Item { Layout.fillWidth: true }
                                        Label { text: convertPage.vBrightness; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                    }
                                    AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: convertPage.vBrightness; onMoved: { convertPage.vBrightness = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("pictures.contrast")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        Item { Layout.fillWidth: true }
                                        Label { text: convertPage.vContrast; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                    }
                                    AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: convertPage.vContrast; onMoved: { convertPage.vContrast = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("pictures.saturation")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        Item { Layout.fillWidth: true }
                                        Label { text: convertPage.vSaturation; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                    }
                                    AppSlider { Layout.fillWidth: true; from: -100; to: 100; stepSize: 1; value: convertPage.vSaturation; onMoved: { convertPage.vSaturation = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("pictures.blur")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        Item { Layout.fillWidth: true }
                                        Label { text: convertPage.vBlurRadius; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                    }
                                    AppSlider { Layout.fillWidth: true; from: 0; to: 20; stepSize: 1; value: convertPage.vBlurRadius; onMoved: { convertPage.vBlurRadius = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 8
                                        enabled: convertPage.vBlurRadius > 0
                                        Label { text: (i18n.locale, i18n.tr("common.blurAlgo")); color: theme.mutedTextColor; font.pixelSize: 11 }
                                        AppComboBox {
                                            Layout.fillWidth: true
                                            textRole: "label"
                                            model: [
                                                { id: "gaussian", label: (i18n.locale, i18n.tr("blurAlgo.gaussian")) },
                                                { id: "box", label: (i18n.locale, i18n.tr("blurAlgo.box")) },
                                                { id: "avg", label: (i18n.locale, i18n.tr("blurAlgo.avg")) }
                                            ]
                                            currentIndex: convertPage.vBlurAlgo === "box" ? 1 : (convertPage.vBlurAlgo === "avg" ? 2 : 0)
                                            onActivated: (idx) => {
                                                convertPage.vBlurAlgo = model[idx].id
                                                convertPage.hasUnsavedChanges = true
                                            }
                                        }
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: (i18n.locale, i18n.tr("pictures.sharpen")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        Item { Layout.fillWidth: true }
                                        Label { text: convertPage.vSharpen + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                    }
                                    AppSlider { Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: convertPage.vSharpen; onMoved: { convertPage.vSharpen = Math.round(value); convertPage.hasUnsavedChanges = true } }
                                }
                            }

                            // --- Sub-tab 4: Single-Segment Trim, Independent Reverse & Advanced ---
                            ColumnLayout {
                                visible: convertPage.inspectorTab === 4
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
                                        AppTextField { Layout.fillWidth: true; text: convertPage.startSec > 0 ? String(convertPage.startSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
                                        onEditingFinished: convertPage.applyTrimStart(text) }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 4
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label { text: (i18n.locale, i18n.tr("convert.endTime")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.trimEnd")) }
                                        }
                                        AppTextField { Layout.fillWidth: true; text: convertPage.endSec > 0 ? String(convertPage.endSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
                                        onEditingFinished: convertPage.applyTrimEnd(text) }
                                    }
                                }

                                // Independent Video & Audio Reverse toggles
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.reverseVideo")); color: theme.textColor; font.pixelSize: 13 }
                                    AppSwitch { checked: convertPage.reverseVideo; onToggled: { convertPage.reverseVideo = checked; convertPage.hasUnsavedChanges = true } }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.reverseAudio")); color: theme.textColor; font.pixelSize: 13 }
                                    AppSwitch { checked: convertPage.reverseAudio; onToggled: { convertPage.reverseAudio = checked; convertPage.hasUnsavedChanges = true } }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.stripMeta")); color: theme.textColor; font.pixelSize: 13 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.stripMeta")) }
                                    AppSwitch { id: stripMetaSwitch; checked: false; onToggled: convertPage.markParamsDirty() }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.extraArgs")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.extraArgs")) }
                                    }
                                    AppTextField { id: extraArgsField; Layout.fillWidth: true; placeholderText: "-tune animation"; onTextEdited: convertPage.markParamsDirty() }
                                }
                            }
                        }

                        // ================= MODE 1: EXTRACT FRAMES =================
                        ColumnLayout {
                            visible: convertPage.studioMode === 1
                            opacity: visible ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                            Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                            spacing: 12

                            RowLayout {
                                Layout.fillWidth: true; spacing: 8
                                PillButton { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("frames.single")); active: !convertPage.batchFrameMode; onClicked: convertPage.batchFrameMode = false }
                                PillButton { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("frames.batch")); active: convertPage.batchFrameMode; onClicked: convertPage.batchFrameMode = true }
                            }
                            ColumnLayout {
                                visible: !convertPage.batchFrameMode; Layout.fillWidth: true; spacing: 5
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("frames.timestamp")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    Item { Layout.fillWidth: true }
                                    PillButton { horizontalPadding: 8; verticalPadding: 4; text: (i18n.locale, i18n.tr("frames.usePlayhead")); onClicked: convertPage.frameTimestampSec = Number((mediaPlayer.position / 1000.0).toFixed(2)) }
                                }
                                AppTextField {
                                    Layout.fillWidth: true
                                    text: String(convertPage.frameTimestampSec)
                                    onEditingFinished: {
                                        const sec = Math.max(0, parseFloat(text) || 0)
                                        convertPage.frameTimestampSec = sec
                                        convertPage.seekToMs(sec * 1000.0, true)
                                    }
                                }
                            }
                            RowLayout {
                                visible: convertPage.batchFrameMode; Layout.fillWidth: true; spacing: 8
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    Label { text: (i18n.locale, i18n.tr("frames.fps")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    AppTextField { id: batchFpsField; Layout.fillWidth: true; text: "1"; validator: DoubleValidator { bottom: 0.01; top: 120; decimals: 3 } }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    Label { text: (i18n.locale, i18n.tr("frames.prefix")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    AppTextField { id: framePrefixField; Layout.fillWidth: true; text: "frame" }
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 5
                                Label { text: (i18n.locale, i18n.tr("pictures.outputFormat")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                AppComboBox { id: frameFmtBox; Layout.fillWidth: true; model: ["PNG", "JPG", "WebP"]; onCurrentIndexChanged: convertPage.updateOutputSuggestion() }
                            }
                            ColumnLayout {
                                visible: !convertPage.batchFrameMode && frameFmtBox.currentIndex > 0; Layout.fillWidth: true; spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("pictures.quality")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    Item { Layout.fillWidth: true }
                                    Label { text: Math.round(frameQualitySlider.value) + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                }
                                AppSlider { id: frameQualitySlider; Layout.fillWidth: true; from: 10; to: 100; stepSize: 1; value: 92 }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 5
                                Label { text: (i18n.locale, i18n.tr("pictures.resize")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                RowLayout {
                                    Layout.fillWidth: true; spacing: 8
                                    AppTextField { id: frameWField; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("convert.placeholderWidth")) }
                                    Label { text: "×"; color: theme.mutedTextColor }
                                    AppTextField { id: frameHField; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("convert.placeholderHeight")) }
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 5
                                RowLayout {
                                    spacing: 4
                                    Label { text: (i18n.locale, i18n.tr("common.scaleAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("common.help.scaleAlgo")) }
                                }
                                AppComboBox { id: frameScaleBox; Layout.fillWidth: true; model: convertPage.scaleAlgoOptions; textRole: "label" }
                            }
                        }

                        // ================= MODE 2: GIF =================
                        ColumnLayout {
                            visible: convertPage.studioMode === 2
                            opacity: visible ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                            Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
                            spacing: 12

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
                                    AppTextField { Layout.fillWidth: true; text: convertPage.startSec > 0 ? String(convertPage.startSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
                                        onEditingFinished: convertPage.applyTrimStart(text) }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { text: (i18n.locale, i18n.tr("convert.endTime")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.trimEnd")) }
                                    }
                                    AppTextField { Layout.fillWidth: true; text: convertPage.endSec > 0 ? String(convertPage.endSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
                                        onEditingFinished: convertPage.applyTrimEnd(text) }
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: (i18n.locale, i18n.tr("gif.fps")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    Item { Layout.fillWidth: true }
                                    Label { text: Math.round(gifFpsSlider.value) + " fps"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                                }
                                AppSlider { id: gifFpsSlider; Layout.fillWidth: true; from: 5; to: 30; stepSize: 1; value: 15 }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 5
                                Label { text: (i18n.locale, i18n.tr("gif.width")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                AppTextField { id: gifWidthField; Layout.fillWidth: true; text: "480"; validator: IntValidator { bottom: 64; top: 3840 } }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 5
                                RowLayout {
                                    spacing: 4
                                    Label { text: (i18n.locale, i18n.tr("common.scaleAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
                                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("common.help.scaleAlgo")) }
                                }
                                AppComboBox { id: gifScaleBox; Layout.fillWidth: true; model: convertPage.scaleAlgoOptions; textRole: "label" }
                            }
                        }

                        Item { Layout.preferredHeight: 14 }
                    }
                }

                // Shared Pinned Output Path Footer (always visible across all studio modes & sub-tabs)
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 16; Layout.rightMargin: 16
                    Layout.topMargin: 10; Layout.bottomMargin: 12
                    spacing: 5

                    readonly property bool isBatchFrames: convertPage.studioMode === 1 && convertPage.batchFrameMode
                    readonly property bool isBatchDir: convertPage.batchMode || isBatchFrames

                    Label {
                        text: parent.isBatchDir
                              ? (i18n.locale, i18n.tr("frames.outputDir"))
                              : (i18n.locale, i18n.tr("convert.outputPath"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                    }

                    RowLayout {
                        Layout.fillWidth: true; spacing: 6
                        AppTextField {
                            Layout.fillWidth: true
                            text: convertPage.batchMode
                                  ? convertPage.batchMediaOutputDir
                                  : ((convertPage.studioMode === 1 && convertPage.batchFrameMode)
                                     ? convertPage.batchOutputDir
                                     : convertPage.stripPathExt(convertPage.outputPath))
                            placeholderText: convertPage.batchMode
                                             ? (i18n.locale, i18n.tr("batch.sameAsSource"))
                                             : (i18n.locale, i18n.tr("convert.outputPlaceholder"))
                            onTextEdited: {
                                if (convertPage.batchMode) {
                                    convertPage.batchMediaOutputDir = text
                                } else if (convertPage.studioMode === 1 && convertPage.batchFrameMode) {
                                    convertPage.batchOutputDir = text
                                } else {
                                    convertPage.applyOutputStem(text)
                                }
                            }
                        }
                        Rectangle {
                            visible: !parent.parent.isBatchDir
                            radius: 8
                            color: theme.subtleColor
                            border.width: 1
                            border.color: theme.borderColor
                            implicitWidth: mediaExtBadge.implicitWidth + 14
                            implicitHeight: 34
                            Label {
                                id: mediaExtBadge
                                anchors.centerIn: parent
                                text: "." + convertPage.currentOutputExt().toLowerCase()
                                color: theme.accentTextColor
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                        }
                        PillButton {
                            iconName: "folder-open"; horizontalPadding: 10
                            onClicked: {
                                const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr(convertPage.batchMode ? "batch.selectOutputDir" : "convert.selectOutputDir")))
                                if (!folder || folder.length === 0) return
                                if (convertPage.batchMode) {
                                    convertPage.batchMediaOutputDir = folder
                                } else if (convertPage.studioMode === 1 && convertPage.batchFrameMode) {
                                    convertPage.batchOutputDir = folder
                                } else if (convertPage.inputPath.length > 0) {
                                    const stem = sysfetch.baseName(convertPage.outputPath.length > 0 ? convertPage.outputPath : convertPage.inputPath)
                                    convertPage.userEditedOutputStem = true
                                    convertPage.outputPath = sysfetch.joinPath(folder, stem + "." + convertPage.currentOutputExt())
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: dockCol.implicitHeight + 20
        color: theme.surfaceColor

        ColumnLayout {
            id: dockCol
            anchors.fill: parent
            anchors.leftMargin: 22; anchors.rightMargin: 22; anchors.topMargin: 10; anchors.bottomMargin: 10
            spacing: 7

            AppProgressBar {
                Layout.fillWidth: true
                visible: taskQueue.running
                value: taskQueue.currentProgress
                paused: taskQueue.paused
            }

            Label {
                Layout.fillWidth: true
                visible: convertPage.combinationError.length > 0
                text: convertPage.combinationError
                color: "#E59400"
                font.pixelSize: 11
                elide: Text.ElideRight
            }

            RowLayout {
                Layout.fillWidth: true; spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true; spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: convertPage.currentArgs().length > 0 ? ffmpeg.formatCommand(convertPage.currentArgs()) : (i18n.locale, i18n.tr("convert.commandPlaceholder"))
                        color: theme.mutedTextColor; font.family: "monospace"; font.pixelSize: 11; elide: Text.ElideMiddle
                    }
                    Label {
                        visible: taskQueue.running || convertPage.lastExportedPath.length > 0
                        text: taskQueue.running
                              ? (taskQueue.currentTitle + " · "
                                 + (taskQueue.currentProgress > 0.0005 && taskQueue.currentProgress < 0.1
                                    ? (taskQueue.currentProgress * 100).toFixed(1) + "%"
                                    : Math.round(taskQueue.currentProgress * 100) + "%")
                                 + (taskQueue.runningEta.length > 0 ? (" · " + (i18n.locale, i18n.tr("queue.eta")) + " " + taskQueue.runningEta) : "")
                                 + (taskQueue.runningCount > 1 ? (" · " + taskQueue.runningCount + "×") : ""))
                              : ((i18n.locale, i18n.tr("status.completed")) + " · " + sysfetch.fileName(convertPage.lastExportedPath))
                        color: taskQueue.running ? theme.accentTextColor : "#2EB872"
                        font.pixelSize: 11; font.weight: Font.Medium; elide: Text.ElideRight
                    }
                }

                PillButton {
                    visible: convertPage.currentArgs().length > 0
                    iconName: convertPage.commandCopied ? "check" : "copy"
                    text: convertPage.commandCopied
                          ? (i18n.locale, i18n.tr("common.copied"))
                          : (i18n.locale, i18n.tr("common.copyCommand"))
                    verticalPadding: 6
                    onClicked: {
                        sysfetch.copyToClipboard(ffmpeg.formatCommand(convertPage.currentArgs()))
                        convertPage.commandCopied = true
                        commandCopyTimer.restart()
                    }
                }
                PillButton { visible: convertPage.lastExportedPath.length > 0 && sysfetch.pathExists(convertPage.lastExportedPath); iconName: "external-link-alt"; text: (i18n.locale, i18n.tr("common.openFile")); verticalPadding: 6; onClicked: sysfetch.openInDefaultApp(convertPage.lastExportedPath) }
                PillButton { visible: convertPage.lastExportedPath.length > 0 && sysfetch.pathExists(convertPage.lastExportedPath); iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.revealFile")); verticalPadding: 6; onClicked: sysfetch.revealInFileManager(convertPage.lastExportedPath) }
                PillButton {
                    primary: true
                    enabled: convertPage.combinationError.length === 0 &&
                             (convertPage.batchMode ? convertPage.batchMeta.eligible > 0
                                                    : convertPage.currentArgs().length > 0)
                    iconName: "plus"
                    text: convertPage.batchMode
                          ? ((i18n.locale, i18n.tr("batch.enqueueAll")) + " (" + convertPage.batchMeta.eligible + ")")
                          : (i18n.locale, i18n.tr("queue.addAndRun"))
                    horizontalPadding: 18
                    onClicked: convertPage.enqueueCurrentTask()
                }
            }
        }
    }

}
