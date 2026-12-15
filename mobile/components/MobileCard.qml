import QtQuick
import QtQuick.Layouts

// Rounded surface with a ColumnLayout inside. Children declared between the
// braces become layout items; assign a width through the parent layout.
Rectangle {
    id: root

    property real padding: 18
    property real spacing: 12
    default property alias content: contentColumn.data
    property alias column: contentColumn

    implicitWidth: contentColumn.implicitWidth + padding * 2
    implicitHeight: contentColumn.implicitHeight + padding * 2
    radius: 22
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor

    ColumnLayout {
        id: contentColumn
        x: root.padding
        y: root.padding
        width: Math.max(0, root.width - root.padding * 2)
        spacing: root.spacing
    }
}
