import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

// lint:allow-long-file: single scrollable download dialog body with header, tracks, progress, result, and log
ColumnLayout {
    id: contentCol
    required property var page

    spacing: 14

    // Header
    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        Rectangle {
            implicitWidth: 34
            implicitHeight: 34
            radius: 10
            color: theme.accentSoftColor
            border.width: 1
            border.color: theme.accentBorderColor
            FaIcon { anchors.centerIn: parent; name: "download"; size: 15; color: theme.accentTextColor }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("ffmpegDownload.title"))
                color: theme.textColor
                font.pixelSize: 16
                font.weight: Font.Bold
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                text: Qt.platform.os === "windows"
                      ? (page.wingetReady ? "Windows · winget" : "Windows")
                      : ((page.envInfo.distroName || "Linux")
                         + (page.envInfo.packageManager ? (" · " + page.envInfo.packageManager) : ""))
                color: theme.mutedTextColor
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        Label {
            visible: page.busy || page.resultState.length > 0
            text: (i18n.locale, i18n.tr("status." + (page.resultState.length > 0
                                                      ? (page.resultState === "success" ? "completed"
                                                         : page.resultState === "cancelled" ? "cancelled"
                                                         : "failed")
                                                      : "running")))
            color: page.resultState === "success" ? "#2EB872"
                   : page.resultState === "failed" ? "#E54D42"
                   : page.resultState === "cancelled" ? "#E59400"
                   : theme.accentTextColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
    }

    // Scrollable middle section
    ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            spacing: 12

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr("ffmpegDownload.description"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            // macOS: Homebrew + static bundles replace both tracks below.
            MacInstallCard {
                Layout.fillWidth: true
                visible: Qt.platform.os === "osx"
            }

            // Card 1: Package manager (default)
            Card {
                Layout.fillWidth: true
                visible: Qt.platform.os !== "osx"
                subtle: true
                contentPadding: 14
                contentSpacing: 10

                Label {
                    Layout.fillWidth: true
                    text: Qt.platform.os === "windows"
                          ? (i18n.locale, i18n.tr("ffmpegSource.trackPackageWin"))
                          : (i18n.locale, i18n.tr("ffmpegSource.trackPackage"))
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }

                Repeater {
                    model: page.packageSources
                    delegate: FFmpegSourceRow {
                        required property var modelData
                        entry: modelData
                        selected: page.sourceId === modelData.id
                        rowEnabled: modelData.selectable === true
                        busy: page.busy
                        onTriggered: {
                            page.userPickedSource = true
                            page.sourceId = modelData.id
                        }
                    }
                }

                // Linux package manager command preview & terminal shortcut
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: Qt.platform.os !== "windows" && page.packageTrack
                             && (page.envInfo.installCommand || "").length > 0

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: cmdLabel.implicitHeight + 14
                        radius: 8
                        color: theme.canvasColor
                        border.width: 1
                        border.color: theme.borderColor

                        Label {
                            id: cmdLabel
                            anchors.fill: parent
                            anchors.margins: 7
                            text: page.envInfo.installCommand || ""
                            color: theme.textColor
                            font.family: "monospace"
                            font.pixelSize: 11
                            wrapMode: Text.WrapAnywhere
                        }
                    }

                    Label {
                        visible: (page.envInfo.extraNote || "") === "rpmfusion"
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: (i18n.locale, i18n.tr("linuxWizard.rpmfusionHint"))
                        color: "#E59400"
                        font.pixelSize: 11
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8

                        PillButton {
                            visible: (page.envInfo.terminalName || "").length > 0
                            enabled: !page.busy
                            iconName: "terminal"
                            text: (i18n.locale, i18n.tr("linuxWizard.runInTerminal"))
                            verticalPadding: 4
                            horizontalPadding: 10
                            onClicked: linuxFFmpegSetup.openInstallInTerminal()
                        }

                        PillButton {
                            iconName: page.copiedTag === "install" ? "check" : "copy"
                            text: page.copiedTag === "install"
                                  ? (i18n.locale, i18n.tr("linuxWizard.copied"))
                                  : (i18n.locale, i18n.tr("linuxWizard.copyCmd"))
                            verticalPadding: 4
                            horizontalPadding: 10
                            onClicked: page.copyCommand("install", page.envInfo.installCommand)
                        }
                    }
                }
            }

            // Card 2: Portable binary downloads
            Card {
                Layout.fillWidth: true
                visible: Qt.platform.os !== "osx"
                subtle: true
                contentPadding: 14
                contentSpacing: 8

                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("ffmpegSource.trackBinary"))
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: (i18n.locale, i18n.tr("ffmpegSource.buildsHint"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    visible: !page.packageTrack
                    text: (i18n.locale, i18n.tr("ffmpegDownload.targetHint"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }

                Repeater {
                    model: page.binarySources
                    delegate: FFmpegSourceRow {
                        required property var modelData
                        entry: modelData
                        selected: page.sourceId === modelData.id
                        rowEnabled: true
                        busy: page.busy
                        onTriggered: {
                            page.userPickedSource = true
                            page.sourceId = modelData.id
                        }
                    }
                }
            }

            // Progress bar (uses AppProgressBar, never raw Basic ProgressBar)
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                visible: page.busy

                AppProgressBar {
                    Layout.fillWidth: true
                    indeterminate: page.busy && page.statusPercent < 0
                    value: page.statusPercent >= 0 ? page.statusPercent / 100.0 : 0.0
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: page.statusPercent >= 0
                          ? ((i18n.locale, i18n.tr("ffmpegDownload.downloading")) + " " + page.statusPercent + "%")
                          : (i18n.locale, i18n.tr("ffmpegDownload.downloading"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
            }

            // Result banner
            Rectangle {
                Layout.fillWidth: true
                visible: page.resultState.length > 0
                implicitHeight: resultCol.implicitHeight + 16
                radius: 10
                color: page.resultState === "success" ? Qt.rgba(0.18, 0.72, 0.45, 0.14)
                       : page.resultState === "cancelled" ? Qt.rgba(0.95, 0.65, 0.15, 0.14)
                       : Qt.rgba(0.90, 0.30, 0.25, 0.14)
                border.width: 1
                border.color: page.resultState === "success" ? Qt.rgba(0.18, 0.72, 0.45, 0.45)
                              : page.resultState === "cancelled" ? Qt.rgba(0.95, 0.65, 0.15, 0.45)
                              : Qt.rgba(0.90, 0.30, 0.25, 0.45)

                ColumnLayout {
                    id: resultCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 3

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: page.resultMessage
                        color: page.resultState === "success" ? "#2EB872"
                               : page.resultState === "cancelled" ? "#E59400" : "#E54D42"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        visible: page.installedPath.length > 0
                        text: (i18n.locale, i18n.tr("ffmpegDownload.installedPath"))
                              + ": " + page.installedPath
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                    }
                }
            }

            // Live log
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                visible: page.displayLog.length > 0 || page.busy

                Label {
                    text: (i18n.locale, i18n.tr("ffmpegDownload.log"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 110
                    radius: 8
                    color: theme.canvasColor
                    border.width: 1
                    border.color: theme.borderColor

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 6
                        clip: true

                        TextArea {
                            id: logArea
                            readOnly: true
                            text: page.displayLog
                            color: theme.mutedTextColor
                            font.family: "monospace"
                            font.pixelSize: 11
                            wrapMode: TextEdit.WrapAnywhere
                            background: null
                            padding: 2

                            TextContextMenuArea {
                                editor: logArea
                                contextMenu: logMenu
                            }
                            AppContextMenu {
                                id: logMenu
                                editor: logArea
                            }
                        }
                    }
                }
            }
        }
    }

    // Footer buttons
    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Item { Layout.fillWidth: true }

        PillButton {
            visible: page.busy
            iconName: "times"
            text: (i18n.locale, i18n.tr("ffmpegDownload.cancel"))
            verticalPadding: 5
            horizontalPadding: 11
            onClicked: linuxFFmpegSetup.cancelInstall()
        }

        PillButton {
            visible: !page.busy && (page.resultState === "failed" || page.resultState === "cancelled")
            primary: true
            iconName: "redo"
            text: (i18n.locale, i18n.tr("ffmpegDownload.retry"))
            verticalPadding: 5
            horizontalPadding: 13
            onClicked: page.startInstall()
        }

        PillButton {
            visible: !page.busy && page.resultState.length === 0
            primary: true
            iconName: page.packageTrack ? "magic" : "download"
            text: page.packageTrack
                  ? (i18n.locale, i18n.tr("ffmpegDownload.install"))
                  : (i18n.locale, i18n.tr("ffmpegDownload.start"))
            verticalPadding: 5
            horizontalPadding: 13
            enabled: page.isSourceSelectable(page.sourceId)
            onClicked: page.startInstall()
        }

        PillButton {
            visible: !page.busy
            iconName: "times"
            text: (i18n.locale, i18n.tr("ffmpegDownload.close"))
            verticalPadding: 5
            horizontalPadding: 11
            onClicked: page.close()
        }
    }
}
