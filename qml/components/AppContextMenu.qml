import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Fluent-styled context menu shared by editable text fields and read-only log
// views. Declare it next to the editor it acts on, and drive it with
// TextContextMenuArea so right-click never falls back to the style-provided
// native menu (which is square, oversized and unthemed).
Menu {
    id: menu

    // TextInput / TextEdit / TextArea the actions operate on.
    required property Item editor

    // Read-only viewers (task logs, install logs) only get copy / select-all.
    readonly property bool canEdit: editor !== null && !editor.readOnly

    // Selection snapshot taken by TextContextMenuArea before the popup steals
    // the focus; copied/cut text still works when the control dropped it.
    property int savedSelectionStart: -1
    property int savedSelectionEnd: -1
    readonly property bool hasSelection: menu.editor !== null
                                              && (menu.editor.selectedText.length > 0
                                                  || menu.savedSelectionEnd > menu.savedSelectionStart)

    function restoreSelection() {
        if (!menu.editor || menu.savedSelectionEnd <= menu.savedSelectionStart)
            return
        if (menu.editor.selectedText.length === 0)
            menu.editor.select(menu.savedSelectionStart, menu.savedSelectionEnd)
    }

    onOpened: restoreSelection()

    width: 208
    padding: 6
    popupType: Popup.Item
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 120; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 130; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 85; easing.type: Easing.InQuad }
            NumberAnimation { property: "scale"; from: 1.0; to: 0.97; duration: 85; easing.type: Easing.InQuad }
        }
    }

    background: Rectangle {
        radius: 12
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
    }

    component Entry: MenuItem {
        id: entry

        property string iconName: ""

        // Hidden entries collapse to zero height so read-only menus stay compact.
        implicitWidth: menu.availableWidth
        width: menu.availableWidth
        implicitHeight: visible ? 34 : 0
        height: visible ? 34 : 0
        padding: 0
        leftPadding: 10
        rightPadding: 10

        contentItem: RowLayout {
            spacing: 9

            FaIcon {
                name: entry.iconName
                size: 13
                color: entry.enabled ? theme.accentTextColor : theme.mutedTextColor
                opacity: entry.enabled ? 1.0 : 0.55
            }

            Label {
                Layout.fillWidth: true
                text: entry.text
                color: entry.enabled ? theme.textColor : theme.mutedTextColor
                opacity: entry.enabled ? 1.0 : 0.6
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: Rectangle {
            radius: 8
            // Never fade to "transparent": it is #00000000, so ColorAnimation
            // drags the RGB channels towards black and sweeping the pointer
            // leaves dark smears. Fade to the same colour with alpha 0.
            color: (entry.highlighted || entry.down)
                   ? theme.surfaceHoverColor
                   : Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g,
                             theme.surfaceHoverColor.b, 0)
            border.width: entry.highlighted ? 1 : 0
            border.color: theme.accentBorderColor

            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
        }
    }

    component Separator: MenuSeparator {
        // Hidden separators must not leave a gap behind in read-only menus.
        implicitHeight: visible ? 9 : 0
        height: visible ? 9 : 0
        padding: 0
        topPadding: 4
        bottomPadding: 4

        contentItem: Rectangle {
            implicitWidth: 0
            implicitHeight: 1
            color: theme.borderColor
        }
    }

    Entry {
        iconName: "undo"
        text: (i18n.locale, i18n.tr("contextMenu.undo"))
        visible: menu.canEdit
        enabled: menu.canEdit && menu.editor.canUndo
        onTriggered: menu.editor.undo()
    }
    Entry {
        iconName: "redo"
        text: (i18n.locale, i18n.tr("contextMenu.redo"))
        visible: menu.canEdit
        enabled: menu.canEdit && menu.editor.canRedo
        onTriggered: menu.editor.redo()
    }

    Separator { visible: menu.canEdit }

    Entry {
        iconName: "cut"
        text: (i18n.locale, i18n.tr("contextMenu.cut"))
        visible: menu.canEdit
        enabled: menu.canEdit && menu.hasSelection
        onTriggered: {
            menu.restoreSelection()
            menu.editor.cut()
        }
    }
    Entry {
        iconName: "copy"
        text: (i18n.locale, i18n.tr("contextMenu.copy"))
        enabled: menu.hasSelection
        onTriggered: {
            menu.restoreSelection()
            menu.editor.copy()
        }
    }
    Entry {
        iconName: "paste"
        text: (i18n.locale, i18n.tr("contextMenu.paste"))
        visible: menu.canEdit
        enabled: menu.canEdit && menu.editor.canPaste
        onTriggered: menu.editor.paste()
    }
    Entry {
        iconName: "trash"
        text: (i18n.locale, i18n.tr("contextMenu.delete"))
        visible: menu.canEdit
        enabled: menu.canEdit && menu.hasSelection
        onTriggered: {
            menu.restoreSelection()
            menu.editor.remove(menu.editor.selectionStart, menu.editor.selectionEnd)
        }
    }

    Separator { visible: menu.canEdit }

    Entry {
        iconName: "th-large"
        text: (i18n.locale, i18n.tr("contextMenu.selectAll"))
        enabled: menu.editor !== null && menu.editor.length > 0
                       && menu.editor.selectedText.length !== menu.editor.length
        onTriggered: menu.editor.selectAll()
    }
}
