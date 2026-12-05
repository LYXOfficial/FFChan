import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Mixing: master volume, 5-band EQ, reverb and dynamics.
ColumnLayout {
    required property var page
    id: mixTabCol
    visible: page.inspectorTab === 2
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; spacing: 12

    readonly property bool encodingAudio: page.selectedAudioCodecId() !== "none" && page.selectedAudioCodecId() !== "copy"

    Rectangle {
        visible: !mixTabCol.encodingAudio
        Layout.fillWidth: true
        implicitHeight: mixWarnLbl.implicitHeight + 16
        radius: 10
        color: Qt.rgba(0.95, 0.65, 0.15, 0.14)
        border.width: 1; border.color: Qt.rgba(0.95, 0.65, 0.15, 0.40)
        Label {
            id: mixWarnLbl
            anchors.fill: parent; anchors.margins: 8
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("mix.needEncodeHint"))
            color: theme.textColor; font.pixelSize: 11
        }
    }

    // 1. Master Volume & 5-Band Equalizer
    Card {
        Layout.fillWidth: true
        enabled: mixTabCol.encodingAudio
        opacity: enabled ? 1.0 : 0.55
        subtle: true
        contentPadding: 12; contentSpacing: 8

        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("convert.eqTitle")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.eq")) }
            Item { Layout.fillWidth: true }
            PillButton {
                text: (i18n.locale, i18n.tr("common.reset"))
                verticalPadding: 3; horizontalPadding: 8
                onClicked: { page.eqBands = [0, 0, 0, 0, 0]; volumeSlider.value = 0 }
            }
        }

        Flow {
            Layout.fillWidth: true; spacing: 5
            Repeater {
                model: page.eqPresets
                delegate: PillButton {
                    text: modelData.label
                    verticalPadding: 3; horizontalPadding: 8
                    onClicked: { page.eqBands = modelData.bands.slice(); page.hasUnsavedChanges = true }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true; spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("convert.volumeGain")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.volume")) }
                Item { Layout.fillWidth: true }
                Label { text: page.masterVolumeMuted ? "−∞ dB" : ((volumeSlider.value > 0 ? "+" : "") + (Math.round(volumeSlider.value * 2) / 2).toFixed(1) + " dB"); color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { id: volumeSlider; Layout.fillWidth: true; from: -60; to: 20; stepSize: 0.5; value: 0; onMoved: { page.hasUnsavedChanges = true; page.scheduleMixUpdate() } }
        }

        Repeater {
            model: 5
            delegate: RowLayout {
                Layout.fillWidth: true; spacing: 8
                Label { Layout.preferredWidth: 40; text: page.eqLabels[index]; color: theme.mutedTextColor; font.pixelSize: 11 }
                AppSlider {
                    Layout.fillWidth: true; from: -12; to: 12; stepSize: 0.5
                    value: page.eqBands[index]
                    onMoved: page.setEqBand(index, value)
                }
                Label {
                    Layout.preferredWidth: 40; horizontalAlignment: Text.AlignRight
                    text: (page.eqBands[index] > 0 ? "+" : "") + page.eqBands[index].toFixed(1)
                    color: theme.textColor; font.pixelSize: 11; font.family: "monospace"
                }
            }
        }
    }

    // 2. Simple Reverb (简易混响)
    Card {
        Layout.fillWidth: true
        enabled: mixTabCol.encodingAudio
        opacity: enabled ? 1.0 : 0.55
        subtle: true
        contentPadding: 12; contentSpacing: 9

        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("mix.reverbTitle")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.reverb")) }
            Item { Layout.fillWidth: true }
            PillButton {
                visible: page.reverbPreset !== "none"
                text: (i18n.locale, i18n.tr("common.reset"))
                verticalPadding: 3; horizontalPadding: 8
                onClicked: { page.reverbPreset = "none"; page.reverbWet = 35; page.reverbDelayMs = 60; page.reverbDecay = 0.40 }
            }
        }

        Flow {
            Layout.fillWidth: true; spacing: 6
            Repeater {
                model: page.reverbPresets
                delegate: PillButton {
                    text: modelData.label
                    active: page.reverbPreset === modelData.id
                    verticalPadding: 4; horizontalPadding: 9
                    onClicked: { page.reverbPreset = modelData.id; page.hasUnsavedChanges = true }
                }
            }
        }

        ColumnLayout {
            visible: page.reverbPreset !== "none"
            Layout.fillWidth: true; spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("mix.reverbWet")); color: theme.mutedTextColor; font.pixelSize: 11 }
                Item { Layout.fillWidth: true }
                Label { text: page.reverbWet + "%"; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { Layout.fillWidth: true; from: 5; to: 100; stepSize: 1; value: page.reverbWet; onMoved: { page.reverbWet = Math.round(value); page.hasUnsavedChanges = true } }
        }

        ColumnLayout {
            visible: page.reverbPreset === "custom"
            Layout.fillWidth: true; spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("mix.reverbDelay")); color: theme.mutedTextColor; font.pixelSize: 11 }
                Item { Layout.fillWidth: true }
                Label { text: page.reverbDelayMs + " ms"; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { Layout.fillWidth: true; from: 15; to: 250; stepSize: 5; value: page.reverbDelayMs; onMoved: { page.reverbDelayMs = Math.round(value); page.hasUnsavedChanges = true } }
        }

        ColumnLayout {
            visible: page.reverbPreset === "custom"
            Layout.fillWidth: true; spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("mix.reverbDecay")); color: theme.mutedTextColor; font.pixelSize: 11 }
                Item { Layout.fillWidth: true }
                Label { text: Math.round(page.reverbDecay * 100) + "%"; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { Layout.fillWidth: true; from: 0.05; to: 0.85; stepSize: 0.05; value: page.reverbDecay; onMoved: { page.reverbDecay = Math.round(value * 20) / 20; page.hasUnsavedChanges = true } }
        }
    }

    // 3. Dynamics (压缩器 / 限制器 / 响度标准化)
    Card {
        Layout.fillWidth: true
        enabled: mixTabCol.encodingAudio
        opacity: enabled ? 1.0 : 0.55
        subtle: true
        contentPadding: 12; contentSpacing: 10

        Label { text: (i18n.locale, i18n.tr("mix.dynamicsTitle")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }

        // Compressor
        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("mix.compressor")); color: theme.textColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.compressor")) }
            AppSwitch { checked: page.compEnabled; onToggled: { page.compEnabled = checked; page.hasUnsavedChanges = true } }
        }

        ColumnLayout {
            visible: page.compEnabled
            Layout.fillWidth: true; spacing: 6

            ColumnLayout {
                Layout.fillWidth: true; spacing: 2
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: (i18n.locale, i18n.tr("mix.threshold")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    Item { Layout.fillWidth: true }
                    Label { text: page.compThresholdDb.toFixed(0) + " dB"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
                }
                AppSlider { Layout.fillWidth: true; from: -40; to: 0; stepSize: 1; value: page.compThresholdDb; onMoved: { page.compThresholdDb = Math.round(value); page.hasUnsavedChanges = true } }
            }

            ColumnLayout {
                Layout.fillWidth: true; spacing: 2
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: (i18n.locale, i18n.tr("mix.ratio")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    Item { Layout.fillWidth: true }
                    Label { text: page.compRatio.toFixed(1) + ":1"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
                }
                AppSlider { Layout.fillWidth: true; from: 1.5; to: 20; stepSize: 0.5; value: page.compRatio; onMoved: { page.compRatio = Math.round(value * 2) / 2; page.hasUnsavedChanges = true } }
            }

            RowLayout {
                Layout.fillWidth: true; spacing: 8
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 2
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: (i18n.locale, i18n.tr("mix.attack")); color: theme.mutedTextColor; font.pixelSize: 11 }
                        Item { Layout.fillWidth: true }
                        Label { text: page.compAttackMs + "ms"; color: theme.textColor; font.pixelSize: 10; font.family: "monospace" }
                    }
                    AppSlider { Layout.fillWidth: true; from: 5; to: 100; stepSize: 5; value: page.compAttackMs; onMoved: { page.compAttackMs = Math.round(value); page.hasUnsavedChanges = true } }
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 2
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: (i18n.locale, i18n.tr("mix.release")); color: theme.mutedTextColor; font.pixelSize: 11 }
                        Item { Layout.fillWidth: true }
                        Label { text: page.compReleaseMs + "ms"; color: theme.textColor; font.pixelSize: 10; font.family: "monospace" }
                    }
                    AppSlider { Layout.fillWidth: true; from: 50; to: 500; stepSize: 25; value: page.compReleaseMs; onMoved: { page.compReleaseMs = Math.round(value); page.hasUnsavedChanges = true } }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true; spacing: 2
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: (i18n.locale, i18n.tr("mix.makeup")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    Item { Layout.fillWidth: true }
                    Label { text: "+" + page.compMakeupDb.toFixed(1) + " dB"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
                }
                AppSlider { Layout.fillWidth: true; from: 0; to: 18; stepSize: 0.5; value: page.compMakeupDb; onMoved: { page.compMakeupDb = Math.round(value * 2) / 2; page.hasUnsavedChanges = true } }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        // Limiter
        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("mix.limiter")); color: theme.textColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.limiter")) }
            AppSwitch { checked: page.limiterEnabled; onToggled: { page.limiterEnabled = checked; page.hasUnsavedChanges = true } }
        }

        ColumnLayout {
            visible: page.limiterEnabled
            Layout.fillWidth: true; spacing: 2
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("mix.ceiling")); color: theme.mutedTextColor; font.pixelSize: 11 }
                Item { Layout.fillWidth: true }
                Label { text: page.limiterCeilingDb.toFixed(1) + " dB"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
            }
            AppSlider { Layout.fillWidth: true; from: -12; to: 0; stepSize: 0.5; value: page.limiterCeilingDb; onMoved: { page.limiterCeilingDb = Math.round(value * 2) / 2; page.hasUnsavedChanges = true } }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        // Loudness Normalization
        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("mix.loudnorm")); color: theme.textColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.loudnorm")) }
            AppSwitch { checked: page.loudnormEnabled; onToggled: { page.loudnormEnabled = checked; page.hasUnsavedChanges = true } }
        }

        ColumnLayout {
            visible: page.loudnormEnabled
            Layout.fillWidth: true; spacing: 2
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("mix.targetLufs")); color: theme.mutedTextColor; font.pixelSize: 11 }
                Item { Layout.fillWidth: true }
                Label { text: page.loudnormI.toFixed(1) + " LUFS"; color: theme.textColor; font.pixelSize: 11; font.family: "monospace" }
            }
            AppSlider { Layout.fillWidth: true; from: -24; to: -9; stepSize: 0.5; value: page.loudnormI; onMoved: { page.loudnormI = Math.round(value * 2) / 2; page.hasUnsavedChanges = true } }
        }
    }

    Component.onCompleted: page.volumeSlider = volumeSlider
}
