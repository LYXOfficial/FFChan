import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Left pane of the compose tabs: drop area + ordered input list (per-item
// rotation, reorder, remove).
Rectangle {
    id: root
    property var panel: null

    radius: 16
    color: dropArea.containsDrag ? theme.accentSoftColor : theme.subtleColor
    border.width: dropArea.containsDrag ? 2 : 1
    border.color: dropArea.containsDrag ? theme.color : theme.borderColor
    clip: true

    Behavior on color { ColorAnimation { duration: 140 } }

    DropArea {
        id: dropArea
        anchors.fill: parent
        onDropped: (drop) => {
            if (!drop.hasUrls) return
            const paths = sysfetch.localPathsFromUrls(drop.urls)
            if (paths.length > 0) {
                appShell.recordRecentFiles(paths)
                root.panel.addFiles(paths, true)
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                radius: 7
                color: theme.accentSoftColor
                implicitWidth: badgeRow.implicitWidth + 12
                implicitHeight: 22
                Row {
                    id: badgeRow
                    anchors.centerIn: parent
                    spacing: 5
                    FaIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: root.panel.isMatrix ? "th" : "image"
                        size: 11
                        color: theme.accentTextColor
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (i18n.locale, root.panel.isMatrix
                               ? i18n.tr("docs.compose.matrixBadge")
                               : i18n.tr("docs.compose.imageBadge")) + " · " + root.panel.files.length
                        color: theme.accentTextColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                }
            }

            Item { Layout.fillWidth: true }

            PillButton {
                iconName: "plus"
                text: (i18n.locale, i18n.tr("docs.compose.addFiles"))
                horizontalPadding: 10
                verticalPadding: 5
                onClicked: root.panel.browseFiles()
            }
            PillButton {
                iconName: "trash-alt"
                text: (i18n.locale, i18n.tr("docs.compose.clearAll"))
                horizontalPadding: 10
                verticalPadding: 5
                enabled: root.panel.files.length > 0
                onClicked: root.panel.clearFiles()
            }
        }

        Label {
            Layout.fillWidth: true
            visible: root.panel.files.length > 0
            text: (i18n.locale, i18n.tr("docs.compose.orderHint"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }

        // "Images to PDF" skipped non-image drops (documents belong to the
        // matrix handout tab); say so instead of silently dropping them.
        Label {
            Layout.fillWidth: true
            visible: root.panel.noticeCount > 0
            text: (i18n.locale, i18n.tr("docs.compose.imagesOnlyNotice")).arg(root.panel.noticeCount)
            color: "#E0862A"
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }

        ListView {
            id: fileList
            Layout.fillWidth: true
            // Keep the list compact when only a few inputs are queued so the
            // live sheet preview below gets most of the viewport, while still
            // letting longer batches expand up to ~34% of the height.
            Layout.preferredHeight: Math.min(
                Math.max(108, root.height * 0.34),
                Math.max(54, root.panel.files.length * 56)
            )
            visible: root.panel.files.length > 0
            clip: true
            spacing: 6
            model: root.panel.files
            boundsBehavior: Flickable.StopAtBounds

            function runPreservingScroll(actionFn, followIdx) {
                const savedY = contentY
                actionFn()
                const applyRestore = function() {
                    const maxY = Math.max(0, fileList.contentHeight - fileList.height)
                    fileList.contentY = Math.max(0, Math.min(maxY, savedY))
                    if (followIdx >= 0 && followIdx < fileList.count)
                        fileList.positionViewAtIndex(followIdx, ListView.Contain)
                }
                applyRestore()
                Qt.callLater(applyRestore)
            }

            ScrollBar.vertical: ScrollBar {
                id: fileListScrollBar
                policy: fileList.contentHeight > fileList.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                interactive: true
                width: 6
            }

            delegate: Rectangle {
                width: fileList.width - (fileListScrollBar.visible ? 10 : 0)
                height: 52
                radius: 10
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.borderColor

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 8
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        radius: 6
                        color: theme.subtleColor
                        Image {
                            id: thumb
                            anchors.fill: parent
                            anchors.margins: 3
                            visible: root.panel.isImagePath(modelData.path)
                            source: visible ? sysfetch.localPathToUrl(modelData.path) : ""
                            sourceSize: Qt.size(72, 72)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                        FaIcon {
                            anchors.centerIn: parent
                            // Documents, plus images this build cannot decode
                            // as a thumbnail (HEIC / AVIF without a plugin).
                            visible: !root.panel.isImagePath(modelData.path)
                                     || thumb.status === Image.Error
                                     || thumb.status === Image.Null
                            name: root.panel.isImagePath(modelData.path) ? "image" : "file-alt"
                            size: 16
                            color: theme.mutedTextColor
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Label {
                            Layout.fillWidth: true
                            text: (index + 1) + ". " + modelData.name
                            color: theme.textColor
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                        }
                        Label {
                            Layout.fillWidth: true
                            text: (modelData.rotation > 0
                                   ? (i18n.locale, i18n.tr("docs.compose.rotated")) + " " + modelData.rotation + "°  ·  "
                                   : "")
                                  + modelData.path
                            color: theme.mutedTextColor
                            font.pixelSize: 10
                            elide: Text.ElideMiddle
                        }
                    }

                    PillButton {
                        iconName: "redo-alt"
                        text: ""
                        horizontalPadding: 8
                        verticalPadding: 5
                        onClicked: {
                            const idx = index
                            fileList.runPreservingScroll(function() { root.panel.rotateAt(idx) }, idx)
                        }
                    }
                    PillButton {
                        iconName: "arrow-up"
                        text: ""
                        horizontalPadding: 8
                        verticalPadding: 5
                        enabled: index > 0
                        onClicked: {
                            const idx = index
                            fileList.runPreservingScroll(function() { root.panel.moveItem(idx, -1) }, idx - 1)
                        }
                    }
                    PillButton {
                        iconName: "arrow-down"
                        text: ""
                        horizontalPadding: 8
                        verticalPadding: 5
                        enabled: index < root.panel.files.length - 1
                        onClicked: {
                            const idx = index
                            fileList.runPreservingScroll(function() { root.panel.moveItem(idx, 1) }, idx + 1)
                        }
                    }
                    PillButton {
                        iconName: "times"
                        text: ""
                        horizontalPadding: 8
                        verticalPadding: 5
                        onClicked: {
                            const idx = index
                            fileList.runPreservingScroll(function() { root.panel.removeAt(idx) }, -1)
                        }
                    }
                }
            }
        }

        Rectangle {
            visible: root.panel.files.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: theme.borderColor
        }

        DocComposePreview {
            visible: root.panel.files.length > 0
            panel: root.panel
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        // Empty state: centred in the whole drop area, with the subtitle wrapped
        // inside a bounded column (a plain Label would keep its unwrapped
        // implicit width and slide the block to the left).
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.panel.files.length === 0

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.max(200, Math.min(parent.width - 48, 420))
                spacing: 12

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 56
                    Layout.preferredHeight: 56
                    radius: 28
                    color: theme.accentSoftColor
                    FaIcon {
                        anchors.centerIn: parent
                        name: root.panel.isMatrix ? "th" : "image"
                        size: 22
                        color: theme.accentTextColor
                    }
                }

                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: (i18n.locale, root.panel.isMatrix
                           ? i18n.tr("docs.compose.matrixDropTitle")
                           : i18n.tr("docs.compose.imageDropTitle"))
                    color: theme.textColor
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: (i18n.locale, root.panel.isMatrix
                           ? i18n.tr("docs.compose.matrixDropSubtitle")
                           : i18n.tr("docs.compose.imageDropSubtitle"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }

                PillButton {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4
                    iconName: "folder-open"
                    text: (i18n.locale, i18n.tr("common.browse"))
                    onClicked: root.panel.browseFiles()
                }
            }
        }
    }
}
