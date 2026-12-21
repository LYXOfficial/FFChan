import QtQuick
import QtQuick.Controls

TextField {
    id: control

    implicitHeight: 36
    leftPadding: 12
    rightPadding: 12
    font.pixelSize: 13
    color: theme.textColor
    placeholderTextColor: theme.mutedTextColor
    selectionColor: theme.color
    selectedTextColor: theme.onAccentColor
    selectByMouse: true
    hoverEnabled: true

    // R6-12: a programmatic text update (e.g. a new long output path) would otherwise leave
    // the cursor at the end, scrolling the beginning of the path out of view.
    onTextChanged: if (!activeFocus) cursorPosition = 0

    background: Rectangle {
        radius: 9
        color: !control.enabled
               ? theme.subtleColor
               : control.activeFocus
                 ? theme.surfaceColor
                 : control.hovered
                   ? theme.surfaceHoverColor
                   : theme.inputColor
        border.width: control.activeFocus ? 1.5 : 1
        border.color: control.activeFocus
                      ? theme.accentTextColor
                      : control.hovered
                        ? theme.accentBorderColor
                        : theme.borderColor

        Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
        Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
    }

    TextContextMenuArea {
        editor: control
        contextMenu: controlMenu
    }

    TapHandler {
        acceptedDevices: PointerDevice.TouchScreen
        onTapped: {
            if (!control.activeFocus)
                control.forceActiveFocus()
            if (!control.readOnly)
                Qt.inputMethod.show()
        }
    }

    AppContextMenu {
        id: controlMenu
        editor: control
    }
}
