import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Custom multi-size ICO builder + JPEG/WebP/AVIF quality + export size fields.
ColumnLayout {
    required property var page
    // Widget handles consumed by the page's buildOptions()/syncExportSizeToCrop()
    // (they keep the same ids the page logic always used).
    readonly property var widthFieldItem: widthField
    readonly property var heightFieldItem: heightField
    readonly property var qualitySliderItem: qualitySlider

    Layout.fillWidth: true
    spacing: 14
    // Collapse the wrapper when ICO sizes, quality and export size are all
    // hidden so the outer tab spacing stays identical to the inline layout.
    visible: page.currentFormat() === "ico"
             || (page.currentFormat() !== "ico" && !page.batchMode)
             || ((["webp", "jpg", "jfif", "avif", "heic"].indexOf(page.currentFormat()) !== -1
                  && !(page.currentFormat() === "webp" && page.webpLossless))
                 || (page.currentFormat() === "jp2" && !page.jp2Lossless))

    // Custom Multi-Size ICO Builder
    ColumnLayout {
        visible: page.currentFormat() === "ico"
        Layout.fillWidth: true; spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("pictures.icoSizes")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.icoSizes")) }
        }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Repeater {
                model: page.icoSizesList
                delegate: PillButton {
                    text: modelData + "×" + modelData + " ×"
                    active: true; horizontalPadding: 10; verticalPadding: 4
                    onClicked: page.removeIcoSize(modelData)
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: 6
            AppTextField {
                id: customIcoField; Layout.fillWidth: true
                placeholderText: "16 ~ 256"
                validator: IntValidator { bottom: 16; top: 256 }
                onAccepted: { page.addIcoSize(text); text = "" }
            }
            PillButton { iconName: "plus"; text: (i18n.locale, i18n.tr("common.add")); onClicked: { page.addIcoSize(customIcoField.text); customIcoField.text = "" } }
        }
    }

    ColumnLayout {
        visible: (["webp", "jpg", "jfif", "avif", "heic"].indexOf(page.currentFormat()) !== -1 && !(page.currentFormat() === "webp" && page.webpLossless))
                 || (page.currentFormat() === "jp2" && !page.jp2Lossless)
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.quality")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: Math.round(qualitySlider.value) + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { id: qualitySlider; Layout.fillWidth: true; from: 10; to: 100; stepSize: 1; value: 88 }
    }

    ColumnLayout {
        visible: page.currentFormat() !== "ico" && !page.batchMode
        Layout.fillWidth: true; spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.resize")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Label {
                visible: page.userEditedExportSize
                text: "(" + (Math.abs(page.userScaleX - page.userScaleY) < 0.005
                             ? (Math.round(page.userScaleX * 100) + "%")
                             : (Math.round(page.userScaleX * 100) + "%×" + Math.round(page.userScaleY * 100) + "%")) + ")"
                color: theme.accentTextColor
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            Label { text: (i18n.locale, i18n.tr("pictures.keepAspect")); color: theme.mutedTextColor; font.pixelSize: 11 }
            AppSwitch {
                checked: page.keepAspect
                onToggled: {
                    page.keepAspect = checked
                    if (checked && page.userEditedExportSize) {
                        page.userScaleY = page.userScaleX
                        page.syncExportSizeToCrop()
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            AppTextField {
                id: widthField; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("pictures.placeholderWidth"))
                validator: IntValidator { bottom: 0; top: 16384 }
                onTextEdited: {
                    page.hasUnsavedChanges = true
                    const bw = page.effectiveBaseWidth()
                    const bh = page.effectiveBaseHeight()
                    const w = parseInt(text) || 0
                    if (w > 0 && bw > 0) {
                        page.userEditedExportSize = true
                        page.userScaleX = w / bw
                        if (page.keepAspect) {
                            page.userScaleY = page.userScaleX
                            heightField.text = bh > 0 ? String(Math.max(1, Math.round(bh * page.userScaleY))) : "0"
                        }
                    } else {
                        page.userEditedExportSize = false
                        page.userScaleX = 1.0
                        page.userScaleY = 1.0
                    }
                }
            }
            Label { text: "×"; color: theme.mutedTextColor }
            AppTextField {
                id: heightField; Layout.fillWidth: true; text: "0"; placeholderText: (i18n.locale, i18n.tr("pictures.placeholderHeight"))
                validator: IntValidator { bottom: 0; top: 16384 }
                onTextEdited: {
                    page.hasUnsavedChanges = true
                    const bw = page.effectiveBaseWidth()
                    const bh = page.effectiveBaseHeight()
                    const h = parseInt(text) || 0
                    if (h > 0 && bh > 0) {
                        page.userEditedExportSize = true
                        page.userScaleY = h / bh
                        if (page.keepAspect) {
                            page.userScaleX = page.userScaleY
                            widthField.text = bw > 0 ? String(Math.max(1, Math.round(bw * page.userScaleX))) : "0"
                        }
                    } else {
                        page.userEditedExportSize = false
                        page.userScaleX = 1.0
                        page.userScaleY = 1.0
                    }
                }
            }
        }
    }

}
