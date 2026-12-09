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
        // Linux WPS / Wine Office are Linux-only engines; macOS has neither, so
        // the list there is LibreOffice / Pandoc / built-in only.
        const isLinux = Qt.platform.os === "linux"
        let list = [
            { id: "auto", label: (i18n.locale, i18n.tr("docs.prioAuto")) }
        ]
        if (isWin) {
            list.push({ id: "office", label: (i18n.locale, i18n.tr("docs.prioOffice")) })
        } else if (isLinux) {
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
        helpText: (i18n.locale, i18n.tr("settings.help.engineStatus"))

        Flow {
            Layout.fillWidth: true
            spacing: 8

            SettingsChip {
                text: (i18n.locale, i18n.tr("docs.engineBuiltin"))
                tone: "ok"
            }
            // Always visible (grey when inactive) so nobody has to open the
            // wizard to learn that an engine is missing or half-broken.
            SettingsChip {
                visible: Qt.platform.os === "windows"
                text: docService.hasOfficeCom
                      ? docService.officeComName
                      : (i18n.locale, i18n.tr("docs.engineOfficeCom")) + " · "
                        + (i18n.locale, i18n.tr("docs.engineNotInstalled"))
                tone: docService.hasOfficeCom ? "ok" : "muted"
            }
            SettingsChip {
                visible: Qt.platform.os === "linux"
                text: docService.hasLinuxWps
                      ? "Linux WPS"
                      : (docService.hasLinuxWpsBinary
                         ? "Linux WPS · " + (i18n.locale, i18n.tr("docs.engineNoPyWpsRpc"))
                         : (i18n.locale, i18n.tr("docs.engineLinuxWps")) + " · "
                           + (i18n.locale, i18n.tr("docs.engineNotInstalled")))
                tone: docService.hasLinuxWps ? "ok" : "muted"
            }
            SettingsChip {
                visible: Qt.platform.os === "linux"
                text: docService.wineOfficeInstalled
                      ? (docService.wineOfficeName
                         + (docService.wineOfficeComRegistered
                            ? ""
                            : " · " + (i18n.locale, i18n.tr("docs.engineNotRegistered"))))
                      : (i18n.locale, i18n.tr("docs.engineWineOffice")) + " · "
                        + (i18n.locale, i18n.tr("docs.engineNotInstalled"))
                tone: (docService.wineOfficeInstalled && docService.wineOfficeComRegistered) ? "ok" : "muted"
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

    SettingsRow {
        title: (i18n.locale, i18n.tr("docs.conversionTimeout"))
        helpText: (i18n.locale, i18n.tr("settings.help.conversionTimeout"))
        controlWidth: 220

        AppSpinBox {
            Layout.fillWidth: true
            // 0 = auto (size-scaled), 30 s per click; the centre is typeable.
            from: 0
            to: 3600
            stepSize: 30
            suffix: value === 0 ? (i18n.locale, i18n.tr("docs.timeoutAuto"))
                                 : (i18n.locale, i18n.tr("docs.timeoutSeconds"))
            value: docService.conversionTimeoutSec
            onValueModified: (v) => docService.conversionTimeoutSec = v
        }
    }
}
