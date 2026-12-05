import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Rotating crop frame + dimmed curtains + rule-of-thirds grid + 4 corner handles.
// The facade property keeps its original name (`picturesPage`) so the line
// `rotation: picturesPage.cropAngle` below stays a verbatim copy of the page
// binding the smoke test asserts on (cropFrameBox.rotation === cropAngle).
Item {
    id: cropOverlay
    required property var picturesPage
    required property Item stageItem
    visible: picturesPage.cropFrameEditing
    anchors.fill: parent

    readonly property real rx: picturesPage.cropX * width
    readonly property real ry: picturesPage.cropY * height
    readonly property real rw: picturesPage.cropW * width
    readonly property real rh: picturesPage.cropH * height

    // Clipped dimmed curtains surrounding the rotated crop rectangle
    Item {
        anchors.fill: parent
        clip: true
        Item {
            x: cropOverlay.rx
            y: cropOverlay.ry
            width: cropOverlay.rw
            height: cropOverlay.rh
            rotation: picturesPage.cropAngle
            readonly property real pad: Math.hypot(stageItem.width, stageItem.height) + 200
            Rectangle { x: -parent.pad; y: -parent.pad; width: parent.width + parent.pad * 2; height: parent.pad; color: Qt.rgba(0, 0, 0, 0.56) }
            Rectangle { x: -parent.pad; y: parent.height; width: parent.width + parent.pad * 2; height: parent.pad; color: Qt.rgba(0, 0, 0, 0.56) }
            Rectangle { x: -parent.pad; y: 0; width: parent.pad; height: parent.height; color: Qt.rgba(0, 0, 0, 0.56) }
            Rectangle { x: parent.width; y: 0; width: parent.pad; height: parent.height; color: Qt.rgba(0, 0, 0, 0.56) }
        }
    }

    Rectangle {
        id: cropFrameBox
        objectName: "cropFrameBox"
        x: cropOverlay.rx
        y: cropOverlay.ry
        width: cropOverlay.rw
        height: cropOverlay.rh
        rotation: picturesPage.cropAngle
        color: "transparent"
        border.width: 2
        border.color: theme.color

        // Subtle rule-of-thirds guides inside active crop window
        Rectangle { x: parent.width / 3; y: 0; width: 1; height: parent.height; color: Qt.rgba(1, 1, 1, 0.35) }
        Rectangle { x: parent.width * 2 / 3; y: 0; width: 1; height: parent.height; color: Qt.rgba(1, 1, 1, 0.35) }
        Rectangle { x: 0; y: parent.height / 3; width: parent.width; height: 1; color: Qt.rgba(1, 1, 1, 0.35) }
        Rectangle { x: 0; y: parent.height * 2 / 3; width: parent.width; height: 1; color: Qt.rgba(1, 1, 1, 0.35) }
        // Top-edge orientation tick so 90°/180° turns of the crop box stay clear
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 2
            width: Math.min(28, parent.width * 0.35)
            height: 3
            radius: 1.5
            color: theme.color
        }

        // Drag entire crop box (in stageItem coordinates regardless of cropAngle)
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.SizeAllCursor
            property real startStageX: 0
            property real startStageY: 0
            property real initCropX: 0
            property real initCropY: 0
            onPressed: (m) => {
                const pt = mapToItem(stageItem, m.x, m.y)
                startStageX = pt.x
                startStageY = pt.y
                initCropX = picturesPage.cropX
                initCropY = picturesPage.cropY
            }
            onPositionChanged: (m) => {
                if (!pressed) return
                const pt = mapToItem(stageItem, m.x, m.y)
                const dx = (pt.x - startStageX) / Math.max(1, stageItem.width)
                const dy = (pt.y - startStageY) / Math.max(1, stageItem.height)
                picturesPage.cropX = Math.max(0, Math.min(1.0 - picturesPage.cropW, initCropX + dx))
                picturesPage.cropY = Math.max(0, Math.min(1.0 - picturesPage.cropH, initCropY + dy))
                picturesPage.hasUnsavedChanges = true
            }
        }

    }
        // 4 corner handles (Hold Ctrl / Shift / Alt to preserve current crop aspect ratio!)
        Repeater {
            model: [
                { sx: -1, sy: -1, diag: 0 },
                { sx:  1, sy: -1, diag: 1 },
                { sx: -1, sy:  1, diag: 1 },
                { sx:  1, sy:  1, diag: 0 }
            ]
            delegate: Rectangle {
                width: 14; height: 14; radius: 7
                readonly property real handleRad: picturesPage.cropAngle * Math.PI / 180.0
                readonly property real hw2: cropFrameBox.width * 0.5
                readonly property real hh2: cropFrameBox.height * 0.5
                readonly property real cornerX: cropFrameBox.x + hw2
                    + (modelData.sx < 0 ? -hw2 : hw2) * Math.cos(handleRad)
                    - (modelData.sy < 0 ? -hh2 : hh2) * Math.sin(handleRad)
                readonly property real cornerY: cropFrameBox.y + hh2
                    + (modelData.sx < 0 ? -hw2 : hw2) * Math.sin(handleRad)
                    + (modelData.sy < 0 ? -hh2 : hh2) * Math.cos(handleRad)
                // R6-10: keep the grab handle inside the canvas even when a large
                // rotated crop frame puts its mathematical corner outside the view.
                x: Math.max(7, Math.min(cropOverlay.width - 7, cornerX)) - 7
                y: Math.max(7, Math.min(cropOverlay.height - 7, cornerY)) - 7
                color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
                MouseArea {
                    anchors.fill: parent
                    cursorShape: {
                        const a = Math.abs(picturesPage.cropAngle % 180)
                        const flip = (a > 45 && a < 135)
                        return (modelData.diag === 0) !== flip ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                    }
                    property real lockRatio: 1.0
                    property real oppX: 0
                    property real oppY: 0
                    property real rad: 0
                    onPressed: {
                        const W = Math.max(1, stageItem.width)
                        const H = Math.max(1, stageItem.height)
                        const hw = picturesPage.cropW * W * 0.5
                        const hh = picturesPage.cropH * H * 0.5
                        const cx = (picturesPage.cropX + picturesPage.cropW * 0.5) * W
                        const cy = (picturesPage.cropY + picturesPage.cropH * 0.5) * H
                        rad = picturesPage.cropAngle * Math.PI / 180.0
                        const c = Math.cos(rad)
                        const s = Math.sin(rad)
                        const ox = -modelData.sx * hw
                        const oy = -modelData.sy * hh
                        oppX = cx + ox * c - oy * s
                        oppY = cy + ox * s + oy * c
                        lockRatio = (hw * 2.0) / Math.max(1.0, hh * 2.0)
                    }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        const W = Math.max(1, stageItem.width)
                        const H = Math.max(1, stageItem.height)
                        const pt = mapToItem(stageItem, m.x, m.y)
                        const vx = pt.x - oppX
                        const vy = pt.y - oppY
                        const c = Math.cos(rad)
                        const s = Math.sin(rad)
                        const ux = vx * c + vy * s
                        const uy = -vx * s + vy * c
                        const minW = Math.max(4, 0.05 * W)
                        const minH = Math.max(4, 0.05 * H)
                        let nwPx = Math.max(minW, Math.min(W, modelData.sx * ux))
                        let nhPx = Math.max(minH, Math.min(H, modelData.sy * uy))
                        const keepProp = (m.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.AltModifier)) !== 0
                        if (keepProp && lockRatio > 0.01) {
                            nhPx = Math.max(minH, Math.min(H, nwPx / lockRatio))
                            nwPx = Math.max(minW, Math.min(W, nhPx * lockRatio))
                        }
                        const hx = modelData.sx * nwPx * 0.5
                        const hy = modelData.sy * nhPx * 0.5
                        const ncx = oppX + hx * c - hy * s
                        const ncy = oppY + hx * s + hy * c
                        const newW = nwPx / W
                        const newH = nhPx / H
                        picturesPage.cropW = newW
                        picturesPage.cropH = newH
                        picturesPage.cropX = Math.max(0, Math.min(1.0 - newW, ncx / W - newW * 0.5))
                        picturesPage.cropY = Math.max(0, Math.min(1.0 - newH, ncy / H - newH * 0.5))
                        picturesPage.hasUnsavedChanges = true
                    }
                }
            }
        }
}
