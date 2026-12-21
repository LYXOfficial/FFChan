import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "UncommonReason.js" as UncommonReason

ComboBox {
    id: control

    implicitHeight: 36
    leftPadding: 18
    rightPadding: 32
    font.pixelSize: 13
    hoverEnabled: true
    // Format pickers with section headers need more room than the default
    // 280 px; callers can raise the popup cap without affecting other combos.
    property int popupMaxHeight: 280

    // Highlight border only when hovering or popup is open (never stays stuck lit after mouse leaves)
    readonly property bool visualHighlight: control.popup.visible || control.hovered

    // Legacy/niche codecs carry `uncommon: true` in their option map; show a
    // small "not recommended" badge in the closed field and the popup.
    readonly property bool currentUncommon: {
        const item = (control.currentIndex >= 0 && control.model)
                     ? control.model[control.currentIndex] : null
        return !!(item && item.uncommon)
    }

    onActivated: control.focus = false

    background: Rectangle {
        radius: 9
        color: !control.enabled
               ? theme.subtleColor
               : control.popup.visible
                 ? theme.surfaceColor
                 : control.hovered
                   ? theme.surfaceHoverColor
                   : theme.inputColor
        border.width: control.popup.visible ? 1.5 : 1
        border.color: control.popup.visible
                      ? theme.accentTextColor
                      : control.hovered
                        ? theme.accentBorderColor
                        : theme.borderColor

        Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
    }

    // Optional full text for the hover tooltip; falls back to the displayed value.
    property string toolTipText: ""

    contentItem: RowLayout {
        spacing: 6
        Text {
            id: contentText
            Layout.fillWidth: true
            text: control.displayText
            font: control.font
            color: control.enabled ? theme.textColor : theme.mutedTextColor
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        Rectangle {
            id: notRecCurrentBadge
            visible: control.currentUncommon
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: notRecCurrent.implicitWidth + 6
            implicitHeight: 14
            radius: 3
            color: theme.accentSoftColor
            border.width: 1
            border.color: theme.accentBorderColor

            readonly property string reasonText: {
                const item = (control.currentIndex >= 0 && control.model)
                             ? control.model[control.currentIndex] : null
                if (!item) return ""
                if (typeof item === "object" && item.uncommonReason === "container")
                    return (i18n.locale, i18n.tr("uncommon.containerMismatch"))
                const id = (typeof item === "object" && item.id !== undefined) ? item.id : item
                return (i18n.locale, i18n.tr(UncommonReason.codecReason(id)))
            }

            Text {
                id: notRecCurrent
                anchors.centerIn: parent
                text: (i18n.locale, i18n.tr("common.notRecommended"))
                color: theme.accentTextColor
                font.pixelSize: 8
                font.weight: Font.DemiBold
            }

            HoverHandler { id: notRecCurrentHover; cursorShape: Qt.WhatsThisCursor }
            HelpToolTip { visible: notRecCurrentHover.hovered; text: notRecCurrentBadge.reasonText }
        }
    }

    indicator: Item {
        x: control.width - width - 11
        y: (control.height - height) / 2
        width: 14
        height: 14

        FaIcon {
            anchors.centerIn: parent
            name: "chevron-down"
            size: 11
            color: control.visualHighlight ? theme.accentTextColor : theme.mutedTextColor
            rotation: control.popup.visible ? 180 : 0
            Behavior on rotation { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
        }
    }

    delegate: ItemDelegate {
        id: del
        required property var modelData
        required property int index

        width: ListView.view ? ListView.view.width : control.width - 10
        height: del.isHeader ? 26 : 34
        enabled: !del.isHeader
        padding: 0
        leftPadding: del.isHeader ? 10 : 13
        rightPadding: 10
        highlighted: control.highlightedIndex === index
        readonly property bool isHeader: !!(modelData && modelData.header === true)
        // Keep ItemDelegate's built-in hover off so QQuickComboBox::itemHovered()
        // does not auto-scroll partially clipped top/bottom rows under the cursor;
        // rowHover drives the visual hover highlight instead.
        hoverEnabled: false

        HoverHandler { id: rowHover }

        readonly property bool isSelected: control.currentIndex === del.index

        contentItem: Item {
            Rectangle {
                width: 3
                height: 16
                radius: 1.5
                color: theme.accentTextColor
                anchors.left: parent.left
                anchors.leftMargin: -10
                anchors.verticalCenter: parent.verticalCenter
                opacity: del.isSelected && !del.isHeader ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 120 } }
            }

            RowLayout {
                anchors.fill: parent
                spacing: 6
                Text {
                    id: itemText
                    Layout.fillWidth: true
                    text: control.textRole ? (del.modelData[control.textRole] ?? "") : del.modelData
                    color: del.isHeader
                           ? theme.mutedTextColor
                           : del.isSelected ? theme.accentTextColor : theme.textColor
                    font.pixelSize: del.isHeader ? 10 : 13
                    font.weight: del.isHeader || del.isSelected ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
                HelpToolTip {
                    visible: rowHover.hovered && itemText.truncated
                    text: itemText.text
                }

                Rectangle {
                    id: notRecDelegateBadge
                    visible: !!(del.modelData && del.modelData.uncommon)
                    Layout.alignment: Qt.AlignVCenter
                    implicitWidth: notRecDelegate.implicitWidth + 6
                    implicitHeight: 14
                    radius: 3
                    color: theme.accentSoftColor
                    border.width: 1
                    border.color: theme.accentBorderColor

                    readonly property string reasonText: {
                        const item = del.modelData
                        if (!item) return ""
                        if (typeof item === "object" && item.uncommonReason === "container")
                            return (i18n.locale, i18n.tr("uncommon.containerMismatch"))
                        const id = (typeof item === "object" && item.id !== undefined) ? item.id : item
                        return (i18n.locale, i18n.tr(UncommonReason.codecReason(id)))
                    }

                    Text {
                        id: notRecDelegate
                        anchors.centerIn: parent
                        text: (i18n.locale, i18n.tr("common.notRecommended"))
                        color: theme.accentTextColor
                        font.pixelSize: 8
                        font.weight: Font.DemiBold
                    }

                    HoverHandler { id: notRecDelegateHover; cursorShape: Qt.WhatsThisCursor }
                    HelpToolTip { visible: notRecDelegateHover.hovered; text: notRecDelegateBadge.reasonText }
                }
            }
        }

        background: Rectangle {
            radius: 7
            color: del.isHeader
                   ? Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g, theme.surfaceHoverColor.b, 0.0)
                   : rowHover.hovered
                     ? theme.surfaceHoverColor
                     : del.isSelected
                       ? theme.accentSoftColor
                       : Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g, theme.surfaceHoverColor.b, 0.0)
            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }
    }

    popup: Popup {
        // Right-align the popup with the field and drop it above the control when
        // there is not enough room below, so it never overflows the window edge.
        width: {
            const available = control.Window && control.Window.width > 0
                              ? control.Window.width - 16 : 2000
            return Math.min(Math.max(control.width, 160), available)
        }
        x: control.width - width
        y: {
            const below = control.height + 5
            const h = implicitHeight
            const sceneY = control.mapToItem(null, 0, below + h).y
            if (control.Window && sceneY > control.Window.height - 8)
                return -h - 5
            return below
        }
        implicitHeight: Math.min(Math.max(popupList.contentHeight, control.count * 36) + 10,
                                 control.popupMaxHeight)
        topMargin: 8
        bottomMargin: 8
        padding: 5

        onOpened: {
            if (control.currentIndex >= 0) {
                Qt.callLater(function() {
                    if (control.popup.visible) {
                        popupList.positionViewAtIndex(control.currentIndex, ListView.Contain)
                    }
                })
            }
        }
        onClosed: control.focus = false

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

        background: Rectangle {
            radius: 11
            color: theme.surfaceColor
            border.width: 1
            border.color: theme.borderColor
        }

        contentItem: ListView {
            id: popupList
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            // Do not bind currentIndex to control.highlightedIndex: ListView
            // auto-scrolls whenever currentIndex changes, which makes the list
            // jump under the cursor when hovering a clipped top/bottom row.
            // Keep interactive: true so touchscreens can drag-scroll directly;
            // hoverEnabled: false on delegates + currentIndex: -1 above already
            // prevent mouse hover from auto-scrolling clipped rows.
            currentIndex: -1
            highlightFollowsCurrentItem: false
            interactive: true
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            spacing: 2
            ScrollBar.vertical: ScrollBar {
                policy: popupList.contentHeight > popupList.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                interactive: true
                width: 8
            }

            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (event) => {
                    const minY = popupList.originY
                    const maxY = minY + Math.max(0, popupList.contentHeight - popupList.height)
                    if (maxY > minY) {
                        const delta = event.pixelDelta.y !== 0
                                      ? event.pixelDelta.y
                                      : (event.angleDelta.y / 120.0) * 72
                        popupList.contentY = Math.max(minY, Math.min(maxY, popupList.contentY - delta))
                    }
                    event.accepted = true
                }
            }
        }
    }

    // Show the full current value on hover (the closed field may elide it, and
    // some fields carry a longer explanation in toolTipText).
    HelpToolTip {
        visible: control.hovered
        text: control.toolTipText.length > 0 ? control.toolTipText : control.displayText
    }
}
