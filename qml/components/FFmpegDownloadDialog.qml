import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// FFmpeg install dialog: package-manager and binary-download tracks.
// Consumes the shared `linuxFFmpegSetup` context object:
//   supported / installing / installStatus / installLog / installFinished /
//   startBinaryInstallFrom(source, useChinaMirror) / wingetAvailable() /
//   startWingetInstall() / startPackageInstall() / cancelInstall() / clearLog()
// Source ids: Windows "winget" | "github" | "jellyfin" | "ghproxy" | "ghfast" | "gyan";
//             Linux  "pkgman" | "github" | "jellyfin" | "ghproxy" | "ghfast".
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

    signal installed(string path)

    readonly property bool busy: linuxFFmpegSetup.installing
    readonly property int statusPercent: {
        const text = String(linuxFFmpegSetup.installStatus || "")
        const match = text.match(/(\d{1,3})\s*%/)
        if (!match) return -1
        return Math.max(0, Math.min(100, parseInt(match[1])))
    }

    // winget only exists on Windows and only when the backend can detect it.
    // The backend probe can take a moment, so it runs when the dialog opens
    // instead of blocking app/wizard startup on every Windows launch.
    property bool wingetProbed: false
    property bool wingetAvailableCache: false
    readonly property bool wingetReady: wingetProbed && wingetAvailableCache

    function probeWinget() {
        if (wingetProbed) return
        wingetProbed = true
        if (Qt.platform.os !== "windows") return
        if (typeof linuxFFmpegSetup.wingetAvailable !== "function") return
        try {
            wingetAvailableCache = linuxFFmpegSetup.wingetAvailable() === true
        } catch (error) {
            wingetAvailableCache = false
        }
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

    // Prefer the backend's per-platform list so a build without gyan support
    // never offers it; fall back to the known ids until the backend lands.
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

    // Package-manager track: winget on Windows, the distro package manager on Linux.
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
        probeWinget()
        if (Qt.platform.os === "windows") return wingetReady ? "winget" : "github"
        for (let i = 0; i < binarySources.length; i++) {
            if (binarySources[i].id === "github") return "github"
        }
        return binarySources.length > 0 ? binarySources[0].id : "github"
    }

    function openDialog(source) {
        resultState = ""
        resultMessage = ""
        installedPath = ""
        displayLog = linuxFFmpegSetup.installLog ? String(linuxFFmpegSetup.installLog).slice(-16000) : ""
        probeWinget()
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
            // Legacy backend fallback until startBinaryInstallFrom() lands: BtbN
            // official build, optionally through the China proxy.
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
        // The backend may report the extracted executable path directly.
        if (msg.indexOf("/") >= 0 || msg.indexOf("\\") >= 0 || msg.indexOf(":") > 0) return msg
        if (ffmpeg.bundledFfmpegPath && ffmpeg.bundledFfmpegPath.length > 0) return ffmpeg.bundledFfmpegPath
        return ffmpeg.ffmpegPath ? ffmpeg.ffmpegPath() : ""
    }

    width: 540
    implicitHeight: Math.min(660, contentCol.implicitHeight + dlg.topPadding + dlg.bottomPadding)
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
        spacing: 9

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
            visible: !dlg.busy
            text: (i18n.locale, i18n.tr("ffmpegSource.buildsHint"))
            color: theme.mutedTextColor
            font.pixelSize: 10
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            visible: !dlg.busy && !dlg.packageTrack
            text: (i18n.locale, i18n.tr("ffmpegDownload.targetHint"))
            color: theme.mutedTextColor
            font.pixelSize: 10
            elide: Text.ElideMiddle
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: theme.borderColor
        }

        // Package-manager track (winget on Windows, apt/pacman/dnf on Linux)
        Label {
            Layout.fillWidth: true
            text: Qt.platform.os === "windows"
                  ? (i18n.locale, i18n.tr("ffmpegSource.trackPackageWin"))
                  : (i18n.locale, i18n.tr("ffmpegSource.trackPackage"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }

        Repeater {
            model: dlg.packageSources
            delegate: Rectangle {
                id: packageRow
                required property var modelData
                readonly property bool selected: dlg.sourceId === modelData.id
                readonly property bool rowEnabled: modelData.selectable === true
                Layout.fillWidth: true
                implicitHeight: packageRowText.implicitHeight + 16
                radius: 8
                opacity: rowEnabled ? 1.0 : 0.6
                color: selected ? theme.accentSoftColor
                                : (packageHover.hovered && rowEnabled ? theme.surfaceHoverColor : theme.subtleColor)
                border.width: 1
                border.color: selected ? theme.accentTextColor : theme.borderColor

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 9
                    anchors.rightMargin: 9
                    spacing: 8

                    Rectangle {
                        implicitWidth: 14
                        implicitHeight: 14
                        radius: 7
                        color: "transparent"
                        border.width: 1.5
                        border.color: packageRow.selected ? theme.accentTextColor : theme.borderColor
                        Rectangle {
                            anchors.centerIn: parent
                            width: 6
                            height: 6
                            radius: 3
                            visible: packageRow.selected
                            color: theme.accentTextColor
                        }
                    }

                    ColumnLayout {
                        id: packageRowText
                        Layout.fillWidth: true
                        spacing: 1
                        Label {
                            Layout.fillWidth: true
                            text: packageRow.modelData.label
                            color: packageRow.selected ? theme.accentTextColor : theme.textColor
                            font.pixelSize: 12
                            font.weight: packageRow.selected ? Font.DemiBold : Font.Medium
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: packageRow.modelData.hint.length > 0
                            text: packageRow.modelData.hint
                            color: packageRow.rowEnabled ? theme.mutedTextColor : "#E59400"
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                    }
                }

                HoverHandler { id: packageHover; enabled: packageRow.rowEnabled }
                TapHandler {
                    enabled: packageRow.rowEnabled && !dlg.busy
                    onTapped: dlg.sourceId = packageRow.modelData.id
                }
            }
        }

        // Binary-download track (third-party builds + GitHub proxies)
        Label {
            Layout.fillWidth: true
            Layout.topMargin: 2
            text: (i18n.locale, i18n.tr("ffmpegSource.trackBinary"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }

        Repeater {
            model: dlg.binarySources
            delegate: Rectangle {
                id: binaryRow
                required property var modelData
                readonly property bool selected: dlg.sourceId === modelData.id
                Layout.fillWidth: true
                implicitHeight: binaryRowText.implicitHeight + 14
                radius: 8
                color: selected ? theme.accentSoftColor
                                : (binaryHover.hovered ? theme.surfaceHoverColor : theme.subtleColor)
                border.width: 1
                border.color: selected ? theme.accentTextColor : theme.borderColor

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 9
                    anchors.rightMargin: 9
                    spacing: 8

                    Rectangle {
                        implicitWidth: 14
                        implicitHeight: 14
                        radius: 7
                        color: "transparent"
                        border.width: 1.5
                        border.color: binaryRow.selected ? theme.accentTextColor : theme.borderColor
                        Rectangle {
                            anchors.centerIn: parent
                            width: 6
                            height: 6
                            radius: 3
                            visible: binaryRow.selected
                            color: theme.accentTextColor
                        }
                    }

                    ColumnLayout {
                        id: binaryRowText
                        Layout.fillWidth: true
                        spacing: 1
                        Label {
                            Layout.fillWidth: true
                            text: binaryRow.modelData.label
                            color: binaryRow.selected ? theme.accentTextColor : theme.textColor
                            font.pixelSize: 12
                            font.weight: binaryRow.selected ? Font.DemiBold : Font.Medium
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: binaryRow.modelData.hint.length > 0
                            text: binaryRow.modelData.hint
                            color: theme.mutedTextColor
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                    }
                }

                HoverHandler { id: binaryHover }
                TapHandler {
                    enabled: !dlg.busy
                    onTapped: dlg.sourceId = binaryRow.modelData.id
                }
            }
        }

        // Progress: determinate when the backend reports a percentage in installStatus.
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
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
                Layout.preferredHeight: 100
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
                iconName: dlg.packageTrack ? "magic" : "download"
                text: dlg.packageTrack
                      ? (i18n.locale, i18n.tr("ffmpegDownload.install"))
                      : (i18n.locale, i18n.tr("ffmpegDownload.start"))
                verticalPadding: 5
                horizontalPadding: 13
                enabled: dlg.isSourceSelectable(dlg.sourceId)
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
