import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

// Custom Fluent-styled context menu for the Windows system tray icon, matching
// FloatingWidgetMenu's rounded card and AppComboBox-style borderless hover.
Window {
    id: trayPopup

    readonly property bool windowsHost: Qt.platform.os === "windows"
    readonly property int pad: windowsHost ? 10 : 0
    readonly property int menuWidth: 196

    flags: Qt.Popup | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
    color: "transparent"
    visible: false
    width: menuWidth + pad * 2
    height: Math.round(menuCol.implicitHeight) + 12 + pad * 2

    function openAt(globalX, globalY) {
        trayPopup.x = globalX - pad
        trayPopup.y = globalY - pad
        trayPopup.show()
        trayPopup.raise()
        trayPopup.requestActivate()
    }

    onActiveChanged: {
        if (!trayPopup.active && trayPopup.visible)
            trayPopup.visible = false
    }

    Item {
        id: rootItem
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: trayPopup.visible = false

        MultiEffect {
            visible: trayPopup.windowsHost
            source: menuCard
            anchors.fill: menuCard
            shadowEnabled: true
            shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.20)
            shadowBlur: 0.75
            shadowVerticalOffset: 4
            shadowHorizontalOffset: 0
            autoPaddingEnabled: false
        }

        Rectangle {
            id: menuCard
            anchors.fill: parent
            anchors.margins: trayPopup.pad
            radius: 12
            color: theme.surfaceColor
            border.width: 1
            border.color: theme.borderColor

            ColumnLayout {
                id: menuCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 6
                spacing: 2

                TrayEntry {
                    text: (i18n.locale, i18n.tr("tray.show"))
                    onTriggered: appShell.showMainWindow()
                }

                TrayEntry {
                    text: (i18n.locale, i18n.tr("tray.widget"))
                    checked: appShell.widgetEnabled
                    showCheck: true
                    onTriggered: appShell.setWidgetEnabled(!appShell.widgetEnabled)
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 3
                    Layout.bottomMargin: 3
                    implicitHeight: 1
                    color: theme.borderColor
                }

                TrayEntry {
                    text: (i18n.locale, i18n.tr("tray.settings"))
                    onTriggered: appShell.openSettings()
                }

                TrayEntry {
                    text: (i18n.locale, i18n.tr("tray.quit"))
                    onTriggered: appShell.quit()
                }
            }
        }
    }

    component TrayEntry: Item {
        id: entry

        property string text: ""
        property bool checked: false
        property bool showCheck: false
        signal triggered()

        Layout.fillWidth: true
        implicitHeight: 34

        Rectangle {
            anchors.fill: parent
            radius: 7
            color: (entryHover.hovered || entryMouse.pressed)
                   ? theme.surfaceHoverColor
                   : Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g, theme.surfaceHoverColor.b, 0.0)

            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: entry.text
                color: theme.textColor
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            FaIcon {
                visible: entry.showCheck && entry.checked
                name: "check"
                size: 11
                color: theme.accentTextColor
            }
        }

        HoverHandler {
            id: entryHover
            cursorShape: Qt.PointingHandCursor
        }

        MouseArea {
            id: entryMouse
            anchors.fill: parent
            onClicked: {
                trayPopup.visible = false
                entry.triggered()
            }
        }
    }
}
