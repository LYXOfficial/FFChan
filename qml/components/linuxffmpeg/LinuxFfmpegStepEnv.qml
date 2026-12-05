import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

ColumnLayout {
    required property var page

    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: (i18n.locale, i18n.tr("linuxWizard.step.inspect"))
            color: theme.textColor
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
        Item { Layout.fillWidth: true }
        PillButton {
            iconName: "sync"
            text: (i18n.locale, i18n.tr("linuxWizard.recheck"))
            verticalPadding: 4
            horizontalPadding: 10
            onClicked: {
                page.refreshEnv()
                ffmpeg.refreshVersion()
            }
        }
    }

    Card {
        Layout.fillWidth: true
        subtle: true
        contentPadding: 14
        contentSpacing: 10

        // Check 1: ffmpeg
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            FaIcon {
                name: page.envInfo.ffmpegValid ? "check-circle" : "times-circle"
                size: 16
                color: page.envInfo.ffmpegValid ? "#2EB872" : "#E54D42"
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: "FFmpeg"
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: page.envInfo.ffmpegValid
                          ? (page.envInfo.ffmpegVersion || page.envInfo.ffmpegPath)
                          : (i18n.locale, i18n.tr("linuxWizard.status.ffmpegMissing"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        // Check 2: ffprobe
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            FaIcon {
                name: page.envInfo.ffprobeValid ? "check-circle" : "exclamation-triangle"
                size: 16
                color: page.envInfo.ffprobeValid ? "#2EB872" : "#E59400"
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: "FFprobe"
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: page.envInfo.ffprobeValid
                          ? (page.envInfo.ffprobePath || "")
                          : (i18n.locale, i18n.tr("linuxWizard.status.ffprobeMissing"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        // Check 3: DRM render nodes
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            readonly property var drms: page.envInfo.drmDevices || []
            FaIcon {
                name: parent.drms.length > 0 && !page.envInfo.hasInaccessibleDrm
                      ? "check-circle"
                      : (parent.drms.length > 0 ? "exclamation-triangle" : "info-circle")
                size: 16
                color: parent.drms.length > 0 && !page.envInfo.hasInaccessibleDrm
                       ? "#2EB872"
                       : (parent.drms.length > 0 ? "#E59400" : theme.mutedTextColor)
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("linuxWizard.drmNodes"))
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: {
                        const arr = page.envInfo.drmDevices || []
                        if (arr.length === 0) return (i18n.locale, i18n.tr("linuxWizard.status.drmNone"))
                        let names = []
                        for (let i = 0; i < arr.length; i++) names.push(arr[i].path)
                        const suffix = page.envInfo.hasInaccessibleDrm
                                       ? (" · " + (i18n.locale, i18n.tr("linuxWizard.status.drmNoPerm")))
                                       : ""
                        return names.join(", ") + suffix
                    }
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        // Check 4: Hardware encoders
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            FaIcon {
                name: ffmpeg.hwEncoders.length > 0 ? "check-circle" : "info-circle"
                size: 16
                color: ffmpeg.hwEncoders.length > 0 ? "#2EB872" : theme.mutedTextColor
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("settings.hwAccelTitle"))
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: ffmpeg.hwEncoders.length > 0
                          ? ((ffmpeg.gpuVendors.length > 0 ? ffmpeg.gpuVendors.join(" / ") + " · " : "")
                             + ffmpeg.hwEncoders.join(", "))
                          : (i18n.locale, i18n.tr("settings.hwNone"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
            }
        }
    }
}
