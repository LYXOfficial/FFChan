import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

Rectangle {
    anchors.top: parent.top
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.topMargin: 24
    z: 10
    radius: 14
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.accentBorderColor
    implicitWidth: renderHintLbl.implicitWidth + 24
    implicitHeight: 28

    Label {
        id: renderHintLbl
        anchors.centerIn: parent
        text: (i18n.locale, i18n.tr("docs.renderingPreview"))
        color: theme.accentTextColor
        font.pixelSize: 11
        font.weight: Font.Medium
    }
}
