import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"
import "../../components/PanClamp.js" as PanClamp

// -------- SINGLE INTERACTIVE VIEWPORT (Zoom + Pan + Seamless Checker Behind Image Only!) --------
// Owns the 1:1 viewport Item, the checkerboard, the pan/zoom MouseArea, the image
// stage and the three pointer overlays that used to be siblings of `imgStage`.
Item {
    id: singleViewport
    required property var page

    visible: page.inputPath.length > 0 && !page.compareSideBySide
    clip: true

    onWidthChanged: if (page.autoFit && width > 40 && height > 40) page.zoomScale = page.computeFitScale(width, height)
    onHeightChanged: if (page.autoFit && width > 40 && height > 40) page.zoomScale = page.computeFitScale(width, height)

    readonly property real dispW: Math.max(1, page.stageImgW * page.zoomScale)
    readonly property real dispH: Math.max(1, page.stageImgH * page.zoomScale)
    readonly property real maxPanX: PanClamp.maxOffset(dispW, width)
    readonly property real maxPanY: PanClamp.maxOffset(dispH, height)

    function clampPan() {
        const cx = PanClamp.clamp(page.panX, maxPanX)
        const cy = PanClamp.clamp(page.panY, maxPanY)
        if (cx !== page.panX) page.panX = cx
        if (cy !== page.panY) page.panY = cy
    }
    onMaxPanXChanged: clampPan()
    onMaxPanYChanged: clampPan()

    PicturesCheckerboard {
        page: singleViewport.page
        imgX: imgStage.x
        imgY: imgStage.y
        imgW: imgStage.width
        imgH: imgStage.height
    }

    PicturesPanZoomArea {
        id: panZoomMouseArea
        page: singleViewport.page
        viewport: singleViewport
    }

    // Image Container (centered + panX/panY, exact true-pixel scale!)
    PicturesImageStage {
        id: imgStage
        page: singleViewport.page
        width: singleViewport.dispW
        height: singleViewport.dispH
        x: (singleViewport.width - width) / 2 + page.panX
        y: (singleViewport.height - height) / 2 + page.panY

        onStrokePaintRequested: liveStrokeCanvas.requestPaint()
    }

    PicturesStrokeLayer {
        id: liveStrokeCanvas
        page: singleViewport.page
        stageX: imgStage.x
        stageY: imgStage.y
        stageW: imgStage.width
        stageH: imgStage.height
    }

    PicturesBrushCursor {
        page: singleViewport.page
        hoverX: imgStage.hoverX
        hoverY: imgStage.hoverY
        pointerInside: imgStage.pointerInside
        altHeld: imgStage.altHeld
        panning: panZoomMouseArea.panning
        stageX: imgStage.x
        stageY: imgStage.y
    }

    // Eyedropper Live Color Swatch Preview
    Rectangle {
        z: 25
        visible: page.canvasTool === "eyedropper" && imgStage.pointerInside
        x: Math.min(singleViewport.width - width - 6, imgStage.x + imgStage.hoverX + 16)
        y: Math.min(singleViewport.height - height - 6, imgStage.y + imgStage.hoverY + 16)
        width: 24; height: 24; radius: 6
        color: page.hoverSampleColor
        border.width: 2; border.color: "#FFFFFF"
        Rectangle {
            anchors.fill: parent; anchors.margins: -1; radius: 7
            color: "transparent"; border.width: 1; border.color: theme.borderColor
        }
    }
}
