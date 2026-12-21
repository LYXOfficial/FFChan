import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "docengine"

Popup {
    id: docWizard

    property var envInfo: ({})
    property string copiedTag: ""
    property bool useChinaMirror: i18n.locale === "zh_CN"
    property string pandocSourceId: i18n.locale === "zh_CN" ? "lzu" : "github"
    readonly property var pandocSources: [
        { id: "lzu",     label: (i18n.locale, i18n.tr("docs.pandocSourceLzu")) },
        { id: "ghproxy", label: (i18n.locale, i18n.tr("ffmpegSource.ghproxy")) },
        { id: "ghfast",  label: (i18n.locale, i18n.tr("ffmpegSource.ghfast")) },
        { id: "github",  label: (i18n.locale, i18n.tr("docs.pandocSourceGithub")) }
    ]
    readonly property bool mirrorApplicable: docWizard.envInfo.canAutoInstall !== true
                                             || docWizard.envInfo.canBinaryInstallPandoc === true
                                             || (docService.hasLinuxWpsBinary && !docService.hasLinuxWps)
                                             || String(docWizard.envInfo.libreOfficeWebsite || "").length > 0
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
                        checked: docWizard.useChinaMirror
                        onToggled: {
                            docWizard.useChinaMirror = checked
                            docWizard.pandocSourceId = checked ? "lzu" : "github"
                        }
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

                // macOS: every engine comes from Homebrew / the DMG / the App
                // Store, so the Linux and Windows engine cards do not apply.
                MacInstallCard {
                    Layout.fillWidth: true
                    visible: Qt.platform.os === "osx"
                    showMedia: false
                }

                DocEngineOfficeCards {
                    Layout.fillWidth: true
                    visible: Qt.platform.os !== "osx"
                    page: docWizard
                }

                DocEngineNativeCards {
                    Layout.fillWidth: true
                    visible: Qt.platform.os !== "osx"
                    page: docWizard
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
                visible: docService.installing
                iconName: "times"
                text: (i18n.locale, i18n.tr("ffmpegDownload.cancel"))
                horizontalPadding: 14
                onClicked: docService.cancelInstall()
            }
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
