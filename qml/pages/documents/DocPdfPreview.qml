import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Item {
    property var page: null
    property real batchStripHeight: 0
    anchors.fill: parent
    anchors.margins: 16
    anchors.bottomMargin: page.batchMode ? (batchStripHeight + 20) : 64

    Rectangle {
        id: pdfViewport
        anchors.fill: parent
        radius: 10
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
        clip: true

        Item {
            visible: !page.pdfTextOverlay
            anchors.fill: parent
            anchors.margins: 12
            anchors.bottomMargin: 46
            clip: true

            Image {
                id: pdfImg
                anchors.fill: parent
                source: pdfViewport.parent.visible ? page.previewImageUrl : ""
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
                cache: false
                transform: [
                    Scale {
                        xScale: page.pdfZoom
                        yScale: page.pdfZoom
                        origin.x: pdfImg.width / 2
                        origin.y: pdfImg.height / 2
                    },
                    Translate {
                        x: page.pdfPanX
                        y: page.pdfPanY
                    }
                ]
            }

            MouseArea {
                anchors.fill: parent
                property real lastX: 0
                property real lastY: 0
                cursorShape: pressed ? Qt.ClosedHandCursor : (page.pdfZoom > 1.01 ? Qt.OpenHandCursor : Qt.ArrowCursor)
                onPressed: (mouse) => {
                    lastX = mouse.x
                    lastY = mouse.y
                }
                onPositionChanged: (mouse) => {
                    if (!pressed) return
                    page.pdfPanX += mouse.x - lastX
                    page.pdfPanY += mouse.y - lastY
                    lastX = mouse.x
                    lastY = mouse.y
                }
                onDoubleClicked: {
                    if (page.pdfZoom > 1.05 || Math.abs(page.pdfPanX) > 2 || Math.abs(page.pdfPanY) > 2) {
                        page.resetPdfView()
                    } else {
                        page.pdfZoom = 2.0
                    }
                }
                onWheel: (wheel) => {
                    const factor = wheel.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15)
                    const next = Math.max(0.5, Math.min(5.0, page.pdfZoom * factor))
                    page.pdfZoom = next
                    if (next <= 1.01) {
                        page.pdfPanX = 0
                        page.pdfPanY = 0
                    }
                }
            }
        }

        // Selectable Text Mode for Current PDF / Office Page
        Flickable {
            id: pdfPageTextFlick
            visible: page.pdfTextOverlay
            anchors.fill: parent
            anchors.margins: 12
            anchors.bottomMargin: 46
            contentWidth: width
            contentHeight: pdfPageTextEdit.implicitHeight + 24
            clip: true
            interactive: false
            flickDeceleration: 2800
            maximumFlickVelocity: 4500
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick

            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (event) => {
                    if (event.pixelDelta.y !== 0) {
                        const maxY = Math.max(0, pdfPageTextFlick.contentHeight - pdfPageTextFlick.height)
                        pdfPageTextFlick.contentY = Math.max(0, Math.min(maxY, pdfPageTextFlick.contentY - event.pixelDelta.y * 1.6))
                    } else {
                        const nextVel = Math.max(-4500, Math.min(4500, -pdfPageTextFlick.verticalVelocity + event.angleDelta.y * 10))
                        pdfPageTextFlick.flick(0, nextVel)
                    }
                    event.accepted = true
                }
            }

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
            }

            TextEdit {
                id: pdfPageTextEdit
                x: 8
                y: 8
                width: Math.max(40, pdfPageTextFlick.width - 20)
                readOnly: true
                selectByMouse: true
                selectionColor: theme.accentSoftColor
                selectedTextColor: theme.textColor
                textFormat: TextEdit.PlainText
                text: page.pdfTextOverlay ? page.previewPageText : ""
                color: theme.textColor
                font.family: Qt.application.font.family
                font.pixelSize: 14
                wrapMode: TextEdit.Wrap
            }
        }

        RowLayout {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            spacing: 6

            PillButton {
                visible: page.previewPageCount > 1
                iconName: "chevron-left"
                horizontalPadding: 9; verticalPadding: 4
                enabled: page.previewPageIndex > 0
                onClicked: page.refreshPreview(page.previewPageIndex - 1)
            }
            Label {
                visible: page.previewPageCount > 1
                text: (page.previewPageIndex + 1) + " / " + page.previewPageCount
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
            PillButton {
                visible: page.previewPageCount > 1
                iconName: "chevron-right"
                horizontalPadding: 9; verticalPadding: 4
                enabled: page.previewPageIndex + 1 < page.previewPageCount
                onClicked: page.refreshPreview(page.previewPageIndex + 1)
            }

            Rectangle {
                visible: page.previewPageCount > 1 && !page.pdfTextOverlay
                Layout.preferredWidth: 1
                Layout.preferredHeight: 16
                color: theme.borderColor
            }

            PillButton {
                visible: !page.pdfTextOverlay
                iconName: "search-minus"
                horizontalPadding: 8; verticalPadding: 4
                enabled: page.pdfZoom > 0.51
                onClicked: {
                    page.pdfZoom = Math.max(0.5, page.pdfZoom / 1.25)
                    if (page.pdfZoom <= 1.01) { page.pdfPanX = 0; page.pdfPanY = 0 }
                }
            }
            PillButton {
                visible: !page.pdfTextOverlay
                text: Math.round(page.pdfZoom * 100) + "%"
                horizontalPadding: 8; verticalPadding: 4
                onClicked: page.resetPdfView()
            }
            PillButton {
                visible: !page.pdfTextOverlay
                iconName: "search-plus"
                horizontalPadding: 8; verticalPadding: 4
                enabled: page.pdfZoom < 4.99
                onClicked: page.pdfZoom = Math.min(5.0, page.pdfZoom * 1.25)
            }

            Rectangle {
                visible: page.previewPageText.length > 0
                Layout.preferredWidth: 1
                Layout.preferredHeight: 16
                color: theme.borderColor
            }

            PillButton {
                visible: page.previewPageText.length > 0
                active: page.pdfTextOverlay
                iconName: page.pdfTextOverlay ? "image" : "file-alt"
                text: page.pdfTextOverlay
                      ? (i18n.locale, i18n.tr("docs.pdfPageMode"))
                      : (i18n.locale, i18n.tr("docs.pdfTextMode"))
                horizontalPadding: 9; verticalPadding: 4
                onClicked: page.pdfTextOverlay = !page.pdfTextOverlay
            }

            PillButton {
                visible: page.previewPageText.length > 0
                iconName: page.previewCopied ? "check" : "copy"
                text: page.previewCopied
                      ? (i18n.locale, i18n.tr("docs.wizardCopied"))
                      : (i18n.locale, i18n.tr("docs.copyPreview"))
                horizontalPadding: 9; verticalPadding: 4
                onClicked: {
                    const sel = page.pdfTextOverlay ? pdfPageTextEdit.selectedText : ""
                    docService.copyToClipboard(sel.length > 0 ? sel : page.previewPageText)
                    page.previewCopied = true
                    page.restartPreviewCopyTimer()
                }
            }
        }
    }
}
