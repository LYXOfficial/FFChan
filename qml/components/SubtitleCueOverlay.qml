import QtQuick

// One burn-in subtitle cue layer for the live preview. This is a QML
// approximation of libass: the text/colour/outline/shadow/box/margins follow the
// same force_style values that are sent to the encoder, but the viewer renders a
// second instance for bilingual (burnSub) tracks instead of two libass layers.
Item {
    id: root

    property string text: ""
    property var style: ({})
    property real scaleFactor: 1
    // Extra upward offset so a secondary cue stacks above the main cue when both
    // are bottom-aligned.
    property real stackOffsetPx: 0

    readonly property real cueScale: Math.max(0.35, Math.min(4.0, Number(scaleFactor || 1)))
    readonly property int alignmentValue: Number(style.alignment || 2)
    readonly property int alignColumn: (alignmentValue - 1) % 3
    readonly property int alignRow: Math.floor((alignmentValue - 1) / 3)
    readonly property string horizontalKind: alignColumn === 0 ? "left"
                                           : (alignColumn === 2 ? "right" : "center")
    readonly property string verticalKind: alignRow === 0 ? "bottom"
                                         : (alignRow === 2 ? "top" : "middle")
    readonly property real horizontalMargin: Math.max(0, Number(style.marginH || 0)) * cueScale
    readonly property real verticalMargin: Math.max(0, Number(style.marginV || 0)) * cueScale
    readonly property real cueFontSize: Math.max(8, Number(style.fontSize || 24) * cueScale)
    readonly property real outlineWidth: Math.max(0, Number(style.outlineWidth || 0) * cueScale)
    readonly property real shadowOffset: Math.max(0, Number(style.shadow || 0) * cueScale)
    readonly property color cueColor: String(style.color || "").length > 0 ? Qt.color(style.color) : "#FFFFFF"
    readonly property color cueOutlineColor: String(style.outlineColor || "").length > 0
                                             ? Qt.color(style.outlineColor) : "#000000"
    readonly property color cueBackColor: String(style.backColor || "").length > 0
                                         ? Qt.color(style.backColor) : "transparent"
    readonly property bool hasBackBox: String(style.backColor || "").length > 0
    readonly property string cueFontFamily: String(style.font || "").length > 0
                                            ? String(style.font) : Qt.application.font.family
    readonly property var outlineOffsets: [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [1, -1], [-1, 1], [-1, -1]]
    readonly property real cueBoxWidth: Math.max(24, width - 2 * horizontalMargin)
    readonly property real cueHeightPx: cueMain.implicitHeight
    readonly property real cueBoxX: horizontalKind === "left" ? horizontalMargin
                                   : (horizontalKind === "right"
                                      ? Math.max(0, width - cueBoxWidth - horizontalMargin)
                                      : Math.max(0, (width - cueBoxWidth) / 2))
    readonly property real cueBoxY: verticalKind === "top" ? verticalMargin
                                   : (verticalKind === "bottom"
                                      ? Math.max(0, height - cueHeightPx - verticalMargin - stackOffsetPx)
                                      : Math.max(0, (height - cueHeightPx) / 2))

    Item {
        id: cueBox
        x: root.cueBoxX
        y: root.cueBoxY
        width: root.cueBoxWidth
        height: root.cueHeightPx

        Rectangle {
            visible: root.hasBackBox
            anchors.fill: parent
            anchors.margins: -(root.outlineWidth * 2 + 2)
            radius: 4
            color: root.cueBackColor
        }

        Repeater {
            model: root.outlineWidth > 0.1 ? root.outlineOffsets : []
            delegate: Text {
                required property var modelData
                x: modelData[0] * root.outlineWidth
                y: modelData[1] * root.outlineWidth
                width: cueBox.width
                text: root.text
                color: root.cueOutlineColor
                font.family: root.cueFontFamily
                font.pixelSize: root.cueFontSize
                font.bold: root.style.bold === true
                font.italic: root.style.italic === true
                wrapMode: Text.WordWrap
                horizontalAlignment: root.horizontalKind === "left" ? Text.AlignLeft
                                     : (root.horizontalKind === "right" ? Text.AlignRight : Text.AlignHCenter)
            }
        }

        Text {
            visible: root.shadowOffset > 0.1
            x: root.shadowOffset
            y: root.shadowOffset
            width: cueBox.width
            text: root.text
            color: "#99000000"
            font.family: root.cueFontFamily
            font.pixelSize: root.cueFontSize
            font.bold: root.style.bold === true
            font.italic: root.style.italic === true
            wrapMode: Text.WordWrap
            horizontalAlignment: root.horizontalKind === "left" ? Text.AlignLeft
                                 : (root.horizontalKind === "right" ? Text.AlignRight : Text.AlignHCenter)
        }

        Text {
            id: cueMain
            width: cueBox.width
            text: root.text
            color: root.cueColor
            font.family: root.cueFontFamily
            font.pixelSize: root.cueFontSize
            font.bold: root.style.bold === true
            font.italic: root.style.italic === true
            wrapMode: Text.WordWrap
            horizontalAlignment: root.horizontalKind === "left" ? Text.AlignLeft
                                 : (root.horizontalKind === "right" ? Text.AlignRight : Text.AlignHCenter)
        }
    }
}
