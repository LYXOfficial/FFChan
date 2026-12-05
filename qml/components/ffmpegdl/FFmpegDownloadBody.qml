import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import ".."

ColumnLayout {
    property var page: null
    id: contentCol
    width: page.availableWidth
    spacing: 9

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        FaIcon { name: "download"; size: 15; color: theme.accentTextColor }
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("ffmpegDownload.title"))
            color: theme.textColor
            font.pixelSize: 15
            font.weight: Font.Bold
            elide: Text.ElideRight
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
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("ffmpegDownload.description"))
        color: theme.mutedTextColor
        font.pixelSize: 11
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        visible: !page.busy
        text: (i18n.locale, i18n.tr("ffmpegSource.buildsHint"))
        color: theme.mutedTextColor
        font.pixelSize: 10
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        visible: !page.busy && !page.packageTrack
        text: (i18n.locale, i18n.tr("ffmpegDownload.targetHint"))
        color: theme.mutedTextColor
        font.pixelSize: 10
        elide: Text.ElideMiddle
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: theme.borderColor
    }

    // Package-manager track (winget on Windows, apt/pacman/dnf on Linux)
    Label {
        Layout.fillWidth: true
        text: Qt.platform.os === "windows"
              ? (i18n.locale, i18n.tr("ffmpegSource.trackPackageWin"))
              : (i18n.locale, i18n.tr("ffmpegSource.trackPackage"))
        color: theme.mutedTextColor
        font.pixelSize: 11
        font.weight: Font.DemiBold
    }

    Repeater {
        model: page.packageSources
        delegate: Rectangle {
            id: packageRow
            required property var modelData
            readonly property bool selected: page.sourceId === modelData.id
            readonly property bool rowEnabled: modelData.selectable === true
            Layout.fillWidth: true
            implicitHeight: packageRowText.implicitHeight + 16
            radius: 8
            opacity: rowEnabled ? 1.0 : 0.6
            color: selected ? theme.accentSoftColor
                            : (packageHover.hovered && rowEnabled ? theme.surfaceHoverColor : theme.subtleColor)
            border.width: 1
            border.color: selected ? theme.accentTextColor : theme.borderColor

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 9
                anchors.rightMargin: 9
                spacing: 8

                Rectangle {
                    implicitWidth: 14
                    implicitHeight: 14
                    radius: 7
                    color: "transparent"
                    border.width: 1.5
                    border.color: packageRow.selected ? theme.accentTextColor : theme.borderColor
                    Rectangle {
                        anchors.centerIn: parent
                        width: 6
                        height: 6
                        radius: 3
                        visible: packageRow.selected
                        color: theme.accentTextColor
                    }
                }

                ColumnLayout {
                    id: packageRowText
                    Layout.fillWidth: true
                    spacing: 1
                    Label {
                        Layout.fillWidth: true
                        text: packageRow.modelData.label
                        color: packageRow.selected ? theme.accentTextColor : theme.textColor
                        font.pixelSize: 12
                        font.weight: packageRow.selected ? Font.DemiBold : Font.Medium
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: packageRow.modelData.hint.length > 0
                        text: packageRow.modelData.hint
                        color: packageRow.rowEnabled ? theme.mutedTextColor : "#E59400"
                        font.pixelSize: 10
                        elide: Text.ElideRight
                    }
                }
            }

            HoverHandler { id: packageHover; enabled: packageRow.rowEnabled }
            TapHandler {
                enabled: packageRow.rowEnabled && !page.busy
                onTapped: page.sourceId = packageRow.modelData.id
            }
        }
    }

    // Binary-download track (third-party builds + GitHub proxies)
    Label {
        Layout.fillWidth: true
        Layout.topMargin: 2
        text: (i18n.locale, i18n.tr("ffmpegSource.trackBinary"))
        color: theme.mutedTextColor
        font.pixelSize: 11
        font.weight: Font.DemiBold
    }

    Repeater {
        model: page.binarySources
        delegate: Rectangle {
            id: binaryRow
            required property var modelData
            readonly property bool selected: page.sourceId === modelData.id
            Layout.fillWidth: true
            implicitHeight: binaryRowText.implicitHeight + 14
            radius: 8
            color: selected ? theme.accentSoftColor
                            : (binaryHover.hovered ? theme.surfaceHoverColor : theme.subtleColor)
            border.width: 1
            border.color: selected ? theme.accentTextColor : theme.borderColor

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 9
                anchors.rightMargin: 9
                spacing: 8

                Rectangle {
                    implicitWidth: 14
                    implicitHeight: 14
                    radius: 7
                    color: "transparent"
                    border.width: 1.5
                    border.color: binaryRow.selected ? theme.accentTextColor : theme.borderColor
                    Rectangle {
                        anchors.centerIn: parent
                        width: 6
                        height: 6
                        radius: 3
                        visible: binaryRow.selected
                        color: theme.accentTextColor
                    }
                }

                ColumnLayout {
                    id: binaryRowText
                    Layout.fillWidth: true
                    spacing: 1
                    Label {
                        Layout.fillWidth: true
                        text: binaryRow.modelData.label
                        color: binaryRow.selected ? theme.accentTextColor : theme.textColor
                        font.pixelSize: 12
                        font.weight: binaryRow.selected ? Font.DemiBold : Font.Medium
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: binaryRow.modelData.hint.length > 0
                        text: binaryRow.modelData.hint
                        color: theme.mutedTextColor
                        font.pixelSize: 10
                        elide: Text.ElideRight
                    }
                }
            }

            HoverHandler { id: binaryHover }
            TapHandler {
                enabled: !page.busy
                onTapped: page.sourceId = binaryRow.modelData.id
            }
        }
    }

    // Progress: determinate when the backend reports a percentage in installStatus.
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        visible: page.busy || page.resultState.length > 0

        ProgressBar {
            Layout.fillWidth: true
            indeterminate: page.busy && page.statusPercent < 0
            from: 0
            to: 100
            value: page.statusPercent >= 0 ? page.statusPercent : 0
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            visible: page.busy
            text: page.statusPercent >= 0
                  ? ((i18n.locale, i18n.tr("ffmpegDownload.downloading")) + " " + page.statusPercent + "%")
                  : (i18n.locale, i18n.tr("ffmpegDownload.downloading"))
            color: theme.mutedTextColor
            font.pixelSize: 10
        }
    }

    // Result banner
    Rectangle {
        Layout.fillWidth: true
        visible: page.resultState.length > 0
        implicitHeight: resultCol.implicitHeight + 14
        radius: 9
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
                font.weight: Font.Medium
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                visible: page.installedPath.length > 0
                text: (i18n.locale, i18n.tr("ffmpegDownload.installedPath"))
                      + ": " + page.installedPath
                color: theme.mutedTextColor
                font.pixelSize: 10
                elide: Text.ElideMiddle
            }
        }
    }

    // Live log
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        visible: page.displayLog.length > 0 || page.busy

        Label {
            text: (i18n.locale, i18n.tr("ffmpegDownload.log"))
            color: theme.mutedTextColor
            font.pixelSize: 10
            font.weight: Font.DemiBold
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 100
            clip: true

            TextArea {
                id: logArea
                readOnly: true
                text: page.displayLog
                color: theme.textColor
                font.family: "monospace"
                font.pixelSize: 10
                wrapMode: TextEdit.Wrap
                background: Rectangle {
                    radius: 7
                    color: theme.inputColor
                    border.width: 1
                    border.color: theme.borderColor
                }
            }
        }
    }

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
