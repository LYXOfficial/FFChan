import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"
import "wizard"

ApplicationWindow {
    id: wizardWindow

    property int step: 0
    property var scannedPaths: []
    property bool scanningFFmpeg: false
    property string selectedFFmpeg: ""
    property bool ffmpegOk: false
    property bool verifyingFFmpeg: false
    property bool userSelectedFFmpeg: false
    property int verifySeq: 0
    property var mainWin: null
    readonly property int lastStep: 5
    readonly property int stepCount: lastStep + 1
    readonly property bool isWindows: Qt.platform.os === "windows"
    readonly property var accentColors: [
        "#f5b1c3", "#66ccff", "#39c5bb", "#5c6bc0", "#26a69a",
        "#ff9800", "#ef5350", "#ab47bc"
    ]

    flags: Qt.Window
    visible: true
    width: 620
    height: 600
    minimumWidth: 560
    minimumHeight: 540
    title: "FFChan"
    color: theme.canvasColor

    Component.onCompleted: {
        selectedFFmpeg = settings.get("ffmpeg-path", "")
        verifyCurrent()
        refreshCandidates()
        docService.detectEngines()
    }

    // Re-run the engine probe whenever the document-engine step is entered so
    // the LibreOffice/Pandoc indicators reflect an install done in another
    // window instead of staying grey.
    onStepChanged: {
        if (step === 3)
            docService.detectEngines()
    }

    function selectFfmpegPath(path, fromUser) {
        selectedFFmpeg = String(path || "").trim()
        if (fromUser)
            userSelectedFFmpeg = selectedFFmpeg.length > 0
        verifyCurrent()
    }

    function verifyCurrent() {
        verifySeq++
        const trimmed = String(selectedFFmpeg || "").trim()
        if (trimmed.length === 0) {
            ffmpegOk = false
            verifyingFFmpeg = false
            return
        }
        if (typeof sysfetch.verifyFFmpegAsync === "function") {
            verifyingFFmpeg = true
            sysfetch.verifyFFmpegAsync(trimmed, verifySeq)
        } else {
            verifyingFFmpeg = false
            ffmpegOk = sysfetch.verifyFFmpeg(trimmed)
        }
    }

    function normalizeCandidatePath(path) {
        return String(path || "").replace(/\\/g, "/").replace(/\/+$/, "").toLowerCase()
    }

    function refreshCandidates() {
        if (scanningFFmpeg) return
        scanningFFmpeg = true
        if (typeof sysfetch.scanFFmpegAsync === "function") {
            sysfetch.scanFFmpegAsync(true)
        } else {
            applyScannedCandidates(sysfetch.getFFmpegPath())
        }
    }

    function applyScannedCandidates(raw) {
        scanningFFmpeg = false
        let list = []
        let seen = ({})
        for (let i = 0; i < raw.length; i++) {
            const candidate = String(raw[i] || "").replace(/\\/g, "/")
            if (candidate.length === 0) continue
            const base = sysfetch.fileName(candidate).toLowerCase()
            if (base !== "ffmpeg" && base !== "ffmpeg.exe") continue
            const key = normalizeCandidatePath(candidate)
            if (seen[key]) continue
            seen[key] = true
            list.push(candidate)
        }
        scannedPaths = list
        const trimmedSelected = String(selectedFFmpeg || "").trim()
        if (scannedPaths.length > 0 && (trimmedSelected.length === 0 || (!verifyingFFmpeg && !ffmpegOk && !userSelectedFFmpeg))) {
            selectedFFmpeg = scannedPaths[0]
            verifyCurrent()
        }
    }

    Connections {
        target: sysfetch
        function onFfmpegScanFinished(paths) {
            wizardWindow.applyScannedCandidates(paths)
        }
        function onFfmpegVerified(path, ok, requestId) {
            if (requestId !== wizardWindow.verifySeq) return
            wizardWindow.verifyingFFmpeg = false
            wizardWindow.ffmpegOk = ok
            if (!ok && !wizardWindow.userSelectedFFmpeg && wizardWindow.scannedPaths.length > 0
                    && wizardWindow.selectedFFmpeg !== wizardWindow.scannedPaths[0]) {
                wizardWindow.selectedFFmpeg = wizardWindow.scannedPaths[0]
                wizardWindow.verifyCurrent()
            }
        }
    }

    function stepTitle(index) {
        if (index === 0) return (i18n.locale, i18n.tr("wizard.welcome"))
        if (index === 1) return (i18n.locale, i18n.tr("wizard.theme"))
        if (index === 2) return (i18n.locale, i18n.tr("wizard.ffmpegPath"))
        if (index === 3) return (i18n.locale, i18n.tr("docs.engines"))
        if (index === 4) return (i18n.locale, i18n.tr("settings.hwAccelTitle"))
        return (i18n.locale, i18n.tr("wizard.finish"))
    }

    FFmpegDownloadDialog {
        id: ffmpegDownloadDialog
        onInstalled: (path) => {
            if (path && path.length > 0)
                wizardWindow.selectFfmpegPath(path, true)
            else
                wizardWindow.verifyCurrent()
            wizardWindow.refreshCandidates()
            ffmpeg.refreshVersion()
        }
    }

    // Reusable entry points for the download dialog (also used by the GUI smoke test).
    function openDownloadDialog() {
        ffmpegDownloadDialog.openDialog()
    }

    function closeDownloadDialog() {
        ffmpegDownloadDialog.close()
    }

    readonly property alias downloadDialogVisible: ffmpegDownloadDialog.visible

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

        }

        // Compact segmented step indicator: numbered circles + progress line,
        // completed steps become check marks. Current step label stays visible.
        WizardStepIndicator {
            Layout.fillWidth: true
            page: wizardWindow
        }

        // Main Step Content Card
        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentPadding: 22
            contentSpacing: 14

            // STEP 0: Welcome & Language
            WizardStepWelcome {
                visible: wizardWindow.step === 0
                Layout.fillWidth: true; Layout.fillHeight: true
                page: wizardWindow
            }

            // STEP 1: Theme
            WizardStepTheme {
                visible: wizardWindow.step === 1
                Layout.fillWidth: true; Layout.fillHeight: true
                page: wizardWindow
            }

            // STEP 2: Clear FFmpeg Configuration & Auto-Scan
            WizardStepFfmpeg {
                visible: wizardWindow.step === 2
                Layout.fillWidth: true; Layout.fillHeight: true
                page: wizardWindow
                downloadDialog: ffmpegDownloadDialog
            }

            // STEP 3: Document conversion engines (optional, separate from FFmpeg)
            WizardStepDocs {
                visible: wizardWindow.step === 3
                Layout.fillWidth: true; Layout.fillHeight: true
                page: wizardWindow
                docDialog: wizardDocDialog
            }

            // STEP 4: Hardware acceleration
            WizardStepHw {
                visible: wizardWindow.step === 4
                Layout.fillWidth: true; Layout.fillHeight: true
                page: wizardWindow
            }

            // STEP 5: Ready to Launch
            WizardStepReady {
                visible: wizardWindow.step === 5
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: parent.width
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
                visible: wizardWindow.step === 2
                enabled: !wizardWindow.scanningFFmpeg
                iconName: "sync"
                text: (i18n.locale, i18n.tr("wizard.rescan"))
                onClicked: wizardWindow.refreshCandidates()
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
