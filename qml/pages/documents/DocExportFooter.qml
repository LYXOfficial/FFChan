import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    property var page: null
    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        AppTextField {
            Layout.fillWidth: true
            text: page.batchMode ? page.batchOutputDir : page.stripPathExt(page.outputPath)
            placeholderText: page.batchMode
                             ? (i18n.locale, i18n.tr("batch.sameAsSource"))
                             : (i18n.locale, i18n.tr("convert.outputPlaceholder"))
            onTextEdited: {
                if (page.batchMode) page.batchOutputDir = text
                else page.applyOutputStem(text)
                page.markParamsDirty()
            }
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            // Only meaningful in batch mode; the empty text hides it otherwise.
            text: page.batchMode ? (i18n.locale, i18n.tr("docs.help.batchOutput")) : ""
        }
        Rectangle {
            visible: !page.batchMode
            radius: 8
            color: theme.subtleColor
            border.width: 1
            border.color: theme.borderColor
            implicitWidth: docExtBadge.implicitWidth + 14
            implicitHeight: 34
            Label {
                id: docExtBadge
                anchors.centerIn: parent
                text: "." + page.currentTargetExt().toLowerCase()
                color: theme.accentTextColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }
        PillButton {
            iconName: "folder-open"
            horizontalPadding: 10
            onClicked: {
                const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr(page.batchMode ? "batch.selectOutputDir" : "convert.selectOutputDir")))
                if (folder && folder.length > 0) {
                    if (page.batchMode) {
                        page.batchOutputDir = folder
                        page.markParamsDirty()
                    } else if (page.inputPath.length > 0) {
                        const stem = sysfetch.baseName(page.outputPath.length > 0 ? page.outputPath : page.inputPath)
                        page.userEditedOutputStem = true
                        page.outputPath = sysfetch.joinPath(folder, stem + "." + page.currentTargetExt())
                        page.markParamsDirty()
                    }
                }
            }
        }
    }

    RowLayout {
        visible: !page.batchMode && page.lastExportedPath.length > 0 && sysfetch.resolveOutputPath(page.lastExportedPath).length > 0
        Layout.fillWidth: true
        spacing: 6
        PillButton {
            visible: sysfetch.pathExists(page.lastExportedPath)
            Layout.fillWidth: true; verticalPadding: 5
            iconName: "external-link-alt"
            text: (i18n.locale, i18n.tr("common.openFile"))
            onClicked: sysfetch.openInDefaultApp(page.lastExportedPath)
        }
        PillButton {
            Layout.fillWidth: true; verticalPadding: 5
            iconName: "folder-open"
            text: (i18n.locale, i18n.tr("common.revealFile"))
            onClicked: sysfetch.revealInFileManager(page.lastExportedPath)
        }
    }

    // Large inputs need the full engine pass, which can take minutes: say so
    // before the queue row starts crawling.
    Label {
        visible: !page.batchMode && page.inputPath.length > 0 && docService.isLargeInput(page.inputPath)
        Layout.fillWidth: true
        text: (i18n.locale, i18n.tr("docs.largeFileHint"))
        color: theme.mutedTextColor
        font.pixelSize: 11
        wrapMode: Text.Wrap
    }

    PillButton {
        Layout.fillWidth: true
        primary: true
        enabled: page.batchMode
                 ? page.batchMeta.eligible > 0
                 : (page.inputPath.length > 0 && page.outputPath.length > 0)
        iconName: docService.isImageTarget(page.currentTargetExt()) ? "image" : "exchange-alt"
        text: page.batchMode
              ? ((i18n.locale, i18n.tr("batch.enqueueAll")) + " (" + page.batchMeta.eligible + ")")
              : (docService.isImageTarget(page.currentTargetExt())
                 ? (i18n.locale, i18n.tr("docs.exportAsImage"))
                 : (i18n.locale, i18n.tr("docs.convertNow")))
        onClicked: {
            const targetExt = page.currentTargetExt()
            const ext = targetExt.toUpperCase()
            const opts = docService.isImageTarget(targetExt)
                         ? {
                               dpi: page.renderDpi,
                               stitchLongImage: page.stitchLongImage,
                               stitchCols: page.stitchCols,
                               stitchRows: page.stitchRows,
                               stitchMargin: page.stitchMargin,
                               stitchGap: page.stitchGap,
                               stitchPaper: page.stitchPaper,
                               stitchOrientation: page.stitchOrientation,
                               // Shared page/sequence naming rule for per-page image export.
                               pageIndexRegex: settings.get("output/index-regex", "(.+)"),
                               pageIndexReplace: settings.get("output/index-replace", "\\1_{n}")
                           }
                         : (targetExt.toLowerCase() === "pdf"
                            ? {
                                  pdfMetadataMode: page.pdfMetaMode,
                                  pdfMetadataFields: (page.pdfMetaMode === "edit") ? page.buildPdfMetadataFieldsMap() : ({})
                              }
                            : ({}))
            if (page.batchMode) {
                const items = page.batchMeta.items
                let reserved = ({})
                for (let k = 0; k < items.length; k++) {
                    reserved[items[k].path.toLowerCase()] = true
                }
                let sequence = 0
                for (let i = 0; i < items.length; i++) {
                    if (items[i].skipped) continue
                    const src = items[i].path
                    const dst = page.reserveUniqueOutputPath(
                        page.computeBatchOutputPath(src, ++sequence), reserved)
                    taskQueue.enqueueDocumentTask(
                        sysfetch.fileName(src) + " → " + ext,
                        src,
                        dst,
                        opts
                    )
                }
            } else {
                taskQueue.enqueueDocumentTask(
                    sysfetch.fileName(page.inputPath) + " → " + ext,
                    page.inputPath,
                    page.outputPath,
                    opts
                )
            }
            page.hasUnsavedChanges = false
        }
    }
}
