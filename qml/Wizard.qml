import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

ApplicationWindow {
    id: wizardWindow

    property int step: 0
    property var scannedPaths: []
    property string selectedFFmpeg: ""
    property bool ffmpegOk: false
    property var mainWin: null
    readonly property int lastStep: 4
    readonly property var accentColors: [
        "#f5b1c3", "#66ccff", "#39c5bb", "#5c6bc0", "#26a69a",
        "#ff9800", "#ef5350", "#ab47bc"
    ]

    flags: Qt.Window
    visible: true
    width: 520
    height: 520
    minimumWidth: 480
    minimumHeight: 480
    title: "FFChan"
    color: theme.canvasColor

    Component.onCompleted: {
        scannedPaths = sysfetch.getFFmpegPath()
        selectedFFmpeg = settings.get("ffmpeg-path", "")
        if (selectedFFmpeg.length === 0 && scannedPaths.length > 0) {
            selectedFFmpeg = scannedPaths[0]
        }
        verifyCurrent()
    }

    function verifyCurrent() {
        ffmpegOk = selectedFFmpeg.length > 0 && sysfetch.verifyFFmpeg(selectedFFmpeg)
    }

    LinuxFFmpegWizardDialog {
        id: linuxFFmpegWizard
        onApplied: (newPath) => {
            wizardWindow.scannedPaths = sysfetch.getFFmpegPath()
            if (newPath && newPath.length > 0) {
                wizardWindow.selectedFFmpeg = newPath
            }
            wizardWindow.verifyCurrent()
        }
    }

    function finishWizard() {
        settings.set("ffmpeg-path", selectedFFmpeg)
        const comp = Qt.createComponent("qrc:/qml/MainWindow.qml")
        function launch() {
            const win = comp.createObject(null)
            if (win) {
                wizardWindow.mainWin = win
                win.visible = true
                wizardWindow.close()
            }
        }
        if (comp.status === Component.Ready) launch()
        else comp.statusChanged.connect(function() { if (comp.status === Component.Ready) launch() })
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 28
        spacing: 18

        // Header with borderless logo + Step Indicator Dots
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Image {
                Layout.preferredWidth: 42; Layout.preferredHeight: 42
                sourceSize: Qt.size(84, 84)
                source: "qrc:/icon.png"
                fillMode: Image.PreserveAspectFit
                smooth: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { text: "FFChan"; color: theme.textColor; font.pixelSize: 18; font.weight: Font.Bold }
                Label { text: (i18n.locale, i18n.tr("app.tagline")); color: theme.mutedTextColor; font.pixelSize: 12 }
            }

            RowLayout {
                spacing: 6
                Repeater {
                    model: wizardWindow.lastStep + 1
                    delegate: Rectangle {
                        width: wizardWindow.step === index ? 20 : 8
                        height: 8; radius: 4
                        color: wizardWindow.step === index ? theme.accentTextColor : theme.borderColor
                        Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutExpo } }
                    }
                }
            }
        }

        // Main Step Content Card
        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentPadding: 22
            contentSpacing: 14

            // STEP 0: Welcome & Language
            ColumnLayout {
                visible: wizardWindow.step === 0
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 14

                Label { text: (i18n.locale, i18n.tr("wizard.welcome")); color: theme.textColor; font.pixelSize: 18; font.weight: Font.Bold }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("wizard.intro")); color: theme.mutedTextColor; font.pixelSize: 13 }

                Item { Layout.preferredHeight: 6 }

                Label { text: (i18n.locale, i18n.tr("wizard.language")); color: theme.mutedTextColor; font.pixelSize: 12 }
                AppComboBox {
                    Layout.fillWidth: true
                    model: {
                        let arr = []
                        for (let i = 0; i < i18n.availableLocales.length; i++) {
                            const loc = i18n.availableLocales[i]
                            arr.push((i18n.locale, i18n.tr("language." + loc)) + " · " + loc)
                        }
                        return arr
                    }
                    currentIndex: Math.max(0, i18n.availableLocales.indexOf(i18n.locale))
                    onActivated: (idx) => settings.set("language", i18n.availableLocales[idx])
                }

                Item { Layout.fillHeight: true }
            }

            // STEP 1: Theme
            ColumnLayout {
                visible: wizardWindow.step === 1
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 14

                Label { text: (i18n.locale, i18n.tr("wizard.theme")); color: theme.textColor; font.pixelSize: 18; font.weight: Font.Bold }

                Label { text: (i18n.locale, i18n.tr("wizard.theme.mode")); color: theme.mutedTextColor; font.pixelSize: 12 }
                RowLayout {
                    Layout.fillWidth: true; spacing: 10
                    Repeater {
                        model: [
                            { id: "auto", icon: "adjust" },
                            { id: "light", icon: "sun" },
                            { id: "dark", icon: "moon" }
                        ]
                        delegate: Rectangle {
                            id: modeTile
                            Layout.fillWidth: true
                            Layout.preferredHeight: 60
                            radius: 12
                            readonly property bool selected: theme.mode === modelData.id
                            color: selected ? theme.accentSoftColor : tileHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                            border.width: selected ? 2 : 1
                            border.color: selected ? theme.accentTextColor : theme.borderColor
                            HoverHandler { id: tileHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: settings.set("theme/mode", modelData.id) }
                            ColumnLayout {
                                anchors.centerIn: parent; spacing: 6
                                FaIcon { Layout.alignment: Qt.AlignHCenter; name: modelData.icon; size: 16; color: modeTile.selected ? theme.accentTextColor : theme.mutedTextColor }
                                Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("wizard.theme.mode." + modelData.id)); color: modeTile.selected ? theme.textColor : theme.mutedTextColor; font.pixelSize: 12 }
                            }
                        }
                    }
                }

                Label { text: (i18n.locale, i18n.tr("wizard.theme.color")); color: theme.mutedTextColor; font.pixelSize: 12 }
                Flow {
                    Layout.fillWidth: true; spacing: 8
                    Repeater {
                        model: {
                            const sys = sysfetch.getSystemThemeColor().toString().toLowerCase()
                            return [sys].concat(wizardWindow.accentColors.filter(c => c !== sys))
                        }
                        delegate: Rectangle {
                            readonly property bool selected: theme.color.toString().toLowerCase() === modelData
                            width: 28; height: 28; radius: 14
                            color: modelData
                            border.width: selected ? 2 : 1
                            border.color: selected ? theme.textColor : theme.borderColor
                            FaIcon { visible: parent.selected; anchors.centerIn: parent; name: "check"; size: 11; color: theme.onAccentColor }
                            FaIcon { visible: index === 0 && !parent.selected; anchors.centerIn: parent; name: "desktop"; size: 11; color: theme.onAccentColor }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: settings.set("theme/color", modelData)
                            }
                        }
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // STEP 2: Clear FFmpeg Configuration & Auto-Scan
            ColumnLayout {
                visible: wizardWindow.step === 2
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Label { text: (i18n.locale, i18n.tr("wizard.ffmpegPath")); color: theme.textColor; font.pixelSize: 16; font.weight: Font.Bold }
                    Item { Layout.fillWidth: true }
                    Label {
                        text: wizardWindow.ffmpegOk ? (i18n.locale, i18n.tr("home.ffmpegReady")) : (i18n.locale, i18n.tr("wizard.ffmpegPath.invalidFFmpeg"))
                        color: wizardWindow.ffmpegOk ? "#2EB872" : "#E54D42"
                        font.pixelSize: 12; font.weight: Font.DemiBold
                    }
                }

                Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: (i18n.locale, i18n.tr("wizard.ffmpegExplain"))
                    color: theme.mutedTextColor; font.pixelSize: 12
                }

                RowLayout {
                    Layout.fillWidth: true; spacing: 8
                    AppTextField {
                        Layout.fillWidth: true
                        text: wizardWindow.selectedFFmpeg
                        placeholderText: Qt.platform.os === "windows" ? "C:/ffmpeg/bin/ffmpeg.exe" : "/usr/bin/ffmpeg"
                        onTextEdited: { wizardWindow.selectedFFmpeg = text; wizardWindow.verifyCurrent() }
                    }
                    PillButton {
                        iconName: "folder-open"
                        text: (i18n.locale, i18n.tr("common.browse"))
                        onClicked: {
                            const p = sysfetch.openFile(Qt.platform.os === "windows" ? "ffmpeg.exe (ffmpeg.exe);;All (*)" : "ffmpeg*", (i18n.locale, i18n.tr("wizard.ffmpegPath.browse")))
                            if (p && p.length > 0) { wizardWindow.selectedFFmpeg = p; wizardWindow.verifyCurrent() }
                        }
                    }
                }

                // Auto-scanned candidate pills
                ColumnLayout {
                    visible: wizardWindow.scannedPaths.length > 0
                    Layout.fillWidth: true; spacing: 6
                    Label { text: (i18n.locale, i18n.tr("wizard.ffmpegPath.hint")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    Flow {
                        Layout.fillWidth: true; spacing: 6
                        Repeater {
                            model: wizardWindow.scannedPaths
                            delegate: PillButton {
                                text: modelData
                                active: wizardWindow.selectedFFmpeg === modelData
                                verticalPadding: 4; horizontalPadding: 10
                                onClicked: { wizardWindow.selectedFFmpeg = modelData; wizardWindow.verifyCurrent() }
                            }
                        }
                    }
                }

                // Optional Document Engines quick entry
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: wizDocRow.implicitHeight + 16
                    radius: 10
                    color: theme.subtleColor
                    border.width: 1
                    border.color: theme.borderColor

                    RowLayout {
                        id: wizDocRow
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12; anchors.rightMargin: 10
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label { text: (i18n.locale, i18n.tr("docs.engines")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                            Label {
                                text: (docService.hasLibreOffice ? "● LibreOffice  " : "○ LibreOffice  ")
                                      + (docService.hasPandoc ? "● Pandoc" : "○ Pandoc")
                                color: theme.mutedTextColor
                                font.pixelSize: 11
                            }
                        }
                        PillButton {
                            iconName: "magic"
                            text: (i18n.locale, i18n.tr("docs.installEngines"))
                            verticalPadding: 4; horizontalPadding: 10
                            onClicked: wizardDocDialog.openWizard()
                        }
                    }
                }

                // Helpful OS install tip when not found
                Rectangle {
                    visible: !wizardWindow.ffmpegOk
                    Layout.fillWidth: true
                    implicitHeight: tipLbl.implicitHeight + 16
                    radius: 10
                    color: theme.subtleColor
                    Label {
                        id: tipLbl
                        anchors.fill: parent; anchors.margins: 8
                        wrapMode: Text.WordWrap
                        color: theme.mutedTextColor; font.pixelSize: 11
                        text: Qt.platform.os === "windows"
                              ? (i18n.locale, i18n.tr("wizard.ffmpegPath.winHint"))
                              : (i18n.locale, i18n.tr("wizard.ffmpegPath.linuxHint"))
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // STEP 3: Hardware acceleration
            ColumnLayout {
                visible: wizardWindow.step === 3
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Label { text: (i18n.locale, i18n.tr("settings.hwAccelTitle")); color: theme.textColor; font.pixelSize: 16; font.weight: Font.Bold }
                    Label {
                        visible: ffmpeg.gpuVendors.length > 0
                        text: "· " + ffmpeg.gpuVendors.join(" / ")
                        color: theme.accentTextColor; font.pixelSize: 12; font.weight: Font.Medium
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
                    Layout.fillWidth: true; spacing: 6
                    visible: ffmpeg.hwEncoders.length > 0
                    Repeater {
                        model: ffmpeg.hwEncoders
                        delegate: Rectangle {
                            height: 24; width: hwLbl.implicitWidth + 16; radius: 12
                            color: theme.accentSoftColor
                            border.width: 1; border.color: theme.accentBorderColor
                            Label { id: hwLbl; anchors.centerIn: parent; text: modelData; color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true; spacing: 12
                    visible: ffmpeg.hwEncoders.length > 0
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.hwApiSelect")); color: theme.textColor; font.pixelSize: 13 }
                    AppComboBox {
                        Layout.preferredWidth: 220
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
                    Layout.fillWidth: true; spacing: 12
                    visible: Qt.platform.os === "linux"
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.vaapiDevice")); color: theme.textColor; font.pixelSize: 13 }
                    AppTextField {
                        Layout.preferredWidth: 220
                        text: settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
                        onEditingFinished: {
                            settings.set("ffmpeg/vaapi-device", text)
                            ffmpeg.refreshVersion()
                        }
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // STEP 4: Ready to Launch
            ColumnLayout {
                visible: wizardWindow.step === 4
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: parent.width
                spacing: 12

                Item { Layout.fillHeight: true }
                FaIcon { Layout.alignment: Qt.AlignHCenter; name: "check-circle"; size: 42; color: "#2EB872" }
                Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("wizard.finish")); color: theme.textColor; font.pixelSize: 20; font.weight: Font.Bold }
                Label { Layout.alignment: Qt.AlignHCenter; horizontalAlignment: Text.AlignHCenter; text: (i18n.locale, i18n.tr("wizard.finish.hint")); color: theme.mutedTextColor; font.pixelSize: 13 }
                Item { Layout.fillHeight: true }
            }
        }

        // Navigation Footer
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            PillButton {
                visible: wizardWindow.step > 0
                iconName: "arrow-left"
                text: (i18n.locale, i18n.tr("wizard.back"))
                onClicked: wizardWindow.step--
            }

            Item { Layout.fillWidth: true }

            PillButton {
                visible: wizardWindow.step === 2 && Qt.platform.os === "linux" && linuxFFmpegSetup.supported
                iconName: "magic"
                text: (i18n.locale, i18n.tr("linuxWizard.openButton"))
                onClicked: linuxFFmpegWizard.openWizard(wizardWindow.selectedFFmpeg)
            }

            PillButton {
                visible: wizardWindow.step === 2
                iconName: "sync"
                text: (i18n.locale, i18n.tr("wizard.rescan"))
                onClicked: {
                    wizardWindow.scannedPaths = sysfetch.getFFmpegPath()
                    if (wizardWindow.scannedPaths.length > 0 && !wizardWindow.ffmpegOk) {
                        wizardWindow.selectedFFmpeg = wizardWindow.scannedPaths[0]
                    }
                    wizardWindow.verifyCurrent()
                }
            }

            PillButton {
                primary: true
                visible: wizardWindow.step < wizardWindow.lastStep
                enabled: wizardWindow.step !== 2 || wizardWindow.ffmpegOk
                iconName: "arrow-right"
                text: (i18n.locale, i18n.tr("wizard.next"))
                onClicked: {
                    if (wizardWindow.step === 2) {
                        settings.set("ffmpeg-path", wizardWindow.selectedFFmpeg)
                        ffmpeg.refreshVersion()
                    }
                    wizardWindow.step++
                }
            }

            PillButton {
                primary: true
                visible: wizardWindow.step === wizardWindow.lastStep
                iconName: "check"
                text: (i18n.locale, i18n.tr("wizard.finish"))
                onClicked: wizardWindow.finishWizard()
            }
        }
    }

    DocEngineWizardDialog {
        id: wizardDocDialog
    }
}
