import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

// One row in the floating task queue. Owns its own progress/log polling timers
// so parallel jobs stay live without rebuilding delegates; the surrounding
// QueueFlyout (page) supplies expansion state, titles and confirmDialog.
Rectangle {
    id: root

    required property var page
    // Injected by the Repeater's delegate context. Declaring it as a required
    // property (instead of reading modelData in a binding) is what makes the
    // role assignment notify the derived bindings below on delegate creation.
    required property var modelData

    readonly property var task: modelData
    readonly property int taskId: modelData ? modelData.id : 0
    readonly property bool logExpanded: page ? page.isLogExpanded(taskId) : false
    readonly property bool errorExpanded: page ? page.isErrorExpanded(taskId) : false

    implicitHeight: itemCol.implicitHeight + 20

    // Every concurrently running row polls its own progress so
    // parallel jobs stay live without rebuilding delegates.
    property real rowProgress: task.progress
    property string rowStats: ""
    property string rowEta: ""
    // Cached "this task has a log" flag: probing a 1-char log
    // tail is cheap, but doing it for every row on every stderr
    // chunk is not, so it is polled at a low frequency instead.
    property bool rowHasLog: false
    radius: 11
    color: theme.subtleColor
    border.width: 1
    border.color: task.status === "conflict" ? "#E59400"
                  : task.status === "running" ? theme.accentBorderColor
                  : theme.borderColor

    Timer {
        interval: 400
        repeat: true
        triggeredOnStart: true
        running: task.status === "running"
        onTriggered: {
            rowProgress = taskQueue.taskProgress(taskId)
            rowStats = taskQueue.taskStats(taskId)
            rowEta = taskQueue.taskEta(taskId)
        }
    }

    // Poll only until the first log chunk arrives, then stop.
    Timer {
        interval: 700
        repeat: true
        triggeredOnStart: true
        running: page.opened && !rowHasLog
        onTriggered: rowHasLog = taskQueue.taskLogTail(taskId, 1).length > 0
    }

    ColumnLayout {
        id: itemCol
        anchors.fill: parent
        anchors.margins: 10
        spacing: 7

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FaIcon {
                name: task.category === "media" ? "film"
                      : task.category === "image" ? "image"
                      : "file-alt"
                size: 13
                color: theme.accentTextColor
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                // Only the name stem is middle-elided; ".wav" and
                // "→ MP4" stay fully readable at every width with zero slack.
                Item {
                    id: titleWrap
                    Layout.fillWidth: true
                    implicitHeight: taskTitleLabel.implicitHeight
                    readonly property var parts: page.titleParts(task.title)
                    TextMetrics {
                        id: taskTailMetrics
                        font: taskTitleLabel.font
                        text: titleWrap.parts.ext + titleWrap.parts.tail
                    }
                    TextMetrics {
                        id: taskStemMetrics
                        font: taskTitleLabel.font
                        text: titleWrap.parts.stem
                        elide: Text.ElideMiddle
                        elideWidth: Math.max(0, titleWrap.width - taskTailMetrics.advanceWidth)
                    }
                    Label {
                        id: taskTitleLabel
                        anchors.left: parent.left
                        anchors.right: parent.right
                        text: taskStemMetrics.elidedText + titleWrap.parts.ext + titleWrap.parts.tail
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignLeft
                        color: theme.textColor
                        font.pixelSize: 12; font.weight: Font.DemiBold
                    }
                }
                Label {
                    Layout.fillWidth: true
                    readonly property real liveProg: rowProgress
                    readonly property string progStr: (liveProg > 0.0005 && liveProg < 0.1)
                                                      ? ((liveProg * 100).toFixed(1) + "%")
                                                      : (Math.round(liveProg * 100) + "%")
                    readonly property string liveStats: task.status === "running" ? rowStats : ""
                    readonly property string liveEta: task.status === "running" ? rowEta : ""
                    // Which engine actually produced the output (documents only).
                    readonly property string engineHint: task.status === "completed" && task.engine
                                                         ? task.engine : ""
                    text: (i18n.locale, i18n.tr("status." + task.status))
                          + ((task.status === "running" || task.status === "paused") ? (" · " + progStr) : "")
                          + (liveEta.length > 0 ? (" · " + (i18n.locale, i18n.tr("queue.eta")) + " " + liveEta) : "")
                          + (liveStats.length > 0 ? (" · " + liveStats) : "")
                          + (engineHint.length > 0 ? (" · " + engineHint) : "")
                    color: task.status === "completed" ? "#2EB872"
                           : task.status === "failed" ? "#E54D42"
                           : (task.status === "paused" || task.status === "conflict") ? "#E59400"
                           : task.status === "running" ? theme.accentTextColor
                           : theme.mutedTextColor
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            // Pause / Resume
            // C++ decides whether pausing/cancelling this task is
            // actually supported (running image/document jobs are not).
            PillButton {
                visible: (task.status === "queued" || task.status === "running") &&
                         taskQueue.canPause(taskId)
                iconName: "pause"
                verticalPadding: 4; horizontalPadding: 8
                onClicked: taskQueue.pauseTask(taskId)
            }
            PillButton {
                visible: task.status === "paused"
                iconName: "play"
                verticalPadding: 4; horizontalPadding: 8
                onClicked: taskQueue.resumeTask(taskId)
            }

            // Instant Cancel
            PillButton {
                visible: task.status.length > 0 && taskQueue.canCancel(taskId)
                iconName: "stop"
                verticalPadding: 4; horizontalPadding: 8
                onClicked: taskQueue.cancelTask(taskId)
            }

            // Log Toggle (persists stably across progress updates!)
            PillButton {
                visible: rowHasLog
                iconName: "terminal"
                active: logExpanded
                verticalPadding: 4; horizontalPadding: 8
                onClicked: page.toggleLog(taskId)
            }

            // Full failure reason (expandable, scrollable; never elided)
            PillButton {
                visible: (task.status === "failed" || task.status === "cancelled") &&
                         taskQueue.taskErrorMessage(taskId).length > 0
                iconName: "info-circle"
                text: (i18n.locale, i18n.tr("queue.details"))
                active: errorExpanded
                verticalPadding: 4; horizontalPadding: 8
                onClicked: page.toggleError(taskId)
            }

            // Open (single-file only) & Reveal on completion
            PillButton {
                visible: task.status === "completed" && sysfetch.pathExists(task.outputPath)
                iconName: "external-link-alt"
                verticalPadding: 4; horizontalPadding: 8
                onClicked: sysfetch.openInDefaultApp(task.outputPath)
            }
            PillButton {
                visible: task.status === "completed" && sysfetch.resolveOutputPath(task.outputPath).length > 0
                iconName: "folder-open"
                verticalPadding: 4; horizontalPadding: 8
                onClicked: sysfetch.revealInFileManager(task.outputPath)
            }

            // Rerun completed / interrupted / cancelled / failed task (when source file still exists)
            PillButton {
                visible: (task.status === "completed" || task.status === "cancelled" || task.status === "failed")
                         && (task.inputPath.length === 0 || sysfetch.pathExists(task.inputPath))
                iconName: "redo"
                text: task.status === "completed" ? "" : (i18n.locale, i18n.tr("queue.rerun"))
                verticalPadding: 4; horizontalPadding: 8
                onClicked: taskQueue.rerunTask(taskId)
            }

            // Delete output file(s) (with confirmation)
            PillButton {
                // Batch frame tasks output a directory; deleting it
                // wholesale would drop unrelated files, so it is hidden.
                visible: task.status === "completed" &&
                         !taskQueue.outputIsDirectory(taskId) &&
                         sysfetch.resolveOutputPath(task.outputPath).length > 0
                iconName: "trash"
                verticalPadding: 4; horizontalPadding: 8
                onClicked: {
                    const tid = taskId
                    const path = task.outputPath
                    page.confirmDialog.ask(
                        (i18n.locale, i18n.tr("queue.deleteTitle")),
                        (i18n.locale, i18n.tr("queue.deleteBody")) + "\n" + path,
                        (i18n.locale, i18n.tr("common.delete")),
                        function() {
                            if (sysfetch.deleteFile(path)) taskQueue.removeTask(tid)
                        })
                }
            }

            // Remove finished item
            PillButton {
                visible: task.status === "completed" || task.status === "failed" || task.status === "cancelled"
                iconName: "times"
                verticalPadding: 4; horizontalPadding: 7
                onClicked: taskQueue.removeTask(taskId)
            }
        }

        // Existing-file conflict resolution bar (Replace / Rename / Reselect / Continue)
        RowLayout {
            visible: task.status === "conflict"
            Layout.fillWidth: true
            spacing: 6

            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("queue.conflict.overwrite"))
                verticalPadding: 4; horizontalPadding: 6
                onClicked: taskQueue.resolveConflict(taskId, "overwrite")
            }
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("queue.conflict.rename"))
                verticalPadding: 4; horizontalPadding: 6
                onClicked: taskQueue.resolveConflict(taskId, "rename")
            }
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("queue.conflict.reselect"))
                verticalPadding: 4; horizontalPadding: 6
                onClicked: {
                    const ext = sysfetch.fileExtension(task.outputPath)
                    const filter = ext.length > 0 ? ("*." + ext + " (*." + ext + ");;All Files (*)") : "All Files (*)"
                    const chosen = sysfetch.saveFile(filter, (i18n.locale, i18n.tr("queue.conflict.selectOutput")), task.outputPath)
                    if (chosen && chosen.length > 0) {
                        taskQueue.resolveConflict(taskId, "reselect", chosen)
                    }
                }
            }
            PillButton {
                Layout.fillWidth: true
                primary: true
                text: (i18n.locale, i18n.tr("queue.conflict.continue"))
                verticalPadding: 4; horizontalPadding: 6
                onClicked: taskQueue.resolveConflict(taskId, "continue")
            }
        }

        // Scrollable full failure reason (FFmpeg stderr tail, exit
        // code, document engine error) — no elide/line limit.
        ScrollView {
            visible: (task.status === "failed" || task.status === "cancelled") &&
                     errorExpanded
            Layout.fillWidth: true
            Layout.preferredHeight: 120
            clip: true

            TextArea {
                id: errorArea
                objectName: "queueErrorView"
                readOnly: true
                text: taskQueue.taskErrorMessage(taskId)
                color: task.status === "failed" ? "#E54D42" : theme.mutedTextColor
                font.family: "monospace"
                font.pixelSize: 10
                wrapMode: TextEdit.Wrap
                background: Rectangle {
                    radius: 7
                    color: theme.inputColor
                    border.width: 1; border.color: theme.borderColor
                }

                TextContextMenuArea {
                    editor: errorArea
                    contextMenu: errorMenu
                }
                AppContextMenu {
                    id: errorMenu
                    editor: errorArea
                }
            }
        }

        AppProgressBar {
            Layout.fillWidth: true
            visible: task.status === "running" || task.status === "paused"
            value: rowProgress
            paused: task.status === "paused"
        }

        ScrollView {
            visible: logExpanded
            Layout.fillWidth: true
            Layout.preferredHeight: 110
            clip: true
            onVisibleChanged: {
                if (visible) logArea.logText = taskQueue.taskLogTail(taskId, 8192)
            }

            TextArea {
                id: logArea
                objectName: "queueLogView"
                readOnly: true
                // Refreshed at 4 Hz only while this log is
                // expanded and the flyout is open.
                property string logText: ""
                text: logText
                color: theme.textColor
                font.family: "monospace"
                font.pixelSize: 10
                wrapMode: TextEdit.Wrap
                background: Rectangle {
                    radius: 7
                    color: theme.inputColor
                    border.width: 1; border.color: theme.borderColor
                }

                TextContextMenuArea {
                    editor: logArea
                    contextMenu: logMenu
                }

                AppContextMenu {
                    id: logMenu
                    objectName: "queueLogContextMenu"
                    editor: logArea
                }

                Timer {
                    interval: 250
                    repeat: true
                    // Freeze the live tail while the context menu is open: a text
                    // refresh would wipe the selection the user is about to copy.
                    running: page.opened && logExpanded && !logMenu.visible
                    onTriggered: logArea.logText = taskQueue.taskLogTail(taskId, 8192)
                }
            }
        }
    }
}
