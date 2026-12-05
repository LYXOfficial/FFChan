import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import "FloatingWidgetLogic.js" as Logic

// Always-on floating widget shown while FFChan stays resident in the
// background: files dropped on it are routed into the main window, a click
// expands the panel with the recent drops, dragging moves it.
Window {
    id: widget

    readonly property bool windowsHost: Qt.platform.os === "windows"
    readonly property int orbMargin: windowsHost ? 14 : 5
    readonly property int panelPad: windowsHost ? 14 : 0
    readonly property int orbSize: 50 + orbMargin * 2
    readonly property int panelWidth: 320
    readonly property int dragThreshold: 6
    readonly property bool wayland: appShell.waylandSession
    readonly property bool layerShell: appShell.layerShellActive
    readonly property bool dragging: layerDragging || windowDragging
    readonly property bool layerDragSurfaceReady: layerShell && layerDragging
        && width >= appShell.layerDragWidth - 4 && height >= appShell.layerDragHeight - 4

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
    property real pressX: 0
    property real pressY: 0
    property int pressGlobalX: 0
    property int pressGlobalY: 0
    property int originX: 0
    property int originY: 0
    property int orbX: 0
    property int orbY: 0
    property int panelPosX: 0
    property int panelPosY: 0
    property int dragSurfaceX: 0
    property int dragSurfaceY: 0
    property int dragOrbX: 0
    property int dragOrbY: 0
    property int dragPanelX: 0
    property int dragPanelY: 0

    onClosing: (close) => { close.accepted = false; appShell.setWidgetEnabled(false) }
    onVisibleChanged: {
        if (!visible) {
            layerDragging = false
            windowDragging = false
            pendingExpand = false
            if (expanded || panelShown) {
                expanded = false
                panelShown = false
                panelProgress = 0.0
            }
        }
        syncLinuxShadow()
    }
    onPanelShownChanged: syncLinuxShadow()
    onPanelProgressChanged: syncLinuxShadow()
    onLayerDraggingChanged: syncLinuxShadow()
    onWidthChanged: checkPendingExpand()
    onHeightChanged: {
        checkPendingExpand()
        if (!layerShell && panelShown && !windowDragging)
            clampIntoScreen()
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

    function syncLinuxShadow() {
        if (widget.windowsHost)
            return
        if (!widget.visible || widget.layerDragging) {
            appShell.updateWindowShadow(widget, 16, 0, false)
            return
        }
        if (!widget.panelShown && !widget.pendingExpand && widget.panelProgress <= 0.001) {
            appShell.updateWindowShadow(widget, 25, widget.orbMargin, true)
        } else if (widget.expanded && widget.panelProgress >= 0.999) {
            appShell.updateWindowShadow(widget, 16, 0, true)
        } else {
            appShell.updateWindowShadow(widget, 16, 0, false)
        }
    }

    Timer {
        id: expandConfigureTimeout
        interval: 80
        repeat: false
        onTriggered: widget.finishPendingExpand()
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
            if (!widget.expanded && widget.panelProgress <= 0.001) {
                widget.panelShown = false
                widget.anchorX = 0
                widget.anchorY = 0
                if (widget.layerShell) {
                    appShell.setLayerWidgetRect(widget.orbX, widget.orbY, widget.orbSize, widget.orbSize)
                } else if (!widget.wayland) {
                    widget.x = widget.orbX
                    widget.y = widget.orbY
                    appShell.setWidgetInteractive(false)
                }
            }
        }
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
                    appShell.setLayerWidgetRect(rect.x, rect.y, panelW, panelH)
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

    Item {
        id: rootItem
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: if (widget.expanded) widget.setExpanded(false)

        FloatingWidgetOrb {
            id: orb
            x: widget.layerDragging ? (widget.dragOrbX - (widget.layerDragSurfaceReady ? 0 : widget.dragSurfaceX))
                                    : (widget.panelShown ? widget.anchorX : 0)
            y: widget.layerDragging ? (widget.dragOrbY - (widget.layerDragSurfaceReady ? 0 : widget.dragSurfaceY))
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
                widget.pressX = pt.x
                widget.pressY = pt.y
                const gp = appShell.cursorPos()
                widget.pressGlobalX = gp.x
                widget.pressGlobalY = gp.y
                widget.originX = widget.layerShell ? Math.max(8, appShell.layerX) : widget.x
                widget.originY = widget.layerShell ? Math.max(8, appShell.layerY) : widget.y
            }
            onPointerMoved: (lx, ly) => Logic.handleOrbMoved(widget, appShell, orb, rootItem, lx, ly)
            onPointerFinished: (allowExpand, button) => {
                if (!widget.pressed)
                    return
                widget.pressed = false
                if (widget.layerDragging) {
                    widget.layerDragging = false
                    appShell.endLayerDrag(widget.dragOrbX, widget.dragOrbY, false, 0, 0, widget.orbSize, widget.orbSize)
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
            x: widget.layerDragging ? (widget.dragPanelX - (widget.layerDragSurfaceReady ? 0 : widget.dragSurfaceX) + widget.panelPad) : widget.panelPad
            y: widget.layerDragging ? (widget.dragPanelY - (widget.layerDragSurfaceReady ? 0 : widget.dragSurfaceY) + widget.panelPad) : widget.panelPad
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
