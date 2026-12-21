import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// ================= RIGHT: 6-TAB PRO IMAGE INSPECTOR =================
// Tab pills, the conversion-only notice, the scrolling tab pages and the pinned
// export footer. The page logic reaches the shared widgets through the handles
// below (widthField / heightField / quality slider / scale-algo combo).
Rectangle {
    id: inspector
    required property var page

    readonly property var widthFieldItem: formatTab.widthFieldItem
    readonly property var heightFieldItem: formatTab.heightFieldItem
    readonly property var qualitySliderItem: formatTab.qualitySliderItem
    readonly property var scaleAlgoBoxItem: formatTab.scaleAlgoBoxItem

    color: theme.surfaceColor

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Generous Top Spacer so inspector tabs NEVER collide with the Top-Right Floating Queue FAB!
        Item { Layout.preferredHeight: 66 }

        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 12; Layout.rightMargin: 12; Layout.bottomMargin: 10
            spacing: 6

            Repeater {
                model: [
                    { key: "pictures.tab.format", icon: "expand-arrows-alt" },
                    { key: "pictures.tab.cropAndRotate", icon: "crop-alt" },
                    { key: "pictures.tab.matting", icon: "magic" },
                    { key: "pictures.tab.filters", icon: "swatchbook" },
                    { key: "pictures.tab.color", icon: "sliders-h" },
                    { key: "pictures.tab.exif", icon: "camera" }
                ]
                delegate: PillButton {
                    verticalPadding: 5; horizontalPadding: 9
                    boldWhenActive: false
                    iconName: modelData.icon
                    text: (i18n.locale, i18n.tr(modelData.key))
                    enabled: !(inspector.page.largeImageMode && index !== 0 && !(index === 5 && inspector.page.exifTabSupported))
                             && !(inspector.page.losslessCopyStream && index !== 0 && index !== 5)
                             && !(index === 2 && (imageService.isAnimated || inspector.page.batchMode))
                             && !(index === 5 && !inspector.page.exifTabSupported)
                    active: inspector.page.inspectorTab === index
                    onClicked: inspector.page.inspectorTab = index
                }
            }
        }

        // Conversion-only notice for >144 MP sources.
        Rectangle {
            visible: inspector.page.largeImageMode
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.bottomMargin: 2
            Layout.preferredHeight: largeModeNotice.implicitHeight + 14
            radius: 8
            color: Qt.rgba(0.95, 0.65, 0.15, 0.14)
            border.width: 1
            border.color: Qt.rgba(0.95, 0.65, 0.15, 0.4)

            Label {
                id: largeModeNotice
                x: 7
                y: 7
                width: parent.width - 14
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr("pictures.largeMode.notice"))
                color: theme.textColor
                font.pixelSize: 11
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                id: inspectorBody
                width: parent.width
                spacing: 14

                transform: Translate {
                    id: picTabSlideTx
                    y: 0
                }

                ParallelAnimation {
                    id: picTabEnterAnim
                    NumberAnimation {
                        target: picTabSlideTx
                        property: "y"
                        from: 22
                        to: 0
                        duration: 240
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: [0.1, 0.9, 0.2, 1.0, 1.0, 1.0]
                    }
                    NumberAnimation {
                        target: inspectorBody
                        property: "opacity"
                        from: 0.0
                        to: 1.0
                        duration: 200
                        easing.type: Easing.OutCubic
                    }
                }

                Connections {
                    target: inspector.page
                    function onInspectorTabChanged() {
                        picTabEnterAnim.stop()
                        inspectorBody.opacity = 0.0
                        picTabSlideTx.y = 22
                        picTabEnterAnim.restart()
                    }
                }

                Item { Layout.preferredHeight: 2 }

                PicturesFormatTab {
                    id: formatTab
                    page: inspector.page
                }

                PicturesTabCrop {
                    page: inspector.page
                }

                PicturesTabRotate {
                    page: inspector.page
                }

                PicturesTabMatting {
                    page: inspector.page
                }

                PicturesTabFilters {
                    page: inspector.page
                }

                PicturesTabColor {
                    page: inspector.page
                }

                PicturesTabExif {
                    page: inspector.page
                }

                Item { Layout.preferredHeight: 10 }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        // Pinned Export Footer
        PicturesExportFooter {
            page: inspector.page
        }
    }
}
