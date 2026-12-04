import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Output canvas size: aspect lock, width/height fields and the quick widths.
ColumnLayout {
    id: codeShotCanvasSection
    required property var page
    spacing: 13

    readonly property alias canvasWidthField: widthField
    readonly property alias canvasHeightField: heightField
    readonly property alias aspectLockToggle: aspectLockSwitch

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        Layout.topMargin: 2
        color: theme.borderColor
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("codeShot.canvas"))
            color: theme.textColor
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("codeShot.help.canvas"))
        }


        Label {
            text: (i18n.locale, i18n.tr("codeShot.lockAspect"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }

        AppSwitch {
            id: aspectLockSwitch
            checked: page.aspectLocked
            onToggled: {
                page.aspectLocked = checked
                if (checked) {
                    if (page.widthText.length > 0)
                        page.canvasDriver = "width"
                    else if (page.heightText.length > 0)
                        page.canvasDriver = "height"
                    else
                        page.canvasDriver = "auto"
                    if (page.syncCanvasFrom(page.canvasDriver))
                        page.requestPreview()
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            Layout.minimumWidth: 0
            spacing: 6

            Label {
                text: (i18n.locale, i18n.tr("codeShot.width")) + " (px)"
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            AppTextField {
                id: widthField
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: page.widthText
                placeholderText: (i18n.locale, i18n.tr("codeShot.auto"))
                validator: IntValidator { bottom: 0; top: 5120 }
                onTextEdited: {
                    const clamped = page.clampCanvasSide(text)
                    if (text.length > 0 && String(clamped) !== text) {
                        widthField.text = String(clamped)
                    }
                    page.widthText = clamped > 0 ? String(clamped) : ""
                    if (page.widthText.length > 0) {
                        page.canvasDriver = "width"
                        page.syncCanvasFrom("width")
                    } else {
                        page.canvasDriver = "auto"
                    }
                    page.requestPreview()
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            Layout.minimumWidth: 0
            spacing: 6

            Label {
                text: (i18n.locale, i18n.tr("codeShot.height")) + " (px)"
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            AppTextField {
                id: heightField
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: page.heightText
                placeholderText: (i18n.locale, i18n.tr("codeShot.auto"))
                validator: IntValidator { bottom: 0; top: 5120 }
                onTextEdited: {
                    const clamped = page.clampCanvasSide(text)
                    if (text.length > 0 && String(clamped) !== text) {
                        heightField.text = String(clamped)
                    }
                    page.heightText = clamped > 0 ? String(clamped) : ""
                    if (page.heightText.length > 0) {
                        page.canvasDriver = "height"
                        page.syncCanvasFrom("height")
                    } else {
                        page.canvasDriver = "auto"
                    }
                    page.requestPreview()
                }
            }
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6

        PillButton {
            text: (i18n.locale, i18n.tr("codeShot.auto"))
            active: page.widthText.length === 0
                    && page.heightText.length === 0
            horizontalPadding: 10
            verticalPadding: 4
            onClicked: page.setCanvasSize(0, 0)
        }

        PillButton {
            text: "1280 px"
            horizontalPadding: 10
            verticalPadding: 4
            onClicked: page.setCanvasWidth(1280)
        }

        PillButton {
            text: "1920 px"
            horizontalPadding: 10
            verticalPadding: 4
            onClicked: page.setCanvasWidth(1920)
        }

        PillButton {
            text: "2560 px"
            horizontalPadding: 10
            verticalPadding: 4
            onClicked: page.setCanvasWidth(2560)
        }
    }

    Label {
        Layout.fillWidth: true
        text: (i18n.locale, i18n.tr("codeShot.sizeHint"))
        color: theme.mutedTextColor
        font.pixelSize: 11
        wrapMode: Text.WordWrap
    }

    Item { Layout.preferredHeight: 4 }
}
