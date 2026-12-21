import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Per-format detailed encoding cards (GIF/PNG/WebP/shared/JPG/AVIF/TIFF/TGA/JP2/EXR).
ColumnLayout {
    required property var page
    // Locale-dependent option tables (moved here with the cards that use them).
    readonly property var gifStatsOptions: [
        { id: "full", label: (i18n.locale, i18n.tr("pictures.gifStats.full")) },
        { id: "diff", label: (i18n.locale, i18n.tr("pictures.gifStats.diff")) },
        { id: "single", label: (i18n.locale, i18n.tr("pictures.gifStats.single")) }
    ]
    readonly property var gifDitherOptions: [
        { id: "bayer", label: (i18n.locale, i18n.tr("pictures.gifDither.bayer")) },
        { id: "floyd_steinberg", label: (i18n.locale, i18n.tr("pictures.gifDither.fs")) },
        { id: "sierra2_4a", label: (i18n.locale, i18n.tr("pictures.gifDither.sierra")) },
        { id: "heckbert", label: "Heckbert" },
        { id: "none", label: (i18n.locale, i18n.tr("pictures.gifDither.none")) }
    ]
    readonly property var pngColorOptions: [
        { id: "auto", label: (i18n.locale, i18n.tr("pictures.pngColor.auto")) },
        { id: "rgb24", label: (i18n.locale, i18n.tr("pictures.pngColor.rgb24")) },
        { id: "indexed8", label: (i18n.locale, i18n.tr("pictures.pngColor.indexed8")) }
    ]
    readonly property var jpgSubOptions: [
        { id: "420", label: (i18n.locale, i18n.tr("pictures.jpgSub.420")) },
        { id: "422", label: (i18n.locale, i18n.tr("pictures.jpgSub.422")) },
        { id: "444", label: (i18n.locale, i18n.tr("pictures.jpgSub.444")) }
    ]
    readonly property var tiffCompOptions: [
        { id: "deflate", label: (i18n.locale, i18n.tr("pictures.tiff.deflate")) },
        { id: "lzw", label: (i18n.locale, i18n.tr("pictures.tiff.lzw")) },
        { id: "packbits", label: "PackBits" },
        { id: "raw", label: (i18n.locale, i18n.tr("pictures.tiff.raw")) }
    ]
    readonly property var exrCompOptions: [
        { id: "zip1", label: (i18n.locale, i18n.tr("pictures.exr.zip1")) },
        { id: "piz", label: (i18n.locale, i18n.tr("pictures.exr.piz")) },
        { id: "rle", label: "RLE" },
        { id: "none", label: (i18n.locale, i18n.tr("pictures.exr.none")) }
    ]
    readonly property var heicPresetOptions: [
        { id: "fast", label: (i18n.locale, i18n.tr("pictures.heicPreset.fast")) },
        { id: "medium", label: (i18n.locale, i18n.tr("pictures.heicPreset.medium")) },
        { id: "slow", label: (i18n.locale, i18n.tr("pictures.heicPreset.slow")) },
        { id: "slower", label: (i18n.locale, i18n.tr("pictures.heicPreset.slower")) }
    ]

    Layout.fillWidth: true
    spacing: 14
    // A nested layout must not add an empty spacing slot when every card is
    // hidden (format without detailed options).
    visible: ["gif", "png", "webp", "jpg", "jfif", "avif", "heic", "tiff", "tga", "jp2", "exr"].indexOf(page.currentFormat()) !== -1

    // ==================== PER-FORMAT DETAILED PARAMETERS ====================

    // 1. GIF Detailed Color & Palette Card
    Card {
        visible: page.currentFormat() === "gif"
        Layout.fillWidth: true
        subtle: true; contentPadding: 11; contentSpacing: 9

        Label { text: (i18n.locale, i18n.tr("pictures.gifParams")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }

        ColumnLayout {
            visible: imageService.isAnimated && page.exportAnimated
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("pictures.gifPaletteMode")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifPalette")) }
            }
            AppComboBox {
                Layout.fillWidth: true; model: gifStatsOptions; textRole: "label"; currentIndex: 1
                onActivated: (idx) => { page.gifStatsMode = gifStatsOptions[idx].id; page.hasUnsavedChanges = true }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("pictures.gifMaxColors")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifColors")) }
                Item { Layout.fillWidth: true }
                Label { text: page.gifMaxColors + (i18n.locale, i18n.tr("pictures.colorsSuffix")); color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { Layout.fillWidth: true; from: 16; to: 256; stepSize: 16; value: page.gifMaxColors; onMoved: { page.gifMaxColors = Math.round(value); page.hasUnsavedChanges = true } }
        }

        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("pictures.gifDither")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifDither")) }
            }
            AppComboBox {
                Layout.fillWidth: true; model: gifDitherOptions; textRole: "label"; currentIndex: 0
                onActivated: (idx) => { page.gifDither = gifDitherOptions[idx].id; page.hasUnsavedChanges = true }
            }
        }

        ColumnLayout {
            visible: page.gifDither === "bayer"
            Layout.fillWidth: true; spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("pictures.gifBayerScale")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifBayer")) }
                Item { Layout.fillWidth: true }
                Label { text: page.gifBayerScale; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { Layout.fillWidth: true; from: 0; to: 5; stepSize: 1; value: page.gifBayerScale; onMoved: { page.gifBayerScale = Math.round(value); page.hasUnsavedChanges = true } }
        }

        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.gifReserveAlpha")); color: theme.textColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifTransparency")) }
            AppSwitch { checked: page.gifReserveTransparent; onToggled: { page.gifReserveTransparent = checked; page.hasUnsavedChanges = true } }
        }

        RowLayout {
            visible: imageService.isAnimated && page.exportAnimated
            Layout.fillWidth: true; spacing: 8
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.animLoop")); color: theme.mutedTextColor; font.pixelSize: 11 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifLoop")) }
            AppTextField {
                Layout.preferredWidth: 88; text: String(page.gifLoop)
                validator: IntValidator { bottom: 0; top: 999 }
                onEditingFinished: { page.gifLoop = parseInt(text) || 0; page.hasUnsavedChanges = true }
            }
        }
    }

    // 2. PNG Detailed Options
    Card {
        visible: page.currentFormat() === "png"
        Layout.fillWidth: true
        subtle: true; contentPadding: 11; contentSpacing: 9

        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("pictures.pngColorMode")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.pngColorMode")) }
            }
            AppComboBox {
                Layout.fillWidth: true; model: pngColorOptions; textRole: "label"; currentIndex: 0
                onActivated: (idx) => { page.pngColorMode = pngColorOptions[idx].id; page.hasUnsavedChanges = true }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("pictures.pngCompression")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.pngCompression")) }
                Item { Layout.fillWidth: true }
                Label { text: page.pngCompression; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { Layout.fillWidth: true; from: 0; to: 9; stepSize: 1; value: page.pngCompression; onMoved: { page.pngCompression = Math.round(value); page.hasUnsavedChanges = true } }
        }
    }

    // 3. WebP Detailed Options
    Card {
        visible: page.currentFormat() === "webp"
        Layout.fillWidth: true
        subtle: true; contentPadding: 11; contentSpacing: 9

        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.lossless")); color: theme.textColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.webpLossless")) }
            AppSwitch { checked: page.webpLossless; onToggled: { page.webpLossless = checked; page.hasUnsavedChanges = true } }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("pictures.webpMethod")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.webpEffort")) }
                Item { Layout.fillWidth: true }
                Label { text: page.webpMethod; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { Layout.fillWidth: true; from: 0; to: 6; stepSize: 1; value: page.webpMethod; onMoved: { page.webpMethod = Math.round(value); page.hasUnsavedChanges = true } }
        }
        RowLayout {
            visible: imageService.isAnimated && page.exportAnimated
            Layout.fillWidth: true; spacing: 8
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.animLoop")); color: theme.mutedTextColor; font.pixelSize: 11 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.gifLoop")) }
            AppTextField {
                Layout.preferredWidth: 88; text: String(page.gifLoop)
                validator: IntValidator { bottom: 0; top: 999 }
                onEditingFinished: { page.gifLoop = parseInt(text) || 0; page.hasUnsavedChanges = true }
            }
        }
    }

    // 4. JPG / JFIF Detailed Options
    Card {
        visible: page.currentFormat() === "jpg" || page.currentFormat() === "jfif"
        Layout.fillWidth: true
        subtle: true; contentPadding: 11; contentSpacing: 9

        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("pictures.jpgSubsampling")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.jpgSubsampling")) }
            }
            AppComboBox {
                Layout.fillWidth: true; model: jpgSubOptions; textRole: "label"; currentIndex: 0
                onActivated: (idx) => { page.jpgSubsampling = jpgSubOptions[idx].id; page.hasUnsavedChanges = true }
            }
        }
        RowLayout {
            visible: page.jpgSubsampling === "420"
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.jpgProgressive")); color: theme.textColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.jpgProgressive")) }
            AppSwitch { checked: page.jpgProgressive; onToggled: { page.jpgProgressive = checked; page.hasUnsavedChanges = true } }
        }
    }

    // 5. AVIF Detailed Options
    Card {
        visible: page.currentFormat() === "avif"
        Layout.fillWidth: true
        subtle: true; contentPadding: 11; contentSpacing: 9

        ColumnLayout {
            Layout.fillWidth: true; spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Label { text: (i18n.locale, i18n.tr("pictures.avifSpeed")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.avifSpeed")) }
                Item { Layout.fillWidth: true }
                Label { text: page.avifSpeed; color: theme.textColor; font.pixelSize: 11; font.weight: Font.DemiBold }
            }
            AppSlider { Layout.fillWidth: true; from: 0; to: 8; stepSize: 1; value: page.avifSpeed; onMoved: { page.avifSpeed = Math.round(value); page.hasUnsavedChanges = true } }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: 6
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.bitDepth")); color: theme.mutedTextColor; font.pixelSize: 11 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.avifBitDepth")) }
            PillButton { text: "8-bit"; active: page.avifBitDepth === 8; verticalPadding: 3; horizontalPadding: 9; onClicked: page.avifBitDepth = 8 }
            PillButton { text: "10-bit"; active: page.avifBitDepth === 10; verticalPadding: 3; horizontalPadding: 9; onClicked: page.avifBitDepth = 10 }
        }
    }

    // 5b. HEIC Detailed Options
    Card {
        visible: page.currentFormat() === "heic"
        Layout.fillWidth: true
        subtle: true; contentPadding: 11; contentSpacing: 9

        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("pictures.heicPreset")); color: theme.mutedTextColor; font.pixelSize: 11 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.heicPreset")) }
            }
            AppComboBox {
                Layout.fillWidth: true; model: heicPresetOptions; textRole: "label"
                currentIndex: Math.max(0, heicPresetOptions.findIndex(function(item) { return item.id === page.heicPreset }))
                onActivated: (idx) => { page.heicPreset = heicPresetOptions[idx].id; page.hasUnsavedChanges = true }
            }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: 6
            Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.bitDepth")); color: theme.mutedTextColor; font.pixelSize: 11 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.heicBitDepth")) }
            PillButton { text: "8-bit"; active: page.heicBitDepth === 8; verticalPadding: 3; horizontalPadding: 9; onClicked: { page.heicBitDepth = 8; page.hasUnsavedChanges = true } }
            PillButton { text: "10-bit"; active: page.heicBitDepth === 10; verticalPadding: 3; horizontalPadding: 9; onClicked: { page.heicBitDepth = 10; page.hasUnsavedChanges = true } }
        }
    }

    // 6. TIFF / TGA / JP2 / EXR Detailed Options
    ColumnLayout {
        visible: page.currentFormat() === "tiff"
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("pictures.compressionAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.tiffCompression")) }
        }
        AppComboBox {
            Layout.fillWidth: true; model: tiffCompOptions; textRole: "label"; currentIndex: 0
            onActivated: (idx) => { page.tiffCompression = tiffCompOptions[idx].id; page.hasUnsavedChanges = true }
        }
    }

    RowLayout {
        visible: page.currentFormat() === "tga"
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.tgaRle")); color: theme.textColor; font.pixelSize: 12 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.tgaRle")) }
        AppSwitch { checked: page.tgaRle; onToggled: { page.tgaRle = checked; page.hasUnsavedChanges = true } }
    }

    RowLayout {
        visible: page.currentFormat() === "jp2"
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.lossless")); color: theme.textColor; font.pixelSize: 12 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.jp2Lossless")) }
        AppSwitch { checked: page.jp2Lossless; onToggled: { page.jp2Lossless = checked; page.hasUnsavedChanges = true } }
    }

    ColumnLayout {
        visible: page.currentFormat() === "exr"
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("pictures.compressionAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.exrCompression")) }
        }
        AppComboBox {
            Layout.fillWidth: true; model: exrCompOptions; textRole: "label"; currentIndex: 0
            onActivated: (idx) => { page.exrCompression = exrCompOptions[idx].id; page.hasUnsavedChanges = true }
        }
    }

}
