import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Bottom Metadata Bar (with Add + Clear + Replace, single-file mode)

// Bottom metadata bar (with add + clear + replace, single-file mode).
Rectangle {
    id: metadataBar
    required property var page
    // R6-15: at 960x620 the fixed-width info + three action buttons squeeze the
    // filename to nothing; hide the info block and drop button labels first.
    readonly property bool compact: width < 760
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
            Layout.minimumWidth: 60
            text: sysfetch.fileName(page.inputPath)
            color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
            elide: Text.ElideMiddle

            HoverHandler { id: metadataNameHover }
            HelpToolTip { visible: metadataNameHover.hovered && metadataNameLabel.truncated; text: metadataNameLabel.text }
        }

        Label {
            id: metadataInfoLabel
            visible: !metadataBar.compact
            Layout.maximumWidth: 280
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
            text: metadataBar.compact ? "" : (i18n.locale, i18n.tr("batch.addFiles"))
            verticalPadding: 4; horizontalPadding: 9
            onClicked: page.browseInput(true)
        }

        PillButton {
            iconName: "times"
            text: metadataBar.compact ? "" : (i18n.locale, i18n.tr("common.clear"))
            verticalPadding: 4; horizontalPadding: 9
            onClicked: page.requestClearLoadedFile()
        }

        PillButton {
            iconName: "folder-open"
            text: metadataBar.compact ? "" : (i18n.locale, i18n.tr("common.replace"))
            verticalPadding: 4; horizontalPadding: 9
            onClicked: page.browseInput(false)
        }
    }
}
