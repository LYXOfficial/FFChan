import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Preview viewport: empty state, pan/zoom surface, audio placeholder and the
// overlaid status/zoom bars. Shared geometry source for the page math.
Rectangle {
    id: videoViewport
    required property var page
    readonly property alias surface: stage.surface

    Layout.fillWidth: true
    Layout.fillHeight: true
    radius: 14
    color: (page.inputPath.length > 0 && page.mediaInfo.hasVideo) ? "#0E1015" : theme.subtleColor
    border.width: 1; border.color: theme.borderColor
    clip: true

    onWidthChanged: if (page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(width, height)
    onHeightChanged: if (page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(width, height)

    ColumnLayout {
        visible: page.inputPath.length === 0
        anchors.centerIn: parent
        spacing: 10
        Rectangle {
            Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 54; Layout.preferredHeight: 54; radius: 27
            color: theme.accentSoftColor
            FaIcon { anchors.centerIn: parent; name: "play-circle"; size: 22; color: theme.accentTextColor }
        }
        Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("convert.dropTitle")); color: theme.textColor; font.pixelSize: 15; font.weight: Font.DemiBold }
        Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("convert.dropSubtitle")); color: theme.mutedTextColor; font.pixelSize: 12 }
        PillButton { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 4; iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.browse")); onClicked: page.browseInput() }
    }

    MouseArea {
        anchors.fill: parent
        z: 1
        enabled: page.inputPath.length > 0
        cursorShape: page.mediaInfo.hasVideo ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.PointingHandCursor
        property real sx: 0; property real sy: 0; property real px0: 0; property real py0: 0; property bool dragged: false

        onWheel: (wheel) => {
            if (!page.mediaInfo.hasVideo) return
            page.setVideoZoom(page.videoZoom * (wheel.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15)))
        }
        onPressed: (m) => { sx = m.x; sy = m.y; px0 = page.videoPanX; py0 = page.videoPanY; dragged = false }
        onPositionChanged: (m) => {
            if (!pressed || !page.mediaInfo.hasVideo) return
            if (Math.abs(m.x - sx) > 4 || Math.abs(m.y - sy) > 4) dragged = true
            if (dragged) { page.videoPanX = px0 + (m.x - sx); page.videoPanY = py0 + (m.y - sy) }
        }
        onReleased: { if (!dragged) page.togglePlayback() }
    }

    ConvertVideoStage {
        id: stage
        page: videoViewport.page
    }

    ColumnLayout {
        visible: page.inputPath.length > 0 && !page.mediaInfo.hasVideo
        z: 2
        anchors.centerIn: parent
        spacing: 10
        Rectangle {
            Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 72; Layout.preferredHeight: 72; radius: 20
            color: theme.accentSoftColor; border.width: 1; border.color: theme.accentBorderColor
            FaIcon { anchors.centerIn: parent; name: "music"; size: 28; color: theme.accentTextColor }
        }
        Label { Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: 320; text: sysfetch.fileName(page.inputPath); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideMiddle }
        Label {
            Layout.alignment: Qt.AlignHCenter
            text: (page.mediaInfo.audioCodec || "").toUpperCase()
                  + (page.mediaInfo.sampleRate ? (" · " + page.mediaInfo.sampleRate + " Hz") : "")
                  + (page.mediaInfo.channels ? (" · " + page.mediaInfo.channels + "ch") : "")
            color: theme.mutedTextColor; font.pixelSize: 12
        }
    }

    ConvertPreviewOverlays {
        page: videoViewport.page
        anchors.fill: parent
        z: 30
    }
}
