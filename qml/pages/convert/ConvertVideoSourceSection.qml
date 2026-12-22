import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Hardware-decode card, synthetic-video hint, video codec combo and constraint hint.
ColumnLayout {
    required property var page
    readonly property bool encodingVideo: {
        const vc = page.selectedVideoCodecId()
        return vc !== "none" && vc !== "copy" && !ffmpeg.isAudioOnlyContainer(page.currentContainer())
    }
    Layout.fillWidth: true
    spacing: 12
    Card {
        objectName: "hwDecodeCard"
        Layout.fillWidth: true
        // Audio-only sources have no picture stream to decode, so the
        // whole hardware-decode block is hidden for them.
        visible: !ffmpeg.isAudioOnlyContainer(page.currentContainer()) &&
                 page.allowVideoTools
        subtle: true
        contentPadding: 10; contentSpacing: 4

        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                Layout.fillWidth: true; spacing: 2
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label {
                        text: (i18n.locale, i18n.tr("convert.hwDecodeToggle"))
                        color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
                    }
                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hwDecode")) }
                }
                Label {
                    readonly property string activeApi: ffmpeg.activeHwApi()
                    text: !ffmpeg.hwAccelAvailable
                          ? (i18n.locale, i18n.tr("convert.hwDecodeNone"))
                          : page.useHwDecode
                            ? (activeApi.toUpperCase() + " · " + (i18n.locale, i18n.tr("convert.hwDecodeActive")))
                            : (i18n.locale, i18n.tr("convert.swDecodeActive"))
                    color: (page.useHwDecode && ffmpeg.hwAccelAvailable)
                           ? theme.accentTextColor : theme.mutedTextColor
                    font.pixelSize: 11
                }
            }
            AppSwitch {
                objectName: "hwDecodeSwitch"
                enabled: ffmpeg.hwAccelAvailable
                checked: page.useHwDecode && ffmpeg.hwAccelAvailable
                onToggled: {
                    page.useHwDecode = checked
                    ffmpeg.applyPlaybackHwDecode(checked)
                    if (page.inputPath.length > 0 && page.mediaInfo.hasVideo === true &&
                        page.activePlaybackPath.length > 0) {
                        const wasPlaying = page.mediaPlayer.playbackState === MediaPlayer.PlayingState
                        const savedPos = page.mediaPlayer.position
                        const url = sysfetch.localPathToUrl(page.activePlaybackPath)
                        page.mediaPlayer.stop()
                        page.mediaPlayer.source = ""
                        page.mediaPlayer.source = url
                        page.mediaPlayer.position = savedPos
                        // Keep the saved playhead authoritative: the
                        // first-frame callback must restore it, not 0:00.
                        page.pendingResumeMs = wasPlaying ? 0 : savedPos
                        if (wasPlaying) {
                            page.mediaPlayer.play()
                        } else {
                            page.pendingFirstFrame = true
                            page.mediaPlayer.play()
                        }
                    }
                }
            }
        }
    }

    Label {
        Layout.fillWidth: true
        visible: page.syntheticVideoActive
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("convert.syntheticVideoHint"))
        color: theme.accentTextColor; font.pixelSize: 11
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 5
        Label { text: (i18n.locale, i18n.tr("convert.videoCodec")); color: theme.mutedTextColor; font.pixelSize: 12 }
        AppComboBox {
            id: videoCodecBox
            Layout.fillWidth: true
            model: page.videoCodecOptions
            textRole: "label"
            enabled: !ffmpeg.isAudioOnlyContainer(page.currentContainer())
            onCurrentIndexChanged: {
                if (page.syncingCodecs) return
                page.syncPresetsForCodec()
                page.refreshSubtitlePlanState()
                page.markParamsDirty()
            }
        }
    }

    Label {
        Layout.fillWidth: true
        visible: page.codecConstraintHint.length > 0
        wrapMode: Text.WordWrap
        text: page.codecConstraintHint
        color: theme.accentTextColor; font.pixelSize: 11
    }

    Component.onCompleted: page.videoCodecBox = videoCodecBox
}
