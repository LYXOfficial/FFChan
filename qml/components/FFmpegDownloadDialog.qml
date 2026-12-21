import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "ffmpegdl"

// Unified FFmpeg setup & download dialog (package manager by default, with
// portable binary downloads & mirror fallbacks). Keeps hardware-acceleration
// setup separate in Settings / the main onboarding wizard.
Popup {
    id: dlg

    // "success" | "failed" | "cancelled" | "" (idle / running)
    property string resultState: ""
    property string resultMessage: ""
    property string installedPath: ""
    // Throttled tail of the install log (full-log rebinds per chunk are wasteful).
    property string displayLog: ""
    // Chosen source id; remembered for the lifetime of the dialog instance.
    property string sourceId: ""
    property var envInfo: ({})
    property string copiedTag: ""

    signal installed(string path)

    readonly property bool busy: linuxFFmpegSetup.installing
    readonly property int statusPercent: {
        const text = String(linuxFFmpegSetup.installStatus || "")
        const match = text.match(/(\d{1,3})\s*%/)
        if (!match) return -1
        return Math.max(0, Math.min(100, parseInt(match[1])))
    }

    readonly property bool wingetProbed: Qt.platform.os !== "windows" || linuxFFmpegSetup.wingetProbed === true
    readonly property bool wingetReady: Qt.platform.os === "windows" && linuxFFmpegSetup.wingetAvailable === true
    property bool userPickedSource: false

    function probeWinget() {
        if (Qt.platform.os !== "windows") return
        if (typeof linuxFFmpegSetup.probeWingetAsync === "function")
            linuxFFmpegSetup.probeWingetAsync()
    }

    function refreshEnv() {
        if (Qt.platform.os === "windows" || !linuxFFmpegSetup.supported)
            return
        if (typeof linuxFFmpegSetup.inspectEnvironment === "function") {
            try {
                envInfo = linuxFFmpegSetup.inspectEnvironment("")
            } catch (error) {
                envInfo = ({})
            }
        }
    }

    function copyCommand(tag, cmd) {
        if (!cmd || cmd.length === 0) return
        if (typeof linuxFFmpegSetup.copyToClipboard === "function")
            linuxFFmpegSetup.copyToClipboard(cmd)
        copiedTag = tag
        copyResetTimer.restart()
    }

    function sourceLabel(id) {
        if (id === "github") return (i18n.locale, i18n.tr("ffmpegSource.github"))
        if (id === "jellyfin") return (i18n.locale, i18n.tr("ffmpegSource.jellyfin"))
        if (id === "ghproxy") return (i18n.locale, i18n.tr("ffmpegSource.ghproxy"))
        if (id === "ghfast") return (i18n.locale, i18n.tr("ffmpegSource.ghfast"))
        if (id === "gyan") return (i18n.locale, i18n.tr("ffmpegSource.gyan"))
        return id
    }

    function sourceHint(id) {
        if (id === "gyan") return (i18n.locale, i18n.tr("ffmpegSource.gyanHint"))
        if (id === "jellyfin") return (i18n.locale, i18n.tr("ffmpegSource.jellyfinHint"))
        return ""
    }

    function backendBinarySources() {
        if (typeof linuxFFmpegSetup.binarySources === "function") {
            try {
                const list = linuxFFmpegSetup.binarySources()
                if (list !== undefined && list !== null && list.length >= 0) return list
            } catch (error) {
            }
        }
        return Qt.platform.os === "windows"
                ? ["github", "jellyfin", "ghproxy", "ghfast", "gyan"]
                : ["github", "jellyfin", "ghproxy", "ghfast"]
    }

    readonly property var binarySources: {
        const ids = backendBinarySources()
        let result = []
        for (let i = 0; i < ids.length; i++) {
            result.push({
                id: String(ids[i]),
                label: sourceLabel(String(ids[i])),
                hint: sourceHint(String(ids[i])),
                track: "binary",
                selectable: true
            })
        }
        return result
    }

    readonly property var packageSources: [
        Qt.platform.os === "windows"
        ? {
            id: "winget",
            label: (i18n.locale, i18n.tr("ffmpegSource.winget")),
            hint: wingetReady ? (i18n.locale, i18n.tr("ffmpegSource.wingetHint"))
                              : (i18n.locale, i18n.tr("ffmpegSource.wingetUnavailable")),
            track: "package",
            selectable: wingetReady
        }
        : {
            id: "system",
            label: (i18n.locale, i18n.tr("ffmpegSource.pkgman")),
            hint: (i18n.locale, i18n.tr("ffmpegSource.pkgmanHint")),
            track: "package",
            selectable: true
        }
    ]

    readonly property var platformSources: packageSources.concat(binarySources)
    readonly property bool packageTrack: sourceId === "system" || sourceId === "winget"

    function sourceEntry(id) {
        for (let i = 0; i < platformSources.length; i++) {
            if (platformSources[i].id === id) return platformSources[i]
        }
        return null
    }

    function isSourceSelectable(id) {
        const entry = sourceEntry(id)
        return entry !== null && entry.selectable === true
    }

    function defaultSource() {
        if (Qt.platform.os === "windows") return wingetReady ? "winget" : "jellyfin"
        return linuxFFmpegSetup.supported ? "system" : "jellyfin"
    }

    Component.onCompleted: {
        probeWinget()
        if (sourceId.length === 0)
            sourceId = defaultSource()
    }

    function openDialog(source) {
        resultState = ""
        resultMessage = ""
        installedPath = ""
        copiedTag = ""
        displayLog = linuxFFmpegSetup.installLog ? String(linuxFFmpegSetup.installLog).slice(-16000) : ""
        probeWinget()
        refreshEnv()
        if (source !== undefined && source !== null && String(source).length > 0 &&
            isSourceSelectable(String(source))) {
            sourceId = String(source)
        } else if (sourceId.length === 0 || !isSourceSelectable(sourceId)) {
            sourceId = defaultSource()
        }
        open()
    }

    function startInstall() {
        if (busy) return
        if (!isSourceSelectable(sourceId)) {
            resultState = "failed"
            resultMessage = (i18n.locale, i18n.tr("ffmpegSource.unavailable"))
            return
        }
        resultState = ""
        resultMessage = ""
        installedPath = ""
        displayLog = ""
        if (typeof linuxFFmpegSetup.clearLog === "function") linuxFFmpegSetup.clearLog()

        let started = false
        if (sourceId === "system") {
            started = typeof linuxFFmpegSetup.startPackageInstall === "function"
                      ? linuxFFmpegSetup.startPackageInstall() === true
                      : false
        } else if (sourceId === "winget") {
            if (typeof linuxFFmpegSetup.startWingetInstall === "function") {
                started = linuxFFmpegSetup.startWingetInstall() === true
            } else if (typeof linuxFFmpegSetup.startBinaryInstallFrom === "function") {
                started = linuxFFmpegSetup.startBinaryInstallFrom("winget", false) === true
            }
        } else if (typeof linuxFFmpegSetup.startBinaryInstallFrom === "function") {
            started = linuxFFmpegSetup.startBinaryInstallFrom(
                        sourceId, sourceId === "ghproxy" || sourceId === "ghfast") === true
        } else if (typeof linuxFFmpegSetup.startBinaryInstall === "function") {
            started = linuxFFmpegSetup.startBinaryInstall(
                        sourceId === "ghproxy" || sourceId === "ghfast") === true
        }

        if (!started) {
            resultState = "failed"
            resultMessage = (i18n.locale, i18n.tr("ffmpegDownload.startFailed"))
        }
    }

    function resolveInstalledPath(message) {
        const msg = String(message || "")
        if (msg.indexOf("/") >= 0 || msg.indexOf("\\") >= 0 || msg.indexOf(":") > 0) return msg
        if (ffmpeg.bundledFfmpegPath && ffmpeg.bundledFfmpegPath.length > 0) return ffmpeg.bundledFfmpegPath
        return ffmpeg.ffmpegPath ? ffmpeg.ffmpegPath() : ""
    }

    width: Math.min(parent ? parent.width - 40 : 560, 560)
    height: Math.min(parent ? parent.height - 40 : 620, 620)
    padding: 20
    modal: true
    focus: true
    closePolicy: busy ? Popup.NoAutoClose : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)
    anchors.centerIn: Overlay.overlay

    onClosed: {
        if (busy) {
            open()
            return
        }
        logTimer.stop()
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.95; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110; easing.type: Easing.InQuad }
    }

    background: Rectangle {
        radius: 16
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.dark ? 0.58 : 0.30)
    }

    Timer {
        id: copyResetTimer
        interval: 1600
        onTriggered: dlg.copiedTag = ""
    }

    Connections {
        target: linuxFFmpegSetup
        function onWingetProbeChanged() {
            if (!dlg.userPickedSource && dlg.wingetReady) {
                dlg.sourceId = "winget"
            } else if (dlg.sourceId.length === 0 || !dlg.isSourceSelectable(dlg.sourceId)) {
                dlg.sourceId = dlg.defaultSource()
            }
        }
        function onInstallFinished(success, message) {
            const msg = String(message || "")
            if (success) {
                ffmpeg.refreshVersion()
                dlg.refreshEnv()
                dlg.resultState = "success"
                dlg.resultMessage = (i18n.locale, i18n.tr("ffmpegDownload.success"))
                dlg.installedPath = dlg.resolveInstalledPath(msg)
                dlg.installed(dlg.installedPath)
            } else {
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

    Timer {
        id: logTimer
        interval: 250
        repeat: true
        running: dlg.visible && (dlg.busy || dlg.resultState.length > 0)
        onTriggered: dlg.displayLog = String(linuxFFmpegSetup.installLog || "").slice(-16000)
    }

    FFmpegDownloadBody {
        id: body
        anchors.fill: parent
        page: dlg
    }
}
