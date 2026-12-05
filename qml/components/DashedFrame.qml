import QtQuick

// Dashed (or solid) rounded frame drawn on a canvas. The floating widget is a
// transparent frameless window, so the "drop files here" affordance has to be
// drawn explicitly instead of relying on a window border.
Canvas {
    id: frame

    property color frameColor: theme.borderColor
    property real radius: 12
    property real lineWidth: 1.5
    property bool solid: false

    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onLineWidthChanged: requestPaint()
    onFrameColorChanged: requestPaint()
    onSolidChanged: requestPaint()
    onRadiusChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()

    onPaint: {
        const ctx = getContext("2d")
        if (!ctx)
            return
        ctx.clearRect(0, 0, width, height)
        if (width <= lineWidth || height <= lineWidth)
            return
        const inset = lineWidth / 2
        const w = width - lineWidth
        const h = height - lineWidth
        const r = Math.max(0, Math.min(radius, w / 2, h / 2))
        const perimeter = 2 * Math.max(0, w - 2 * r) + 2 * Math.max(0, h - 2 * r) + 2 * Math.PI * r
        const dashCount = Math.max(8, Math.round(perimeter / 9))
        const dashStep = perimeter / dashCount
        ctx.save()
        ctx.lineWidth = lineWidth
        ctx.lineCap = "round"
        ctx.strokeStyle = frameColor
        ctx.setLineDash(solid ? [] : [dashStep * 0.44, dashStep * 0.56])
        ctx.beginPath()
        ctx.moveTo(inset + r, inset)
        ctx.lineTo(inset + w - r, inset)
        ctx.arcTo(inset + w, inset, inset + w, inset + r, r)
        ctx.lineTo(inset + w, inset + h - r)
        ctx.arcTo(inset + w, inset + h, inset + w - r, inset + h, r)
        ctx.lineTo(inset + r, inset + h)
        ctx.arcTo(inset, inset + h, inset, inset + h - r, r)
        ctx.lineTo(inset, inset + r)
        ctx.arcTo(inset, inset, inset + r, inset, r)
        ctx.closePath()
        ctx.stroke()
        ctx.restore()
    }
}
