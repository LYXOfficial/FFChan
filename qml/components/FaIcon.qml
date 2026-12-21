import QtQuick
import QtQuick.Layouts

Item {
    id: root

    property string name: ""
    property int size: 16
    property color color: theme.textColor

    readonly property string glyphChar: (typeof faIcons !== "undefined" && faIcons && root.name.length > 0)
                                        ? faIcons.glyph(root.name)
                                        : ""
    readonly property bool useGlyph: glyphChar.length > 0

    implicitWidth: size
    implicitHeight: size
    Layout.preferredWidth: size
    Layout.preferredHeight: size
    Layout.minimumWidth: size
    Layout.minimumHeight: size
    Layout.maximumWidth: size
    Layout.maximumHeight: size

    // Render FontAwesome directly as a GPU distance-field Text glyph so color
    // changes and ColorAnimation update a single GPU uniform instead of
    // synchronously rasterizing new QPixmaps on the GUI thread.
    Text {
        visible: root.useGlyph
        anchors.centerIn: parent
        width: root.size
        height: root.size
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: root.glyphChar
        color: root.color
        font.family: root.useGlyph ? faIcons.fontFamily(root.name) : ""
        font.weight: root.useGlyph ? faIcons.fontWeight(root.name) : Font.Normal
        font.pixelSize: Math.max(1, Math.round(root.size * 0.9))
        fontSizeMode: Text.Fit
        minimumPixelSize: 6
        renderType: Text.QtRendering
    }

    Loader {
        anchors.fill: parent
        active: !root.useGlyph && root.name.length > 0
        sourceComponent: Image {
            sourceSize: Qt.size(root.size * 2, root.size * 2)
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            source: "image://fa/" + root.name + "?color=" + theme.hexNoHash(root.color)
        }
    }
}
