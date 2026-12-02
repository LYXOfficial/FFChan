import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ComboBox {
    id: control

    implicitHeight: 36
    leftPadding: 18
    rightPadding: 32
    font.pixelSize: 13
    hoverEnabled: true

    // Highlight border only when hovering or popup is open (never stays stuck lit after mouse leaves)
    readonly property bool visualHighlight: control.popup.visible || control.hovered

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

    contentItem: Text {
        leftPadding: 0
        rightPadding: 4
        text: control.displayText
        font: control.font
        color: control.enabled ? theme.textColor : theme.mutedTextColor
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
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
        height: 34
        padding: 0
        leftPadding: 13
        rightPadding: 10
        highlighted: control.highlightedIndex === index
        hoverEnabled: true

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
                opacity: del.isSelected ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 120 } }
            }

            Text {
                anchors.fill: parent
                text: control.textRole ? (del.modelData[control.textRole] ?? "") : del.modelData
                color: del.isSelected ? theme.accentTextColor : theme.textColor
                font.pixelSize: 13
                font.weight: del.isSelected ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: Rectangle {
            radius: 7
            color: del.hovered
                   ? theme.surfaceHoverColor
                   : del.isSelected
                     ? theme.accentSoftColor
                     : Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g, theme.surfaceHoverColor.b, 0.0)
            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }
    }

    popup: Popup {
        y: control.height + 5
        width: Math.max(control.width, 160)
        implicitHeight: Math.min(Math.max(popupList.contentHeight, control.count * 36) + 10, 280)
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
            currentIndex: control.highlightedIndex
            highlightFollowsCurrentItem: false
            interactive: false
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
}
