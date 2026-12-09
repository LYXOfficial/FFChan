import QtQuick

// Right-click gesture for text editors. It forwards the click position to the
// app's Fluent context menu and keeps the press away from the control, so newer
// Qt styles never open their own unstyled text-editing menu on top of ours.
MouseArea {
    id: root

    property Item editor: null
    property AppContextMenu contextMenu: null

    anchors.fill: parent
    acceptedButtons: Qt.RightButton
    cursorShape: Qt.IBeamCursor

    Component.onCompleted: {
        if (root.editor)
            sysfetch.disableStyleTextContextMenu(root.editor)
    }

    onPressed: (mouse) => {
        if (!root.editor || !root.contextMenu) {
            mouse.accepted = false
            return
        }
        // Snapshot the selection before the focus moves to the popup: opening the
        // menu used to clear it, so Copy silently did nothing. If the editor had
        // no selection yet and focusing it triggers selectAll() (e.g. spinbox),
        // capture that selection as well.
        root.contextMenu.savedSelectionStart = root.editor.selectionStart
        root.contextMenu.savedSelectionEnd = root.editor.selectionEnd
        root.editor.forceActiveFocus()
        if (root.contextMenu.savedSelectionEnd <= root.contextMenu.savedSelectionStart
                && root.editor.selectionEnd > root.editor.selectionStart) {
            root.contextMenu.savedSelectionStart = root.editor.selectionStart
            root.contextMenu.savedSelectionEnd = root.editor.selectionEnd
        }
        mouse.accepted = true
    }
    onClicked: (mouse) => {
        if (mouse.button !== Qt.RightButton || !root.contextMenu) return
        root.contextMenu.popup(mouse.x, mouse.y)
        root.contextMenu.restoreSelection()
    }
}
