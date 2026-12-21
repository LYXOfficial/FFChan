import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

SettingsCard {
    id: card

    required property var accentColors
    required property var colorPicker

    title: (i18n.locale, i18n.tr("settings.appearanceTitle"))
    description: (i18n.locale, i18n.tr("settings.appearanceDesc"))

    SettingsStack {
        title: (i18n.locale, i18n.tr("wizard.theme.mode"))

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
                    radius: 10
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

    SettingsRow {
        title: (i18n.locale, i18n.tr("wizard.theme.color"))
        description: theme.color.toString().toUpperCase()

        RowLayout {
            spacing: 8

            Repeater {
                model: {
                    const sys = sysfetch.getSystemThemeColor().toString().toLowerCase()
                    return [sys].concat(card.accentColors.filter(c => c !== sys))
                }

                delegate: Rectangle {
                    readonly property bool selected: theme.color.toString().toLowerCase() === modelData
                    readonly property color iconContrast: theme.contrastOn(modelData)
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: 13
                    color: modelData
                    border.width: selected ? 2 : 1
                    border.color: selected ? theme.textColor : theme.borderColor
                    scale: swatchMouse.pressed ? 0.88 : (swatchMouse.containsMouse ? 1.12 : 1.0)

                    Behavior on border.color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
                    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

                    FaIcon {
                        visible: parent.selected
                        anchors.centerIn: parent
                        name: "check"
                        size: 11
                        color: parent.iconContrast
                    }

                    FaIcon {
                        visible: index === 0 && !parent.selected
                        anchors.centerIn: parent
                        name: "desktop"
                        size: 11
                        color: parent.iconContrast
                    }

                    MouseArea {
                        id: swatchMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: settings.set("theme/color", modelData)
                    }
                }
            }

            SettingsButton {
                iconName: "palette"
                text: (i18n.locale, i18n.tr("common.customColor"))
                onClicked: card.colorPicker.openWithColor(theme.color)
            }
        }
    }

    SettingsRow {
        title: (i18n.locale, i18n.tr("wizard.language"))
        controlWidth: 220

        AppComboBox {
            Layout.fillWidth: true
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
