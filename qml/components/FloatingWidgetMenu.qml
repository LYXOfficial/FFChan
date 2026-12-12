import QtQuick
import QtQuick.Controls
import QtQuick.Effects

// Context menu for the floating drop widget. Hosted in its own window because
// the collapsed orb is only 60 px wide and an in-window popup would clip.
Menu {
    id: widgetMenu

    required property var ownerWindow
    readonly property bool windowsHost: Qt.platform.os === "windows"
    readonly property bool macHost: Qt.platform.os === "osx"
    // Same reason as the panel: the QML shadow is what leaves a plate behind the
    // rounded menu on macOS.
    readonly property bool useQmlShadow: windowsHost || (!appShell.compositorShadowSupported && !macHost)

    width: useQmlShadow ? 210 : 190
    padding: useQmlShadow ? 16 : 6
    popupType: Popup.Window
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    onOpened: {
        widgetMenu.currentIndex = -1
        if (!useQmlShadow && menuBg.Window.window && menuBg.Window.window !== ownerWindow)
            appShell.updateWindowShadow(menuBg.Window.window, 12, 0, true)
    }
    onClosed: {
        widgetMenu.currentIndex = -1
        if (!useQmlShadow && menuBg.Window.window && menuBg.Window.window !== ownerWindow)
            appShell.updateWindowShadow(menuBg.Window.window, 12, 0, false)
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 90; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 70; easing.type: Easing.InQuad }
    }

    background: Item {
        Rectangle {
            id: menuBg
            anchors.fill: parent
            anchors.margins: widgetMenu.useQmlShadow ? 10 : 0
            radius: 12
            color: theme.surfaceColor
            border.width: 1
            border.color: theme.borderColor
        }
        MultiEffect {
            visible: widgetMenu.useQmlShadow
            source: menuBg
            anchors.fill: menuBg
            shadowEnabled: true
            shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.20)
            shadowBlur: 0.75
            shadowVerticalOffset: 4
            shadowHorizontalOffset: 0
            autoPaddingEnabled: false
        }
    }

    component WidgetEntry: MenuItem {
        id: entry
        implicitWidth: widgetMenu.availableWidth
        width: widgetMenu.availableWidth
        implicitHeight: visible ? 34 : 0
        height: visible ? 34 : 0
        padding: 0
        leftPadding: 10
        rightPadding: 10
        hoverEnabled: true
        focusPolicy: Qt.NoFocus

        contentItem: Label {
            text: entry.text
            color: theme.textColor
            font.pixelSize: 13
            font.weight: Font.Medium
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }

        background: Rectangle {
            radius: 7
            color: (entry.hovered || entry.down)
                   ? theme.surfaceHoverColor
                   : Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g, theme.surfaceHoverColor.b, 0.0)

            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }
    }

    WidgetEntry {
        text: (i18n.locale, i18n.tr("tray.show"))
        onTriggered: appShell.showMainWindow()
    }
    WidgetEntry {
        text: (i18n.locale, i18n.tr("tray.settings"))
        onTriggered: appShell.openSettings()
    }
    WidgetEntry {
        visible: (!appShell.waylandSession || appShell.layerShellActive) && appShell.screenCount > 1
        text: (i18n.locale, i18n.tr("widget.menu.nextScreen"))
        onTriggered: appShell.moveWidgetToNextScreen()
    }
    MenuSeparator {
        contentItem: Rectangle { implicitHeight: 1; color: theme.borderColor }
    }
    WidgetEntry {
        text: (i18n.locale, i18n.tr("widget.menu.hide"))
        onTriggered: appShell.setWidgetEnabled(false)
    }
    WidgetEntry {
        text: (i18n.locale, i18n.tr("tray.quit"))
        onTriggered: appShell.quit()
    }
}
