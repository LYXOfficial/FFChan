import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components/HwAccelLabels.js" as HwAccelLabels
import "components"

ApplicationWindow {
    id: wizardWindow

    property int step: 0
    property var scannedPaths: []
    property string selectedFFmpeg: ""
    property bool ffmpegOk: false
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
        refreshCandidates()
        selectedFFmpeg = settings.get("ffmpeg-path", "")
        if (selectedFFmpeg.length === 0 && scannedPaths.length > 0) {
            selectedFFmpeg = scannedPaths[0]
        }
        verifyCurrent()
        docService.detectEngines()
    }

    // Re-run the engine probe whenever the document-engine step is entered so
    // the LibreOffice/Pandoc indicators reflect an install done in another
    // window instead of staying grey.
    onStepChanged: {
        if (step === 3)
            docService.detectEngines()
    }

    function verifyCurrent() {
        ffmpegOk = selectedFFmpeg.length > 0 && sysfetch.verifyFFmpeg(selectedFFmpeg)
    }

    function normalizeCandidatePath(path) {
        return String(path || "").replace(/\\/g, "/").replace(/\/+$/, "").toLowerCase()
    }

    // Only show real, runnable ffmpeg binaries. Directory hits named `ffmpeg`
    // (and duplicated PATH entries) were previously offered as candidates.
    // verifyFFmpeg() rejects directories and non-executables via QFileInfo::isFile().
    function isUsableCandidate(path) {
        if (!path || String(path).length === 0 || !sysfetch.pathExists(path)) return false
        const base = sysfetch.fileName(path).toLowerCase()
        if (base !== "ffmpeg" && base !== "ffmpeg.exe") return false
        return sysfetch.verifyFFmpeg(path)
    }

    function refreshCandidates() {
        const raw = sysfetch.getFFmpegPath()
        let list = []
        let seen = ({})
        for (let i = 0; i < raw.length; i++) {
            const candidate = String(raw[i] || "").replace(/\\/g, "/")
            if (!isUsableCandidate(candidate)) continue
            const key = normalizeCandidatePath(candidate)
            if (seen[key]) continue
            seen[key] = true
            list.push(candidate)
        }
        scannedPaths = list
    }

    function stepTitle(index) {
        if (index === 0) return (i18n.locale, i18n.tr("wizard.welcome"))
        if (index === 1) return (i18n.locale, i18n.tr("wizard.theme"))
        if (index === 2) return (i18n.locale, i18n.tr("wizard.ffmpegPath"))
        if (index === 3) return (i18n.locale, i18n.tr("docs.engines"))
        if (index === 4) return (i18n.locale, i18n.tr("settings.hwAccelTitle"))
        return (i18n.locale, i18n.tr("wizard.finish"))
    }

    LinuxFFmpegWizardDialog {
        id: linuxFFmpegWizard
        onApplied: (newPath) => {
            wizardWindow.refreshCandidates()
            if (newPath && newPath.length > 0) {
                wizardWindow.selectedFFmpeg = newPath
            }
            wizardWindow.verifyCurrent()
        }
    }

    FFmpegDownloadDialog {
        id: ffmpegDownloadDialog
        onInstalled: (path) => {
            wizardWindow.refreshCandidates()
            if (path && path.length > 0) wizardWindow.selectedFFmpeg = path
            wizardWindow.verifyCurrent()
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
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 5

            RowLayout {
                Layout.fillWidth: true
                spacing: 0

                Repeater {
                    model: wizardWindow.stepCount
                    delegate: RowLayout {
                        Layout.fillWidth: index < wizardWindow.lastStep
                        spacing: 0

                        Rectangle {
                            implicitWidth: 22
                            implicitHeight: 22
                            radius: 11
                            color: index < wizardWindow.step
                                   ? theme.color
                                   : index === wizardWindow.step ? theme.accentSoftColor : theme.subtleColor
                            border.width: 1
                            border.color: index <= wizardWindow.step ? theme.accentTextColor : theme.borderColor

                            Label {
                                anchors.centerIn: parent
                                visible: index >= wizardWindow.step
                                text: String(index + 1)
                                color: index === wizardWindow.step ? theme.accentTextColor : theme.mutedTextColor
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                            }
                            FaIcon {
                                anchors.centerIn: parent
                                visible: index < wizardWindow.step
                                name: "check"
                                size: 10
                                color: theme.onAccentColor
                            }
                        }

                        Rectangle {
                            visible: index < wizardWindow.lastStep
                            Layout.fillWidth: true
                            Layout.leftMargin: 3
                            Layout.rightMargin: 3
                            implicitHeight: 2
                            radius: 1
                            color: index < wizardWindow.step ? theme.color : theme.borderColor
                            Behavior on color { ColorAnimation { duration: 160 } }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: wizardWindow.stepTitle(wizardWindow.step)
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Label {
                    text: (wizardWindow.step + 1) + " / " + wizardWindow.stepCount
                    color: theme.mutedTextColor
                    font.pixelSize: 11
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
                        Layout.minimumWidth: 120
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

                // Auto-scanned candidates: one eliding row per valid binary so a
                // long Windows path can never widen the wizard past the window.
                ColumnLayout {
                    visible: wizardWindow.scannedPaths.length > 0
                    Layout.fillWidth: true; spacing: 5
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("wizard.ffmpegPath.hint")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 4
                        Repeater {
                            model: wizardWindow.scannedPaths
                            delegate: Rectangle {
                                id: candidateRow
                                required property string modelData
                                readonly property bool isSelected: wizardWindow.selectedFFmpeg === modelData
                                Layout.fillWidth: true
                                implicitHeight: 32
                                radius: 8
                                color: isSelected ? theme.accentSoftColor
                                                  : candidateHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                                border.width: 1
                                border.color: isSelected ? theme.accentTextColor : theme.borderColor

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 6
                                    FaIcon {
                                        visible: candidateRow.isSelected
                                        name: "check"
                                        size: 10
                                        color: theme.accentTextColor
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: candidateRow.modelData
                                        color: candidateRow.isSelected ? theme.accentTextColor : theme.textColor
                                        font.pixelSize: 11
                                        elide: Text.ElideMiddle
                                    }
                                }

                                HoverHandler { id: candidateHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler {
                                    onTapped: {
                                        wizardWindow.selectedFFmpeg = modelData
                                        wizardWindow.verifyCurrent()
                                    }
                                }
                            }
                        }
                    }
                }

                // Compact install-source selector. The dialog itself carries the
                // full dual-track list (package manager vs binary download).
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: wizardWindow.isWindows || linuxFFmpegSetup.supported

                    Label {
                        text: (i18n.locale, i18n.tr("ffmpegSource.label"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                    }

                    AppComboBox {
                        id: wizardSourceBox
                        Layout.fillWidth: true
                        Layout.minimumWidth: 120
                        model: ffmpegDownloadDialog.platformSources
                        textRole: "label"
                        currentIndex: {
                            const sources = ffmpegDownloadDialog.platformSources
                            const chosen = ffmpegDownloadDialog.sourceId
                            for (let i = 0; i < sources.length; i++) {
                                if (sources[i].id === chosen) return i
                            }
                            for (let i = 0; i < sources.length; i++) {
                                if (sources[i].id === "github") return i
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
                        verticalPadding: 5
                        horizontalPadding: 11
                        onClicked: ffmpegDownloadDialog.openDialog(ffmpegDownloadDialog.sourceId)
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

            // STEP 3: Document conversion engines (optional, separate from FFmpeg)
            ColumnLayout {
                visible: wizardWindow.step === 3
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Label { text: (i18n.locale, i18n.tr("docs.engines")); color: theme.textColor; font.pixelSize: 16; font.weight: Font.Bold }
                    Item { Layout.fillWidth: true }
                    RowLayout {
                        spacing: 8
                        Label {
                            text: (docService.hasLibreOffice ? "● LibreOffice" : "○ LibreOffice")
                            color: docService.hasLibreOffice ? "#2EB872" : theme.mutedTextColor
                            font.pixelSize: 11
                        }
                        Label {
                            text: (docService.hasPandoc ? "● Pandoc" : "○ Pandoc")
                            color: docService.hasPandoc ? "#2EB872" : theme.mutedTextColor
                            font.pixelSize: 11
                        }
                        PillButton {
                            iconName: "sync-alt"
                            text: (i18n.locale, i18n.tr("docs.wizardRescan"))
                            verticalPadding: 3
                            horizontalPadding: 8
                            onClicked: docService.detectEngines()
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: (i18n.locale, i18n.tr("wizard.docEnginesIntro"))
                    color: theme.mutedTextColor; font.pixelSize: 12
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: wizDocStepRow.implicitHeight + 18
                    radius: 10
                    color: theme.subtleColor
                    border.width: 1
                    border.color: theme.borderColor

                    ColumnLayout {
                        id: wizDocStepRow
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12; anchors.rightMargin: 12
                        spacing: 6
                        Label { text: (i18n.locale, i18n.tr("docs.engines")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
                        Label {
                            Layout.fillWidth: true; wrapMode: Text.WordWrap
                            text: (i18n.locale, i18n.tr("wizard.docEnginesHint"))
                            color: theme.mutedTextColor; font.pixelSize: 11
                        }
                        PillButton {
                            iconName: "magic"
                            text: (i18n.locale, i18n.tr("docs.installEngines"))
                            verticalPadding: 4; horizontalPadding: 10
                            onClicked: wizardDocDialog.openWizard()
                        }
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // STEP 4: Hardware acceleration
            ColumnLayout {
                visible: wizardWindow.step === 4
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
                        Layout.preferredWidth: 260
                        text: settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
                        onEditingFinished: {
                            settings.set("ffmpeg/vaapi-device", text)
                            ffmpeg.refreshVersion()
                        }
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // STEP 5: Ready to Launch
            ColumnLayout {
                visible: wizardWindow.step === 5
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
                    wizardWindow.refreshCandidates()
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
