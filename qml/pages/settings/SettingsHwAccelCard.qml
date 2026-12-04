import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Card {
    required property var hwAccelOptions

    readonly property alias hwBox: settingsHwBox
    readonly property alias vaapiDeviceField: vaapiField

    contentPadding: 18
    contentSpacing: 12

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: (i18n.locale, i18n.tr("settings.hwAccelTitle"))
            color: theme.textColor
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
        Label {
            visible: ffmpeg.gpuVendors.length > 0
            text: "· " + ffmpeg.gpuVendors.join(" / ")
            color: theme.accentTextColor
            font.pixelSize: 12
            font.weight: Font.Medium
        }
        Item { Layout.fillWidth: true }
        Label {
            text: ffmpeg.hwEncoders.length > 0
                  ? ((i18n.locale, i18n.tr("settings.hwDetected")) + ": " + ffmpeg.hwEncoders.length)
                  : (i18n.locale, i18n.tr("settings.hwNone"))
            color: ffmpeg.hwEncoders.length > 0 ? "#2EB872" : theme.mutedTextColor
            font.pixelSize: 12
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6
        visible: ffmpeg.hwEncoders.length > 0
        Repeater {
            model: ffmpeg.hwEncoders
            delegate: Rectangle {
                height: 24
                width: hwLbl.implicitWidth + 16
                radius: 12
                color: theme.accentSoftColor
                border.width: 1; border.color: theme.accentBorderColor
                Label { id: hwLbl; anchors.centerIn: parent; text: modelData; color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        visible: ffmpeg.hwEncoders.length > 0
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.hwApiSelect")); color: theme.textColor; font.pixelSize: 13 }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("settings.help.hwAccel"))
        }
        AppComboBox {
            id: settingsHwBox
            Layout.preferredWidth: 230
            model: hwAccelOptions
            textRole: "label"
            Component.onCompleted: {
                const saved = settings.get("ffmpeg/hwaccel", "auto")
                for (let i = 0; i < model.length; i++) {
                    if (model[i].id === saved) { currentIndex = i; break }
                }
            }
            onActivated: (idx) => settings.set("ffmpeg/hwaccel", model[idx].id)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        visible: Qt.platform.os === "linux"
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.vaapiDevice")); color: theme.textColor; font.pixelSize: 13 }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("settings.help.vaapiDevice"))
        }
        AppTextField {
            id: vaapiField
            Layout.preferredWidth: 230
            text: settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
            onEditingFinished: {
                settings.set("ffmpeg/vaapi-device", text)
                ffmpeg.refreshVersion()
            }
        }
    }
}
