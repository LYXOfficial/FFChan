import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    spacing: 20

    // Default Output Naming Rule Card (Regex pattern + replacement, shared across single & batch)
    Card {
        id: namingCard
        Layout.fillWidth: true
        contentPadding: 18
        contentSpacing: 10

        property string namePattern: settings.get("output/name-regex", "(.+)")
        property string nameReplace: settings.get("output/name-replace", "\\1_out")
        readonly property bool patternValid: sysfetch.isValidRegex(namePattern)

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 2
                RowLayout {
                    spacing: 6
                    Label { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("settings.namingTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    HelpTip {
                        Layout.alignment: Qt.AlignVCenter
                        text: (i18n.locale, i18n.tr("settings.help.naming"))
                    }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.namingDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
            }
            PillButton {
                iconName: "undo"
                text: (i18n.locale, i18n.tr("common.reset"))
                verticalPadding: 4; horizontalPadding: 9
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
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("settings.namingPattern")); color: theme.mutedTextColor; font.pixelSize: 11 }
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
                Label { text: (i18n.locale, i18n.tr("settings.namingReplace")); color: theme.mutedTextColor; font.pixelSize: 11 }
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
            color: namingCard.patternValid ? theme.accentTextColor : "#E54D42"
            font.pixelSize: 11
            elide: Text.ElideRight
        }
    }

    // Multi-page / sequence numbering rule (shared by document page export, code-shot pagination and batch numbering)
    Card {
        id: indexedNamingCard
        Layout.fillWidth: true
        contentPadding: 18
        contentSpacing: 10

        property string indexPattern: settings.get("output/index-regex", "(.+)")
        property string indexReplace: settings.get("output/index-replace", "\\1_{n}")
        readonly property bool patternValid: sysfetch.isValidRegex(indexPattern)

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 2
                RowLayout {
                    spacing: 6
                    Label { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("settings.indexNamingTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                    HelpTip {
                        Layout.alignment: Qt.AlignVCenter
                        text: (i18n.locale, i18n.tr("settings.help.indexNaming"))
                    }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.indexNamingDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
            }
            PillButton {
                iconName: "undo"
                text: (i18n.locale, i18n.tr("common.reset"))
                verticalPadding: 4; horizontalPadding: 9
                onClicked: {
                    indexedNamingCard.indexPattern = "(.+)"
                    indexedNamingCard.indexReplace = "\\1_{n}"
                    indexPatternField.text = "(.+)"
                    indexReplaceField.text = "\\1_{n}"
                    settings.set("output/index-regex", "(.+)")
                    settings.set("output/index-replace", "\\1_{n}")
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("settings.indexPattern")); color: theme.mutedTextColor; font.pixelSize: 11 }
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
                Label { text: (i18n.locale, i18n.tr("settings.indexReplace")); color: theme.mutedTextColor; font.pixelSize: 11 }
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
            color: indexedNamingCard.patternValid ? theme.accentTextColor : "#E54D42"
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }
    }
}
