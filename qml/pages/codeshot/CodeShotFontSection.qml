import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Font family, CJK fallback font, font size and padding.
ColumnLayout {
    id: codeShotFontSection
    required property var page
    spacing: 13

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6

        Label {
            text: (i18n.locale, i18n.tr("codeShot.font"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: page.fontFamily
                font.family: page.fontFamily
                color: theme.textColor
                font.pixelSize: 12
                elide: Text.ElideRight
            }

            PillButton {
                iconName: "font"
                text: (i18n.locale, i18n.tr("codeShot.chooseFont"))
                horizontalPadding: 10
                verticalPadding: 4
                onClicked: codeFontPicker.openWithFont(page.fontFamily)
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
                text: (i18n.locale, i18n.tr("codeShot.fallbackFont"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("codeShot.help.fallbackFont"))
            }

            Item { Layout.fillWidth: true }

            AppSwitch {
                id: fallbackFontSwitch
                objectName: "fallbackFontSwitch"
                checked: page.fallbackFontFamily !== "none"
                onToggled: {
                    page.fallbackFontFamily = checked
                            ? (page.fallbackFontFamily === "none"
                               ? "" : page.fallbackFontFamily)
                            : "none"
                    page.requestPreview()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: page.fallbackFontFamily !== "none"

            Label {
                Layout.fillWidth: true
                readonly property string previewFamily: {
                    if (page.fallbackFontFamily !== "" && page.fallbackFontFamily !== "none")
                        return page.fallbackFontFamily
                    return page.resolvedFallbackFont
                }
                text: {
                    const _locale = i18n.locale
                    if (page.fallbackFontFamily === "") {
                        const resolved = page.resolvedFallbackFont
                        return resolved.length > 0
                                ? (i18n.locale, i18n.tr("codeShot.fallbackFont.auto")) + " · " + resolved
                                : (i18n.locale, i18n.tr("codeShot.fallbackFont.auto"))
                    }
                    return page.fallbackFontFamily
                }
                font.family: previewFamily.length > 0 ? previewFamily : Qt.application.font.family
                color: theme.textColor
                font.pixelSize: 12
                elide: Text.ElideRight
            }

            PillButton {
                text: (i18n.locale, i18n.tr("codeShot.fallbackFont.choose"))
                horizontalPadding: 10
                verticalPadding: 4
                onClicked: codeFallbackFontPicker.openWithFont(
                               page.fallbackFontFamily !== ""
                               && page.fallbackFontFamily !== "none"
                               ? page.fallbackFontFamily
                               : "")
            }

            PillButton {
                visible: page.fallbackFontFamily !== ""
                text: (i18n.locale, i18n.tr("codeShot.fallbackFont.auto"))
                horizontalPadding: 10
                verticalPadding: 4
                onClicked: {
                    page.fallbackFontFamily = ""
                    page.requestPreview()
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4

        RowLayout {
            Layout.fillWidth: true

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("codeShot.fontSize"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            Label {
                text: page.fontSize + " px"
                color: theme.accentTextColor
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }

        AppSlider {
            id: fontSizeSlider
            Layout.fillWidth: true
            from: 10
            to: 40
            stepSize: 1
            value: page.fontSize
            onValueChanged: {
                page.fontSize = Math.round(value)
                page.requestPreview()
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4

        RowLayout {
            Layout.fillWidth: true

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("codeShot.padding"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            Label {
                text: page.padding + " px"
                color: theme.accentTextColor
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }

        AppSlider {
            id: paddingSlider
            Layout.fillWidth: true
            from: 8
            to: 72
            stepSize: 1
            value: page.padding
            onValueChanged: {
                page.padding = Math.round(value)
                page.requestPreview()
            }
        }
    }

    // Shared FontPicker component (searchable, previews the family, keeps
    // recent fonts in settings) replaces the old plain font combo.
    FontPicker {
        id: codeFontPicker
        objectName: "codeFontPicker"
        fontCategory: "mono"
        allowAuto: true
        autoLabel: (i18n.locale, i18n.tr("codeShot.fallbackFont.auto")) + " · " + codeShot.defaultFontFamily()
        onFontSelected: (family) => {
            page.fontFamily = family.length > 0 ? family : codeShot.defaultFontFamily()
            page.requestPreview()
        }
    }

    FontPicker {
        id: codeFallbackFontPicker
        objectName: "codeFallbackFontPicker"
        fontCategory: "fallback"
        allowAuto: true
        autoLabel: {
            const _locale = i18n.locale
            return page.resolvedFallbackFont.length > 0
                    ? i18n.tr("codeShot.fallbackFont.auto") + " · " + page.resolvedFallbackFont
                    : i18n.tr("codeShot.fallbackFont.auto")
        }
        onFontSelected: (family) => {
            page.fallbackFontFamily = family
            page.requestPreview()
        }
    }
}
