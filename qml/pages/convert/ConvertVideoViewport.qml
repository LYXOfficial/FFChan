import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"
import "../../components/PanClamp.js" as PanClamp

// Preview viewport: empty state, pan/zoom surface, audio placeholder and the
// overlaid status/zoom bars. Shared geometry source for the page math.
Rectangle {
    id: videoViewport
    required property var page
    readonly property alias surface: stage.surface

    Layout.fillWidth: true
    Layout.fillHeight: true
    radius: 14
    color: page.hasVisualPreview ? "#0E1015" : theme.subtleColor
    border.width: 1; border.color: theme.borderColor
    clip: true

    readonly property bool visualActive: page.hasVisualPreview
    readonly property real stageRawW: stage.rawW
    readonly property real stageRawH: stage.rawH
    onVisualActiveChanged: if (visualActive && page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(width, height)
    onStageRawWChanged: if (visualActive && page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(width, height)
    onStageRawHChanged: if (visualActive && page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(width, height)
    onWidthChanged: if (page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(width, height)
    onHeightChanged: if (page.videoAutoFit) page.videoZoom = page.computeVideoFitScale(width, height)

    readonly property bool videoRotated90: !page.bypassVisualFx && (Math.abs(page.vRotateDeg) % 180) === 90
    readonly property real dispW: (videoRotated90 ? stage.rawH : stage.rawW) * page.videoZoom
    readonly property real dispH: (videoRotated90 ? stage.rawW : stage.rawH) * page.videoZoom
    readonly property real maxPanX: page.hasVisualPreview ? PanClamp.maxOffset(dispW, width) : 0
    readonly property real maxPanY: page.hasVisualPreview ? PanClamp.maxOffset(dispH, height) : 0

    function clampVideoPan() {
        const cx = PanClamp.clamp(page.videoPanX, maxPanX)
        const cy = PanClamp.clamp(page.videoPanY, maxPanY)
        if (cx !== page.videoPanX) page.videoPanX = cx
        if (cy !== page.videoPanY) page.videoPanY = cy
    }
    onMaxPanXChanged: clampVideoPan()
    onMaxPanYChanged: clampVideoPan()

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
        readonly property bool canPan: videoViewport.maxPanX > 0.5 || videoViewport.maxPanY > 0.5
        cursorShape: page.hasVisualPreview
                     ? (canPan ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor)
                     : Qt.PointingHandCursor
        property real sx: 0; property real sy: 0; property real px0: 0; property real py0: 0; property bool dragged: false

        onWheel: (wheel) => {
            if (!page.hasVisualPreview) return
            page.setVideoZoom(page.videoZoom * (wheel.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15)))
        }
        onPressed: (m) => { sx = m.x; sy = m.y; px0 = page.videoPanX; py0 = page.videoPanY; dragged = false }
        onPositionChanged: (m) => {
            if (!pressed || !page.hasVisualPreview) return
            if (Math.abs(m.x - sx) > 4 || Math.abs(m.y - sy) > 4) dragged = true
            if (dragged) {
                page.videoPanX = PanClamp.clamp(px0 + (m.x - sx), videoViewport.maxPanX)
                page.videoPanY = PanClamp.clamp(py0 + (m.y - sy), videoViewport.maxPanY)
            }
        }
        onReleased: { if (!dragged) page.togglePlayback() }
    }

    ConvertVideoStage {
        id: stage
        page: videoViewport.page
    }

    ColumnLayout {
        visible: page.inputPath.length > 0 && !page.hasVisualPreview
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
