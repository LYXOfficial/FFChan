import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "../components"

Item {
    id: page

    property bool twoPane: false
    property string sourcePath: ""
    property string sourceName: ""
    property string outputPath: ""
    property var mediaInfo: ({})
    property bool hasVideo: false
    property bool hasAudio: false
    property real duration: 0
    property string mode: "convert"
    property string qualityId: "balanced"
    property string startText: "0"
    property string endText: ""
    property string frameText: "0"
    property bool importing: false
    property bool done: false
    property bool exportOk: false
    property string statusText: ""
    property bool statusError: false
    property var pendingUrl

    readonly property real pagePadding: width >= 900 ? 32 : (width >= 600 ? 24 : 16)
    readonly property bool hasSource: sourcePath.length > 0 && mediaInfo && mediaInfo.valid === true
    readonly property bool running: mediaService.running
    readonly property int previewHeight: 150
    readonly property var modeOptions: {
        i18n.locale
        var opts = []
        if (page.hasVideo)
            opts.push({ id: "convert", label: i18n.tr("mobile.video.modeConvert") })
        if (page.hasAudio)
            opts.push({ id: "audio", label: i18n.tr("mobile.video.modeAudio") })
        if (page.hasVideo)
            opts.push({ id: "frame", label: i18n.tr("mobile.video.modeFrame") })
        return opts
    }
    readonly property var qualityOptions: {
        i18n.locale
        return [
            { id: "small", label: i18n.tr("mobile.video.qualitySmall") },
            { id: "balanced", label: i18n.tr("mobile.video.qualityBalanced") },
            { id: "high", label: i18n.tr("mobile.video.qualityHigh") }
        ]
    }

    function formatTime(seconds) {
        const total = Math.max(0, Math.round(Number(seconds) || 0))
        const m = Math.floor(total / 60)
        const s = total % 60
        return m > 0 ? (m + ":" + (s < 10 ? "0" : "") + s) : (s + "s")
    }

    function formatSize(bytes) {
        const n = Number(bytes) || 0
        if (n >= 1024 * 1024 * 1024)
            return (n / (1024 * 1024 * 1024)).toFixed(2) + " GB"
        if (n >= 1024 * 1024)
            return (n / (1024 * 1024)).toFixed(1) + " MB"
        if (n >= 1024)
            return (n / 1024).toFixed(1) + " KB"
        return n + " B"
    }

    function codecText(value) {
        if (!value || value.length === 0)
            return i18n.tr("mobile.video.codecNone")
        return String(value).toUpperCase()
    }

    function crfForQuality() {
        if (qualityId === "small")
            return 28
        if (qualityId === "high")
            return 18
        return 23
    }

    function trimRange() {
        const total = duration
        let start = parseFloat(startText)
        if (!isFinite(start) || start < 0)
            start = 0
        let end = parseFloat(endText)
        if (!isFinite(end) || end <= 0)
            end = total
        if (total <= 0)
            return { start: start, end: 0 }
        if (start > total)
            return null
        if (end > total + 0.05)
            return null
        if (end <= start)
            return null
        return { start: start, end: end }
    }

    function openVideo(path) {
        statusText = ""
        statusError = false
        const info = mediaService.probeMedia(path)
        if (!info || info.valid !== true) {
            statusText = i18n.tr("mobile.video.probeFailed")
            statusError = true
            return
        }
        sourcePath = path
        sourceName = fileBridge.fileName(path)
        mediaInfo = info
        hasVideo = info.hasVideo === true
        hasAudio = info.hasAudio === true
        duration = Number(info.duration) || 0
        if (!hasVideo && !hasAudio) {
            sourcePath = ""
            statusText = i18n.tr("mobile.video.noTrack")
            statusError = true
            return
        }
        outputPath = ""
        done = false
        exportOk = false
        qualityId = "balanced"
        startText = "0"
        endText = duration > 0 ? duration.toFixed(1) : ""
        frameText = duration > 0 ? (duration / 2).toFixed(1) : "0"
        if (hasVideo)
            mode = "convert"
        else
            mode = "audio"
        if (!hasAudio && hasVideo)
            mode = "convert"
        // TextField.text bindings are broken by user edits; push new defaults
        // explicitly when a different file is loaded.
        startField.text = startText
        endField.text = endText
        frameField.text = frameText
    }

    function importSelected() {
        const path = fileBridge.importFile(pendingUrl, "video")
        if (path.length > 0) {
            openVideo(path)
        } else {
            statusText = fileBridge.lastError.length > 0 ? fileBridge.lastError : i18n.tr("mobile.video.importFailed")
            statusError = true
        }
        importing = false
    }

    function pickAccepted(url) {
        if (mediaService.running)
            return
        pendingUrl = url
        importing = true
        statusText = ""
        statusError = false
        Qt.callLater(page.importSelected)
    }

    function startAction() {
        if (!hasSource || running || importing)
            return
        Qt.inputMethod.hide()
        done = false
        exportOk = false
        statusError = false
        statusText = ""

        if (mode === "frame") {
            if (!hasVideo) {
                statusText = i18n.tr("mobile.video.noVideo")
                statusError = true
                return
            }
            const t = parseFloat(frameText)
            if (!isFinite(t) || t < 0 || (duration > 0 && t > duration)) {
                statusText = i18n.tr("mobile.video.invalidFrameTime")
                statusError = true
                return
            }
            const out = fileBridge.outputPath(sourcePath, "jpg")
            if (out.length === 0) {
                statusText = fileBridge.lastError.length > 0 ? fileBridge.lastError : i18n.tr("mobile.video.exportFailed")
                statusError = true
                return
            }
            const args = mediaService.buildExtractFrameArgs(sourcePath, out, t, 0, 0, "lanczos", 90)
            if (!args || args.length === 0) {
                statusText = i18n.tr("mobile.video.exportFailed")
                statusError = true
                return
            }
            outputPath = out
            if (!mediaService.startTask(args, 0)) {
                outputPath = ""
                statusText = i18n.tr("mobile.video.exportFailed")
                statusError = true
                return
            }
            statusText = i18n.tr("mobile.video.running")
            return
        }

        if (mode === "audio" && !hasAudio) {
            statusText = i18n.tr("mobile.video.noAudio")
            statusError = true
            return
        }

        const range = trimRange()
        if (range === null) {
            statusText = i18n.tr("mobile.video.invalidTrim")
            statusError = true
            return
        }
        const ext = mode === "audio" ? "m4a" : "mp4"
        const out = fileBridge.outputPath(sourcePath, ext)
        if (out.length === 0) {
            statusText = fileBridge.lastError.length > 0 ? fileBridge.lastError : i18n.tr("mobile.video.exportFailed")
            statusError = true
            return
        }
        const opts = {
            inputPath: sourcePath,
            outputPath: out,
            container: mode === "audio" ? "m4a" : "mp4",
            videoCodec: mode === "audio" ? "none" : "libx264",
            audioCodec: hasAudio ? "aac" : "none",
            hasVideo: hasVideo,
            startTime: range.start,
            endTime: range.end,
            durationSec: duration,
            rateMode: "crf",
            crf: crfForQuality(),
            preset: "veryfast",
            audioRateMode: "cbr",
            audioBitrateKbps: 160,
            faststart: true,
            stripMetadata: false
        }
        const args = mediaService.buildTranscodeArgs(opts)
        if (!args || args.length === 0) {
            statusText = i18n.tr("mobile.video.exportFailed")
            statusError = true
            return
        }
        outputPath = out
        const taskDuration = Math.max(0, range.end - range.start)
        if (!mediaService.startTask(args, taskDuration)) {
            outputPath = ""
            statusText = i18n.tr("mobile.video.exportFailed")
            statusError = true
            return
        }
        statusText = i18n.tr("mobile.video.running")
    }

    function cancelAction() {
        if (mediaService.running)
            mediaService.cancelTask()
    }

    function shareOutput() {
        if (!done || !exportOk || outputPath.length === 0)
            return
        if (!fileBridge.shareFile(outputPath))
            statusText = fileBridge.lastError.length > 0 ? fileBridge.lastError : i18n.tr("mobile.video.shareFailed")
    }

    FileDialog {
        id: videoDialog
        title: (i18n.locale, i18n.tr("mobile.video.pick"))
        fileMode: FileDialog.OpenFile
        nameFilters: ["Videos (*.mp4 *.mov *.mkv *.webm *.avi *.m4v *.3gp *.ts)"]
        onAccepted: page.pickAccepted(selectedFile)
    }

    Connections {
        target: mediaService
        function onTaskFinished(success, status) {
            if (status === "cancelled") {
                page.done = false
                page.exportOk = false
                page.statusText = (i18n.locale, i18n.tr("mobile.video.cancelled"))
                page.statusError = false
                return
            }
            page.done = true
            page.exportOk = success === true
            page.statusError = success !== true
            if (success === true) {
                page.statusText = page.mode === "frame"
                    ? (i18n.locale, i18n.tr("mobile.video.frameDone"))
                    : (i18n.locale, i18n.tr("mobile.video.done"))
            } else {
                const logs = mediaService.logs || ""
                const lines = logs.split("\n").map(line => line.trim()).filter(line => line.length > 0)
                let last = ""
                for (let i = lines.length - 1; i >= 0; --i) {
                    if (/error|failed|invalid|unrecognized|not found|unable|denied/i.test(lines[i])) {
                        last = lines[i]
                        break
                    }
                }
                if (last.length === 0 && lines.length > 0)
                    last = lines[lines.length - 1]
                if (last.length > 240)
                    last = last.slice(0, 240) + "…"
                page.statusText = (i18n.locale, i18n.tr("mobile.video.failed")) + (last.length > 0 ? ": " + last : "")
            }
        }
    }

    Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: content.implicitHeight + page.pagePadding * 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        ColumnLayout {
            id: content
            x: (scroll.width - width) / 2
            y: page.pagePadding
            width: Math.min(scroll.width - page.pagePadding * 2, 1180)
            spacing: 18

            MobilePageHeader {
                Layout.fillWidth: true
                eyebrow: i18n.tr("app.title")
                title: (i18n.locale, i18n.tr("app.tab.convert"))
                subtitle: (i18n.locale, i18n.tr("mobile.video.subtitle"))
            }

            GridLayout {
                id: videoGrid
                Layout.fillWidth: true
                columns: page.twoPane ? 2 : 1
                columnSpacing: 14
                rowSpacing: 14

                MobileCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("mobile.video.info"))
                            color: theme.textColor
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }

                        Rectangle {
                            visible: page.hasSource
                            Layout.preferredHeight: 28
                            Layout.preferredWidth: sourceNameLabel.implicitWidth + 20
                            radius: 14
                            color: theme.accentSoftColor

                            Text {
                                id: sourceNameLabel
                                anchors.centerIn: parent
                                text: page.hasSource ? page.sourceName : ""
                                color: theme.accentTextColor
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                elide: Text.ElideMiddle
                                width: Math.min(implicitWidth, 180)
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: page.hasSource
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Text {
                                text: (i18n.locale, i18n.tr("mobile.video.duration"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            Text {
                                Layout.fillWidth: true
                                text: page.formatTime(page.duration)
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                horizontalAlignment: Text.AlignRight
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Text {
                                text: (i18n.locale, i18n.tr("mobile.video.resolution"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            Text {
                                Layout.fillWidth: true
                                text: page.hasVideo
                                    ? ((page.mediaInfo.displayWidth || page.mediaInfo.width) + " × " + (page.mediaInfo.displayHeight || page.mediaInfo.height))
                                    : (i18n.locale, i18n.tr("mobile.video.codecNone"))
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                horizontalAlignment: Text.AlignRight
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Text {
                                text: (i18n.locale, i18n.tr("mobile.video.videoCodec"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            Text {
                                Layout.fillWidth: true
                                text: page.codecText(page.mediaInfo.videoCodec)
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                horizontalAlignment: Text.AlignRight
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Text {
                                text: (i18n.locale, i18n.tr("mobile.video.audioCodec"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            Text {
                                Layout.fillWidth: true
                                text: page.codecText(page.mediaInfo.audioCodec)
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                horizontalAlignment: Text.AlignRight
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Text {
                                text: (i18n.locale, i18n.tr("mobile.video.size"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                            }
                            Text {
                                Layout.fillWidth: true
                                text: page.formatSize(page.mediaInfo.size)
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                horizontalAlignment: Text.AlignRight
                            }
                        }
                    }

                    Column {
                        Layout.fillWidth: true
                        visible: !page.hasSource
                        spacing: 10

                        MobileIcon {
                            anchors.horizontalCenter: parent.horizontalCenter
                            name: "video"
                            size: 44
                            color: theme.mutedTextColor
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: (i18n.locale, i18n.tr("mobile.video.empty"))
                            color: theme.textColor
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                        }
                        Text {
                            width: Math.min(300, page.width - 80)
                            anchors.horizontalCenter: parent.horizontalCenter
                            horizontalAlignment: Text.AlignHCenter
                            text: (i18n.locale, i18n.tr("mobile.video.emptyHint"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                    }

                    MobileButton {
                        Layout.fillWidth: true
                        primary: !page.hasSource
                        iconName: "video"
                        text: (i18n.locale, page.hasSource ? i18n.tr("mobile.video.change") : i18n.tr("mobile.video.pick"))
                        enabled: !page.importing && !page.running
                        onClicked: videoDialog.open()
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: page.importing
                        text: (i18n.locale, i18n.tr("mobile.video.importing"))
                        color: theme.accentTextColor
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }
                }

                MobileCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 14
                    visible: page.hasSource

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.video.action"))
                        color: theme.textColor
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.video.mode"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    MobileSegmented {
                        Layout.fillWidth: true
                        options: page.modeOptions
                        currentId: page.mode
                        enabled: !page.running
                        onSelected: (id) => page.mode = id
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        visible: page.mode === "convert"

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("mobile.video.quality"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                        MobileSegmented {
                            Layout.fillWidth: true
                            options: page.qualityOptions
                            currentId: page.qualityId
                            enabled: !page.running
                            onSelected: (id) => page.qualityId = id
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        visible: page.mode !== "frame"

                        MobileTextField {
                            id: startField
                            Layout.fillWidth: true
                            label: (i18n.locale, i18n.tr("mobile.video.start"))
                            text: page.startText
                            inputMethodHints: Qt.ImhFormattedNumbersOnly
                            enabled: !page.running
                            onTextChanged: page.startText = text
                        }
                        MobileTextField {
                            id: endField
                            Layout.fillWidth: true
                            label: (i18n.locale, i18n.tr("mobile.video.end"))
                            text: page.endText
                            placeholderText: page.duration > 0 ? page.duration.toFixed(1) : ""
                            inputMethodHints: Qt.ImhFormattedNumbersOnly
                            enabled: !page.running
                            onTextChanged: page.endText = text
                        }
                    }

                    MobileTextField {
                        id: frameField
                        Layout.fillWidth: true
                        visible: page.mode === "frame"
                        label: (i18n.locale, i18n.tr("mobile.video.frameTime"))
                        text: page.frameText
                        inputMethodHints: Qt.ImhFormattedNumbersOnly
                        enabled: !page.running
                        onTextChanged: page.frameText = text
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: page.mode !== "frame"
                        text: (i18n.locale, i18n.tr("mobile.video.trimHint"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        MobileButton {
                            Layout.fillWidth: true
                            primary: true
                            iconName: "check"
                            text: (i18n.locale, page.running ? i18n.tr("mobile.video.running") : i18n.tr("mobile.video.startAction"))
                            enabled: page.hasSource && !page.running && !page.importing
                            onClicked: page.startAction()
                        }

                        MobileButton {
                            visible: page.running
                            iconName: "close"
                            text: (i18n.locale, i18n.tr("mobile.video.cancel"))
                            onClicked: page.cancelAction()
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: page.running
                        spacing: 6

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 8
                            radius: 4
                            color: theme.subtleColor
                            clip: true

                            Rectangle {
                                height: parent.height
                                radius: 4
                                width: parent.width * Math.max(0, Math.min(1, mediaService.progress))
                                color: theme.color
                                Behavior on width {
                                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: Math.round(Math.max(0, Math.min(1, mediaService.progress)) * 100) + "%"
                            color: theme.mutedTextColor
                            font.pixelSize: 11
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        visible: page.done || page.statusText.length > 0
                        implicitHeight: resultColumn.implicitHeight + 24
                        radius: 14
                        color: page.statusError ? theme.subtleColor : theme.accentSoftColor
                        border.width: 1
                        border.color: page.statusError ? theme.borderColor : theme.accentBorderColor

                        ColumnLayout {
                            id: resultColumn
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: page.statusText
                                color: page.statusError ? theme.mutedTextColor : theme.accentTextColor
                                font.pixelSize: 13
                                wrapMode: Text.WordWrap
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                visible: page.done && page.exportOk

                                Text {
                                    Layout.fillWidth: true
                                    text: fileBridge.fileName(page.outputPath)
                                    color: theme.textColor
                                    font.pixelSize: 12
                                    elide: Text.ElideMiddle
                                }

                                MobileButton {
                                    iconName: "share"
                                    text: (i18n.locale, i18n.tr("mobile.video.share"))
                                    onClicked: page.shareOutput()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
