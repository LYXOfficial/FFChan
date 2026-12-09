import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Bottom task dock: progress, combination error, command preview and enqueue.
Rectangle {
    id: exportDock
    required property var page

    // Full command string, shared by the elided preview and its hover tooltip.
    readonly property string commandText: page.currentArgs().length > 0 ? ffmpeg.formatCommand(page.currentArgs()) : ""

    Timer {
        id: commandCopyTimer
        interval: 1500
        onTriggered: page.commandCopied = false
    }

    Layout.fillWidth: true
    implicitHeight: dockCol.implicitHeight + 20
    color: theme.surfaceColor

    ColumnLayout {
        id: dockCol
        anchors.fill: parent
        anchors.leftMargin: 22; anchors.rightMargin: 22; anchors.topMargin: 10; anchors.bottomMargin: 10
        spacing: 7

        AppProgressBar {
            Layout.fillWidth: true
            visible: taskQueue.running
            value: taskQueue.currentProgress
            paused: taskQueue.paused
        }

        Label {
            Layout.fillWidth: true
            visible: page.combinationError.length > 0
            text: page.combinationError
            color: "#E59400"
            font.pixelSize: 11
            elide: Text.ElideRight
        }

        RowLayout {
            Layout.fillWidth: true; spacing: 8

            ColumnLayout {
                Layout.fillWidth: true; spacing: 2
                CommandPreviewField {
                    id: commandPreviewLabel
                    Layout.fillWidth: true
                    commandText: exportDock.commandText
                    placeholderText: (i18n.locale, i18n.tr("convert.commandPlaceholder"))
                    alwaysShowTooltip: true
                }
                Label {
                    visible: taskQueue.running || page.lastExportedPath.length > 0
                    text: taskQueue.running
                          ? (taskQueue.currentTitle + " · "
                             + (taskQueue.currentProgress > 0.0005 && taskQueue.currentProgress < 0.1
                                ? (taskQueue.currentProgress * 100).toFixed(1) + "%"
                                : Math.round(taskQueue.currentProgress * 100) + "%")
                             + (taskQueue.runningEta.length > 0 ? (" · " + (i18n.locale, i18n.tr("queue.eta")) + " " + taskQueue.runningEta) : "")
                             + (taskQueue.runningCount > 1 ? (" · " + taskQueue.runningCount + "×") : ""))
                          : ((i18n.locale, i18n.tr("status.completed")) + " · " + sysfetch.fileName(page.lastExportedPath))
                    color: taskQueue.running ? theme.accentTextColor : "#2EB872"
                    font.pixelSize: 11; font.weight: Font.Medium; elide: Text.ElideRight
                }
            }

            PillButton {
                visible: page.currentArgs().length > 0
                iconName: page.commandCopied ? "check" : "copy"
                text: page.commandCopied
                      ? (i18n.locale, i18n.tr("common.copied"))
                      : (i18n.locale, i18n.tr("common.copyCommand"))
                verticalPadding: 6
                onClicked: {
                    sysfetch.copyToClipboard(ffmpeg.formatCommand(page.currentArgs()))
                    page.commandCopied = true
                    commandCopyTimer.restart()
                }
            }
            PillButton { visible: page.lastExportedPath.length > 0 && sysfetch.pathExists(page.lastExportedPath); iconName: "external-link-alt"; text: (i18n.locale, i18n.tr("common.openFile")); verticalPadding: 6; onClicked: sysfetch.openInDefaultApp(page.lastExportedPath) }
            PillButton { visible: page.lastExportedPath.length > 0 && sysfetch.pathExists(page.lastExportedPath); iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.revealFile")); verticalPadding: 6; onClicked: sysfetch.revealInFileManager(page.lastExportedPath) }
            PillButton {
                primary: true
                enabled: page.combinationError.length === 0 &&
                         (page.batchMode ? page.batchMeta.eligible > 0
                                                : page.currentArgs().length > 0)
                iconName: "plus"
                text: page.batchMode
                      ? ((i18n.locale, i18n.tr("batch.enqueueAll")) + " (" + page.batchMeta.eligible + ")")
                      : (i18n.locale, i18n.tr("queue.addAndRun"))
                horizontalPadding: 18
                onClicked: page.enqueueCurrentTask()
            }
        }
    }
}