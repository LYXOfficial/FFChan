import QtQuick
import "../../components/ScaleAlgoLabels.js" as ScaleAlgoLabels

// Localized option lists and derived preset tables.
QtObject {
    id: logic
    required property var page

    readonly property var videoContainers: compute_videoContainers()
    function compute_videoContainers() {
        with (page) {
                    let out = []
                    for (let i = 0; i < containerList.length; i++) {
                        if (!ffmpeg.isAudioOnlyContainer(containerList[i])) out.push(containerList[i])
                    }
                    return out
        }
    }

    readonly property var audioContainers: compute_audioContainers()
    function compute_audioContainers() {
        with (page) {
                    let out = []
                    for (let i = 0; i < containerList.length; i++) {
                        if (ffmpeg.isAudioOnlyContainer(containerList[i])) out.push(containerList[i])
                    }
                    return out
        }
    }

    readonly property var scaleAlgoOptions: compute_scaleAlgoOptions()
    function compute_scaleAlgoOptions() {
        with (page) {
                    const localeTick = i18n.locale
                    void localeTick
                    const raw = ffmpeg.scalingAlgorithms()
                    let out = []
                    for (let i = 0; i < raw.length; i++) {
                        const item = raw[i]
                        const key = ScaleAlgoLabels.key(item.id)
                        out.push({ id: item.id, label: key.length > 0 ? (i18n.locale, i18n.tr(key)) : item.label })
                    }
                    return out
        }
    }

    readonly property var resPresets: compute_resPresets()
    function compute_resPresets() {
        with (page) {
                    const w = Number(mediaInfo.displayWidth || mediaInfo.width || 0)
                    const h = Number(mediaInfo.displayHeight || mediaInfo.height || 0)
                    const swapped = !bypassVisualFx && (Math.abs(vRotateDeg) % 180) === 90
                    const effW = swapped ? h : w
                    const effH = swapped ? w : h
                    const isPortrait = mediaInfo.hasVideo && effW > 0 && effH > 0 && effH > effW
                    const origLbl = (mediaInfo.hasVideo && w > 0 && h > 0)
                                    ? ((i18n.locale, i18n.tr("convert.res.keepOriginal")) + " · " + w + "×" + h)
                                    : (i18n.locale, i18n.tr("convert.res.keepOriginal"))
                    const preset = (tag, longEdge, shortEdge) => isPortrait
                        ? { label: tag + " · " + shortEdge + "×" + longEdge, w: shortEdge, h: longEdge }
                        : { label: tag + " · " + longEdge + "×" + shortEdge, w: longEdge, h: shortEdge }
                    return [
                        { label: origLbl, w: 0, h: 0 },
                        preset("4K", 3840, 2160),
                        preset("2K", 2560, 1440),
                        preset("1080p", 1920, 1080),
                        preset("720p", 1280, 720),
                        preset("480p", 854, 480),
                        { label: (i18n.locale, i18n.tr("convert.res.custom")), w: -1, h: -1 }
                    ]
        }
    }

    readonly property var fpsOptions: compute_fpsOptions()
    function compute_fpsOptions() {
        with (page) {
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
    }

    readonly property var threadLimitOptions: compute_threadLimitOptions()
    function compute_threadLimitOptions() {
        with (page) {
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
    }

    readonly property var cpuPriorityOptions: compute_cpuPriorityOptions()
    function compute_cpuPriorityOptions() {
        with (page) {
            return [
        { id: "normal", label: (i18n.locale, i18n.tr("convert.prioNormal")) },
        { id: "low",    label: (i18n.locale, i18n.tr("convert.prioLow")) },
        { id: "idle",   label: (i18n.locale, i18n.tr("convert.prioIdle")) }
    ]
        }
    }

    readonly property var audioBitrateOptions: compute_audioBitrateOptions()
    function compute_audioBitrateOptions() {
        with (page) {
            return [
        { label: "64 kbps", val: 64 },
        { label: "96 kbps", val: 96 },
        { label: "128 kbps", val: 128 },
        { label: "192 kbps", val: 192 },
        { label: "256 kbps", val: 256 },
        { label: "320 kbps", val: 320 },
        { label: (i18n.locale, i18n.tr("convert.audioBitrate.custom")), val: -1 }
    ]
        }
    }

    readonly property var sampleRateOptions: compute_sampleRateOptions()
    function compute_sampleRateOptions() {
        with (page) {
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
    }

    readonly property var channelOptions: compute_channelOptions()
    function compute_channelOptions() {
        with (page) {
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
    }

    readonly property var eqPresets: compute_eqPresets()
    function compute_eqPresets() {
        with (page) {
            return [
        { label: (i18n.locale, i18n.tr("convert.eqPreset.flat")), bands: [0, 0, 0, 0, 0] },
        { label: (i18n.locale, i18n.tr("convert.eqPreset.bass")), bands: [5, 3, 0, 0, 1] },
        { label: (i18n.locale, i18n.tr("convert.eqPreset.vocal")), bands: [-2, 1, 3.5, 4, 1.5] },
        { label: (i18n.locale, i18n.tr("convert.eqPreset.bright")), bands: [0, 0, 1, 3, 5] }
    ]
        }
    }

    readonly property var reverbPresets: compute_reverbPresets()
    function compute_reverbPresets() {
        with (page) {
            return [
        { id: "none", label: (i18n.locale, i18n.tr("convert.reverb.none")) },
        { id: "room", label: (i18n.locale, i18n.tr("convert.reverb.room")) },
        { id: "hall", label: (i18n.locale, i18n.tr("convert.reverb.hall")) },
        { id: "plate", label: (i18n.locale, i18n.tr("convert.reverb.plate")) },
        { id: "cathedral", label: (i18n.locale, i18n.tr("convert.reverb.cathedral")) },
        { id: "custom", label: (i18n.locale, i18n.tr("convert.reverb.custom")) }
    ]
        }
    }

    readonly property var vFilterList: compute_vFilterList()
    function compute_vFilterList() {
        with (page) {
            return [
        { id: "none", label: (i18n.locale, i18n.tr("convert.filter.none")) },
        { id: "grayscale", label: (i18n.locale, i18n.tr("convert.filter.grayscale")) },
        { id: "sepia", label: (i18n.locale, i18n.tr("convert.filter.sepia")) },
        { id: "invert", label: (i18n.locale, i18n.tr("convert.filter.invert")) },
        { id: "cool", label: (i18n.locale, i18n.tr("convert.filter.cool")) },
        { id: "warm", label: (i18n.locale, i18n.tr("convert.filter.warm")) }
    ]
        }
    }

    readonly property var subtitleLanguageCodes: compute_subtitleLanguageCodes()
    function compute_subtitleLanguageCodes() {
        with (page) {
            return [
        "zho", "eng", "jpn", "kor", "fra", "deu", "spa", "rus", "por", "ita",
        "ara", "hin", "tha", "vie", "und"
    ]
        }
    }

}
