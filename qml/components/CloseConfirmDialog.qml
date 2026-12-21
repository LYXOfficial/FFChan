import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Shown on the first window close (to pick minimize-to-tray vs quit) and on
// subsequent closes whenever "close to tray" is turned off, with an amber
// warning whenever tasks are still active.
Popup {
    id: dialog

    readonly property bool trayAvailable: typeof appShell !== "undefined" && appShell !== null
                                          && appShell.trayAvailable && appShell.trayEnabled
    readonly property int activeTasks: typeof taskQueue !== "undefined" && taskQueue !== null
                                       ? taskQueue.activeCount : 0
    property bool rememberMinimize: true

    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: 430
    padding: 20

    function openPrompt() {
        rememberMinimize = !appShell.closePrompted
        open()
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.94; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110; easing.type: Easing.InQuad }
            NumberAnimation { property: "scale"; from: 1.0; to: 0.96; duration: 110; easing.type: Easing.InQuad }
        }
    }

    background: Rectangle {
        radius: 16
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.dark ? 0.55 : 0.28)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            FaIcon {
                name: dialog.activeTasks > 0 ? "exclamation-circle" : "power-off"
                size: 18
                color: dialog.activeTasks > 0 ? "#E59400" : theme.accentTextColor
            }
            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("closeConfirm.title"))
                color: theme.textColor
                font.pixelSize: 15
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }
        }

        Label {
            Layout.fillWidth: true
            text: dialog.trayAvailable
                  ? (i18n.locale, i18n.tr("closeConfirm.bodyTray"))
                  : (i18n.locale, i18n.tr("closeConfirm.bodyQuit"))
            color: theme.mutedTextColor
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            visible: dialog.activeTasks > 0
            text: (i18n.locale, i18n.tr("closeConfirm.activeTasksWarning"))
                      .replace("%1", String(dialog.activeTasks))
            color: "#E59400"
            font.pixelSize: 12
            font.weight: Font.Medium
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dialog.trayAvailable
            spacing: 8

            Rectangle {
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                radius: 4
                color: dialog.rememberMinimize
                       ? theme.color
                       : Qt.rgba(theme.color.r, theme.color.g, theme.color.b, 0.0)
                border.width: dialog.rememberMinimize ? 0 : 1.5
                border.color: theme.borderColor

                Behavior on color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
                Behavior on border.color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }

                FaIcon {
                    anchors.centerIn: parent
                    opacity: dialog.rememberMinimize ? 1.0 : 0.0
                    scale: dialog.rememberMinimize ? 1.0 : 0.55
                    name: "check"
                    size: 10
                    color: theme.onAccentColor

                    Behavior on opacity { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                    Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutBack } }
                }
            }

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("closeConfirm.remember"))
                color: theme.mutedTextColor
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            HoverHandler {
                cursorShape: Qt.PointingHandCursor
            }

            TapHandler {
                onTapped: dialog.rememberMinimize = !dialog.rememberMinimize
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            Item { Layout.fillWidth: true }
            PillButton {
                text: (i18n.locale, i18n.tr("common.cancel"))
                verticalPadding: 6
                onClicked: dialog.close()
            }
            PillButton {
                text: (i18n.locale, i18n.tr("closeConfirm.quit"))
                verticalPadding: 6
                onClicked: {
                    dialog.close()
                    appShell.confirmCloseQuit()
                }
            }
            PillButton {
                visible: dialog.trayAvailable
                primary: true
                text: (i18n.locale, i18n.tr("closeConfirm.minimizeToTray"))
                verticalPadding: 6
                onClicked: {
                    const remember = dialog.rememberMinimize
                    dialog.close()
                    appShell.confirmCloseToTray(remember)
                }
            }
        }
    }
}
