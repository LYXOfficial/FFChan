.pragma library

// Which "not recommended" family an option belongs to. The result is an i18n key
// suffix under `uncommon.*`; AppComboBox / the container picker show it as a
// tooltip so users know WHY an encoder or container is flagged.
var LEGACY = [
    "h261", "h263", "h263p", "msmpeg4", "msmpeg4v2", "wmv1", "wmv2", "rv10", "rv20", "svq1", "svq3",
    "amv", "mpeg1video", "mpeg2video", "mjpeg", "cinepak", "msvideo1", "rpza", "dvvideo", "libspeex",
    "dca", "adpcm_ms", "adpcm_ima_wav", "pcm_u8", "libgsm", "nellymoser", "zmbv", "flashsv", "qtrle"
];
var PROFESSIONAL = ["dnxhd", "dnxhr", "prores", "prores_ks", "cfhd", "ffv1", "huffyuv", "utvideo", "magicyuv"];
var MODERN = ["apv", "apv_vulkan", "vvc", "libvvenc", "av1", "libaom-av1", "libsvtav1", "librav1e"];

function codecReason(id) {
    var key = String(id || "").toLowerCase();
    if (LEGACY.indexOf(key) >= 0)
        return "uncommon.legacy";
    if (PROFESSIONAL.indexOf(key) >= 0)
        return "uncommon.professional";
    if (MODERN.indexOf(key) >= 0)
        return "uncommon.new";
    return "uncommon.niche";
}

// Containers flag compatibility/age differently from codecs.
var LEGACY_CONTAINERS = ["rm", "rmvb", "amv", "m1v", "wmv", "asf", "wma", "flv", "vob"];
var PRO_CONTAINERS = ["mxf", "gxf", "mxf_d10"];
var MODERN_CONTAINERS = ["apv"];
var NARROW_COMPAT = ["m4v", "3gp", "f4v", "ogv", "mp2", "spx", "dts", "nut", "au", "caf", "wv", "amr", "ac3", "aiff", "mka"];

function containerReason(id) {
    var key = String(id || "").toLowerCase();
    if (LEGACY_CONTAINERS.indexOf(key) >= 0)
        return "uncommon.legacyContainer";
    if (PRO_CONTAINERS.indexOf(key) >= 0)
        return "uncommon.professionalContainer";
    if (MODERN_CONTAINERS.indexOf(key) >= 0)
        return "uncommon.newContainer";
    if (NARROW_COMPAT.indexOf(key) >= 0)
        return "uncommon.compatContainer";
    return "uncommon.nicheContainer";
}
