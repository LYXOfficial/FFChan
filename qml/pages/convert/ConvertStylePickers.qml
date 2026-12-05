import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Color/font pickers shared by the subtitle style editor and the video FX panel.
Item {
    id: pickersRoot
    required property var page

    Component.onCompleted: {
        page.padColorPicker = padColorPicker
        page.subtitleColorPicker = subtitleColorPicker
        page.fontPicker = fontPicker
    }

    ColorPickerPopup {
        id: padColorPicker
        onColorAccepted: (c) => { page.padColor = c; page.hasUnsavedChanges = true }
    }

    // Shared editors for the subtitle burn-in style tracks.
    ColorPickerPopup {
        id: subtitleColorPicker
        onColorAccepted: (chosenColor) => {
            if (!page.subtitleColorTarget || page.subtitleColorTarget.index === undefined || page.subtitleColorTarget.field === undefined)
                return
            if (page.subtitleColorTarget.field === "backColor") {
                page.setSubtitleTrackStyle(page.subtitleColorTarget.index, "backColor",
                                                  Qt.rgba(chosenColor.r, chosenColor.g, chosenColor.b, 0.85).toString())
            } else {
                page.setSubtitleTrackStyle(page.subtitleColorTarget.index, page.subtitleColorTarget.field,
                                                  chosenColor.toString())
            }
        }
    }

    FontPicker {
        id: fontPicker
        fontCategory: "sans"
        allowAuto: true
        onFontSelected: (family) => {
            if (!page.subtitleColorTarget || page.subtitleColorTarget.index === undefined || page.subtitleColorTarget.field !== "font")
                return
            page.setSubtitleTrackStyle(page.subtitleColorTarget.index, "font", family)
        }
    }
}
