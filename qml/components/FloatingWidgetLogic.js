.pragma library

function computePanelRect(widget, shell, ox, oy, panelW, panelH) {
    var b = shell.widgetScreenBounds()
    var minX = widget.layerShell ? 8 : b.availX
    var minY = widget.layerShell ? 8 : b.availY
    var maxX = widget.layerShell
        ? Math.max(8, b.width - panelW - 8)
        : Math.max(b.availX, b.availX + b.availWidth - panelW)
    var maxY = widget.layerShell
        ? Math.max(8, b.height - panelH - 8)
        : Math.max(b.availY, b.availY + b.availHeight - panelH)
    var midX = widget.layerShell ? b.width / 2 : (b.availX + b.availWidth / 2)
    var midY = widget.layerShell ? b.height / 2 : (b.availY + b.availHeight / 2)
    var px = (ox + widget.orbSize / 2 > midX) ? (ox + widget.orbSize - panelW) : ox
    var py = (oy + widget.orbSize / 2 > midY) ? (oy + widget.orbSize - panelH) : oy
    return {
        x: Math.max(minX, Math.min(Math.round(px), maxX)),
        y: Math.max(minY, Math.min(Math.round(py), maxY))
    }
}

function handleOrbMoved(widget, shell, orb, rootItem, lx, ly) {
    if (!widget.pressed)
        return
    var pt = orb.mapToItem(rootItem, lx, ly)
    var gp = shell.cursorPos()
    var dx = widget.wayland ? (pt.x - widget.pressX) : (gp.x - widget.pressGlobalX)
    var dy = widget.wayland ? (pt.y - widget.pressY) : (gp.y - widget.pressGlobalY)
    if (!widget.moved) {
        if (Math.abs(dx) + Math.abs(dy) < widget.dragThreshold)
            return
        widget.moved = true
        if (widget.wayland && !widget.layerShell) {
            widget.pressed = false
            widget.startSystemMove()
            return
        }
        if (widget.layerShell) {
            widget.dragSurfaceX = widget.originX
            widget.dragSurfaceY = widget.originY
            widget.dragOrbX = widget.originX
            widget.dragOrbY = widget.originY
            widget.layerDragging = true
            shell.beginLayerDrag()
        } else {
            widget.windowDragging = true
        }
    }
    if (widget.layerShell) {
        var b = shell.widgetScreenBounds()
        var gx = widget.layerDragSurfaceReady ? pt.x : (widget.dragSurfaceX + pt.x)
        var gy = widget.layerDragSurfaceReady ? pt.y : (widget.dragSurfaceY + pt.y)
        widget.dragOrbX = Math.max(8, Math.min(Math.round(gx - widget.pressX), b.width - widget.orbSize - 8))
        widget.dragOrbY = Math.max(8, Math.min(Math.round(gy - widget.pressY), b.height - widget.orbSize - 8))
        return
    }
    widget.x = widget.originX + dx
    widget.y = widget.originY + dy
    widget.clampIntoScreen()
}

function handlePanelDragStart(widget, shell, wx, wy) {
    if (widget.layerShell) {
        widget.pressX = wx
        widget.pressY = wy
        widget.dragSurfaceX = widget.panelPosX
        widget.dragSurfaceY = widget.panelPosY
        widget.dragPanelX = widget.panelPosX
        widget.dragPanelY = widget.panelPosY
        widget.layerDragging = true
        shell.beginLayerDrag()
    } else if (!widget.wayland) {
        var gp = shell.cursorPos()
        widget.pressGlobalX = gp.x
        widget.pressGlobalY = gp.y
        widget.originX = widget.x
        widget.originY = widget.y
        widget.windowDragging = true
    }
}

function handlePanelDragMove(widget, shell, panel, wx, wy) {
    if (widget.layerDragging) {
        var b = shell.widgetScreenBounds()
        var pw = widget.panelWidth + widget.panelPad * 2
        var ph = Math.round(panel.implicitHeight) + widget.panelPad * 2
        var gx = widget.layerDragSurfaceReady ? wx : (widget.dragSurfaceX + wx)
        var gy = widget.layerDragSurfaceReady ? wy : (widget.dragSurfaceY + wy)
        widget.dragPanelX = Math.max(8, Math.min(Math.round(gx - widget.pressX), b.width - pw - 8))
        widget.dragPanelY = Math.max(8, Math.min(Math.round(gy - widget.pressY), b.height - ph - 8))
    } else if (widget.windowDragging) {
        var gp = shell.cursorPos()
        widget.x = widget.originX + (gp.x - widget.pressGlobalX)
        widget.y = widget.originY + (gp.y - widget.pressGlobalY)
        widget.clampIntoScreen()
        widget.orbX = widget.x + widget.anchorX
        widget.orbY = widget.y + widget.anchorY
    }
}

function handlePanelDragEnd(widget, shell, panel) {
    if (widget.layerDragging) {
        widget.layerDragging = false
        var pw = widget.panelWidth + widget.panelPad * 2
        var ph = Math.round(panel.implicitHeight) + widget.panelPad * 2
        widget.panelPosX = widget.dragPanelX
        widget.panelPosY = widget.dragPanelY
        widget.orbX = widget.panelPosX + widget.anchorX
        widget.orbY = widget.panelPosY + widget.anchorY
        shell.endLayerDrag(widget.orbX, widget.orbY, true, widget.panelPosX, widget.panelPosY, pw, ph)
        shell.setLayerInteractive(true)
    } else if (widget.windowDragging) {
        widget.windowDragging = false
        widget.orbX = widget.x + widget.anchorX
        widget.orbY = widget.y + widget.anchorY
        shell.saveWidgetPosition(widget.orbX, widget.orbY)
    }
}
