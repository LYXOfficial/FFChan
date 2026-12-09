import QtQuick

// Read-only single-line monospace command preview with mouse selection,
// horizontal scroll-on-drag, Fluent context menu and full-command tooltip.
Item {
    id: root

    property string commandText: ""
    property string placeholderText: ""
    property bool alwaysShowTooltip: false
    property int tooltipMaxWidth: 780

    readonly property bool truncated: input.contentWidth > input.width

    implicitWidth: 0
    implicitHeight: Math.max(input.implicitHeight, placeholder.implicitHeight)
    clip: true

    Text {
        id: placeholder
        anchors.fill: parent
        visible: root.commandText.length === 0
        text: root.placeholderText
        color: theme.mutedTextColor
        font: input.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    TextInput {
        id: input
        anchors.fill: parent
        visible: root.commandText.length > 0
        readOnly: true
        selectByMouse: true
        activeFocusOnTab: root.commandText.length > 0
        text: root.commandText
        color: theme.mutedTextColor
        selectionColor: theme.color
        selectedTextColor: theme.onAccentColor
        font.family: "monospace"
        font.pixelSize: 11
        verticalAlignment: TextInput.AlignVCenter
        cursorVisible: activeFocus && root.commandText.length > 0

        onTextChanged: if (!activeFocus) cursorPosition = 0
        onActiveFocusChanged: if (!activeFocus && !contextMenu.visible) cursorPosition = 0

        TextContextMenuArea {
            editor: input
            contextMenu: contextMenu
        }

        AppContextMenu {
            id: contextMenu
            editor: input
        }
    }

    HoverHandler {
        id: hoverHandler
        cursorShape: root.commandText.length > 0 ? Qt.IBeamCursor : Qt.ArrowCursor
    }

    HelpToolTip {
        visible: hoverHandler.hovered
                 && root.commandText.length > 0
                 && !contextMenu.visible
                 && (root.alwaysShowTooltip || root.truncated)
        text: root.commandText
        maxTextWidth: root.tooltipMaxWidth
        monospace: true
        wrapAnywhere: true
    }
}
