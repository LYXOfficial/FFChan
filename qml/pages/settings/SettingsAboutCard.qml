import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Card {
    subtle: true
    Layout.fillWidth: true
    contentPadding: 18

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
            spacing: 3

            Row {
                spacing: 6

                Label {
                    id: nameLabel
                    text: "FFChan"
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }

                Label {
                    anchors.baseline: nameLabel.baseline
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
