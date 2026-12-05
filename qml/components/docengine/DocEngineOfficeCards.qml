import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

ColumnLayout {
    property var page: null
    Layout.fillWidth: true
    spacing: 12
    // Windows Office / WPS COM Card
    Card {
        visible: String(page.envInfo.platform || "") === "windows"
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
                text: (page.envInfo.hasWordCom === true ? "● " : "○ ") + "Word / WPS"
                color: page.envInfo.hasWordCom === true ? "#2EB872" : theme.mutedTextColor
                font.pixelSize: 11
            }
            Label {
                text: (page.envInfo.hasExcelCom === true ? "● " : "○ ") + "Excel / ET"
                color: page.envInfo.hasExcelCom === true ? "#2EB872" : theme.mutedTextColor
                font.pixelSize: 11
            }
            Label {
                text: (page.envInfo.hasPptCom === true ? "● " : "○ ") + "PowerPoint / WPP"
                color: page.envInfo.hasPptCom === true ? "#2EB872" : theme.mutedTextColor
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
                onClicked: docService.openUrl(String(page.envInfo.wpsWinWebsite || ""))
            }
            PillButton {
                iconName: "external-link-alt"
                text: "Microsoft Office"
                verticalPadding: 5; horizontalPadding: 10
                onClicked: docService.openUrl(String(page.envInfo.msOfficeWebsite || ""))
            }
        }
    }

    // Wine Office / WPS Card (Linux)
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
                text: (page.envInfo.hasWineWord === true ? "● " : "○ ") + "Word / WPS"
                color: page.envInfo.hasWineWord === true ? "#2EB872" : theme.mutedTextColor
                font.pixelSize: 11
            }
            Label {
                text: (page.envInfo.hasWineExcel === true ? "● " : "○ ") + "Excel / ET"
                color: page.envInfo.hasWineExcel === true ? "#2EB872" : theme.mutedTextColor
                font.pixelSize: 11
            }
            Label {
                text: (page.envInfo.hasWinePpt === true ? "● " : "○ ") + "PowerPoint / WPP"
                color: page.envInfo.hasWinePpt === true ? "#2EB872" : theme.mutedTextColor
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
                text: String(page.envInfo.winePrefixManual || docService.winePrefix || "")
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
                text: String(page.envInfo.wineBinManual || page.envInfo.wineBin || "")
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
}
