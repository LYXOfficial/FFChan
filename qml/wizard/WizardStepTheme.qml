import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

ColumnLayout {
    required property var page

    spacing: 14

    Label { text: (i18n.locale, i18n.tr("wizard.theme")); color: theme.textColor; font.pixelSize: 18; font.weight: Font.Bold }

    Label { text: (i18n.locale, i18n.tr("wizard.theme.mode")); color: theme.mutedTextColor; font.pixelSize: 12 }
    RowLayout {
        Layout.fillWidth: true; spacing: 10
        Repeater {
            model: [
                { id: "auto", icon: "adjust" },
                { id: "light", icon: "sun" },
                { id: "dark", icon: "moon" }
            ]
            delegate: Rectangle {
                id: modeTile
                Layout.fillWidth: true
                Layout.preferredHeight: 60
                radius: 12
                readonly property bool selected: theme.mode === modelData.id
                color: selected ? theme.accentSoftColor : tileHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                border.width: selected ? 2 : 1
                border.color: selected ? theme.accentTextColor : theme.borderColor
                HoverHandler { id: tileHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: settings.set("theme/mode", modelData.id) }
                ColumnLayout {
                    anchors.centerIn: parent; spacing: 6
                    FaIcon { Layout.alignment: Qt.AlignHCenter; name: modelData.icon; size: 16; color: modeTile.selected ? theme.accentTextColor : theme.mutedTextColor }
                    Label { Layout.alignment: Qt.AlignHCenter; text: (i18n.locale, i18n.tr("wizard.theme.mode." + modelData.id)); color: modeTile.selected ? theme.textColor : theme.mutedTextColor; font.pixelSize: 12 }
                }
            }
        }
    }

    Label { text: (i18n.locale, i18n.tr("wizard.theme.color")); color: theme.mutedTextColor; font.pixelSize: 12 }
    Flow {
        Layout.fillWidth: true; spacing: 8
        Repeater {
            model: {
                const sys = sysfetch.getSystemThemeColor().toString().toLowerCase()
                return [sys].concat(page.accentColors.filter(c => c !== sys))
            }
            delegate: Rectangle {
                readonly property bool selected: theme.color.toString().toLowerCase() === modelData
                readonly property color iconContrast: theme.contrastOn(modelData)
                width: 28; height: 28; radius: 14
                color: modelData
                border.width: selected ? 2 : 1
                border.color: selected ? theme.textColor : theme.borderColor
                scale: swatchMouse.pressed ? 0.88 : (swatchMouse.containsMouse ? 1.12 : 1.0)
                Behavior on border.color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
                Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                FaIcon { visible: parent.selected; anchors.centerIn: parent; name: "check"; size: 11; color: parent.iconContrast }
                FaIcon { visible: index === 0 && !parent.selected; anchors.centerIn: parent; name: "desktop"; size: 11; color: parent.iconContrast }
                MouseArea {
                    id: swatchMouse
                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: settings.set("theme/color", modelData)
                }
            }
        }
    }

    Item { Layout.fillHeight: true }
}
