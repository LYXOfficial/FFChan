import QtQuick
import QtQuick.Controls
import QtQuick.Effects

// Collapsed orb view of the floating drop widget: round plate, dashed drop
// border, icon, hover state and pointer drag/click forwarding.
Item {
    id: orb

    required property int orbMargin
    required property bool windowsHost
    required property bool dragActive
    required property bool interactionEnabled
    readonly property alias hovered: hover.hovered

    signal menuRequested()
    signal pointerPressed(real localX, real localY)
    signal pointerMoved(real localX, real localY)
    signal pointerFinished(bool allowExpand, int button)

    // Paint the orb shadow in QML on every platform. On Linux a compositor
    // shadow covers the whole surface (which breaks fullscreen drag surfaces),
    // and on Windows autoPaddingEnabled: true + blurMax: 12 keeps the blur
    // unclipped inside the 14 px orbMargin instead of cropping to plate's box.
    MultiEffect {
        source: plate
        anchors.fill: plate
        scale: plate.scale
        autoPaddingEnabled: true
        blurMax: 12
        shadowEnabled: true
        shadowColor: theme.dark
                     ? Qt.rgba(0, 0, 0, 0.55)
                     : (orb.windowsHost ? Qt.rgba(0, 0, 0, 0.24) : Qt.rgba(0, 0, 0, 0.35))
        shadowBlur: 0.7
        shadowVerticalOffset: 3
        shadowHorizontalOffset: 0
    }

    Rectangle {
        id: plate
        anchors.fill: parent
        anchors.margins: orb.orbMargin
        radius: width / 2
        color: orb.dragActive ? Qt.tint(theme.surfaceColor, theme.accentSoftColor)
                              : (hover.hovered ? theme.surfaceHoverColor : theme.surfaceColor)
        border.width: 1
        border.color: orb.dragActive ? theme.accentBorderColor : theme.borderColor
        scale: orb.dragActive ? 1.08 : (orbMouse.pressed ? 0.93 : (hover.hovered ? 1.04 : 1.0))

        Behavior on color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
        Behavior on border.color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }

        DashedFrame {
            anchors.fill: parent
            anchors.margins: 4
            radius: width / 2
            lineWidth: 1.5
            frameColor: orb.dragActive ? theme.color : theme.accentBorderColor
            solid: orb.dragActive
        }

        FaIcon {
            anchors.centerIn: parent
            name: orb.dragActive ? "cloud-upload-alt" : "download"
            size: 20
            color: orb.dragActive ? theme.color : theme.textColor
            scale: orb.dragActive ? 1.12 : 1.0

            Behavior on color { ColorAnimation { duration: 130; easing.type: Easing.OutCubic } }
            Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
        }
    }

    HoverHandler {
        id: hover
        enabled: orb.interactionEnabled
        cursorShape: Qt.PointingHandCursor
    }

    MouseArea {
        id: orbMouse
        anchors.fill: parent
        enabled: orb.interactionEnabled
        acceptedButtons: Qt.LeftButton | Qt.RightButton

        onPressed: (event) => {
            if (event.button === Qt.RightButton) {
                orb.menuRequested()
                return
            }
            orb.pointerPressed(event.x, event.y)
        }
        onPositionChanged: (event) => orb.pointerMoved(event.x, event.y)
        onReleased: (event) => orb.pointerFinished(true, event.button)
        onCanceled: orb.pointerFinished(false, Qt.NoButton)
    }
}
