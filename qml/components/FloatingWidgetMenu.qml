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
    readonly property int shadowPad: useQmlShadow ? 14 : 0

    width: 190 + shadowPad * 2
    padding: 6 + shadowPad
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

    background: Item {
        MultiEffect {
            visible: widgetMenu.useQmlShadow
            source: menuBg
            anchors.fill: menuBg
            autoPaddingEnabled: true
            blurMax: 12
            shadowEnabled: true
            shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.20)
            shadowBlur: 0.7
            shadowVerticalOffset: 3
            shadowHorizontalOffset: 0
        }
        Rectangle {
            id: menuBg
            anchors.fill: parent
            anchors.margins: widgetMenu.shadowPad
            radius: 12
            color: theme.surfaceColor
            border.width: 1
            border.color: theme.borderColor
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
