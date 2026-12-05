import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components/HwAccelLabels.js" as HwAccelLabels
import "../components"
import "settings"

ScrollView {
    id: settingsPage
    contentWidth: availableWidth
    clip: true

    property string currentFFmpegPath: settings.get("ffmpeg-path", "")
    property bool ffmpegValid: currentFFmpegPath.length > 0 && sysfetch.verifyFFmpeg(currentFFmpegPath)
    property var scannedPaths: []

    readonly property var accentColors: [
        "#f5b1c3", "#66ccff", "#39c5bb", "#5c6bc0", "#26a69a",
        "#ff9800", "#ef5350", "#ab47bc"
    ]

    // The C++ hardware-API option labels are built on demand; rebuild the model
    // whenever the UI language changes instead of keeping the strings that were
    // captured when the page was first instantiated.
    readonly property var hwAccelOptions: {
        const localeTick = i18n.locale
        void localeTick
        const modes = ffmpeg.hwAccelModes()
        let out = []
        for (let i = 0; i < modes.length; i++) {
            const item = modes[i]
            const key = HwAccelLabels.key(item.id)
            out.push({ id: item.id, label: key.length > 0 ? (i18n.locale, i18n.tr(key)) : item.label })
        }
        return out
    }

    Component.onCompleted: {
        scannedPaths = sysfetch.getFFmpegPath()
        // Reflect the effective path (bundled copy wins by default) instead of
        // showing a stale system path that is not actually used.
        if (ffmpeg.bundledFfmpegAvailable &&
            settings.get("ffmpeg/use-bundled", "true") !== "false") {
            currentFFmpegPath = ffmpeg.ffmpegPath()
            ffmpegValid = sysfetch.verifyFFmpeg(currentFFmpegPath)
        }
    }

    // Manual path selection disables the bundled preference (unless the user
    // explicitly re-enables it), otherwise the bundled copy would silently win.
    function resetCheckerColors() {
        settings.checkerLightBase = "#FFFFFF"
        settings.checkerLightAlt = "#E8ECF4"
        settings.checkerDarkBase = "#2A2D36"
        settings.checkerDarkAlt = "#333743"
    }

    function applyFfmpegPath(path) {
        ffmpegCard.pathField.text = path
        currentFFmpegPath = path
        ffmpegValid = sysfetch.verifyFFmpeg(path)
        if (ffmpegValid) {
            settings.set("ffmpeg-path", path)
            if (path !== ffmpeg.bundledFfmpegPath) {
                settings.set("ffmpeg/use-bundled", "false")
            }
            ffmpeg.refreshVersion()
        }
    }

    ColorPickerPopup {
        id: themeColorPicker
        onColorAccepted: (c) => settings.set("theme/color", c.toString())
    }

    ColorPickerPopup {
        id: checkerColorPicker
        property string target: "light-base"
        onColorAccepted: (c) => {
            if (target === "light-alt")
                settings.checkerLightAlt = c
            else if (target === "dark-base")
                settings.checkerDarkBase = c
            else if (target === "dark-alt")
                settings.checkerDarkAlt = c
            else
                settings.checkerLightBase = c
        }
    }

    LinuxFFmpegWizardDialog {
        id: linuxFFmpegWizard
        onApplied: (newPath) => {
            settingsPage.scannedPaths = sysfetch.getFFmpegPath()
            if (newPath && newPath.length > 0) {
                ffmpegCard.pathField.text = newPath
                settingsPage.currentFFmpegPath = newPath
                settingsPage.ffmpegValid = sysfetch.verifyFFmpeg(newPath)
            }
            hwCard.vaapiDeviceField.text = settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
            const saved = settings.get("ffmpeg/hwaccel", "auto")
            const modes = hwCard.hwBox.model || []
            for (let i = 0; i < modes.length; i++) {
                if (modes[i].id === saved) { hwCard.hwBox.currentIndex = i; break }
            }
        }
    }

    FFmpegDownloadDialog {
        id: ffmpegDownloadDialog
        onInstalled: (path) => {
            if (path && path.length > 0) {
                settingsPage.applyFfmpegPath(path)
            }
            settingsPage.scannedPaths = sysfetch.getFFmpegPath()
            ffmpeg.refreshVersion()
        }
    }

    ColumnLayout {
        width: Math.min(parent.width - 56, 680)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 20

        Item { Layout.preferredHeight: 6 }

        Label {
            text: (i18n.locale, i18n.tr("settings.title"))
            color: theme.textColor
            font.pixelSize: 20
            font.weight: Font.Bold
        }

        // Appearance Section
        SettingsAppearanceCard {
            Layout.fillWidth: true
            accentColors: settingsPage.accentColors
            colorPicker: themeColorPicker
        }

        // Transparency Checkerboard Colours Card
        SettingsCheckerCard {
            Layout.fillWidth: true
            picker: checkerColorPicker
            onResetRequested: settingsPage.resetCheckerColors()
        }

        // FFmpeg Engine Card
        SettingsFfmpegCard {
            id: ffmpegCard
            Layout.fillWidth: true
            page: settingsPage
            ffmpegWizard: linuxFFmpegWizard
            downloadDialog: ffmpegDownloadDialog
        }

        // Document Conversion Engines Card (placed directly below FFmpeg)
        SettingsDocEngineCard {
            Layout.fillWidth: true
            onInstallRequested: docEngineWizard.openWizard()
        }

        // Hardware Acceleration Card (Only shows APIs & encoders actually verified on this GPU!)
        SettingsHwAccelCard {
            id: hwCard
            Layout.fillWidth: true
            hwAccelOptions: settingsPage.hwAccelOptions
        }

        // Task history, dropped-file behaviour, queue concurrency
        SettingsBehaviorCards {
            Layout.fillWidth: true
        }

        // Output naming rules (single file + multi-page / sequence numbering)
        SettingsNamingCards {
            Layout.fillWidth: true
        }

        // Compact About Strip
        SettingsAboutCard {
            Layout.fillWidth: true
        }

        Item { Layout.preferredHeight: 16 }
    }

    DocEngineWizardDialog {
        id: docEngineWizard
    }
}
