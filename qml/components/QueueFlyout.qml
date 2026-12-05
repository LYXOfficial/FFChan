import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import "queue"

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
        AppScrollView {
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
                    delegate: QueueTaskRow {
                        Layout.fillWidth: true
                        page: flyout
                    }
                }
            }
        }
    }
}
