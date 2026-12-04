import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Card {
    subtle: true
    contentPadding: 14

    RowLayout {
        Layout.fillWidth: true
        spacing: 12

        Image {
            source: "qrc:/icon.png"
            Layout.preferredWidth: 32
            Layout.preferredHeight: 32
            sourceSize: Qt.size(64, 64)
            fillMode: Image.PreserveAspectFit
            smooth: true
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Row {
                spacing: 6
            Label {
                text: "FFChan"
                color: theme.textColor
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
                Label {
                    anchors.baseline: parent.children[0].baseline
                    text: appVersion
                    color: theme.mutedTextColor
                    opacity: 0.6
                    font.pixelSize: 11
                }
            }

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("settings.aboutDesc"))
                color: theme.mutedTextColor
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }
    }
}
