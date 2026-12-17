import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- TAB 0: FORMAT, ALPHA REPLACEMENT, RESIZE, SCALING ALGO, ICO ---
ColumnLayout {
    id: formatTab
    required property var page

    // Widget handles consumed by the page's buildOptions()/syncExportSizeToCrop()/
    // selectedScaleAlgoId() so the inspector owns those widgets.
    readonly property var widthFieldItem: icoBuilder.widthFieldItem
    readonly property var heightFieldItem: icoBuilder.heightFieldItem
    readonly property var qualitySliderItem: icoBuilder.qualitySliderItem
    readonly property var scaleAlgoBoxItem: scaleAlgoBox

    visible: page.inspectorTab === 0
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
    spacing: 14

    // Lossless image stream copy toggle (no pixel re-encoding; locks format, compression, scale & all edits)
    Card {
        visible: page.inputPath.length > 0
        Layout.fillWidth: true
        subtle: true
        contentPadding: 11
        contentSpacing: 6
        opacity: page.canLosslessCopyStream ? 1.0 : 0.48

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("pictures.losslessCopy"))
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: {
                    let msg = (i18n.locale, i18n.tr("pictures.help.losslessCopy"))
                    if (page.streamCopySupport.hasMismatch === true) {
                        msg += "\n\n" + (i18n.locale, i18n.tr("pictures.help.losslessCopyMismatch"))
                                            .replace("%1", page.streamCopySupport.mismatchExt || "")
                                            .replace("%2", page.streamCopySupport.mismatchMagic || "")
                    } else if (page.streamCopySupport.hasLivePhoto === true) {
                        msg += "\n\n" + (i18n.locale, i18n.tr("pictures.help.losslessCopyLivePhoto"))
                    }
                    return msg
                }
            }
            AppSwitch {
                enabled: page.canLosslessCopyStream
                checked: page.losslessCopyStream
                onToggled: page.losslessCopyStream = checked
            }
        }

        Label {
            visible: page.losslessCopyStream
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("pictures.losslessCopyActiveHint"))
            color: theme.accentTextColor
            font.pixelSize: 11
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 14
        enabled: !page.losslessCopyStream
        opacity: page.losslessCopyStream ? 0.42 : 1.0
        Behavior on opacity { NumberAnimation { duration: 150 } }

        PicturesFormatCard {
            id: formatCard
            page: formatTab.page
        }

        PicturesFormatDetailCards {
            page: formatTab.page
        }

        PicturesAlphaFillCard {
            page: formatTab.page
        }

        PicturesIcoBuilder {
            id: icoBuilder
            page: formatTab.page
        }

        // Batch Resize Strategy (Original / Percentage / Max Long Edge without upscaling)
        PicturesBatchResize {
            page: formatTab.page
        }

        ColumnLayout {
            Layout.fillWidth: true; spacing: 5
            RowLayout {
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("common.scaleAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("common.help.scaleAlgo")) }
            }
            AppComboBox { id: scaleAlgoBox; Layout.fillWidth: true; model: page.scaleAlgoOptions; textRole: "label" }
            Label {
                visible: page.inputPath.length > 0 && !page.previewSizeInfo.resized && page.currentFormat() !== "ico"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 11
                color: theme.mutedTextColor
                text: (i18n.locale, i18n.tr("common.scaleAlgoPreviewOnlyHint"))
            }
        }
    }
}
