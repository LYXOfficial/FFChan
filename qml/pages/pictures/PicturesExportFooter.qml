import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Pinned export footer: output path, extension badge, open/reveal, command line, export.

ColumnLayout {
    required property var page
    Layout.fillWidth: true
    Layout.margins: 14
    spacing: 8

    RowLayout {
        Layout.fillWidth: true; spacing: 6
        AppTextField {
            Layout.fillWidth: true
            text: page.batchMode ? page.batchOutputDir : page.stripPathExt(page.outputPath)
            placeholderText: page.batchMode
                             ? (i18n.locale, i18n.tr("batch.sameAsSource"))
                             : (i18n.locale, i18n.tr("convert.outputPlaceholder"))
            onTextEdited: {
                if (page.batchMode) page.batchOutputDir = text
                else page.applyOutputStem(text)
            }
        }
        Rectangle {
            visible: !page.batchMode
            radius: 8
            color: theme.subtleColor
            border.width: 1
            border.color: theme.borderColor
            implicitWidth: picExtBadge.implicitWidth + 14
            implicitHeight: 34
            Label {
                id: picExtBadge
                anchors.centerIn: parent
                text: "." + ((page.losslessCopyStream && page.inputPath.length > 0)
                             ? sysfetch.fileExtension(page.inputPath).toLowerCase()
                             : page.currentFormat().toLowerCase())
                color: theme.accentTextColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }
        PillButton {
            iconName: "folder-open"; horizontalPadding: 10
            onClicked: {
                const folder = sysfetch.openFolder("*", (i18n.locale, i18n.tr(page.batchMode ? "batch.selectOutputDir" : "convert.selectOutputDir")))
                if (folder && folder.length > 0) {
                    if (page.batchMode) {
                        page.batchOutputDir = folder
                    } else if (page.inputPath.length > 0) {
                        const stem = sysfetch.baseName(page.outputPath.length > 0 ? page.outputPath : page.inputPath)
                        const ext = page.losslessCopyStream ? sysfetch.fileExtension(page.inputPath).toLowerCase() : page.currentFormat()
                        page.userEditedOutputStem = true
                        page.outputPath = sysfetch.joinPath(folder, stem + "." + ext)
                    }
                }
            }
        }
    }

    RowLayout {
        visible: !page.batchMode && page.lastExportedPath.length > 0 && sysfetch.pathExists(page.lastExportedPath)
        Layout.fillWidth: true; spacing: 6
        PillButton { Layout.fillWidth: true; verticalPadding: 5; iconName: "external-link-alt"; text: (i18n.locale, i18n.tr("common.openFile")); onClicked: sysfetch.openInDefaultApp(page.lastExportedPath) }
        PillButton { Layout.fillWidth: true; verticalPadding: 5; iconName: "folder-open"; text: (i18n.locale, i18n.tr("common.revealFile")); onClicked: sysfetch.revealInFileManager(page.lastExportedPath) }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        CommandPreviewField {
            id: commandLabel
            Layout.fillWidth: true
            commandText: page.exportCommand()
            placeholderText: (i18n.locale, i18n.tr("pictures.commandPlaceholder"))
        }
        PillButton {
            visible: page.exportCommand().length > 0
            iconName: page.commandCopied ? "check" : "copy"
            text: page.commandCopied
                  ? (i18n.locale, i18n.tr("common.copied"))
                  : (i18n.locale, i18n.tr("common.copyCommand"))
            verticalPadding: 5
            onClicked: {
                sysfetch.copyToClipboard(page.exportCommand())
                page.commandCopied = true
                page.restartCommandCopyTimer()
            }
        }
    }

    PillButton {
        Layout.fillWidth: true
        primary: true
        enabled: page.batchMode
                 ? page.batchFiles.length > 0
                 : (page.inputPath.length > 0 && page.outputPath.length > 0)
        iconName: page.currentFormat() === "ico" ? "icons" : "save"
        text: page.batchMode
              ? ((i18n.locale, i18n.tr("batch.enqueueAll")) + " (" + page.batchFiles.length + ")")
              : (page.currentFormat() === "ico"
                 ? (i18n.locale, i18n.tr("pictures.exportIco"))
                 : (i18n.locale, i18n.tr("pictures.export")))
        onClicked: {
            const fmtUpper = (page.losslessCopyStream && !page.batchMode && page.inputPath.length > 0)
                             ? sysfetch.fileExtension(page.inputPath).toUpperCase()
                             : page.currentFormat().toUpperCase()
            if (page.batchMode) {
                let reserved = ({})
                for (let k = 0; k < page.batchFiles.length; k++) {
                    reserved[page.batchFiles[k].toLowerCase()] = true
                }
                for (let i = 0; i < page.batchFiles.length; i++) {
                    const src = page.batchFiles[i]
                    const dst = page.reserveUniqueOutputPath(page.computeBatchOutputPath(src), reserved)
                    const itemFmt = page.losslessCopyStream ? sysfetch.fileExtension(src).toUpperCase() : fmtUpper
                    page.enqueueImageExport(
                        sysfetch.fileName(src) + " → " + itemFmt,
                        src,
                        dst,
                        page.buildBatchOptions(src, dst)
                    )
                }
            } else {
                page.enqueueImageExport(
                    sysfetch.fileName(page.inputPath) + " → " + fmtUpper,
                    page.inputPath,
                    page.outputPath,
                    page.buildOptions()
                )
            }
        }
    }
}
