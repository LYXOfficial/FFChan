import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Non-visual page glue: keyboard shortcuts, the taskQueue completion hook and
// the preview-debounce / copy-badge timers. Extracted from PicturesPage.qml so
// the page root only keeps its state, API and layout assembly.
Item {
    id: pageGlue
    required property var page

    readonly property alias commandCopyTimer: commandCopyTimer
    readonly property alias previewDebounce: previewDebounce

    Shortcut {
        // StandardKey.Undo carries several key bindings; `sequences` binds all of
        // them without the "only binding to one of multiple key bindings" warning.
        sequences: [ StandardKey.Undo ]
        enabled: page.visible && page.inspectorTab === 2
                 && page.inputPath.length > 0 && !page.batchMode
                 && imageService.strokeCount > 0
        onActivated: {
            imageService.undoStroke()
            page.schedulePreview(true)
        }
    }

    Shortcut {
        sequence: "["
        enabled: page.visible && page.inspectorTab === 2
                 && page.inputPath.length > 0 && !page.batchMode
        onActivated: page.brushSizePx = Math.max(4, page.brushSizePx - 4)
    }

    Shortcut {
        sequence: "]"
        enabled: page.visible && page.inspectorTab === 2
                 && page.inputPath.length > 0 && !page.batchMode
        onActivated: page.brushSizePx = Math.min(120, page.brushSizePx + 4)
    }

    Shortcut {
        sequence: "Escape"
        enabled: page.visible && page.canvasTool !== "none"
        onActivated: page.canvasTool = "none"
    }
    Connections {
        target: imageService
        function onExifChanged() {
            if (!page.batchMode || page.exifMode === "preserve") {
                page.syncExifFromService()
            }
        }
    }

    Connections {
        target: taskQueue
        function onTaskCompleted(id, success, outPath, msg) {
            if (success && outPath.length > 0 && outPath === page.outputPath) {
                page.lastExportedPath = outPath
                page.hasUnsavedChanges = false
            }
        }
    }

    Timer {
        id: commandCopyTimer
        interval: 1500
        onTriggered: page.commandCopied = false
    }

    Timer {
        id: previewDebounce
        interval: 24
        repeat: false
        onTriggered: {
            if (page.inputPath.length > 0) {
                imageService.updatePreview(page.buildOptions())
            }
        }
    }
}
