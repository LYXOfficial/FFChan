import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "linuxffmpeg"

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
                LinuxFfmpegStepEnv {
                    visible: wizardDialog.step === 0
                    Layout.fillWidth: true
                    page: wizardDialog
                }

                // ================= STEP 1: Install & Path Setup =================
                LinuxFfmpegStepInstall {
                    visible: wizardDialog.step === 1
                    Layout.fillWidth: true
                    page: wizardDialog
                }

                // ================= STEP 2: Linux Hardware Acceleration =================
                LinuxFfmpegStepHw {
                    visible: wizardDialog.step === 2
                    Layout.fillWidth: true
                    page: wizardDialog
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
