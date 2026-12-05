import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

ColumnLayout {
    required property var page

    spacing: 12

    Label {
        text: (i18n.locale, i18n.tr("linuxWizard.step.install"))
        color: theme.textColor
        font.pixelSize: 14
        font.weight: Font.DemiBold
    }

    // Package manager installation card
    Card {
        Layout.fillWidth: true
        subtle: true
        contentPadding: 14
        contentSpacing: 10
        visible: (page.envInfo.installCommand || "").length > 0

        Label {
            text: (i18n.locale, i18n.tr("linuxWizard.pkgInstallTitle"))
            color: theme.textColor
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: cmdLabel.implicitHeight + 14
            radius: 8
            color: theme.canvasColor
            border.width: 1
            border.color: theme.borderColor

            Label {
                id: cmdLabel
                anchors.fill: parent
                anchors.margins: 7
                text: page.envInfo.installCommand || ""
                color: theme.textColor
                font.family: "monospace"
                font.pixelSize: 12
                wrapMode: Text.WrapAnywhere
            }
        }

        Label {
            visible: (page.envInfo.extraNote || "") === "rpmfusion"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("linuxWizard.rpmfusionHint"))
            color: "#E59400"
            font.pixelSize: 11
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                text: (i18n.locale, i18n.tr("ffmpeg.wizardDiskEst"))
                      + " · " + String(page.envInfo.arch || "x64").toUpperCase()
                color: theme.mutedTextColor
                font.pixelSize: 11
            }
            Item { Layout.fillWidth: true }
            Label {
                text: (i18n.locale, i18n.tr("docs.wizardChinaMirror"))
                color: theme.mutedTextColor
                font.pixelSize: 11
                opacity: page.envInfo.canDirectInstall !== true ? 1.0 : 0.4
            }
            AppSwitch {
                enabled: page.envInfo.canDirectInstall !== true
                opacity: enabled ? 1.0 : 0.4
                checked: page.useChinaMirror
                onToggled: page.useChinaMirror = checked
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8

            PillButton {
                primary: true
                visible: page.envInfo.canDirectInstall === true
                enabled: !linuxFFmpegSetup.installing
                iconName: "download"
                text: linuxFFmpegSetup.installing
                      ? (i18n.locale, i18n.tr("linuxWizard.installing"))
                      : (i18n.locale, i18n.tr("linuxWizard.installNow"))
                verticalPadding: 5
                horizontalPadding: 12
                onClicked: linuxFFmpegSetup.startPackageInstall()
            }

            PillButton {
                primary: page.envInfo.canDirectInstall !== true
                visible: page.envInfo.canBinaryInstall === true
                enabled: !linuxFFmpegSetup.installing
                iconName: "archive"
                text: (i18n.locale, i18n.tr("ffmpeg.wizardBinaryInstall"))
                verticalPadding: 5
                horizontalPadding: 12
                onClicked: linuxFFmpegSetup.startBinaryInstall(page.useChinaMirror)
            }

            PillButton {
                visible: (page.envInfo.terminalName || "").length > 0
                enabled: !linuxFFmpegSetup.installing
                iconName: "terminal"
                text: (i18n.locale, i18n.tr("linuxWizard.runInTerminal"))
                verticalPadding: 5
                horizontalPadding: 12
                onClicked: linuxFFmpegSetup.openInstallInTerminal()
            }

            PillButton {
                iconName: page.copiedTag === "install" ? "check" : "copy"
                text: page.copiedTag === "install"
                      ? (i18n.locale, i18n.tr("linuxWizard.copied"))
                      : (i18n.locale, i18n.tr("linuxWizard.copyCmd"))
                verticalPadding: 5
                horizontalPadding: 12
                onClicked: page.copyCommand("install", page.envInfo.installCommand)
            }

            PillButton {
                visible: linuxFFmpegSetup.installing
                iconName: "stop"
                text: (i18n.locale, i18n.tr("common.cancel"))
                verticalPadding: 5
                horizontalPadding: 12
                onClicked: linuxFFmpegSetup.cancelInstall()
            }
        }

        // Live install output log
        Rectangle {
            visible: linuxFFmpegSetup.installing || linuxFFmpegSetup.installLog.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 110
            radius: 8
            color: theme.canvasColor
            border.width: 1
            border.color: linuxFFmpegSetup.installStatus === "error"
                          ? "#E54D42"
                          : (linuxFFmpegSetup.installStatus === "done" ? "#2EB872" : theme.borderColor)

            ScrollView {
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                TextArea {
                    id: installLogArea
                    objectName: "linuxInstallLogView"
                    readOnly: true
                    text: linuxFFmpegSetup.installLog
                    color: theme.mutedTextColor
                    font.family: "monospace"
                    font.pixelSize: 11
                    wrapMode: TextEdit.WrapAnywhere
                    background: null
                    padding: 2

                    TextContextMenuArea {
                        editor: installLogArea
                        contextMenu: installLogMenu
                    }

                    AppContextMenu {
                        id: installLogMenu
                        editor: installLogArea
                    }
                }
            }
        }
    }

    // Manual path & candidate scan
    Card {
        Layout.fillWidth: true
        subtle: true
        contentPadding: 14
        contentSpacing: 10

        RowLayout {
            Layout.fillWidth: true
            Label {
                text: (i18n.locale, i18n.tr("wizard.ffmpegPath"))
                color: theme.textColor
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            Label {
                text: page.envInfo.ffmpegValid
                      ? (i18n.locale, i18n.tr("home.ffmpegReady"))
                      : (i18n.locale, i18n.tr("wizard.ffmpegPath.invalidFFmpeg"))
                color: page.envInfo.ffmpegValid ? "#2EB872" : "#E54D42"
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            AppTextField {
                Layout.fillWidth: true
                text: page.selectedPath
                placeholderText: "/usr/bin/ffmpeg"
                onTextEdited: {
                    page.selectedPath = text
                    page.refreshEnv()
                }
            }
            PillButton {
                iconName: "folder-open"
                text: (i18n.locale, i18n.tr("common.browse"))
                onClicked: {
                    const p = sysfetch.openFile("ffmpeg*", (i18n.locale, i18n.tr("wizard.ffmpegPath.browse")))
                    if (p && p.length > 0) {
                        page.selectedPath = p
                        page.refreshEnv()
                    }
                }
            }
            PillButton {
                iconName: "sync"
                text: (i18n.locale, i18n.tr("wizard.rescan"))
                onClicked: page.refreshEnv()
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 6
            visible: (page.envInfo.scannedPaths || []).length > 0
            Repeater {
                model: page.envInfo.scannedPaths || []
                delegate: PillButton {
                    text: modelData
                    active: page.selectedPath === modelData
                    verticalPadding: 4
                    horizontalPadding: 10
                    onClicked: {
                        page.selectedPath = modelData
                        page.refreshEnv()
                    }
                }
            }
        }
    }
}
