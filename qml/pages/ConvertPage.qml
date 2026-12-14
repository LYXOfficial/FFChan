import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtQml.Models
import "../components"
import "../components/ScaleAlgoLabels.js" as ScaleAlgoLabels
import "convert"
import "convert/ConvertSubtitleLogic.js" as SubtitleLogic
import "convert/ConvertCodecLogic.js" as CodecLogic
import "convert/ConvertFileLogic.js" as FileLogic
import "convert/ConvertArgsLogic.js" as ArgsLogic
ColumnLayout {
    id: convertPage
    spacing: 0
    // Compact swatch + hex field used by the inline subtitle style editor.
    property bool isActivePage: false; property var confirmDialog: null
    // Widget handles populated by the extracted components at creation time.
    property var padColorPicker: null; property var subtitleColorPicker: null
    property var fontPicker: null
    // Geometry/preview handles owned by the extracted components.
    readonly property var videoViewport: workspace.viewport; readonly property var videoSurface: workspace.surface
    readonly property var seekSlider: workspace.transport.seekBar; readonly property var previewVolSlider: workspace.transport.volumeBar
    // Playback pipeline handles assigned by ConvertPlayback.
    property var mediaPlayer: null; property var firstFrameTimer: null
    property var seekDebounce: null; property var liveMixDebounce: null
    property var liveMixErrorTimer: null; property var subtitlePreviewTimer: null
    // Context singletons for the imported .js logic modules (which cannot see
    // QML context properties).
    readonly property var ffmpegRef: ffmpeg; readonly property var sysfetchRef: sysfetch
    readonly property var taskQueueRef: taskQueue; readonly property var i18nRef: i18n
    readonly property var subtitleTrackModel: trackModel
    ConvertLocalizedLogic { id: localizedLogic; page: convertPage }
    ConvertFileLocalizedLogic { id: fileLocalizedLogic; page: convertPage }
    ConvertCodecLocalizedLogic { id: codecLocalizedLogic; page: convertPage }
    ConvertDerivedState { id: derivedState; page: convertPage }
    ConvertOptionLists { id: optionLists; page: convertPage }
    // Widget handles assigned by the extracted inspector sections.
    property var videoCodecBox: null; property var hlsTimeField: null
    property var hlsListSizeField: null; property var hlsSegmentTypeBox: null
    property var subtitleModeBox: null; property var subtitleTrackRepeater: null
    property var rateModeBox: null; property var crfSlider: null
    property var vBitrateField: null; property var resPresetBox: null
    property var customWidthField: null; property var customHeightField: null
    property var fpsBox: null; property var customFpsField: null
    property var scaleAlgoBox: null; property var speedPresetBox: null
    property var pixFmtBox: null; property var threadLimitSpin: null
    property var faststartSwitch: null; property var audioCodecBox: null
    property var aBitrateBox: null; property var customABitrateField: null
    property var sampleRateBox: null; property var customSampleRateField: null
    property var channelsBox: null; property var volumeSlider: null
    property var vCropX: null; property var vCropY: null
    property var vCropW: null; property var vCropH: null
    property var stripMetaSwitch: null; property var extraArgsField: null
    property var batchFpsField: null; property var framePrefixField: null
    property var frameFmtBox: null; property var frameQualitySlider: null
    property var frameWField: null; property var frameHField: null
    property var frameScaleBox: null; property var gifFpsSlider: null
    property var gifWidthField: null; property var gifScaleBox: null
    function deferResetVideoView() { Qt.callLater(convertPage.resetVideoView) }
    property var inspectorScroll: null; property int studioMode: 0
    property int inspectorTab: 0; property string inputPath: ""
    property string outputPath: ""; property bool userEditedOutputStem: false
    // Target-bitrate field: untouched => follow each source video (single or per
    // batch entry); once the user edits/applies a value it wins for every entry.
    property bool bitrateUserEdited: false; property string batchOutputDir: ""
    property var batchEntries: []; property int batchActiveIndex: 0
    property string batchMediaOutputDir: ""; property bool batchResFitNoUpscale: true
    property bool batchFpsCapOnly: true; readonly property bool batchMode: batchEntries.length >= 2
    readonly property bool batchHasVideo: derivedState.batchHasVideo; property string validationError: ""
    // Transient live-mix failure message (AudioPreviewEngine/FFmpeg stderr), shown
    // as an amber toast instead of being swallowed.
    property string liveMixError: ""; property string lastExportedPath: ""
    property bool hasUnsavedChanges: false
    // True while loadInputFile()/previewBatchItem() programmatically rewrites
    // the inspector controls; parameter-change handlers must not mark dirty then.
    property bool loadingFile: false; property bool commandCopied: false
    property var mediaInfo: ({ valid: false, hasVideo: false, hasAudio: false, duration: 0 })
    // True 1:1 Pixel Video Zoom & Pan
    property bool videoAutoFit: true; property real videoZoom: 1.0
    property real videoPanX: 0; property real videoPanY: 0
    property bool pendingFirstFrame: false
    // Video FX & Reverse state
    property int vRotateDeg: 0; property bool vFlipH: false
    property bool vFlipV: false; property bool reverseVideo: false
    property bool reverseAudio: false; property double videoSpeed: 1.0
    property double audioSpeed: 1.0; property string audioSpeedMode: "stretch"
    property int vBrightness: 0
    property int vContrast: 0; property int vSaturation: 0
    property string vFilterPreset: "none"; property int vBlurRadius: 0
    property string vBlurAlgo: "gaussian"; property int vSharpen: 0
    property string aspectMode: "pad"; property color padColor: "#000000"
    // 5-Band Audio EQ gains (-12..+12 dB) for 60, 230, 910, 3600, 14000 Hz
    property var eqBands: [0, 0, 0, 0, 0]
    // Mixing: Simple Reverb & Dynamics state
    property string reverbPreset: "none"; property int reverbWet: 35
    property int reverbDelayMs: 60; property double reverbDecay: 0.40
    property bool compEnabled: false; property double compThresholdDb: -18
    property double compRatio: 4.0; property int compAttackMs: 20
    property int compReleaseMs: 250; property double compMakeupDb: 2.0
    property bool limiterEnabled: false; property double limiterCeilingDb: -1.0
    property bool loudnormEnabled: false; property double loudnormI: -14.0
    // Single-segment Trim & Preview Pipeline state
    property double startSec: 0; property double endSec: 0
    property bool mixPreviewEnabled: true; property bool showOriginalVideo: false
    property string compatProxyPath: ""; property string posterImagePath: ""
    property bool compatFallbackTried: false; property bool videoFrameReady: false
    property real livePlaybackFps: 0.0
    property bool showingReversePreview: false; property string reversePreviewPath: ""
    property int savedPosBeforeReverse: 0; property int pendingSeekMs: -1
    // Playhead position to restore once the first frame of a freshly loaded
    // source is available. Qt Multimedia ignores `position` written before the
    // media is loaded, so the seek is deferred to onPositionChanged.
    property int pendingResumeMs: 0; property bool useHwDecode: ffmpeg.hwAccelAvailable
    property int gifLoopCount: 1; property string targetSizeMbText: "25"
    readonly property bool isGifInput: sysfetch.fileExtension(inputPath) === "gif"; readonly property bool bypassVisualFx: showingReversePreview || showOriginalVideo
    readonly property string activePlaybackPath: showingReversePreview
                                                 ? reversePreviewPath
                                                 : (compatProxyPath.length > 0 ? compatProxyPath : inputPath)
    readonly property real sourceDispW: videoSurface && videoSurface.sourceRect.width > 0
                                        ? videoSurface.sourceRect.width
                                        : Number(mediaInfo.displayWidth || mediaInfo.width || 0)
    readonly property real sourceDispH: videoSurface && videoSurface.sourceRect.height > 0
                                        ? videoSurface.sourceRect.height
                                        : Number(mediaInfo.displayHeight || mediaInfo.height || 0)
    readonly property var previewSizeInfo: derivedState.previewSizeInfo; readonly property bool audioMixActive: studioMode === 0 && inputPath.length > 0 && mediaInfo.hasAudio === true &&
                                           !showingReversePreview && !showOriginalVideo &&
                                           (hasActiveMixingFx() ||
                                            (audioSpeedMode === "resample" && Math.abs(audioSpeed - 1.0) > 0.001) ||
                                            (allowVideoFx && selectedVideoCodecId() !== "none" && Math.abs(audioSpeed - videoSpeed) > 0.001)) &&
                                           selectedAudioCodecId() !== "none" && selectedAudioCodecId() !== "copy"
    readonly property int vFilterModeInt: vFilterPreset === "grayscale" ? 1
                                          : vFilterPreset === "sepia" ? 2
                                          : vFilterPreset === "invert" ? 3
                                          : vFilterPreset === "cool" ? 4
                                          : vFilterPreset === "warm" ? 5 : 0
    property bool batchFrameMode: false; property double frameTimestampSec: 0
    property bool previewMuted: false; property var containerList: ffmpeg.availableContainers()
    property string selectedContainer: "mp4"; readonly property var videoContainers: optionLists.videoContainers
    readonly property var audioContainers: optionLists.audioContainers; property var videoCodecOptions: []
    property var audioCodecOptions: []; readonly property var scaleAlgoOptions: optionLists.scaleAlgoOptions
    readonly property string currentScaleAlgoId: {
        const idx = scaleAlgoBox ? scaleAlgoBox.currentIndex : -1
        const opt = (idx >= 0 && idx < scaleAlgoOptions.length) ? scaleAlgoOptions[idx] : null
        return opt ? opt.id : "lanczos"
    }
    property bool syncingCodecs: false; readonly property bool allowVideoTools: batchMode ? batchHasVideo : (!mediaInfo.valid || mediaInfo.hasVideo === true)
    // An audio-only output container drops the picture stream entirely, so the
    // Video FX panel has nothing to act on and must be greyed out.
    readonly property bool audioOnlyOutput: ffmpeg.isAudioOnlyContainer(currentContainer()); readonly property bool allowVideoFx: allowVideoTools && !audioOnlyOutput
    readonly property var batchMeta: derivedState.batchMeta
    // The output container picker belongs to the media tabs only (Video/Audio).
    readonly property bool containerPickerVisible: inspectorTab === 0 || inspectorTab === 1
    // Audio-only source wrapped into a video container: FFmpeg synthesizes a
    // black picture track at the selected size/frame rate.
    property bool syntheticVideoActive: false
    readonly property bool hasVisualPreview: inputPath.length > 0 && (mediaInfo.hasVideo === true || (syntheticVideoActive && !bypassVisualFx && studioMode === 0))
    // The master volume slider's bottom stop is a true mute (-∞ dB).
    readonly property bool masterVolumeMuted: volumeSlider ? volumeSlider.value <= -59.5 : false; readonly property double masterVolumeDb: masterVolumeMuted ? -60 : Math.round((volumeSlider ? volumeSlider.value : 0) * 2) / 2
    readonly property var resPresets: optionLists.resPresets; readonly property var fpsOptions: optionLists.fpsOptions
    property var presetOptions: []; property var pixFmtOptions: []
    property var videoCap: ({}); property var audioCap: ({})
    property int threadLimitVal: 0; property string cpuPriorityMode: "normal"
    property bool encRowMt: true; property int encTileCols: 0
    property int encTileRows: 0; property int encRav1eTiles: 0
    property int encFfv1Slices: 0; property int audioRateModeIdx: 0
    // Container metadata editor state ("preserve", "edit", "clear")
    property string metaMode: "preserve"
    property var origMetaFields: ({})
    property var metaRawEdits: ({})
    property var metaCustomTags: []
    property int metaSyncRevision: 0
    property string metaTitle: ""
    property string metaArtist: ""
    property string metaAlbum: ""
    property string metaAlbumArtist: ""
    property string metaDate: ""
    property string metaGenre: ""
    property string metaTrack: ""
    property string metaCopyright: ""
    property string metaComment: ""
    property string metaDescription: ""
    property string metaEncoder: ""
    property string metaLocation: ""
    property string metaMake: ""
    property string metaModel: ""
    property int audioVbrVal: 2; property int audioCompLevel: 5
    property string opusVbrMode: "on"; property string opusApplication: "audio"
    property string aacProfile: "auto"; readonly property var threadLimitOptions: optionLists.threadLimitOptions
    readonly property var cpuPriorityOptions: optionLists.cpuPriorityOptions; readonly property var audioBitrateOptions: optionLists.audioBitrateOptions
    readonly property var sampleRateOptions: optionLists.sampleRateOptions; readonly property var channelOptions: optionLists.channelOptions
    readonly property var frameFormats: ["png", "jpg", "webp"]; readonly property var eqLabels: ["60Hz", "230Hz", "910Hz", "3.6k", "14k"]
    readonly property var eqPresets: optionLists.eqPresets; readonly property var reverbPresets: optionLists.reverbPresets
    readonly property var vFilterList: optionLists.vFilterList
    // ---- Subtitle overhaul: multi-track editor + realtime burn preview ----
    // Track rows live in a ListModel (not a JS array) so editing one field does
    // not reset the Repeater and collapse the expanded style editor.
    property int subtitleRevision: 0; property var embeddedSubtitleStreams: []
    // Parsed cue lists keyed by "<path>|streamIndex".  Embedded extraction is an
    // ffmpeg call, so cues are parsed once per source track and reused for every
    // playhead tick; the realtime preview never spawns ffmpeg while scrubbing.
    property var subtitleCueCache: ({}); property var subtitleCues: []
    property string subtitleCueKey: ""; property var subtitleSubCues: []
    property string subtitleSubCueKey: ""; property string subtitlePreviewText: ""
    property string subtitlePreviewSubText: ""; property int subtitleMainTrackIndex: -1
    property int subtitleSubTrackIndex: -1; property var subtitlePreviewStyle: ({})
    property var subtitlePreviewSubStyle: ({}); property var subtitlePlanReasonTokens: []
    property var subtitleColorTarget: ({}); readonly property bool subtitleApiReady: typeof ffmpeg !== "undefined" &&
                                              typeof ffmpeg.probeSubtitleStreams === "function"
    readonly property bool subtitleBurnMode: (subtitleModeBox ? subtitleModeBox.currentIndex : 0) === 2; readonly property bool subtitleSoftMode: (subtitleModeBox ? subtitleModeBox.currentIndex : 0) === 1
    readonly property bool subtitlePanelActive: (subtitleModeBox ? subtitleModeBox.currentIndex : 0) !== 0; readonly property int subtitlePanelMode: subtitleModeBox ? subtitleModeBox.currentIndex : 0
    readonly property int subtitleTrackCount: subtitleTrackModel.count; readonly property var subtitleLanguageCodes: optionLists.subtitleLanguageCodes
    // ---- Encoder spec constraints (fixed-format codecs) ----
    readonly property var codecConstraints: derivedState.codecConstraints; readonly property string codecConstraintHint: derivedState.codecConstraintHint
    readonly property bool codecResolutionLocked: derivedState.codecResolutionLocked; readonly property bool codecFpsLocked: derivedState.codecFpsLocked
    readonly property bool codecAudioLocked: derivedState.codecAudioLocked
    // Non-empty when FFmpeg proven-failing combination is selected; enqueue is
    // disabled while this is set and the reason is shown in the UI.
    readonly property string combinationError: derivedState.combinationError
    function defaultSubtitleStyle() { return SubtitleLogic.defaultSubtitleStyle(convertPage) } function normalizeSubtitleStyle(style) { return SubtitleLogic.normalizeSubtitleStyle(convertPage, style) } function parseSubtitleStyleJson(raw) { return SubtitleLogic.parseSubtitleStyleJson(convertPage, raw) }
    function subtitleTrackStyle(index) { return SubtitleLogic.subtitleTrackStyle(convertPage, index) } function uiSubtitleLanguage() { return SubtitleLogic.uiSubtitleLanguage(convertPage) } function resolveSubtitleLanguage(path, explicitLang) { return SubtitleLogic.resolveSubtitleLanguage(convertPage, path, explicitLang) }
    function findSubtitleMainTrackIndex() { return SubtitleLogic.findSubtitleMainTrackIndex(convertPage) } function findSubtitleSubTrackIndex() { return SubtitleLogic.findSubtitleSubTrackIndex(convertPage) } function subtitleMainTrackMarginV() { return SubtitleLogic.subtitleMainTrackMarginV(convertPage) }
    function subtitleAutoSubMarginV() { return SubtitleLogic.subtitleAutoSubMarginV(convertPage) } function subtitleLanguageIndex(current, options) { return SubtitleLogic.subtitleLanguageIndex(convertPage, current, options) } function subtitleLanguageIsCustom(current) { return SubtitleLogic.subtitleLanguageIsCustom(convertPage, current) }
    function subtitleModeIndex(mode) { return SubtitleLogic.subtitleModeIndex(convertPage, mode) } function subtitleMainBurnStyle() { return SubtitleLogic.subtitleMainBurnStyle(convertPage) } function applySubtitleSubDefaults(style) { return SubtitleLogic.applySubtitleSubDefaults(convertPage, style) }
    function applySubtitleMainDefaults(style) { return SubtitleLogic.applySubtitleMainDefaults(convertPage, style) } function scrollSubtitleTrackIntoView(item) { return SubtitleLogic.scrollSubtitleTrackIntoView(convertPage, item) } function setSubtitleStyleEditorExpanded(index, expanded) { return SubtitleLogic.setSubtitleStyleEditorExpanded(convertPage, index, expanded) }
    function openSubtitleStyleEditor(index) { return SubtitleLogic.openSubtitleStyleEditor(convertPage, index) } function addSubtitleTrack(track) { return SubtitleLogic.addSubtitleTrack(convertPage, track) } function appendSubtitleFile(filePath) { return SubtitleLogic.appendSubtitleFile(convertPage, filePath) }
    function addEmbeddedSubtitleTrack(stream) { return SubtitleLogic.addEmbeddedSubtitleTrack(convertPage, stream) } function removeSubtitleTrack(index) { return SubtitleLogic.removeSubtitleTrack(convertPage, index) } function setSubtitleTrackField(index, key, value) { return SubtitleLogic.setSubtitleTrackField(convertPage, index, key, value) }
    function setSubtitleTrackMode(index, mode) { return SubtitleLogic.setSubtitleTrackMode(convertPage, index, mode) } function setSubtitleTrackStyle(index, key, value) { return SubtitleLogic.setSubtitleTrackStyle(convertPage, index, key, value) } function setSubtitlePanelMode(index) { return SubtitleLogic.setSubtitlePanelMode(convertPage, index) }
    function resetSubtitleTracks() { return SubtitleLogic.resetSubtitleTracks(convertPage) } function refreshEmbeddedSubtitleStreams() { return SubtitleLogic.refreshEmbeddedSubtitleStreams(convertPage) } function subtitleTracksPayload(externalOnly) { return SubtitleLogic.subtitleTracksPayload(convertPage, externalOnly) }
    function subtitleTracksPayloadForBatch() { return SubtitleLogic.subtitleTracksPayloadForBatch(convertPage) } function subtitlePayloadOptions(externalOnly) { return SubtitleLogic.subtitlePayloadOptions(convertPage, externalOnly) } function combinationValidationOpts() { return SubtitleLogic.combinationValidationOpts(convertPage) }
    function refreshSubtitlePlanState() { return SubtitleLogic.refreshSubtitlePlanState(convertPage) } function formatComboMessage(template, args) { return SubtitleLogic.formatComboMessage(convertPage, template, args) } function refreshSubtitlePreviewState() { return SubtitleLogic.refreshSubtitlePreviewState(convertPage) }
    function parseSubtitleCueList(raw) { return SubtitleLogic.parseSubtitleCueList(convertPage, raw) } function loadSubtitleCuesForTrack(track) { return SubtitleLogic.loadSubtitleCuesForTrack(convertPage, track) } function reloadSubtitleCues() { return SubtitleLogic.reloadSubtitleCues(convertPage) }
    function subtitleCueAtIn(cues, positionMs) { return SubtitleLogic.subtitleCueAtIn(convertPage, cues, positionMs) } function subtitleCueAt(positionMs) { return SubtitleLogic.subtitleCueAt(convertPage, positionMs) } function updateSubtitlePreviewText() { return SubtitleLogic.updateSubtitlePreviewText(convertPage) }
    function scheduleSubtitlePreviewRefresh() { return SubtitleLogic.scheduleSubtitlePreviewRefresh(convertPage) } function openSubtitleColor(index, field) { return SubtitleLogic.openSubtitleColor(convertPage, index, field) } function openSubtitleFont(index) { return SubtitleLogic.openSubtitleFont(convertPage, index) }
    function refreshLocalizedOptions() { return SubtitleLogic.refreshLocalizedOptions(convertPage) }
    function syncMetadataFromMediaInfo() {
        const f = (mediaInfo && mediaInfo.metadataFields) ? mediaInfo.metadataFields : ({})
        origMetaFields = ({
            title: f.title || "",
            artist: f.artist || "",
            album: f.album || "",
            albumArtist: f.albumArtist || "",
            date: f.date || "",
            genre: f.genre || "",
            track: f.track || "",
            copyright: f.copyright || "",
            comment: f.comment || "",
            description: f.description || "",
            encoder: f.encoder || "",
            location: f.location || "",
            make: f.make || "",
            model: f.model || ""
        })
        metaTitle = origMetaFields.title
        metaArtist = origMetaFields.artist
        metaAlbum = origMetaFields.album
        metaAlbumArtist = origMetaFields.albumArtist
        metaDate = origMetaFields.date
        metaGenre = origMetaFields.genre
        metaTrack = origMetaFields.track
        metaCopyright = origMetaFields.copyright
        metaComment = origMetaFields.comment
        metaDescription = origMetaFields.description
        metaEncoder = origMetaFields.encoder
        metaLocation = origMetaFields.location
        metaMake = origMetaFields.make
        metaModel = origMetaFields.model
        metaRawEdits = ({})
        metaCustomTags = []
        metaSyncRevision = metaSyncRevision + 1
        metaMode = "preserve"
    }
    function metaRawKeyFor(streamIndex, key) {
        const s = (streamIndex !== undefined && Number(streamIndex) >= 0) ? ("s" + Number(streamIndex)) : "c"
        return s + ":" + String(key || "")
    }
    function setMetaRawEdit(streamIndex, key, value, removed) {
        if (!key || key.length === 0) return
        const sIdx = (streamIndex !== undefined && Number(streamIndex) >= 0) ? Number(streamIndex) : -1
        const rk = metaRawKeyFor(sIdx, key)
        let next = Object.assign({}, metaRawEdits)
        next[rk] = { streamIndex: sIdx, key: key, value: value, removed: removed === true }
        metaRawEdits = next
        markMetadataEdited()
    }
    function restoreMetaRawEdit(rowKey) {
        if (!rowKey || !metaRawEdits[rowKey]) return
        let next = Object.assign({}, metaRawEdits)
        delete next[rowKey]
        metaRawEdits = next
        metaSyncRevision = metaSyncRevision + 1
    }
    function resetAllMetaRawEdits() {
        metaRawEdits = ({})
        metaCustomTags = []
        metaSyncRevision = metaSyncRevision + 1
    }
    function addMetaCustomTag(key, value) {
        const k = String(key || "").trim()
        const v = String(value || "").trim()
        if (k.length === 0 || k.indexOf("=") !== -1) return false
        let next = metaCustomTags.slice()
        for (let i = 0; i < next.length; i++) {
            if (next[i].key === k) {
                next[i] = { key: k, value: v }
                metaCustomTags = next
                markMetadataEdited()
                return true
            }
        }
        next.push({ key: k, value: v })
        metaCustomTags = next
        markMetadataEdited()
        return true
    }
    function updateMetaCustomTagValue(idx, value) {
        if (idx < 0 || idx >= metaCustomTags.length) return
        metaCustomTags[idx].value = value
        markMetadataEdited()
    }
    function removeMetaCustomTag(idx) {
        if (idx < 0 || idx >= metaCustomTags.length) return
        let next = metaCustomTags.slice()
        next.splice(idx, 1)
        metaCustomTags = next
        markMetadataEdited()
    }
    function buildMetadataRawEditsList() {
        let out = []
        const keys = Object.keys(metaRawEdits)
        for (let i = 0; i < keys.length; i++) {
            const e = metaRawEdits[keys[i]]
            if (e) out.push({ streamIndex: e.streamIndex, key: e.key, value: e.value || "", removed: e.removed === true })
        }
        for (let j = 0; j < metaCustomTags.length; j++) {
            const c = metaCustomTags[j]
            if (c && c.key) out.push({ streamIndex: -1, key: c.key, value: c.value || "", removed: false })
        }
        return out
    }
    function buildMetadataFieldsMap() {
        return {
            title: metaTitle,
            artist: metaArtist,
            album: metaAlbum,
            albumArtist: metaAlbumArtist,
            date: metaDate,
            genre: metaGenre,
            track: metaTrack,
            copyright: metaCopyright,
            comment: metaComment,
            description: metaDescription,
            encoder: metaEncoder,
            location: metaLocation,
            make: metaMake,
            model: metaModel
        }
    }
    function clearedMetadataKeys() {
        if (metaMode !== "edit") return []
        const cur = buildMetadataFieldsMap()
        let out = []
        const keys = Object.keys(cur)
        for (let i = 0; i < keys.length; i++) {
            const k = keys[i]
            if (String(cur[k] || "").trim().length === 0 && String(origMetaFields[k] || "").trim().length > 0) {
                out.push(k)
            }
        }
        return out
    }
    function markMetadataEdited() {
        metaMode = "edit"
        markParamsDirty()
    }
    function clearDeviceAndLocationMetadata() {
        metaLocation = ""
        metaMake = ""
        metaModel = ""
        markMetadataEdited()
    }
    function clearAllMetadataFields() {
        metaTitle = ""
        metaArtist = ""
        metaAlbum = ""
        metaAlbumArtist = ""
        metaDate = ""
        metaGenre = ""
        metaTrack = ""
        metaCopyright = ""
        metaComment = ""
        metaDescription = ""
        metaEncoder = ""
        metaLocation = ""
        metaMake = ""
        metaModel = ""
        metaRawEdits = ({})
        metaCustomTags = []
        metaSyncRevision = metaSyncRevision + 1
        metaMode = "clear"
        markParamsDirty()
    }
    function setEqBand(idx, val) { return CodecLogic.setEqBand(convertPage, idx, val) } function markParamsDirty() { return CodecLogic.markParamsDirty(convertPage) }
    function parseTimeInput(raw) { return CodecLogic.parseTimeInput(convertPage, raw) } function trimTotalSec() { return CodecLogic.trimTotalSec(convertPage) } function applyTrimStart(raw) { return CodecLogic.applyTrimStart(convertPage, raw) }
    function applyTrimEnd(raw) { return CodecLogic.applyTrimEnd(convertPage, raw) } function hasActiveMixingFx() { return CodecLogic.hasActiveMixingFx(convertPage) } function currentMixOpts() { return CodecLogic.currentMixOpts(convertPage) }
    function effectiveMixOutVolume() { return CodecLogic.effectiveMixOutVolume(convertPage) } function syncLiveMixAudio(overridePosMs) { return CodecLogic.syncLiveMixAudio(convertPage, overridePosMs) } function seekToMs(ms, immediate) { return CodecLogic.seekToMs(convertPage, ms, immediate) }
    function loadPlaybackSource(path, resumePosMs, autoPlay) { return CodecLogic.loadPlaybackSource(convertPage, path, resumePosMs, autoPlay) } function renderReversePreview() { return CodecLogic.renderReversePreview(convertPage) } function exitReversePreview() { return CodecLogic.exitReversePreview(convertPage) }
    function computeVideoFitScale(vw, vh) { return CodecLogic.computeVideoFitScale(convertPage, vw, vh) } function resetVideoView() { return CodecLogic.resetVideoView(convertPage) } function setVideoZoom(z) { return CodecLogic.setVideoZoom(convertPage, z) }
    function isAspectMismatch() { return CodecLogic.isAspectMismatch(convertPage) } function togglePlayback() { return CodecLogic.togglePlayback(convertPage) } function currentContainer() { return CodecLogic.currentContainer(convertPage) }
    function selectContainer(cont, syncNow) { return CodecLogic.selectContainer(convertPage, cont, syncNow) } function selectedVideoCodecId() { return CodecLogic.selectedVideoCodecId(convertPage) } function selectedAudioCodecId() { return CodecLogic.selectedAudioCodecId(convertPage) }
    function selectedScaleAlgoId() { return CodecLogic.selectedScaleAlgoId(convertPage) } function resolvedFps() { return CodecLogic.resolvedFps(convertPage) } function presetIndexForSize(w, h) { return CodecLogic.presetIndexForSize(convertPage, w, h) }
    function fpsIndexForValue(v) { return CodecLogic.fpsIndexForValue(convertPage, v) } function applySyntheticVideoDefaults() { return CodecLogic.applySyntheticVideoDefaults(convertPage) } function defaultVideoBitrateForInfo(info) { return CodecLogic.defaultVideoBitrateForInfo(convertPage, info) }
    function effectiveBatchVideoBitrate(index) { return CodecLogic.effectiveBatchVideoBitrate(convertPage, index) } function resolvedAudioBitrate() { return CodecLogic.resolvedAudioBitrate(convertPage) } function resolvedSampleRate() { return CodecLogic.resolvedSampleRate(convertPage) }
    function findCodecIndex(options, id) { return CodecLogic.findCodecIndex(convertPage, options, id) } function defaultVideoCodecIndex(vList) { return CodecLogic.defaultVideoCodecIndex(convertPage, vList) } function applyCodecConstraints() { return CodecLogic.applyCodecConstraints(convertPage) }
    function syncAudioCodecCapabilities() { return CodecLogic.syncAudioCodecCapabilities(convertPage) } function scheduleMixUpdate() { return CodecLogic.scheduleMixUpdate(convertPage) } function syncCodecsForContainer(preserveIfValid) { return CodecLogic.syncCodecsForContainer(convertPage, preserveIfValid) }
    function resolvedTargetSize() { return CodecLogic.resolvedTargetSize(convertPage) } function clearLoadedFile() { return FileLogic.clearLoadedFile(convertPage) } function resolveBatchItemSize(info, targetW, targetH) { return FileLogic.resolveBatchItemSize(convertPage, info, targetW, targetH) }
    function resolveBatchItemFps(info, targetFps) { return FileLogic.resolveBatchItemFps(convertPage, info, targetFps) } function previewBatchItem(idx) { return FileLogic.previewBatchItem(convertPage, idx) } function removeBatchItem(idx) { return FileLogic.removeBatchItem(convertPage, idx) }
    function computeBatchOutputPath(srcPath, index) { return FileLogic.computeBatchOutputPath(convertPage, srcPath, index) } function pickFallbackCodec(codecList) { return FileLogic.pickFallbackCodec(convertPage, codecList) } function buildBatchArgsForEntry(entry, dstPath) { return FileLogic.buildBatchArgsForEntry(convertPage, entry, dstPath) }
    function reserveUniqueOutputPath(candidate, reserved) { return FileLogic.reserveUniqueOutputPath(convertPage, candidate, reserved) } function enqueueBatchTasks() { return FileLogic.enqueueBatchTasks(convertPage) } function applyPreset(presetId) { return FileLogic.applyPreset(convertPage, presetId) }
    function currentOutputExt() { return FileLogic.currentOutputExt(convertPage) } function stripPathExt(fullPath) { return FileLogic.stripPathExt(convertPage, fullPath) } function applyOutputStem(stemText) { return FileLogic.applyOutputStem(convertPage, stemText) }
    function updateOutputSuggestion() { return FileLogic.updateOutputSuggestion(convertPage) } function currentArgs() { return ArgsLogic.currentArgs(convertPage) } function effectiveDuration() { return ArgsLogic.effectiveDuration(convertPage) }
    function formatFileSize(bytes) { return ArgsLogic.formatFileSize(convertPage, bytes) } function formatBitrate(bps) { return ArgsLogic.formatBitrate(convertPage, bps) } function isExplicitHwCodec(codec) { return ArgsLogic.isExplicitHwCodec(convertPage, codec) }
    function effectiveVideoCodecName() { return ArgsLogic.effectiveVideoCodecName(convertPage) } function estimateAudioBitrateKbps() { return ArgsLogic.estimateAudioBitrateKbps(convertPage) } function estimateForTargetSize(targetMb) { return ArgsLogic.estimateForTargetSize(convertPage, targetMb) }
    function subtitleLanguageLabel(code) { return localizedLogic.subtitleLanguageLabel(code) } function subtitleLanguageAliases(code) { return localizedLogic.subtitleLanguageAliases(code) } function subtitleLanguageOptions(current) { return localizedLogic.subtitleLanguageOptions(current) } function subtitleModeOptions() { return localizedLogic.subtitleModeOptions() }
    function subtitleTrackLabel(track) { return localizedLogic.subtitleTrackLabel(track) } function subtitleStyleSummary(index) { return localizedLogic.subtitleStyleSummary(index) } function localizedCombinationIssue(item) { return localizedLogic.localizedCombinationIssue(item) }
    function subtitlePlanReasonText(token) { return localizedLogic.subtitlePlanReasonText(token) } function trimValidationError() { return localizedLogic.trimValidationError() } function requestClearLoadedFile() { return fileLocalizedLogic.requestClearLoadedFile() }
    function retroSpecHint() { return localizedLogic.retroSpecHint() } function selectVideoCodecById(id) { return localizedLogic.selectVideoCodecById(id) } function selectAudioCodecById(id) { return localizedLogic.selectAudioCodecById(id) }
    function localizedPresetLabel(item) { return localizedLogic.localizedPresetLabel(item) } function localizedCodecLabel(item) { return localizedLogic.localizedCodecLabel(item) } function requestLoadInputFile(path, preserveParams, skipConfirm) { return fileLocalizedLogic.requestLoadInputFile(path, preserveParams, skipConfirm) }
    function browseInput(append) { return fileLocalizedLogic.browseInput(append) } function enqueueCurrentTask() { return localizedLogic.enqueueCurrentTask() } function loadInputFile(path, preserveParams) { return fileLocalizedLogic.loadInputFile(path, preserveParams) }
    function loadInputFiles(paths, append) { return fileLocalizedLogic.loadInputFiles(paths, append) } function syncPresetsForCodec() { return codecLocalizedLogic.syncPresetsForCodec() }
    // Safety timer for first-frame decode & silent codec fallback on niche formats
    ListModel {
        id: trackModel
        objectName: "subtitleTrackModel"
    }
    readonly property double playerDurMs: (mediaPlayer && mediaPlayer.duration > 0)
                                          ? mediaPlayer.duration
                                          : Math.round(Number(mediaInfo.duration || 0) * 1000)
    ConvertStylePickers {
        id: pickers
        page: convertPage
    }
    ConvertModeBar { page: convertPage }
    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }
    // Main Split Studio
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0
        ConvertWorkspace {
            id: workspace
            page: convertPage
        }
        Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }
        // RIGHT: 4-Tab Pro Media Inspector
        ConvertInspectorShell {
            id: inspectorShell
            page: convertPage
        }
    }
    ConvertPlayback {
        id: playback
        page: convertPage
        videoOutputItem: workspace.surface
    }
    ConvertGlue {
        id: glue
        page: convertPage
    }
    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }
    ConvertExportDock { page: convertPage }
}
