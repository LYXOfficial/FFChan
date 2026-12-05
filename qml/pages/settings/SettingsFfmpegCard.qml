import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

SettingsCard {
    id: card

    property var page: null
    required property var downloadDialog

    readonly property alias pathField: ffmpegField

    title: (i18n.locale, i18n.tr("settings.ffmpegTitle"))
    description: (i18n.locale, i18n.tr("settings.ffmpegDesc"))
    statusText: card.page.ffmpegValid
                ? (i18n.locale, i18n.tr("settings.statusReady"))
                : (i18n.locale, i18n.tr("settings.statusMissing"))
    statusTone: card.page.ffmpegValid ? "ok" : "danger"

    actions: [
        SettingsButton {
            visible: Qt.platform.os === "windows" || linuxFFmpegSetup.supported
            iconName: "download"
            text: (i18n.locale, i18n.tr("ffmpegDownload.openButton"))
            onClicked: card.downloadDialog.openDialog(card.downloadDialog.sourceId)
        }
    ]

    SettingsStack {
        title: (i18n.locale, i18n.tr("settings.ffmpegBinary"))

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            AppTextField {
                id: ffmpegField
                Layout.fillWidth: true
                text: card.page.currentFFmpegPath
                onEditingFinished: card.page.applyFfmpegPath(text)
            }

            SettingsButton {
                iconName: "folder-open"
                text: (i18n.locale, i18n.tr("common.browse"))
                onClicked: {
                    const chosen = sysfetch.openFile("*", (i18n.locale, i18n.tr("wizard.ffmpegPath.browse")))
                    if (chosen && chosen.length > 0)
                        card.page.applyFfmpegPath(chosen)
                }
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8
            visible: card.page.scannedPaths.length > 0

            Repeater {
                model: card.page.scannedPaths
                delegate: SettingsButton {
                    text: modelData
                    active: card.page.currentFFmpegPath === modelData
                    onClicked: card.page.applyFfmpegPath(modelData)
                }
            }
        }
    }

    SettingsRow {
        visible: ffmpeg.bundledFfmpegAvailable
        title: (i18n.locale, i18n.tr("settings.useBundledFfmpeg"))
        description: ffmpeg.bundledFfmpegPath

        AppSwitch {
            checked: settings.get("ffmpeg/use-bundled", "true") !== "false"
            onToggled: {
                settings.set("ffmpeg/use-bundled", checked ? "true" : "false")
                ffmpeg.refreshVersion()
                card.page.currentFFmpegPath = ffmpeg.ffmpegPath()
                card.page.ffmpegValid = sysfetch.verifyFFmpeg(card.page.currentFFmpegPath)
                ffmpegField.text = card.page.currentFFmpegPath
            }
        }
    }

    SettingsRow {
        visible: Qt.platform.os === "windows"
        title: (i18n.locale, i18n.tr("ffmpegSource.label"))
        controlWidth: 220

        AppComboBox {
            id: settingsInstallSourceBox
            Layout.fillWidth: true
            model: card.downloadDialog.platformSources
            textRole: "label"
            currentIndex: {
                const sources = card.downloadDialog.platformSources
                for (let i = 0; i < sources.length; i++) {
                    if (sources[i].id === card.downloadDialog.sourceId) return i
                }
                return 0
            }
            onActivated: (idx) => {
                const sources = card.downloadDialog.platformSources
                if (idx >= 0 && idx < sources.length)
                    card.downloadDialog.sourceId = sources[idx].id
            }
        }
    }
}
