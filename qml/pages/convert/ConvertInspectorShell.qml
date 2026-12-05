import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Right-hand media inspector: tab pills, scrolling body and pinned output path.
Rectangle {
    id: inspectorShell
    required property var page

    readonly property alias scrollView: inspectorScroll

    Layout.preferredWidth: 364
    Layout.fillHeight: true
    color: theme.surfaceColor

    Component.onCompleted: page.inspectorScroll = inspectorScroll

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ConvertInspectorTabs { page: inspectorShell.page }

        Rectangle {
            visible: inspectorShell.page.studioMode === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: theme.borderColor
        }

        AppScrollView {
            id: inspectorScroll
            objectName: "inspectorScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            clip: true

            ConvertInspectorContent {
                width: inspectorScroll.availableWidth
                page: inspectorShell.page
            }
        }

        // Shared Pinned Output Path Footer (always visible across all studio modes & sub-tabs)
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }
        ConvertOutputFooter { page: inspectorShell.page }
    }
}
