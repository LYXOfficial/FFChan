import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// macOS install card shared by the existing install dialogs (the FFmpeg
// download dialog and the document-engine dialog). On macOS it replaces the
// Linux / Windows package-manager tracks: Homebrew itself, the static
// FFmpeg/Pandoc bundles, and the LibreOffice options.
Card {
    id: macCard

    property bool showMedia: true
    property bool showEngines: true
    property var env: ({})

    function refresh() {
        env = linuxFFmpegSetup.macEnvironment()
    }

    function runAction(id) {
        if (id === "brew")
            linuxFFmpegSetup.macInstallHomebrew()
        else if (id === "libreoffice")
            linuxFFmpegSetup.macInstallLibreOffice()
        else
            linuxFFmpegSetup.macInstallBinary(id)
    }

    Component.onCompleted: refresh()

    Connections {
        target: linuxFFmpegSetup
        function onInstallFinished() {
            macCard.refresh()
            ffmpeg.refreshVersion()
            docService.detectEngines()
        }
    }
    Connections {
        target: docService
        function onEnginesChanged() { macCard.refresh() }
    }

    subtle: true
    contentPadding: 14
    contentSpacing: 8

    Label {
        Layout.fillWidth: true
        text: (i18n.locale, i18n.tr("macSetup.title"))
        color: theme.textColor
        font.pixelSize: 13
        font.weight: Font.DemiBold
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("macSetup.intro"))
        color: theme.mutedTextColor
        font.pixelSize: 11
    }

    Repeater {
        model: [
            { id: "brew", title: "Homebrew", ready: macCard.env.hasBrew === true,
              detail: macCard.env.brewVersion || "", btn: "macSetup.installBrew",
              hint: "macSetup.brewHint", visible: true },
            { id: "ffmpeg", title: "FFmpeg", ready: macCard.env.hasFfmpeg === true,
              detail: macCard.env.ffmpegVersion || "", btn: "macSetup.installFfmpeg",
              hint: "macSetup.ffmpegHint", visible: macCard.showMedia,
              cmd: macCard.env.ffmpegCommand || "", path: macCard.env.ffmpegBundlePath || "" },
            { id: "pandoc", title: "Pandoc", ready: macCard.env.hasPandoc === true,
              detail: macCard.env.pandocVersion || "", btn: "macSetup.installPandoc",
              hint: "macSetup.pandocHint", visible: macCard.showEngines,
              cmd: macCard.env.pandocCommand || "", path: macCard.env.pandocBundlePath || "" },
            { id: "libreoffice", title: "LibreOffice", ready: macCard.env.hasLibreOffice === true,
              detail: macCard.env.libreOfficePath || "", btn: "",
              hint: "macSetup.libreOfficeHint", visible: macCard.showEngines,
              cmd: macCard.env.libreOfficeCommand || "", path: "" }
        ]

        delegate: ColumnLayout {
            required property var modelData

            Layout.fillWidth: true
            visible: modelData.visible === true
            spacing: 4

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: modelData.title
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    text: modelData.ready
                          ? (i18n.locale, i18n.tr("macSetup.ready"))
                          : (i18n.locale, i18n.tr("macSetup.missing"))
                    color: modelData.ready ? "#2EB872" : theme.mutedTextColor
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
                PillButton {
                    visible: !modelData.ready && modelData.btn.length > 0
                    iconName: "download"
                    text: (i18n.locale, i18n.tr(modelData.btn))
                    enabled: !linuxFFmpegSetup.installing
                    verticalPadding: 3
                    horizontalPadding: 9
                    onClicked: macCard.runAction(modelData.id)
                }
                // LibreOffice has three sources, so it gets the buttons inline.
                RowLayout {
                    visible: modelData.id === "libreoffice" && !modelData.ready
                    spacing: 6
                    PillButton {
                        visible: macCard.env.hasBrew === true
                        iconName: "terminal"
                        text: (i18n.locale, i18n.tr("macSetup.brewInstall"))
                        verticalPadding: 3
                        horizontalPadding: 9
                        onClicked: linuxFFmpegSetup.macInstallLibreOffice()
                    }
                    PillButton {
                        iconName: "external-link-alt"
                        text: (i18n.locale, i18n.tr("macSetup.dmg"))
                        verticalPadding: 3
                        horizontalPadding: 9
                        onClicked: linuxFFmpegSetup.macOpenLibreOfficeDownloadPage()
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: modelData.detail.length > 0
                text: modelData.detail
                color: theme.mutedTextColor
                font.pixelSize: 10
                elide: Text.ElideMiddle
            }
            // Same information density as the Linux / Windows dialogs: the
            // command that would run and where the bundle is unpacked.
            RowLayout {
                Layout.fillWidth: true
                visible: !modelData.ready && (modelData.cmd || "").length > 0
                spacing: 6

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: cmdText.implicitHeight + 12
                    radius: 7
                    color: theme.canvasColor
                    border.width: 1
                    border.color: theme.borderColor

                    Label {
                        id: cmdText
                        anchors.fill: parent
                        anchors.margins: 6
                        text: modelData.cmd || ""
                        color: theme.textColor
                        font.family: "monospace"
                        font.pixelSize: 10
                        wrapMode: Text.WrapAnywhere
                    }
                }
                PillButton {
                    iconName: "copy"
                    text: (i18n.locale, i18n.tr("linuxWizard.copyCmd"))
                    verticalPadding: 3
                    horizontalPadding: 8
                    onClicked: linuxFFmpegSetup.copyToClipboard(modelData.cmd || "")
                }
                PillButton {
                    iconName: "terminal"
                    text: (i18n.locale, i18n.tr("linuxWizard.runInTerminal"))
                    verticalPadding: 3
                    horizontalPadding: 8
                    onClicked: linuxFFmpegSetup.macRunCommand(modelData.cmd || "")
                }
            }
            Label {
                Layout.fillWidth: true
                visible: !modelData.ready && (modelData.path || "").length > 0
                text: (i18n.locale, i18n.tr("macSetup.target")) + ": " + (modelData.path || "")
                color: theme.mutedTextColor
                font.pixelSize: 10
                elide: Text.ElideMiddle
            }
            Label {
                Layout.fillWidth: true
                visible: !modelData.ready
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr(modelData.hint))
                color: theme.mutedTextColor
                font.pixelSize: 10
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true

        Label {
            Layout.fillWidth: true
            text: linuxFFmpegSetup.installing
                  ? linuxFFmpegSetup.installStatus
                  : (i18n.locale, i18n.tr("macSetup.rescanHint"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            elide: Text.ElideRight
        }
        PillButton {
            iconName: "sync-alt"
            text: (i18n.locale, i18n.tr("docs.wizardRescan"))
            verticalPadding: 3
            horizontalPadding: 9
            onClicked: macCard.refresh()
        }
    }
}
