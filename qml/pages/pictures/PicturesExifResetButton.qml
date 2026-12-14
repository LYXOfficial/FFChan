import QtQuick
import "../../components"

// Per-field reset button shared by the EXIF editor cards.
Rectangle {
    id: rstBtn
    property bool dirty: false
    signal triggered()
    readonly property bool active: rstBtn.dirty && rstBtn.enabled
    implicitWidth: 18
    implicitHeight: 18
    radius: 5
    color: rstBtn.active && rstMa.containsMouse ? theme.accentSoftColor : Qt.rgba(0, 0, 0, 0)
    opacity: rstBtn.active ? 1.0 : 0.3

    FaIcon {
        anchors.centerIn: parent
        name: "undo"
        size: 9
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
        text: (i18n.locale, i18n.tr("pictures.exif.resetField"))
    }
}
