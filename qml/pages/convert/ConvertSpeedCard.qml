import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Independent video & audio speed controls with time-stretch vs resample mode.
Card {
    id: speedCard
    required property var page

    Layout.fillWidth: true
    subtle: true
    contentPadding: 12
    contentSpacing: 10

    readonly property bool canSpeedVideo: page.allowVideoFx && page.selectedVideoCodecId() !== "none"
    readonly property bool canSpeedAudio: (!page.mediaInfo.valid || page.mediaInfo.hasAudio === true)
                                          && page.selectedAudioCodecId() !== "none"
    readonly property bool anySpeedModified: Math.abs(page.videoSpeed - 1.0) > 0.001
                                             || Math.abs(page.audioSpeed - 1.0) > 0.001
                                             || page.audioSpeedMode !== "stretch"
    readonly property var speedPresets: [0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 4.0]

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: (i18n.locale, i18n.tr("convert.speedTitle"))
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
        Item { Layout.fillWidth: true }
        PillButton {
            visible: speedCard.anySpeedModified
            text: (i18n.locale, i18n.tr("common.reset"))
            verticalPadding: 3
            horizontalPadding: 8
            onClicked: {
                page.videoSpeed = 1.0
                page.audioSpeed = 1.0
                page.audioSpeedMode = "stretch"
                page.markParamsDirty()
            }
        }
    }

    // Video Speed
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        enabled: speedCard.canSpeedVideo
        opacity: enabled ? 1.0 : 0.55

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                text: (i18n.locale, i18n.tr("convert.videoSpeed"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("convert.help.videoSpeed"))
            }
            Item { Layout.fillWidth: true }
            Label {
                text: page.videoSpeed.toFixed(2) + "×"
                color: theme.textColor
                font.pixelSize: 12
                font.family: "monospace"
                font.weight: Font.DemiBold
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 5
            Repeater {
                model: speedCard.speedPresets
                delegate: PillButton {
                    text: modelData + "×"
                    active: Math.abs(page.videoSpeed - modelData) < 0.01
                    verticalPadding: 3
                    horizontalPadding: 8
                    onClicked: {
                        page.videoSpeed = modelData
                        page.markParamsDirty()
                    }
                }
            }
        }

        AppSlider {
            id: videoSpeedSlider
            Layout.fillWidth: true
            from: 0.25
            to: 4.0
            stepSize: 0.05
            value: page.videoSpeed
            onMoved: {
                page.videoSpeed = Math.round(value * 20) / 20
                page.markParamsDirty()
            }
        }

        Label {
            visible: speedCard.canSpeedVideo
                     && page.selectedVideoCodecId() === "copy"
                     && Math.abs(page.videoSpeed - 1.0) > 0.001
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("convert.speedCopyWarn"))
            color: "#E59400"
            font.pixelSize: 11
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: theme.borderColor
    }

    // Audio Speed & Stretch/Resample mode
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        enabled: speedCard.canSpeedAudio
        opacity: enabled ? 1.0 : 0.55

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                text: (i18n.locale, i18n.tr("convert.audioSpeed"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("convert.help.audioSpeed"))
            }
            Item { Layout.fillWidth: true }
            PillButton {
                visible: speedCard.canSpeedVideo && Math.abs(page.audioSpeed - page.videoSpeed) > 0.001
                text: (i18n.locale, i18n.tr("convert.syncAudioSpeed"))
                verticalPadding: 2
                horizontalPadding: 7
                onClicked: {
                    page.audioSpeed = page.videoSpeed
                    page.markParamsDirty()
                }
            }
            Label {
                text: page.audioSpeed.toFixed(2) + "×"
                color: theme.textColor
                font.pixelSize: 12
                font.family: "monospace"
                font.weight: Font.DemiBold
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 5
            Repeater {
                model: speedCard.speedPresets
                delegate: PillButton {
                    text: modelData + "×"
                    active: Math.abs(page.audioSpeed - modelData) < 0.01
                    verticalPadding: 3
                    horizontalPadding: 8
                    onClicked: {
                        page.audioSpeed = modelData
                        page.markParamsDirty()
                    }
                }
            }
        }

        AppSlider {
            id: audioSpeedSlider
            Layout.fillWidth: true
            from: 0.25
            to: 4.0
            stepSize: 0.05
            value: page.audioSpeed
            onMoved: {
                page.audioSpeed = Math.round(value * 20) / 20
                page.markParamsDirty()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("convert.audioSpeedMode"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("convert.help.audioSpeed"))
            }
            Item { Layout.fillWidth: true }
            PillButton {
                text: (i18n.locale, i18n.tr("convert.speedMode.stretch"))
                active: page.audioSpeedMode === "stretch"
                verticalPadding: 3
                horizontalPadding: 9
                onClicked: {
                    page.audioSpeedMode = "stretch"
                    page.markParamsDirty()
                }
            }
            PillButton {
                text: (i18n.locale, i18n.tr("convert.speedMode.resample"))
                active: page.audioSpeedMode === "resample"
                verticalPadding: 3
                horizontalPadding: 9
                onClicked: {
                    page.audioSpeedMode = "resample"
                    page.markParamsDirty()
                }
            }
        }

        Label {
            visible: speedCard.canSpeedAudio
                     && page.selectedAudioCodecId() === "copy"
                     && Math.abs(page.audioSpeed - 1.0) > 0.001
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("convert.speedCopyWarn"))
            color: "#E59400"
            font.pixelSize: 11
        }
    }
}
