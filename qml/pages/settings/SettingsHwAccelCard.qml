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
                    text: ffmpeg.hwDecoderLabel(modelData)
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

        // Why the probe rejected them: without this, a rejected-but-compiled
        // encoder (e.g. h264_qsv on an Intel iGPU too old for oneVPL) reads as
        // "FFmpeg has no QSV" and sends people off to reinstall FFmpeg.
        Label {
            Layout.fillWidth: true
            visible: ffmpeg.hwEncoderProbeErrors.length > 0
            text: (i18n.locale, i18n.tr("settings.hwProbeErrorHint"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            // One rejected encoder is one line; a fixed 108 px box left a mostly
            // empty panel. Grow with the line count and cap at the old height,
            // where the ScrollView takes over.
            readonly property int probeLines: Math.max(1, ffmpeg.hwEncoderProbeErrors.split("\n").length)
            Layout.preferredHeight: Math.min(108, 18 + probeLines * 16)
            visible: ffmpeg.hwEncoderProbeErrors.length > 0
            radius: 8
            color: theme.canvasColor
            border.width: 1
            border.color: theme.borderColor

            ScrollView {
                anchors.fill: parent
                anchors.margins: 6
                clip: true

                TextArea {
                    id: hwProbeErrorArea
                    readOnly: true
                    text: ffmpeg.hwEncoderProbeErrors
                    color: theme.textColor
                    font.family: "monospace"
                    font.pixelSize: 11
                    wrapMode: TextEdit.WrapAnywhere
                    background: null
                    padding: 2

                    TextContextMenuArea {
                        editor: hwProbeErrorArea
                        contextMenu: hwProbeErrorMenu
                    }
                    AppContextMenu {
                        id: hwProbeErrorMenu
                        editor: hwProbeErrorArea
                    }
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
