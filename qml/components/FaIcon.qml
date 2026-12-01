import QtQuick
import QtQuick.Layouts

Item {
    id: root

    property string name: ""
    property int size: 16
    property color color: theme.textColor

    implicitWidth: size
    implicitHeight: size
    Layout.preferredWidth: size
    Layout.preferredHeight: size
    Layout.minimumWidth: size
    Layout.minimumHeight: size
    Layout.maximumWidth: size
    Layout.maximumHeight: size

    Image {
        anchors.fill: parent
        sourceSize: Qt.size(root.size * 2, root.size * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true

        source: root.name.length > 0
                ? ("image://fa/" + root.name + "?color=" + theme.hexNoHash(root.color))
                : ""
    }
}
