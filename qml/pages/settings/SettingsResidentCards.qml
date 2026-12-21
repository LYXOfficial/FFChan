import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// lint:allow-long-file: tray, floating widget, and shell integration cards form one residency settings section
// Background residency: tray icon and menu, close-to-tray, hidden start,
// autostart, the always-on floating drop widget and the
// Windows / Linux context menu.
// macOS has no Finder menu here (a Quick Action / Finder Sync extension would
// be a separate signed bundle), so the shell card stays hidden there while the
// autostart switch works through ~/Library/LaunchAgents.
ColumnLayout {
    id: root
    Layout.fillWidth: true
    spacing: 12

    readonly property var shell: appShell.shell
    readonly property bool trayUsable: appShell.trayAvailable && appShell.trayEnabled

    SettingsCard {
        Layout.fillWidth: true
        title: (i18n.locale, i18n.tr("settings.trayTitle"))
        description: (i18n.locale, i18n.tr("settings.trayDesc"))

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.trayIconTitle"))
            description: appShell.trayAvailable
                         ? (i18n.locale, i18n.tr("settings.trayIconDesc"))
                         : (i18n.locale, i18n.tr("settings.trayUnavailable"))

            AppSwitch {
                enabled: appShell.trayAvailable
                checked: settings.get("tray/enabled", "true") === "true"
                onToggled: settings.set("tray/enabled", checked ? "true" : "false")
            }
        }

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.closeToTrayTitle"))
            description: (i18n.locale, i18n.tr("settings.closeToTrayDesc"))

            AppSwitch {
                id: closeToTraySwitch
                enabled: root.trayUsable
                checked: settings.get("tray/close-to-tray", "false") === "true"
                onToggled: {
                    settings.set("tray/close-to-tray", checked ? "true" : "false")
                    settings.set("tray/close-prompted", "true")
                }
                Connections {
                    target: appShell
                    function onStateChanged() {
                        closeToTraySwitch.checked = settings.get("tray/close-to-tray", "false") === "true"
                    }
                }
            }
        }

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.startMinimizedTitle"))
            description: (i18n.locale, i18n.tr("settings.startMinimizedDesc"))

            AppSwitch {
                enabled: root.trayUsable
                checked: settings.get("tray/start-minimized", "false") === "true"
                onToggled: settings.set("tray/start-minimized", checked ? "true" : "false")
            }
        }

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.notifyTaskCompleteTitle"))
            description: (i18n.locale, i18n.tr("settings.notifyTaskCompleteDesc"))

            AppSwitch {
                enabled: root.trayUsable
                checked: settings.get("tray/notify-task-complete", "true") === "true"
                onToggled: settings.set("tray/notify-task-complete", checked ? "true" : "false")
            }
        }

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.notifyHideTitle"))
            description: (i18n.locale, i18n.tr("settings.notifyHideDesc"))

            AppSwitch {
                enabled: root.trayUsable
                checked: settings.get("tray/notify-hide", "true") === "true"
                onToggled: settings.set("tray/notify-hide", checked ? "true" : "false")
            }
        }

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.autostartTitle"))
            description: root.shell.autostartError.length > 0
                         ? (i18n.locale, i18n.tr("settings.shellFailed")).replace("%1", root.shell.autostartError)
                         : (i18n.locale, i18n.tr("settings.autostartDesc"))

            AppSwitch {
                enabled: root.shell.autostartSupported
                checked: root.shell.autostartEnabled
                // clicked (not toggled): re-bind afterwards so a refused
                // registration snaps the switch back to the real state.
                onClicked: {
                    root.shell.setAutostartEnabled(checked)
                    checked = Qt.binding(function() { return root.shell.autostartEnabled })
                }
            }
        }
    }

    // Always-on floating drop / summon widget.
    SettingsCard {
        Layout.fillWidth: true
        title: (i18n.locale, i18n.tr("settings.widgetTitle"))
        description: (i18n.locale, i18n.tr("settings.widgetDesc"))

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.widgetEnabledTitle"))
            description: (i18n.locale, i18n.tr("settings.widgetEnabledDesc"))

            AppSwitch {
                checked: appShell.widgetEnabled
                onClicked: {
                    appShell.setWidgetEnabled(checked)
                    checked = Qt.binding(function() { return appShell.widgetEnabled })
                }
            }
        }
    }

    // Explorer / desktop file-manager context menu (per-user registration, no
    // admin needed). Windows uses the registry; Linux writes the native menu
    // files of KDE, GNOME, Nemo, Thunar and Caja.
    SettingsCard {
        id: shellCard
        Layout.fillWidth: true
        visible: Qt.platform.os === "windows" || Qt.platform.os === "linux" || Qt.platform.os === "osx"

        readonly property bool windowsHost: Qt.platform.os === "windows"
        readonly property bool linuxHost: Qt.platform.os === "linux"
        readonly property bool macHost: Qt.platform.os === "osx"
        property bool win11Copied: false

        Timer {
            id: win11CopyTimer
            interval: 1500
            repeat: false
            onTriggered: shellCard.win11Copied = false
        }

        title: (i18n.locale, i18n.tr(shellCard.windowsHost ? "settings.shellTitle"
                                     : (shellCard.macHost ? "settings.shellTitleMac" : "settings.shellTitleLinux")))
        description: shellCard.macHost
                     ? (i18n.locale, i18n.tr("settings.shellDescMac"))
                     : (root.shell.contextMenuSupported
                        ? (i18n.locale, i18n.tr(shellCard.windowsHost ? "settings.shellDesc" : "settings.shellDescLinux"))
                        : (i18n.locale, i18n.tr("settings.shellUnsupported")))

        SettingsRow {
            // Windows exposes independent switches for the classic verb and the
            // Win11 sparse package below (StartAllBack merges both into one menu).
            // macOS has no context-menu integration.
            visible: shellCard.linuxHost
            title: (i18n.locale, i18n.tr("settings.shellEnableTitle"))
            description: (i18n.locale, i18n.tr("settings.shellEnableDescLinux"))

            AppSwitch {
                enabled: root.shell.contextMenuSupported && !root.shell.contextMenuBusy
                checked: root.shell.contextMenuRegistered
                onClicked: {
                    root.shell.setContextMenuEnabled(checked)
                    checked = Qt.binding(function() { return root.shell.contextMenuRegistered })
                }
            }
        }

        // Linux: which native menu files were written for which file manager.
        SettingsStack {
            visible: shellCard.linuxHost
            title: (i18n.locale, i18n.tr("settings.shellBackendTitle"))
            description: root.shell.contextMenuError.length > 0
                         ? (i18n.locale, i18n.tr("settings.shellFailed")).replace("%1", root.shell.contextMenuError)
                         : ""

            Flow {
                Layout.fillWidth: true
                Layout.preferredHeight: childrenRect.height
                spacing: 8

                Repeater {
                    model: root.shell.contextMenuBackends

                    delegate: SettingsChip {
                        required property var modelData
                        text: (i18n.locale, i18n.tr("settings.shellBackend." + modelData.key) + " · "
                               + i18n.tr(modelData.installed
                                         ? "settings.shellStatusEnabled"
                                         : (modelData.detected ? "settings.shellStatusReady"
                                                               : "settings.shellStatusAbsent")))
                        tone: modelData.installed ? "ok" : "muted"
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr("settings.shellLinuxHint"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }
        }

        // Windows: independent switches for classic verbs and the Windows 11 sparse package handler.
        SettingsRow {
            visible: shellCard.windowsHost && root.shell.contextMenuSupported
            title: (i18n.locale, i18n.tr("settings.shellClassic"))
            description: root.shell.contextMenuError.length > 0
                         ? (i18n.locale, i18n.tr("settings.shellFailed")).replace("%1", root.shell.contextMenuError)
                         : (i18n.locale, i18n.tr("settings.shellClassicDesc"))

            AppSwitch {
                enabled: root.shell.contextMenuSupported && !root.shell.contextMenuBusy
                checked: root.shell.contextMenuRegistered
                onClicked: {
                    root.shell.setClassicContextMenuEnabled(checked)
                    checked = Qt.binding(function() { return root.shell.contextMenuRegistered })
                }
            }
        }

        SettingsRow {
            visible: shellCard.windowsHost && root.shell.contextMenuSupported && root.shell.contextMenuWin11Supported
            title: (i18n.locale, i18n.tr("settings.shellWin11"))
            description: !root.shell.contextMenuWin11Available
                         ? (i18n.locale, i18n.tr("settings.shellWin11Missing"))
                         : (root.shell.contextMenuWin11Error.length > 0
                            ? (i18n.locale, i18n.tr("settings.shellFailed")).replace("%1", root.shell.contextMenuWin11Error)
                            : (i18n.locale, i18n.tr("settings.shellWin11Desc")))

            SettingsChip {
                visible: !root.shell.contextMenuWin11Available
                text: (i18n.locale, i18n.tr("settings.shellWin11Unavailable"))
                tone: "muted"
            }

            AppSwitch {
                visible: root.shell.contextMenuWin11Available
                enabled: root.shell.contextMenuWin11Available && !root.shell.contextMenuBusy
                checked: root.shell.contextMenuWin11Registered
                onClicked: {
                    root.shell.setWin11ContextMenuEnabled(checked)
                    checked = Qt.binding(function() { return root.shell.contextMenuWin11Registered })
                }
            }
        }

        // Windows 11 sparse-package PowerShell command & execution log (same
        // terminal styling as the FFmpeg / document setup wizards).
        SettingsStack {
            visible: shellCard.windowsHost && root.shell.contextMenuSupported
                     && root.shell.contextMenuWin11Supported
                     && (root.shell.win11Command.length > 0 || root.shell.win11Log.length > 0)
            title: (i18n.locale, i18n.tr("settings.shellWin11CliTitle"))

            Rectangle {
                visible: root.shell.win11Command.length > 0
                Layout.fillWidth: true
                implicitHeight: win11CmdLabel.implicitHeight + 14
                radius: 8
                color: theme.canvasColor
                border.width: 1
                border.color: theme.borderColor

                Label {
                    id: win11CmdLabel
                    anchors.fill: parent
                    anchors.margins: 7
                    text: root.shell.win11Command
                    color: theme.textColor
                    font.family: "monospace"
                    font.pixelSize: 11
                    wrapMode: Text.WrapAnywhere
                }
            }

            RowLayout {
                visible: root.shell.win11Command.length > 0
                Layout.fillWidth: true
                spacing: 8

                PillButton {
                    iconName: shellCard.win11Copied ? "check" : "copy"
                    text: shellCard.win11Copied
                          ? (i18n.locale, i18n.tr("common.copied"))
                          : (i18n.locale, i18n.tr("common.copyCommand"))
                    verticalPadding: 4
                    horizontalPadding: 10
                    onClicked: {
                        sysfetch.copyToClipboard(root.shell.win11Command)
                        shellCard.win11Copied = true
                        win11CopyTimer.restart()
                    }
                }
                Item { Layout.fillWidth: true }
            }

            Rectangle {
                visible: root.shell.win11Log.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 96
                radius: 8
                color: theme.canvasColor
                border.width: 1
                border.color: theme.borderColor

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true

                    TextArea {
                        id: win11LogArea
                        readOnly: true
                        text: root.shell.win11Log
                        color: theme.mutedTextColor
                        font.family: "monospace"
                        font.pixelSize: 11
                        wrapMode: TextEdit.WrapAnywhere
                        background: null
                        padding: 2

                        TextContextMenuArea {
                            editor: win11LogArea
                            contextMenu: win11LogMenu
                        }
                        AppContextMenu {
                            id: win11LogMenu
                            editor: win11LogArea
                        }
                    }
                }
            }
        }

        SettingsStack {
            visible: root.shell.contextMenuRegistered || root.shell.contextMenuWin11Registered
            title: (i18n.locale, i18n.tr("settings.shellMenuState"))

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr(shellCard.windowsHost ? "settings.shellRestartHint"
                                                                  : "settings.shellRestartHintLinux"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WrapAnywhere
                text: (i18n.locale, i18n.tr(shellCard.windowsHost ? "settings.shellRegistered"
                                                                  : "settings.shellWritten"))
                      .replace("%1", root.shell.executablePath)
                color: theme.mutedTextColor
                font.pixelSize: 11
            }
        }

        SettingsRow {
            visible: root.shell.openWithSupported
            // macOS-only question mark: the system re-registers a launched
            // bundle, so "off" can only clean up after the fact.
            helpText: shellCard.macHost ? (i18n.locale, i18n.tr("settings.help.openWithMac")) : ""
            title: (i18n.locale, i18n.tr("settings.openWithTitle"))
            description: root.shell.openWithError.length > 0
                         ? (i18n.locale, i18n.tr("settings.shellFailed")).replace("%1", root.shell.openWithError)
                         : (root.shell.openWithSystemProvided
                            ? (i18n.locale, i18n.tr("settings.openWithSystemDesc"))
                            : (i18n.locale, i18n.tr("settings.openWithDesc")))

            AppSwitch {
                enabled: root.shell.openWithSupported && !root.shell.openWithLocked
                checked: root.shell.openWithRegistered
                onClicked: {
                    root.shell.setOpenWithEnabled(checked)
                    checked = Qt.binding(function() { return root.shell.openWithRegistered })
                }
            }
        }

        SettingsRow {
            visible: root.shell.desktopShortcutSupported
            title: (i18n.locale, i18n.tr("settings.desktopShortcutTitle"))
            description: root.shell.desktopShortcutError.length > 0
                         ? (i18n.locale, i18n.tr("settings.shellFailed")).replace("%1", root.shell.desktopShortcutError)
                         : (i18n.locale, i18n.tr("settings.desktopShortcutDesc"))

            AppSwitch {
                enabled: root.shell.desktopShortcutSupported
                checked: root.shell.desktopShortcutExists
                onClicked: {
                    root.shell.setDesktopShortcutEnabled(checked)
                    checked = Qt.binding(function() { return root.shell.desktopShortcutExists })
                }
            }
        }
    }
}
