import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Portable FFmpeg download dialog (Windows-first, also works on Linux binary install).
// Consumes the shared `linuxFFmpegSetup` context object:
//   supported / installing / installStatus / installLog / installFinished /
//   startBinaryInstall(useChinaMirror) / cancelInstall() / clearLog()
Popup {
    id: dlg

    // "success" | "failed" | "cancelled" | "" (idle / running)
    property string resultState: ""
    property string resultMessage: ""
    property string installedPath: ""
    // Throttled tail of the install log (full-log rebinds per chunk are wasteful).
    property string displayLog: ""
    property bool useChinaMirror: false

    signal installed(string path)

    readonly property bool busy: linuxFFmpegSetup.installing
    readonly property int statusPercent: {
        const text = String(linuxFFmpegSetup.installStatus || "")
        const match = text.match(/(\d{1,3})\s*%/)
        if (!match) return -1
        return Math.max(0, Math.min(100, parseInt(match[1])))
    }

    function openDialog() {
        resultState = ""
        resultMessage = ""
        installedPath = ""
        displayLog = linuxFFmpegSetup.installLog ? String(linuxFFmpegSetup.installLog).slice(-16000) : ""
        open()
    }

    function startInstall() {
        if (busy) return
        resultState = ""
        resultMessage = ""
        installedPath = ""
        displayLog = ""
        if (linuxFFmpegSetup.clearLog) linuxFFmpegSetup.clearLog()
        if (!linuxFFmpegSetup.startBinaryInstall(mirrorSwitch.checked)) {
            resultState = "failed"
            resultMessage = (i18n.locale, i18n.tr("ffmpegDownload.startFailed"))
        }
    }

    function resolveInstalledPath(message) {
        const msg = String(message || "")
        // The backend may report the extracted executable path directly.
        if (msg.indexOf("/") >= 0 || msg.indexOf("\\") >= 0 || msg.indexOf(":") > 0) return msg
        if (ffmpeg.bundledFfmpegPath && ffmpeg.bundledFfmpegPath.length > 0) return ffmpeg.bundledFfmpegPath
        return ffmpeg.ffmpegPath ? ffmpeg.ffmpegPath() : ""
    }

    width: 540
    implicitHeight: Math.min(620, contentCol.implicitHeight + dlg.topPadding + dlg.bottomPadding)
    padding: 16
    modal: true
    dim: true
    focus: true
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    anchors.centerIn: Overlay.overlay

    onClosed: {
        if (busy) {
            // Never close in the middle of an install; the cancel button is the way out.
            open()
            return
        }
        logTimer.stop()
    }

    background: Rectangle {
        radius: 16
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.accentBorderColor

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 3
            radius: 16
            color: theme.color
            opacity: 0.9
        }
    }

    Connections {
        target: linuxFFmpegSetup
        function onInstallFinished(success, message) {
            const msg = String(message || "")
            if (success) {
                ffmpeg.refreshVersion()
                dlg.resultState = "success"
                dlg.resultMessage = (i18n.locale, i18n.tr("ffmpegDownload.success"))
                dlg.installedPath = dlg.resolveInstalledPath(msg)
                dlg.installed(dlg.installedPath)
            } else {
                // "Cancelled"/"已取消安装" -> cancelled state, everything else failed.
                const cancelled = /cancel/i.test(msg) || msg.indexOf("取消") >= 0
                dlg.resultState = cancelled ? "cancelled" : "failed"
                dlg.resultMessage = cancelled
                                     ? (i18n.locale, i18n.tr("ffmpegDownload.cancelled"))
                                     : ((i18n.locale, i18n.tr("ffmpegDownload.failed"))
                                        + (msg.length > 0 ? ": " + msg : ""))
            }
            dlg.displayLog = String(linuxFFmpegSetup.installLog || "").slice(-16000)
        }
    }

    // Poll instead of binding the whole log to text: the backend appends per chunk.
    Timer {
        id: logTimer
        interval: 250
        repeat: true
        running: dlg.visible && (dlg.busy || dlg.resultState.length > 0)
        onTriggered: dlg.displayLog = String(linuxFFmpegSetup.installLog || "").slice(-16000)
    }

    ColumnLayout {
        id: contentCol
        width: dlg.availableWidth
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FaIcon { name: "download"; size: 15; color: theme.accentTextColor }
            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("ffmpegDownload.title"))
                color: theme.textColor
                font.pixelSize: 15
                font.weight: Font.Bold
                elide: Text.ElideRight
            }
            Label {
                readonly property string st: String(linuxFFmpegSetup.installStatus || "")
                visible: dlg.busy || dlg.resultState.length > 0
                text: (i18n.locale, i18n.tr("status." + (dlg.resultState.length > 0
                                                          ? (dlg.resultState === "success" ? "completed"
                                                             : dlg.resultState === "cancelled" ? "cancelled"
                                                             : "failed")
                                                          : "running")))
                color: dlg.resultState === "success" ? "#2EB872"
                       : dlg.resultState === "failed" ? "#E54D42"
                       : dlg.resultState === "cancelled" ? "#E59400"
                       : theme.accentTextColor
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("ffmpegDownload.description"))
            color: theme.mutedTextColor
            font.pixelSize: 11
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("ffmpegDownload.targetHint"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            elide: Text.ElideMiddle
        }

        // China mirror toggle (default off; remembers the last choice for this session)
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: !dlg.busy && dlg.resultState !== "success"

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Label {
                    text: (i18n.locale, i18n.tr("ffmpegDownload.mirror"))
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: (i18n.locale, i18n.tr("ffmpegDownload.mirrorHint"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
            }
            AppSwitch {
                id: mirrorSwitch
                checked: dlg.useChinaMirror
                onToggled: dlg.useChinaMirror = checked
            }
        }

        // Progress: determinate when the backend reports a percentage in installStatus.
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            visible: dlg.busy || dlg.resultState.length > 0

            ProgressBar {
                Layout.fillWidth: true
                indeterminate: dlg.busy && dlg.statusPercent < 0
                from: 0
                to: 100
                value: dlg.statusPercent >= 0 ? dlg.statusPercent : 0
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                visible: dlg.busy
                text: dlg.statusPercent >= 0
                      ? ((i18n.locale, i18n.tr("ffmpegDownload.downloading")) + " " + dlg.statusPercent + "%")
                      : (i18n.locale, i18n.tr("ffmpegDownload.downloading"))
                color: theme.mutedTextColor
                font.pixelSize: 10
            }
        }

        // Result banner
        Rectangle {
            Layout.fillWidth: true
            visible: dlg.resultState.length > 0
            implicitHeight: resultCol.implicitHeight + 14
            radius: 9
            color: dlg.resultState === "success" ? Qt.rgba(0.18, 0.72, 0.45, 0.14)
                   : dlg.resultState === "cancelled" ? Qt.rgba(0.95, 0.65, 0.15, 0.14)
                   : Qt.rgba(0.90, 0.30, 0.25, 0.14)
            border.width: 1
            border.color: dlg.resultState === "success" ? Qt.rgba(0.18, 0.72, 0.45, 0.45)
                          : dlg.resultState === "cancelled" ? Qt.rgba(0.95, 0.65, 0.15, 0.45)
                          : Qt.rgba(0.90, 0.30, 0.25, 0.45)

            ColumnLayout {
                id: resultCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 3

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: dlg.resultMessage
                    color: dlg.resultState === "success" ? "#2EB872"
                           : dlg.resultState === "cancelled" ? "#E59400" : "#E54D42"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    visible: dlg.installedPath.length > 0
                    text: (i18n.locale, i18n.tr("ffmpegDownload.installedPath"))
                          + ": " + dlg.installedPath
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                    elide: Text.ElideMiddle
                }
            }
        }

        // Live log
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            visible: dlg.displayLog.length > 0 || dlg.busy

            Label {
                text: (i18n.locale, i18n.tr("ffmpegDownload.log"))
                color: theme.mutedTextColor
                font.pixelSize: 10
                font.weight: Font.DemiBold
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 132
                clip: true

                TextArea {
                    id: logArea
                    readOnly: true
                    text: dlg.displayLog
                    color: theme.textColor
                    font.family: "monospace"
                    font.pixelSize: 10
                    wrapMode: TextEdit.Wrap
                    background: Rectangle {
                        radius: 7
                        color: theme.inputColor
                        border.width: 1
                        border.color: theme.borderColor
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item { Layout.fillWidth: true }

            PillButton {
                visible: dlg.busy
                iconName: "times"
                text: (i18n.locale, i18n.tr("ffmpegDownload.cancel"))
                verticalPadding: 5
                horizontalPadding: 11
                onClicked: linuxFFmpegSetup.cancelInstall()
            }

            PillButton {
                visible: !dlg.busy && (dlg.resultState === "failed" || dlg.resultState === "cancelled")
                primary: true
                iconName: "redo"
                text: (i18n.locale, i18n.tr("ffmpegDownload.retry"))
                verticalPadding: 5
                horizontalPadding: 13
                onClicked: dlg.startInstall()
            }

            PillButton {
                visible: !dlg.busy && dlg.resultState.length === 0
                primary: true
                iconName: "download"
                text: (i18n.locale, i18n.tr("ffmpegDownload.start"))
                verticalPadding: 5
                horizontalPadding: 13
                onClicked: dlg.startInstall()
            }

            PillButton {
                visible: !dlg.busy
                iconName: "times"
                text: (i18n.locale, i18n.tr("ffmpegDownload.close"))
                verticalPadding: 5
                horizontalPadding: 11
                onClicked: dlg.close()
            }
        }
    }
}
