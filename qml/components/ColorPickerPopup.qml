import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: picker

    property color currentColor: "#f5b1c3"
    property real hue: 0.0       // 0..1
    property real sat: 0.5       // 0..1
    property real val: 0.9       // 0..1

    signal colorAccepted(color chosenColor)

    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: 310
    padding: 16

    readonly property var quickSwatches: [
        "#f5b1c3", "#39c5bb", "#5c6bc0", "#26a69a",
        "#ff9800", "#ef5350", "#ab47bc", "#ffffff", "#000000"
    ]

    function openWithColor(c) {
        const col = Qt.color(c)
        hue = col.hsvHue >= 0 ? col.hsvHue : 0
        sat = col.hsvSaturation
        val = col.hsvValue
        syncColorFromHsv()
        open()
    }

    function syncColorFromHsv() {
        currentColor = Qt.hsva(hue, sat, val, 1.0)
        hexField.text = currentColor.toString().toUpperCase()
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.94; to: 1.0; duration: 180; easing.type: Easing.OutBack }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110; easing.type: Easing.InQuad }
    }

    background: Rectangle {
        radius: 16
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.dark ? 0.55 : 0.28)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Label {
                text: (i18n.locale, i18n.tr("common.pickColor"))
                color: theme.textColor
                font.pixelSize: 15
                font.weight: Font.Bold
            }
            Item { Layout.fillWidth: true }
            Rectangle {
                Layout.preferredWidth: 32; Layout.preferredHeight: 22; radius: 6
                color: picker.currentColor
                border.width: 1; border.color: theme.borderColor
            }
        }

        // 2D Saturation / Value Square
        Rectangle {
            id: svBox
            Layout.fillWidth: true
            Layout.preferredHeight: 156
            radius: 10
            clip: true
            color: Qt.hsva(picker.hue, 1.0, 1.0, 1.0)
            border.width: 1
            border.color: theme.borderColor

            // White horizontal gradient (saturation)
            Rectangle {
                anchors.fill: parent
                radius: 10
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: "#FFFFFFFF" }
                    GradientStop { position: 1.0; color: "#00FFFFFF" }
                }
            }

            // Black vertical gradient (value)
            Rectangle {
                anchors.fill: parent
                radius: 10
                gradient: Gradient {
                    orientation: Gradient.Vertical
                    GradientStop { position: 0.0; color: "#00000000" }
                    GradientStop { position: 1.0; color: "#FF000000" }
                }
            }

            // Selection thumb
            Rectangle {
                x: picker.sat * svBox.width - width / 2
                y: (1.0 - picker.val) * svBox.height - height / 2
                width: 14; height: 14; radius: 7
                color: picker.currentColor
                border.width: 2; border.color: "#FFFFFF"
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.CrossCursor
                function updateSV(mx, my) {
                    picker.sat = Math.max(0, Math.min(1, mx / width))
                    picker.val = Math.max(0, Math.min(1, 1.0 - my / height))
                    picker.syncColorFromHsv()
                }
                onPressed: (m) => updateSV(m.x, m.y)
                onPositionChanged: (m) => { if (pressed) updateSV(m.x, m.y) }
            }
        }

        // Hue Rainbow Slider
        Rectangle {
            id: hueBar
            Layout.fillWidth: true
            Layout.preferredHeight: 16
            radius: 8
            border.width: 1; border.color: theme.borderColor

            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.00; color: "#FF0000" }
                GradientStop { position: 0.17; color: "#FFFF00" }
                GradientStop { position: 0.33; color: "#00FF00" }
                GradientStop { position: 0.50; color: "#00FFFF" }
                GradientStop { position: 0.67; color: "#0000FF" }
                GradientStop { position: 0.83; color: "#FF00FF" }
                GradientStop { position: 1.00; color: "#FF0000" }
            }

            Rectangle {
                x: picker.hue * (hueBar.width - width)
                y: -2
                width: 12; height: 20; radius: 6
                color: "#FFFFFF"
                border.width: 2; border.color: theme.textColor
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                function updateH(mx) {
                    picker.hue = Math.max(0, Math.min(0.999, mx / width))
                    picker.syncColorFromHsv()
                }
                onPressed: (m) => updateH(m.x)
                onPositionChanged: (m) => { if (pressed) updateH(m.x) }
            }
        }

        // Hex input + Quick swatches
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label { text: "HEX"; color: theme.mutedTextColor; font.pixelSize: 12; font.weight: Font.Medium }
            AppTextField {
                id: hexField
                Layout.fillWidth: true
                text: picker.currentColor.toString().toUpperCase()
                onEditingFinished: {
                    const t = text.trim()
                    if (/^#[0-9A-Fa-f]{6}$/.test(t)) {
                        const c = Qt.color(t)
                        picker.hue = c.hsvHue >= 0 ? c.hsvHue : 0
                        picker.sat = c.hsvSaturation
                        picker.val = c.hsvValue
                        picker.currentColor = c
                    }
                }
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 7
            Repeater {
                model: picker.quickSwatches
                delegate: Rectangle {
                    width: 24; height: 24; radius: 12
                    color: modelData
                    border.width: picker.currentColor.toString().toLowerCase() === modelData ? 2 : 1
                    border.color: picker.currentColor.toString().toLowerCase() === modelData ? theme.textColor : theme.borderColor
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            const c = Qt.color(modelData)
                            picker.hue = c.hsvHue >= 0 ? c.hsvHue : 0
                            picker.sat = c.hsvSaturation
                            picker.val = c.hsvValue
                            picker.syncColorFromHsv()
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            PillButton {
                text: (i18n.locale, i18n.tr("common.cancel"))
                verticalPadding: 6
                onClicked: picker.close()
            }
            PillButton {
                primary: true
                iconName: "check"
                text: (i18n.locale, i18n.tr("common.confirm"))
                verticalPadding: 6
                onClicked: {
                    picker.colorAccepted(picker.currentColor)
                    picker.close()
                }
            }
        }
    }
}
