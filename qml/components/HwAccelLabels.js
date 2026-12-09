.pragma library

// Stable i18n keys for the hardware-acceleration API ids returned by
// ffmpeg.hwAccelModes(). Product names stay recognizable in both languages
// while the descriptive parts are translated.
function key(id) {
    switch (String(id || "")) {
    case "auto": return "settings.hwApi.auto";
    case "vaapi": return "settings.hwApi.vaapi";
    case "amf": return "settings.hwApi.amf";
    case "cuda": return "settings.hwApi.cuda";
    case "qsv": return "settings.hwApi.qsv";
    case "d3d11va": return "settings.hwApi.d3d11va";
    case "mf": return "settings.hwApi.mf";
    case "videotoolbox": return "settings.hwApi.videotoolbox";
    default: return "";
    }
}
