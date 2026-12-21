import QtQuick
import QtQuick.Controls

// Transient bottom-centre hint for rejected drops (unrecognized file types).
// The main window keeps the public showDropToast() entry point and forwards
// here; message + the 4 s auto-hide timer stay on this object.
Rectangle {
    id: dropToast

    objectName: "dropRejectToast"
    property string message: ""

    function show(text) {
        message = text
        dropToastTimer.restart()
    }

    z: 101
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 24
    width: Math.min(parent.width - 48, 520)
    height: dropToastLabel.implicitHeight + 20
    radius: 12
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor
    visible: opacity > 0.01
    opacity: message.length > 0 ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

    transform: Translate {
        y: dropToast.message.length > 0 ? 0 : 12
        Behavior on y { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
    }

    Label {
        id: dropToastLabel
        anchors.centerIn: parent
        width: parent.width - 24
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        text: dropToast.message
        color: theme.textColor
        font.pixelSize: 12
    }

    Timer {
        id: dropToastTimer
        interval: 4000
        onTriggered: dropToast.message = ""
    }
}
