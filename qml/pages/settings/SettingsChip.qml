import QtQuick
import QtQuick.Controls
import "../../components"
import "SettingsPalette.js" as Palette

// Small read-only status pill. Every status in the settings page (engine state,
// FFmpeg readiness, detected encoders, GPU vendor) uses this so they share one
// size, radius and tone system.
Rectangle {
    id: chip

    property string text: ""
    // accent | ok | danger | muted
    property string tone: "muted"

    readonly property color toneColor: {
        switch (tone) {
        case "ok":
            return Palette.success(theme.dark)
        case "danger":
            return Palette.danger(theme.dark)
        case "accent":
            return theme.accentTextColor
        default:
            return theme.mutedTextColor
        }
    }

    visible: text.length > 0
    implicitWidth: label.implicitWidth + 18
    implicitHeight: 22
    radius: 11
    color: {
        if (tone === "ok" || tone === "danger")
            return Qt.rgba(toneColor.r, toneColor.g, toneColor.b, theme.dark ? 0.20 : 0.11)
        return tone === "accent" ? theme.accentSoftColor : theme.subtleColor
    }
    border.width: 1
    border.color: {
        if (tone === "ok" || tone === "danger")
            return Qt.rgba(toneColor.r, toneColor.g, toneColor.b, 0.40)
        return tone === "accent" ? theme.accentBorderColor : theme.borderColor
    }

    Label {
        id: label
        anchors.centerIn: parent
        text: chip.text
        color: chip.toneColor
        font.pixelSize: 11
        font.weight: Font.Medium
    }
}
