.pragma library

// Stable i18n keys for scaling interpolation algorithm ids returned by
// ffmpeg.scalingAlgorithms().
function key(id) {
    switch (String(id || "")) {
    case "lanczos": return "scaleAlgo.lanczos";
    case "bicubic": return "scaleAlgo.bicubic";
    case "bilinear": return "scaleAlgo.bilinear";
    case "single_pixel": return "scaleAlgo.singlePixel";
    case "box_average": return "scaleAlgo.boxAverage";
    case "neighbor": return "scaleAlgo.neighbor";
    case "spline": return "scaleAlgo.spline";
    case "area": return "scaleAlgo.area";
    default: return "";
    }
}
