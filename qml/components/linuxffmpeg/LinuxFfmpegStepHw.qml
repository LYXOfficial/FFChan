import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../HwAccelLabels.js" as HwAccelLabels

ColumnLayout {
    required property var page

    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: (i18n.locale, i18n.tr("linuxWizard.step.hwaccel"))
            color: theme.textColor
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
        Item { Layout.fillWidth: true }
        PillButton {
            iconName: "sync"
            text: (i18n.locale, i18n.tr("linuxWizard.reprobeHw"))
            verticalPadding: 4
            horizontalPadding: 10
            onClicked: {
                if (page.selectedPath.length > 0) {
                    settings.set("ffmpeg-path", page.selectedPath)
                }
                if (page.selectedVaapiDevice.length > 0) {
                    settings.set("ffmpeg/vaapi-device", page.selectedVaapiDevice)
                }
                ffmpeg.refreshVersion()
                page.refreshEnv()
            }
        }
    }

    // VA-API / DRM render node selection
    Card {
        Layout.fillWidth: true
        subtle: true
        contentPadding: 14
        contentSpacing: 10

        Label {
            text: (i18n.locale, i18n.tr("settings.vaapiDevice"))
            color: theme.textColor
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }

        AppTextField {
            Layout.fillWidth: true
            text: page.selectedVaapiDevice
            placeholderText: "/dev/dri/renderD128"
            onTextEdited: page.selectedVaapiDevice = text
        }

        Flow {
            Layout.fillWidth: true
            spacing: 6
            visible: (page.envInfo.drmDevices || []).length > 0
            Repeater {
                model: page.envInfo.drmDevices || []
                delegate: PillButton {
                    text: modelData.path + (modelData.accessible ? "" : " (!)")
                    active: page.selectedVaapiDevice === modelData.path
                    verticalPadding: 4
                    horizontalPadding: 10
                    onClicked: page.selectedVaapiDevice = modelData.path
                }
            }
        }

        // Permission fix warning if needed
        Rectangle {
            visible: page.envInfo.hasInaccessibleDrm === true
            Layout.fillWidth: true
            implicitHeight: permCol.implicitHeight + 16
            radius: 8
            color: Qt.rgba(0.90, 0.58, 0.0, 0.12)
            border.width: 1
            border.color: Qt.rgba(0.90, 0.58, 0.0, 0.40)

            ColumnLayout {
                id: permCol
                anchors.fill: parent
                anchors.margins: 8
                spacing: 6
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: (i18n.locale, i18n.tr("linuxWizard.drmPermHint"))
                    color: theme.textColor
                    font.pixelSize: 11
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: page.envInfo.drmFixCommand || ""
                        color: theme.mutedTextColor
                        font.family: "monospace"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    PillButton {
                        iconName: page.copiedTag === "drm" ? "check" : "copy"
                        text: page.copiedTag === "drm"
                              ? (i18n.locale, i18n.tr("linuxWizard.copied"))
                              : (i18n.locale, i18n.tr("linuxWizard.copyCmd"))
                        verticalPadding: 3
                        horizontalPadding: 8
                        onClicked: page.copyCommand("drm", page.envInfo.drmFixCommand)
                    }
                }
            }
        }
    }

    // Hardware acceleration API & drivers
    Card {
        Layout.fillWidth: true
        subtle: true
        contentPadding: 14
        contentSpacing: 10

        RowLayout {
            Layout.fillWidth: true
            Label {
                text: (i18n.locale, i18n.tr("settings.hwAccelTitle"))
                color: theme.textColor
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            Label {
                text: ffmpeg.hwEncoders.length > 0
                      ? ((i18n.locale, i18n.tr("settings.hwDetected")) + ": " + ffmpeg.hwEncoders.length)
                      : (i18n.locale, i18n.tr("settings.hwNone"))
                color: ffmpeg.hwEncoders.length > 0 ? "#2EB872" : theme.mutedTextColor
                font.pixelSize: 11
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
                    width: encLbl.implicitWidth + 16
                    radius: 12
                    color: theme.accentSoftColor
                    border.width: 1
                    border.color: theme.accentBorderColor
                    Label {
                        id: encLbl
                        anchors.centerIn: parent
                        text: modelData
                        color: theme.accentTextColor
                        font.pixelSize: 11
                        font.weight: Font.Medium
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            visible: ffmpeg.hwEncoders.length > 0
            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("settings.hwApiSelect"))
                color: theme.textColor
                font.pixelSize: 12
            }
            AppComboBox {
                Layout.preferredWidth: 260
                model: {
                    void i18n.locale
                    const modes = ffmpeg.hwAccelModes()
                    for (let i = 0; i < modes.length; i++) {
                        const key = HwAccelLabels.key(modes[i].id)
                        if (key.length > 0)
                            modes[i].label = (i18n.locale, i18n.tr(key))
                    }
                    return modes
                }
                textRole: "label"
                currentIndex: {
                    const modes = model || []
                    for (let i = 0; i < modes.length; i++) {
                        if (modes[i].id === page.selectedHwApi) return i
                    }
                    return 0
                }
                onActivated: (idx) => {
                    const modes = model || []
                    if (idx >= 0 && idx < modes.length) {
                        page.selectedHwApi = modes[idx].id
                    }
                }
            }
        }

        // Optional VA-API driver reference command
        ColumnLayout {
            visible: (page.envInfo.hwDriverCommand || "").length > 0
            Layout.fillWidth: true
            spacing: 6
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: (i18n.locale, i18n.tr("linuxWizard.hwDriverTitle"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                    }
                    Label {
                        Layout.fillWidth: true
                        text: page.envInfo.hwDriverCommand || ""
                        color: theme.textColor
                        font.family: "monospace"
                        font.pixelSize: 11
                        wrapMode: Text.WrapAnywhere
                    }
                }
                PillButton {
                    iconName: page.copiedTag === "hwdrv" ? "check" : "copy"
                    text: page.copiedTag === "hwdrv"
                          ? (i18n.locale, i18n.tr("linuxWizard.copied"))
                          : (i18n.locale, i18n.tr("linuxWizard.copyCmd"))
                    verticalPadding: 4
                    horizontalPadding: 10
                    onClicked: page.copyCommand("hwdrv", page.envInfo.hwDriverCommand)
                }
            }
        }
    }
}
