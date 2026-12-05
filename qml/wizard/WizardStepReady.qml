import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

ColumnLayout {

    spacing: 12

    Item { Layout.fillHeight: true }
    FaIcon { Layout.alignment: Qt.AlignHCenter; name: "check-circle"; size: 42; color: "#2EB872" }
    Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("wizard.finish")); color: theme.textColor; font.pixelSize: 20; font.weight: Font.Bold }
    Label { Layout.alignment: Qt.AlignHCenter; horizontalAlignment: Text.AlignHCenter; text: (i18n.locale, i18n.tr("wizard.finish.hint")); color: theme.mutedTextColor; font.pixelSize: 13 }
    Item { Layout.fillHeight: true }
}
