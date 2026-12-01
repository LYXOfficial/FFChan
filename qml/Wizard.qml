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

    flags: Qt.Window
    visible: true
    width: 520
    height: 460
    minimumWidth: 480
    minimumHeight: 420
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

    function finishWizard() {
        settings.set("ffmpeg-path", selectedFFmpeg)
        const comp = Qt.createComponent("qrc:/qml/MainWindow.qml")
        function launch() {
            const win = comp.createObject(null)
            if (win) {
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
                    model: 3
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

            // STEP 1: Clear FFmpeg Configuration & Auto-Scan
            ColumnLayout {
                visible: wizardWindow.step === 1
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
                              ? "Windows 安装提示：在终端运行 winget install Gyan.FFmpeg，或下载解压后选择 bin/ffmpeg.exe。"
                              : "Linux 安装提示：使用包管理器安装（如 pacman -S ffmpeg / apt install ffmpeg），然后点击重新扫描。"
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // STEP 2: Ready to Launch
            ColumnLayout {
                visible: wizardWindow.step === 2
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 12

                Item { Layout.fillHeight: true }
                FaIcon { Layout.alignment: Qt.AlignHCenter; name: "check-circle"; size: 42; color: "#2EB872" }
                Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("wizard.finish")); color: theme.textColor; font.pixelSize: 20; font.weight: Font.Bold }
                Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("wizard.finish.hint")); color: theme.mutedTextColor; font.pixelSize: 13 }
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
                visible: wizardWindow.step === 1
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
                visible: wizardWindow.step < 2
                enabled: wizardWindow.step !== 1 || wizardWindow.ffmpegOk
                iconName: "arrow-right"
                text: (i18n.locale, i18n.tr("wizard.next"))
                onClicked: wizardWindow.step++
            }

            PillButton {
                primary: true
                visible: wizardWindow.step === 2
                iconName: "check"
                text: (i18n.locale, i18n.tr("wizard.finish"))
                onClicked: wizardWindow.finishWizard()
            }
        }
    }
}
