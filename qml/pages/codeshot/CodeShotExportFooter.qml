import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Bottom action bar: open / reveal the last export, status line, export and copy.
ColumnLayout {
    id: codeShotExportFooter
    required property var page
    spacing: 0

    function exportPng() {
        const suggested = sysfetch.joinPath(sysfetch.picturesDir(), "code-screenshot.png")
        let path = sysfetch.saveFile((i18n.locale, i18n.tr("codeShot.pngFilter")),
                                     (i18n.locale, i18n.tr("codeShot.exportTitle")),
                                     suggested)
        if (!path || path.length === 0) return
        if (sysfetch.fileExtension(path).length === 0) path += ".png"
        const paths = codeShot.exportImages(page.buildOptions(), path)
        if (paths.length > 0) {
            page.lastExportedPath = paths[0]
            if (paths.length > 1) {
                page.showStatus(true, (i18n.locale, i18n.tr("codeShot.savedPages"))
                                 .arg(paths.length).arg(codeShot.previewWidth).arg(codeShot.previewHeight))
            } else {
                page.showStatus(true, (i18n.locale, i18n.tr("codeShot.saved")) + " · "
                                 + codeShot.previewWidth + "×" + codeShot.previewHeight)
            }
        } else {
            page.showStatus(false, (i18n.locale, i18n.tr("codeShot.exportFailed"))
                             + (codeShot.lastMessage.length > 0 ? ": " + codeShot.lastMessage : ""))
        }
    }

    function copyImage() {
        if (codeShot.copyToClipboard(page.buildOptions())) {
            page.showStatus(true, (i18n.locale, i18n.tr("codeShot.copied")))
        } else {
            page.showStatus(false, (i18n.locale, i18n.tr("codeShot.copyFailed"))
                             + (codeShot.lastMessage.length > 0 ? ": " + codeShot.lastMessage : ""))
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.margins: 14
        spacing: 8

        RowLayout {
            visible: page.lastExportedPath.length > 0
                     && sysfetch.pathExists(page.lastExportedPath)
            Layout.fillWidth: true
            spacing: 6

            PillButton {
                Layout.fillWidth: true
                verticalPadding: 5
                iconName: "external-link-alt"
                text: (i18n.locale, i18n.tr("common.openFile"))
                onClicked: sysfetch.openInDefaultApp(page.lastExportedPath)
            }

            PillButton {
                Layout.fillWidth: true
                verticalPadding: 5
                iconName: "folder-open"
                text: (i18n.locale, i18n.tr("common.revealFile"))
                onClicked: sysfetch.revealInFileManager(page.lastExportedPath)
            }
        }

        Label {
            Layout.fillWidth: true
            visible: page.statusText.length > 0
            text: page.statusText
            color: page.statusOk ? "#2EB872" : "#E54D42"
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            PillButton {
                Layout.fillWidth: true
                primary: true
                iconName: "save"
                text: (i18n.locale, i18n.tr("codeShot.export"))
                onClicked: exportPng()
            }

            PillButton {
                iconName: "copy"
                text: (i18n.locale, i18n.tr("codeShot.copy"))
                onClicked: copyImage()
            }
        }
    }
}
