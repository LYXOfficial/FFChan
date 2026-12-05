import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Pill floating over the document preview: "rendering" while the engine → PDF
// pass runs, or the large-file skip notice with a way to preview anyway.
Rectangle {
    id: root
    property var page: null
    readonly property bool skipped: page ? page.richPreviewSkipped : false

    anchors.top: parent.top
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.topMargin: 24
    z: 10
    radius: 14
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.accentBorderColor
    implicitWidth: hintRow.implicitWidth + 24
    implicitHeight: Math.max(28, hintRow.implicitHeight + 8)

    RowLayout {
        id: hintRow
        anchors.centerIn: parent
        spacing: 10

        Label {
            id: renderHintLbl
            text: root.skipped ? (i18n.locale, i18n.tr("docs.previewSkipped"))
                               : (i18n.locale, i18n.tr("docs.renderingPreview"))
            color: theme.accentTextColor
            font.pixelSize: 11
            font.weight: Font.Medium
        }

        PillButton {
            visible: root.skipped
            iconName: "eye"
            text: (i18n.locale, i18n.tr("docs.previewAnyway"))
            verticalPadding: 3
            horizontalPadding: 8
            onClicked: {
                if (!root.page) return
                root.page.richPreviewForce = true
                root.page.richPreviewSkipped = false
                docService.requestRichPreview(root.page.inputPath, root.page.previewPageIndex, true)
            }
        }
    }
}
