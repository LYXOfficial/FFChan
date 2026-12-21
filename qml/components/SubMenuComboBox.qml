import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// lint:allow-long-file: the hover-intent timers, the flyout reveal animation
// and both panels are one state machine; splitting them hides the step order.
//
// Combo box whose popup is a two-panel flyout: the left panel lists optional
// top-level entries plus one row per group, and hovering a group reveals its
// entries in the right panel. The flyout is drawn by this themed Popup instead
// of a native Menu so it follows the app theme.
//
// Hover handling: the first group opens the flyout at once, switching to
// another group waits a short moment, and closing is delayed and cancelled
// while the pointer is over the flyout, so a diagonal move towards the right
// panel never flips or drops it under the cursor.
Rectangle {
    id: control

    property string currentId: ""
    property string currentLabel: ""
    property var topItems: []        // [{ id, label }]
    property var groups: []          // [{ key, title, items: [{ id, label }] }]
    property int leftWidth: 230
    property int rightWidth: 206
    property int maxPopupHeight: 500
    property int maxFlyoutHeight: 380

    signal selected(string id)

    readonly property int rowHeight: 34
    readonly property int separatorHeight: 9
    readonly property int gap: 8
    readonly property bool opened: popup.visible

    implicitHeight: 36
    radius: 9
    color: popup.visible ? theme.surfaceColor
                         : fieldArea.containsMouse ? theme.surfaceHoverColor : theme.inputColor
    border.width: popup.visible ? 1.5 : 1
    border.color: popup.visible ? theme.accentTextColor
                                : fieldArea.containsMouse ? theme.accentBorderColor : theme.borderColor

    Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

    // ---- model ----------------------------------------------------------

    function buildMainRows() {
        const rows = []
        const tops = control.topItems ? control.topItems : []
        for (let i = 0; i < tops.length; ++i)
            rows.push({ kind: "item", id: tops[i].id, label: tops[i].label })
        if (tops.length > 0)
            rows.push({ kind: "separator" })
        const list = control.groups ? control.groups : []
        for (let i = 0; i < list.length; ++i)
            rows.push({ kind: "group", key: list[i].key, label: list[i].title })
        return rows
    }

    function buildFlyoutRows(key) {
        const list = control.groups ? control.groups : []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].key !== key)
                continue
            const items = list[i].items ? list[i].items : []
            const rows = []
            for (let j = 0; j < items.length; ++j)
                rows.push({ kind: "item", id: items[j].id, label: items[j].label })
            return rows
        }
        return []
    }

    function mainRowsHeight() {
        const rows = control.mainRows
        let total = 0
        for (let i = 0; i < rows.length; ++i)
            total += rows[i].kind === "separator" ? control.separatorHeight : control.rowHeight
        return total
    }

    readonly property var mainRows: buildMainRows()
    readonly property var flyoutRows: activeGroup.length > 0 ? buildFlyoutRows(activeGroup) : []
    readonly property int flyoutContentHeight: flyoutRows.length * rowHeight
    readonly property int flyoutHeight: activeGroup.length > 0
                                        ? Math.min(maxFlyoutHeight, 12 + flyoutContentHeight) : 0
    readonly property int mainHeight: Math.min(mainRowsHeight(), maxPopupHeight - 12)

    // Sizes come from the model, not from ListView.contentHeight, so the popup
    // never has to grow after it is already on screen.
    readonly property real desiredHeight: Math.min(maxPopupHeight,
        Math.max(12 + mainHeight, activeGroup.length > 0 ? flyoutY + flyoutHeight : 0))

    readonly property real popupX: {
        const win = control.Window.window
        if (!win || win.width <= 0)
            return 0
        const full = control.leftWidth + control.gap + control.rightWidth
        const sceneX = control.mapToItem(null, 0, 0).x
        const overflow = sceneX + full - (win.width - 8)
        return overflow > 0 ? Math.max(8 - sceneX, -overflow) : 0
    }

    readonly property bool flipUp: {
        const win = control.Window.window
        if (!win || win.height <= 0)
            return false
        const bottom = control.mapToItem(null, 0, control.height + 4).y + control.desiredHeight
        return bottom > win.height - 8
    }

    // ---- flyout state ---------------------------------------------------

    property string activeGroup: ""
    property string pendingKey: ""
    property real pendingRowY: 0
    property real flyoutY: 6
    property real flyoutReveal: 0
    property bool hidePending: false
    // Time of the last popup close: a press on the field can close the popup
    // through CloseOnPressOutsideParent before the field itself sees it, and
    // that same press must not reopen it.
    property real closedAt: 0

    function cancelHide() {
        hideTimer.stop()
        if (hidePending) {
            hidePending = false
            hideAnim.stop()
        }
    }

    function requestGroup(key, rowY, immediate) {
        cancelHide()
        if (activeGroup === key) {
            // Already showing this group: re-hovering or clicking it must not
            // replay the entrance animation.
            groupTimer.stop()
            revealAnim.restart()
            return
        }
        pendingKey = key
        pendingRowY = rowY
        groupTimer.interval = (immediate === true || activeGroup.length === 0) ? 0 : 110
        groupTimer.restart()
    }

    function requestHide() {
        groupTimer.stop()
        if (activeGroup.length > 0)
            hideTimer.restart()
    }

    function applyPendingGroup() {
        if (pendingKey.length === 0)
            return
        const rows = buildFlyoutRows(pendingKey)
        if (rows.length === 0)
            return
        const h = Math.min(maxFlyoutHeight, 12 + rows.length * rowHeight)
        const y = Math.max(6, Math.min(pendingRowY, maxPopupHeight - h - 6))
        const fresh = activeGroup.length === 0 || hidePending

        groupTimer.stop()
        revealAnim.stop()
        hideAnim.stop()
        moveAnim.stop()
        hidePending = false
        activeGroup = pendingKey

        if (fresh) {
            // Nothing was on screen: place the panel directly and fade it in.
            flyoutY = y
            flyoutReveal = 0
            revealAnim.restart()
        } else {
            // Already open: glide to the new row and let the panel resize. The
            // entries swap instantly because every group owns its own list, so
            // nothing dims and no frame shows an empty panel.
            moveAnim.to = y
            moveAnim.restart()
        }
    }

    function hideFlyout() {
        if (activeGroup.length === 0)
            return
        groupTimer.stop()
        hidePending = true
        hideAnim.restart()
    }

    function resetFlyout() {
        groupTimer.stop()
        hideTimer.stop()
        revealAnim.stop()
        hideAnim.stop()
        moveAnim.stop()
        hidePending = false
        pendingKey = ""
        activeGroup = ""
        flyoutReveal = 0
    }

    function choose(id) {
        control.selected(id)
        popup.close()
    }

    function openPopup() {
        resetFlyout()
        popup.open()
    }

    // ---- field ----------------------------------------------------------

    // Closing happens on press, so a second click on the box dismisses the
    // popup even when the popup already closed itself on that same press.
    // Opening waits for the click, so the press that closed nothing cannot
    // immediately close the popup it just opened.
    MouseArea {
        id: fieldArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        property bool pressedWhileOpen: false

        onPressed: {
            pressedWhileOpen = popup.opened || popup.visible
            if (pressedWhileOpen)
                popup.close()
        }

        onClicked: {
            if (pressedWhileOpen || popup.opened || popup.visible) {
                pressedWhileOpen = false
                popup.close()
                return
            }
            // The press may already have closed the popup through
            // CloseOnPressOutsideParent; that click must not reopen it.
            if (Date.now() - control.closedAt < 300)
                return
            control.openPopup()
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 11
        spacing: 6

        Text {
            Layout.fillWidth: true
            text: control.currentLabel.length > 0 ? control.currentLabel : control.currentId
            color: theme.textColor
            font.pixelSize: 13
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }

        FaIcon {
            name: "chevron-down"
            size: 11
            color: control.opened || fieldArea.containsMouse ? theme.accentTextColor : theme.mutedTextColor
            rotation: control.opened ? 180 : 0
            Behavior on rotation { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
        }
    }

    HelpToolTip {
        visible: fieldArea.containsMouse && !popup.visible
        text: control.currentLabel.length > 0 ? control.currentLabel : control.currentId
    }

    // ---- hover intent ---------------------------------------------------

    Timer {
        id: groupTimer
        interval: 0
        onTriggered: control.applyPendingGroup()
    }

    Timer {
        id: hideTimer
        interval: 220
        onTriggered: control.hideFlyout()
    }

    NumberAnimation {
        id: revealAnim
        target: control
        property: "flyoutReveal"
        to: 1
        duration: 170
        easing.type: Easing.OutCubic
    }

    NumberAnimation {
        id: hideAnim
        target: control
        property: "flyoutReveal"
        to: 0
        duration: 120
        easing.type: Easing.InQuad
        onFinished: {
            if (control.hidePending) {
                control.hidePending = false
                control.activeGroup = ""
            }
        }
    }

    NumberAnimation {
        id: moveAnim
        target: control
        property: "flyoutY"
        duration: 190
        easing.type: Easing.OutCubic
    }

    // ---- popup ----------------------------------------------------------

    Popup {
        id: popup
        parent: control
        x: control.popupX
        y: control.flipUp ? -(height + 4) : control.height + 4
        width: control.activeGroup.length > 0
               ? control.leftWidth + control.gap + control.rightWidth : control.leftWidth
        height: control.desiredHeight
        padding: 0
        focus: true
        // Pressing the field itself closes the popup too, so a second click on
        // the box always dismisses it; fieldArea.onPressed keeps that press
        // from reopening it.
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onAboutToHide: {
            control.closedAt = Date.now()
            control.resetFlyout()
        }
        onClosed: {
            control.closedAt = Date.now()
            control.resetFlyout()
            control.focus = false
        }

        Behavior on width { NumberAnimation { duration: 190; easing.type: Easing.OutCubic } }
        Behavior on height { NumberAnimation { duration: 190; easing.type: Easing.OutCubic } }

        // Same open/close motion as AppComboBox so both pickers feel alike.
        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
            }
        }
        exit: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 110; easing.type: Easing.InCubic }
                NumberAnimation { property: "scale"; from: 1.0; to: 0.97; duration: 110; easing.type: Easing.InCubic }
            }
        }

        background: Item {
            Rectangle {
                x: 0
                y: 0
                width: control.leftWidth
                height: Math.min(popup.height, 12 + control.mainHeight)
                radius: 12
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.borderColor
            }
        }

        contentItem: Item {
            ListView {
                id: mainList
                x: 6
                y: 6
                width: control.leftWidth - 12
                height: control.mainHeight
                clip: true
                interactive: true
                flickableDirection: Flickable.VerticalFlick
                model: control.mainRows
                boundsBehavior: Flickable.StopAtBounds

                ScrollBar.vertical: ScrollBar {
                    policy: mainList.contentHeight > mainList.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    interactive: true
                    width: 8
                }

                delegate: ItemDelegate {
                    id: mainRow
                    required property var modelData

                    width: ListView.view ? ListView.view.width : 0
                    height: modelData.kind === "separator" ? control.separatorHeight : control.rowHeight
                    padding: 0
                    enabled: modelData.kind !== "separator"
                    hoverEnabled: enabled

                    function rowY() {
                        return mainRow.mapToItem(popup.contentItem, 0, 0).y
                    }

                    onHoveredChanged: {
                        if (!hovered || mainList.moving || mainList.dragging)
                            return
                        if (modelData.kind === "group")
                            control.requestGroup(modelData.key, rowY(), false)
                        else
                            control.requestHide()
                    }

                    onClicked: {
                        if (modelData.kind === "group")
                            control.requestGroup(modelData.key, rowY(), true)
                        else if (modelData.kind === "item")
                            control.choose(modelData.id)
                    }

                    background: Rectangle {
                        radius: 7
                        // Never fade to "transparent": it is #00000000, so
                        // ColorAnimation drags the RGB channels towards black
                        // and sweeping the pointer leaves dark smears. Fade to
                        // the same colour with alpha 0 instead.
                        color: mainRow.hovered || (modelData.kind === "group"
                                                   && control.activeGroup === modelData.key)
                               ? theme.surfaceHoverColor
                               : Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g,
                                         theme.surfaceHoverColor.b, 0)
                        Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
                    }

                    contentItem: Item {
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 9
                            anchors.rightMargin: 9
                            spacing: 7

                            Label {
                                Layout.fillWidth: true
                                text: modelData.kind === "separator" ? "" : modelData.label
                                color: modelData.kind === "group" ? theme.mutedTextColor : theme.textColor
                                font.pixelSize: modelData.kind === "group" ? 11 : 13
                                font.weight: modelData.kind === "group" ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                                verticalAlignment: Text.AlignVCenter
                            }

                            FaIcon {
                                visible: modelData.kind === "group"
                                name: "chevron-right"
                                size: 10
                                color: theme.mutedTextColor
                            }

                            Label {
                                visible: modelData.kind === "item" && control.currentId === modelData.id
                                text: "✓"
                                color: theme.accentTextColor
                                font.pixelSize: 12
                                font.weight: Font.Bold
                            }
                        }

                        Rectangle {
                            visible: modelData.kind === "separator"
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            height: 1
                            color: theme.borderColor
                        }
                    }
                }
            }

            Item {
                id: flyout
                x: control.leftWidth + control.gap - (1 - control.flyoutReveal) * 10
                y: control.flyoutY
                width: control.rightWidth
                height: control.flyoutHeight
                visible: control.activeGroup.length > 0
                opacity: control.flyoutReveal
                scale: 0.97 + 0.03 * control.flyoutReveal
                transformOrigin: Item.TopLeft

                Behavior on height { NumberAnimation { duration: 190; easing.type: Easing.OutCubic } }

                HoverHandler {
                    id: flyoutHover
                    onHoveredChanged: {
                        if (!hovered)
                            return
                        // The pointer made it into the flyout: cancel a pending
                        // switch or close and bring the panel back to full.
                        groupTimer.stop()
                        control.cancelHide()
                        revealAnim.restart()
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: 12
                    color: theme.surfaceColor
                    border.width: 1
                    border.color: theme.borderColor
                }

                Item {
                    id: flyoutBody
                    x: 6
                    y: 6
                    width: control.rightWidth - 12
                    height: Math.max(0, Math.min(control.flyoutContentHeight, flyout.height - 12))

                    // One list per group, all created up front. Switching groups
                    // only toggles visibility, so the panel never shows a frame
                    // without rows while a shared model is rebuilt.
                    Repeater {
                        model: control.groups

                        delegate: ListView {
                            id: groupList
                            required property var modelData

                            anchors.fill: parent
                            visible: control.activeGroup === modelData.key
                            clip: true
                            interactive: true
                            flickableDirection: Flickable.VerticalFlick
                            model: modelData.items ? modelData.items : []
                            boundsBehavior: Flickable.StopAtBounds

                            ScrollBar.vertical: ScrollBar {
                                policy: groupList.contentHeight > groupList.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                                interactive: true
                                width: 8
                            }

                            delegate: ItemDelegate {
                                id: flyoutRow
                                required property var modelData

                                width: ListView.view ? ListView.view.width : 0
                                height: control.rowHeight
                                padding: 0
                                hoverEnabled: true

                                background: Rectangle {
                                    radius: 7
                                    color: flyoutRow.hovered
                                           ? theme.surfaceHoverColor
                                           : Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g,
                                                     theme.surfaceHoverColor.b, 0)
                                    Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
                                }

                                contentItem: RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 9
                                    anchors.rightMargin: 9
                                    spacing: 6

                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.label
                                        color: theme.textColor
                                        font.pixelSize: 13
                                        elide: Text.ElideRight
                                        verticalAlignment: Text.AlignVCenter
                                    }

                                    Label {
                                        visible: control.currentId === modelData.id
                                        text: "✓"
                                        color: theme.accentTextColor
                                        font.pixelSize: 12
                                        font.weight: Font.Bold
                                    }
                                }

                                onClicked: control.choose(modelData.id)
                            }
                        }
                    }
                }
            }
        }
    }
}
