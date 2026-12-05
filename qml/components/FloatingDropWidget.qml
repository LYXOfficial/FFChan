import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import "FloatingWidgetLogic.js" as Logic

// lint:allow-long-file: the orb/panel drag-expand state machine reads as one unit and must stay in step

// Always-on floating widget shown while FFChan stays resident in the
// background: files dropped on it are routed into the main window, a click
// expands the panel with the recent drops, dragging moves it.
//
// On a layer-shell session the window is moved through a temporary fullscreen
// drag surface: only then are the pointer coordinates reported to QML screen
// coordinates. Both the grow-in and shrink-out of that surface are split in two
// steps (resize first, then move) so the compositor never commits a buffer of
// the old size together with new margins.
Window {
    id: widget

    readonly property bool windowsHost: Qt.platform.os === "windows"
    // 14 matches the padding the QML orb shadow needs inside the surface.
    readonly property int orbMargin: 14
    readonly property int panelPad: windowsHost ? 14 : 0
    readonly property int orbSize: 50 + orbMargin * 2
    readonly property int panelWidth: 320
    readonly property int dragThreshold: 6
    readonly property bool wayland: appShell.waylandSession
    readonly property bool layerShell: appShell.layerShellActive
    readonly property bool dragging: layerDragging || windowDragging
    // True while the surface actually covers the panel rect. Keyed on the real
    // surface size, not on panelShown: during a compositor round trip the flags
    // are already flipped while the old geometry is still on screen.
    readonly property bool panelSurface: layerShell
        ? (width > orbSize + 1 || height > orbSize + 1)
        : panelShown
    // Screen position of the item-coordinate origin (top-left of the surface).
    readonly property int surfaceOriginX: layerShell ? (dragSurfaceOn ? 0 : surfaceX) : 0
    readonly property int surfaceOriginY: layerShell ? (dragSurfaceOn ? 0 : surfaceY) : 0
    // Absolute screen geometry of the orb and the panel. All item positions are
    // derived from these, so moving the surface never moves the content by hand.
    readonly property int orbAbsX: (layerDragging || dragSurfaceOn) ? dragOrbAbsX
                                    : (panelShown ? panelPosX + anchorX : Math.max(0, appShell.layerX))
    readonly property int orbAbsY: (layerDragging || dragSurfaceOn) ? dragOrbAbsY
                                    : (panelShown ? panelPosY + anchorY : Math.max(0, appShell.layerY))
    readonly property int panelAbsX: (layerDragging || dragSurfaceOn) ? dragPanelAbsX : panelPosX
    readonly property int panelAbsY: (layerDragging || dragSurfaceOn) ? dragPanelAbsY : panelPosY

    flags: layerShell
           ? Qt.FramelessWindowHint
           : (Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus)
    color: "transparent"
    title: "FFChanWidget"
    visible: false
    width: orbSize
    height: orbSize

    Binding { target: widget; property: "width"; when: !widget.layerShell; value: widget.panelShown ? widget.panelWidth + widget.panelPad * 2 : widget.orbSize }
    Binding { target: widget; property: "height"; when: !widget.layerShell; value: widget.panelShown ? Math.round(panel.implicitHeight) + widget.panelPad * 2 : widget.orbSize }

    property bool expanded: false
    property bool panelShown: false
    property bool pendingExpand: false
    property int pendingExpandW: 0
    property int pendingExpandH: 0
    property real panelProgress: 0.0
    property bool sawActive: false
    property int anchorX: 0
    property int anchorY: 0
    property bool pressed: false
    property bool moved: false
    property bool layerDragging: false
    property bool windowDragging: false
    property bool dragSurfaceArmed: false
    property bool dragSurfaceOn: false
    property bool dragShrinking: false
    property int dragGrowW: 0
    property int dragGrowH: 0
    property int dragShrinkW: 0
    property int dragShrinkH: 0
    property int pressLocalX: 0
    property int pressLocalY: 0
    property int pressGlobalX: 0
    property int pressGlobalY: 0
    property int dragOriginX: 0
    property int dragOriginY: 0
    property int orbX: 0
    property int orbY: 0
    property int panelPosX: 0
    property int panelPosY: 0
    property int dragOrbAbsX: 0
    property int dragOrbAbsY: 0
    property int dragPanelAbsX: 0
    property int dragPanelAbsY: 0
    property int surfaceX: 0
    property int surfaceY: 0

    onClosing: (close) => { close.accepted = false; appShell.setWidgetEnabled(false) }
    onVisibleChanged: {
        if (!visible) {
            endLayerDrag()
            layerDragging = false
            windowDragging = false
            pendingExpand = false
            if (expanded || panelShown) {
                expanded = false
                panelShown = false
                panelProgress = 0.0
            }
        } else if (widget.layerShell) {
            surfaceX = Math.max(0, appShell.layerX)
            surfaceY = Math.max(0, appShell.layerY)
        }
        syncLinuxShadow()
    }
    onPanelShownChanged: syncLinuxShadow()
    onPanelProgressChanged: syncLinuxShadow()
    onWidthChanged: {
        checkPendingExpand()
        checkLayerSurfaceSize()
        syncLinuxShadow()
    }
    onHeightChanged: {
        checkPendingExpand()
        checkLayerSurfaceSize()
        if (!layerShell && panelShown && !windowDragging)
            clampIntoScreen()
        syncLinuxShadow()
    }
    onActiveChanged: {
        if (active) {
            sawActive = true
            return
        }
        if (sawActive)
            collapseIfUnpinned()
    }

    function collapseIfUnpinned() {
        if (widget.expanded && !widgetMenu.opened && !widget.dragging && !dropArea.containsDrag)
            widget.setExpanded(false)
    }

    // The compositor shadow belongs to the whole surface, so it must always be
    // sized for what the surface is right now. During the drag surface it can't
    // be used at all (it would cover the screen), and the orb paints its own.
    function syncLinuxShadow() {
        if (widget.windowsHost)
            return
        // Only the panel card uses the compositor shadow, and only when the
        // surface is really panel sized and no drag surface is in the way.
        // The orb paints its own shadow in QML.
        const panelReady = !widget.visible ? false
            : (!widget.dragSurfaceOn && !widget.dragSurfaceArmed && widget.panelSurface
               && widget.expanded && widget.panelShown && widget.panelProgress >= 0.999)
        appShell.updateWindowShadow(widget, 16, 0, panelReady)
    }

    Timer {
        id: expandConfigureTimeout
        interval: 80
        repeat: false
        onTriggered: widget.finishPendingExpand()
    }

    Timer {
        id: dragGrowTimer
        interval: 160
        repeat: false
        onTriggered: widget.abortLayerDragSurface()
    }

    Timer {
        id: dragShrinkTimer
        interval: 240
        repeat: false
        onTriggered: {
            if (widget.dragShrinking)
                widget.finishLayerDragSurface()
        }
    }

    NumberAnimation {
        id: expandAnim
        target: widget
        property: "panelProgress"
        to: 1.0
        duration: 170
        easing.type: Easing.OutCubic
    }

    NumberAnimation {
        id: collapseAnim
        target: widget
        property: "panelProgress"
        to: 0.0
        duration: 140
        easing.type: Easing.OutCubic
        onFinished: {
            if (widget.expanded || widget.panelProgress > 0.001)
                return
            // The panel content is already fully transparent, so the surface can
            // be pinned to the orb rect and shrunk in one go: the orb lands on
            // its anchor (item 0,0) while the buffer is still the panel size.
            widget.panelShown = false
            if (widget.layerShell) {
                widget.surfaceX = Math.max(0, appShell.layerX)
                widget.surfaceY = Math.max(0, appShell.layerY)
                appShell.setLayerWidgetRect(widget.surfaceX, widget.surfaceY,
                                            widget.orbSize, widget.orbSize)
            } else if (!widget.wayland) {
                widget.x = widget.orbX
                widget.y = widget.orbY
                appShell.setWidgetInteractive(false)
            }
        }
    }

    // --- layer-shell drag surface ------------------------------------------
    // 1. beginLayerDragSurface: grow the surface in place (margins untouched);
    // 2. checkLayerSurfaceSize -> enterLayerDragSurface: margins to (0,0), so
    //    item coordinates become screen coordinates;
    // 3. on release: endLayerDrag shrinks the surface in place, then
    //    finishLayerDrag moves it onto the final rect together with the small
    //    buffer.
    function beginLayerDragSurface() {
        const b = appShell.widgetScreenBounds()
        widget.dragGrowW = Math.round(b.width)
        widget.dragGrowH = Math.round(b.height)
        widget.dragShrinking = false
        widget.dragSurfaceArmed = true
        // The panel keeps the compositor shadow while expanded; drop it before
        // the surface grows, otherwise it would be stretched fullscreen.
        widget.syncLinuxShadow()
        appShell.beginLayerDrag()
        dragGrowTimer.restart()
    }

    function enterLayerDragSurface() {
        dragGrowTimer.stop()
        widget.dragSurfaceArmed = false
        widget.dragSurfaceOn = true
        widget.surfaceX = 0
        widget.surfaceY = 0
        appShell.enterLayerDragSurface()
        widget.syncLinuxShadow()
    }

    function requestLayerDragEnd(orbAbsX, orbAbsY, expanded, panelX, panelY, panelW, panelH) {
        dragGrowTimer.stop()
        widget.dragShrinking = true
        widget.dragShrinkW = expanded ? panelW : widget.orbSize
        widget.dragShrinkH = expanded ? panelH : widget.orbSize
        widget.panelPosX = expanded ? panelX : widget.panelPosX
        widget.panelPosY = expanded ? panelY : widget.panelPosY
        widget.syncLinuxShadow()
        appShell.endLayerDrag(orbAbsX, orbAbsY, expanded, panelX, panelY, panelW, panelH)
        if (widget.width <= widget.dragShrinkW + 2 && widget.height <= widget.dragShrinkH + 2)
            widget.finishLayerDragSurface()
        else
            dragShrinkTimer.restart()
    }

    function finishLayerDragSurface() {
        dragGrowTimer.stop()
        dragShrinkTimer.stop()
        const wasPanel = widget.panelShown
        widget.dragSurfaceArmed = false
        widget.dragSurfaceOn = false
        widget.dragShrinking = false
        appShell.finishLayerDrag()
        widget.surfaceX = wasPanel ? widget.panelPosX : Math.max(0, appShell.layerX)
        widget.surfaceY = wasPanel ? widget.panelPosY : Math.max(0, appShell.layerY)
        widget.syncLinuxShadow()
    }

    function abortLayerDragSurface() {
        if (!widget.dragSurfaceArmed && !widget.dragSurfaceOn)
            return
        dragGrowTimer.stop()
        widget.layerDragging = false
        widget.dragSurfaceArmed = false
        widget.dragShrinking = true
        widget.dragShrinkW = widget.panelShown ? widget.panelWidth + widget.panelPad * 2 : widget.orbSize
        widget.dragShrinkH = widget.panelShown ? Math.round(panel.implicitHeight) + widget.panelPad * 2 : widget.orbSize
        widget.syncLinuxShadow()
        appShell.endLayerDrag(widget.orbX, widget.orbY, widget.panelShown,
                              widget.panelPosX, widget.panelPosY,
                              widget.panelWidth + widget.panelPad * 2,
                              Math.round(panel.implicitHeight) + widget.panelPad * 2)
        if (widget.width <= widget.dragShrinkW + 2 && widget.height <= widget.dragShrinkH + 2)
            widget.finishLayerDragSurface()
        else
            dragShrinkTimer.restart()
    }

    function endLayerDrag() {
        if (!widget.layerShell)
            return
        dragGrowTimer.stop()
        dragShrinkTimer.stop()
        if (widget.dragSurfaceArmed || widget.dragSurfaceOn || widget.dragShrinking)
            appShell.cancelLayerDrag()
        widget.dragSurfaceArmed = false
        widget.dragSurfaceOn = false
        widget.dragShrinking = false
    }

    function checkLayerSurfaceSize() {
        if (!widget.layerShell)
            return
        if (widget.dragSurfaceArmed) {
            // A compositor may refuse a surface larger than the remaining screen
            // area, in which case a partial grow is already enough: entering the
            // drag surface re-requests the full size with margins at (0,0).
            const full = widget.width >= widget.dragGrowW - 4 && widget.height >= widget.dragGrowH - 4
            const grown = widget.width >= widget.orbSize * 3 && widget.height >= widget.orbSize * 3
            if (full || grown)
                widget.enterLayerDragSurface()
            return
        }
        if (widget.dragShrinking && widget.width <= widget.dragShrinkW + 2
                && widget.height <= widget.dragShrinkH + 2)
            widget.finishLayerDragSurface()
    }

    function checkPendingExpand() {
        if (widget.pendingExpand && widget.width >= widget.pendingExpandW - 2 && widget.height >= widget.pendingExpandH - 2)
            finishPendingExpand()
    }

    function finishPendingExpand() {
        if (!widget.pendingExpand)
            return
        widget.pendingExpand = false
        expandConfigureTimeout.stop()
        if (!widget.expanded)
            return
        if (widget.layerShell) {
            // The surface has been grown in place; now move it under the panel
            // rect in the same commit as the panel-sized buffer.
            widget.surfaceX = widget.panelPosX
            widget.surfaceY = widget.panelPosY
            appShell.setLayerWidgetRect(widget.panelPosX, widget.panelPosY,
                                        widget.panelWidth + widget.panelPad * 2,
                                        Math.round(panel.implicitHeight) + widget.panelPad * 2)
        }
        widget.panelShown = true
        widget.sawActive = false
        expandAnim.start()
        appShell.setLayerInteractive(true)
    }

    function setExpanded(value) {
        if (widget.expanded === value)
            return
        if (value) {
            collapseAnim.stop()
            const panelW = widget.panelWidth + widget.panelPad * 2
            const panelH = Math.round(panel.implicitHeight) + widget.panelPad * 2
            if (!widget.panelShown) {
                if (widget.layerShell) {
                    widget.orbX = appShell.layerX >= 0 ? appShell.layerX : 8
                    widget.orbY = appShell.layerY >= 0 ? appShell.layerY : 8
                    const rect = Logic.computePanelRect(widget, appShell, widget.orbX, widget.orbY, panelW, panelH)
                    widget.panelPosX = rect.x
                    widget.panelPosY = rect.y
                    widget.anchorX = Math.max(0, Math.min(widget.orbX - rect.x, panelW - widget.orbSize))
                    widget.anchorY = Math.max(0, Math.min(widget.orbY - rect.y, panelH - widget.orbSize))
                    widget.expanded = true
                    widget.pendingExpandW = panelW
                    widget.pendingExpandH = panelH
                    widget.pendingExpand = true
                    // Grow first, move later: a margin change in the same commit
                    // as the 60px buffer used to flash the orb in the corner.
                    appShell.updateWindowShadow(widget, 16, 0, false)
                    appShell.beginLayerExpand(panelW, panelH)
                    appShell.setLayerInteractive(true)
                    expandConfigureTimeout.restart()
                    return
                }
                widget.orbX = widget.x
                widget.orbY = widget.y
                widget.panelShown = true
                if (widget.wayland) {
                    widget.anchorX = 0
                    widget.anchorY = 0
                } else {
                    const rect = Logic.computePanelRect(widget, appShell, widget.orbX, widget.orbY, panelW, panelH)
                    widget.x = rect.x
                    widget.y = rect.y
                    widget.anchorX = Math.max(0, Math.min(widget.orbX - rect.x, panelW - widget.orbSize))
                    widget.anchorY = Math.max(0, Math.min(widget.orbY - rect.y, panelH - widget.orbSize))
                }
            }
            widget.expanded = true
            widget.sawActive = false
            expandAnim.start()
            if (!widget.wayland)
                Qt.callLater(function() { if (widget.expanded) appShell.setWidgetInteractive(true) })
        } else {
            expandAnim.stop()
            expandConfigureTimeout.stop()
            widget.pendingExpand = false
            widget.expanded = false
            widget.sawActive = false
            if (widget.layerShell)
                appShell.setLayerInteractive(false)
            if (widget.panelShown)
                collapseAnim.start()
            else if (!widget.wayland)
                appShell.setWidgetInteractive(false)
        }
    }

    function clampIntoScreen() {
        if (widget.wayland || !widget.screen)
            return
        const sx = widget.screen.virtualX !== undefined ? widget.screen.virtualX : 0
        const sy = widget.screen.virtualY !== undefined ? widget.screen.virtualY : 0
        const sw = widget.screen.desktopAvailableWidth > 0 ? widget.screen.desktopAvailableWidth : widget.screen.width
        const sh = widget.screen.desktopAvailableHeight > 0 ? widget.screen.desktopAvailableHeight : widget.screen.height
        if (!sw || !sh)
            return
        widget.x = Math.max(sx, Math.min(widget.x, sx + sw - widget.width))
        widget.y = Math.max(sy, Math.min(widget.y, sy + sh - widget.height))
    }

    function takeDrop(drop) {
        if (!drop.hasUrls || drop.urls.length === 0)
            return
        let paths = []
        for (let i = 0; i < drop.urls.length; i++) {
            const local = sysfetch.urlToLocalPath(drop.urls[i])
            if (local && local.length > 0)
                paths.push(local)
        }
        if (paths.length > 0)
            appShell.openFiles(paths, "")
    }

    Connections {
        target: appShell
        function onLayerGeometryChanged() {
            if (!widget.layerShell || widget.layerDragging || widget.dragSurfaceOn
                    || widget.dragSurfaceArmed || widget.panelShown)
                return
            widget.surfaceX = Math.max(0, appShell.layerX)
            widget.surfaceY = Math.max(0, appShell.layerY)
        }
    }

    Item {
        id: rootItem
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: if (widget.expanded) widget.setExpanded(false)

        FloatingWidgetOrb {
            id: orb
            x: widget.layerShell ? (widget.orbAbsX - widget.surfaceOriginX)
                                 : (widget.panelShown ? widget.anchorX : 0)
            y: widget.layerShell ? (widget.orbAbsY - widget.surfaceOriginY)
                                 : (widget.panelShown ? widget.anchorY : 0)
            width: widget.orbSize
            height: widget.orbSize
            visible: !widget.panelShown || widget.panelProgress < 0.45
            opacity: Math.max(0.0, 1.0 - widget.panelProgress * 2.5)
            scale: 1.0 - 0.12 * Math.min(1.0, widget.panelProgress * 2.2)
            orbMargin: widget.orbMargin
            windowsHost: widget.windowsHost
            dragActive: dropArea.containsDrag
            interactionEnabled: !widget.expanded

            onMenuRequested: widgetMenu.popup()
            onPointerPressed: (lx, ly) => {
                widget.pressed = true
                widget.moved = false
                const pt = orb.mapToItem(rootItem, lx, ly)
                widget.pressLocalX = pt.x
                widget.pressLocalY = pt.y
                const gp = appShell.cursorPos()
                widget.pressGlobalX = gp.x
                widget.pressGlobalY = gp.y
                widget.dragOriginX = widget.layerShell ? Math.max(8, appShell.layerX) : widget.x
                widget.dragOriginY = widget.layerShell ? Math.max(8, appShell.layerY) : widget.y
                if (widget.layerShell) {
                    widget.orbX = widget.dragOriginX
                    widget.orbY = widget.dragOriginY
                    widget.surfaceX = widget.dragOriginX
                    widget.surfaceY = widget.dragOriginY
                }
            }
            onPointerMoved: (lx, ly) => {
                const pt = orb.mapToItem(rootItem, lx, ly)
                Logic.handleOrbMoved(widget, appShell, pt.x, pt.y)
            }
            onPointerFinished: (allowExpand, button) => {
                if (!widget.pressed)
                    return
                widget.pressed = false
                if (widget.layerDragging) {
                    widget.layerDragging = false
                    if (widget.dragSurfaceOn)
                        widget.requestLayerDragEnd(widget.dragOrbAbsX, widget.dragOrbAbsY, false, 0, 0, 0, 0)
                    else
                        widget.abortLayerDragSurface()
                    return
                }
                widget.windowDragging = false
                if (widget.moved) {
                    if (!widget.wayland)
                        appShell.saveWidgetPosition(widget.x, widget.y)
                } else if (allowExpand && button === Qt.LeftButton) {
                    widget.setExpanded(true)
                }
            }
        }

        Item {
            id: panelHost
            x: widget.layerShell ? (widget.panelAbsX - widget.surfaceOriginX + widget.panelPad) : widget.panelPad
            y: widget.layerShell ? (widget.panelAbsY - widget.surfaceOriginY + widget.panelPad) : widget.panelPad
            width: widget.panelWidth
            height: Math.round(panel.implicitHeight)
            visible: widget.panelShown
            opacity: Math.min(1.0, widget.panelProgress * 1.35)

            transform: Scale {
                origin.x: widget.anchorX + widget.orbSize / 2 - widget.panelPad
                origin.y: widget.anchorY + widget.orbSize / 2 - widget.panelPad
                xScale: 0.25 + 0.75 * widget.panelProgress
                yScale: 0.25 + 0.75 * widget.panelProgress
            }

            MultiEffect {
                visible: widget.windowsHost
                source: panel
                anchors.fill: panel
                shadowEnabled: true
                shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.58) : Qt.rgba(0, 0, 0, 0.18)
                shadowBlur: 0.85
                shadowVerticalOffset: 6
                shadowHorizontalOffset: 0
                autoPaddingEnabled: false
            }

            FloatingWidgetPanel {
                id: panel
                anchors.fill: parent
                windowRoot: rootItem
                dragActive: dropArea.containsDrag
                recentFiles: appShell.recentFiles

                onImplicitHeightChanged: {
                    if (widget.layerShell && widget.panelShown && !widget.layerDragging && !widget.pendingExpand) {
                        appShell.setLayerWidgetRect(widget.panelPosX, widget.panelPosY,
                            widget.panelWidth + widget.panelPad * 2, Math.round(panel.implicitHeight) + widget.panelPad * 2)
                    }
                }
                onCollapseRequested: widget.setExpanded(false)
                onMainWindowRequested: { widget.setExpanded(false); appShell.showMainWindow() }
                onSettingsRequested: { widget.setExpanded(false); appShell.openSettings() }
                onRecentFileClicked: (path) => { widget.setExpanded(false); appShell.openFiles([path], "") }
                onMenuRequested: widgetMenu.popup()
                onMoveRequested: widget.startSystemMove()
                onDragStarted: (wx, wy) => Logic.handlePanelDragStart(widget, appShell, wx, wy)
                onDragUpdated: (wx, wy) => Logic.handlePanelDragMove(widget, appShell, panel, wx, wy)
                onDragEnded: Logic.handlePanelDragEnd(widget, appShell, panel)
            }
        }

        DropArea {
            id: dropArea
            anchors.fill: parent
            onDropped: (drop) => widget.takeDrop(drop)
        }
    }

    FloatingWidgetMenu {
        id: widgetMenu
        ownerWindow: widget
        onClosed: Qt.callLater(function() { if (!widget.active) widget.collapseIfUnpinned() })
    }

    HelpToolTip {
        id: hint
        popupType: Popup.Window
        visible: orb.hovered && !widget.expanded && !widget.panelShown && !widget.pressed
        text: (i18n.locale, i18n.tr("widget.hint"))
        x: Math.round((widget.width - width) / 2)
        y: widget.height + 6
    }
}
