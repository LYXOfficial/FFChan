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

function resolveLayerDragScreenPos(widget, localX, localY) {
    var screenX = widget.surfaceOriginX + localX
    var screenY = widget.surfaceOriginY + localY
    if (widget.dragOriginShiftPending) {
        var oldX = localX + widget.dragPreShiftX
        var oldY = localY + widget.dragPreShiftY
        var distNew = Math.abs(screenX - widget.dragLastScreenX) + Math.abs(screenY - widget.dragLastScreenY)
        var distOld = Math.abs(oldX - widget.dragLastScreenX) + Math.abs(oldY - widget.dragLastScreenY)
        if (distOld < distNew) {
            screenX = oldX
            screenY = oldY
        } else {
            widget.dragOriginShiftPending = false
        }
    }
    widget.dragLastScreenX = screenX
    widget.dragLastScreenY = screenY
    return { x: screenX, y: screenY }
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
            widget.dragRawOrbX = widget.dragOriginX
            widget.dragRawOrbY = widget.dragOriginY
            widget.dragRawPointerX = Math.round(widget.surfaceOriginX + localX)
            widget.dragRawPointerY = Math.round(widget.surfaceOriginY + localY)
            widget.dragLastScreenX = widget.surfaceOriginX + localX
            widget.dragLastScreenY = widget.surfaceOriginY + localY
            widget.dragOriginShiftPending = false
            widget.layerDragging = true
            widget.beginLayerDragSurface()
            return
        }
        widget.windowDragging = true
    }
    if (widget.layerShell) {
        if (!widget.layerDragging)
            return
        var pos = resolveLayerDragScreenPos(widget, localX, localY)
        widget.dragRawPointerX = Math.round(pos.x)
        widget.dragRawPointerY = Math.round(pos.y)
        widget.dragRawOrbX = Math.round(pos.x - widget.pressLocalX)
        widget.dragRawOrbY = Math.round(pos.y - widget.pressLocalY)
        var abs = clampAbs(widget, shell,
                           widget.dragRawOrbX,
                           widget.dragRawOrbY,
                           widget.orbSize, widget.orbSize)
        widget.dragOrbAbsX = abs.x
        widget.dragOrbAbsY = abs.y
        if (widget.dragSurfaceOn) {
            widget.dragOnOtherScreen = shell.updateLayerDragPreview(
                widget.dragRawOrbX, widget.dragRawOrbY, false, 0, 0, 0, 0,
                widget.dragRawPointerX, widget.dragRawPointerY)
        }
        return
    }
    var gp = shell.cursorPos()
    widget.x = widget.dragOriginX + (gp.x - widget.pressGlobalX)
    widget.y = widget.dragOriginY + (gp.y - widget.pressGlobalY)
    widget.clampIntoScreen(true)
}

function handlePanelDragStart(widget, shell, localX, localY) {
    widget.panelDragPressed = true
    widget.panelDragMoved = false
    if (widget.layerShell) {
        widget.pressLocalX = localX
        widget.pressLocalY = localY
    } else if (!widget.wayland) {
        var targetWin = widget.separatePanelWindow ? widget.panelWindowItem : widget
        if (!targetWin)
            return
        var gp = shell.cursorPos()
        widget.pressGlobalX = gp.x
        widget.pressGlobalY = gp.y
        widget.dragOriginX = targetWin.x
        widget.dragOriginY = targetWin.y
        widget.windowDragging = true
    }
}

function handlePanelDragMove(widget, shell, panel, localX, localY) {
    if (widget.layerShell) {
        if (!widget.panelDragPressed)
            return
        if (!widget.panelDragMoved) {
            if (Math.abs(localX - widget.pressLocalX) + Math.abs(localY - widget.pressLocalY) < widget.dragThreshold)
                return
            widget.panelDragMoved = true
            widget.dragPanelAbsX = widget.panelPosX
            widget.dragPanelAbsY = widget.panelPosY
            widget.dragRawPanelX = widget.panelPosX
            widget.dragRawPanelY = widget.panelPosY
            widget.dragOrbAbsX = widget.panelPosX + widget.anchorX
            widget.dragOrbAbsY = widget.panelPosY + widget.anchorY
            widget.dragRawOrbX = widget.dragOrbAbsX
            widget.dragRawOrbY = widget.dragOrbAbsY
            widget.dragRawPointerX = Math.round(widget.surfaceOriginX + localX)
            widget.dragRawPointerY = Math.round(widget.surfaceOriginY + localY)
            widget.dragLastScreenX = widget.surfaceOriginX + localX
            widget.dragLastScreenY = widget.surfaceOriginY + localY
            widget.dragOriginShiftPending = false
            widget.layerDragging = true
            widget.beginLayerDragSurface()
            return
        }
        if (!widget.layerDragging)
            return
        var pw = widget.panelWidth + widget.panelPad * 2
        var ph = Math.round(panel.implicitHeight) + widget.panelPad * 2
        var pos = resolveLayerDragScreenPos(widget, localX, localY)
        widget.dragRawPointerX = Math.round(pos.x)
        widget.dragRawPointerY = Math.round(pos.y)
        widget.dragRawPanelX = Math.round(pos.x - widget.pressLocalX)
        widget.dragRawPanelY = Math.round(pos.y - widget.pressLocalY)
        widget.dragRawOrbX = widget.dragRawPanelX + widget.anchorX
        widget.dragRawOrbY = widget.dragRawPanelY + widget.anchorY
        var abs = clampAbs(widget, shell,
                           widget.dragRawPanelX,
                           widget.dragRawPanelY,
                           pw, ph)
        widget.dragPanelAbsX = abs.x
        widget.dragPanelAbsY = abs.y
        widget.dragOrbAbsX = abs.x + widget.anchorX
        widget.dragOrbAbsY = abs.y + widget.anchorY
        if (widget.dragSurfaceOn) {
            widget.dragOnOtherScreen = shell.updateLayerDragPreview(
                widget.dragRawOrbX, widget.dragRawOrbY, true,
                widget.dragRawPanelX, widget.dragRawPanelY, pw, ph,
                widget.dragRawPointerX, widget.dragRawPointerY)
        }
    } else if (widget.windowDragging) {
        var targetWin = widget.separatePanelWindow ? widget.panelWindowItem : widget
        if (!targetWin)
            return
        var gp = shell.cursorPos()
        targetWin.x = widget.dragOriginX + (gp.x - widget.pressGlobalX)
        targetWin.y = widget.dragOriginY + (gp.y - widget.pressGlobalY)
        widget.clampWindowIntoScreen(targetWin, true)
        widget.panelPosX = targetWin.x
        widget.panelPosY = targetWin.y
        widget.orbX = targetWin.x + widget.anchorX
        widget.orbY = targetWin.y + widget.anchorY
        if (widget.separatePanelWindow) {
            widget.x = widget.orbX
            widget.y = widget.orbY
        }
    }
}

function handlePanelDragEnd(widget, shell, panel) {
    widget.panelDragPressed = false
    widget.panelDragMoved = false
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
        if (widget.dragSurfaceOn) {
            widget.requestLayerDragEnd(widget.orbX, widget.orbY, true,
                                       widget.panelPosX, widget.panelPosY, pw, ph,
                                       widget.dragRawOrbX, widget.dragRawOrbY,
                                       widget.dragRawPanelX, widget.dragRawPanelY,
                                       widget.dragRawPointerX, widget.dragRawPointerY)
        } else {
            widget.abortLayerDragSurface()
        }
    } else if (widget.windowDragging) {
        widget.windowDragging = false
        var targetWin = widget.separatePanelWindow ? widget.panelWindowItem : widget
        if (!targetWin)
            return
        widget.clampWindowIntoScreen(targetWin, false)
        widget.panelPosX = targetWin.x
        widget.panelPosY = targetWin.y
        widget.orbX = targetWin.x + widget.anchorX
        widget.orbY = targetWin.y + widget.anchorY
        if (widget.separatePanelWindow) {
            widget.x = widget.orbX
            widget.y = widget.orbY
        }
        shell.saveWidgetPosition(widget.orbX, widget.orbY)
    }
}
