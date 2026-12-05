import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

ColumnLayout {
    required property var page

    spacing: 14

    Label { text: (i18n.locale, i18n.tr("wizard.welcome")); color: theme.textColor; font.pixelSize: 18; font.weight: Font.Bold }
    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("wizard.intro")); color: theme.mutedTextColor; font.pixelSize: 13 }

    Item { Layout.preferredHeight: 6 }

    Label { text: (i18n.locale, i18n.tr("wizard.language")); color: theme.mutedTextColor; font.pixelSize: 12 }
    AppComboBox {
        Layout.fillWidth: true
        model: {
            let arr = []
            for (let i = 0; i < i18n.availableLocales.length; i++) {
                const loc = i18n.availableLocales[i]
                arr.push((i18n.locale, i18n.tr("language." + loc)) + " · " + loc)
            }
            return arr
        }
        currentIndex: Math.max(0, i18n.availableLocales.indexOf(i18n.locale))
        onActivated: (idx) => settings.set("language", i18n.availableLocales[idx])
    }

    Item { Layout.fillHeight: true }
}
