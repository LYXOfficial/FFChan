import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"
import "SettingsPalette.js" as SettingsPalette

ColumnLayout {
    Layout.fillWidth: true
    spacing: 12

    // Single-file / batch output name rule.
    SettingsCard {
        id: namingCard

        title: (i18n.locale, i18n.tr("settings.namingTitle"))
        description: (i18n.locale, i18n.tr("settings.namingDesc"))
        helpText: (i18n.locale, i18n.tr("settings.help.naming"))

        property string namePattern: settings.get("output/name-regex", "(.+)")
        property string nameReplace: settings.get("output/name-replace", "\\1_out")
        readonly property bool patternValid: sysfetch.isValidRegex(namePattern)

        actions: [
            SettingsButton {
                iconName: "undo"
                text: (i18n.locale, i18n.tr("common.reset"))
                onClicked: {
                    namingCard.namePattern = "(.+)"
                    namingCard.nameReplace = "\\1_out"
                    // TextField text is a binding until the user edits it, so
                    // reset must push the defaults back into both fields.
                    namePatternField.text = "(.+)"
                    nameReplaceField.text = "\\1_out"
                    settings.set("output/name-regex", "(.+)")
                    settings.set("output/name-replace", "\\1_out")
                }
            }
        ]

        SettingsStack {
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 4

                    Label {
                        text: (i18n.locale, i18n.tr("settings.namingPattern"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                    }
                    AppTextField {
                        id: namePatternField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: namingCard.namePattern
                        placeholderText: "(.+)"
                        onTextEdited: {
                            namingCard.namePattern = text
                            if (sysfetch.isValidRegex(text)) settings.set("output/name-regex", text)
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 4

                    Label {
                        text: (i18n.locale, i18n.tr("settings.namingReplace"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                    }
                    AppTextField {
                        id: nameReplaceField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: namingCard.nameReplace
                        placeholderText: "\\1_out"
                        onTextEdited: {
                            namingCard.nameReplace = text
                            settings.set("output/name-replace", text)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: namingCard.patternValid
                      ? ((i18n.locale, i18n.tr("settings.namingPreview")) + ": sample_01 → "
                         + sysfetch.formatOutputStem("sample_01", namingCard.namePattern, namingCard.nameReplace) + ".mp4")
                      : (i18n.locale, i18n.tr("settings.namingInvalid"))
                color: namingCard.patternValid
                       ? theme.accentTextColor
                       : SettingsPalette.danger(theme.dark)
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }
    }

    // Multi-page / sequence numbering rule (document pages, code-shot paging, batches).
    SettingsCard {
        id: indexedNamingCard

        title: (i18n.locale, i18n.tr("settings.indexNamingTitle"))
        description: (i18n.locale, i18n.tr("settings.indexNamingDesc"))
        helpText: (i18n.locale, i18n.tr("settings.help.indexNaming"))

        property string indexPattern: settings.get("output/index-regex", "(.+)")
        property string indexReplace: settings.get("output/index-replace", "\\1_{n}")
        readonly property bool patternValid: sysfetch.isValidRegex(indexPattern)

        actions: [
            SettingsButton {
                iconName: "undo"
                text: (i18n.locale, i18n.tr("common.reset"))
                onClicked: {
                    indexedNamingCard.indexPattern = "(.+)"
                    indexedNamingCard.indexReplace = "\\1_{n}"
                    indexPatternField.text = "(.+)"
                    indexReplaceField.text = "\\1_{n}"
                    settings.set("output/index-regex", "(.+)")
                    settings.set("output/index-replace", "\\1_{n}")
                }
            }
        ]

        SettingsStack {
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 4

                    Label {
                        text: (i18n.locale, i18n.tr("settings.indexPattern"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                    }
                    AppTextField {
                        id: indexPatternField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: indexedNamingCard.indexPattern
                        placeholderText: "(.+)"
                        onTextEdited: {
                            indexedNamingCard.indexPattern = text
                            if (sysfetch.isValidRegex(text)) settings.set("output/index-regex", text)
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    spacing: 4

                    Label {
                        text: (i18n.locale, i18n.tr("settings.indexReplace"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                    }
                    AppTextField {
                        id: indexReplaceField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: indexedNamingCard.indexReplace
                        placeholderText: "\\1_{n}"
                        onTextEdited: {
                            indexedNamingCard.indexReplace = text
                            settings.set("output/index-replace", text)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: indexedNamingCard.patternValid
                      ? ((i18n.locale, i18n.tr("settings.indexPreview")) + ": sample → "
                         + sysfetch.previewIndexedStem("sample", 1) + ".png / "
                         + sysfetch.previewIndexedStem("sample", 2) + ".png")
                      : (i18n.locale, i18n.tr("settings.indexInvalid"))
                color: indexedNamingCard.patternValid
                       ? theme.accentTextColor
                       : SettingsPalette.danger(theme.dark)
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }
    }
}
