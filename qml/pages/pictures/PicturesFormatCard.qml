import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Output format picker, the >144 MP quarter-turn shortcuts and the animated-image frame controls.
ColumnLayout {
    required property var page
    Layout.fillWidth: true
    spacing: 14

    ColumnLayout {
        Layout.fillWidth: true; spacing: 6
        Label { text: (i18n.locale, i18n.tr("pictures.outputFormat")); color: theme.mutedTextColor; font.pixelSize: 12 }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Repeater {
                model: page.formatModel
                delegate: PillButton {
                    text: modelData.toUpperCase()
                    active: page.formatIndex === index
                    horizontalPadding: 10; verticalPadding: 4
                    onClicked: { page.formatIndex = index; page.updateOutputSuggestion() }
                }
            }
        }
    }

    // Quick ±90° / 180° Rotate & Flip for >144 MP sources
    Card {
        visible: page.largeImageMode
        Layout.fillWidth: true
        subtle: true; contentPadding: 11; contentSpacing: 8

        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.largeMode.rotateTitle")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
            Item { Layout.fillWidth: true }
            Label {
                visible: page.effectiveWholeRotateDeg() !== 0
                text: Math.round(page.effectiveWholeRotateDeg()) + "°"
                color: theme.accentTextColor; font.pixelSize: 11; font.weight: Font.DemiBold
            }
        }

        Flow {
            Layout.fillWidth: true; spacing: 6
            PillButton { iconName: "undo"; text: "-90°"; horizontalPadding: 10; verticalPadding: 5; onClicked: page.stepQuarterRotation(-90) }
            PillButton { iconName: "redo"; text: "+90°"; horizontalPadding: 10; verticalPadding: 5; onClicked: page.stepQuarterRotation(90) }
            PillButton { text: "180°"; active: Math.abs(page.effectiveWholeRotateDeg()) === 180; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.rotateDeg = Math.abs(page.effectiveWholeRotateDeg()) === 180 ? 0 : 180; page.schedulePreview(true) } }
            PillButton { iconName: "arrows-alt-h"; text: (i18n.locale, i18n.tr("pictures.flipH")); active: page.flipH; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.flipH = !page.flipH; page.schedulePreview(true) } }
            PillButton { iconName: "arrows-alt-v"; text: (i18n.locale, i18n.tr("pictures.flipV")); active: page.flipV; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.flipV = !page.flipV; page.schedulePreview(true) } }
        }
    }

    // Animated Image Mode & Frame Picker (shown whenever source is multi-frame GIF/WebP!)
    Card {
        visible: imageService.isAnimated
        Layout.fillWidth: true
        subtle: true
        contentPadding: 11; contentSpacing: 9

        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.animControl")); color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
            Item { Layout.fillWidth: true }
            Label {
                text: (imageService.currentFrame + 1) + " / " + imageService.frameCount
                color: theme.accentTextColor; font.family: "monospace"; font.pixelSize: 11; font.weight: Font.DemiBold
            }
        }

        // Static vs Animated choice for dual-capable formats (GIF / WebP)
        RowLayout {
            visible: page.supportsAnimatedFormat()
            Layout.fillWidth: true; spacing: 6
            PillButton {
                Layout.fillWidth: true
                iconName: "film"
                text: (i18n.locale, i18n.tr("pictures.exportAnimated"))
                active: page.exportAnimated
                verticalPadding: 5
                onClicked: { page.exportAnimated = true; page.hasUnsavedChanges = true }
            }
            PillButton {
                Layout.fillWidth: true
                iconName: "image"
                text: (i18n.locale, i18n.tr("pictures.exportStaticFrame"))
                active: !page.exportAnimated
                verticalPadding: 5
                onClicked: {
                    page.exportAnimated = false
                    imageService.setAnimPlaying(false)
                    page.hasUnsavedChanges = true
                }
            }
        }

        // Frame playback & exact frame scrubber
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            PillButton {
                horizontalPadding: 9; verticalPadding: 4
                iconName: imageService.animPlaying ? "pause" : "play"
                onClicked: imageService.setAnimPlaying(!imageService.animPlaying)
            }
            AppSlider {
                Layout.fillWidth: true
                from: 0; to: Math.max(1, imageService.frameCount - 1); stepSize: 1
                value: imageService.currentFrame
                onMoved: imageService.setCurrentFrame(Math.round(value))
            }
        }

        Label {
            visible: !page.supportsAnimatedFormat() || !page.exportAnimated
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("pictures.staticFrameHint")) + " #" + (imageService.currentFrame + 1)
            color: theme.mutedTextColor; font.pixelSize: 11
        }

        PillButton {
            visible: sysfetch.fileExtension(page.inputPath) === "gif"
            Layout.fillWidth: true
            iconName: "video"
            text: (i18n.locale, i18n.tr("pictures.convertToVideo"))
            verticalPadding: 5
            onClicked: page.convertToVideo(page.inputPath)
        }
    }

}
