import QtQuick
import QtQuick.Controls

// ScrollView with a snappier mouse-wheel step.
//
// Qt's Flickable moves `wheelScrollLines * 24` pixels per notch and applies
// wheel acceleration, which makes long settings / document pages feel sticky.
// This wrapper keeps the native flick and touchpad pixel delta but scrolls a
// fixed, larger distance for a mouse wheel notch.
ScrollView {
    id: root

    // Pixels per 120-unit wheel notch (3x the common 72 px default).
    property real wheelStep: 216

    contentWidth: availableWidth
    clip: true

    WheelHandler {
        // Attach to the internal Flickable so we see the event before its own
        // wheel handler and can stop it from scrolling a second time.
        target: root.contentItem
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad

        onWheel: (event) => {
            const flickable = root.contentItem
            if (!flickable)
                return
            const maxY = Math.max(0, flickable.contentHeight - flickable.height)
            if (maxY <= 0)
                return
            // Touchpads send a pixel delta and keep native 1:1 momentum;
            // only notched mouse wheels need the larger fixed step.
            if (Math.abs(event.pixelDelta.y) > 0)
                return
            const angleDelta = event.angleDelta.y
            if (angleDelta === 0)
                return
            const distance = angleDelta / 120 * root.wheelStep
            const nextY = Math.max(0, Math.min(maxY, flickable.contentY - distance))
            if (nextY === flickable.contentY)
                return // at an edge: let a parent ScrollView continue scrolling
            flickable.contentY = nextY
            event.accepted = true
        }
    }
}
