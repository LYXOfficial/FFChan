import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: docWizard

    property var envInfo: ({})
    property string copiedTag: ""
    property bool useChinaMirror: i18n.locale === "zh_CN"
    readonly property bool mirrorApplicable: docWizard.envInfo.canAutoInstall !== true
                                             || (docService.hasLinuxWpsBinary && !docService.hasLinuxWps)
    property string installStatusText: ""
    property bool installStatusOk: true

    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 48 : 620, 620)
    height: Math.min(parent ? parent.height - 48 : 580, 580)
    padding: 20
    closePolicy: docService.installing
                 ? Popup.NoAutoClose
                 : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)

    function openWizard() {
        copiedTag = ""
        installStatusText = ""
        docService.detectEngines()
        envInfo = docService.inspectInstallOptions()
        open()
    }

    function copyCmd(tag, cmd) {
        if (!cmd || cmd.length === 0) return
        docService.copyToClipboard(cmd)
        copiedTag = tag
        copyTimer.restart()
    }

    Timer {
        id: copyTimer
        interval: 1500
        onTriggered: docWizard.copiedTag = ""
    }

    Connections {
        target: docService
        function onEnginesChanged() {
            docWizard.envInfo = docService.inspectInstallOptions()
        }
        function onInstallingChanged() {
            if (docService.installing) {
                docWizard.installStatusText = (i18n.locale, i18n.tr("docs.wizardInstalling"))
                docWizard.installStatusOk = true
            }
        }
        function onInstallFinished(success, message) {
            docWizard.installStatusOk = success
            docWizard.installStatusText = message || ""
            docWizard.envInfo = docService.inspectInstallOptions()
        }
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 160; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100; easing.type: Easing.InQuad }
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
        spacing: 12

        // Header + Arch & Mirror Switch
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Rectangle {
                Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 10
                color: theme.accentSoftColor
                FaIcon { anchors.centerIn: parent; name: "magic"; size: 15; color: theme.accentTextColor }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        text: (i18n.locale, i18n.tr("docs.wizardTitle"))
                        color: theme.textColor
                        font.pixelSize: 16
                        font.weight: Font.Bold
                    }
                    Rectangle {
                        radius: 6
                        color: theme.subtleColor
                        border.width: 1; border.color: theme.borderColor
                        implicitWidth: archLbl.implicitWidth + 10
                        implicitHeight: 20
                        Label {
                            id: archLbl
                            anchors.centerIn: parent
                            text: (i18n.locale, i18n.tr("docs.wizardArch")) + ": " + String(docWizard.envInfo.arch || "x64").toUpperCase()
                            color: theme.mutedTextColor
                            font.pixelSize: 10
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        text: (i18n.locale, i18n.tr("docs.wizardChinaMirror"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                        opacity: docWizard.mirrorApplicable ? 1.0 : 0.4
                    }
                    AppSwitch {
                        enabled: docWizard.mirrorApplicable
                        opacity: enabled ? 1.0 : 0.4
                        checked: docWizard.useChinaMirror
                        onToggled: docWizard.useChinaMirror = checked
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("docs.wizardSubtitle"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: parent.width
                spacing: 12

                // Windows Office / WPS COM Card
                Card {
                    visible: String(docWizard.envInfo.platform || "") === "windows"
                    Layout.fillWidth: true
                    subtle: true
                    contentPadding: 14
                    contentSpacing: 9

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: (i18n.locale, i18n.tr("docs.wizardWinOfficeTitle"))
                            color: theme.textColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            radius: 6
                            color: docService.hasOfficeCom ? Qt.rgba(0.18, 0.72, 0.45, 0.16) : theme.surfaceColor
                            implicitWidth: winOffStat.implicitWidth + 10
                            implicitHeight: 20
                            Label {
                                id: winOffStat
                                anchors.centerIn: parent
                                text: docService.hasOfficeCom
                                      ? docService.officeComName
                                      : (i18n.locale, i18n.tr("docs.wizardNotInstalled"))
                                color: docService.hasOfficeCom ? "#2EB872" : theme.mutedTextColor
                                font.pixelSize: 11
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("docs.wizardWinOfficeDesc"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }

                    Flow {
                        visible: docService.hasOfficeCom
                        Layout.fillWidth: true
                        spacing: 10
                        Label {
                            text: (docWizard.envInfo.hasWordCom === true ? "● " : "○ ") + "Word / WPS"
                            color: docWizard.envInfo.hasWordCom === true ? "#2EB872" : theme.mutedTextColor
                            font.pixelSize: 11
                        }
                        Label {
                            text: (docWizard.envInfo.hasExcelCom === true ? "● " : "○ ") + "Excel / ET"
                            color: docWizard.envInfo.hasExcelCom === true ? "#2EB872" : theme.mutedTextColor
                            font.pixelSize: 11
                        }
                        Label {
                            text: (docWizard.envInfo.hasPptCom === true ? "● " : "○ ") + "PowerPoint / WPP"
                            color: docWizard.envInfo.hasPptCom === true ? "#2EB872" : theme.mutedTextColor
                            font.pixelSize: 11
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        PillButton {
                            iconName: "external-link-alt"
                            text: "WPS Office"
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docService.openUrl(String(docWizard.envInfo.wpsWinWebsite || ""))
                        }
                        PillButton {
                            iconName: "external-link-alt"
                            text: "Microsoft Office"
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docService.openUrl(String(docWizard.envInfo.msOfficeWebsite || ""))
                        }
                    }
                }

                // Wine Office / WPS Card (Linux)
                Card {
                    visible: String(docWizard.envInfo.platform || "") === "linux"
                    Layout.fillWidth: true
                    subtle: true
                    contentPadding: 14
                    contentSpacing: 9

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: (i18n.locale, i18n.tr("docs.wizardWineOfficeTitle"))
                            color: theme.textColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            radius: 6
                            color: docService.hasWineOffice ? Qt.rgba(0.18, 0.72, 0.45, 0.16) : theme.surfaceColor
                            implicitWidth: wineStat.implicitWidth + 10
                            implicitHeight: 20
                            Label {
                                id: wineStat
                                anchors.centerIn: parent
                                text: docService.hasWineOffice
                                      ? docService.wineOfficeName
                                      : (i18n.locale, i18n.tr("docs.wizardNotInstalled"))
                                color: docService.hasWineOffice ? "#2EB872" : theme.mutedTextColor
                                font.pixelSize: 11
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("docs.wizardWineOfficeDesc"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }

                    Flow {
                        visible: docService.hasWineOffice
                        Layout.fillWidth: true
                        spacing: 10
                        Label {
                            text: (docWizard.envInfo.hasWineWord === true ? "● " : "○ ") + "Word / WPS"
                            color: docWizard.envInfo.hasWineWord === true ? "#2EB872" : theme.mutedTextColor
                            font.pixelSize: 11
                        }
                        Label {
                            text: (docWizard.envInfo.hasWineExcel === true ? "● " : "○ ") + "Excel / ET"
                            color: docWizard.envInfo.hasWineExcel === true ? "#2EB872" : theme.mutedTextColor
                            font.pixelSize: 11
                        }
                        Label {
                            text: (docWizard.envInfo.hasWinePpt === true ? "● " : "○ ") + "PowerPoint / WPP"
                            color: docWizard.envInfo.hasWinePpt === true ? "#2EB872" : theme.mutedTextColor
                            font.pixelSize: 11
                        }
                    }

                    // WINEPREFIX Path Row
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            text: "WINEPREFIX"
                            color: theme.mutedTextColor
                            font.pixelSize: 11
                            Layout.preferredWidth: 74
                        }
                        AppTextField {
                            Layout.fillWidth: true
                            text: String(docWizard.envInfo.winePrefixManual || docService.winePrefix || "")
                            placeholderText: (i18n.locale, i18n.tr("docs.wizardWinePrefixPlaceholder"))
                            onEditingFinished: docService.setManualEnginePath("wine-prefix", text)
                        }
                        PillButton {
                            iconName: "folder-open"
                            text: (i18n.locale, i18n.tr("docs.wizardBrowsePath"))
                            verticalPadding: 5; horizontalPadding: 9
                            onClicked: {
                                const dir = sysfetch.openFolder("*", "WINEPREFIX")
                                if (dir && dir.length > 0) docService.setManualEnginePath("wine-prefix", dir)
                            }
                        }
                    }

                    // Optional Wine Binary Row
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            text: "Wine"
                            color: theme.mutedTextColor
                            font.pixelSize: 11
                            Layout.preferredWidth: 74
                        }
                        AppTextField {
                            Layout.fillWidth: true
                            text: String(docWizard.envInfo.wineBinManual || docWizard.envInfo.wineBin || "")
                            placeholderText: (i18n.locale, i18n.tr("docs.wizardWineBinPlaceholder"))
                            onEditingFinished: docService.setManualEnginePath("wine-bin", text)
                        }
                        PillButton {
                            iconName: "folder-open"
                            text: (i18n.locale, i18n.tr("docs.wizardBrowsePath"))
                            verticalPadding: 5; horizontalPadding: 9
                            onClicked: {
                                const p = sysfetch.openFile("*", "wine")
                                if (p && p.length > 0) docService.setManualEnginePath("wine-bin", p)
                            }
                        }
                    }
                }

                // Linux Native WPS Office Card
                Card {
                    visible: String(docWizard.envInfo.platform || "") === "linux"
                    Layout.fillWidth: true
                    subtle: true
                    contentPadding: 14
                    contentSpacing: 9

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: (i18n.locale, i18n.tr("docs.wizardLinuxWpsTitle"))
                            color: theme.textColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            radius: 6
                            color: docService.hasLinuxWps
                                   ? Qt.rgba(0.18, 0.72, 0.45, 0.16)
                                   : (docService.hasLinuxWpsBinary ? theme.accentSoftColor : theme.surfaceColor)
                            implicitWidth: linuxWpsStat.implicitWidth + 10
                            implicitHeight: 20
                            Label {
                                id: linuxWpsStat
                                anchors.centerIn: parent
                                text: docService.hasLinuxWps
                                      ? (i18n.locale, i18n.tr("docs.wizardInstalled"))
                                      : (docService.hasLinuxWpsBinary
                                         ? (i18n.locale, i18n.tr("docs.wizardNeedPyWpsRpc"))
                                         : (i18n.locale, i18n.tr("docs.wizardNotInstalled")))
                                color: docService.hasLinuxWps
                                       ? "#2EB872"
                                       : (docService.hasLinuxWpsBinary ? theme.accentTextColor : theme.mutedTextColor)
                                font.pixelSize: 11
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("docs.wizardLinuxWpsDesc"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        AppTextField {
                            Layout.fillWidth: true
                            text: String(docWizard.envInfo.linuxWpsManualPath || docService.linuxWpsPath || "")
                            placeholderText: (i18n.locale, i18n.tr("docs.wizardManualPathPlaceholder"))
                            onEditingFinished: docService.setManualEnginePath("linux-wps", text)
                        }
                        PillButton {
                            iconName: "folder-open"
                            text: (i18n.locale, i18n.tr("docs.wizardBrowsePath"))
                            verticalPadding: 5; horizontalPadding: 9
                            onClicked: {
                                const p = sysfetch.openFile("*", "wps")
                                if (p && p.length > 0) docService.setManualEnginePath("linux-wps", p)
                            }
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        PillButton {
                            visible: docService.hasLinuxWpsBinary && !docService.hasLinuxWps
                            primary: true
                            enabled: !docService.installing
                            iconName: "download"
                            text: docService.installing
                                  ? (i18n.locale, i18n.tr("docs.wizardInstalling"))
                                  : (i18n.locale, i18n.tr("docs.wizardInstallPyWpsRpc"))
                            verticalPadding: 5; horizontalPadding: 11
                            onClicked: docService.installEngine("pywpsrpc", docWizard.useChinaMirror)
                        }
                        PillButton {
                            visible: docService.hasLinuxWpsBinary && !docService.hasLinuxWps
                            iconName: "copy"
                            text: docWizard.copiedTag === "pywps"
                                  ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                                  : (i18n.locale, i18n.tr("docs.wizardCopyCmd"))
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docWizard.copyCmd("pywps", String(docWizard.useChinaMirror
                                                                         ? (docWizard.envInfo.pywpsrpcCmdMirror || "")
                                                                         : (docWizard.envInfo.pywpsrpcCmd || "")))
                        }
                        PillButton {
                            iconName: "external-link-alt"
                            text: (i18n.locale, i18n.tr("docs.wizardWebsite"))
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docService.openUrl(String(docWizard.envInfo.wpsLinuxWebsite || ""))
                        }
                    }
                }

                // LibreOffice Card
                Card {
                    Layout.fillWidth: true
                    subtle: true
                    contentPadding: 14
                    contentSpacing: 9

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: "LibreOffice"
                            color: theme.textColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            radius: 6
                            color: docService.hasLibreOffice ? Qt.rgba(0.18, 0.72, 0.45, 0.16) : theme.surfaceColor
                            implicitWidth: loStat.implicitWidth + 10
                            implicitHeight: 20
                            Label {
                                id: loStat
                                anchors.centerIn: parent
                                text: docService.hasLibreOffice
                                      ? (i18n.locale, i18n.tr("docs.wizardInstalled"))
                                      : (i18n.locale, i18n.tr("docs.wizardNotInstalled"))
                                color: docService.hasLibreOffice ? "#2EB872" : theme.mutedTextColor
                                font.pixelSize: 11
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: (i18n.locale, i18n.tr("docs.wizardDiskEst")) + ": " + String(docWizard.envInfo.libreOfficeDiskEst || "~600–800 MB")
                            color: theme.mutedTextColor
                            font.pixelSize: 11
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("docs.wizardLibreDesc"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }

                    // Manual Path / Detected Path Row
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        AppTextField {
                            Layout.fillWidth: true
                            text: String(docWizard.envInfo.libreOfficeManualPath || docService.libreOfficePath || "")
                            placeholderText: (i18n.locale, i18n.tr("docs.wizardManualPathPlaceholder"))
                            onEditingFinished: docService.setManualEnginePath("libreoffice", text)
                        }
                        PillButton {
                            iconName: "folder-open"
                            text: (i18n.locale, i18n.tr("docs.wizardBrowsePath"))
                            verticalPadding: 5; horizontalPadding: 9
                            onClicked: {
                                const p = sysfetch.openFile("*", "soffice / LibreOffice")
                                if (p && p.length > 0) docService.setManualEnginePath("libreoffice", p)
                            }
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        PillButton {
                            visible: docWizard.envInfo.canAutoInstall === true && String(docWizard.envInfo.libreOfficeCmd || "").length > 0
                            primary: !docService.hasLibreOffice
                            enabled: !docService.installing && !docService.hasLibreOffice
                            iconName: "download"
                            text: docService.installing
                                  ? (i18n.locale, i18n.tr("docs.wizardInstalling"))
                                  : (i18n.locale, i18n.tr("docs.wizardInstallBtn"))
                            verticalPadding: 5; horizontalPadding: 11
                            onClicked: docService.installEngine("libreoffice")
                        }
                        PillButton {
                            visible: docWizard.envInfo.canBinaryInstallLibreOffice === true
                            enabled: !docService.installing && !docService.hasLibreOffice
                            iconName: "archive"
                            text: (i18n.locale, i18n.tr("docs.wizardBinaryInstall"))
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docService.installBinaryEngine("libreoffice", docWizard.useChinaMirror)
                        }
                        PillButton {
                            visible: String(docWizard.envInfo.libreOfficeCmd || "").length > 0
                            iconName: "copy"
                            text: docWizard.copiedTag === "lo"
                                  ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                                  : (i18n.locale, i18n.tr("docs.wizardCopyCmd"))
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docWizard.copyCmd("lo", String(docWizard.envInfo.libreOfficeCmd || ""))
                        }
                        PillButton {
                            iconName: "external-link-alt"
                            text: (i18n.locale, i18n.tr("docs.wizardWebsite"))
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docService.openUrl(String(docWizard.envInfo.libreOfficeWebsite || ""))
                        }
                    }
                }

                // Pandoc Card
                Card {
                    Layout.fillWidth: true
                    subtle: true
                    contentPadding: 14
                    contentSpacing: 9

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: "Pandoc"
                            color: theme.textColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            radius: 6
                            color: docService.hasPandoc ? Qt.rgba(0.18, 0.72, 0.45, 0.16) : theme.surfaceColor
                            implicitWidth: pdStat.implicitWidth + 10
                            implicitHeight: 20
                            Label {
                                id: pdStat
                                anchors.centerIn: parent
                                text: docService.hasPandoc
                                      ? (i18n.locale, i18n.tr("docs.wizardInstalled"))
                                      : (i18n.locale, i18n.tr("docs.wizardNotInstalled"))
                                color: docService.hasPandoc ? "#2EB872" : theme.mutedTextColor
                                font.pixelSize: 11
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: (i18n.locale, i18n.tr("docs.wizardDiskEst")) + ": " + String(docWizard.envInfo.pandocDiskEst || "~100–150 MB")
                            color: theme.mutedTextColor
                            font.pixelSize: 11
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("docs.wizardPandocDesc"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        AppTextField {
                            Layout.fillWidth: true
                            text: String(docWizard.envInfo.pandocManualPath || docService.pandocPath || "")
                            placeholderText: (i18n.locale, i18n.tr("docs.wizardManualPathPlaceholder"))
                            onEditingFinished: docService.setManualEnginePath("pandoc", text)
                        }
                        PillButton {
                            iconName: "folder-open"
                            text: (i18n.locale, i18n.tr("docs.wizardBrowsePath"))
                            verticalPadding: 5; horizontalPadding: 9
                            onClicked: {
                                const p = sysfetch.openFile("*", "Pandoc")
                                if (p && p.length > 0) docService.setManualEnginePath("pandoc", p)
                            }
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        PillButton {
                            visible: docWizard.envInfo.canAutoInstall === true && String(docWizard.envInfo.pandocCmd || "").length > 0
                            primary: !docService.hasPandoc
                            enabled: !docService.installing && !docService.hasPandoc
                            iconName: "download"
                            text: docService.installing
                                  ? (i18n.locale, i18n.tr("docs.wizardInstalling"))
                                  : (i18n.locale, i18n.tr("docs.wizardInstallBtn"))
                            verticalPadding: 5; horizontalPadding: 11
                            onClicked: docService.installEngine("pandoc")
                        }
                        PillButton {
                            visible: docWizard.envInfo.canBinaryInstallPandoc === true
                            primary: !docService.hasPandoc && docWizard.envInfo.canAutoInstall !== true
                            enabled: !docService.installing && !docService.hasPandoc
                            iconName: "archive"
                            text: (i18n.locale, i18n.tr("docs.wizardBinaryInstall"))
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docService.installBinaryEngine("pandoc", docWizard.useChinaMirror)
                        }
                        PillButton {
                            visible: String(docWizard.envInfo.pandocCmd || "").length > 0
                            iconName: "copy"
                            text: docWizard.copiedTag === "pd"
                                  ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                                  : (i18n.locale, i18n.tr("docs.wizardCopyCmd"))
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docWizard.copyCmd("pd", String(docWizard.envInfo.pandocCmd || ""))
                        }
                        PillButton {
                            iconName: "external-link-alt"
                            text: (i18n.locale, i18n.tr("docs.wizardWebsite"))
                            verticalPadding: 5; horizontalPadding: 10
                            onClicked: docService.openUrl(String(docWizard.envInfo.pandocWebsite || ""))
                        }
                    }
                }
            }
        }

        // Pinned Live Install Log (always visible without scrolling!)
        ColumnLayout {
            visible: docService.installLog.length > 0 || docWizard.installStatusText.length > 0
            Layout.fillWidth: true
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: (i18n.locale, i18n.tr("docs.wizardLog"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }
                Label {
                    visible: docWizard.installStatusText.length > 0
                    Layout.fillWidth: true
                    text: docWizard.installStatusText
                    color: docService.installing
                           ? theme.accentTextColor
                           : (docWizard.installStatusOk ? "#2EB872" : "#E55353")
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
                Item { Layout.fillWidth: true; visible: docWizard.installStatusText.length === 0 }
                PillButton {
                    visible: !docService.installing && docService.installLog.length > 0
                    text: (i18n.locale, i18n.tr("batch.clear"))
                    verticalPadding: 2; horizontalPadding: 8
                    onClicked: {
                        docService.clearInstallLog()
                        docWizard.installStatusText = ""
                    }
                }
            }
            Rectangle {
                visible: docService.installLog.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 115
                radius: 8
                color: theme.subtleColor
                border.width: 1
                border.color: theme.borderColor
                clip: true

                Flickable {
                    id: logFlick
                    anchors.fill: parent
                    anchors.margins: 8
                    contentWidth: width
                    contentHeight: logText.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    onContentHeightChanged: {
                        if (contentHeight > height) contentY = contentHeight - height
                    }
                    Text {
                        id: logText
                        width: parent.width
                        text: docService.installLog
                        color: theme.mutedTextColor
                        font.family: "monospace"
                        font.pixelSize: 11
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }
        }

        // Footer
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PillButton {
                iconName: "sync-alt"
                enabled: !docService.installing
                text: (i18n.locale, i18n.tr("docs.wizardRescan"))
                onClicked: {
                    docService.detectEngines()
                    docWizard.envInfo = docService.inspectInstallOptions()
                }
            }
            Item { Layout.fillWidth: true }
            PillButton {
                primary: true
                enabled: !docService.installing
                text: (i18n.locale, i18n.tr("docs.wizardClose"))
                horizontalPadding: 18
                onClicked: docWizard.close()
            }
        }
    }
}
