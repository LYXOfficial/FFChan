import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components/HwAccelLabels.js" as HwAccelLabels
import "../components"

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
            out.push({ id: item.id, label: key.length > 0 ? i18n.tr(key) : item.label })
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
        ffmpegField.text = path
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
                ffmpegField.text = newPath
                settingsPage.currentFFmpegPath = newPath
                settingsPage.ffmpegValid = sysfetch.verifyFFmpeg(newPath)
            }
            vaapiField.text = settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
            const saved = settings.get("ffmpeg/hwaccel", "auto")
            const modes = settingsHwBox.model || []
            for (let i = 0; i < modes.length; i++) {
                if (modes[i].id === saved) { settingsHwBox.currentIndex = i; break }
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
        Card {
            Layout.fillWidth: true
            contentPadding: 0
            contentSpacing: 0

            // Theme Mode Cards
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 18
                spacing: 12

                Label {
                    text: (i18n.locale, i18n.tr("wizard.theme.mode"))
                    color: theme.textColor
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Repeater {
                        model: [
                            { id: "auto", icon: "adjust" },
                            { id: "light", icon: "sun" },
                            { id: "dark", icon: "moon" }
                        ]

                        delegate: Rectangle {
                            id: modeTile
                            Layout.fillWidth: true
                            Layout.preferredHeight: 64
                            radius: 12
                            readonly property bool selected: theme.mode === modelData.id

                            color: selected
                                   ? theme.accentSoftColor
                                   : tileHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                            border.width: selected ? 2 : 1
                            border.color: selected ? theme.accentTextColor : theme.borderColor

                            Behavior on color { ColorAnimation { duration: 120 } }

                            HoverHandler {
                                id: tileHover
                                cursorShape: Qt.PointingHandCursor
                            }

                            TapHandler {
                                onTapped: settings.set("theme/mode", modelData.id)
                            }

                            ColumnLayout {
                                anchors.centerIn: parent
                                spacing: 6

                                FaIcon {
                                    Layout.alignment: Qt.AlignHCenter
                                    name: modelData.icon
                                    size: 16
                                    color: modeTile.selected ? theme.accentTextColor : theme.mutedTextColor
                                }

                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: (i18n.locale, i18n.tr("wizard.theme.mode." + modelData.id))
                                    color: modeTile.selected ? theme.textColor : theme.mutedTextColor
                                    font.pixelSize: 12
                                    font.weight: modeTile.selected ? Font.DemiBold : Font.Medium
                                }
                            }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            // Accent Color Swatches
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 18
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        text: (i18n.locale, i18n.tr("wizard.theme.color"))
                        color: theme.textColor
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }
                    Label {
                        text: theme.color.toString().toUpperCase()
                        color: theme.mutedTextColor
                        font.family: "monospace"
                        font.pixelSize: 11
                    }
                }

                RowLayout {
                    spacing: 8

                    Repeater {
                        model: {
                            const sys = sysfetch.getSystemThemeColor().toString().toLowerCase()
                            return [sys].concat(settingsPage.accentColors.filter(c => c !== sys))
                        }
                        delegate: Rectangle {
                            readonly property bool selected: theme.color.toString().toLowerCase() === modelData
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26
                            radius: 13
                            color: modelData
                            border.width: selected ? 2 : 1
                            border.color: selected ? theme.textColor : theme.borderColor

                            FaIcon {
                                visible: parent.selected
                                anchors.centerIn: parent
                                name: "check"
                                size: 11
                                color: theme.onAccentColor
                            }
                                FaIcon { visible: index === 0 && !parent.selected; anchors.centerIn: parent; name: "desktop"; size: 11; color: theme.onAccentColor }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: settings.set("theme/color", modelData)
                            }
                        }
                    }

                    PillButton {
                        iconName: "palette"
                        text: (i18n.locale, i18n.tr("common.customColor"))
                        verticalPadding: 4
                        horizontalPadding: 10
                        onClicked: themeColorPicker.openWithColor(theme.color)
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            // Language Row
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 18
                spacing: 12

                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("wizard.language"))
                    color: theme.textColor
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }

                AppComboBox {
                    Layout.preferredWidth: 190
                    model: {
                        let arr = []
                        for (let i = 0; i < i18n.availableLocales.length; i++) {
                            const loc = i18n.availableLocales[i]
                            arr.push((i18n.locale, i18n.tr("language." + loc)) + " (" + loc + ")")
                        }
                        return arr
                    }
                    currentIndex: Math.max(0, i18n.availableLocales.indexOf(i18n.locale))
                    onActivated: (index) => settings.set("language", i18n.availableLocales[index])
                }
            }
        }

        // Transparency Checkerboard Colours Card
        Card {
            Layout.fillWidth: true
            contentPadding: 18
            contentSpacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Label {
                    text: (i18n.locale, i18n.tr("settings.checkerboard"))
                    color: theme.textColor
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("settings.help.checkerboard")) }
                Item { Layout.fillWidth: true }
                PillButton {
                    iconName: "undo"
                    text: (i18n.locale, i18n.tr("settings.checkerReset"))
                    verticalPadding: 4
                    horizontalPadding: 10
                    onClicked: settingsPage.resetCheckerColors()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Label {
                    Layout.preferredWidth: 96
                    text: (i18n.locale, i18n.tr("settings.checkerLight"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                }
                Rectangle {
                    Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 9
                    color: settings.checkerLightBase
                    border.width: 1; border.color: theme.borderColor
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            checkerColorPicker.target = "light-base"
                            checkerColorPicker.openWithColor(settings.checkerLightBase)
                        }
                    }
                }
                Rectangle {
                    Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 9
                    color: settings.checkerLightAlt
                    border.width: 1; border.color: theme.borderColor
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            checkerColorPicker.target = "light-alt"
                            checkerColorPicker.openWithColor(settings.checkerLightAlt)
                        }
                    }
                }
                Item { Layout.fillWidth: true }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Label {
                    Layout.preferredWidth: 96
                    text: (i18n.locale, i18n.tr("settings.checkerDark"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                }
                Rectangle {
                    Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 9
                    color: settings.checkerDarkBase
                    border.width: 1; border.color: theme.borderColor
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            checkerColorPicker.target = "dark-base"
                            checkerColorPicker.openWithColor(settings.checkerDarkBase)
                        }
                    }
                }
                Rectangle {
                    Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 9
                    color: settings.checkerDarkAlt
                    border.width: 1; border.color: theme.borderColor
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            checkerColorPicker.target = "dark-alt"
                            checkerColorPicker.openWithColor(settings.checkerDarkAlt)
                        }
                    }
                }
                Item { Layout.fillWidth: true }
            }
        }

        // FFmpeg Engine Card
        Card {
            Layout.fillWidth: true
            contentPadding: 18
            contentSpacing: 12

            RowLayout {
                Layout.fillWidth: true

                Label {
                    text: (i18n.locale, i18n.tr("wizard.ffmpegPath"))
                    color: theme.textColor
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }

                Item { Layout.fillWidth: true }

                Label {
                    text: settingsPage.ffmpegValid
                          ? (i18n.locale, i18n.tr("home.ffmpegReady"))
                          : (i18n.locale, i18n.tr("wizard.ffmpegPath.invalidFFmpeg"))
                    color: settingsPage.ffmpegValid ? "#2EB872" : "#E54D42"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }

                PillButton {
                    visible: Qt.platform.os === "linux" && linuxFFmpegSetup.supported
                    iconName: "magic"
                    text: (i18n.locale, i18n.tr("linuxWizard.openButton"))
                    verticalPadding: 4
                    horizontalPadding: 10
                    onClicked: linuxFFmpegWizard.openWizard(settingsPage.currentFFmpegPath)
                }
            }

            // Install source + download entry (Windows). Linux keeps the package
            // manager wizard button above; the dialog also offers both tracks.
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: Qt.platform.os === "windows"

                Label {
                    text: (i18n.locale, i18n.tr("ffmpegSource.label"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                }

                AppComboBox {
                    id: settingsInstallSourceBox
                    Layout.fillWidth: true
                    Layout.minimumWidth: 140
                    model: ffmpegDownloadDialog.platformSources
                    textRole: "label"
                    currentIndex: {
                        const sources = ffmpegDownloadDialog.platformSources
                        for (let i = 0; i < sources.length; i++) {
                            if (sources[i].id === ffmpegDownloadDialog.sourceId) return i
                        }
                        return 0
                    }
                    onActivated: (idx) => {
                        if (idx >= 0 && idx < model.length) {
                            ffmpegDownloadDialog.sourceId = model[idx].id
                        }
                    }
                }

                PillButton {
                    iconName: "download"
                    text: (i18n.locale, i18n.tr("ffmpegDownload.openButton"))
                    verticalPadding: 4
                    horizontalPadding: 10
                    onClicked: {
                        const entry = settingsInstallSourceBox.model[settingsInstallSourceBox.currentIndex]
                        ffmpegDownloadDialog.openDialog(entry ? entry.id : "")
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: ffmpeg.bundledFfmpegAvailable

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: (i18n.locale, i18n.tr("settings.useBundledFfmpeg"))
                        color: theme.textColor
                        font.pixelSize: 13
                    }
                    Label {
                        Layout.fillWidth: true
                        text: ffmpeg.bundledFfmpegPath
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                    }
                }

                AppSwitch {
                    checked: settings.get("ffmpeg/use-bundled", "true") !== "false"
                    onToggled: {
                        settings.set("ffmpeg/use-bundled", checked ? "true" : "false")
                        ffmpeg.refreshVersion()
                        settingsPage.currentFFmpegPath = ffmpeg.ffmpegPath()
                        settingsPage.ffmpegValid = sysfetch.verifyFFmpeg(settingsPage.currentFFmpegPath)
                        ffmpegField.text = settingsPage.currentFFmpegPath
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                AppTextField {
                    id: ffmpegField
                    Layout.fillWidth: true
                    text: settingsPage.currentFFmpegPath
                    onEditingFinished: settingsPage.applyFfmpegPath(text)
                }

                PillButton {
                    iconName: "folder-open"
                    text: (i18n.locale, i18n.tr("common.browse"))
                    onClicked: {
                        const chosen = sysfetch.openFile("*", (i18n.locale, i18n.tr("wizard.ffmpegPath.browse")))
                        if (chosen && chosen.length > 0) {
                            settingsPage.applyFfmpegPath(chosen)
                        }
                    }
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8
                visible: settingsPage.scannedPaths.length > 0

                Repeater {
                    model: settingsPage.scannedPaths
                    delegate: PillButton {
                        text: modelData
                        active: settingsPage.currentFFmpegPath === modelData
                        verticalPadding: 5
                        horizontalPadding: 10
                        onClicked: settingsPage.applyFfmpegPath(modelData)
                    }
                }
            }
        }

        // Document Conversion Engines Card (placed directly below FFmpeg)
        Card {
            id: docEnginesCard
            Layout.fillWidth: true
            contentPadding: 18
            contentSpacing: 12

            readonly property var priorityOptions: {
                const isWin = Qt.platform.os === "windows"
                let list = [
                    { id: "auto", label: (i18n.locale, i18n.tr("docs.prioAuto")) }
                ]
                if (isWin) {
                    list.push({ id: "office", label: (i18n.locale, i18n.tr("docs.prioOffice")) })
                } else {
                    list.push({ id: "linux-wps", label: (i18n.locale, i18n.tr("docs.prioLinuxWps")) })
                    list.push({ id: "wine-office", label: (i18n.locale, i18n.tr("docs.prioWineOffice")) })
                }
                list.push({ id: "libreoffice", label: (i18n.locale, i18n.tr("docs.prioLibre")) })
                list.push({ id: "pandoc", label: (i18n.locale, i18n.tr("docs.prioPandoc")) })
                list.push({ id: "native", label: (i18n.locale, i18n.tr("docs.prioNative")) })
                return list
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: (i18n.locale, i18n.tr("docs.engines"))
                    color: theme.textColor
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }
                HelpTip {
                    Layout.alignment: Qt.AlignVCenter
                    text: (i18n.locale, i18n.tr("settings.help.enginePriority"))
                }
                Item { Layout.fillWidth: true }
                PillButton {
                    iconName: "sync-alt"
                    text: (i18n.locale, i18n.tr("docs.wizardRescan"))
                    verticalPadding: 5
                    horizontalPadding: 10
                    onClicked: docService.detectEngines()
                }
                PillButton {
                    iconName: "magic"
                    text: (i18n.locale, i18n.tr("docs.installEngines"))
                    verticalPadding: 5
                    horizontalPadding: 11
                    onClicked: docEngineWizard.openWizard()
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: 12

                Label { text: "● " + (i18n.locale, i18n.tr("docs.engineBuiltin")); color: "#2EB872"; font.pixelSize: 12 }
                Label {
                    visible: docService.hasOfficeCom
                    text: "● " + docService.officeComName
                    color: "#2EB872"
                    font.pixelSize: 12
                }
                Label {
                    visible: docService.hasWineOffice
                    text: "● " + docService.wineOfficeName
                    color: "#2EB872"
                    font.pixelSize: 12
                }
                Label {
                    visible: docService.hasLinuxWps || docService.hasLinuxWpsBinary
                    text: docService.hasLinuxWps ? "● Linux WPS" : "○ Linux WPS (pywpsrpc)"
                    color: docService.hasLinuxWps ? "#2EB872" : theme.mutedTextColor
                    font.pixelSize: 12
                }
                Label {
                    text: (docService.hasPdfRender ? "● " : "○ ")
                          + (i18n.locale, i18n.tr("docs.enginePdfRender"))
                    color: docService.hasPdfRender ? "#2EB872" : theme.mutedTextColor
                    font.pixelSize: 12
                }
                Label {
                    text: docService.hasPandoc ? "● Pandoc" : "○ Pandoc"
                    color: docService.hasPandoc ? "#2EB872" : theme.mutedTextColor
                    font.pixelSize: 12
                }
                Label {
                    text: "LibreOffice" + (docService.hasLibreOffice
                                           ? ""
                                           : " " + (i18n.locale, i18n.tr("docs.engineOptional")))
                    color: docService.hasLibreOffice ? "#2EB872" : theme.mutedTextColor
                    font.pixelSize: 12
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label {
                    text: (i18n.locale, i18n.tr("docs.enginePriority"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                }
                Item { Layout.fillWidth: true }
                AppComboBox {
                    Layout.preferredWidth: 230
                    model: docEnginesCard.priorityOptions
                    textRole: "label"
                    currentIndex: {
                        const p = docService.enginePriority
                        for (let i = 0; i < docEnginesCard.priorityOptions.length; i++) {
                            if (docEnginesCard.priorityOptions[i].id === p) return i
                        }
                        return 0
                    }
                    onActivated: (idx) => {
                        if (idx >= 0 && idx < docEnginesCard.priorityOptions.length) {
                            docService.enginePriority = docEnginesCard.priorityOptions[idx].id
                        }
                    }
                }
            }
        }

        // Hardware Acceleration Card (Only shows APIs & encoders actually verified on this GPU!)
        Card {
            Layout.fillWidth: true
            contentPadding: 18
            contentSpacing: 12

            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: (i18n.locale, i18n.tr("settings.hwAccelTitle"))
                    color: theme.textColor
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }
                Label {
                    visible: ffmpeg.gpuVendors.length > 0
                    text: "· " + ffmpeg.gpuVendors.join(" / ")
                    color: theme.accentTextColor
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                Item { Layout.fillWidth: true }
                Label {
                    text: ffmpeg.hwEncoders.length > 0
                          ? ((i18n.locale, i18n.tr("settings.hwDetected")) + ": " + ffmpeg.hwEncoders.length)
                          : (i18n.locale, i18n.tr("settings.hwNone"))
                    color: ffmpeg.hwEncoders.length > 0 ? "#2EB872" : theme.mutedTextColor
                    font.pixelSize: 12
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
                        width: hwLbl.implicitWidth + 16
                        radius: 12
                        color: theme.accentSoftColor
                        border.width: 1; border.color: theme.accentBorderColor
                        Label { id: hwLbl; anchors.centerIn: parent; text: modelData; color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: ffmpeg.hwEncoders.length > 0
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.hwApiSelect")); color: theme.textColor; font.pixelSize: 13 }
                HelpTip {
                    Layout.alignment: Qt.AlignVCenter
                    text: (i18n.locale, i18n.tr("settings.help.hwAccel"))
                }
                AppComboBox {
                    id: settingsHwBox
                    Layout.preferredWidth: 230
                    model: settingsPage.hwAccelOptions
                    textRole: "label"
                    Component.onCompleted: {
                        const saved = settings.get("ffmpeg/hwaccel", "auto")
                        for (let i = 0; i < model.length; i++) {
                            if (model[i].id === saved) { currentIndex = i; break }
                        }
                    }
                    onActivated: (idx) => settings.set("ffmpeg/hwaccel", model[idx].id)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: Qt.platform.os === "linux"
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.vaapiDevice")); color: theme.textColor; font.pixelSize: 13 }
                HelpTip {
                    Layout.alignment: Qt.AlignVCenter
                    text: (i18n.locale, i18n.tr("settings.help.vaapiDevice"))
                }
                AppTextField {
                    id: vaapiField
                    Layout.preferredWidth: 230
                    text: settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
                    onEditingFinished: {
                        settings.set("ffmpeg/vaapi-device", text)
                        ffmpeg.refreshVersion()
                    }
                }
            }
        }

        // Task history
        Card {
            Layout.fillWidth: true
            contentPadding: 18
            contentSpacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 2
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.historyTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.historyDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                AppSwitch {
                    checked: settings.get("history/enabled", "false") === "true"
                    onToggled: {
                        settings.set("history/enabled", checked ? "true" : "false")
                        taskQueue.setHistoryEnabled(checked)
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 2
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.overwriteWarnTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.overwriteWarnDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                AppSwitch {
                    checked: settings.get("overwrite/warn", "true") === "true"
                    onToggled: {
                        settings.set("overwrite/warn", checked ? "true" : "false")
                        taskQueue.setOverwriteWarnEnabled(checked)
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 2
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.concurrencyTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.concurrencyDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                AppComboBox {
                    id: concurrencyBox
                    Layout.preferredWidth: 120
                    model: ["1", "2", "3", "4", "5", "6", "7", "8"]
                    Component.onCompleted: {
                        const saved = parseInt(settings.get("queue/concurrency", "2"))
                        const n = isNaN(saved) ? 2 : Math.max(1, Math.min(8, saved))
                        currentIndex = n - 1
                    }
                    onActivated: (idx) => {
                        settings.set("queue/concurrency", String(idx + 1))
                        // Q_INVOKABLE (clamps 1..8) and re-dispatches queued jobs
                        // immediately instead of only updating the stored value.
                        taskQueue.setMaxConcurrency(idx + 1)
                    }
                }
            }
        }

        // Dropped-file behavior (replace vs append + parameter clearing)
        Card {
            id: dropCard
            Layout.fillWidth: true
            contentPadding: 18
            contentSpacing: 12

            property string behavior: settings.get("open/behavior", "replace")
            property bool clearParams: settings.get("open/clear-params", "true") === "true"
            readonly property bool replaceMode: behavior !== "append"

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label { text: (i18n.locale, i18n.tr("settings.dropBehaviorTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.dropBehaviorDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                AppComboBox {
                    Layout.preferredWidth: 150
                    model: [(i18n.locale, i18n.tr("settings.dropBehaviorReplace")),
                            (i18n.locale, i18n.tr("settings.dropBehaviorAppend"))]
                    currentIndex: dropCard.replaceMode ? 0 : 1
                    onActivated: (idx) => {
                        dropCard.behavior = idx === 0 ? "replace" : "append"
                        settings.set("open/behavior", dropCard.behavior)
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor; visible: dropCard.replaceMode }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: dropCard.replaceMode
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label { text: (i18n.locale, i18n.tr("settings.dropClearParamsTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.dropClearParamsDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                AppSwitch {
                    checked: dropCard.clearParams
                    onToggled: {
                        dropCard.clearParams = checked
                        settings.set("open/clear-params", checked ? "true" : "false")
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: dropCard.replaceMode && dropCard.clearParams
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label { text: (i18n.locale, i18n.tr("settings.dropConfirmTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.dropConfirmDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                AppSwitch {
                    checked: settings.get("open/confirm-clear", "true") === "true"
                    onToggled: settings.set("open/confirm-clear", checked ? "true" : "false")
                }
            }
        }

        // Default Output Naming Rule Card (Regex pattern + replacement, shared across single & batch)
        Card {
            id: namingCard
            Layout.fillWidth: true
            contentPadding: 18
            contentSpacing: 10

            property string namePattern: settings.get("output/name-regex", "(.+)")
            property string nameReplace: settings.get("output/name-replace", "\\1_out")
            readonly property bool patternValid: sysfetch.isValidRegex(namePattern)

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 2
                    RowLayout {
                        spacing: 6
                        Label { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("settings.namingTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                        HelpTip {
                            Layout.alignment: Qt.AlignVCenter
                            text: (i18n.locale, i18n.tr("settings.help.naming"))
                        }
                    }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.namingDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                PillButton {
                    iconName: "undo"
                    text: (i18n.locale, i18n.tr("common.reset"))
                    verticalPadding: 4; horizontalPadding: 9
                    onClicked: {
                        namingCard.namePattern = "(.+)"
                        namingCard.nameReplace = "\\1_out"
                        // TextField text is a binding until the user edits it, so
                        // reset must push the defaults back into both fields.
                        namePatternField.text = "(.+)"
                        nameReplaceField.text = "\\1_out"
                        settings.set("output/name-regex", "(.+)")
                        settings.set("output/name-replace", "\\1_out")
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 4
                    Label { text: (i18n.locale, i18n.tr("settings.namingPattern")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    AppTextField {
                        id: namePatternField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: namingCard.namePattern
                        placeholderText: "(.+)"
                        onTextEdited: {
                            namingCard.namePattern = text
                            if (sysfetch.isValidRegex(text)) settings.set("output/name-regex", text)
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 4
                    Label { text: (i18n.locale, i18n.tr("settings.namingReplace")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    AppTextField {
                        id: nameReplaceField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: namingCard.nameReplace
                        placeholderText: "\\1_out"
                        onTextEdited: {
                            namingCard.nameReplace = text
                            settings.set("output/name-replace", text)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: namingCard.patternValid
                      ? ((i18n.locale, i18n.tr("settings.namingPreview")) + ": sample_01 → "
                         + sysfetch.formatOutputStem("sample_01", namingCard.namePattern, namingCard.nameReplace) + ".mp4")
                      : (i18n.locale, i18n.tr("settings.namingInvalid"))
                color: namingCard.patternValid ? theme.accentTextColor : "#E54D42"
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        // Multi-page / sequence numbering rule (shared by document page export,
        // code-shot pagination and batch numbering)
        Card {
            id: indexedNamingCard
            Layout.fillWidth: true
            contentPadding: 18
            contentSpacing: 10

            property string indexPattern: settings.get("output/index-regex", "(.+)")
            property string indexReplace: settings.get("output/index-replace", "\\1_{n}")
            readonly property bool patternValid: sysfetch.isValidRegex(indexPattern)

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 2
                    RowLayout {
                        spacing: 6
                        Label { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("settings.indexNamingTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                        HelpTip {
                            Layout.alignment: Qt.AlignVCenter
                            text: (i18n.locale, i18n.tr("settings.help.indexNaming"))
                        }
                    }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.indexNamingDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                PillButton {
                    iconName: "undo"
                    text: (i18n.locale, i18n.tr("common.reset"))
                    verticalPadding: 4; horizontalPadding: 9
                    onClicked: {
                        indexedNamingCard.indexPattern = "(.+)"
                        indexedNamingCard.indexReplace = "\\1_{n}"
                        indexPatternField.text = "(.+)"
                        indexReplaceField.text = "\\1_{n}"
                        settings.set("output/index-regex", "(.+)")
                        settings.set("output/index-replace", "\\1_{n}")
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 4
                    Label { text: (i18n.locale, i18n.tr("settings.indexPattern")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    AppTextField {
                        id: indexPatternField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: indexedNamingCard.indexPattern
                        placeholderText: "(.+)"
                        onTextEdited: {
                            indexedNamingCard.indexPattern = text
                            if (sysfetch.isValidRegex(text)) settings.set("output/index-regex", text)
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 4
                    Label { text: (i18n.locale, i18n.tr("settings.indexReplace")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    AppTextField {
                        id: indexReplaceField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: indexedNamingCard.indexReplace
                        placeholderText: "\\1_{n}"
                        onTextEdited: {
                            indexedNamingCard.indexReplace = text
                            settings.set("output/index-replace", text)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: indexedNamingCard.patternValid
                      ? ((i18n.locale, i18n.tr("settings.indexPreview")) + ": sample → "
                         + sysfetch.previewIndexedStem("sample", 1) + ".png / "
                         + sysfetch.previewIndexedStem("sample", 2) + ".png")
                      : (i18n.locale, i18n.tr("settings.indexInvalid"))
                color: indexedNamingCard.patternValid ? theme.accentTextColor : "#E54D42"
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }

        // Compact About Strip
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Image {
                    source: "qrc:/icon.png"
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    sourceSize: Qt.size(64, 64)
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Row {
                        spacing: 6
                    Label {
                        text: "FFChan"
                        color: theme.textColor
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                        Label {
                            anchors.baseline: parent.children[0].baseline
                            text: appVersion
                            color: theme.mutedTextColor
                            opacity: 0.6
                            font.pixelSize: 11
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("settings.aboutDesc"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }

        Item { Layout.preferredHeight: 16 }
    }

    DocEngineWizardDialog {
        id: docEngineWizard
    }
}
