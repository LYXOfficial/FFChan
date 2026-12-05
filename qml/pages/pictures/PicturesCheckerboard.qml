import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Seamless transparency checkerboard drawn behind the visible image rect.
Canvas {
    id: seamlessChecker
    required property var page
    // Image rect (in viewport coordinates) supplied by the viewport.
    required property real imgX
    required property real imgY
    required property real imgW
    required property real imgH
    anchors.fill: parent
    // Palette comes from Settings (one pair of colours for light and dark).
    readonly property color baseColor: theme.dark ? settings.checkerDarkBase : settings.checkerLightBase
    readonly property color altColor: theme.dark ? settings.checkerDarkAlt : settings.checkerLightAlt
    onBaseColorChanged: requestPaint()
    onAltColorChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onImgXChanged: requestPaint()
    onImgYChanged: requestPaint()
    onImgWChanged: requestPaint()
    onImgHChanged: requestPaint()
    onPaint: {
        const ctx = getContext("2d")
        const step = 12
        const c1 = baseColor.toString()
        const c2 = altColor.toString()
        const x0 = Math.max(0, Math.floor(imgX))
        const y0 = Math.max(0, Math.floor(imgY))
        const x1 = Math.min(width, Math.ceil(imgX + imgW))
        const y1 = Math.min(height, Math.ceil(imgY + imgH))
        ctx.clearRect(0, 0, width, height)
        if (x1 <= x0 || y1 <= y0) return
        ctx.save()
        ctx.beginPath()
        ctx.rect(x0, y0, x1 - x0, y1 - y0)
        ctx.clip()
        // Fill solid base first -> zero subpixel hairline seams at any HiDPI scale!
        ctx.fillStyle = c1
        ctx.fillRect(x0, y0, x1 - x0, y1 - y0)
        ctx.fillStyle = c2
        // Anchor the grid phase to the VIEWPORT origin, never to imgX/imgY:
        // panning then only moves the visible window, so the squares stay
        // perfectly still instead of wobbling along with the drag.
        const startX = Math.floor(x0 / step) * step - step
        const startY = Math.floor(y0 / step) * step - step
        for (let y = startY; y < y1 + step; y += step) {
            const rowOdd = Math.floor(y / step) % 2
            for (let x = startX + (rowOdd ? step : 0); x < x1 + step; x += step * 2) {
                ctx.fillRect(x, y, step, step)
            }
        }
        ctx.restore()
    }
}
