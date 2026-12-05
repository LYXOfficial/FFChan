import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Left workspace: transient banners, media info, preview viewport, transport,
// technical probe strip and the batch file strip.
Item {
    id: workspaceRoot
    required property var page

    readonly property alias viewport: viewportComp
    readonly property var surface: viewportComp.surface
    readonly property alias transport: transportComp

    Layout.fillWidth: true
    Layout.fillHeight: true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 12

        Rectangle {
            visible: page.validationError.length > 0
            Layout.fillWidth: true
            implicitHeight: Math.max(36, errRow.implicitHeight + 14)
            radius: 10
            clip: true
            color: Qt.rgba(0.90, 0.30, 0.25, 0.14)
            border.width: 1; border.color: Qt.rgba(0.90, 0.30, 0.25, 0.45)
            RowLayout {
                id: errRow
                anchors.left: parent.left; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12; anchors.rightMargin: 12
                spacing: 8
                FaIcon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "exclamation-circle"; size: 13; color: "#E54D42" }
                Label {
                    Layout.fillWidth: true
                    text: page.validationError
                    color: "#E54D42"
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    elide: Text.ElideRight
                }
            }
        }

        Rectangle {
            visible: page.liveMixError.length > 0
            Layout.fillWidth: true
            implicitHeight: Math.max(34, liveMixRow.implicitHeight + 12)
            radius: 10
            clip: true
            color: Qt.rgba(0.95, 0.65, 0.15, 0.14)
            border.width: 1; border.color: Qt.rgba(0.95, 0.65, 0.15, 0.45)
            RowLayout {
                id: liveMixRow
                anchors.left: parent.left; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12; anchors.rightMargin: 12
                spacing: 8
                FaIcon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "exclamation-triangle"; size: 13; color: "#E59400" }
                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("convert.liveMixFailed"))
                          + (page.liveMixError.length > 0 ? ": " + page.liveMixError : "")
                    color: theme.textColor
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
                PillButton {
                    iconName: "times"
                    verticalPadding: 3; horizontalPadding: 6
                    onClicked: page.liveMixError = ""
                }
            }
        }

        ConvertInfoStrip {
            page: workspaceRoot.page
        }

        ConvertVideoViewport {
            id: viewportComp
            page: workspaceRoot.page
        }

        ConvertTransportBar {
            id: transportComp
            page: workspaceRoot.page
        }

        RowLayout {
            Layout.fillWidth: true
            visible: page.mediaInfo.valid === true
            spacing: 12
            Label { Layout.fillWidth: true; text: sysfetch.fileName(page.inputPath); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold; elide: Text.ElideMiddle }
            Label { visible: page.mediaInfo.hasVideo; text: (page.mediaInfo.width || 0) + "×" + (page.mediaInfo.height || 0) + (page.mediaInfo.fps ? (" · " + Number(page.mediaInfo.fps).toFixed(2) + "fps") : ""); color: theme.mutedTextColor; font.pixelSize: 11 }
            Label { visible: (page.mediaInfo.videoCodec || "").length > 0; text: "V: " + page.mediaInfo.videoCodec; color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium }
            Label { visible: (page.mediaInfo.audioCodec || "").length > 0; text: "A: " + page.mediaInfo.audioCodec; color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium }
        }

        BatchFileStrip {
            visible: page.batchMode
            Layout.fillWidth: true
            items: page.batchMeta.items
            activeIndex: page.batchActiveIndex
            outputDir: page.batchMediaOutputDir
            skippedCount: page.batchMeta.skipped
            onSelectItem: (idx) => page.previewBatchItem(idx)
            onRemoveItem: (idx) => page.removeBatchItem(idx)
            onAddFilesRequested: page.browseInput(true)
            onClearAllRequested: page.clearLoadedFile()
            onBrowseOutputDirRequested: {
                const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr("batch.selectOutputDir")))
                if (folder && folder.length > 0) page.batchMediaOutputDir = folder
            }
            onResetOutputDirRequested: page.batchMediaOutputDir = ""
        }
    }
}
