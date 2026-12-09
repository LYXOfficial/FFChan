import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Image canvas item: the preview bitmap, the brush/eyedropper MouseArea and the
// two interactive overlays (crop frame, matting region). Geometry (x/y/w/h) is
// supplied by the enclosing viewport, exactly like the original inline item.
Item {
    id: imgStage
    required property var page

    // Exposed to the viewport's stroke / brush / eyedropper overlays so they can
    // keep reading the same values they used to read from `toolMouseArea`.
    readonly property alias hoverX: toolMouseArea.hoverX
    readonly property alias hoverY: toolMouseArea.hoverY
    readonly property alias pointerInside: toolMouseArea.containsMouse
    readonly property alias altHeld: toolMouseArea.altHeld

    // Paint requests used to be direct `imgStage.strokePaintRequested()` calls.
    signal strokePaintRequested()

    // Capture the bounded backend preview (<= 640px) once, then sample it
    // through ScaledSurface so both target resolution and viewport zoom reflect scaleAlgo.
    Item {
        id: previewSourceHolder
        width: Math.max(1, previewImg.implicitWidth)
        height: Math.max(1, previewImg.implicitHeight)
        visible: page.inputPath.length > 0 && !page.compareSideBySide

        Image {
            id: previewImg
            anchors.fill: parent
            smooth: false
            cache: false
            source: page.inputPath.length > 0
                    ? ("image://imgpreview/processed?rev=" + imageService.previewRevision)
                    : ""
        }
    }

    ScaledSurface {
        anchors.fill: parent
        visible: page.inputPath.length > 0 && !page.compareSideBySide
        sourceItem: previewSourceHolder
        srcTexSize: Qt.size(previewImg.implicitWidth, previewImg.implicitHeight)
        targetSize: Qt.size(page.previewSizeInfo.w, page.previewSizeInfo.h)
        resized: page.previewSizeInfo.resized
        scaleAlgo: page.currentScaleAlgoId
        fxEnabled: false
    }

    // Brush & Eyedropper interaction directly on the image coordinates
    MouseArea {
        id: toolMouseArea
        anchors.fill: parent
        enabled: page.canvasTool !== "none"
        acceptedButtons: Qt.LeftButton
        hoverEnabled: true
        cursorShape: (page.canvasTool === "keepBrush" || page.canvasTool === "removeBrush")
                     && containsMouse
                     ? Qt.BlankCursor
                     : Qt.CrossCursor

        property real hoverX: 0
        property real hoverY: 0
        property bool altHeld: false

        function updateHoverSample(nx, ny) {
            if (page.canvasTool === "eyedropper") {
                const mapped = page.mapToSourceNorm(nx, ny)
                page.hoverSampleColor = imageService.pickColorAt(mapped.x, mapped.y)
            }
        }

        onWheel: (wheel) => page.handleCanvasWheel(wheel)

        onPressed: (mouse) => {
            const nx = Math.max(0, Math.min(1, mouse.x / width))
            const ny = Math.max(0, Math.min(1, mouse.y / height))
            hoverX = mouse.x
            hoverY = mouse.y
            altHeld = (mouse.modifiers & Qt.AltModifier) !== 0
            if (page.canvasTool === "eyedropper") {
                const mapped = page.mapToSourceNorm(nx, ny)
                page.keyColor = imageService.pickColorAt(mapped.x, mapped.y)
                if (page.mattingMode === "none") page.mattingMode = "flood"
                else if (page.mattingMode === "ppt") page.userPickedKeyColorInPpt = true
                page.canvasTool = "none"
                page.schedulePreview(true)
            } else if (page.canvasTool === "keepBrush" || page.canvasTool === "removeBrush") {
                const effectiveKeep = altHeld ? (page.canvasTool !== "keepBrush")
                                              : (page.canvasTool === "keepBrush")
                const rNorm = page.currentBrushRadiusNorm()
                page.activeStrokeKeep = effectiveKeep
                page.activeStrokePoints = [{ x: nx, y: ny }]
                page.strokeDrawing = true
                imageService.beginStroke(effectiveKeep, nx, ny, rNorm,
                                         page.brushSmartMode,
                                         page.brushSensitivity / 100.0)
                imgStage.strokePaintRequested()
            }
        }

        onPositionChanged: (mouse) => {
            hoverX = mouse.x
            hoverY = mouse.y
            altHeld = (mouse.modifiers & Qt.AltModifier) !== 0
            const nx = Math.max(0, Math.min(1, mouse.x / width))
            const ny = Math.max(0, Math.min(1, mouse.y / height))
            updateHoverSample(nx, ny)
            if (!pressed || !page.strokeDrawing) return
            if (page.canvasTool === "keepBrush" || page.canvasTool === "removeBrush") {
                imageService.addStrokePoint(nx, ny)
                const pts = page.activeStrokePoints
                pts.push({ x: nx, y: ny })
                page.activeStrokePoints = pts
                imgStage.strokePaintRequested()
            }
        }

        onReleased: {
            if (page.strokeDrawing) {
                page.strokeDrawing = false
                page.activeStrokePoints = []
                imgStage.strokePaintRequested()
                page.schedulePreview(true)
            }
        }

        onCanceled: {
            if (page.strokeDrawing) {
                page.strokeDrawing = false
                page.activeStrokePoints = []
                imgStage.strokePaintRequested()
            }
        }
    }

    // Independent Interactive CROP Overlay (Tab 1) — Rotating Crop Box + Dimmed Mask + Rule-of-Thirds Grid!
    PicturesCropOverlay {
        picturesPage: imgStage.page
        stageItem: imgStage
        anchors.fill: parent
    }

    // PPT-Style Matting Bounding Box Overlay (Tab 3)
    // "Off" means off: the box and the magenta mask stay out of the
    // preview until a matting mode is selected (ImageService agrees).
    PicturesMattingRegionOverlay {
        page: imgStage.page
        stageItem: imgStage
    }
}
