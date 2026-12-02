import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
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
                AppComboBox {
                    id: settingsHwBox
                    Layout.preferredWidth: 230
                    model: ffmpeg.hwAccelModes()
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
                    spacing: 2
                    Label { text: (i18n.locale, i18n.tr("settings.historyTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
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
                    spacing: 2
                    Label { text: (i18n.locale, i18n.tr("settings.overwriteWarnTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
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
                    spacing: 2
                    Label { text: (i18n.locale, i18n.tr("settings.concurrencyTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.concurrencyDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
                }
                AppComboBox {
                    id: concurrencyBox
                    Layout.preferredWidth: 120
                    model: ["1", "2", "3", "4", "5", "6"]
                    Component.onCompleted: {
                        const saved = parseInt(settings.get("queue/concurrency", "2"))
                        const n = isNaN(saved) ? 2 : Math.max(1, Math.min(6, saved))
                        currentIndex = n - 1
                    }
                    onActivated: (idx) => {
                        settings.set("queue/concurrency", String(idx + 1))
                        taskQueue.setMaxConcurrency(idx + 1)
                    }
                }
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
}
