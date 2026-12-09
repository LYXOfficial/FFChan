import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    id: cardRoot
    property var page: null

    // One place applies a DPI value: the export value and the field text must
    // never disagree, and the preset pills below highlight from page.renderDpi
    // only — so a custom value deselects them immediately.
    function applyDpi(v) {
        const clamped = Math.max(36, Math.min(1200, v))
        page.renderDpi = clamped
        dpiField.text = String(clamped)
        page.markParamsDirty()
    }

    // Export presets used only by this card (moved out of the page shell).
    readonly property var dpiPresets: [100, 150, 200, 300, 450, 600]
    readonly property var gridPresets: [
        { c: 1, r: 0, label: "1×N" },
        { c: 2, r: 0, label: "2×N" },
        { c: 3, r: 0, label: "3×N" },
        { c: 2, r: 2, label: "2×2" },
        { c: 3, r: 3, label: "3×3" }
    ]
    readonly property var paperPresets: [
        { id: "auto", key: "docs.stitchPaperAuto", wMm: 0, hMm: 0 },
        { id: "a4", label: "A4", wMm: 210.0, hMm: 297.0 },
        { id: "a3", label: "A3", wMm: 297.0, hMm: 420.0 },
        { id: "a5", label: "A5", wMm: 148.0, hMm: 210.0 },
        { id: "b5", label: "B5", wMm: 176.0, hMm: 250.0 },
        { id: "letter", label: "Letter", wMm: 215.9, hMm: 279.4 }
    ]
    readonly property string selectedPaperDimText: {
        for (let i = 0; i < paperPresets.length; i++) {
            const p = paperPresets[i]
            if (p.id === page.stitchPaper && p.wMm > 0) {
                const land = page.stitchOrientation === "landscape"
                const wMm = land ? p.hMm : p.wMm
                const hMm = land ? p.wMm : p.hMm
                const wPx = Math.max(1, Math.round(wMm / 25.4 * page.renderDpi))
                const hPx = Math.max(1, Math.round(hMm / 25.4 * page.renderDpi))
                return wMm + "×" + hMm + " mm · " + wPx + "×" + hPx + " px"
            }
        }
        return ""
    }
    readonly property var orientPresets: [
        { id: "auto", key: "docs.stitchOrientAuto" },
        { id: "portrait", key: "docs.stitchOrientPortrait" },
        { id: "landscape", key: "docs.stitchOrientLandscape" }
    ]
    spacing: 12

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        Label {
            text: (i18n.locale, i18n.tr("docs.imageMode"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.help.imageMode"))
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PillButton {
                Layout.fillWidth: true
                iconName: "arrows-alt-v"
                text: (i18n.locale, i18n.tr("docs.longImage"))
                active: page.stitchLongImage
                verticalPadding: 6
                onClicked: { page.stitchLongImage = true; page.markParamsDirty() }
            }
            PillButton {
                Layout.fillWidth: true
                iconName: "copy"
                text: (i18n.locale, i18n.tr("docs.perPage"))
                active: !page.stitchLongImage
                verticalPadding: 6
                onClicked: { page.stitchLongImage = false; page.markParamsDirty() }
            }
        }
    }

    // Grid Stitching Layout (C x R, shown in stitched long-image mode)
    ColumnLayout {
        visible: page.stitchLongImage
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.stitchGrid"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.help.stitchGrid"))
            }
            Item { Layout.fillWidth: true }
            AppTextField {
                Layout.preferredWidth: 46
                text: String(page.stitchCols)
                horizontalAlignment: Text.AlignHCenter
                validator: IntValidator { bottom: 1; top: 10 }
                onEditingFinished: {
                    const v = parseInt(text)
                    if (!isNaN(v)) { page.stitchCols = Math.max(1, Math.min(10, v)); page.markParamsDirty() }
                    else text = String(page.stitchCols)
                }
            }
            Label {
                text: "×"
                color: theme.mutedTextColor
                font.pixelSize: 13
            }
            AppTextField {
                Layout.preferredWidth: 46
                text: page.stitchRows > 0 ? String(page.stitchRows) : ""
                placeholderText: "N"
                horizontalAlignment: Text.AlignHCenter
                validator: IntValidator { bottom: 0; top: 50 }
                onEditingFinished: {
                    if (text.trim().length === 0) {
                        page.stitchRows = 0
                        page.markParamsDirty()
                        return
                    }
                    const v = parseInt(text)
                    if (!isNaN(v)) { page.stitchRows = Math.max(0, Math.min(50, v)); page.markParamsDirty() }
                    else text = page.stitchRows > 0 ? String(page.stitchRows) : ""
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: gridPresets
                delegate: PillButton {
                    text: modelData.label
                    active: page.stitchCols === modelData.c && page.stitchRows === modelData.r
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: {
                        page.stitchCols = modelData.c
                        page.stitchRows = modelData.r
                        page.markParamsDirty()
                    }
                }
            }
        }
    }

    // Standard Paper Alignment + Orientation Auto-Fit
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.stitchPaper"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.help.stitchPaper"))
            }
            Item { Layout.fillWidth: true }
            Label {
                visible: cardRoot.selectedPaperDimText.length > 0
                text: cardRoot.selectedPaperDimText
                color: theme.mutedTextColor
                font.pixelSize: 11
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: paperPresets
                delegate: PillButton {
                    text: modelData.key ? (i18n.locale, i18n.tr(modelData.key)) : modelData.label
                    active: page.stitchPaper === modelData.id
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: { page.stitchPaper = modelData.id; page.markParamsDirty() }
                    HoverHandler { id: paperPillHover }
                    HelpToolTip {
                        visible: modelData.wMm > 0 && paperPillHover.hovered
                        text: modelData.label + " · " + modelData.wMm + "×" + modelData.hMm + " mm"
                    }
                }
            }
        }
        RowLayout {
            visible: page.stitchPaper !== "auto"
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.stitchOrientation"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            Item { Layout.fillWidth: true }
            Repeater {
                model: orientPresets
                delegate: PillButton {
                    text: (i18n.locale, i18n.tr(modelData.key))
                    active: page.stitchOrientation === modelData.id
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: { page.stitchOrientation = modelData.id; page.markParamsDirty() }
                }
            }
        }
    }

    // Outer Margin & Inner Gap (SpinBoxes)
    RowLayout {
        visible: page.stitchLongImage || page.stitchPaper !== "auto"
        Layout.fillWidth: true
        spacing: 10
        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.minimumWidth: 0
            spacing: 4
            Label {
                text: (i18n.locale, i18n.tr("docs.stitchMargin"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            AppSpinBox {
                compact: true
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                from: 0
                to: 400
                stepSize: 1
                suffix: "px"
                value: page.stitchMargin
                onValueModified: (v) => { page.stitchMargin = v; page.markParamsDirty() }
            }
        }
        ColumnLayout {
            visible: page.stitchLongImage
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.minimumWidth: 0
            spacing: 4
            Label {
                text: (i18n.locale, i18n.tr("docs.stitchGap"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            AppSpinBox {
                compact: true
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                from: 0
                to: 400
                stepSize: 1
                suffix: "px"
                value: page.stitchGap
                onValueModified: (v) => { page.stitchGap = v; page.markParamsDirty() }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                text: (i18n.locale, i18n.tr("docs.renderDpi"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.help.renderDpi"))
            }
            Item { Layout.fillWidth: true }
            AppTextField {
                id: dpiField
                Layout.preferredWidth: 74
                text: String(page.renderDpi)
                horizontalAlignment: Text.AlignHCenter
                // 36–1200: low DPIs are legitimate (small files); the presets
                // above 100 are the common cases.
                validator: IntValidator { bottom: 36; top: 1200 }
                // Commit while typing so the old preset stops being highlighted
                // as soon as a custom value is typed, not only on Enter/blur.
                onTextChanged: {
                    if (!activeFocus) return
                    const v = parseInt(text)
                    if (!isNaN(v) && v >= 36 && v <= 1200) {
                        page.renderDpi = v
                        page.markParamsDirty()
                    }
                }
                onEditingFinished: {
                    const v = parseInt(text)
                    if (isNaN(v)) text = String(page.renderDpi)
                    else cardRoot.applyDpi(v)
                }
            }
            Label {
                text: "DPI"
                color: theme.mutedTextColor
                font.pixelSize: 11
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: dpiPresets
                delegate: PillButton {
                    text: modelData + " DPI"
                    active: page.renderDpi === modelData
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: cardRoot.applyDpi(modelData)
                }
            }
        }
    }
}
