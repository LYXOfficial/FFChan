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
    scale: (rstBtn.active && rstMa.pressed) ? 0.90 : (rstBtn.active && rstMa.containsMouse ? 1.06 : 1.0)

    Behavior on color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
    Behavior on border.color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }

    FaIcon {
        anchors.centerIn: parent
        name: "undo"
        size: 10
        color: rstBtn.active ? theme.accentTextColor : theme.mutedTextColor
        rotation: (rstBtn.active && rstMa.containsMouse) ? -22 : 0

        Behavior on color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
        Behavior on rotation { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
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
