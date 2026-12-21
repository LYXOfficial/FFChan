import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

// lint:allow-long-file: one card per native engine, all sharing the same card contract

ColumnLayout {
    property var page: null
    Layout.fillWidth: true
    spacing: 12
    // Linux Native WPS Office Card
    Card {
        visible: String(page.envInfo.platform || "") === "linux"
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
                text: String(page.envInfo.linuxWpsManualPath || docService.linuxWpsPath || "")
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
                onClicked: docService.installEngine("pywpsrpc", page.useChinaMirror)
            }
            PillButton {
                visible: docService.hasLinuxWpsBinary && !docService.hasLinuxWps
                iconName: "copy"
                text: page.copiedTag === "pywps"
                      ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                      : (i18n.locale, i18n.tr("docs.wizardCopyCmd"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: page.copyCmd("pywps", String(page.useChinaMirror
                                                             ? (page.envInfo.pywpsrpcCmdMirror || "")
                                                             : (page.envInfo.pywpsrpcCmd || "")))
            }
            PillButton {
                iconName: "external-link-alt"
                text: (i18n.locale, i18n.tr("docs.wizardWebsite"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: docService.openUrl(String(page.envInfo.wpsLinuxWebsite || ""))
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
                text: (i18n.locale, i18n.tr("docs.wizardDiskEst")) + ": " + String(page.envInfo.libreOfficeDiskEst || "~600–800 MB")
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
                text: String(page.envInfo.libreOfficeManualPath || docService.libreOfficePath || "")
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
                visible: page.envInfo.canAutoInstall === true && String(page.envInfo.libreOfficeCmd || "").length > 0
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
                visible: page.envInfo.canBinaryInstallLibreOffice === true
                enabled: !docService.installing && !docService.hasLibreOffice
                iconName: "archive"
                text: (i18n.locale, i18n.tr("docs.wizardBinaryInstall"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: docService.installBinaryEngine("libreoffice", page.useChinaMirror)
            }
            PillButton {
                visible: String(page.envInfo.libreOfficeCmd || "").length > 0
                iconName: "copy"
                text: page.copiedTag === "lo"
                      ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                      : (i18n.locale, i18n.tr("docs.wizardCopyCmd"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: page.copyCmd("lo", String(page.envInfo.libreOfficeCmd || ""))
            }
            PillButton {
                iconName: "external-link-alt"
                text: (i18n.locale, i18n.tr("docs.wizardWebsite"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: docService.openUrl(String(page.useChinaMirror
                                                     ? (page.envInfo.libreOfficeWebsite || "")
                                                     : (page.envInfo.libreOfficeWebsiteOfficial || page.envInfo.libreOfficeWebsite || "")))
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
                text: (i18n.locale, i18n.tr("docs.wizardDiskEst")) + ": " + String(page.envInfo.pandocDiskEst || "~100–150 MB")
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
                text: String(page.envInfo.pandocManualPath || docService.pandocPath || "")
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

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: page.envInfo.canBinaryInstallPandoc === true

            Label {
                text: (i18n.locale, i18n.tr("ffmpegSource.label"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }

            AppComboBox {
                Layout.fillWidth: true
                Layout.minimumWidth: 120
                enabled: !docService.installing
                model: page.pandocSources
                textRole: "label"
                currentIndex: {
                    const list = page.pandocSources
                    for (let i = 0; i < list.length; i++) {
                        if (list[i].id === page.pandocSourceId) return i
                    }
                    return 0
                }
                onActivated: (idx) => {
                    if (idx >= 0 && idx < model.length) {
                        page.pandocSourceId = model[idx].id
                    }
                }
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8
            PillButton {
                visible: page.envInfo.canAutoInstall === true && String(page.envInfo.pandocCmd || "").length > 0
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
                visible: page.envInfo.canBinaryInstallPandoc === true
                primary: !docService.hasPandoc && page.envInfo.canAutoInstall !== true
                enabled: !docService.installing && !docService.hasPandoc
                iconName: "archive"
                text: (i18n.locale, i18n.tr("docs.wizardBinaryInstall"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: {
                    if (typeof docService.installBinaryEngineFrom === "function")
                        docService.installBinaryEngineFrom("pandoc", page.pandocSourceId)
                    else
                        docService.installBinaryEngine("pandoc", page.pandocSourceId !== "github")
                }
            }
            PillButton {
                visible: String(page.envInfo.pandocCmd || "").length > 0
                iconName: "copy"
                text: page.copiedTag === "pd"
                      ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                      : (i18n.locale, i18n.tr("docs.wizardCopyCmd"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: page.copyCmd("pd", String(page.envInfo.pandocCmd || ""))
            }
            PillButton {
                iconName: "external-link-alt"
                text: (i18n.locale, i18n.tr("docs.wizardWebsite"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: docService.openUrl(String(page.pandocSourceId === "github"
                                                     ? (page.envInfo.pandocWebsiteOfficial || page.envInfo.pandocWebsite || "")
                                                     : (page.envInfo.pandocWebsite || "")))
            }
        }
    }

    // PDF page renderer (poppler / pdftoppm). Official packages link Qt PDF, so
    // this is only actionable in builds without it (e.g. the Arch package).
    Card {
        visible: String(page.envInfo.platform || "") === "linux" || page.envInfo.hasQtPdf !== true
        Layout.fillWidth: true
        subtle: true
        contentPadding: 14
        contentSpacing: 9

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                text: (i18n.locale, i18n.tr("docs.wizardPdfRenderTitle"))
                color: theme.textColor
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }
            Rectangle {
                radius: 6
                color: page.envInfo.hasQtPdf
                       ? Qt.rgba(0.18, 0.72, 0.45, 0.16)
                       : (docService.hasPdfRender ? theme.accentSoftColor : theme.surfaceColor)
                implicitWidth: pdfStat.implicitWidth + 10
                implicitHeight: 20
                Label {
                    id: pdfStat
                    anchors.centerIn: parent
                    text: page.envInfo.hasQtPdf
                          ? (i18n.locale, i18n.tr("docs.wizardPdfBuiltin"))
                          : (docService.hasPdfRender
                             ? (i18n.locale, i18n.tr("docs.wizardInstalled"))
                             : (i18n.locale, i18n.tr("docs.wizardNotInstalled")))
                    color: page.envInfo.hasQtPdf
                           ? "#2EB872"
                           : (docService.hasPdfRender ? theme.accentTextColor : theme.mutedTextColor)
                    font.pixelSize: 11
                }
            }
            Item { Layout.fillWidth: true }
        }

        Label {
            Layout.fillWidth: true
            text: page.envInfo.hasQtPdf
                  ? (i18n.locale, i18n.tr("docs.wizardPdfBuiltinDesc"))
                  : (i18n.locale, i18n.tr("docs.wizardPdfNeedDesc"))
            color: theme.mutedTextColor
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8
            PillButton {
                visible: page.envInfo.hasQtPdf !== true && page.envInfo.canInstallPdftoppm === true
                primary: !docService.hasPdfRender
                enabled: !docService.installing
                iconName: "download"
                text: docService.installing
                      ? (i18n.locale, i18n.tr("docs.wizardInstalling"))
                      : (i18n.locale, i18n.tr("docs.wizardInstallPoppler"))
                verticalPadding: 5; horizontalPadding: 11
                onClicked: docService.installEngine("pdftoppm")
            }
            PillButton {
                visible: page.envInfo.hasQtPdf !== true && String(page.envInfo.pdftoppmCmd || "").length > 0
                iconName: "copy"
                text: page.copiedTag === "poppler"
                      ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                      : (i18n.locale, i18n.tr("docs.wizardCopyCmd"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: page.copyCmd("poppler", String(page.envInfo.pdftoppmCmd || ""))
            }
            PillButton {
                visible: page.envInfo.hasQtPdf !== true
                iconName: "external-link-alt"
                text: (i18n.locale, i18n.tr("docs.wizardWebsite"))
                verticalPadding: 5; horizontalPadding: 10
                onClicked: docService.openUrl(String(page.envInfo.pdftoppmWebsite || ""))
            }
        }
    }
}
