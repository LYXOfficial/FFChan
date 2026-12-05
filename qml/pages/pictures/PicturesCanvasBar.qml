import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Top Floating Canvas Bar (Side-by-Side Compare, Brushes, Zoom Controls, Reset)
RowLayout {
    required property var page
    visible: page.inputPath.length > 0
    anchors.top: parent.top
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.margins: 10
    spacing: 6

    PillButton {
        iconName: "columns"
        text: (i18n.locale, i18n.tr("pictures.compareOriginal"))
        active: page.compareSideBySide
        verticalPadding: 5; horizontalPadding: 10
        onClicked: page.compareSideBySide = !page.compareSideBySide
    }

    PillButton {
        visible: !page.compareSideBySide && page.inspectorTab === 2 && !imageService.isAnimated
        iconName: "paint-brush"
        text: (i18n.locale, i18n.tr("pictures.brushKeep"))
        active: page.canvasTool === "keepBrush"
        verticalPadding: 5; horizontalPadding: 10
        onClicked: {
            page.canvasTool = (page.canvasTool === "keepBrush") ? "none" : "keepBrush"
        }
    }

    PillButton {
        visible: !page.compareSideBySide && page.inspectorTab === 2 && !imageService.isAnimated
        iconName: "eraser"
        text: (i18n.locale, i18n.tr("pictures.brushRemove"))
        active: page.canvasTool === "removeBrush"
        verticalPadding: 5; horizontalPadding: 10
        onClicked: {
            page.canvasTool = (page.canvasTool === "removeBrush") ? "none" : "removeBrush"
        }
    }

    PillButton {
        visible: !page.compareSideBySide && page.inspectorTab === 2 && !imageService.isAnimated && imageService.strokeCount > 0
        iconName: "undo"
        text: (i18n.locale, i18n.tr("pictures.undoStroke"))
        verticalPadding: 5; horizontalPadding: 10
        onClicked: {
            imageService.undoStroke()
            page.schedulePreview(true)
        }
    }

    Item { Layout.fillWidth: true }

    PillButton {
        iconName: "undo"
        text: (i18n.locale, i18n.tr("common.reset"))
        verticalPadding: 5; horizontalPadding: 10
        onClicked: page.resetEdits(true)
    }
}
