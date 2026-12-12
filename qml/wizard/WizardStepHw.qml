import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/HwAccelLabels.js" as HwAccelLabels

ColumnLayout {
    required property var page

    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Label { text: (i18n.locale, i18n.tr("settings.hwAccelTitle")); color: theme.textColor; font.pixelSize: 16; font.weight: Font.Bold }
        Label {
            visible: ffmpeg.gpuVendors.length > 0
            text: "· " + ffmpeg.gpuVendors.join(" / ")
            color: theme.accentTextColor; font.pixelSize: 12; font.weight: Font.Medium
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
        Layout.fillWidth: true; spacing: 6
        visible: ffmpeg.hwEncoders.length > 0
        Repeater {
            model: ffmpeg.hwEncoders
            delegate: Rectangle {
                height: 24; width: hwLbl.implicitWidth + 16; radius: 12
                color: theme.accentSoftColor
                border.width: 1; border.color: theme.accentBorderColor
                Label { id: hwLbl; anchors.centerIn: parent; text: modelData; color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium }
            }
        }
    }

    // First-run answer to "why is QSV/NVENC missing?": the compatible encoders
    // are listed above, but without this a compiled-yet-rejected encoder looks
    // like the FFmpeg build lacks it. Mirrors the settings card, kept muted.
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4
        visible: ffmpeg.hwUnverifiedEncoders.length > 0

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("settings.hwUnverifiedTitle")) + " · " + ffmpeg.hwUnverifiedEncoders.join(" · ")
            color: theme.mutedTextColor
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 72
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
                    color: theme.mutedTextColor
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

    RowLayout {
        Layout.fillWidth: true; spacing: 12
        visible: ffmpeg.hwEncoders.length > 0
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.hwApiSelect")); color: theme.textColor; font.pixelSize: 13 }
        AppComboBox {
            Layout.preferredWidth: 260
            // Build plain objects instead of mutating the QVariantMap wrappers
            // returned by hwAccelModes(): assigning into those did not always
            // reach the ComboBox, which left the English fallback on screen.
            model: {
                void i18n.locale
                const modes = ffmpeg.hwAccelModes()
                let out = []
                for (let i = 0; i < modes.length; i++) {
                    const item = modes[i]
                    const key = item.labelKey || HwAccelLabels.key(item.id)
                    let label = item.label
                    if (key) {
                        const translated = i18n.tr(key)
                        if (translated && translated !== key)
                            label = translated
                    }
                    out.push({ id: item.id, label: label })
                }
                return out
            }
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
        Layout.fillWidth: true; spacing: 12
        visible: Qt.platform.os === "linux"
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.vaapiDevice")); color: theme.textColor; font.pixelSize: 13 }
        AppTextField {
            Layout.preferredWidth: 260
            text: settings.get("ffmpeg/vaapi-device", "/dev/dri/renderD128")
            onEditingFinished: {
                settings.set("ffmpeg/vaapi-device", text)
                ffmpeg.refreshVersion()
            }
        }
    }

    Item { Layout.fillHeight: true }
}
