import QtQuick
import QtQuick.Layouts

// Compact per-field undo reset button shared across inspector sliders and cards.
Rectangle {
    id: rstBtn
    property bool dirty: false
    property string tooltipText: (i18n.locale, i18n.tr("pictures.exif.resetField"))
    signal triggered()

    readonly property bool active: rstBtn.dirty && rstBtn.enabled
    implicitWidth: 20
    implicitHeight: 20
    Layout.preferredWidth: 20
    Layout.preferredHeight: 20
    Layout.alignment: Qt.AlignVCenter
    radius: 6
    color: rstBtn.active
           ? (rstMa.containsMouse ? theme.accentSoftColor : theme.surfaceHoverColor)
           : theme.subtleColor
    border.width: 1
    border.color: rstBtn.active ? theme.accentBorderColor : theme.borderColor
    opacity: rstBtn.active ? 1.0 : 0.65

    FaIcon {
        anchors.centerIn: parent
        name: "undo"
        size: 10
        color: rstBtn.active ? theme.accentTextColor : theme.mutedTextColor
    }

    MouseArea {
        id: rstMa
        anchors.fill: parent
        enabled: rstBtn.active
        hoverEnabled: true
        cursorShape: rstBtn.active ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: rstBtn.triggered()
    }

    HelpToolTip {
        visible: rstBtn.active && rstMa.containsMouse
        text: rstBtn.tooltipText
    }
}
