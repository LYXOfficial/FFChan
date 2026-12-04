import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Card {
    required property var accentColors
    required property var colorPicker

    contentPadding: 0
    contentSpacing: 0

    // Theme Mode Cards
    ColumnLayout {
        Layout.fillWidth: true
        Layout.margins: 18
        spacing: 12

        Label {
            text: (i18n.locale, i18n.tr("wizard.theme.mode"))
            color: theme.textColor
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Repeater {
                model: [
                    { id: "auto", icon: "adjust" },
                    { id: "light", icon: "sun" },
                    { id: "dark", icon: "moon" }
                ]

                delegate: Rectangle {
                    id: modeTile
                    Layout.fillWidth: true
                    Layout.preferredHeight: 64
                    radius: 12
                    readonly property bool selected: theme.mode === modelData.id

                    color: selected
                           ? theme.accentSoftColor
                           : tileHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                    border.width: selected ? 2 : 1
                    border.color: selected ? theme.accentTextColor : theme.borderColor

                    Behavior on color { ColorAnimation { duration: 120 } }

                    HoverHandler {
                        id: tileHover
                        cursorShape: Qt.PointingHandCursor
                    }

                    TapHandler {
                        onTapped: settings.set("theme/mode", modelData.id)
                    }

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 6

                        FaIcon {
                            Layout.alignment: Qt.AlignHCenter
                            name: modelData.icon
                            size: 16
                            color: modeTile.selected ? theme.accentTextColor : theme.mutedTextColor
                        }

                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: (i18n.locale, i18n.tr("wizard.theme.mode." + modelData.id))
                            color: modeTile.selected ? theme.textColor : theme.mutedTextColor
                            font.pixelSize: 12
                            font.weight: modeTile.selected ? Font.DemiBold : Font.Medium
                        }
                    }
                }
            }
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    // Accent Color Swatches
    RowLayout {
        Layout.fillWidth: true
        Layout.margins: 18
        spacing: 12

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Label {
                text: (i18n.locale, i18n.tr("wizard.theme.color"))
                color: theme.textColor
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }
            Label {
                text: theme.color.toString().toUpperCase()
                color: theme.mutedTextColor
                font.family: "monospace"
                font.pixelSize: 11
            }
        }

        RowLayout {
            spacing: 8

            Repeater {
                model: {
                    const sys = sysfetch.getSystemThemeColor().toString().toLowerCase()
                    return [sys].concat(accentColors.filter(c => c !== sys))
                }
                delegate: Rectangle {
                    readonly property bool selected: theme.color.toString().toLowerCase() === modelData
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: 13
                    color: modelData
                    border.width: selected ? 2 : 1
                    border.color: selected ? theme.textColor : theme.borderColor

                    FaIcon {
                        visible: parent.selected
                        anchors.centerIn: parent
                        name: "check"
                        size: 11
                        color: theme.onAccentColor
                    }
                        FaIcon { visible: index === 0 && !parent.selected; anchors.centerIn: parent; name: "desktop"; size: 11; color: theme.onAccentColor }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: settings.set("theme/color", modelData)
                    }
                }
            }

            PillButton {
                iconName: "palette"
                text: (i18n.locale, i18n.tr("common.customColor"))
                verticalPadding: 4
                horizontalPadding: 10
                onClicked: colorPicker.openWithColor(theme.color)
            }
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    // Language Row
    RowLayout {
        Layout.fillWidth: true
        Layout.margins: 18
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("wizard.language"))
            color: theme.textColor
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }

        AppComboBox {
            Layout.preferredWidth: 190
            model: {
                let arr = []
                for (let i = 0; i < i18n.availableLocales.length; i++) {
                    const loc = i18n.availableLocales[i]
                    arr.push((i18n.locale, i18n.tr("language." + loc)) + " (" + loc + ")")
                }
                return arr
            }
            currentIndex: Math.max(0, i18n.availableLocales.indexOf(i18n.locale))
            onActivated: (index) => settings.set("language", i18n.availableLocales[index])
        }
    }
}
