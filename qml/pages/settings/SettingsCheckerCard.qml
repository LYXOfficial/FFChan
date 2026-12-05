import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

SettingsCard {
    id: card

    required property var picker
    signal resetRequested()

    title: (i18n.locale, i18n.tr("settings.checkerboard"))
    description: (i18n.locale, i18n.tr("settings.checkerboardDesc"))
    helpText: (i18n.locale, i18n.tr("settings.help.checkerboard"))

    actions: [
        SettingsButton {
            iconName: "undo"
            text: (i18n.locale, i18n.tr("settings.checkerReset"))
            onClicked: card.resetRequested()
        }
    ]

    component CheckerPreview: Rectangle {
        id: preview
        required property color baseColor
        required property color altColor
        Layout.preferredWidth: 108
        Layout.preferredHeight: 34
        color: "transparent"
        border.width: 1
        border.color: theme.borderColor
        clip: true

        Canvas {
            id: gridCanvas
            anchors.fill: parent
            anchors.margins: 1
            property color c1: preview.baseColor
            property color c2: preview.altColor
            onC1Changed: requestPaint()
            onC2Changed: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                if (!ctx || width <= 0 || height <= 0)
                    return
                const step = 8
                ctx.save()
                ctx.fillStyle = c1.toString()
                ctx.fillRect(0, 0, width, height)
                ctx.fillStyle = c2.toString()
                for (let y = 0; y < height; y += step) {
                    const rowOdd = Math.floor(y / step) % 2
                    for (let x = rowOdd ? step : 0; x < width; x += step * 2) {
                        ctx.fillRect(x, y, step, step)
                    }
                }
                ctx.restore()
            }
        }
    }

    component ColorSwatch: Rectangle {
        id: swatch
        required property string target
        required property color value
        signal picked(string target)

        Layout.preferredWidth: 34
        Layout.preferredHeight: 34
        radius: 9
        color: swatch.value
        border.width: 1
        border.color: theme.borderColor

        HoverHandler { cursorShape: Qt.PointingHandCursor }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: swatch.picked(swatch.target)
        }
    }

    SettingsRow {
        title: (i18n.locale, i18n.tr("settings.checkerLight"))

        RowLayout {
            spacing: 8

            ColorSwatch {
                target: "light-base"
                value: settings.checkerLightBase
                onPicked: (target) => {
                    card.picker.target = target
                    card.picker.openWithColor(settings.checkerLightBase)
                }
            }
            ColorSwatch {
                target: "light-alt"
                value: settings.checkerLightAlt
                onPicked: (target) => {
                    card.picker.target = target
                    card.picker.openWithColor(settings.checkerLightAlt)
                }
            }
            CheckerPreview {
                baseColor: settings.checkerLightBase
                altColor: settings.checkerLightAlt
            }
        }
    }

    SettingsRow {
        title: (i18n.locale, i18n.tr("settings.checkerDark"))

        RowLayout {
            spacing: 8

            ColorSwatch {
                target: "dark-base"
                value: settings.checkerDarkBase
                onPicked: (target) => {
                    card.picker.target = target
                    card.picker.openWithColor(settings.checkerDarkBase)
                }
            }
            ColorSwatch {
                target: "dark-alt"
                value: settings.checkerDarkAlt
                onPicked: (target) => {
                    card.picker.target = target
                    card.picker.openWithColor(settings.checkerDarkAlt)
                }
            }
            CheckerPreview {
                baseColor: settings.checkerDarkBase
                altColor: settings.checkerDarkAlt
            }
        }
    }
}
