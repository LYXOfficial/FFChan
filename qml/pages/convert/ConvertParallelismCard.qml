import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Parallelism & CPU resource limits (threads, priority, tiles, slices).
Card {
    required property var page
    readonly property bool encodingVideo: {
        const vc = page.selectedVideoCodecId()
        return vc !== "none" && vc !== "copy" && !ffmpeg.isAudioOnlyContainer(page.currentContainer())
    }
    visible: encodingVideo
    Layout.fillWidth: true
    subtle: true
    contentPadding: 10; contentSpacing: 8

    Label {
        text: (i18n.locale, i18n.tr("convert.parallelTitle"))
        color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.threadLimit")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.threads")) }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                AppSpinBox {
                    id: threadLimitSpin
                    objectName: "threadLimitSpin"
                    Layout.fillWidth: true
                    value: page.threadLimitVal
                    from: 0
                    to: Math.max(1, ffmpeg.cpuCoreCount())
                    stepSize: 1
                    onValueModified: (v) => page.threadLimitVal = v
                }
                Label {
                    text: (i18n.locale, i18n.tr("convert.threadAutoHint"))
                    color: theme.mutedTextColor
                    font.pixelSize: 9
                    Layout.alignment: Qt.AlignVCenter
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.cpuPriority")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.priority")) }
            }
            AppComboBox {
                Layout.fillWidth: true
                model: page.cpuPriorityOptions
                textRole: "label"
                onActivated: (idx) => {
                    if (idx >= 0 && idx < model.length) page.cpuPriorityMode = model[idx].id
                }
            }
        }
    }

    // VP9 / VP8 / libaom-av1 Row-MT
    RowLayout {
        visible: page.videoCap.parallelMode === "tile_rowmt"
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.rowMt")); color: theme.textColor; font.pixelSize: 11 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.rowMt")) }
        AppSwitch {
            checked: page.encRowMt
            onToggled: page.encRowMt = checked
        }
    }

    // VP9 / VP8 / libaom-av1 / SVT-AV1 Tile Columns & Rows
    RowLayout {
        visible: page.videoCap.parallelMode === "tile_rowmt" || page.videoCap.parallelMode === "svt_tile"
        Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.tileCols")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.tileCols")) }
            }
            AppComboBox {
                Layout.fillWidth: true
                model: ["auto",
                        (i18n.locale, i18n.tr("convert.tileCols.1")),
                        (i18n.locale, i18n.tr("convert.tileCols.2")),
                        (i18n.locale, i18n.tr("convert.tileCols.3")),
                        (i18n.locale, i18n.tr("convert.tileCols.4"))]
                onActivated: (idx) => page.encTileCols = idx
            }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.tileRows")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.tileRows")) }
            }
            AppComboBox {
                Layout.fillWidth: true
                model: ["auto",
                        (i18n.locale, i18n.tr("convert.tileRows.1")),
                        (i18n.locale, i18n.tr("convert.tileRows.2"))]
                onActivated: (idx) => page.encTileRows = idx
            }
        }
    }

    // librav1e Tiles
    RowLayout {
        visible: page.videoCap.parallelMode === "rav1e_tiles"
        Layout.fillWidth: true; spacing: 8
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.rav1eTiles")); color: theme.mutedTextColor; font.pixelSize: 11 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.rav1eTiles")) }
        AppComboBox {
            Layout.preferredWidth: 120
            model: [
                { label: "auto", val: 0 }, { label: "2", val: 2 },
                { label: "4", val: 4 }, { label: "8", val: 8 }, { label: "16", val: 16 }
            ]
            textRole: "label"
            onActivated: (idx) => page.encRav1eTiles = model[idx].val
        }
    }

    // FFV1 Slices
    RowLayout {
        visible: page.videoCap.parallelMode === "ffv1_slices"
        Layout.fillWidth: true; spacing: 8
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.ffv1Slices")); color: theme.mutedTextColor; font.pixelSize: 11 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.ffv1Slices")) }
        AppComboBox {
            Layout.preferredWidth: 120
            model: [
                { label: "auto", val: 0 }, { label: "4", val: 4 }, { label: "6", val: 6 },
                { label: "9", val: 9 }, { label: "12", val: 12 }, { label: "16", val: 16 },
                { label: "24", val: 24 }, { label: "30", val: 30 }
            ]
            textRole: "label"
            onActivated: (idx) => page.encFfv1Slices = model[idx].val
        }
    }

    Component.onCompleted: page.threadLimitSpin = threadLimitSpin
}
