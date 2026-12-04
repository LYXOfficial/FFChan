import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Card {
    property var page: null
    required property var ffmpegWizard
    required property var downloadDialog

    readonly property alias pathField: ffmpegField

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
            text: page.ffmpegValid
                  ? (i18n.locale, i18n.tr("home.ffmpegReady"))
                  : (i18n.locale, i18n.tr("wizard.ffmpegPath.invalidFFmpeg"))
            color: page.ffmpegValid ? "#2EB872" : "#E54D42"
            font.pixelSize: 12
            font.weight: Font.Medium
        }

        PillButton {
            visible: Qt.platform.os === "linux" && linuxFFmpegSetup.supported
            iconName: "magic"
            text: (i18n.locale, i18n.tr("linuxWizard.openButton"))
            verticalPadding: 4
            horizontalPadding: 10
            onClicked: ffmpegWizard.openWizard(page.currentFFmpegPath)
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
            model: downloadDialog.platformSources
            textRole: "label"
            currentIndex: {
                const sources = downloadDialog.platformSources
                for (let i = 0; i < sources.length; i++) {
                    if (sources[i].id === downloadDialog.sourceId) return i
                }
                return 0
            }
            onActivated: (idx) => {
                if (idx >= 0 && idx < model.length) {
                    downloadDialog.sourceId = model[idx].id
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
                downloadDialog.openDialog(entry ? entry.id : "")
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
                page.currentFFmpegPath = ffmpeg.ffmpegPath()
                page.ffmpegValid = sysfetch.verifyFFmpeg(page.currentFFmpegPath)
                ffmpegField.text = page.currentFFmpegPath
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        AppTextField {
            id: ffmpegField
            Layout.fillWidth: true
            text: page.currentFFmpegPath
            onEditingFinished: page.applyFfmpegPath(text)
        }

        PillButton {
            iconName: "folder-open"
            text: (i18n.locale, i18n.tr("common.browse"))
            onClicked: {
                const chosen = sysfetch.openFile("*", (i18n.locale, i18n.tr("wizard.ffmpegPath.browse")))
                if (chosen && chosen.length > 0) {
                    page.applyFfmpegPath(chosen)
                }
            }
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 8
        visible: page.scannedPaths.length > 0

        Repeater {
            model: page.scannedPaths
            delegate: PillButton {
                text: modelData
                active: page.currentFFmpegPath === modelData
                verticalPadding: 5
                horizontalPadding: 10
                onClicked: page.applyFfmpegPath(modelData)
            }
        }
    }
}
