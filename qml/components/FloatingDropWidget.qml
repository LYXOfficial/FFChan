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
    readonly property bool macHost: Qt.platform.os === "osx"
    // On macOS the MultiEffect shadow renders as an opaque plate behind the
    // rounded card (the white corners), and a transparent NSWindow cannot carry
    // a system shadow either, so the widget is drawn without any shadow there.
    readonly property bool useQmlPanelShadow: windowsHost || (!appShell.compositorShadowSupported && !macHost)
    // On Windows/X11, hosting the expanded panel in its own Window keeps the
    // 78 px orb window at a fixed size/position so expand/collapse never
    // flashes the old swapchain frame at the panel's top-left or toggles
    // WindowDoesNotAcceptFocus on a visible HWND. Wayland (LayerShell or
    // regular) and macOS (AppKit NSPanel) keep the single-window path.
    readonly property bool separatePanelWindow: !layerShell && !wayland && !macHost
    // 14 matches the padding the QML orb shadow needs inside the surface.
    // 20 gives the panel MultiEffect (blurMax 16 + 5 px vertical offset) room
    // on all sides so the shadow is never cropped at the window boundary.
    readonly property int orbMargin: 14
    readonly property int panelPad: useQmlPanelShadow ? 20 : 0
    readonly property int orbSize: 50 + orbMargin * 2
    readonly property int panelWidth: 320
    readonly property int dragThreshold: 6
    readonly property bool wayland: appShell.waylandSession
    readonly property bool layerShell: appShell.layerShellActive
    readonly property bool dragging: layerDragging || windowDragging
    readonly property var panelWindowItem: panelWindowLoader.item
    readonly property real panelImplicitHeight: separatePanelWindow
        ? (panelWindowItem ? panelWindowItem.panelImplicitHeight : 260)
        : (inlinePanelHostLoader.item ? inlinePanelHostLoader.item.panelImplicitHeight : 260)
    readonly property bool anyDragActive: dropArea.containsDrag
        || (panelWindowItem ? panelWindowItem.dropActive : false)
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

    Binding { target: widget; property: "width"; when: !widget.layerShell && !widget.separatePanelWindow; value: widget.panelShown ? widget.panelWidth + widget.panelPad * 2 : widget.orbSize }
    Binding { target: widget; property: "height"; when: !widget.layerShell && !widget.separatePanelWindow; value: widget.panelShown ? Math.round(widget.panelImplicitHeight) + widget.panelPad * 2 : widget.orbSize }

    property bool expanded: false
    property bool panelShown: false
    property bool pendingExpand: false
    property bool pendingCollapse: false
    property int pendingExpandW: 0
    property int pendingExpandH: 0
    property real panelProgress: 0.0
    property bool sawActive: false
    property int anchorX: 0
    property int anchorY: 0
    property bool pressed: false
    property bool moved: false
    property bool panelDragPressed: false
    property bool panelDragMoved: false
    property bool layerDragging: false
    property bool windowDragging: false
    property bool dragSurfaceArmed: false
    property bool dragSurfaceOn: false
    property bool dragShrinking: false
    property bool dragOnOtherScreen: false
    property bool dragOriginShiftPending: false
    property int dragPreShiftX: 0
    property int dragPreShiftY: 0
    property int dragLastScreenX: 0
    property int dragLastScreenY: 0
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
    property int dragRawOrbX: 0
    property int dragRawOrbY: 0
    property int dragRawPanelX: 0
    property int dragRawPanelY: 0
    property int dragRawPointerX: 0
    property int dragRawPointerY: 0
    property int surfaceX: 0
    property int surfaceY: 0

    onClosing: (close) => { close.accepted = false; appShell.setWidgetEnabled(false) }
    onVisibleChanged: {
        if (appShell.layerSwitchingScreen)
            return
        if (!visible) {
            endLayerDrag()
            layerDragging = false
            windowDragging = false
            panelDragPressed = false
            panelDragMoved = false
            dragOnOtherScreen = false
            dragOriginShiftPending = false
            pendingExpand = false
            pendingCollapse = false
            expandConfigureTimeout.stop()
            collapseConfigureTimeout.stop()
            if (expanded || panelShown) {
                expanded = false
                panelShown = false
                panelProgress = 0.0
            }
            if (widget.panelWindowItem)
                widget.panelWindowItem.visible = false
        } else if (widget.layerShell) {
            surfaceX = Math.max(0, appShell.layerX)
            surfaceY = Math.max(0, appShell.layerY)
        }
        syncLinuxShadow()
    }
    onExpandedChanged: syncLinuxShadow()
    onPanelShownChanged: syncLinuxShadow()
    onPanelProgressChanged: syncLinuxShadow()
    onWidthChanged: {
        checkPendingExpand()
        checkPendingCollapse()
        checkLayerSurfaceSize()
        syncLinuxShadow()
    }
    onHeightChanged: {
        checkPendingExpand()
        checkPendingCollapse()
        checkLayerSurfaceSize()
        if (!layerShell && !separatePanelWindow && panelShown && !windowDragging)
            clampIntoScreen()
        syncLinuxShadow()
    }
    onActiveChanged: {
        if (widget.separatePanelWindow)
            return
        if (active) {
            sawActive = true
            return
        }
        if (sawActive)
            collapseIfUnpinned()
    }

    function isActiveAnywhere() {
        return widget.separatePanelWindow
               ? (widget.panelWindowItem ? widget.panelWindowItem.active : false)
               : widget.active
    }

    function collapseIfUnpinned() {
        if (widget.expanded && !widgetMenu.visible && !widgetMenu.opened
                && !widget.dragging && !widget.anyDragActive)
            widget.setExpanded(false)
    }

    // The compositor shadow belongs to the whole surface, so it must always be
    // sized for what the surface is right now. During the drag surface it can't
    // be used at all (it would cover the screen), and the orb paints its own.
    function syncLinuxShadow() {
        if (widget.useQmlPanelShadow)
            return
        const shadowTarget = widget.separatePanelWindow ? widget.panelWindowItem : widget
        if (!shadowTarget)
            return
        // Only the panel card uses the compositor shadow, and only when the
        // surface is really panel sized and no resize/drag transition is active.
        // The orb paints its own shadow in QML.
        const panelReady = !widget.visible ? false
            : (!widget.dragSurfaceOn && !widget.dragSurfaceArmed && !widget.dragShrinking
               && !widget.pendingExpand && !widget.pendingCollapse && widget.panelSurface
               && widget.expanded && widget.panelShown && widget.panelProgress >= 0.999)
        appShell.updateWindowShadow(shadowTarget, 16, 0, panelReady)
    }

    Timer {
        id: expandConfigureTimeout
        interval: 80
        repeat: false
        onTriggered: widget.finishPendingExpand()
    }

    Timer {
        id: collapseConfigureTimeout
        interval: 80
        repeat: false
        onTriggered: widget.finishPendingCollapse()
    }

    Timer {
        id: dragGrowTimer
        interval: 160
        repeat: false
        onTriggered: widget.abortLayerDragSurface()
    }

    Timer {
        id: dragShrinkTimer
        interval: 160
        repeat: false
        onTriggered: {
            if (widget.dragShrinking)
                widget.finishLayerDragSurface()
        }
    }

    // Smoothstep S-curves for the orb <-> panel crossfade so collapsing starts
    // and settles gently instead of jumping sharply on the first frames.
    function smoothStep(t) {
        const c = Math.max(0.0, Math.min(1.0, t))
        return c * c * (3.0 - 2.0 * c)
    }

    NumberAnimation {
        id: expandAnim
        target: widget
        property: "panelProgress"
        to: 1.0
        duration: 210
        easing.type: Easing.OutQuint
    }

    NumberAnimation {
        id: collapseAnim
        target: widget
        property: "panelProgress"
        to: 0.0
        duration: 190
        easing.type: Easing.InOutCubic
        onFinished: {
            if (widget.expanded || widget.panelProgress > 0.001)
                return
            if (widget.separatePanelWindow) {
                widget.panelShown = false
                if (widget.panelWindowItem)
                    widget.panelWindowItem.visible = false
            } else if (widget.layerShell) {
                widget.panelShown = false
                widget.startLayerCollapse()
            } else if (!widget.wayland) {
                appShell.setWidgetGeometry(widget.orbX, widget.orbY, widget.orbSize, widget.orbSize)
                widget.panelShown = false
                appShell.setWidgetInteractive(false)
            } else {
                widget.panelShown = false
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
        collapseConfigureTimeout.stop()
        widget.pendingCollapse = false
        widget.dragGrowW = Math.round(b.width)
        widget.dragGrowH = Math.round(b.height)
        widget.dragShrinking = false
        widget.dragOnOtherScreen = false
        widget.dragOriginShiftPending = false
        widget.dragSurfaceArmed = true
        // The panel keeps the compositor shadow while expanded; drop it before
        // the surface grows, otherwise it would be stretched fullscreen.
        widget.syncLinuxShadow()
        appShell.beginLayerDrag()
        dragGrowTimer.restart()
    }

    function enterLayerDragSurface() {
        dragGrowTimer.stop()
        // Record the pre-shift origin so any in-flight wl_pointer.motion emitted
        // before the compositor commits set_margin(0, 0) can be mapped cleanly
        // instead of teleporting the widget to (8, 8).
        widget.dragPreShiftX = widget.surfaceX
        widget.dragPreShiftY = widget.surfaceY
        widget.dragOriginShiftPending = (widget.dragPreShiftX > 0 || widget.dragPreShiftY > 0)
        widget.dragSurfaceArmed = false
        widget.dragSurfaceOn = true
        widget.surfaceX = 0
        widget.surfaceY = 0
        appShell.enterLayerDragSurface()
        widget.syncLinuxShadow()
    }

    function requestLayerDragEnd(orbAbsX, orbAbsY, expanded, panelX, panelY, panelW, panelH,
                                 rawOrbX, rawOrbY, rawPanelX, rawPanelY, pointerX, pointerY) {
        dragGrowTimer.stop()
        widget.dragOriginShiftPending = false
        widget.dragShrinking = true
        widget.dragShrinkW = expanded ? panelW : widget.orbSize
        widget.dragShrinkH = expanded ? panelH : widget.orbSize
        widget.panelPosX = expanded ? panelX : widget.panelPosX
        widget.panelPosY = expanded ? panelY : widget.panelPosY
        widget.syncLinuxShadow()
        if (appShell.endLayerDrag(rawOrbX, rawOrbY, expanded, rawPanelX, rawPanelY, panelW, panelH,
                                  pointerX, pointerY, true))
            return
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
        widget.dragOnOtherScreen = false
        widget.dragOriginShiftPending = false
        appShell.finishLayerDrag()
        widget.surfaceX = wasPanel ? widget.panelPosX : Math.max(0, appShell.layerX)
        widget.surfaceY = wasPanel ? widget.panelPosY : Math.max(0, appShell.layerY)
        widget.syncLinuxShadow()
    }

    function abortLayerDragSurface() {
        if (!widget.dragSurfaceArmed && !widget.dragSurfaceOn)
            return
        const wasArmed = widget.dragSurfaceArmed
        dragGrowTimer.stop()
        widget.layerDragging = false
        widget.dragOnOtherScreen = false
        widget.dragOriginShiftPending = false
        widget.dragSurfaceArmed = false
        widget.dragShrinking = true
        widget.dragShrinkW = widget.panelShown ? widget.panelWidth + widget.panelPad * 2 : widget.orbSize
        widget.dragShrinkH = widget.panelShown ? Math.round(widget.panelImplicitHeight) + widget.panelPad * 2 : widget.orbSize
        widget.syncLinuxShadow()
        appShell.endLayerDrag(widget.orbX, widget.orbY, widget.panelShown,
                              widget.panelPosX, widget.panelPosY,
                              widget.panelWidth + widget.panelPad * 2,
                              Math.round(widget.panelImplicitHeight) + widget.panelPad * 2)
        if (!wasArmed && widget.width <= widget.dragShrinkW + 2 && widget.height <= widget.dragShrinkH + 2)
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
        widget.dragOnOtherScreen = false
        widget.dragOriginShiftPending = false
    }

    function startLayerCollapse() {
        if (!widget.layerShell)
            return
        // Shrink in place first, keeping surfaceX/surfaceY at the panel origin
        // so the orb stays visually stationary until the orb-sized configure
        // arrives; finishPendingCollapse() moves the margins onto the orb in
        // the same commit as the small buffer.
        widget.pendingCollapse = true
        widget.syncLinuxShadow()
        appShell.beginLayerCollapse()
        if (widget.width <= widget.orbSize + 2 && widget.height <= widget.orbSize + 2)
            widget.finishPendingCollapse()
        else
            collapseConfigureTimeout.restart()
    }

    function checkPendingCollapse() {
        if (widget.pendingCollapse && widget.width <= widget.orbSize + 2 && widget.height <= widget.orbSize + 2)
            finishPendingCollapse()
    }

    function finishPendingCollapse() {
        if (!widget.pendingCollapse)
            return
        widget.pendingCollapse = false
        collapseConfigureTimeout.stop()
        if (widget.expanded || widget.panelShown || widget.layerDragging
                || widget.dragSurfaceOn || widget.dragSurfaceArmed)
            return
        if (widget.layerShell) {
            widget.surfaceX = Math.max(0, appShell.layerX)
            widget.surfaceY = Math.max(0, appShell.layerY)
            appShell.setLayerWidgetRect(widget.surfaceX, widget.surfaceY,
                                        widget.orbSize, widget.orbSize)
        }
        widget.syncLinuxShadow()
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
                                        Math.round(widget.panelImplicitHeight) + widget.panelPad * 2)
        }
        widget.panelShown = true
        widget.sawActive = widget.active
        expandAnim.start()
        appShell.setLayerInteractive(true)
    }

    function setExpanded(value) {
        if (widget.expanded === value)
            return
        if (value) {
            collapseAnim.stop()
            collapseConfigureTimeout.stop()
            widget.pendingCollapse = false
            if (widget.dragShrinking)
                widget.finishLayerDragSurface()
            const panelW = widget.panelWidth + widget.panelPad * 2
            const panelH = Math.round(widget.panelImplicitHeight) + widget.panelPad * 2
            if (widget.separatePanelWindow) {
                const pw = widget.panelWindowItem
                if (!pw)
                    return
                if (!widget.panelShown) {
                    widget.orbX = widget.x
                    widget.orbY = widget.y
                    const rect = Logic.computePanelRect(widget, appShell, widget.orbX, widget.orbY, panelW, panelH)
                    widget.panelPosX = rect.x
                    widget.panelPosY = rect.y
                    widget.anchorX = Math.max(0, Math.min(widget.orbX - rect.x, panelW - widget.orbSize))
                    widget.anchorY = Math.max(0, Math.min(widget.orbY - rect.y, panelH - widget.orbSize))
                    widget.panelProgress = 0.0
                    pw.x = rect.x
                    pw.y = rect.y
                    widget.panelShown = true
                    pw.show()
                }
                widget.expanded = true
                pw.raise()
                pw.requestActivate()
                widget.sawActive = pw.active
                expandAnim.start()
                return
            }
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
                    if (widget.width >= panelW - 2 && widget.height >= panelH - 2)
                        finishPendingExpand()
                    else
                        expandConfigureTimeout.restart()
                    return
                }
                widget.orbX = widget.x
                widget.orbY = widget.y
                if (widget.wayland) {
                    widget.anchorX = 0
                    widget.anchorY = 0
                } else {
                    const rect = Logic.computePanelRect(widget, appShell, widget.orbX, widget.orbY, panelW, panelH)
                    widget.anchorX = Math.max(0, Math.min(widget.orbX - rect.x, panelW - widget.orbSize))
                    widget.anchorY = Math.max(0, Math.min(widget.orbY - rect.y, panelH - widget.orbSize))
                    appShell.setWidgetGeometry(rect.x, rect.y, panelW, panelH)
                }
                widget.panelShown = true
            }
            widget.expanded = true
            widget.sawActive = widget.active
            expandAnim.start()
            if (!widget.wayland)
                Qt.callLater(function() { if (widget.expanded) appShell.setWidgetInteractive(true) })
        } else {
            const wasPendingExpand = widget.pendingExpand
            expandAnim.stop()
            expandConfigureTimeout.stop()
            widget.pendingExpand = false
            widget.expanded = false
            widget.sawActive = false
            if (widget.layerShell)
                appShell.setLayerInteractive(false)
            if (widget.panelShown)
                collapseAnim.start()
            else if (widget.layerShell && (wasPendingExpand
                     || widget.width > widget.orbSize + 1 || widget.height > widget.orbSize + 1))
                widget.startLayerCollapse()
            else if (!widget.wayland && !widget.separatePanelWindow)
                appShell.setWidgetInteractive(false)
        }
    }

    function clampWindowIntoScreen(win, dragging) {
        if (widget.wayland || !win)
            return
        const p = appShell.clampWidgetPos(win.x, win.y, win.width, win.height, !!dragging)
        win.x = p.x
        win.y = p.y
    }

    function clampIntoScreen(dragging) {
        clampWindowIntoScreen(widget, dragging)
    }

    function syncPanelToOrb() {
        if (!widget.separatePanelWindow || !widget.panelShown || !widget.panelWindowItem)
            return
        const pw = widget.panelWindowItem
        const panelW = widget.panelWidth + widget.panelPad * 2
        const panelH = Math.round(widget.panelImplicitHeight) + widget.panelPad * 2
        const rect = Logic.computePanelRect(widget, appShell, widget.x, widget.y, panelW, panelH)
        widget.orbX = widget.x
        widget.orbY = widget.y
        widget.panelPosX = rect.x
        widget.panelPosY = rect.y
        widget.anchorX = Math.max(0, Math.min(widget.orbX - rect.x, panelW - widget.orbSize))
        widget.anchorY = Math.max(0, Math.min(widget.orbY - rect.y, panelH - widget.orbSize))
        pw.x = rect.x
        pw.y = rect.y
    }

    function takeDrop(drop) {
        if (!drop.hasUrls)
            return
        const paths = sysfetch.localPathsFromUrls(drop.urls)
        if (paths.length > 0)
            appShell.openFiles(paths, "")
    }

    Connections {
        target: appShell
        function onLayerGeometryChanged() {
            if (!widget.layerShell || widget.layerDragging || widget.dragSurfaceOn
                    || widget.dragSurfaceArmed || widget.dragShrinking
                    || widget.panelShown || widget.pendingExpand || widget.pendingCollapse)
                return
            widget.surfaceX = Math.max(0, appShell.layerX)
            widget.surfaceY = Math.max(0, appShell.layerY)
        }
        function onLayerSurfaceRelocated(sx, sy, isExpanded, px, py) {
            dragGrowTimer.stop()
            dragShrinkTimer.stop()
            expandConfigureTimeout.stop()
            collapseConfigureTimeout.stop()
            widget.layerDragging = false
            widget.dragSurfaceArmed = false
            widget.dragSurfaceOn = false
            widget.dragShrinking = false
            widget.dragOnOtherScreen = false
            widget.dragOriginShiftPending = false
            widget.pendingExpand = false
            widget.pendingCollapse = false
            if (isExpanded) {
                widget.panelPosX = px
                widget.panelPosY = py
            }
            widget.surfaceX = sx
            widget.surfaceY = sy
            widget.syncLinuxShadow()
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
                                 : (widget.separatePanelWindow ? 0 : (widget.panelShown ? widget.anchorX : 0))
            y: widget.layerShell ? (widget.orbAbsY - widget.surfaceOriginY)
                                 : (widget.separatePanelWindow ? 0 : (widget.panelShown ? widget.anchorY : 0))
            width: widget.orbSize
            height: widget.orbSize
            visible: !widget.panelShown || widget.panelProgress < 0.55
            opacity: widget.dragOnOtherScreen ? 0.0 : widget.smoothStep((0.52 - widget.panelProgress) / 0.47)
            scale: 0.84 + 0.16 * widget.smoothStep((0.55 - widget.panelProgress) / 0.55)
            orbMargin: widget.orbMargin
            windowsHost: widget.windowsHost
            dragActive: widget.anyDragActive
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
                    if (!widget.pendingCollapse) {
                        widget.surfaceX = widget.dragOriginX
                        widget.surfaceY = widget.dragOriginY
                    }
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
                    if (widget.dragSurfaceOn) {
                        widget.requestLayerDragEnd(widget.dragOrbAbsX, widget.dragOrbAbsY, false, 0, 0, 0, 0,
                                                   widget.dragRawOrbX, widget.dragRawOrbY, 0, 0,
                                                   widget.dragRawPointerX, widget.dragRawPointerY)
                    } else {
                        widget.abortLayerDragSurface()
                    }
                    return
                }
                widget.windowDragging = false
                if (widget.moved) {
                    if (!widget.wayland) {
                        widget.clampIntoScreen(false)
                        appShell.saveWidgetPosition(widget.x, widget.y)
                    }
                } else if (allowExpand && button === Qt.LeftButton) {
                    widget.setExpanded(true)
                }
            }
        }

        Loader {
            id: inlinePanelHostLoader
            active: !widget.separatePanelWindow
            sourceComponent: panelHostComponent
            onLoaded: item.windowRootItem = rootItem
        }

        DropArea {
            id: dropArea
            anchors.fill: parent
            onDropped: (drop) => widget.takeDrop(drop)
        }
    }

    Component {
        id: panelHostComponent

        Item {
            id: panelHost
            property Item windowRootItem: null
            readonly property real panelImplicitHeight: panel.implicitHeight

            x: widget.layerShell ? (widget.panelAbsX - widget.surfaceOriginX + widget.panelPad) : widget.panelPad
            y: widget.layerShell ? (widget.panelAbsY - widget.surfaceOriginY + widget.panelPad) : widget.panelPad
            width: widget.panelWidth
            height: Math.round(panel.implicitHeight)
            visible: widget.panelShown
            opacity: widget.dragOnOtherScreen ? 0.0 : widget.smoothStep((widget.panelProgress - 0.08) / 0.82)

            transform: Scale {
                origin.x: widget.anchorX + widget.orbSize / 2 - widget.panelPad
                origin.y: widget.anchorY + widget.orbSize / 2 - widget.panelPad
                xScale: 0.18 + 0.82 * widget.panelProgress
                yScale: 0.18 + 0.82 * widget.panelProgress
            }

            MultiEffect {
                visible: widget.useQmlPanelShadow
                source: panel
                anchors.fill: panel
                autoPaddingEnabled: true
                blurMax: 16
                shadowEnabled: true
                shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.20)
                shadowBlur: 0.75
                shadowVerticalOffset: 5
                shadowHorizontalOffset: 0
            }

            FloatingWidgetPanel {
                id: panel
                anchors.fill: parent
                windowRoot: panelHost.windowRootItem
                dragActive: widget.anyDragActive
                recentFiles: appShell.recentFiles

                onImplicitHeightChanged: {
                    if (widget.layerShell && widget.panelShown && !widget.layerDragging
                            && !widget.dragSurfaceArmed && !widget.dragSurfaceOn && !widget.dragShrinking
                            && !widget.pendingExpand && !widget.pendingCollapse) {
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
    }

    Loader {
        id: panelWindowLoader
        active: widget.separatePanelWindow
        sourceComponent: Component {
            Window {
                id: panelWin
                readonly property var panelHostItem: panelWinHostLoader.item
                readonly property real panelImplicitHeight: panelHostItem
                    ? panelHostItem.panelImplicitHeight : 260
                readonly property bool dropActive: panelWinDropArea.containsDrag

                flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
                color: "transparent"
                title: "FFChanWidgetPanel"
                visible: false
                width: widget.panelWidth + widget.panelPad * 2
                height: Math.round(panelImplicitHeight) + widget.panelPad * 2

                onClosing: (close) => { close.accepted = false; widget.setExpanded(false) }
                onHeightChanged: {
                    if (visible && !widget.windowDragging) {
                        widget.clampWindowIntoScreen(panelWin, false)
                        widget.panelPosX = panelWin.x
                        widget.panelPosY = panelWin.y
                        widget.anchorX = Math.max(0, Math.min(widget.orbX - panelWin.x, panelWin.width - widget.orbSize))
                        widget.anchorY = Math.max(0, Math.min(widget.orbY - panelWin.y, panelWin.height - widget.orbSize))
                    }
                    widget.syncLinuxShadow()
                }
                onActiveChanged: {
                    if (active) {
                        widget.sawActive = true
                        return
                    }
                    if (widget.sawActive)
                        widget.collapseIfUnpinned()
                }

                Item {
                    id: panelWinRoot
                    anchors.fill: parent
                    focus: true
                    Keys.onEscapePressed: if (widget.expanded) widget.setExpanded(false)

                    Loader {
                        id: panelWinHostLoader
                        sourceComponent: panelHostComponent
                        onLoaded: item.windowRootItem = panelWinRoot
                    }

                    DropArea {
                        id: panelWinDropArea
                        anchors.fill: parent
                        onDropped: (drop) => widget.takeDrop(drop)
                    }
                }
            }
        }
    }

    FloatingWidgetMenu {
        id: widgetMenu
        ownerWindow: widget.separatePanelWindow && widget.panelShown && widget.panelWindowItem
                     ? widget.panelWindowItem : widget
        onClosed: Qt.callLater(function() { if (!widget.isActiveAnywhere() && !widget.macHost) widget.collapseIfUnpinned() })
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
