import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

SettingsCard {
    id: card

    required property var hwAccelOptions

    readonly property alias hwBox: settingsHwBox
    readonly property alias vaapiDeviceField: vaapiField

    title: (i18n.locale, i18n.tr("settings.hwAccelTitle"))
    description: ffmpeg.gpuVendors.length > 0 ? ffmpeg.gpuVendors.join(" / ") : ""
    statusText: ffmpeg.hwEncoders.length > 0
                ? (i18n.locale, i18n.tr("settings.hwDetected")) + " · " + ffmpeg.hwEncoders.length
                : (i18n.locale, i18n.tr("settings.hwNone"))
    statusTone: ffmpeg.hwEncoders.length > 0 ? "ok" : "muted"

    SettingsStack {
        visible: ffmpeg.hwEncoders.length > 0
        title: (i18n.locale, i18n.tr("settings.hwEncodersTitle"))

        Flow {
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: ffmpeg.hwEncoders
                delegate: SettingsChip {
                    text: modelData
                    tone: "accent"
                }
            }
        }
    }

    SettingsStack {
        visible: ffmpeg.hwDecoders.length > 0
        title: (i18n.locale, i18n.tr("settings.hwDecodersTitle"))

        Flow {
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: ffmpeg.hwDecoders
                delegate: SettingsChip {
                    text: modelData
                    tone: "accent"
                }
            }
        }
    }

    SettingsStack {
        visible: ffmpeg.hwUnverifiedEncoders.length > 0
        title: (i18n.locale, i18n.tr("settings.hwUnverifiedTitle"))

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("settings.help.hwUnverified"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }

        Flow {
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: ffmpeg.hwUnverifiedEncoders
                delegate: SettingsChip {
                    text: modelData
                    tone: "muted"
                }
            }
        }
    }

    SettingsRow {
        visible: ffmpeg.hwEncoders.length > 0
        title: (i18n.locale, i18n.tr("settings.hwApiSelect"))
        helpText: (i18n.locale, i18n.tr("settings.help.hwAccel"))
        controlWidth: 220

        AppComboBox {
            id: settingsHwBox
            Layout.fillWidth: true
            model: card.hwAccelOptions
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

    SettingsRow {
        visible: Qt.platform.os === "linux"
        title: (i18n.locale, i18n.tr("settings.vaapiDevice"))
        helpText: (i18n.locale, i18n.tr("settings.help.vaapiDevice"))
        controlWidth: 220

        AppTextField {
            id: vaapiField
            Layout.fillWidth: true
            text: settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
            onEditingFinished: {
                settings.set("ffmpeg/vaapi-device", text)
                ffmpeg.refreshVersion()
            }
        }
    }
}
