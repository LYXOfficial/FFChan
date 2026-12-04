import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Card {
    required property var picker
    signal resetRequested()

    contentPadding: 18
    contentSpacing: 12

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        Label {
            text: (i18n.locale, i18n.tr("settings.checkerboard"))
            color: theme.textColor
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("settings.help.checkerboard")) }
        Item { Layout.fillWidth: true }
        PillButton {
            iconName: "undo"
            text: (i18n.locale, i18n.tr("settings.checkerReset"))
            verticalPadding: 4
            horizontalPadding: 10
            onClicked: resetRequested()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12

        Label {
            Layout.preferredWidth: 96
            text: (i18n.locale, i18n.tr("settings.checkerLight"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        Rectangle {
            Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 9
            color: settings.checkerLightBase
            border.width: 1; border.color: theme.borderColor
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: {
                    picker.target = "light-base"
                    picker.openWithColor(settings.checkerLightBase)
                }
            }
        }
        Rectangle {
            Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 9
            color: settings.checkerLightAlt
            border.width: 1; border.color: theme.borderColor
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: {
                    picker.target = "light-alt"
                    picker.openWithColor(settings.checkerLightAlt)
                }
            }
        }
        Item { Layout.fillWidth: true }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12

        Label {
            Layout.preferredWidth: 96
            text: (i18n.locale, i18n.tr("settings.checkerDark"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        Rectangle {
            Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 9
            color: settings.checkerDarkBase
            border.width: 1; border.color: theme.borderColor
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: {
                    picker.target = "dark-base"
                    picker.openWithColor(settings.checkerDarkBase)
                }
            }
        }
        Rectangle {
            Layout.preferredWidth: 34; Layout.preferredHeight: 34; radius: 9
            color: settings.checkerDarkAlt
            border.width: 1; border.color: theme.borderColor
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: {
                    picker.target = "dark-alt"
                    picker.openWithColor(settings.checkerDarkAlt)
                }
            }
        }
        Item { Layout.fillWidth: true }
    }
}
