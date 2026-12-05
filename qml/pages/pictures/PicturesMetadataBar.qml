import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Bottom Metadata Bar (with Add + Clear + Replace, single-file mode)

// Bottom metadata bar (with add + clear + replace, single-file mode).
Rectangle {
    required property var page
    visible: page.inputPath.length > 0 && !page.batchMode
    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
    anchors.margins: 10
    height: 42; radius: 12
    color: theme.surfaceColor
    border.width: 1; border.color: theme.borderColor

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14; anchors.rightMargin: 8
        spacing: 8

        Label {
            id: metadataNameLabel
            Layout.fillWidth: true
            text: sysfetch.fileName(page.inputPath)
            color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
            elide: Text.ElideMiddle

            HoverHandler { id: metadataNameHover }
            HelpToolTip { visible: metadataNameHover.hovered && metadataNameLabel.truncated; text: metadataNameLabel.text }
        }

        Label {
            id: metadataInfoLabel
            text: {
                const m = page.imageMeta || {}
                let parts = []
                if (m.format) parts.push(m.format)
                parts.push(imageService.sourceWidth + "×" + imageService.sourceHeight)
                const sz = page.formatFileSize(m.fileSize)
                if (sz.length > 0) parts.push(sz)
                if (m.depth) parts.push(m.depth + "-bit " + (m.hasAlpha ? "RGBA" : "RGB"))
                if (imageService.isAnimated) {
                    const durSec = Number(m.totalDurationMs || 0) / 1000.0
                    parts.push(imageService.frameCount + " " + (i18n.locale, i18n.tr("pictures.infoFrames"))
                               + (durSec > 0 ? (" · " + durSec.toFixed(1) + "s") : ""))
                }
                return parts.join(" · ")
            }
            color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.Medium
            elide: Text.ElideRight

            HoverHandler { id: metadataInfoHover }
            HelpToolTip { visible: metadataInfoHover.hovered && metadataInfoLabel.truncated; text: metadataInfoLabel.text }
        }

        PillButton {
            iconName: "plus"
            text: (i18n.locale, i18n.tr("batch.addFiles"))
            verticalPadding: 4; horizontalPadding: 9
            onClicked: page.browseInput(true)
        }

        PillButton {
            iconName: "times"
            text: (i18n.locale, i18n.tr("common.clear"))
            verticalPadding: 4; horizontalPadding: 9
            onClicked: page.requestClearLoadedFile()
        }

        PillButton {
            iconName: "folder-open"
            text: (i18n.locale, i18n.tr("common.replace"))
            verticalPadding: 4; horizontalPadding: 9
            onClicked: page.browseInput(false)
        }
    }
}
