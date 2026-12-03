import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

Popup {
    id: flyout

    // Persist expanded log task IDs OUTSIDE Repeater so live progress ticks never collapse open logs!
    property var expandedLogIds: ({})
    // Full failure-reason details expanded per task (same rationale as logs).
    property var expandedErrorIds: ({})
    property var confirmDialog: null

    function isLogExpanded(taskId) {
        return expandedLogIds[taskId] === true
    }

    function toggleLog(taskId) {
        let copy = Object.assign({}, expandedLogIds)
        copy[taskId] = !copy[taskId]
        expandedLogIds = copy
    }

    function isErrorExpanded(taskId) {
        return expandedErrorIds[taskId] === true
    }

    function toggleError(taskId) {
        let copy = Object.assign({}, expandedErrorIds)
        copy[taskId] = !copy[taskId]
        expandedErrorIds = copy
    }

    // Titles look like "<file name> → FORMAT" or "<file name> · 提取帧". Split
    // them so a middle-elided name can never swallow the file extension: the
    // stem is the only part that gets shortened.
    function titleParts(fullTitle) {
        const text = String(fullTitle === undefined || fullTitle === null ? "" : fullTitle)
        let splitAt = -1
        const separators = [" → ", " · "]
        for (let i = 0; i < separators.length; i++) {
            const at = text.lastIndexOf(separators[i])
            if (at > splitAt) splitAt = at
        }
        let name = text
        let tail = ""
        if (splitAt > 0) {
            name = text.slice(0, splitAt)
            tail = text.slice(splitAt)
        }
        let stem = name
        let ext = ""
        const dot = name.lastIndexOf(".")
        if (dot > 0 && dot < name.length - 1) {
            const candidate = name.slice(dot + 1)
            if (/^[A-Za-z0-9]{1,8}$/.test(candidate)) {
                stem = name.slice(0, dot)
                ext = "." + candidate
            }
        }
        return { stem: stem, ext: ext, tail: tail }
    }

    width: 420
    implicitHeight: Math.min(520, contentCol.implicitHeight + 28)
    padding: 14
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 170; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.95; to: 1.0; duration: 190; easing.type: Easing.OutExpo }
        }
    }

    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 110; easing.type: Easing.InQuad }
            NumberAnimation { property: "scale"; from: 1.0; to: 0.97; duration: 110; easing.type: Easing.InQuad }
        }
    }

    background: Item {
        Rectangle {
            id: cardBg
            anchors.fill: parent
            radius: 16
            color: theme.surfaceColor
            border.width: 1
            border.color: theme.borderColor
            visible: false
        }
        MultiEffect {
            source: cardBg
            anchors.fill: cardBg
            shadowEnabled: true
            shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.58) : Qt.rgba(0, 0, 0, 0.18)
            shadowBlur: 0.85
            shadowVerticalOffset: 8
            shadowHorizontalOffset: 0
            autoPaddingEnabled: true
        }
    }

    ColumnLayout {
        id: contentCol
        width: flyout.availableWidth
        spacing: 10

        // Header
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FaIcon { name: "tasks"; size: 14; color: theme.accentTextColor }
            Label {
                text: (i18n.locale, i18n.tr("queue.title"))
                color: theme.textColor
                font.pixelSize: 14
                font.weight: Font.Bold
            }
            Label {
                text: taskQueue.activeCount > 0 ? ("· " + taskQueue.activeCount) : ""
                color: theme.accentTextColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }

            Item { Layout.fillWidth: true }

            PillButton {
                visible: taskQueue.tasks.length > 0
                iconName: "broom"
                text: (i18n.locale, i18n.tr("queue.clearFinished"))
                verticalPadding: 4; horizontalPadding: 10
                onClicked: taskQueue.clearFinished()
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        // Batch conflict bar: appears when at least two tasks are waiting on an
        // output-path conflict, so the user can resolve them in one action while
        // per-row buttons remain available for individual handling.
        Rectangle {
            id: batchConflictBar
            readonly property int pending: taskQueue.tasks.length >= 0 ? taskQueue.conflictCount() : 0
            visible: pending >= 2
            Layout.fillWidth: true
            radius: 10
            color: theme.subtleColor
            border.width: 1
            border.color: "#E59400"
            implicitHeight: batchConflictCol.implicitHeight + 16

            ColumnLayout {
                id: batchConflictCol
                anchors.fill: parent
                anchors.margins: 8
                spacing: 7

                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("queue.batchConflictBody")).arg(batchConflictBar.pending)
                    color: "#E59400"
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    PillButton {
                        Layout.fillWidth: true
                        primary: true
                        text: (i18n.locale, i18n.tr("queue.batchReplace"))
                        verticalPadding: 4; horizontalPadding: 6
                        onClicked: {
                            const run = function() { taskQueue.resolveAllConflicts("replace") }
                            if (flyout.confirmDialog) {
                                flyout.confirmDialog.ask(
                                    (i18n.locale, i18n.tr("queue.batchReplaceConfirmTitle")),
                                    (i18n.locale, i18n.tr("queue.batchReplaceConfirmBody")).arg(batchConflictBar.pending),
                                    (i18n.locale, i18n.tr("queue.batchReplace")),
                                    run)
                            } else {
                                run()
                            }
                        }
                    }
                    PillButton {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("queue.batchRename"))
                        verticalPadding: 4; horizontalPadding: 6
                        onClicked: taskQueue.resolveAllConflicts("rename")
                    }
                    PillButton {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("queue.batchSkip"))
                        verticalPadding: 4; horizontalPadding: 6
                        onClicked: taskQueue.resolveAllConflicts("skip")
                    }
                }
            }
        }

        // Empty state (clean centered text only, no redundant icon)
        Item {
            visible: taskQueue.tasks.length === 0
            Layout.fillWidth: true
            implicitHeight: 84

            Label {
                anchors.centerIn: parent
                text: (i18n.locale, i18n.tr("queue.emptyTitle"))
                color: theme.mutedTextColor
                font.pixelSize: 13
                font.weight: Font.Medium
            }
        }

        // Task list
        ScrollView {
            visible: taskQueue.tasks.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(410, listCol.implicitHeight + 6)
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                id: listCol
                width: parent.width
                spacing: 8

                Repeater {
                    model: taskQueue.tasks
                    delegate: Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: itemCol.implicitHeight + 20

                        // Every concurrently running row polls its own progress so
                        // parallel jobs stay live without rebuilding delegates.
                        property real rowProgress: modelData.progress
                        property string rowStats: ""
                        property string rowEta: ""
                        // Cached "this task has a log" flag: probing a 1-char log
                        // tail is cheap, but doing it for every row on every stderr
                        // chunk is not, so it is polled at a low frequency instead.
                        property bool rowHasLog: false
                        radius: 11
                        color: theme.subtleColor
                        border.width: 1
                        border.color: modelData.status === "conflict" ? "#E59400"
                                      : modelData.status === "running" ? theme.accentBorderColor
                                      : theme.borderColor

                        Timer {
                            interval: 400
                            repeat: true
                            triggeredOnStart: true
                            running: modelData.status === "running"
                            onTriggered: {
                                rowProgress = taskQueue.taskProgress(modelData.id)
                                rowStats = taskQueue.taskStats(modelData.id)
                                rowEta = taskQueue.taskEta(modelData.id)
                            }
                        }

                        // Poll only until the first log chunk arrives, then stop.
                        Timer {
                            interval: 700
                            repeat: true
                            triggeredOnStart: true
                            running: flyout.opened && !rowHasLog
                            onTriggered: rowHasLog = taskQueue.taskLogTail(modelData.id, 1).length > 0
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
                                    name: modelData.category === "media" ? "film"
                                          : modelData.category === "image" ? "image"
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
                                        readonly property var parts: flyout.titleParts(modelData.title)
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
                                        readonly property string liveStats: modelData.status === "running" ? rowStats : ""
                                        readonly property string liveEta: modelData.status === "running" ? rowEta : ""
                                        text: (i18n.locale, i18n.tr("status." + modelData.status))
                                              + ((modelData.status === "running" || modelData.status === "paused") ? (" · " + progStr) : "")
                                              + (liveEta.length > 0 ? (" · " + (i18n.locale, i18n.tr("queue.eta")) + " " + liveEta) : "")
                                              + (liveStats.length > 0 ? (" · " + liveStats) : "")
                                        color: modelData.status === "completed" ? "#2EB872"
                                               : modelData.status === "failed" ? "#E54D42"
                                               : (modelData.status === "paused" || modelData.status === "conflict") ? "#E59400"
                                               : modelData.status === "running" ? theme.accentTextColor
                                               : theme.mutedTextColor
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }

                                // Pause / Resume
                                // C++ decides whether pausing/cancelling this task is
                                // actually supported (running image/document jobs are not).
                                PillButton {
                                    visible: (modelData.status === "queued" || modelData.status === "running") &&
                                             taskQueue.canPause(modelData.id)
                                    iconName: "pause"
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: taskQueue.pauseTask(modelData.id)
                                }
                                PillButton {
                                    visible: modelData.status === "paused"
                                    iconName: "play"
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: taskQueue.resumeTask(modelData.id)
                                }

                                // Instant Cancel
                                PillButton {
                                    visible: modelData.status.length > 0 && taskQueue.canCancel(modelData.id)
                                    iconName: "stop"
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: taskQueue.cancelTask(modelData.id)
                                }

                                // Log Toggle (persists stably across progress updates!)
                                PillButton {
                                    visible: rowHasLog
                                    iconName: "terminal"
                                    active: flyout.isLogExpanded(modelData.id)
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: flyout.toggleLog(modelData.id)
                                }

                                // Full failure reason (expandable, scrollable; never elided)
                                PillButton {
                                    visible: (modelData.status === "failed" || modelData.status === "cancelled") &&
                                             taskQueue.taskErrorMessage(modelData.id).length > 0
                                    iconName: "info-circle"
                                    text: (i18n.locale, i18n.tr("queue.details"))
                                    active: flyout.isErrorExpanded(modelData.id)
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: flyout.toggleError(modelData.id)
                                }

                                // Open (single-file only) & Reveal on completion
                                PillButton {
                                    visible: modelData.status === "completed" && sysfetch.pathExists(modelData.outputPath)
                                    iconName: "external-link-alt"
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: sysfetch.openInDefaultApp(modelData.outputPath)
                                }
                                PillButton {
                                    visible: modelData.status === "completed" && sysfetch.resolveOutputPath(modelData.outputPath).length > 0
                                    iconName: "folder-open"
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: sysfetch.revealInFileManager(modelData.outputPath)
                                }

                                // Rerun completed / interrupted / cancelled / failed task (when source file still exists)
                                PillButton {
                                    visible: (modelData.status === "completed" || modelData.status === "cancelled" || modelData.status === "failed")
                                             && (modelData.inputPath.length === 0 || sysfetch.pathExists(modelData.inputPath))
                                    iconName: "redo"
                                    text: modelData.status === "completed" ? "" : (i18n.locale, i18n.tr("queue.rerun"))
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: taskQueue.rerunTask(modelData.id)
                                }

                                // Delete output file(s) (with confirmation)
                                PillButton {
                                    // Batch frame tasks output a directory; deleting it
                                    // wholesale would drop unrelated files, so it is hidden.
                                    visible: modelData.status === "completed" &&
                                             !taskQueue.outputIsDirectory(modelData.id) &&
                                             sysfetch.resolveOutputPath(modelData.outputPath).length > 0
                                    iconName: "trash"
                                    verticalPadding: 4; horizontalPadding: 8
                                    onClicked: {
                                        const tid = modelData.id
                                        const path = modelData.outputPath
                                        flyout.confirmDialog.ask(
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
                                    visible: modelData.status === "completed" || modelData.status === "failed" || modelData.status === "cancelled"
                                    iconName: "times"
                                    verticalPadding: 4; horizontalPadding: 7
                                    onClicked: taskQueue.removeTask(modelData.id)
                                }
                            }

                            // Existing-file conflict resolution bar (Replace / Rename / Reselect / Continue)
                            RowLayout {
                                visible: modelData.status === "conflict"
                                Layout.fillWidth: true
                                spacing: 6

                                PillButton {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("queue.conflict.overwrite"))
                                    verticalPadding: 4; horizontalPadding: 6
                                    onClicked: taskQueue.resolveConflict(modelData.id, "overwrite")
                                }
                                PillButton {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("queue.conflict.rename"))
                                    verticalPadding: 4; horizontalPadding: 6
                                    onClicked: taskQueue.resolveConflict(modelData.id, "rename")
                                }
                                PillButton {
                                    Layout.fillWidth: true
                                    text: (i18n.locale, i18n.tr("queue.conflict.reselect"))
                                    verticalPadding: 4; horizontalPadding: 6
                                    onClicked: {
                                        const ext = sysfetch.fileExtension(modelData.outputPath)
                                        const filter = ext.length > 0 ? ("*." + ext + " (*." + ext + ");;All Files (*)") : "All Files (*)"
                                        const chosen = sysfetch.saveFile(filter, (i18n.locale, i18n.tr("queue.conflict.selectOutput")), modelData.outputPath)
                                        if (chosen && chosen.length > 0) {
                                            taskQueue.resolveConflict(modelData.id, "reselect", chosen)
                                        }
                                    }
                                }
                                PillButton {
                                    Layout.fillWidth: true
                                    primary: true
                                    text: (i18n.locale, i18n.tr("queue.conflict.continue"))
                                    verticalPadding: 4; horizontalPadding: 6
                                    onClicked: taskQueue.resolveConflict(modelData.id, "continue")
                                }
                            }

                            // Scrollable full failure reason (FFmpeg stderr tail, exit
                            // code, document engine error) — no elide/line limit.
                            ScrollView {
                                visible: (modelData.status === "failed" || modelData.status === "cancelled") &&
                                         flyout.isErrorExpanded(modelData.id)
                                Layout.fillWidth: true
                                Layout.preferredHeight: 120
                                clip: true

                                TextArea {
                                    objectName: "queueErrorView"
                                    readOnly: true
                                    text: taskQueue.taskErrorMessage(modelData.id)
                                    color: modelData.status === "failed" ? "#E54D42" : theme.mutedTextColor
                                    font.family: "monospace"
                                    font.pixelSize: 10
                                    wrapMode: TextEdit.Wrap
                                    background: Rectangle {
                                        radius: 7
                                        color: theme.inputColor
                                        border.width: 1; border.color: theme.borderColor
                                    }
                                }
                            }

                            AppProgressBar {
                                Layout.fillWidth: true
                                visible: modelData.status === "running" || modelData.status === "paused"
                                value: rowProgress
                                paused: modelData.status === "paused"
                            }

                            ScrollView {
                                visible: flyout.isLogExpanded(modelData.id)
                                Layout.fillWidth: true
                                Layout.preferredHeight: 110
                                clip: true
                                onVisibleChanged: {
                                    if (visible) logArea.logText = taskQueue.taskLogTail(modelData.id, 8192)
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
                                        running: flyout.opened && flyout.isLogExpanded(modelData.id)
                                        onTriggered: logArea.logText = taskQueue.taskLogTail(modelData.id, 8192)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
