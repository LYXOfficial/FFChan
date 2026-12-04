import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Rectangle {
    property var page: null
    property real batchStripHeight: 0
    anchors.fill: parent
    anchors.margins: 16
    anchors.bottomMargin: page.batchMode ? (batchStripHeight + 20) : 64
    radius: 10
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor
    clip: true

    ListView {
        id: docTextList
        anchors.fill: parent
        anchors.margins: 2
        topMargin: 14
        bottomMargin: 16
        leftMargin: 14
        rightMargin: 14
        spacing: 2
        clip: true
        interactive: false
        flickDeceleration: 2800
        maximumFlickVelocity: 4500
        cacheBuffer: 480
        boundsBehavior: Flickable.StopAtBounds
        model: parent.visible ? page.previewChunks : []

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                if (event.pixelDelta.y !== 0) {
                    const maxY = Math.max(0, docTextList.contentHeight - docTextList.height)
                    docTextList.contentY = Math.max(0, Math.min(maxY, docTextList.contentY - event.pixelDelta.y * 1.6))
                } else {
                    const nextVel = Math.max(-4500, Math.min(4500, -docTextList.verticalVelocity + event.angleDelta.y * 10))
                    docTextList.flick(0, nextVel)
                }
                event.accepted = true
            }
        }

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        delegate: TextEdit {
            required property string modelData
            width: Math.max(40, docTextList.width - 28)
            readOnly: true
            selectByMouse: true
            selectionColor: theme.accentSoftColor
            selectedTextColor: theme.textColor
            textFormat: page.previewMode === "richtext"
                        ? TextEdit.RichText
                        : (page.previewMode === "markdown" ? TextEdit.MarkdownText : TextEdit.PlainText)
            text: modelData
            color: theme.textColor
            font.family: page.previewMode === "code" ? "monospace" : Qt.application.font.family
            font.pixelSize: page.previewMode === "code" ? 12 : 14
            wrapMode: TextEdit.Wrap
            onSelectedTextChanged: {
                if (selectedText.length > 0) page.activeSelectedText = selectedText
            }
        }
    }

    // Floating Copy Preview Button (copies selection if any, otherwise full preview)
    PillButton {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 10
        anchors.rightMargin: 14
        iconName: page.previewCopied ? "check" : "copy"
        text: page.previewCopied
              ? (i18n.locale, i18n.tr("docs.wizardCopied"))
              : (i18n.locale, i18n.tr("docs.copyPreview"))
        horizontalPadding: 9
        verticalPadding: 4
        onClicked: {
            const sel = page.activeSelectedText
            const txt = sel.length > 0
                        ? sel
                        : (page.previewPlainText.length > 0 ? page.previewPlainText : page.previewText)
            docService.copyToClipboard(txt)
            page.previewCopied = true
            page.restartPreviewCopyTimer()
        }
    }
}
