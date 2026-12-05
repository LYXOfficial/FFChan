import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// GIF loop-count selector (GIF input only).
ColumnLayout {
    required property var page
    readonly property bool encodingVideo: {
        const vc = page.selectedVideoCodecId()
        return vc !== "none" && vc !== "copy" && !ffmpeg.isAudioOnlyContainer(page.currentContainer())
    }
    visible: encodingVideo && page.isGifInput
    Layout.fillWidth: true; spacing: 6
    RowLayout {
        Layout.fillWidth: true
        Label { text: (i18n.locale, i18n.tr("convert.gifLoopCount")); color: theme.mutedTextColor; font.pixelSize: 12 }
        Item { Layout.fillWidth: true }
        Label { text: page.gifLoopCount + "×"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
    }
    RowLayout {
        Layout.fillWidth: true; spacing: 6
        Repeater {
            model: [1, 2, 3, 5, 10]
            PillButton {
                required property int modelData
                Layout.fillWidth: true
                text: modelData + "×"
                active: page.gifLoopCount === modelData
                horizontalPadding: 6; verticalPadding: 4
                onClicked: { page.gifLoopCount = modelData; page.hasUnsavedChanges = true }
            }
        }
    }
}
