import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Touch-first replacement for a long ComboBox: a field that opens a centered,
// scrollable selection dialog with optional group headers.
ColumnLayout {
    id: root

    property string label: ""
    property string value: ""
    property string selectedId: ""
    property var groups: []

    signal selected(string id)

    readonly property var flatItems: {
        root.groups
        return flatten()
    }

    function flatten() {
        var out = []
        var source = root.groups || []
        for (var i = 0; i < source.length; ++i) {
            var group = source[i]
            if (group.title && group.title.length > 0)
                out.push({ header: true, id: "", label: group.title })
            var items = group.items || []
            for (var j = 0; j < items.length; ++j)
                out.push({ header: false, id: items[j].id, label: items[j].label })
        }
        return out
    }

    spacing: 6

    Label {
        visible: root.label.length > 0
        Layout.fillWidth: true
        text: root.label
        color: theme.mutedTextColor
        font.pixelSize: 12
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 52
        radius: 14
        color: fieldTap.pressed ? theme.surfaceHoverColor : theme.inputColor
        border.width: 1
        border.color: popup.opened ? theme.accentBorderColor : theme.borderColor

        Behavior on color {
            ColorAnimation { duration: 130 }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 12
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: root.value
                color: theme.textColor
                font.pixelSize: 15
                elide: Text.ElideRight
            }

            MobileIcon {
                name: "chevron-down"
                size: 18
                color: theme.mutedTextColor
            }
        }

        TapHandler {
            id: fieldTap
            onTapped: popup.open()
        }

        Accessible.role: Accessible.ComboBox
        Accessible.name: root.label
        Accessible.description: root.value
        Accessible.onPressAction: popup.open()
    }

    Popup {
        id: popup
        parent: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        width: Math.max(280, Math.min((parent ? parent.width : 400) - 32, 520))
        height: Math.min((parent ? parent.height : 700) * 0.72, 620)
        x: parent ? (parent.width - width) / 2 : 0
        y: parent ? (parent.height - height) / 2 : 0
        padding: 0

        background: Rectangle {
            radius: 24
            color: theme.surfaceColor
            border.width: 1
            border.color: theme.borderColor
        }

        onOpened: {
            mobileUi.activePopup = popup
            var items = root.flatItems
            for (var i = 0; i < items.length; ++i) {
                if (!items[i].header && items[i].id === root.selectedId) {
                    list.positionViewAtIndex(i, ListView.Center)
                    break
                }
            }
        }

        onClosed: {
            if (mobileUi.activePopup === popup)
                mobileUi.activePopup = null
        }

        contentItem: ColumnLayout {
            spacing: 0

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 60

                Label {
                    anchors.left: parent.left
                    anchors.leftMargin: 20
                    anchors.right: closeButton.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.label
                    color: theme.textColor
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                Rectangle {
                    id: closeButton
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: 40
                    height: 40
                    radius: 20
                    color: closeTap.pressed ? theme.surfaceHoverColor : "transparent"

                    MobileIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 20
                        color: theme.mutedTextColor
                    }

                    TapHandler {
                        id: closeTap
                        onTapped: popup.close()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: theme.borderColor
            }

            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: root.flatItems
                boundsBehavior: Flickable.StopAtBounds
                spacing: 0

                ScrollBar.vertical: ScrollBar {
                    policy: list.contentHeight > list.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                }

                delegate: Item {
                    id: row

                    required property var modelData

                    width: list.width
                    height: modelData.header ? 38 : 52

                    Label {
                        visible: row.modelData.header
                        anchors.left: parent.left
                        anchors.leftMargin: 20
                        anchors.right: parent.right
                        anchors.rightMargin: 20
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.header ? row.modelData.label : ""
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        visible: !row.modelData.header
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.topMargin: 2
                        anchors.bottomMargin: 2
                        radius: 12
                        color: row.modelData.id === root.selectedId
                               ? theme.accentSoftColor
                               : (itemTap.pressed ? theme.surfaceHoverColor : "transparent")

                        Label {
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.right: checkIcon.left
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.modelData.label
                            color: row.modelData.id === root.selectedId ? theme.accentTextColor : theme.textColor
                            font.pixelSize: 15
                            font.weight: row.modelData.id === root.selectedId ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }

                        MobileIcon {
                            id: checkIcon
                            visible: row.modelData.id === root.selectedId
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            name: "check"
                            size: 18
                            color: theme.accentTextColor
                        }

                        TapHandler {
                            id: itemTap
                            onTapped: {
                                root.selected(row.modelData.id)
                                popup.close()
                            }
                        }
                    }
                }
            }
        }
    }
}
