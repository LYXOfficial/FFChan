import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "HwAccelLabels.js" as HwAccelLabels

Popup {
    id: wizardDialog

    property int step: 0
    readonly property int lastStep: 2
    property var envInfo: ({})
    property string selectedPath: ""
    property string selectedVaapiDevice: "/dev/dri/renderD128"
    property string selectedHwApi: "auto"
    property string copiedTag: ""
    property bool useChinaMirror: i18n.locale === "zh_CN"

    signal applied(string ffmpegPath)

    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 48 : 620, 620)
    height: Math.min(parent ? parent.height - 48 : 560, 560)
    padding: 22
    closePolicy: linuxFFmpegSetup.installing
                 ? Popup.NoAutoClose
                 : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)

    function openWizard(initialPath) {
        if (!linuxFFmpegSetup.supported) return
        step = 0
        copiedTag = ""
        selectedPath = (initialPath && initialPath.length > 0)
                       ? initialPath
                       : settings.get("ffmpeg-path", "")
        selectedVaapiDevice = settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
        selectedHwApi = settings.get("ffmpeg/hwaccel", "auto")
        linuxFFmpegSetup.clearLog()
        refreshEnv()
        open()
    }

    function refreshEnv() {
        envInfo = linuxFFmpegSetup.inspectEnvironment(selectedPath)
        if ((!selectedPath || selectedPath.length === 0) && envInfo.ffmpegPath && envInfo.ffmpegPath.length > 0) {
            selectedPath = envInfo.ffmpegPath
        }
        const drms = envInfo.drmDevices || []
        if (drms.length > 0) {
            let found = false
            for (let i = 0; i < drms.length; i++) {
                if (drms[i].path === selectedVaapiDevice) { found = true; break }
            }
            if (!found && (!selectedVaapiDevice || selectedVaapiDevice.length === 0)) {
                selectedVaapiDevice = drms[0].path
            }
        }
    }

    function copyCommand(tag, cmd) {
        if (!cmd || cmd.length === 0) return
        linuxFFmpegSetup.copyToClipboard(cmd)
        copiedTag = tag
        copyResetTimer.restart()
    }

    function applyAndClose() {
        if (selectedPath && selectedPath.length > 0) {
            settings.set("ffmpeg-path", selectedPath)
        }
        if (selectedVaapiDevice && selectedVaapiDevice.length > 0) {
            settings.set("ffmpeg/vaapi-device", selectedVaapiDevice)
        }
        settings.set("ffmpeg/hwaccel", selectedHwApi)
        ffmpeg.refreshVersion()
        applied(selectedPath)
        close()
    }

    Timer {
        id: copyResetTimer
        interval: 1600
        onTriggered: wizardDialog.copiedTag = ""
    }

    Connections {
        target: linuxFFmpegSetup
        function onInstallFinished(success, message) {
            if (success) {
                wizardDialog.selectedPath = ""
                wizardDialog.refreshEnv()
                if (wizardDialog.selectedPath.length > 0) {
                    settings.set("ffmpeg-path", wizardDialog.selectedPath)
                    ffmpeg.refreshVersion()
                }
            }
        }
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

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        // Header
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Rectangle {
                implicitWidth: 34; implicitHeight: 34; radius: 10
                color: theme.accentSoftColor
                border.width: 1; border.color: theme.accentBorderColor
                FaIcon { anchors.centerIn: parent; name: "terminal"; size: 15; color: theme.accentTextColor }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("linuxWizard.title"))
                    color: theme.textColor
                    font.pixelSize: 16
                    font.weight: Font.Bold
                }
                Label {
                    text: (wizardDialog.envInfo.distroName || "Linux")
                          + (wizardDialog.envInfo.packageManager ? (" · " + wizardDialog.envInfo.packageManager) : "")
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
            }

            RowLayout {
                spacing: 6
                Repeater {
                    model: wizardDialog.lastStep + 1
                    delegate: Rectangle {
                        width: wizardDialog.step === index ? 20 : 8
                        height: 8; radius: 4
                        color: wizardDialog.step === index ? theme.accentTextColor : theme.borderColor
                        Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutExpo } }
                    }
                }
            }
        }

        // Scrollable step body
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: parent.width
                spacing: 12

                // ================= STEP 0: Environment Diagnostics =================
                ColumnLayout {
                    visible: wizardDialog.step === 0
                    Layout.fillWidth: true
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: (i18n.locale, i18n.tr("linuxWizard.step.inspect"))
                            color: theme.textColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        PillButton {
                            iconName: "sync"
                            text: (i18n.locale, i18n.tr("linuxWizard.recheck"))
                            verticalPadding: 4
                            horizontalPadding: 10
                            onClicked: {
                                wizardDialog.refreshEnv()
                                ffmpeg.refreshVersion()
                            }
                        }
                    }

                    Card {
                        Layout.fillWidth: true
                        subtle: true
                        contentPadding: 14
                        contentSpacing: 10

                        // Check 1: ffmpeg
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            FaIcon {
                                name: wizardDialog.envInfo.ffmpegValid ? "check-circle" : "times-circle"
                                size: 16
                                color: wizardDialog.envInfo.ffmpegValid ? "#2EB872" : "#E54D42"
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: "FFmpeg"
                                    color: theme.textColor
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    Layout.fillWidth: true
                                    elide: Text.ElideMiddle
                                    text: wizardDialog.envInfo.ffmpegValid
                                          ? (wizardDialog.envInfo.ffmpegVersion || wizardDialog.envInfo.ffmpegPath)
                                          : (i18n.locale, i18n.tr("linuxWizard.status.ffmpegMissing"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

                        // Check 2: ffprobe
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            FaIcon {
                                name: wizardDialog.envInfo.ffprobeValid ? "check-circle" : "exclamation-triangle"
                                size: 16
                                color: wizardDialog.envInfo.ffprobeValid ? "#2EB872" : "#E59400"
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: "FFprobe"
                                    color: theme.textColor
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    Layout.fillWidth: true
                                    elide: Text.ElideMiddle
                                    text: wizardDialog.envInfo.ffprobeValid
                                          ? (wizardDialog.envInfo.ffprobePath || "")
                                          : (i18n.locale, i18n.tr("linuxWizard.status.ffprobeMissing"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

                        // Check 3: DRM render nodes
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            readonly property var drms: wizardDialog.envInfo.drmDevices || []
                            FaIcon {
                                name: parent.drms.length > 0 && !wizardDialog.envInfo.hasInaccessibleDrm
                                      ? "check-circle"
                                      : (parent.drms.length > 0 ? "exclamation-triangle" : "info-circle")
                                size: 16
                                color: parent.drms.length > 0 && !wizardDialog.envInfo.hasInaccessibleDrm
                                       ? "#2EB872"
                                       : (parent.drms.length > 0 ? "#E59400" : theme.mutedTextColor)
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: (i18n.locale, i18n.tr("linuxWizard.drmNodes"))
                                    color: theme.textColor
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    text: {
                                        const arr = wizardDialog.envInfo.drmDevices || []
                                        if (arr.length === 0) return (i18n.locale, i18n.tr("linuxWizard.status.drmNone"))
                                        let names = []
                                        for (let i = 0; i < arr.length; i++) names.push(arr[i].path)
                                        const suffix = wizardDialog.envInfo.hasInaccessibleDrm
                                                       ? (" · " + (i18n.locale, i18n.tr("linuxWizard.status.drmNoPerm")))
                                                       : ""
                                        return names.join(", ") + suffix
                                    }
                                    color: theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

                        // Check 4: Hardware encoders
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            FaIcon {
                                name: ffmpeg.hwEncoders.length > 0 ? "check-circle" : "info-circle"
                                size: 16
                                color: ffmpeg.hwEncoders.length > 0 ? "#2EB872" : theme.mutedTextColor
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: (i18n.locale, i18n.tr("settings.hwAccelTitle"))
                                    color: theme.textColor
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    text: ffmpeg.hwEncoders.length > 0
                                          ? ((ffmpeg.gpuVendors.length > 0 ? ffmpeg.gpuVendors.join(" / ") + " · " : "")
                                             + ffmpeg.hwEncoders.join(", "))
                                          : (i18n.locale, i18n.tr("settings.hwNone"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }

                // ================= STEP 1: Install & Path Setup =================
                ColumnLayout {
                    visible: wizardDialog.step === 1
                    Layout.fillWidth: true
                    spacing: 12

                    Label {
                        text: (i18n.locale, i18n.tr("linuxWizard.step.install"))
                        color: theme.textColor
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }

                    // Package manager installation card
                    Card {
                        Layout.fillWidth: true
                        subtle: true
                        contentPadding: 14
                        contentSpacing: 10
                        visible: (wizardDialog.envInfo.installCommand || "").length > 0

                        Label {
                            text: (i18n.locale, i18n.tr("linuxWizard.pkgInstallTitle"))
                            color: theme.textColor
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: cmdLabel.implicitHeight + 14
                            radius: 8
                            color: theme.canvasColor
                            border.width: 1
                            border.color: theme.borderColor

                            Label {
                                id: cmdLabel
                                anchors.fill: parent
                                anchors.margins: 7
                                text: wizardDialog.envInfo.installCommand || ""
                                color: theme.textColor
                                font.family: "monospace"
                                font.pixelSize: 12
                                wrapMode: Text.WrapAnywhere
                            }
                        }

                        Label {
                            visible: (wizardDialog.envInfo.extraNote || "") === "rpmfusion"
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: (i18n.locale, i18n.tr("linuxWizard.rpmfusionHint"))
                            color: "#E59400"
                            font.pixelSize: 11
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                text: (i18n.locale, i18n.tr("ffmpeg.wizardDiskEst"))
                                      + " · " + String(wizardDialog.envInfo.arch || "x64").toUpperCase()
                                color: theme.mutedTextColor
                                font.pixelSize: 11
                            }
                            Item { Layout.fillWidth: true }
                            Label {
                                text: (i18n.locale, i18n.tr("docs.wizardChinaMirror"))
                                color: theme.mutedTextColor
                                font.pixelSize: 11
                                opacity: wizardDialog.envInfo.canDirectInstall !== true ? 1.0 : 0.4
                            }
                            AppSwitch {
                                enabled: wizardDialog.envInfo.canDirectInstall !== true
                                opacity: enabled ? 1.0 : 0.4
                                checked: wizardDialog.useChinaMirror
                                onToggled: wizardDialog.useChinaMirror = checked
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 8

                            PillButton {
                                primary: true
                                visible: wizardDialog.envInfo.canDirectInstall === true
                                enabled: !linuxFFmpegSetup.installing
                                iconName: "download"
                                text: linuxFFmpegSetup.installing
                                      ? (i18n.locale, i18n.tr("linuxWizard.installing"))
                                      : (i18n.locale, i18n.tr("linuxWizard.installNow"))
                                verticalPadding: 5
                                horizontalPadding: 12
                                onClicked: linuxFFmpegSetup.startPackageInstall()
                            }

                            PillButton {
                                primary: wizardDialog.envInfo.canDirectInstall !== true
                                visible: wizardDialog.envInfo.canBinaryInstall === true
                                enabled: !linuxFFmpegSetup.installing
                                iconName: "archive"
                                text: (i18n.locale, i18n.tr("ffmpeg.wizardBinaryInstall"))
                                verticalPadding: 5
                                horizontalPadding: 12
                                onClicked: linuxFFmpegSetup.startBinaryInstall(wizardDialog.useChinaMirror)
                            }

                            PillButton {
                                visible: (wizardDialog.envInfo.terminalName || "").length > 0
                                enabled: !linuxFFmpegSetup.installing
                                iconName: "terminal"
                                text: (i18n.locale, i18n.tr("linuxWizard.runInTerminal"))
                                verticalPadding: 5
                                horizontalPadding: 12
                                onClicked: linuxFFmpegSetup.openInstallInTerminal()
                            }

                            PillButton {
                                iconName: wizardDialog.copiedTag === "install" ? "check" : "copy"
                                text: wizardDialog.copiedTag === "install"
                                      ? (i18n.locale, i18n.tr("linuxWizard.copied"))
                                      : (i18n.locale, i18n.tr("linuxWizard.copyCmd"))
                                verticalPadding: 5
                                horizontalPadding: 12
                                onClicked: wizardDialog.copyCommand("install", wizardDialog.envInfo.installCommand)
                            }

                            PillButton {
                                visible: linuxFFmpegSetup.installing
                                iconName: "stop"
                                text: (i18n.locale, i18n.tr("common.cancel"))
                                verticalPadding: 5
                                horizontalPadding: 12
                                onClicked: linuxFFmpegSetup.cancelInstall()
                            }
                        }

                        // Live install output log
                        Rectangle {
                            visible: linuxFFmpegSetup.installing || linuxFFmpegSetup.installLog.length > 0
                            Layout.fillWidth: true
                            Layout.preferredHeight: 110
                            radius: 8
                            color: theme.canvasColor
                            border.width: 1
                            border.color: linuxFFmpegSetup.installStatus === "error"
                                          ? "#E54D42"
                                          : (linuxFFmpegSetup.installStatus === "done" ? "#2EB872" : theme.borderColor)

                            ScrollView {
                                anchors.fill: parent
                                anchors.margins: 6
                                clip: true
                                TextArea {
                                    id: installLogArea
                                    objectName: "linuxInstallLogView"
                                    readOnly: true
                                    text: linuxFFmpegSetup.installLog
                                    color: theme.mutedTextColor
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                    wrapMode: TextEdit.WrapAnywhere
                                    background: null
                                    padding: 2

                                    TextContextMenuArea {
                                        editor: installLogArea
                                        contextMenu: installLogMenu
                                    }

                                    AppContextMenu {
                                        id: installLogMenu
                                        editor: installLogArea
                                    }
                                }
                            }
                        }
                    }

                    // Manual path & candidate scan
                    Card {
                        Layout.fillWidth: true
                        subtle: true
                        contentPadding: 14
                        contentSpacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: (i18n.locale, i18n.tr("wizard.ffmpegPath"))
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Item { Layout.fillWidth: true }
                            Label {
                                text: wizardDialog.envInfo.ffmpegValid
                                      ? (i18n.locale, i18n.tr("home.ffmpegReady"))
                                      : (i18n.locale, i18n.tr("wizard.ffmpegPath.invalidFFmpeg"))
                                color: wizardDialog.envInfo.ffmpegValid ? "#2EB872" : "#E54D42"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            AppTextField {
                                Layout.fillWidth: true
                                text: wizardDialog.selectedPath
                                placeholderText: "/usr/bin/ffmpeg"
                                onTextEdited: {
                                    wizardDialog.selectedPath = text
                                    wizardDialog.refreshEnv()
                                }
                            }
                            PillButton {
                                iconName: "folder-open"
                                text: (i18n.locale, i18n.tr("common.browse"))
                                onClicked: {
                                    const p = sysfetch.openFile("ffmpeg*", (i18n.locale, i18n.tr("wizard.ffmpegPath.browse")))
                                    if (p && p.length > 0) {
                                        wizardDialog.selectedPath = p
                                        wizardDialog.refreshEnv()
                                    }
                                }
                            }
                            PillButton {
                                iconName: "sync"
                                text: (i18n.locale, i18n.tr("wizard.rescan"))
                                onClicked: wizardDialog.refreshEnv()
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: (wizardDialog.envInfo.scannedPaths || []).length > 0
                            Repeater {
                                model: wizardDialog.envInfo.scannedPaths || []
                                delegate: PillButton {
                                    text: modelData
                                    active: wizardDialog.selectedPath === modelData
                                    verticalPadding: 4
                                    horizontalPadding: 10
                                    onClicked: {
                                        wizardDialog.selectedPath = modelData
                                        wizardDialog.refreshEnv()
                                    }
                                }
                            }
                        }
                    }
                }

                // ================= STEP 2: Linux Hardware Acceleration =================
                ColumnLayout {
                    visible: wizardDialog.step === 2
                    Layout.fillWidth: true
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: (i18n.locale, i18n.tr("linuxWizard.step.hwaccel"))
                            color: theme.textColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        PillButton {
                            iconName: "sync"
                            text: (i18n.locale, i18n.tr("linuxWizard.reprobeHw"))
                            verticalPadding: 4
                            horizontalPadding: 10
                            onClicked: {
                                if (wizardDialog.selectedPath.length > 0) {
                                    settings.set("ffmpeg-path", wizardDialog.selectedPath)
                                }
                                if (wizardDialog.selectedVaapiDevice.length > 0) {
                                    settings.set("ffmpeg/vaapi-device", wizardDialog.selectedVaapiDevice)
                                }
                                ffmpeg.refreshVersion()
                                wizardDialog.refreshEnv()
                            }
                        }
                    }

                    // VA-API / DRM render node selection
                    Card {
                        Layout.fillWidth: true
                        subtle: true
                        contentPadding: 14
                        contentSpacing: 10

                        Label {
                            text: (i18n.locale, i18n.tr("settings.vaapiDevice"))
                            color: theme.textColor
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        AppTextField {
                            Layout.fillWidth: true
                            text: wizardDialog.selectedVaapiDevice
                            placeholderText: "/dev/dri/renderD128"
                            onTextEdited: wizardDialog.selectedVaapiDevice = text
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: (wizardDialog.envInfo.drmDevices || []).length > 0
                            Repeater {
                                model: wizardDialog.envInfo.drmDevices || []
                                delegate: PillButton {
                                    text: modelData.path + (modelData.accessible ? "" : " (!)")
                                    active: wizardDialog.selectedVaapiDevice === modelData.path
                                    verticalPadding: 4
                                    horizontalPadding: 10
                                    onClicked: wizardDialog.selectedVaapiDevice = modelData.path
                                }
                            }
                        }

                        // Permission fix warning if needed
                        Rectangle {
                            visible: wizardDialog.envInfo.hasInaccessibleDrm === true
                            Layout.fillWidth: true
                            implicitHeight: permCol.implicitHeight + 16
                            radius: 8
                            color: Qt.rgba(0.90, 0.58, 0.0, 0.12)
                            border.width: 1
                            border.color: Qt.rgba(0.90, 0.58, 0.0, 0.40)

                            ColumnLayout {
                                id: permCol
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 6
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    text: (i18n.locale, i18n.tr("linuxWizard.drmPermHint"))
                                    color: theme.textColor
                                    font.pixelSize: 11
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        Layout.fillWidth: true
                                        text: wizardDialog.envInfo.drmFixCommand || ""
                                        color: theme.mutedTextColor
                                        font.family: "monospace"
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                    PillButton {
                                        iconName: wizardDialog.copiedTag === "drm" ? "check" : "copy"
                                        text: wizardDialog.copiedTag === "drm"
                                              ? (i18n.locale, i18n.tr("linuxWizard.copied"))
                                              : (i18n.locale, i18n.tr("linuxWizard.copyCmd"))
                                        verticalPadding: 3
                                        horizontalPadding: 8
                                        onClicked: wizardDialog.copyCommand("drm", wizardDialog.envInfo.drmFixCommand)
                                    }
                                }
                            }
                        }
                    }

                    // Hardware acceleration API & drivers
                    Card {
                        Layout.fillWidth: true
                        subtle: true
                        contentPadding: 14
                        contentSpacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: (i18n.locale, i18n.tr("settings.hwAccelTitle"))
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Item { Layout.fillWidth: true }
                            Label {
                                text: ffmpeg.hwEncoders.length > 0
                                      ? ((i18n.locale, i18n.tr("settings.hwDetected")) + ": " + ffmpeg.hwEncoders.length)
                                      : (i18n.locale, i18n.tr("settings.hwNone"))
                                color: ffmpeg.hwEncoders.length > 0 ? "#2EB872" : theme.mutedTextColor
                                font.pixelSize: 11
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: ffmpeg.hwEncoders.length > 0
                            Repeater {
                                model: ffmpeg.hwEncoders
                                delegate: Rectangle {
                                    height: 24
                                    width: encLbl.implicitWidth + 16
                                    radius: 12
                                    color: theme.accentSoftColor
                                    border.width: 1
                                    border.color: theme.accentBorderColor
                                    Label {
                                        id: encLbl
                                        anchors.centerIn: parent
                                        text: modelData
                                        color: theme.accentTextColor
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            visible: ffmpeg.hwEncoders.length > 0
                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("settings.hwApiSelect"))
                                color: theme.textColor
                                font.pixelSize: 12
                            }
                            AppComboBox {
                                Layout.preferredWidth: 260
                                model: {
                                    void i18n.locale
                                    const modes = ffmpeg.hwAccelModes()
                                    for (let i = 0; i < modes.length; i++) {
                                        const key = HwAccelLabels.key(modes[i].id)
                                        if (key.length > 0)
                                            modes[i].label = i18n.tr(key)
                                    }
                                    return modes
                                }
                                textRole: "label"
                                currentIndex: {
                                    const modes = model || []
                                    for (let i = 0; i < modes.length; i++) {
                                        if (modes[i].id === wizardDialog.selectedHwApi) return i
                                    }
                                    return 0
                                }
                                onActivated: (idx) => {
                                    const modes = model || []
                                    if (idx >= 0 && idx < modes.length) {
                                        wizardDialog.selectedHwApi = modes[idx].id
                                    }
                                }
                            }
                        }

                        // Optional VA-API driver reference command
                        ColumnLayout {
                            visible: (wizardDialog.envInfo.hwDriverCommand || "").length > 0
                            Layout.fillWidth: true
                            spacing: 6
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        text: (i18n.locale, i18n.tr("linuxWizard.hwDriverTitle"))
                                        color: theme.mutedTextColor
                                        font.pixelSize: 11
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: wizardDialog.envInfo.hwDriverCommand || ""
                                        color: theme.textColor
                                        font.family: "monospace"
                                        font.pixelSize: 11
                                        wrapMode: Text.WrapAnywhere
                                    }
                                }
                                PillButton {
                                    iconName: wizardDialog.copiedTag === "hwdrv" ? "check" : "copy"
                                    text: wizardDialog.copiedTag === "hwdrv"
                                          ? (i18n.locale, i18n.tr("linuxWizard.copied"))
                                          : (i18n.locale, i18n.tr("linuxWizard.copyCmd"))
                                    verticalPadding: 4
                                    horizontalPadding: 10
                                    onClicked: wizardDialog.copyCommand("hwdrv", wizardDialog.envInfo.hwDriverCommand)
                                }
                            }
                        }
                    }
                }
            }
        }

        // Footer buttons
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            PillButton {
                visible: wizardDialog.step > 0
                enabled: !linuxFFmpegSetup.installing
                iconName: "arrow-left"
                text: (i18n.locale, i18n.tr("wizard.back"))
                onClicked: wizardDialog.step--
            }

            PillButton {
                visible: wizardDialog.step === 0
                enabled: !linuxFFmpegSetup.installing
                text: (i18n.locale, i18n.tr("common.cancel"))
                onClicked: wizardDialog.close()
            }

            Item { Layout.fillWidth: true }

            PillButton {
                primary: true
                visible: wizardDialog.step < wizardDialog.lastStep
                enabled: !linuxFFmpegSetup.installing
                iconName: "arrow-right"
                text: (i18n.locale, i18n.tr("wizard.next"))
                onClicked: {
                    if (wizardDialog.step === 1 && wizardDialog.selectedPath.length > 0 && wizardDialog.envInfo.ffmpegValid) {
                        settings.set("ffmpeg-path", wizardDialog.selectedPath)
                        ffmpeg.refreshVersion()
                    }
                    wizardDialog.step++
                }
            }

            PillButton {
                primary: true
                visible: wizardDialog.step === wizardDialog.lastStep
                enabled: !linuxFFmpegSetup.installing
                iconName: "check"
                text: (i18n.locale, i18n.tr("linuxWizard.apply"))
                onClicked: wizardDialog.applyAndClose()
            }
        }
    }
}
