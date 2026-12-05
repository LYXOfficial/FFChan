import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// PPT-style matting region box (magenta mask frame + 4 resize handles).
// `parent` is the image stage, exactly as before the split.
Rectangle {
    id: mattingRegionOverlay
    objectName: "mattingRegionOverlay"
    required property var page
    // The image stage (parent at runtime) — used for the same pixel math as before.
    required property Item stageItem
    visible: page.inspectorTab === 2 && page.useRegionBox
             && page.mattingMode !== "none"
    x: page.regionX * parent.width
    y: page.regionY * parent.height
    width: page.regionW * parent.width
    height: page.regionH * parent.height
    color: "transparent"
    border.width: 2
    border.color: theme.accentTextColor

    Rectangle {
        width: 14; height: 14; radius: 7; x: -7; y: -7
        color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
        MouseArea {
            anchors.fill: parent; cursorShape: Qt.SizeFDiagCursor
            onPositionChanged: (m) => {
                if (!pressed) return
                const nx = Math.max(0, Math.min(page.regionX + page.regionW - 0.1, page.regionX + m.x / stageItem.width))
                const ny = Math.max(0, Math.min(page.regionY + page.regionH - 0.1, page.regionY + m.y / stageItem.height))
                page.regionW += (page.regionX - nx)
                page.regionH += (page.regionY - ny)
                page.regionX = nx; page.regionY = ny
                page.schedulePreview(true)
            }
        }
    }
    Rectangle {
        width: 14; height: 14; radius: 7; x: parent.width - 7; y: -7
        color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
        MouseArea {
            anchors.fill: parent; cursorShape: Qt.SizeBDiagCursor
            onPositionChanged: (m) => {
                if (!pressed) return
                const nw = Math.max(0.1, Math.min(1.0 - page.regionX, page.regionW + m.x / stageItem.width))
                const ny = Math.max(0, Math.min(page.regionY + page.regionH - 0.1, page.regionY + m.y / stageItem.height))
                page.regionH += (page.regionY - ny)
                page.regionY = ny
                page.regionW = nw
                page.schedulePreview(true)
            }
        }
    }
    Rectangle {
        width: 14; height: 14; radius: 7; x: -7; y: parent.height - 7
        color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
        MouseArea {
            anchors.fill: parent; cursorShape: Qt.SizeBDiagCursor
            onPositionChanged: (m) => {
                if (!pressed) return
                const nx = Math.max(0, Math.min(page.regionX + page.regionW - 0.1, page.regionX + m.x / stageItem.width))
                const nh = Math.max(0.1, Math.min(1.0 - page.regionY, page.regionH + m.y / stageItem.height))
                page.regionW += (page.regionX - nx)
                page.regionX = nx
                page.regionH = nh
                page.schedulePreview(true)
            }
        }
    }
    Rectangle {
        width: 14; height: 14; radius: 7; x: parent.width - 7; y: parent.height - 7
        color: theme.surfaceColor; border.width: 2; border.color: theme.accentTextColor
        MouseArea {
            anchors.fill: parent; cursorShape: Qt.SizeFDiagCursor
            onPositionChanged: (m) => {
                if (!pressed) return
                page.regionW = Math.max(0.1, Math.min(1.0 - page.regionX, page.regionW + m.x / stageItem.width))
                page.regionH = Math.max(0.1, Math.min(1.0 - page.regionY, page.regionH + m.y / stageItem.height))
                page.schedulePreview(true)
            }
        }
    }
}
