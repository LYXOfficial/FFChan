import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Live brush stroke trail (viewport-sized so it stays bounded at 16x zoom).
Canvas {
    id: liveStrokeCanvas
    required property var page
    // Image-stage geometry in viewport coordinates (the trail is drawn in stage space).
    required property real stageX
    required property real stageY
    required property real stageW
    required property real stageH
    anchors.fill: parent
    visible: page.strokeDrawing && page.activeStrokePoints.length > 0
    z: 20
    onPaint: {
        const ctx = getContext("2d")
        ctx.clearRect(0, 0, width, height)
        const pts = page.activeStrokePoints
        if (!page.strokeDrawing || !pts || pts.length === 0) return
        const diam = page.currentBrushDisplayDiameter()
        ctx.save()
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        ctx.lineWidth = diam
        ctx.strokeStyle = page.activeStrokeKeep
                          ? "rgba(34, 197, 94, 0.45)"
                          : "rgba(239, 68, 68, 0.45)"
        ctx.fillStyle = ctx.strokeStyle
        if (pts.length === 1) {
            const px = stageX + pts[0].x * stageW
            const py = stageY + pts[0].y * stageH
            ctx.beginPath()
            ctx.arc(px, py, diam * 0.5, 0, Math.PI * 2)
            ctx.fill()
        } else {
            ctx.beginPath()
            ctx.moveTo(stageX + pts[0].x * stageW,
                       stageY + pts[0].y * stageH)
            for (let i = 1; i < pts.length; i++) {
                ctx.lineTo(stageX + pts[i].x * stageW,
                           stageY + pts[i].y * stageH)
            }
            ctx.stroke()
        }
        ctx.restore()
    }
}
