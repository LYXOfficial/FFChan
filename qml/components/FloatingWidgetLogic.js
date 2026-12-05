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

function clampAbs(widget, shell, x, y, w, h) {
    var b = shell.widgetScreenBounds()
    return {
        x: Math.max(8, Math.min(Math.round(x), b.width - w - 8)),
        y: Math.max(8, Math.min(Math.round(y), b.height - h - 8))
    }
}

// Layer-shell drags run on a temporary fullscreen drag surface, so the pointer
// coordinates reported by the QML items are screen coordinates minus
// widget.surfaceOrigin (0,0 once the drag surface is up). Everything below is
// expressed as an absolute screen position, which is what the widget needs to
// keep the orb under the pointer and to place it when the drag ends.
function handleOrbMoved(widget, shell, localX, localY) {
    if (!widget.pressed)
        return
    if (!widget.moved) {
        if (Math.abs(localX - widget.pressLocalX) + Math.abs(localY - widget.pressLocalY) < widget.dragThreshold)
            return
        widget.moved = true
        if (widget.wayland && !widget.layerShell) {
            widget.pressed = false
            widget.startSystemMove()
            return
        }
        if (widget.layerShell) {
            widget.dragOrbAbsX = widget.dragOriginX
            widget.dragOrbAbsY = widget.dragOriginY
            widget.layerDragging = true
            widget.beginLayerDragSurface()
            return
        }
        widget.windowDragging = true
    }
    if (widget.layerShell) {
        if (!widget.layerDragging)
            return
        var abs = clampAbs(widget, shell,
                           widget.surfaceOriginX + localX - widget.pressLocalX,
                           widget.surfaceOriginY + localY - widget.pressLocalY,
                           widget.orbSize, widget.orbSize)
        widget.dragOrbAbsX = abs.x
        widget.dragOrbAbsY = abs.y
        return
    }
    var gp = shell.cursorPos()
    widget.x = widget.dragOriginX + (gp.x - widget.pressGlobalX)
    widget.y = widget.dragOriginY + (gp.y - widget.pressGlobalY)
    widget.clampIntoScreen()
}

function handlePanelDragStart(widget, shell, localX, localY) {
    if (widget.layerShell) {
        widget.pressLocalX = localX
        widget.pressLocalY = localY
        widget.dragPanelAbsX = widget.panelPosX
        widget.dragPanelAbsY = widget.panelPosY
        widget.layerDragging = true
        widget.beginLayerDragSurface()
    } else if (!widget.wayland) {
        var gp = shell.cursorPos()
        widget.pressGlobalX = gp.x
        widget.pressGlobalY = gp.y
        widget.dragOriginX = widget.x
        widget.dragOriginY = widget.y
        widget.windowDragging = true
    }
}

function handlePanelDragMove(widget, shell, panel, localX, localY) {
    if (widget.layerShell) {
        if (!widget.layerDragging)
            return
        var pw = widget.panelWidth + widget.panelPad * 2
        var ph = Math.round(panel.implicitHeight) + widget.panelPad * 2
        var abs = clampAbs(widget, shell,
                           widget.surfaceOriginX + localX - widget.pressLocalX,
                           widget.surfaceOriginY + localY - widget.pressLocalY,
                           pw, ph)
        widget.dragPanelAbsX = abs.x
        widget.dragPanelAbsY = abs.y
    } else if (widget.windowDragging) {
        var gp = shell.cursorPos()
        widget.x = widget.dragOriginX + (gp.x - widget.pressGlobalX)
        widget.y = widget.dragOriginY + (gp.y - widget.pressGlobalY)
        widget.clampIntoScreen()
        widget.orbX = widget.x + widget.anchorX
        widget.orbY = widget.y + widget.anchorY
    }
}

function handlePanelDragEnd(widget, shell, panel) {
    if (widget.layerShell) {
        if (!widget.layerDragging)
            return
        widget.layerDragging = false
        var pw = widget.panelWidth + widget.panelPad * 2
        var ph = Math.round(panel.implicitHeight) + widget.panelPad * 2
        widget.panelPosX = widget.dragPanelAbsX
        widget.panelPosY = widget.dragPanelAbsY
        widget.orbX = widget.panelPosX + widget.anchorX
        widget.orbY = widget.panelPosY + widget.anchorY
        if (widget.dragSurfaceOn)
            widget.requestLayerDragEnd(widget.orbX, widget.orbY, true,
                                       widget.panelPosX, widget.panelPosY, pw, ph)
        else
            widget.abortLayerDragSurface()
    } else if (widget.windowDragging) {
        widget.windowDragging = false
        widget.orbX = widget.x + widget.anchorX
        widget.orbY = widget.y + widget.anchorY
        shell.saveWidgetPosition(widget.orbX, widget.orbY)
    }
}
