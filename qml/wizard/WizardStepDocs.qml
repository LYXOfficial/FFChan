import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

ColumnLayout {
    required property var page
    required property var docDialog

    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Label { text: (i18n.locale, i18n.tr("docs.engines")); color: theme.textColor; font.pixelSize: 16; font.weight: Font.Bold }
        Item { Layout.fillWidth: true }
        RowLayout {
            spacing: 8
            Label {
                text: (docService.hasLibreOffice ? "● LibreOffice" : "○ LibreOffice")
                color: docService.hasLibreOffice ? "#2EB872" : theme.mutedTextColor
                font.pixelSize: 11
            }
            Label {
                text: (docService.hasPandoc ? "● Pandoc" : "○ Pandoc")
                color: docService.hasPandoc ? "#2EB872" : theme.mutedTextColor
                font.pixelSize: 11
            }
            PillButton {
                iconName: "sync-alt"
                text: (i18n.locale, i18n.tr("docs.wizardRescan"))
                verticalPadding: 3
                horizontalPadding: 8
                onClicked: docService.detectEngines()
            }
        }
    }

    Label {
        Layout.fillWidth: true; wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("wizard.docEnginesIntro"))
        color: theme.mutedTextColor; font.pixelSize: 12
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: wizDocStepRow.implicitHeight + 18
        radius: 10
        color: theme.subtleColor
        border.width: 1
        border.color: theme.borderColor

        ColumnLayout {
            id: wizDocStepRow
            anchors.left: parent.left; anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 12; anchors.rightMargin: 12
            spacing: 6
            Label { text: (i18n.locale, i18n.tr("docs.engines")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr("wizard.docEnginesHint"))
                color: theme.mutedTextColor; font.pixelSize: 11
            }
            PillButton {
                iconName: "magic"
                text: (i18n.locale, i18n.tr("docs.installEngines"))
                verticalPadding: 4; horizontalPadding: 10
                onClicked: docDialog.openWizard()
            }
        }
    }

    Item { Layout.fillHeight: true }
}
