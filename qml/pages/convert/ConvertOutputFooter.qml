import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Shared pinned output path footer (visible across every studio mode).
ColumnLayout {
    required property var page

    Layout.fillWidth: true
    Layout.leftMargin: 16; Layout.rightMargin: 16
    Layout.topMargin: 10; Layout.bottomMargin: 12
    spacing: 5

    readonly property bool isBatchFrames: page.studioMode === 1 && page.batchFrameMode
    readonly property bool isBatchDir: page.batchMode || isBatchFrames

    Label {
        text: isBatchDir
              ? (i18n.locale, i18n.tr("frames.outputDir"))
              : (i18n.locale, i18n.tr("convert.outputPath"))
        color: theme.mutedTextColor
        font.pixelSize: 12
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 6
        AppTextField {
            Layout.fillWidth: true
            text: page.batchMode
                  ? page.batchMediaOutputDir
                  : ((page.studioMode === 1 && page.batchFrameMode)
                     ? page.batchOutputDir
                     : page.stripPathExt(page.outputPath))
            placeholderText: page.batchMode
                             ? (i18n.locale, i18n.tr("batch.sameAsSource"))
                             : (i18n.locale, i18n.tr("convert.outputPlaceholder"))
            onTextEdited: {
                if (page.batchMode) {
                    page.batchMediaOutputDir = text
                } else if (page.studioMode === 1 && page.batchFrameMode) {
                    page.batchOutputDir = text
                } else {
                    page.applyOutputStem(text)
                }
            }
        }
        Rectangle {
            visible: !isBatchDir
            radius: 8
            color: theme.subtleColor
            border.width: 1
            border.color: theme.borderColor
            implicitWidth: mediaExtBadge.implicitWidth + 14
            implicitHeight: 34
            Label {
                id: mediaExtBadge
                anchors.centerIn: parent
                text: "." + page.currentOutputExt().toLowerCase()
                color: theme.accentTextColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }
        PillButton {
            iconName: "folder-open"; horizontalPadding: 10
            onClicked: {
                const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr(page.batchMode ? "batch.selectOutputDir" : "convert.selectOutputDir")))
                if (!folder || folder.length === 0) return
                if (page.batchMode) {
                    page.batchMediaOutputDir = folder
                } else if (page.studioMode === 1 && page.batchFrameMode) {
                    page.batchOutputDir = folder
                } else if (page.inputPath.length > 0) {
                    const stem = sysfetch.baseName(page.outputPath.length > 0 ? page.outputPath : page.inputPath)
                    page.userEditedOutputStem = true
                    page.outputPath = sysfetch.joinPath(folder, stem + "." + page.currentOutputExt())
                }
            }
        }
    }
}