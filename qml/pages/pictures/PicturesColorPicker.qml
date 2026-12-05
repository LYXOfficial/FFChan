import QtQuick
import QtQuick.Controls
import "../../components"

// Shared custom color picker popup (tint / key colour / alpha fill targets).
ColorPickerPopup {
    id: imgColorPicker
    required property var page

    onColorAccepted: (chosen) => {
        if (page.colorPickerTarget === "tint") {
            page.tintColor = chosen
            if (page.tintStrength === 0) page.tintStrength = 30
        } else if (page.colorPickerTarget === "keyColor") {
            page.keyColor = chosen
            if (page.mattingMode === "none") page.mattingMode = "flood"
            else if (page.mattingMode === "ppt") page.userPickedKeyColorInPpt = true
        } else if (page.colorPickerTarget === "alphaFill") {
            page.alphaFillColor = chosen
            page.alphaFillMode = "color"
        }
        page.schedulePreview(true)
    }
}
