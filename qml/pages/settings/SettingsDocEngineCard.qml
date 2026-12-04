import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Card {
    id: docEnginesCard

    signal installRequested()

    contentPadding: 18
    contentSpacing: 12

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

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            text: (i18n.locale, i18n.tr("docs.engines"))
            color: theme.textColor
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("settings.help.enginePriority"))
        }
        Item { Layout.fillWidth: true }
        PillButton {
            iconName: "sync-alt"
            text: (i18n.locale, i18n.tr("docs.wizardRescan"))
            verticalPadding: 5
            horizontalPadding: 10
            onClicked: docService.detectEngines()
        }
        PillButton {
            iconName: "magic"
            text: (i18n.locale, i18n.tr("docs.installEngines"))
            verticalPadding: 5
            horizontalPadding: 11
            onClicked: installRequested()
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 12

        Label { text: "● " + (i18n.locale, i18n.tr("docs.engineBuiltin")); color: "#2EB872"; font.pixelSize: 12 }
        Label {
            visible: docService.hasOfficeCom
            text: "● " + docService.officeComName
            color: "#2EB872"
            font.pixelSize: 12
        }
        Label {
            visible: docService.hasWineOffice
            text: "● " + docService.wineOfficeName
            color: "#2EB872"
            font.pixelSize: 12
        }
        Label {
            visible: docService.hasLinuxWps || docService.hasLinuxWpsBinary
            text: docService.hasLinuxWps ? "● Linux WPS" : "○ Linux WPS (pywpsrpc)"
            color: docService.hasLinuxWps ? "#2EB872" : theme.mutedTextColor
            font.pixelSize: 12
        }
        Label {
            text: (docService.hasPdfRender ? "● " : "○ ")
                  + (i18n.locale, i18n.tr("docs.enginePdfRender"))
            color: docService.hasPdfRender ? "#2EB872" : theme.mutedTextColor
            font.pixelSize: 12
        }
        Label {
            text: docService.hasPandoc ? "● Pandoc" : "○ Pandoc"
            color: docService.hasPandoc ? "#2EB872" : theme.mutedTextColor
            font.pixelSize: 12
        }
        Label {
            text: "LibreOffice" + (docService.hasLibreOffice
                                   ? ""
                                   : " " + (i18n.locale, i18n.tr("docs.engineOptional")))
            color: docService.hasLibreOffice ? "#2EB872" : theme.mutedTextColor
            font.pixelSize: 12
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Label {
            text: (i18n.locale, i18n.tr("docs.enginePriority"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        Item { Layout.fillWidth: true }
        AppComboBox {
            Layout.preferredWidth: 230
            model: docEnginesCard.priorityOptions
            textRole: "label"
            currentIndex: {
                const p = docService.enginePriority
                for (let i = 0; i < docEnginesCard.priorityOptions.length; i++) {
                    if (docEnginesCard.priorityOptions[i].id === p) return i
                }
                return 0
            }
            onActivated: (idx) => {
                if (idx >= 0 && idx < docEnginesCard.priorityOptions.length) {
                    docService.enginePriority = docEnginesCard.priorityOptions[idx].id
                }
            }
        }
    }
}
