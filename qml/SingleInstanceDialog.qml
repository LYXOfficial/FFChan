import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

ApplicationWindow {
    id: dlg
    visible: true
    width: 390
    height: 164
    minimumWidth: 390
    maximumWidth: 390
    minimumHeight: 164
    maximumHeight: 164
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowStaysOnTopHint
    title: (i18n.locale, i18n.tr("app.alreadyRunningTitle"))
    color: theme.surfaceColor

    Shortcut {
        sequences: [StandardKey.Cancel, "Return", "Enter"]
        onActivated: Qt.quit()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 22
        spacing: 16

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Image {
                source: "qrc:/icon.png"
                Layout.preferredWidth: 46
                Layout.preferredHeight: 46
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5

                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("app.alreadyRunningTitle"))
                    color: theme.textColor
                    font.pixelSize: 15
                    font.weight: Font.Bold
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("app.alreadyRunningBody"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
            }
        }

        Item { Layout.fillHeight: true }

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PillButton {
                primary: true
                horizontalPadding: 22
                verticalPadding: 6
                text: (i18n.locale, i18n.tr("app.alreadyRunningOk"))
                onClicked: Qt.quit()
            }
        }
    }
}
