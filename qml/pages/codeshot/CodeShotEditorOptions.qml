import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Options: theme / frame / window title / line numbers / highlight / pagination /
// wrap / max line width. Controls read and write the page's option properties.
ColumnLayout {
    id: codeShotEditorOptions
    required property var page
    spacing: 13

    readonly property alias themeCombo: themeBox
    readonly property alias frameCombo: frameBox
    readonly property alias pageModeCombo: pageModeBox

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6

        Label {
            text: (i18n.locale, i18n.tr("codeShot.theme"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }

        AppComboBox {
            id: themeBox
            Layout.fillWidth: true
            model: page.themeModel
            textRole: "name"
            onActivated: {
                page.currentThemeId = page.idAt(page.themeModel, currentIndex)
                page.refreshHighlight()
                page.requestPreview()
            }
        }

        Row {
            spacing: 5

            Repeater {
                model: [page.activeTheme.background,
                        page.activeTheme.keyword,
                        page.activeTheme.string,
                        page.activeTheme.function,
                        page.activeTheme.comment]

                Rectangle {
                    width: 22
                    height: 14
                    radius: 4
                    color: modelData
                    border.width: 1
                    border.color: theme.borderColor
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6

        Label {
            text: (i18n.locale, i18n.tr("codeShot.frame"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }

        AppComboBox {
            id: frameBox
            Layout.fillWidth: true
            model: page.frameModel
            textRole: "name"
            onActivated: {
                page.currentFrameId = page.idAt(page.frameModel, currentIndex)
                page.requestPreview()
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        visible: page.currentFrameId === "window"

        Label {
            text: (i18n.locale, i18n.tr("codeShot.windowTitle"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }

        AppTextField {
            Layout.fillWidth: true
            text: page.windowTitle
            placeholderText: (i18n.locale, i18n.tr("codeShot.windowTitlePlaceholder"))
            onTextEdited: {
                page.windowTitle = text
                page.requestPreview()
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("codeShot.lineNumbers"))
            color: theme.textColor
            font.pixelSize: 13
        }

        AppSwitch {
            id: lineNumbersSwitch
            checked: page.lineNumbers
            onToggled: {
                page.lineNumbers = checked
                page.requestPreview()
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("codeShot.highlight"))
            color: theme.textColor
            font.pixelSize: 13
        }

        AppSwitch {
            id: highlightSwitch
            checked: page.highlight
            onToggled: {
                page.highlight = checked
                page.refreshHighlight()
                page.requestPreview()
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                text: (i18n.locale, i18n.tr("codeShot.pageMode"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("codeShot.help.pageMode"))
            }
        }

        AppComboBox {
            id: pageModeBox
            objectName: "pageModeBox"
            Layout.fillWidth: true
            model: page.pageModeModel
            textRole: "name"
            onActivated: {
                page.pageMode = page.idAt(page.pageModeModel, currentIndex)
                page.requestPreview()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: page.pageMode === "height"

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("codeShot.pageHeight"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            AppSpinBox {
                id: pageHeightSpin
                objectName: "pageHeightSpin"
                Layout.preferredWidth: 140
                from: 200
                to: 5120
                stepSize: 64
                suffix: "px"
                value: page.pageHeight
                onValueModified: (v) => {
                    page.pageHeight = v
                    page.requestPreview()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: page.pageMode === "lines"

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("codeShot.pageLines"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            AppSpinBox {
                id: pageLinesSpin
                objectName: "pageLinesSpin"
                Layout.preferredWidth: 140
                from: 10
                to: 1000
                stepSize: 5
                value: page.pageLines
                onValueModified: (v) => {
                    page.pageLines = v
                    page.requestPreview()
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("codeShot.wrap"))
            color: theme.textColor
            font.pixelSize: 13
        }

        AppSwitch {
            id: wrapSwitch
            objectName: "wrapSwitch"
            checked: page.wrapMode === "wrap"
            onToggled: {
                page.wrapMode = checked ? "wrap" : "nowrap"
                page.requestPreview()
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("codeShot.maxLineWidth"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("codeShot.help.maxLineWidth"))
        }


        AppSpinBox {
            id: maxLineWidthSpin
            objectName: "maxLineWidthSpin"
            Layout.preferredWidth: 140
            from: 200
            to: 5120
            stepSize: 100
            suffix: "px"
            value: page.maxLineWidth
            onValueModified: (v) => {
                page.maxLineWidth = v
                page.requestPreview()
            }
        }
    }
}
