import QtQuick
import QtQuick.Window

// Shared GPU preview surface: renders a bounded source item onto any display
// size and optional target pixel grid using the selected scaling algorithm.
Item {
    id: root
    property var sourceItem: null
    property size srcTexSize: Qt.size(1, 1)
    property size targetSize: Qt.size(0, 0)
    property bool resized: false
    property string scaleAlgo: "lanczos"
    property bool fxEnabled: false
    property bool live: visible

    // Optional video FX parameters (used only when fxEnabled is true).
    property real brightness: 0.0
    property real contrast: 1.0
    property real saturation: 1.0
    property real filterMode: 0.0
    property real blur: 0.0
    property real blurMode: 0.0
    property real sharpen: 0.0

    readonly property int scaleAlgoInt: {
        switch (String(scaleAlgo || "")) {
        case "neighbor": return 1
        case "single_pixel": return 2
        case "box_average": return 3
        case "area": return 4
        case "bicubic": return 5
        case "spline": return 6
        case "lanczos": return 7
        default: return 0
        }
    }

    ShaderEffectSource {
        id: sourceProxy
        sourceItem: root.sourceItem
        hideSource: true
        live: root.live
        smooth: true
    }

    ShaderEffect {
        id: fxQuad
        anchors.fill: parent
        visible: root.sourceItem !== null && root.srcTexSize.width > 0 && root.srcTexSize.height > 0
        readonly property real safeSrcW: Math.max(1, root.srcTexSize.width)
        readonly property real safeSrcH: Math.max(1, root.srcTexSize.height)
        readonly property real safeTargetW: (root.resized && root.targetSize.width > 0) ? Math.max(1, root.targetSize.width) : safeSrcW
        readonly property real safeTargetH: (root.resized && root.targetSize.height > 0) ? Math.max(1, root.targetSize.height) : safeSrcH
        readonly property real dpr: (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1.0)
        readonly property real safeDispW: Math.max(1, width * dpr)
        readonly property real safeDispH: Math.max(1, height * dpr)

        property var source: sourceProxy
        property real uBrightness: root.fxEnabled ? root.brightness : 0.0
        property real uContrast: root.fxEnabled ? root.contrast : 1.0
        property real uSaturation: root.fxEnabled ? root.saturation : 1.0
        property real uFilterMode: root.fxEnabled ? root.filterMode : 0.0
        property real uBlur: root.fxEnabled ? root.blur : 0.0
        property real uBlurMode: root.fxEnabled ? root.blurMode : 0.0
        property real uSharpen: root.fxEnabled ? root.sharpen : 0.0
        property size uTexelSize: Qt.size(1.0 / safeSrcW, 1.0 / safeSrcH)
        property size uSrcTexSize: Qt.size(safeSrcW, safeSrcH)
        property size uTargetSize: Qt.size(safeTargetW, safeTargetH)
        property size uDispSize: Qt.size(safeDispW, safeDispH)
        property real uScaleAlgo: root.scaleAlgoInt
        property real uResized: (root.resized && root.targetSize.width > 0 && root.targetSize.height > 0) ? 1.0 : 0.0
        property real uFxEnabled: root.fxEnabled ? 1.0 : 0.0

        fragmentShader: "qrc:/shaders/video_fx.frag.qsb"
    }
}
