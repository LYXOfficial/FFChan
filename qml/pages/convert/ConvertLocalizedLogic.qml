import QtQuick
import "ConvertLanguageCodes.js" as LanguageCodes
import "ConvertSubtitleLogic.js" as SubtitleLogic

// Localized (i18n) helper logic for the Convert page; kept in QML so i18n keys stay visible to lint.
QtObject {
    id: logic
    required property var page

    function subtitleLanguageLabel(code) {
        with (page) {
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
    }

    // Tooltip text listing the ISO 639-1 / 639-2B / 639-2T spellings (the table
    // lives in ConvertLanguageCodes.js so this logic file stays under the line
    // budget).
    function subtitleLanguageAliases(code) {
        with (page) {
                const _locale = i18n.locale
                void _locale
                const list = LanguageCodes.aliasesFor(code)
                if (list.length === 0)
                    return ""
                return i18n.tr("convert.subtitleLanguageCodes").replace("%1", list)

        }
    }

    function subtitleLanguageOptions(current) {
        with (page) {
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
    }

    function subtitleModeOptions() {
        with (page) {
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
    }

    function subtitleTrackLabel(track) {
        with (page) {
                if (!track)
                    return ""
                const title = String(track.title || "").trim()
                if (title.length > 0)
                    return title
                if (track.source === "embedded")
                    return (i18n.locale, i18n.tr("convert.subtitleEmbedded")) + " #" + Number(track.streamIndex)
                return sysfetch.fileName(String(track.path || ""))

        }
    }

    function subtitleStyleSummary(index) {
        with (page) {
                if (index < 0 || index >= subtitleTrackModel.count)
                    return ""
                const style = subtitleTrackStyle(index)
                const resolved = SubtitleLogic.resolvedSubtitleFontName(page, index)
                const fontLabel = resolved.length > 0 ? resolved : (i18n.locale, i18n.tr("convert.subtitleFontAuto"))
                return (i18n.locale, i18n.tr("convert.subtitleFont")) + ": " + fontLabel + " · "
                       + Number(style.fontSize) + "pt · " + String(style.color)

        }
    }

    function localizedCombinationIssue(item) {
        with (page) {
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
                if (code === "apvUnavailable") return (i18n.locale, i18n.tr("convert.comboError.apvUnavailable"))
                if (code === "videoSpeedCopy") return (i18n.locale, i18n.tr("convert.comboError.videoSpeedCopy"))
                if (code === "audioSpeedCopy") return (i18n.locale, i18n.tr("convert.comboError.audioSpeedCopy"))
                return String(item.message || "")

        }
    }

    function subtitlePlanReasonText(token) {
        with (page) {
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
    }

    function trimValidationError() {
        with (page) {
                const total = trimTotalSec()
                if (startSec < 0 || endSec < 0) return (i18n.locale, i18n.tr("convert.errTrimNegative"))
                if (startSec > 0 && total > 0 && startSec >= total) return (i18n.locale, i18n.tr("convert.errTrimBeyondDuration"))
                if (endSec > 0 && endSec > startSec && total > 0 && endSec > total + 0.05) {
                    return (i18n.locale, i18n.tr("convert.errTrimBeyondDuration"))
                }
                if (endSec > 0 && endSec <= startSec) return (i18n.locale, i18n.tr("convert.errTrimOrder"))
                return ""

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

    function retroSpecHint() {
        with (page) {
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
    }

    function selectVideoCodecById(id) {
        with (page) {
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
    }

    function selectAudioCodecById(id) {
        with (page) {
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
    }

    function localizedPresetLabel(item) {
        with (page) {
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
    }

    function localizedCodecLabel(item) {
        with (page) {
                const _locale = i18n.locale
                const id = String(item.id || "")
                if (id === "copy")
                    return i18n.tr("convert.codec.copy")
                if (id === "none")
                    return i18n.tr("convert.codec.none")
                let label = String(item.label || id)
                // Hardware/copy/lossless suffixes come from FFmpegService as language-neutral
                // tokens; localise the tail while keeping the codec names intact.
                // "MPEG-2 Broadcast · mpeg2video": localise the name, keep the id.
                if (label.startsWith("MPEG-2 Broadcast"))
                    return i18n.tr("convert.codec.broadcast") + label.slice("MPEG-2 Broadcast".length)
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
    }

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

    function enqueueCurrentTask() {
        with (page) {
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
    }

}
