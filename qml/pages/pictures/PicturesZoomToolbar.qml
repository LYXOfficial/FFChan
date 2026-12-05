import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Dedicated Floating Zoom & Reset Toolbar (Bottom-Right above metadata bar, never clipped!)

// Dedicated floating zoom & reset toolbar (bottom-right above metadata bar, never clipped!).
Rectangle {
    required property var page
    // Height of the batch strip living in PicturesCanvasPane.qml.
    required property real batchStripHeight
    visible: page.inputPath.length > 0 && !page.compareSideBySide
    z: 30
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    anchors.rightMargin: 12
    anchors.bottomMargin: page.batchMode ? (batchStripHeight + 20) : 60
    height: 36
    width: zoomPillRow.implicitWidth + 12
    radius: 18
    color: theme.surfaceColor
    border.width: 1; border.color: theme.borderColor

    RowLayout {
        id: zoomPillRow
        anchors.centerIn: parent
        spacing: 4
        PillButton { iconName: "search-minus"; verticalPadding: 4; horizontalPadding: 8; onClicked: page.setZoom(page.zoomScale / 1.25) }
        PillButton {
            text: Math.round(page.zoomScale * 100) + "%"
            active: Math.abs(page.zoomScale - 1.0) < 0.01
            verticalPadding: 4; horizontalPadding: 9
            onClicked: { page.setZoom(1.0); page.panX = 0; page.panY = 0 }
        }
        PillButton { iconName: "search-plus"; verticalPadding: 4; horizontalPadding: 8; onClicked: page.setZoom(page.zoomScale * 1.25) }
        PillButton {
            iconName: "compress"
            active: page.autoFit && page.panX === 0 && page.panY === 0
            verticalPadding: 4; horizontalPadding: 8
            onClicked: page.resetViewToFit()
        }
    }
}
