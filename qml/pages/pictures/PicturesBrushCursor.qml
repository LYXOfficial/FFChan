import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// WYSIWYG brush cursor ring (exact painted size & Keep/Remove colour indicator).
Item {
    id: brushCursorOverlay
    required property var page
    // Pointer state + image-stage geometry come from PicturesImageStage / PicturesPanZoomArea.
    required property real hoverX
    required property real hoverY
    required property bool pointerInside
    required property bool altHeld
    required property bool panning
    required property real stageX
    required property real stageY
    z: 25
    readonly property bool isBrush: page.canvasTool === "keepBrush"
                                    || page.canvasTool === "removeBrush"
    readonly property bool effectiveKeep: altHeld
                                          ? (page.canvasTool !== "keepBrush")
                                          : (page.canvasTool === "keepBrush")
    visible: isBrush && pointerInside && !panning
    readonly property real diam: page.currentBrushDisplayDiameter()
    width: diam
    height: diam
    x: stageX + hoverX - width * 0.5
    y: stageY + hoverY - height * 0.5

    Rectangle {
        anchors.fill: parent
        radius: width * 0.5
        color: brushCursorOverlay.effectiveKeep
               ? Qt.rgba(0.13, 0.77, 0.37, 0.10)
               : Qt.rgba(0.94, 0.27, 0.27, 0.10)
        border.width: 2
        border.color: "#FFFFFF"
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        radius: width * 0.5
        color: "transparent"
        border.width: 1.5
        border.color: brushCursorOverlay.effectiveKeep ? "#22C55E" : "#EF4444"
    }
    Rectangle {
        anchors.centerIn: parent
        width: 4; height: 4; radius: 2
        color: brushCursorOverlay.effectiveKeep ? "#22C55E" : "#EF4444"
        border.width: 1; border.color: "#FFFFFF"
    }
}
