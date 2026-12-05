import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// ================= LEFT: INTERACTIVE ZOOM/PAN CANVAS =================
// Preview frame shell: empty drop prompt, 1:1 viewport, side-by-side compare,
// floating canvas/zoom bars, metadata bar, load warning and the batch strip.
Item {
    id: canvasPane
    required property var page

    // Used by the page's fit/zoom math (`singleViewport.width/height` and the
    // `previewFrame.width/height` fallback in resetViewToFit()).
    readonly property alias viewport: singleViewport
    readonly property alias frame: previewFrame

    // Batch strip labels (was `batchDisplayItems` on the page root).
    readonly property var batchDisplayItems: {
        let items = []
        for (let i = 0; i < page.batchFiles.length; i++) {
            const p = page.batchFiles[i]
            const ext = sysfetch.fileExtension(p)
            items.push({
                path: p,
                name: sysfetch.fileName(p),
                tag: (ext === "gif") ? (i18n.locale, i18n.tr("batch.tagAnim")) : "",
                skipped: false,
                skipReason: ""
            })
        }
        return items
    }

    Rectangle {
        id: previewFrame
        anchors.fill: parent
        anchors.margins: 18
        radius: 16
        color: theme.subtleColor
        border.width: 1
        border.color: theme.borderColor
        clip: true

        // Empty drop prompt
        ColumnLayout {
            visible: canvasPane.page.inputPath.length === 0
            anchors.centerIn: parent
            spacing: 12

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 56; Layout.preferredHeight: 56; radius: 28
                color: theme.accentSoftColor
                FaIcon { anchors.centerIn: parent; name: "image"; size: 22; color: theme.accentTextColor }
            }
            Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("pictures.dropTitle")); color: theme.textColor; font.pixelSize: 15; font.weight: Font.DemiBold }
            Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("pictures.dropSubtitle")); color: theme.mutedTextColor; font.pixelSize: 12 }
            PillButton { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 4; iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.browse")); onClicked: canvasPane.page.browseInput() }
            Label {
                visible: !imageService.lastSuccess && imageService.lastMessage.length > 0
                Layout.alignment: Qt.AlignHCenter
                text: imageService.lastMessage
                color: "#E54D42"
                font.pixelSize: 12
            }
        }

        PicturesViewport {
            id: singleViewport
            page: canvasPane.page
            anchors.fill: parent
            anchors.topMargin: 52
            anchors.bottomMargin: canvasPane.page.batchMode ? (picturesBatchStrip.height + 20) : 56
        }

        PicturesCompareSplit {
            page: canvasPane.page
            batchStripHeight: picturesBatchStrip.height
        }

        PicturesCanvasBar {
            page: canvasPane.page
        }

        PicturesZoomToolbar {
            page: canvasPane.page
            batchStripHeight: picturesBatchStrip.height
        }

        PicturesMetadataBar {
            page: canvasPane.page
        }

        // Source load warning (truncated animation, fallback decode). Large
        // images use the localized inspector notice instead of a second banner.
        Rectangle {
            visible: canvasPane.page.inputPath.length > 0 && imageService.loadWarning.length > 0
                     && !canvasPane.page.largeImageMode
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 18
            anchors.rightMargin: 18
            anchors.bottom: parent.bottom
            // Sit above the floating zoom pill (bottomMargin 60 + height 36)
            // so the two never overlap and the warning tail stays readable.
            anchors.bottomMargin: canvasPane.page.batchMode
                                  ? (parent.height - picturesBatchStrip.top + 44)
                                  : 104
            height: picturesLoadWarning.implicitHeight + 14
            radius: 10
            z: 6
            color: Qt.rgba(0.95, 0.65, 0.15, 0.16)
            border.width: 1
            border.color: Qt.rgba(0.95, 0.65, 0.15, 0.45)

            Label {
                id: picturesLoadWarning
                anchors.fill: parent
                anchors.margins: 7
                wrapMode: Text.WordWrap
                text: {
                    const key = imageService.loadWarningKey
                    if (key.length === 0)
                        return imageService.loadWarning
                    i18n.locale // re-evaluate when the interface language changes
                    let out = (i18n.locale, i18n.tr(key))
                    const args = imageService.loadWarningArgs
                    for (let i = 0; i < args.length; ++i)
                        out = out.replace("%" + String(i + 1), String(args[i]))
                    return out
                }
                color: theme.textColor
                font.pixelSize: 11
            }
        }

        // Batch File Strip (shown automatically when >= 2 images are loaded)
        BatchFileStrip {
            id: picturesBatchStrip
            visible: canvasPane.page.batchMode
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.margins: 12
            items: canvasPane.batchDisplayItems
            activeIndex: canvasPane.page.batchActiveIndex
            outputDir: canvasPane.page.batchOutputDir
            onSelectItem: (idx) => canvasPane.page.previewBatchItem(idx)
            onRemoveItem: (idx) => canvasPane.page.removeBatchItem(idx)
            onAddFilesRequested: canvasPane.page.browseInput(true)
            onClearAllRequested: canvasPane.page.clearLoadedFile()
            onBrowseOutputDirRequested: {
                const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr("batch.selectOutputDir")))
                if (folder && folder.length > 0) canvasPane.page.batchOutputDir = folder
            }
            onResetOutputDirRequested: canvasPane.page.batchOutputDir = ""
        }
    }
}
