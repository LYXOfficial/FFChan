import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Output path, result shortcuts and the enqueue button of the compose tabs.
ColumnLayout {
    property var panel: null
    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        AppTextField {
            Layout.fillWidth: true
            text: panel.stripPdfExt(panel.outputPath)
            placeholderText: (i18n.locale, i18n.tr("convert.outputPlaceholder"))
            onTextEdited: panel.applyOutputStem(text)
        }
        Rectangle {
            radius: 8
            color: theme.subtleColor
            border.width: 1
            border.color: theme.borderColor
            implicitWidth: extBadge.implicitWidth + 14
            implicitHeight: 34
            Label {
                id: extBadge
                anchors.centerIn: parent
                text: ".pdf"
                color: theme.accentTextColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }
        PillButton {
            iconName: "folder-open"
            horizontalPadding: 10
            onClicked: panel.browseOutput()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        visible: panel.lastExportedPath.length > 0 && sysfetch.resolveOutputPath(panel.lastExportedPath).length > 0
        PillButton {
            visible: sysfetch.pathExists(panel.lastExportedPath)
            Layout.fillWidth: true
            verticalPadding: 5
            iconName: "external-link-alt"
            text: (i18n.locale, i18n.tr("common.openFile"))
            onClicked: sysfetch.openInDefaultApp(panel.lastExportedPath)
        }
        PillButton {
            Layout.fillWidth: true
            verticalPadding: 5
            iconName: "folder-open"
            text: (i18n.locale, i18n.tr("common.revealFile"))
            onClicked: sysfetch.revealInFileManager(panel.lastExportedPath)
        }
    }

    Label {
        Layout.fillWidth: true
        visible: panel.files.length > 0
        text: panel.summaryText
        color: theme.mutedTextColor
        font.pixelSize: 11
        wrapMode: Text.Wrap
    }

    PillButton {
        Layout.fillWidth: true
        primary: true
        enabled: panel.files.length > 0 && panel.outputPath.length > 0
        iconName: panel.isMatrix ? "th" : "file-pdf"
        text: panel.isMatrix
              ? (i18n.locale, i18n.tr("docs.compose.enqueueMatrix"))
              : (i18n.locale, i18n.tr("docs.compose.enqueueImage"))
        onClicked: panel.enqueue()
    }
}
