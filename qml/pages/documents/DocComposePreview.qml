import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"
import "../../components/PanClamp.js" as PanClamp

// Lower-pane live sheet preview inside the compose tabs (Image -> PDF & Matrix Handout).
ColumnLayout {
    id: previewRoot
    property var panel: null
    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Rectangle {
            radius: 7
            color: theme.accentSoftColor
            implicitWidth: badgeRow.implicitWidth + 12
            implicitHeight: 22
            Row {
                id: badgeRow
                anchors.centerIn: parent
                spacing: 5
                FaIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "eye"
                    size: 11
                    color: theme.accentTextColor
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: (i18n.locale, i18n.tr("docs.compose.previewTitle"))
                    color: theme.accentTextColor
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: {
                if (previewRoot.panel.previewLoading)
                    return (i18n.locale, i18n.tr("docs.compose.previewLoading"))
                return previewRoot.panel.previewMetaText
            }
            color: theme.mutedTextColor
            font.pixelSize: 11
            elide: Text.ElideRight
        }

        // Zoom controls (always visible whenever an image or loading sheet exists)
        RowLayout {
            visible: previewRoot.panel.previewSheetCount > 0 && previewRoot.panel.previewError.length === 0
            spacing: 4

            PillButton {
                iconName: "search-minus"
                horizontalPadding: 7
                verticalPadding: 4
                enabled: previewRoot.panel.previewZoom > 0.51
                onClicked: {
                    previewRoot.panel.previewZoom = Math.max(0.5, previewRoot.panel.previewZoom / 1.25)
                    if (previewRoot.panel.previewZoom <= 1.01) {
                        previewRoot.panel.previewPanX = 0
                        previewRoot.panel.previewPanY = 0
                    }
                }
            }
            PillButton {
                text: Math.round(previewRoot.panel.previewZoom * 100) + "%"
                horizontalPadding: 7
                verticalPadding: 4
                onClicked: previewRoot.panel.resetPreviewView()
            }
            PillButton {
                iconName: "search-plus"
                horizontalPadding: 7
                verticalPadding: 4
                enabled: previewRoot.panel.previewZoom < 4.99
                onClicked: previewRoot.panel.previewZoom = Math.min(5.0, previewRoot.panel.previewZoom * 1.25)
            }
        }

        Rectangle {
            visible: previewRoot.panel.previewSheetCount > 1 && previewRoot.panel.previewError.length === 0
            Layout.preferredWidth: 1
            Layout.preferredHeight: 16
            color: theme.borderColor
        }

        RowLayout {
            visible: previewRoot.panel.previewSheetCount > 0
            spacing: 4

            PillButton {
                iconName: "chevron-left"
                text: ""
                horizontalPadding: 8
                verticalPadding: 4
                enabled: previewRoot.panel.previewSheetIndex > 0
                onClicked: previewRoot.panel.goToPreviewSheet(previewRoot.panel.previewSheetIndex - 1)
            }
            Label {
                Layout.minimumWidth: 38
                horizontalAlignment: Text.AlignHCenter
                text: (previewRoot.panel.previewSheetIndex + 1) + " / " + previewRoot.panel.previewSheetCount
                color: theme.textColor
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
            PillButton {
                iconName: "chevron-right"
                text: ""
                horizontalPadding: 8
                verticalPadding: 4
                enabled: previewRoot.panel.previewSheetIndex < previewRoot.panel.previewSheetCount - 1
                onClicked: previewRoot.panel.goToPreviewSheet(previewRoot.panel.previewSheetIndex + 1)
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: 12
        color: theme.dark ? "#161821" : "#E7EBF3"
        border.width: 1
        border.color: theme.borderColor
        clip: true

        Item {
            id: viewport
            anchors.fill: parent
            anchors.margins: 12
            clip: true

            readonly property real maxPanX: PanClamp.maxOffset(sheetImage.paintedWidth, width)
            readonly property real maxPanY: PanClamp.maxOffset(sheetImage.paintedHeight, height)

            function clampPan() {
                if (!previewRoot.panel) return
                const cx = PanClamp.clamp(previewRoot.panel.previewPanX, maxPanX)
                const cy = PanClamp.clamp(previewRoot.panel.previewPanY, maxPanY)
                if (cx !== previewRoot.panel.previewPanX)
                    previewRoot.panel.previewPanX = cx
                if (cy !== previewRoot.panel.previewPanY)
                    previewRoot.panel.previewPanY = cy
            }

            onMaxPanXChanged: clampPan()
            onMaxPanYChanged: clampPan()

            function syncViewportSize() {
                if (!previewRoot.panel) return
                const maxPx = Math.round(Math.max(width, height))
                if (maxPx > 0 && Math.abs(previewRoot.panel.previewViewportPx - maxPx) >= 24)
                    previewRoot.panel.previewViewportPx = maxPx
            }
            onWidthChanged: syncViewportSize()
            onHeightChanged: syncViewportSize()
            Component.onCompleted: syncViewportSize()

            Item {
                id: sheetTransformGroup
                visible: sheetImage.source.toString().length > 0 && previewRoot.panel.previewError.length === 0
                width: viewport.width * previewRoot.panel.previewZoom
                height: viewport.height * previewRoot.panel.previewZoom
                x: (viewport.width - width) / 2 + previewRoot.panel.previewPanX
                y: (viewport.height - height) / 2 + previewRoot.panel.previewPanY

                Image {
                    id: sheetImage
                    anchors.fill: parent
                    source: previewRoot.panel.previewImageUrl
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    cache: false
                    asynchronous: true
                }

                // Crisp paper border resized/panned together with the sheet.
                Rectangle {
                    visible: sheetImage.status === Image.Ready
                             && sheetImage.paintedWidth > 0 && sheetImage.paintedHeight > 0
                    anchors.centerIn: sheetImage
                    width: sheetImage.paintedWidth
                    height: sheetImage.paintedHeight
                    color: "transparent"
                    border.width: 1
                    border.color: theme.dark ? "#3A3F52" : "#CBD2E0"
                }
            }

            MouseArea {
                anchors.fill: parent
                visible: previewRoot.panel.previewError.length === 0 && previewRoot.panel.previewImageUrl.length > 0
                property real lastX: 0
                property real lastY: 0
                readonly property bool canPan: viewport.maxPanX > 0.5 || viewport.maxPanY > 0.5
                cursorShape: !canPan ? Qt.ArrowCursor : (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor)
                onPressed: (mouse) => {
                    lastX = mouse.x
                    lastY = mouse.y
                }
                onPositionChanged: (mouse) => {
                    if (!pressed) return
                    previewRoot.panel.previewPanX = previewRoot.panel.previewPanX + (mouse.x - lastX)
                    previewRoot.panel.previewPanY = previewRoot.panel.previewPanY + (mouse.y - lastY)
                    viewport.clampPan()
                    lastX = mouse.x
                    lastY = mouse.y
                }
                onDoubleClicked: {
                    if (previewRoot.panel.previewZoom > 1.05
                        || Math.abs(previewRoot.panel.previewPanX) > 2
                        || Math.abs(previewRoot.panel.previewPanY) > 2) {
                        previewRoot.panel.resetPreviewView()
                    } else {
                        previewRoot.panel.previewZoom = 2.0
                    }
                }
                onWheel: (wheel) => {
                    const factor = wheel.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15)
                    const next = Math.max(0.5, Math.min(5.0, previewRoot.panel.previewZoom * factor))
                    previewRoot.panel.previewZoom = next
                    if (next <= 1.01) {
                        previewRoot.panel.previewPanX = 0
                        previewRoot.panel.previewPanY = 0
                    }
                }
            }

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, 360)
                visible: previewRoot.panel.previewError.length > 0
                spacing: 8
                FaIcon {
                    Layout.alignment: Qt.AlignHCenter
                    name: "exclamation-circle"
                    size: 20
                    color: theme.mutedTextColor
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: previewRoot.panel.previewError
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
            }

            Rectangle {
                anchors.centerIn: parent
                visible: previewRoot.panel.previewLoading && previewRoot.panel.previewImageUrl.length === 0
                radius: 10
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.borderColor
                implicitWidth: loadingRow.implicitWidth + 24
                implicitHeight: 36
                Row {
                    id: loadingRow
                    anchors.centerIn: parent
                    spacing: 8
                    BusyIndicator {
                        anchors.verticalCenter: parent.verticalCenter
                        running: previewRoot.panel.previewLoading
                        implicitWidth: 16
                        implicitHeight: 16
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (i18n.locale, i18n.tr("docs.compose.previewLoading"))
                        color: theme.textColor
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
