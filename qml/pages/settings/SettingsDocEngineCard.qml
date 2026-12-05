import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

SettingsCard {
    id: card

    signal installRequested()

    title: (i18n.locale, i18n.tr("docs.engines"))
    description: (i18n.locale, i18n.tr("settings.docEnginesDesc"))

    actions: [
        SettingsButton {
            iconName: "sync-alt"
            text: (i18n.locale, i18n.tr("docs.wizardRescan"))
            onClicked: docService.detectEngines()
        },
        SettingsButton {
            iconName: "magic"
            text: (i18n.locale, i18n.tr("docs.installEngines"))
            onClicked: card.installRequested()
        }
    ]

    readonly property var priorityOptions: {
        const isWin = Qt.platform.os === "windows"
        let list = [
            { id: "auto", label: (i18n.locale, i18n.tr("docs.prioAuto")) }
        ]
        if (isWin) {
            list.push({ id: "office", label: (i18n.locale, i18n.tr("docs.prioOffice")) })
        } else {
            list.push({ id: "linux-wps", label: (i18n.locale, i18n.tr("docs.prioLinuxWps")) })
            list.push({ id: "wine-office", label: (i18n.locale, i18n.tr("docs.prioWineOffice")) })
        }
        list.push({ id: "libreoffice", label: (i18n.locale, i18n.tr("docs.prioLibre")) })
        list.push({ id: "pandoc", label: (i18n.locale, i18n.tr("docs.prioPandoc")) })
        list.push({ id: "native", label: (i18n.locale, i18n.tr("docs.prioNative")) })
        return list
    }

    SettingsStack {
        title: (i18n.locale, i18n.tr("settings.engineStatus"))

        Flow {
            Layout.fillWidth: true
            spacing: 8

            SettingsChip {
                text: (i18n.locale, i18n.tr("docs.engineBuiltin"))
                tone: "ok"
            }
            SettingsChip {
                visible: docService.hasOfficeCom
                text: docService.officeComName
                tone: "ok"
            }
            SettingsChip {
                visible: docService.hasWineOffice
                text: docService.wineOfficeName
                tone: "ok"
            }
            SettingsChip {
                visible: docService.hasLinuxWps || docService.hasLinuxWpsBinary
                text: docService.hasLinuxWps ? "Linux WPS" : "Linux WPS (pywpsrpc)"
                tone: docService.hasLinuxWps ? "ok" : "muted"
            }
            SettingsChip {
                text: (i18n.locale, i18n.tr("docs.enginePdfRender"))
                tone: docService.hasPdfRender ? "ok" : "muted"
            }
            SettingsChip {
                text: "Pandoc"
                tone: docService.hasPandoc ? "ok" : "muted"
            }
            SettingsChip {
                text: "LibreOffice" + (docService.hasLibreOffice
                                      ? ""
                                      : " · " + (i18n.locale, i18n.tr("docs.engineOptional")))
                tone: docService.hasLibreOffice ? "ok" : "muted"
            }
        }
    }

    SettingsRow {
        title: (i18n.locale, i18n.tr("docs.enginePriority"))
        helpText: (i18n.locale, i18n.tr("settings.help.enginePriority"))
        controlWidth: 220

        AppComboBox {
            Layout.fillWidth: true
            model: card.priorityOptions
            textRole: "label"
            currentIndex: {
                const p = docService.enginePriority
                for (let i = 0; i < card.priorityOptions.length; i++) {
                    if (card.priorityOptions[i].id === p) return i
                }
                return 0
            }
            onActivated: (idx) => {
                if (idx >= 0 && idx < card.priorityOptions.length)
                    docService.enginePriority = card.priorityOptions[idx].id
            }
        }
    }
}
