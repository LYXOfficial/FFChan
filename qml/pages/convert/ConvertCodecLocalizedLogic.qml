import QtQuick

// Localized codec preset sync logic for the Convert page.
QtObject {
    id: logic
    required property var page

    function syncPresetsForCodec() {
        with (page) {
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
    }

}
