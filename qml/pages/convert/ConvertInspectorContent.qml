import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Scrollable inspector body: the transcode sub-tabs and the frames/GIF modes.
ColumnLayout {
    id: inspectorContent
    property var page: null

    spacing: 14

    Item { Layout.preferredHeight: 2 }

    // ================= MODE 0: TRANSCODE =================
    ColumnLayout {
        visible: page.studioMode === 0
        opacity: visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
        spacing: 14

        // Output container picker: only the media tabs (Video/Audio) own the
        // output format, so the other panels stay compact.
        ConvertContainerPicker { page: inspectorContent.page }

        // --- Sub-tab 0: Video & Hardware Accel ---
        ConvertVideoTab { page: inspectorContent.page }

        // --- Sub-tab 1: Audio Codec, Bitrate, Sample Rate & Channels ---
        ConvertAudioSection { page: inspectorContent.page }

        // --- Sub-tab 2: Mixing (Volume, 5-Band EQ, Simple Reverb, Dynamics) ---
        ConvertMixSection { page: inspectorContent.page }

        // --- Sub-tab 3: Video FX (Rotate, Flip, Crop, Color, Filters) ---
        ConvertVideoFxSection { page: inspectorContent.page }

        // --- Sub-tab 4: Single-Segment Trim, Independent Reverse & Advanced ---
        ConvertTrimSection { page: inspectorContent.page }

        // --- Sub-tab 5: Video / Audio Metadata ---
        ConvertMetadataSection { page: inspectorContent.page }
    }

    // ================= MODE 1: EXTRACT FRAMES =================
    ConvertFramesMode { page: inspectorContent.page }

    // ================= MODE 2: GIF =================
    ConvertGifMode { page: inspectorContent.page }

    Item { Layout.preferredHeight: 14 }
}
