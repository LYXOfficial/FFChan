import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Mouse Wheel Zoom + Pan (Left-drag when no tool active; Right/Middle-drag always pans!)
MouseArea {
    id: panZoomMouseArea
    required property var page
    anchors.fill: parent
    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
    cursorShape: page.canvasTool !== "none" ? Qt.CrossCursor
                 : (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor)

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
            page.panX = initPanX + (mouse.x - dragStartX)
            page.panY = initPanY + (mouse.y - dragStartY)
        }
    }

    onReleased: panning = false
    onCanceled: panning = false
}
