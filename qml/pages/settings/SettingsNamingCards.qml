import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"
import "SettingsPalette.js" as SettingsPalette

// Output naming and destination in one card: the single-file rename rule, the
// batch sequence rule and where the exported files land by default.
ColumnLayout {
    Layout.fillWidth: true
    spacing: 12

    SettingsCard {
        id: outputCard

        title: (i18n.locale, i18n.tr("settings.outputCardTitle"))
        description: (i18n.locale, i18n.tr("settings.outputCardDesc"))

        property string namePattern: settings.get("output/name-regex", "(.+)")
        property string nameReplace: settings.get("output/name-replace", "\\1_out")
        property string indexPattern: settings.get("output/index-regex", "(.+)")
        property string indexReplace: settings.get("output/index-replace", "\\1_{n}")
        property string location: settings.get("output/location", "")
        readonly property bool nameValid: sysfetch.isValidRegex(namePattern)
        readonly property bool indexValid: sysfetch.isValidRegex(indexPattern)

        // Windows paths are shown with backslashes; the app stores them with
        // forward slashes, so only the hint is converted.
        function nativePath(p) {
            return Qt.platform.os === "windows" ? String(p).replace(/\//g, "\\") : String(p)
        }

        // Platform-shaped sample path for the "source → target" hint.
        readonly property string sampleSource: Qt.platform.os === "windows"
                                               ? "C:\\Users\\user\\test.mp4"
                                               : (Qt.platform.os === "osx"
                                                  ? "/Users/user/test.mp4"
                                                  : "/home/user/test.mp4")
        readonly property string sampleTarget: {
            // Reading these properties is what makes the hint re-evaluate: the
            // sysfetch calls below are plain function calls, not bindings.
            void outputCard.location
            void outputCard.namePattern
            void outputCard.nameReplace
            // Explicit arguments: reading the saved settings here made the
            // hint show the *previous* value, because the handler updates the
            // property before it writes the setting.
            const dir = sysfetch.previewOutputDir(outputCard.sampleSource, outputCard.location)
            const stem = sysfetch.formatOutputStem("test", outputCard.namePattern, outputCard.nameReplace)
            const sep = dir.length > 0 && dir.endsWith("/") ? "" : "/"
            return outputCard.nativePath(dir + sep + stem + ".mp4")
        }

        function resetAll() {
            outputCard.namePattern = "(.+)"
            outputCard.nameReplace = "\\1_out"
            outputCard.indexPattern = "(.+)"
            outputCard.indexReplace = "\\1_{n}"
            outputCard.location = ""
            namePatternField.text = "(.+)"
            nameReplaceField.text = "\\1_out"
            indexPatternField.text = "(.+)"
            indexReplaceField.text = "\\1_{n}"
            locationField.text = ""
            settings.set("output/name-regex", "(.+)")
            settings.set("output/name-replace", "\\1_out")
            settings.set("output/index-regex", "(.+)")
            settings.set("output/index-replace", "\\1_{n}")
            settings.set("output/location", "")
        }

        actions: [
            SettingsButton {
                iconName: "undo"
                text: (i18n.locale, i18n.tr("common.reset"))
                onClicked: outputCard.resetAll()
            }
        ]

        // --- single file rename rule -------------------------------------
        SettingsStack {
            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("settings.namingTitle"))
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }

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
                        text: outputCard.namePattern
                        placeholderText: "(.+)"
                        onTextEdited: {
                            outputCard.namePattern = text
                            if (sysfetch.isValidRegex(text))
                                settings.set("output/name-regex", text)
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
                        text: outputCard.nameReplace
                        placeholderText: "\\1_out"
                        onTextEdited: {
                            outputCard.nameReplace = text
                            settings.set("output/name-replace", text)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: outputCard.nameValid
                      ? ((i18n.locale, i18n.tr("settings.namingPreview")) + ": clip → "
                         + sysfetch.formatOutputStem("clip", outputCard.namePattern, outputCard.nameReplace) + ".mp4")
                      : (i18n.locale, i18n.tr("settings.namingInvalid"))
                color: outputCard.nameValid ? theme.accentTextColor : SettingsPalette.danger(theme.dark)
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        // --- batch sequence rule -----------------------------------------
        SettingsStack {
            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("settings.indexNamingTitle"))
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }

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
                        text: outputCard.indexPattern
                        placeholderText: "(.+)"
                        onTextEdited: {
                            outputCard.indexPattern = text
                            if (sysfetch.isValidRegex(text))
                                settings.set("output/index-regex", text)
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
                        text: outputCard.indexReplace
                        placeholderText: "\\1_{n}"
                        onTextEdited: {
                            outputCard.indexReplace = text
                            settings.set("output/index-replace", text)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: outputCard.indexValid
                      ? ((i18n.locale, i18n.tr("settings.indexPreview")) + ": clip → "
                         + sysfetch.previewIndexedStem("clip", 1) + ".png / "
                         + sysfetch.previewIndexedStem("clip", 2) + ".png")
                      : (i18n.locale, i18n.tr("settings.namingInvalid"))
                color: outputCard.indexValid ? theme.accentTextColor : SettingsPalette.danger(theme.dark)
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        // --- default export location -------------------------------------
        // The explanation lives in the little question mark next to the label;
        // SettingsRow renders it as the help tooltip.
        SettingsRow {
            helpText: (i18n.locale, i18n.tr("settings.outputLocationHelp"))
            title: (i18n.locale, i18n.tr("settings.outputLocationTitle"))

            AppTextField {
                id: locationField
                Layout.preferredWidth: 240
                text: outputCard.location
                placeholderText: (i18n.locale, i18n.tr("settings.outputLocationPlaceholder"))
                onTextEdited: {
                    outputCard.location = text
                    settings.set("output/location", text)
                }
            }
            PillButton {
                iconName: "folder-open"
                text: (i18n.locale, i18n.tr("settings.outputLocationPick"))
                verticalPadding: 4
                horizontalPadding: 10
                onClicked: {
                    const picked = sysfetch.openFolder("",
                        (i18n.locale, i18n.tr("settings.outputLocationPick")),
                        sysfetch.picturesDir())
                    if (picked && picked.length > 0) {
                        locationField.text = picked
                        outputCard.location = picked
                        settings.set("output/location", picked)
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 6
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("settings.outputLocationResolved")) + " "
                  + outputCard.sampleSource + " → " + outputCard.sampleTarget
            color: theme.accentTextColor
            font.pixelSize: 11
            elide: Text.ElideMiddle
        }
    }
}
