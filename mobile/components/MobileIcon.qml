import QtQuick
import QtQuick.Controls.impl

// Monochrome SVG icon that follows the current theme color.
Item {
    id: root

    property string name: ""
    property int size: 24
    property color color: theme.textColor

    implicitWidth: size
    implicitHeight: size

    IconImage {
        anchors.fill: parent
        source: root.name.length > 0 ? "qrc:/mobile/icons/" + root.name + ".svg" : ""
        sourceSize: Qt.size(root.size * 2, root.size * 2)
        color: root.color
        fillMode: Image.PreserveAspectFit
        smooth: true
    }
}
