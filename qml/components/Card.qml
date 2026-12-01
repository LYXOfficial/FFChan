import QtQuick
import QtQuick.Layouts

Rectangle {
    id: card

    default property alias content: contentContainer.data
    property int contentPadding: 18
    property int contentSpacing: 12
    property bool highlighted: false
    property bool subtle: false

    radius: 14
    color: subtle ? theme.subtleColor : theme.surfaceColor
    border.width: 1
    border.color: highlighted ? theme.accentBorderColor : theme.borderColor

    Behavior on color { ColorAnimation { duration: 150 } }
    Behavior on border.color { ColorAnimation { duration: 150 } }

    implicitHeight: contentContainer.implicitHeight + contentPadding * 2
    implicitWidth: contentContainer.implicitWidth + contentPadding * 2

    ColumnLayout {
        id: contentContainer
        anchors.fill: parent
        anchors.margins: card.contentPadding
        spacing: card.contentSpacing
    }
}
