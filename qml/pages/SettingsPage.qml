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
    property bool ffmpegValid: false
    property int verifySeq: 0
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
            const key = item.labelKey || HwAccelLabels.key(item.id)
            let label = item.label
            if (key) {
                const translated = i18n.tr(key)
                if (translated && translated !== key)
                    label = translated
            }
            out.push({ id: item.id, label: label })
        }
        return out
    }

    Component.onCompleted: {
        // Always show the binary that will actually be used: bundled copy by
        // default, an explicit user pick otherwise.
        if (settings.get("ffmpeg/user-choice", "false") !== "true" && ffmpeg.bundledFfmpegAvailable) {
            currentFFmpegPath = ffmpeg.ffmpegPath()
        }
        verifyCurrentPath(currentFFmpegPath, false)
        refreshScannedPaths()
    }

    function refreshScannedPaths() {
        if (typeof sysfetch.scanFFmpegAsync === "function")
            sysfetch.scanFFmpegAsync(true)
        else
            scannedPaths = sysfetch.getFFmpegPath()
    }

    function verifyCurrentPath(path, persistWhenValid) {
        verifySeq++
        const trimmed = String(path || "").trim()
        if (trimmed.length === 0) {
            ffmpegValid = false
            pendingPersistPath = ""
            return
        }
        pendingPersistPath = persistWhenValid ? trimmed : ""
        if (typeof sysfetch.verifyFFmpegAsync === "function")
            sysfetch.verifyFFmpegAsync(trimmed, verifySeq)
        else
            handleVerifyResult(trimmed, sysfetch.verifyFFmpeg(trimmed), verifySeq)
    }

    property string pendingPersistPath: ""

    function handleVerifyResult(path, ok, requestId) {
        if (requestId !== verifySeq) return
        ffmpegValid = ok
        if (ok && pendingPersistPath.length > 0 && pendingPersistPath === path) {
            // Picking a binary here is the single override for the bundled
            // build: no separate "prefer bundled" switch exists anymore.
            settings.set("ffmpeg-path", path)
            settings.set("ffmpeg/user-choice", "true")
            ffmpeg.refreshVersion()
        }
        pendingPersistPath = ""
    }

    Connections {
        target: sysfetch
        function onFfmpegScanFinished(paths) {
            settingsPage.scannedPaths = paths
        }
        function onFfmpegVerified(path, ok, requestId) {
            settingsPage.handleVerifyResult(path, ok, requestId)
        }
    }

    function resetCheckerColors() {
        settings.checkerLightBase = "#FFFFFF"
        settings.checkerLightAlt = "#E8ECF4"
        settings.checkerDarkBase = "#2A2D36"
        settings.checkerDarkAlt = "#333743"
    }

    function applyFfmpegPath(path) {
        const trimmed = String(path || "").trim()
        ffmpegCard.pathField.text = trimmed
        currentFFmpegPath = trimmed
        verifyCurrentPath(trimmed, true)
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

    FFmpegDownloadDialog {
        id: ffmpegDownloadDialog
        onInstalled: (path) => {
            if (path && path.length > 0) {
                settingsPage.applyFfmpegPath(path)
            }
            settingsPage.refreshScannedPaths()
            ffmpeg.refreshVersion()
        }
    }

    ColumnLayout {
        width: Math.min(parent.width - 56, 680)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 0

        Item { Layout.preferredHeight: 6 }

        Label {
            text: (i18n.locale, i18n.tr("settings.title"))
            color: theme.textColor
            font.pixelSize: 20
            font.weight: Font.Bold
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 4
            text: (i18n.locale, i18n.tr("settings.subtitle"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            elide: Text.ElideRight
        }

        Item { Layout.preferredHeight: 26 }

        SettingsSection {
            title: (i18n.locale, i18n.tr("settings.section.appearance"))

            SettingsAppearanceCard {
                accentColors: settingsPage.accentColors
                colorPicker: themeColorPicker
            }

            SettingsCheckerCard {
                picker: checkerColorPicker
                onResetRequested: settingsPage.resetCheckerColors()
            }
        }

        SettingsSection {
            Layout.topMargin: 28
            title: (i18n.locale, i18n.tr("settings.section.engines"))

            SettingsFfmpegCard {
                id: ffmpegCard
                page: settingsPage
                downloadDialog: ffmpegDownloadDialog
            }

            SettingsDocEngineCard {
                onInstallRequested: docEngineWizard.openWizard()
            }

            SettingsHwAccelCard {
                id: hwCard
                hwAccelOptions: settingsPage.hwAccelOptions
            }
        }

        SettingsSection {
            Layout.topMargin: 28
            title: (i18n.locale, i18n.tr("settings.section.tasks"))

            SettingsBehaviorCards {}

            SettingsNamingCards {}
        }

        SettingsSection {
            Layout.topMargin: 28
            title: (i18n.locale, i18n.tr("settings.section.system"))

            SettingsResidentCards {}
        }

        Item { Layout.preferredHeight: 26 }

        // Compact About Strip
        SettingsAboutCard {}

        Item { Layout.preferredHeight: 8 }
    }

    DocEngineWizardDialog {
        id: docEngineWizard
    }
}
