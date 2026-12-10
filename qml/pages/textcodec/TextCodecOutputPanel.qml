import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Rectangle {
    id: root

    required property var page

    radius: 14
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor
    clip: true

    function outputCharsetName() {
        const textBased = ["text", "uescape", "ubraces", "html", "unicode",
                           "urlunicode", "utf16", "utf32"].indexOf(root.page.targetFormat) >= 0
        const id = textBased ? root.page.detectedCharset : root.page.resolvedTargetCharset
        return id.length > 0 ? root.page.formatCatalog.charsetName(id) : ""
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                text: root.page.mode === "hash"
                      ? (i18n.locale, i18n.tr("textCodec.summary"))
                      : (i18n.locale, i18n.tr("textCodec.output"))
                color: theme.textColor
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }

            SubMenuComboBox {
                id: targetBox
                visible: root.page.mode === "convert"
                Layout.preferredWidth: 158
                leftWidth: 190
                rightWidth: 210
                currentId: root.page.targetFormat
                currentLabel: root.page.formatCatalog.nameFor(root.page.targetFormat)
                groups: root.page.formatCatalog.targetGroups
                onSelected: (id) => root.page.targetFormat = id
            }

            Item { Layout.fillWidth: true }

            PillButton {
                visible: root.page.mode === "convert"
                enabled: root.page.hasResult && !root.page.outputBinary && !root.page.outputTruncated
                iconName: "exchange-alt"
                text: (i18n.locale, i18n.tr("textCodec.swap"))
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.swapFormats()
            }

            HelpTip {
                visible: root.page.mode === "convert"
                text: (i18n.locale, i18n.tr("textCodec.swapHelp"))
            }

            PillButton {
                visible: root.page.mode === "hash"
                text: (i18n.locale, i18n.tr("textCodec.hash.base64"))
                active: root.page.hashBase64
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.hashBase64 = !root.page.hashBase64
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: root.page.mode === "convert"

            PillButton {
                visible: root.page.showUppercase
                text: (i18n.locale, i18n.tr("textCodec.options.uppercase"))
                active: root.page.optUppercase
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.optUppercase = !root.page.optUppercase
            }

            PillButton {
                visible: root.page.showSpaced
                text: (i18n.locale, i18n.tr("textCodec.options.spaced"))
                active: root.page.optSpaced
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.optSpaced = !root.page.optSpaced
            }

            PillButton {
                visible: root.page.showPadding
                text: (i18n.locale, i18n.tr("textCodec.options.padding"))
                active: root.page.optPadding
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.optPadding = !root.page.optPadding
            }

            PillButton {
                visible: root.page.showWrap
                text: (i18n.locale, i18n.tr("textCodec.options.wrap"))
                active: root.page.optWrap
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.optWrap = !root.page.optWrap
            }

            HelpTip {
                visible: root.page.showUppercase || root.page.showSpaced
                         || root.page.showPadding || root.page.showWrap
                text: (i18n.locale, i18n.tr("textCodec.options.help"))
            }

            Item { Layout.fillWidth: true }

            PillButton {
                enabled: root.page.hasResult && !root.page.outputBinary
                iconName: "copy"
                text: (i18n.locale, i18n.tr("textCodec.copy"))
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.copyOutput()
            }

            PillButton {
                enabled: root.page.hasResult
                iconName: "save"
                text: (i18n.locale, i18n.tr("textCodec.save"))
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.saveOutput()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: root.page.mode === "convert" && root.page.showWrap && root.page.optWrap

            Label {
                text: (i18n.locale, i18n.tr("textCodec.options.wrapWidth"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }

            AppSpinBox {
                Layout.preferredHeight: 30
                value: root.page.optWrapWidth
                from: 16
                to: 200
                stepSize: 4
                compact: true
                onValueModified: (value) => root.page.optWrapWidth = value
            }

            Item { Layout.fillWidth: true }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: theme.borderColor
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.page.mode === "hash" ? 1 : 0

            ScrollView {
                id: outputScroll
                clip: true

                TextArea {
                    id: outputArea
                    width: root.page.outputBinary
                           ? Math.max(outputScroll.availableWidth, implicitWidth)
                           : outputScroll.availableWidth
                    height: Math.max(implicitHeight, outputScroll.availableHeight)
                    text: root.page.outputBinary ? root.page.outputPreview : root.page.outputText
                    readOnly: true
                    wrapMode: root.page.outputBinary ? TextEdit.NoWrap : TextEdit.WrapAtWordBoundaryOrAnywhere
                    selectByMouse: true
                    persistentSelection: true
                    padding: 12
                    color: theme.textColor
                    selectionColor: theme.color
                    selectedTextColor: theme.onAccentColor
                    placeholderText: (i18n.locale, i18n.tr("textCodec.outputPlaceholder"))
                    placeholderTextColor: theme.mutedTextColor
                    font.family: "monospace"
                    font.pixelSize: 13
                    background: null
                    textFormat: TextEdit.PlainText

                    TextContextMenuArea {
                        editor: outputArea
                        contextMenu: outputMenu
                    }

                    AppContextMenu {
                        id: outputMenu
                        editor: outputArea
                    }
                }
            }

            TextCodecHashPanel {
                page: root.page
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            visible: root.page.mode === "convert"

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: root.page.outputBinary
                          ? (i18n.locale, i18n.tr("textCodec.binaryOutputHint")
                                    .replace("%1", root.page.formatCatalog.formatBytes(root.page.outputByteCount)))
                          : root.page.formatCatalog.nameFor(root.page.targetFormat)
                            + (root.outputCharsetName().length > 0
                               ? " · " + root.outputCharsetName() : "")
                            + (root.page.hasResult ? " · " + root.page.outputCharCount + " "
                                                     + (i18n.locale, i18n.tr("textCodec.chars")) : "")
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }

            Label {
                Layout.fillWidth: true
                visible: root.page.warningText.length > 0
                text: root.page.warningText
                color: theme.accentTextColor
                font.pixelSize: 10
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                visible: root.page.outputTruncated && !root.page.outputBinary
                text: (i18n.locale, i18n.tr("textCodec.truncated").replace("%1", "65536"))
                color: theme.accentTextColor
                font.pixelSize: 10
                wrapMode: Text.Wrap
            }
        }
    }
}
