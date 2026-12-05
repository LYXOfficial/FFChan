import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import "../../components"

// Bounded-FBO 60 FPS GPU video stage: zoom/flip outer, rotate/FX/crop inner.
Item {
    id: videoStage
    required property var page
    // The MediaPlayer drives this VideoOutput directly.
    readonly property alias surface: videoSurface

    z: 2
    visible: page.inputPath.length > 0 && page.mediaInfo.hasVideo
    readonly property real rawW: Math.max(1, page.previewSizeInfo.w || parent.width)
    readonly property real rawH: Math.max(1, page.previewSizeInfo.h || parent.height)
    // Cap internal VideoOutput FBO at <= 1920px so zooming 4K to 800% NEVER reallocates or explodes GPU memory!
    readonly property real baseScale: Math.min(1.0, 1920.0 / Math.max(1, rawW, rawH))
    readonly property real baseW: Math.max(1, Math.round(rawW * baseScale))
    readonly property real baseH: Math.max(1, Math.round(rawH * baseScale))
    readonly property real zoomRatio: page.videoZoom / baseScale

    width: baseW
    height: baseH
    x: (parent.width - width) / 2 + page.videoPanX
    y: (parent.height - height) / 2 + page.videoPanY

    // Outer screen-space Flip + Zoom (applied AFTER inner rotation to match FFmpeg transpose -> hflip/vflip!)
    transform: Scale {
        origin.x: videoStage.width / 2
        origin.y: videoStage.height / 2
        xScale: videoStage.zoomRatio * ((!page.bypassVisualFx && page.vFlipH) ? -1 : 1)
        yScale: videoStage.zoomRatio * ((!page.bypassVisualFx && page.vFlipV) ? -1 : 1)
    }

    Item {
        id: videoInner
        anchors.fill: parent
        clip: true
        rotation: page.bypassVisualFx ? 0 : page.vRotateDeg

        Rectangle {
            visible: page.previewSizeInfo.resized && !page.bypassVisualFx && page.aspectMode === "pad"
            anchors.fill: parent
            color: page.padColor
        }

        // Unified 60 FPS GPU Shader Video FX directly on VideoOutput (always-on bounded layer = instant updates even when paused!)
        VideoOutput {
            id: videoSurface
            anchors.fill: parent
            fillMode: (page.previewSizeInfo.resized && !page.bypassVisualFx)
                      ? (page.aspectMode === "pad"
                         ? VideoOutput.PreserveAspectFit
                         : (page.aspectMode === "crop"
                            ? VideoOutput.PreserveAspectCrop
                            : VideoOutput.Stretch))
                      : VideoOutput.Stretch
            onSourceRectChanged: {
                if (sourceRect.width > 0 && sourceRect.height > 0) {
                    page.videoFrameReady = true
                    if (page.pendingFirstFrame) {
                        page.pendingFirstFrame = false
                        page.firstFrameTimer.stop()
                        page.mediaPlayer.pause()
                    }
                }
            }
            layer.enabled: true
            layer.smooth: true
            layer.effect: ShaderEffect {
                fragmentShader: "qrc:/shaders/video_fx.frag.qsb"
                property real uBrightness: page.bypassVisualFx ? 0.0 : (page.vBrightness / 100.0)
                property real uContrast: page.bypassVisualFx ? 1.0 : Math.max(0.1, 1.0 + page.vContrast / 100.0)
                property real uSaturation: page.bypassVisualFx ? 1.0 : Math.max(0.0, 1.0 + page.vSaturation / 100.0)
                property real uFilterMode: page.bypassVisualFx ? 0 : page.vFilterModeInt
                property real uBlur: page.bypassVisualFx ? 0.0 : page.vBlurRadius
                property real uBlurMode: page.vBlurAlgo === "gaussian" ? 0.0 : (page.vBlurAlgo === "box" ? 1.0 : 2.0)
                property real uSharpen: page.bypassVisualFx ? 0.0 : (page.vSharpen / 100.0)
                property size uTexelSize: Qt.size(1.0 / Math.max(1, videoStage.baseW), 1.0 / Math.max(1, videoStage.baseH))
            }
        }

        // Instant Poster Frame shown immediately while a niche format compat proxy is building
        Image {
            visible: !page.videoFrameReady && page.posterImagePath.length > 0
            anchors.fill: parent
            source: page.posterImagePath.length > 0 ? sysfetch.localPathToUrl(page.posterImagePath) : ""
            fillMode: Image.Stretch
            smooth: true
            cache: false
            layer.enabled: visible
            layer.smooth: true
            layer.effect: ShaderEffect {
                fragmentShader: "qrc:/shaders/video_fx.frag.qsb"
                property real uBrightness: page.bypassVisualFx ? 0.0 : (page.vBrightness / 100.0)
                property real uContrast: page.bypassVisualFx ? 1.0 : Math.max(0.1, 1.0 + page.vContrast / 100.0)
                property real uSaturation: page.bypassVisualFx ? 1.0 : Math.max(0.0, 1.0 + page.vSaturation / 100.0)
                property real uFilterMode: page.bypassVisualFx ? 0 : page.vFilterModeInt
                property real uBlur: page.bypassVisualFx ? 0.0 : page.vBlurRadius
                property real uBlurMode: page.vBlurAlgo === "gaussian" ? 0.0 : (page.vBlurAlgo === "box" ? 1.0 : 2.0)
                property real uSharpen: page.bypassVisualFx ? 0.0 : (page.vSharpen / 100.0)
                property size uTexelSize: Qt.size(1.0 / Math.max(1, videoStage.baseW), 1.0 / Math.max(1, videoStage.baseH))
            }
        }

        // Interactive Real-Time Video Crop Box Overlay (dimmed mask + drag + 4 aspect-lockable handles!)
        Item {
            id: videoCropOverlay
            readonly property int cw: parseInt(page.vCropW ? page.vCropW.text : "") || 0
            readonly property int ch: parseInt(page.vCropH ? page.vCropH.text : "") || 0
            readonly property int cx: parseInt(page.vCropX ? page.vCropX.text : "") || 0
            readonly property int cy: parseInt(page.vCropY ? page.vCropY.text : "") || 0
            readonly property real sw: Math.max(1, page.sourceDispW)
            readonly property real sh: Math.max(1, page.sourceDispH)
            readonly property bool editable: page.inspectorTab === 3 && page.studioMode === 0
            visible: !page.bypassVisualFx && cw > 0 && ch > 0
            anchors.fill: parent

            readonly property real rx: Math.max(0, Math.min(width, (cx / sw) * width))
            readonly property real ry: Math.max(0, Math.min(height, (cy / sh) * height))
            readonly property real rw: Math.max(4, Math.min(width - rx, (cw / sw) * width))
            readonly property real rh: Math.max(4, Math.min(height - ry, (ch / sh) * height))
            readonly property real invScale: 1.0 / Math.max(0.15, videoStage.zoomRatio)

            function applyCropPx(nx, ny, nw, nh) {
                const maxW = Math.round(sw)
                const maxH = Math.round(sh)
                const cW = Math.max(16, Math.min(maxW, Math.round(nw)))
                const cH = Math.max(16, Math.min(maxH, Math.round(nh)))
                const cX = Math.max(0, Math.min(maxW - cW, Math.round(nx)))
                const cY = Math.max(0, Math.min(maxH - cH, Math.round(ny)))
                page.vCropX.text = String(cX)
                page.vCropY.text = String(cY)
                page.vCropW.text = String(cW)
                page.vCropH.text = String(cH)
                page.hasUnsavedChanges = true
            }

            // Dimmed outer mask
            Rectangle { x: 0; y: 0; width: parent.width; height: parent.ry; color: Qt.rgba(0, 0, 0, 0.58) }
            Rectangle { x: 0; y: parent.ry + parent.rh; width: parent.width; height: Math.max(0, parent.height - parent.ry - parent.rh); color: Qt.rgba(0, 0, 0, 0.58) }
            Rectangle { x: 0; y: parent.ry; width: parent.rx; height: parent.rh; color: Qt.rgba(0, 0, 0, 0.58) }
            Rectangle { x: parent.rx + parent.rw; y: parent.ry; width: Math.max(0, parent.width - parent.rx - parent.rw); height: parent.rh; color: Qt.rgba(0, 0, 0, 0.58) }

            // Crop border + rule-of-thirds + draggable body
            Rectangle {
                x: parent.rx; y: parent.ry; width: parent.rw; height: parent.rh
                color: "transparent"
                border.width: Math.max(1, 2 * videoCropOverlay.invScale)
                border.color: theme.color

                Rectangle { x: parent.width / 3; y: 0; width: Math.max(1, videoCropOverlay.invScale); height: parent.height; color: Qt.rgba(1, 1, 1, 0.30) }
                Rectangle { x: parent.width * 2 / 3; y: 0; width: Math.max(1, videoCropOverlay.invScale); height: parent.height; color: Qt.rgba(1, 1, 1, 0.30) }
                Rectangle { x: 0; y: parent.height / 3; width: parent.width; height: Math.max(1, videoCropOverlay.invScale); color: Qt.rgba(1, 1, 1, 0.30) }
                Rectangle { x: 0; y: parent.height * 2 / 3; width: parent.width; height: Math.max(1, videoCropOverlay.invScale); color: Qt.rgba(1, 1, 1, 0.30) }

                MouseArea {
                    anchors.fill: parent
                    enabled: videoCropOverlay.editable
                    cursorShape: Qt.SizeAllCursor
                    property real startX: 0; property real startY: 0
                    property real initCx: 0; property real initCy: 0
                    onPressed: (m) => {
                        const p = mapToItem(videoCropOverlay, m.x, m.y)
                        startX = p.x; startY = p.y
                        initCx = videoCropOverlay.cx; initCy = videoCropOverlay.cy
                    }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        const p = mapToItem(videoCropOverlay, m.x, m.y)
                        const dxPx = ((p.x - startX) / videoCropOverlay.width) * videoCropOverlay.sw
                        const dyPx = ((p.y - startY) / videoCropOverlay.height) * videoCropOverlay.sh
                        videoCropOverlay.applyCropPx(initCx + dxPx, initCy + dyPx, videoCropOverlay.cw, videoCropOverlay.ch)
                    }
                }
            }

            // 4 Corner Resize Handles (hold Ctrl / Shift / Alt to lock current aspect ratio)
            Repeater {
                model: [
                    { id: "tl", cx: 0, cy: 0, cur: Qt.SizeFDiagCursor },
                    { id: "tr", cx: 1, cy: 0, cur: Qt.SizeBDiagCursor },
                    { id: "bl", cx: 0, cy: 1, cur: Qt.SizeBDiagCursor },
                    { id: "br", cx: 1, cy: 1, cur: Qt.SizeFDiagCursor }
                ]
                delegate: Rectangle {
                    visible: videoCropOverlay.editable
                    readonly property real hSz: Math.max(10, 14 * videoCropOverlay.invScale)
                    width: hSz; height: hSz; radius: hSz / 2
                    color: theme.color
                    border.width: Math.max(1, 2 * videoCropOverlay.invScale)
                    border.color: "#FFFFFF"
                    x: videoCropOverlay.rx + modelData.cx * videoCropOverlay.rw - width / 2
                    y: videoCropOverlay.ry + modelData.cy * videoCropOverlay.rh - height / 2

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4 * videoCropOverlay.invScale
                        cursorShape: modelData.cur
                        property real startX: 0; property real startY: 0
                        property real iX: 0; property real iY: 0; property real iW: 0; property real iH: 0
                        property real iRatio: 1.0
                        onPressed: (m) => {
                            const p = mapToItem(videoCropOverlay, m.x, m.y)
                            startX = p.x; startY = p.y
                            iX = videoCropOverlay.cx; iY = videoCropOverlay.cy
                            iW = videoCropOverlay.cw; iH = videoCropOverlay.ch
                            iRatio = iH > 0 ? (iW / iH) : 1.0
                        }
                        onPositionChanged: (m) => {
                            if (!pressed) return
                            const p = mapToItem(videoCropOverlay, m.x, m.y)
                            const dx = ((p.x - startX) / videoCropOverlay.width) * videoCropOverlay.sw
                            const dy = ((p.y - startY) / videoCropOverlay.height) * videoCropOverlay.sh
                            const lockAspect = (m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.AltModifier)) !== 0
                            let nx = iX, ny = iY, nw = iW, nh = iH
                            if (modelData.id === "br") {
                                nw = Math.max(16, Math.min(videoCropOverlay.sw - iX, iW + dx))
                                nh = lockAspect ? (nw / iRatio) : Math.max(16, Math.min(videoCropOverlay.sh - iY, iH + dy))
                                if (lockAspect && iY + nh > videoCropOverlay.sh) { nh = videoCropOverlay.sh - iY; nw = nh * iRatio }
                            } else if (modelData.id === "tl") {
                                nw = Math.max(16, Math.min(iX + iW, iW - dx))
                                nh = lockAspect ? (nw / iRatio) : Math.max(16, Math.min(iY + iH, iH - dy))
                                if (lockAspect && nh > iY + iH) { nh = iY + iH; nw = nh * iRatio }
                                nx = iX + iW - nw; ny = iY + iH - nh
                            } else if (modelData.id === "tr") {
                                nw = Math.max(16, Math.min(videoCropOverlay.sw - iX, iW + dx))
                                nh = lockAspect ? (nw / iRatio) : Math.max(16, Math.min(iY + iH, iH - dy))
                                if (lockAspect && nh > iY + iH) { nh = iY + iH; nw = nh * iRatio }
                                ny = iY + iH - nh
                            } else if (modelData.id === "bl") {
                                nw = Math.max(16, Math.min(iX + iW, iW - dx))
                                nh = lockAspect ? (nw / iRatio) : Math.max(16, Math.min(videoCropOverlay.sh - iY, iH + dy))
                                if (lockAspect && iY + nh > videoCropOverlay.sh) { nh = videoCropOverlay.sh - iY; nw = nh * iRatio }
                                nx = iX + iW - nw
                            }
                            videoCropOverlay.applyCropPx(nx, ny, nw, nh)
                        }
                    }
                }
            }
        }
    }
    // Burn-in subtitle preview: QML approximations of libass.
    // Main + optional secondary (bilingual) cue layers; text comes
    // from the per-track cue cache (no ffmpeg on playhead ticks).
    SubtitleCueOverlay {
        id: subtitlePreviewOverlay
        objectName: "subtitlePreviewOverlay"
        anchors.fill: parent
        z: 3
        text: page.subtitlePreviewText
        style: page.subtitlePreviewStyle
        scaleFactor: Math.max(0.35, Math.min(4.0, height / 288.0))
        visible: page.subtitleBurnMode && text.length > 0
                 && page.inputPath.length > 0
    }

    SubtitleCueOverlay {
        id: subtitlePreviewSubOverlay
        objectName: "subtitlePreviewSubOverlay"
        anchors.fill: parent
        z: 3
        text: page.subtitlePreviewSubText
        style: page.subtitlePreviewSubStyle
        scaleFactor: subtitlePreviewOverlay.scaleFactor
        stackOffsetPx: (subtitlePreviewOverlay.visible
                        && subtitlePreviewOverlay.verticalKind === "bottom"
                        && verticalKind === "bottom")
                       ? Math.max(0, (subtitlePreviewOverlay.verticalMargin
                                      + subtitlePreviewOverlay.cueHeightPx
                                      + 2 * scaleFactor) - verticalMargin)
                       : 0
        visible: page.subtitleBurnMode && text.length > 0
                 && page.inputPath.length > 0
    }
}
