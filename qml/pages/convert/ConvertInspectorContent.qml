import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Scrollable inspector body: the transcode sub-tabs and the frames/GIF modes.
ColumnLayout {
    id: inspectorContent
    property var page: null

    spacing: 14

    transform: Translate {
        id: tabSlideTx
        y: 0
    }

    ParallelAnimation {
        id: tabEnterAnim
        NumberAnimation {
            target: tabSlideTx
            property: "y"
            from: 22
            to: 0
            duration: 240
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.1, 0.9, 0.2, 1.0, 1.0, 1.0]
        }
        NumberAnimation {
            target: inspectorContent
            property: "opacity"
            from: 0.0
            to: 1.0
            duration: 200
            easing.type: Easing.OutCubic
        }
    }

    function playTabEntrance() {
        tabEnterAnim.stop()
        opacity = 0.0
        tabSlideTx.y = 22
        tabEnterAnim.restart()
    }

    Connections {
        target: inspectorContent.page
        function onInspectorTabChanged() { inspectorContent.playTabEntrance() }
        function onStudioModeChanged() { inspectorContent.playTabEntrance() }
    }

    Item { Layout.preferredHeight: 2 }

    // ================= MODE 0: TRANSCODE =================
    ColumnLayout {
        visible: page.studioMode === 0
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
