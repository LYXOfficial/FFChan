import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"
import "../../components/PanClamp.js" as PanClamp

// Mouse Wheel Zoom + Pan (Left-drag when no tool active; Right/Middle-drag always pans!)
MouseArea {
    id: panZoomMouseArea
    required property var page
    required property var viewport
    anchors.fill: parent
    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
    readonly property bool canPan: viewport.maxPanX > 0.5 || viewport.maxPanY > 0.5
    cursorShape: page.canvasTool !== "none" ? Qt.CrossCursor
                 : (!canPan ? Qt.ArrowCursor : (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor))

    property real dragStartX: 0
    property real dragStartY: 0
    property real initPanX: 0
    property real initPanY: 0
    property bool panning: false

    onWheel: (wheel) => page.handleCanvasWheel(wheel)

    onPressed: (mouse) => {
        const isPanButton = (mouse.button === Qt.MiddleButton || mouse.button === Qt.RightButton)
                            || (mouse.button === Qt.LeftButton && page.canvasTool === "none")
        if (isPanButton) {
            panning = true
            dragStartX = mouse.x
            dragStartY = mouse.y
            initPanX = page.panX
            initPanY = page.panY
        }
    }

    onPositionChanged: (mouse) => {
        if (pressed && panning) {
            page.panX = PanClamp.clamp(initPanX + (mouse.x - dragStartX), viewport.maxPanX)
            page.panY = PanClamp.clamp(initPanY + (mouse.y - dragStartY), viewport.maxPanY)
        }
    }

    onReleased: panning = false
    onCanceled: panning = false
}
