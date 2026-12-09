.pragma library

// Computes maximum center offset along one axis so zoomed or fitted content can
// move freely across the viewport plus a generous `slackPx` breathing margin on
// every axis (overflowed or not), while always keeping part of the content inside
// the viewport so it can never be dragged out of sight.
function maxOffset(contentSize, viewportSize, slackPx) {
    if (contentSize <= 0 || viewportSize <= 0)
        return 0
    const slack = (slackPx === undefined) ? 80 : slackPx
    const keepVisible = Math.min(contentSize * 0.5, 64)
    const edgeWithSlack = Math.abs(contentSize - viewportSize) / 2 + slack
    const neverLose = Math.max(0, (viewportSize + contentSize) / 2 - keepVisible)
    return Math.min(edgeWithSlack, neverLose)
}

function clamp(val, maxAbs) {
    return Math.max(-maxAbs, Math.min(maxAbs, val))
}
