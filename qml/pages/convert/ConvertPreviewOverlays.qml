import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import "../../components"

// Preview status pill (top-left) and original-video/zoom bar (top-right).
Item {
    required property var page

Rectangle {
    readonly property bool syntheticPreviewActive: !page.mediaInfo.hasVideo && page.hasVisualPreview
    visible: ffmpeg.compatProxyBusy || page.compatProxyPath.length > 0 ||
             page.showingReversePreview || ffmpeg.previewBusy ||
             (page.audioMixActive && ffmpeg.liveMixActive) || syntheticPreviewActive
    z: 30
    anchors.top: parent.top; anchors.left: parent.left; anchors.margins: 10
    height: 34; width: fxBannerRow.implicitWidth + 18; radius: 17
    color: theme.surfaceColor
    border.width: 1; border.color: theme.accentBorderColor

    RowLayout {
        id: fxBannerRow
        anchors.centerIn: parent; spacing: 8
        FaIcon {
            name: (ffmpeg.compatProxyBusy || ffmpeg.previewBusy) ? "sync"
                  : page.showingReversePreview ? "history"
                  : (page.audioMixActive && ffmpeg.liveMixActive) ? "sliders-h"
                  : (!page.mediaInfo.hasVideo && page.hasVisualPreview) ? "music" : "check-circle"
            size: 12; color: theme.accentTextColor
        }
        Label {
            text: ffmpeg.compatProxyBusy
                  ? ((i18n.locale, i18n.tr("convert.compatProxyBuilding")) + (ffmpeg.compatProxyProgress > 0.01 ? (" " + Math.round(ffmpeg.compatProxyProgress * 100) + "%") : ""))
                  : ffmpeg.previewBusy
                    ? (i18n.locale, i18n.tr("convert.previewRendering"))
                    : page.showingReversePreview
                      ? ((page.reverseVideo || page.reverseAudio)
                         ? (i18n.locale, i18n.tr("convert.reversePreviewActive"))
                         : (i18n.locale, i18n.tr("convert.speedPreviewActive")))
                      : (page.audioMixActive && ffmpeg.liveMixActive)
                        ? (i18n.locale, i18n.tr("convert.liveMixBadge"))
                        : (!page.mediaInfo.hasVideo && page.hasVisualPreview)
                          ? (i18n.locale, i18n.tr("convert.syntheticVideoHint"))
                          : (i18n.locale, i18n.tr("convert.compatProxyActive"))
            color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
        }
        PillButton {
            visible: page.showingReversePreview && !ffmpeg.previewBusy
            text: (i18n.locale, i18n.tr("convert.backToSource"))
            verticalPadding: 3; horizontalPadding: 8
            onClicked: page.exitReversePreview()
        }
    }
}

// Elevated Original Video Toggle + Zoom & Reset Bar (Top-Right, always clickable above MouseArea!)
Rectangle {
    visible: page.inputPath.length > 0
    z: 30
    anchors.top: parent.top; anchors.right: parent.right; anchors.margins: 10
    height: 36; width: vZoomRow.implicitWidth + 12; radius: 18
    color: theme.surfaceColor
    border.width: 1; border.color: theme.borderColor

    RowLayout {
        id: vZoomRow
        anchors.centerIn: parent; spacing: 4
        PillButton {
            iconName: "eye"
            text: (i18n.locale, i18n.tr("convert.showOriginal"))
            active: page.showOriginalVideo
            verticalPadding: 4; horizontalPadding: 9
            onClicked: {
                if (page.showingReversePreview) page.exitReversePreview()
                page.showOriginalVideo = !page.showOriginalVideo
            }
        }
        Rectangle {
            visible: page.hasVisualPreview
            Layout.preferredWidth: 1
            Layout.preferredHeight: 16
            Layout.leftMargin: 2; Layout.rightMargin: 2
            color: theme.borderColor
        }
        PillButton { visible: page.hasVisualPreview; iconName: "search-minus"; verticalPadding: 4; horizontalPadding: 8; onClicked: page.setVideoZoom(page.videoZoom / 1.25) }
        PillButton {
            visible: page.hasVisualPreview
            text: Math.round(page.videoZoom * 100) + "%"
            active: Math.abs(page.videoZoom - 1.0) < 0.01
            verticalPadding: 4; horizontalPadding: 8
            onClicked: { page.setVideoZoom(1.0); page.videoPanX = 0; page.videoPanY = 0 }
        }
        PillButton { visible: page.hasVisualPreview; iconName: "search-plus"; verticalPadding: 4; horizontalPadding: 8; onClicked: page.setVideoZoom(page.videoZoom * 1.25) }
        PillButton {
            visible: page.hasVisualPreview
            iconName: "compress"
            active: page.videoAutoFit && page.videoPanX === 0 && page.videoPanY === 0
            verticalPadding: 4; horizontalPadding: 8
            onClicked: page.resetVideoView()
        }
    }
}

// Live Playback FPS Pill (hidden when paused/stopped)
Rectangle {
    visible: page.mediaInfo.hasVideo === true
             && page.mediaPlayer !== null
             && page.mediaPlayer.playbackState === MediaPlayer.PlayingState
             && !page.pendingFirstFrame
             && page.livePlaybackFps > 0
    z: 30
    anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.margins: 10
    height: 28; width: fpsRow.implicitWidth + 16; radius: 14
    color: theme.surfaceColor
    border.width: 1; border.color: theme.borderColor

    RowLayout {
        id: fpsRow
        anchors.centerIn: parent; spacing: 6
        Rectangle { width: 6; height: 6; radius: 3; color: theme.accentTextColor }
        Label {
            text: page.livePlaybackFps.toFixed(1) + " fps"
            color: theme.textColor; font.family: "monospace"; font.pixelSize: 11; font.weight: Font.DemiBold
        }
    }
}
}
