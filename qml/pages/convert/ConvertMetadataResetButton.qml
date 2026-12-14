import QtQuick
import "../../components"

// Per-field reset button shared by the container metadata editor cards.
Rectangle {
    id: rstBtn
    property bool dirty: false
    signal triggered()
    implicitWidth: 18
    implicitHeight: 18
    radius: 5
    color: rstBtn.dirty && rstMa.containsMouse ? theme.accentSoftColor : Qt.rgba(0, 0, 0, 0)
    opacity: rstBtn.dirty ? 1.0 : 0.3

    FaIcon {
        anchors.centerIn: parent
        name: "undo"
        size: 9
        color: rstBtn.dirty ? theme.accentTextColor : theme.mutedTextColor
    }

    MouseArea {
        id: rstMa
        anchors.fill: parent
        enabled: rstBtn.dirty
        hoverEnabled: true
        cursorShape: rstBtn.dirty ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: rstBtn.triggered()
    }

    HelpToolTip {
        visible: rstBtn.dirty && rstMa.containsMouse
        text: (i18n.locale, i18n.tr("pictures.exif.resetField"))
    }
}
