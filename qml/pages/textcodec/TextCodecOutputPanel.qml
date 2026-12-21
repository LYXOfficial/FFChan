import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// lint:allow-long-file: output toolbar, format options, error banner, view stack, and status bar read as one panel
Rectangle {
    id: root

    required property var page

    radius: 14
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor
    clip: true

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
                Layout.fillWidth: true
                Layout.minimumWidth: 96
                Layout.preferredWidth: 158
                Layout.maximumWidth: 158
                leftWidth: 190
                rightWidth: 210
                currentId: root.page.targetFormat
                currentLabel: root.page.formatCatalog.nameFor(root.page.targetFormat)
                groups: root.page.allowUnicodeNotations
                        ? root.page.formatCatalog.targetGroups
                        : root.page.formatCatalog.targetNonUnicodeGroups
                onSelected: (id) => root.page.targetFormat = id
            }

            Rectangle {
                visible: root.page.mode === "convert"
                Layout.preferredHeight: 22
                Layout.preferredWidth: outKindLabel.implicitWidth + 12
                radius: 6
                color: theme.subtleColor
                border.width: 1
                border.color: theme.borderColor

                Label {
                    id: outKindLabel
                    anchors.centerIn: parent
                    text: root.page.outputIsBytes
                          ? (i18n.locale, i18n.tr("textCodec.kind.bytes"))
                          : (i18n.locale, i18n.tr("textCodec.kind.text"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
            }

            Item { Layout.fillWidth: true }

            PillButton {
                visible: root.page.mode === "convert"
                enabled: root.page.hasResult && !root.page.outputBinary
                iconName: "copy"
                text: (i18n.locale, i18n.tr("textCodec.copy"))
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 9
                onClicked: root.page.copyOutput()
            }

            PillButton {
                visible: root.page.mode === "convert"
                enabled: root.page.canSwap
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

            CharsetMenu {
                visible: !root.page.outputBinary
                Layout.preferredWidth: 118
                Layout.preferredHeight: 30
                catalog: root.page.formatCatalog
                allowAuto: false
                currentId: root.page.saveCharset
                onSelected: (id) => root.page.saveCharset = id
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

            Item { Layout.fillWidth: true }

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

        Rectangle {
            visible: root.page.statusIsError && root.page.statusText.length > 0
            Layout.fillWidth: true
            implicitHeight: errorBannerRow.implicitHeight + 16
            radius: 8
            color: Qt.rgba(0.85, 0.32, 0.31, 0.12)
            border.width: 1
            border.color: "#D9534F"

            RowLayout {
                id: errorBannerRow
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 8
                anchors.bottomMargin: 8
                spacing: 8

                FaIcon {
                    name: "info-circle"
                    size: 13
                    color: "#D9534F"
                }

                Label {
                    Layout.fillWidth: true
                    text: root.page.statusText
                    color: "#D9534F"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                }
            }
        }

        StackLayout {
            id: outputStack
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.page.mode === "hash" ? 1 : 0

            transform: Translate {
                id: modeSlideTx
                y: 0
            }

            ParallelAnimation {
                id: modeEnterAnim
                NumberAnimation {
                    target: modeSlideTx
                    property: "y"
                    from: 18
                    to: 0
                    duration: 220
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: [0.1, 0.9, 0.2, 1.0, 1.0, 1.0]
                }
                NumberAnimation {
                    target: outputStack
                    property: "opacity"
                    from: 0.0
                    to: 1.0
                    duration: 180
                    easing.type: Easing.OutCubic
                }
            }

            Connections {
                target: root.page
                function onModeChanged() {
                    modeEnterAnim.stop()
                    outputStack.opacity = 0.0
                    modeSlideTx.y = 18
                    modeEnterAnim.restart()
                }
            }

            Flickable {
                id: outputScroll
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentHeight > height || contentWidth > width

                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                    width: 8
                }
                ScrollBar.horizontal: ScrollBar {
                    policy: root.page.outputBinary ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                    height: 8
                }

                TextArea.flickable: TextArea {
                    id: outputArea
                    text: root.page.outputBinary ? root.page.outputPreview : root.page.outputText
                    onTextChanged: repaintTimer.restart()
                    onVisibleChanged: if (visible) repaintTimer.restart()
                    Timer {
                        id: repaintTimer
                        interval: 50
                        onTriggered: {
                            // Nudge cursor/selection after Flickable polish to work around
                            // Qt 6.12 QQuickTextEdit skipping SG text-node repaints on large
                            // wrapped blocks; preserve scroll offset when returning to view.
                            if (!outputArea.visible || outputArea.length <= 0)
                                return
                            const cx = outputScroll.contentX
                            const cy = outputScroll.contentY
                            const selStart = outputArea.selectionStart
                            const selEnd = outputArea.selectionEnd
                            if (selStart !== selEnd) {
                                outputArea.select(selStart, selStart)
                                outputArea.select(selStart, selEnd)
                            } else {
                                const pos = outputArea.cursorPosition
                                outputArea.cursorPosition = pos === 0 ? 1 : 0
                                outputArea.cursorPosition = pos
                            }
                            outputScroll.contentX = cx
                            outputScroll.contentY = cy
                        }
                    }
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
                    text: {
                        if (root.page.outputBinary) {
                            return (i18n.locale, i18n.tr("textCodec.binaryOutputHint"))
                                    .replace("%1", root.page.formatCatalog.formatBytes(root.page.outputByteCount))
                        }
                        const name = root.page.formatCatalog.nameFor(root.page.targetFormat)
                        if (!root.page.hasResult)
                            return name
                        return name + " · " + root.page.outputCharCount + " "
                                + (i18n.locale, i18n.tr("textCodec.chars"))
                                + " · " + root.page.formatCatalog.formatBytes(root.page.saveByteCount)
                                + " · " + (i18n.locale, i18n.tr("textCodec.saveWillWriteText"))
                                    .replace("%1", root.page.formatCatalog.charsetName(root.page.saveCharset))
                    }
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
