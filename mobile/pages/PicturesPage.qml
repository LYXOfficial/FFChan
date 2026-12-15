import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "../components"

Item {
    id: page

    property bool twoPane: false
    property string sourcePath: ""
    property string outputPath: ""
    property string sourceName: ""
    property string formatId: "jpg"
    property string qualityId: "85"
    property string scalePreset: "original"
    property string cropPreset: "original"
    property int rotateDeg: 0
    property bool busy: false
    property bool exporting: false
    property bool exported: false
    property bool exportOk: false
    property string statusText: ""
    property bool statusError: false

    readonly property real pagePadding: width >= 900 ? 32 : (width >= 600 ? 24 : 16)
    readonly property bool hasImage: sourcePath.length > 0 && imageService.sourceWidth > 0
    readonly property int previewHeight: twoPane ? 320 : Math.min(Math.max(width * 0.58, 220), 330)
    readonly property var formatOptions: [
        { id: "jpg", label: "JPG" },
        { id: "png", label: "PNG" },
        { id: "webp", label: "WebP" }
    ]
    readonly property var qualityOptions: {
        i18n.locale
        return [
            { id: "70", label: i18n.tr("mobile.pictures.qualityLow") },
            { id: "85", label: i18n.tr("mobile.pictures.qualityBalanced") },
            { id: "95", label: i18n.tr("mobile.pictures.qualityHigh") }
        ]
    }
    readonly property var scaleOptions: {
        i18n.locale
        return [
            { id: "original", label: i18n.tr("mobile.pictures.original") },
            { id: "2048", label: "2048" },
            { id: "1280", label: "1280" },
            { id: "800", label: "800" }
        ]
    }
    readonly property var cropOptions: {
        i18n.locale
        return [
            { id: "original", label: i18n.tr("mobile.pictures.original") },
            { id: "1:1", label: "1:1" },
            { id: "4:3", label: "4:3" },
            { id: "16:9", label: "16:9" }
        ]
    }
    readonly property var rotateOptions: [
        { id: "0", label: "0°" },
        { id: "90", label: "90°" },
        { id: "180", label: "180°" },
        { id: "270", label: "270°" }
    ]

    function errorSummary(message) {
        const text = String(message || "")
        const lines = text.split("\n").map(line => line.trim()).filter(line => line.length > 0)
        for (let i = lines.length - 1; i >= 0; --i) {
            if (/error|failed|invalid|unrecognized|no decoder|not found|unable|denied/i.test(lines[i]))
                return lines[i].length > 240 ? lines[i].slice(0, 240) + "…" : lines[i]
        }
        if (lines.length > 0)
            return lines[lines.length - 1].slice(0, 240)
        return text.slice(0, 240)
    }

    function cropRect() {
        const sw = imageService.sourceWidth
        const sh = imageService.sourceHeight
        if (cropPreset === "original" || sw <= 0 || sh <= 0)
            return { enabled: false, x: 0, y: 0, w: 1, h: 1 }
        let aspect = 1.0
        if (cropPreset === "4:3")
            aspect = 4.0 / 3.0
        else if (cropPreset === "16:9")
            aspect = 16.0 / 9.0
        const sourceAspect = sw / sh
        let w = 1.0
        let h = 1.0
        if (sourceAspect > aspect)
            w = aspect / sourceAspect
        else
            h = sourceAspect / aspect
        return { enabled: true, x: (1 - w) / 2, y: (1 - h) / 2, w: w, h: h }
    }

    function previewOptions() {
        const c = cropRect()
        return {
            cropEnabled: c.enabled,
            cropX: c.x,
            cropY: c.y,
            cropW: c.w,
            cropH: c.h,
            cropAngle: 0,
            rotateDeg: rotateDeg,
            flipH: false,
            flipV: false,
            cornerRadius: 0,
            mattingMode: "none",
            editingCropOverlay: false
        }
    }

    function refreshPreview() {
        if (hasImage)
            imageService.updatePreview(previewOptions())
    }

    function openImage(path) {
        statusText = ""
        statusError = false
        if (!imageService.loadImage(path)) {
            statusText = imageService.lastMessage
            statusError = true
            return
        }
        sourcePath = path
        sourceName = fileBridge.fileName(path)
        outputPath = ""
        exported = false
        exportOk = false
        cropPreset = "original"
        rotateDeg = 0
        scalePreset = "original"
        refreshPreview()
    }

    function pickAccepted(url) {
        busy = true
        const path = fileBridge.importFile(url, "image")
        if (path.length === 0) {
            statusText = fileBridge.lastError.length > 0 ? fileBridge.lastError : i18n.tr("mobile.pictures.importFailed")
            statusError = true
        } else {
            openImage(path)
        }
        busy = false
    }

    function exportOptions() {
        const c = cropRect()
        const ext = formatId
        return {
            inputPath: sourcePath,
            outputPath: outputPath,
            format: formatId,
            quality: parseInt(qualityId),
            scaleMode: scalePreset === "original" ? "exact" : "maxLongEdge",
            maxLongEdge: scalePreset === "original" ? 0 : parseInt(scalePreset),
            scaleAlgo: "lanczos",
            cropEnabled: c.enabled,
            cropX: c.x,
            cropY: c.y,
            cropW: c.w,
            cropH: c.h,
            cropAngle: 0,
            rotateDeg: rotateDeg,
            flipH: false,
            flipV: false,
            cornerRadius: 0,
            mattingMode: "none",
            alphaFillMode: "color",
            alphaFillColor: "#ffffff",
            flattenAlpha: ext === "jpg",
            exportAnimated: true,
            stripMetadata: false
        }
    }

    function doExport() {
        if (!hasImage || exporting)
            return
        outputPath = fileBridge.outputPath(sourcePath, formatId)
        if (outputPath.length === 0) {
            statusText = fileBridge.lastError.length > 0 ? fileBridge.lastError : i18n.tr("mobile.pictures.exportFailed")
            statusError = true
            return
        }
        exporting = true
        exported = false
        statusError = false
        statusText = i18n.tr("mobile.pictures.exporting")
        Qt.callLater(page.performExport)
    }

    function performExport() {
        const ok = imageService.exportImage(exportOptions())
        exporting = false
        exported = true
        exportOk = ok
        statusError = !ok
        if (ok)
            statusText = i18n.tr("mobile.pictures.exportDone")
        else
            statusText = imageService.lastMessage.length > 0 ? errorSummary(imageService.lastMessage) : i18n.tr("mobile.pictures.exportFailed")
    }

    function shareOutput() {
        if (!exported || !exportOk || outputPath.length === 0)
            return
        if (!fileBridge.shareFile(outputPath))
            statusText = fileBridge.lastError.length > 0 ? fileBridge.lastError : i18n.tr("mobile.pictures.shareFailed")
    }

    FileDialog {
        id: imageDialog
        title: (i18n.locale, i18n.tr("mobile.pictures.pick"))
        fileMode: FileDialog.OpenFile
        nameFilters: ["Images (*.jpg *.jpeg *.png *.webp *.gif *.bmp *.tif *.tiff)"]
        onAccepted: page.pickAccepted(selectedFile)
    }

    Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: content.implicitHeight + page.pagePadding * 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        ColumnLayout {
            id: content
            x: (scroll.width - width) / 2
            y: page.pagePadding
            width: Math.min(scroll.width - page.pagePadding * 2, 1180)
            spacing: 18

            MobilePageHeader {
                Layout.fillWidth: true
                eyebrow: i18n.tr("app.title")
                title: (i18n.locale, i18n.tr("app.tab.pictures"))
                subtitle: (i18n.locale, i18n.tr("mobile.pictures.subtitle"))
            }

            GridLayout {
                id: workGrid
                Layout.fillWidth: true
                columns: page.twoPane ? 2 : 1
                columnSpacing: 14
                rowSpacing: 14

                MobileCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("mobile.pictures.preview"))
                            color: theme.textColor
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }

                        Text {
                            visible: page.hasImage
                            text: imageService.sourceWidth + " × " + imageService.sourceHeight
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: page.hasImage ? page.previewHeight : 180
                        radius: 16
                        color: theme.subtleColor
                        border.width: 1
                        border.color: theme.borderColor
                        clip: true

                        Image {
                            anchors.fill: parent
                            anchors.margins: 10
                            visible: page.hasImage
                            source: page.hasImage ? ("image://imgpreview/processed?rev=" + imageService.previewRevision) : ""
                            fillMode: Image.PreserveAspectFit
                            asynchronous: false
                            cache: false
                            smooth: true
                        }

                        Column {
                            anchors.centerIn: parent
                            visible: !page.hasImage
                            spacing: 10

                            MobileIcon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                name: "image"
                                size: 42
                                color: theme.mutedTextColor
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: (i18n.locale, i18n.tr("mobile.pictures.empty"))
                                color: theme.textColor
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                            }

                            Text {
                                width: Math.min(260, page.width - 80)
                                horizontalAlignment: Text.AlignHCenter
                                text: (i18n.locale, i18n.tr("mobile.pictures.emptyHint"))
                                color: theme.mutedTextColor
                                font.pixelSize: 12
                                wrapMode: Text.WordWrap
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            visible: page.sourceName.length > 0

                            Text {
                                Layout.fillWidth: true
                                text: page.sourceName
                                color: theme.textColor
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("mobile.pictures.pickHint"))
                                color: theme.mutedTextColor
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                            }
                        }

                        Item { Layout.fillWidth: true }

                        MobileButton {
                            visible: page.hasImage
                            iconName: "image"
                            text: (i18n.locale, i18n.tr("mobile.pictures.change"))
                            enabled: !page.busy && !page.exporting
                            onClicked: imageDialog.open()
                        }
                    }

                    MobileButton {
                        Layout.fillWidth: true
                        visible: !page.hasImage
                        primary: true
                        iconName: "image"
                        text: (i18n.locale, i18n.tr("mobile.pictures.pick"))
                        enabled: !page.busy
                        onClicked: imageDialog.open()
                    }
                }

                MobileCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 14

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.pictures.settings"))
                        color: theme.textColor
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("pictures.outputFormat"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    MobileSegmented {
                        Layout.fillWidth: true
                        options: page.formatOptions
                        currentId: page.formatId
                        onSelected: (id) => page.formatId = id
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        visible: page.formatId !== "png"

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("pictures.quality"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                        MobileSegmented {
                            Layout.fillWidth: true
                            options: page.qualityOptions
                            currentId: page.qualityId
                            onSelected: (id) => page.qualityId = id
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("pictures.resize"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                        MobileSegmented {
                            Layout.fillWidth: true
                            options: page.scaleOptions
                            currentId: page.scalePreset
                            onSelected: (id) => page.scalePreset = id
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("mobile.pictures.cropRotate"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }

                        MobileSegmented {
                            Layout.fillWidth: true
                            options: page.cropOptions
                            currentId: page.cropPreset
                            onSelected: (id) => {
                                page.cropPreset = id
                                previewTimer.restart()
                            }
                        }

                        MobileSegmented {
                            Layout.fillWidth: true
                            options: page.rotateOptions
                            currentId: page.rotateDeg.toString()
                            onSelected: (id) => {
                                page.rotateDeg = parseInt(id)
                                previewTimer.restart()
                            }
                        }
                    }

                    MobileButton {
                        Layout.fillWidth: true
                        primary: true
                        iconName: "check"
                        text: (i18n.locale, page.exporting ? i18n.tr("mobile.pictures.exporting") : i18n.tr("mobile.pictures.export"))
                        enabled: page.hasImage && !page.busy && !page.exporting
                        onClicked: page.doExport()
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        visible: page.exported || page.statusText.length > 0
                        implicitHeight: resultColumn.implicitHeight + 24
                        radius: 14
                        color: page.statusError ? theme.subtleColor : theme.accentSoftColor
                        border.width: 1
                        border.color: page.statusError ? theme.borderColor : theme.accentBorderColor

                        ColumnLayout {
                            id: resultColumn
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: page.statusText
                                color: page.statusError ? theme.mutedTextColor : theme.accentTextColor
                                font.pixelSize: 13
                                wrapMode: Text.WordWrap
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                visible: page.exported && page.exportOk

                                Text {
                                    Layout.fillWidth: true
                                    text: fileBridge.fileName(page.outputPath)
                                    color: theme.textColor
                                    font.pixelSize: 12
                                    elide: Text.ElideMiddle
                                }

                                MobileButton {
                                    iconName: "share"
                                    text: (i18n.locale, i18n.tr("mobile.pictures.share"))
                                    onClicked: page.shareOutput()
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Timer {
        id: previewTimer
        interval: 90
        repeat: false
        onTriggered: page.refreshPreview()
    }
}
