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

    // Windows keeps its own drop shadow. On Linux the orb shadow is painted in
    // QML too: a compositor shadow is sized to the whole surface, so it cannot
    // be used while the surface is a fullscreen drag surface, and enabling it
    // around a resize flashes a big rectangle (the "big -> shrink" on release
    // and the second collapse animation). The panel still uses the compositor.
    MultiEffect {
        visible: orb.windowsHost
        source: plate
        anchors.fill: plate
        scale: plate.scale
        shadowEnabled: true
        shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.22)
        shadowBlur: 0.7
        shadowVerticalOffset: 3
        shadowHorizontalOffset: 0
        autoPaddingEnabled: false
    }

    MultiEffect {
        visible: !orb.windowsHost
        source: plate
        anchors.fill: plate
        scale: plate.scale
        autoPaddingEnabled: true
        blurMax: 12
        shadowEnabled: true
        shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.35)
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
        border.color: theme.borderColor
        scale: orb.dragActive ? 1.08 : 1.0

        Behavior on color { ColorAnimation { duration: 130 } }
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
        }
    }

    HoverHandler {
        id: hover
        enabled: orb.interactionEnabled
        cursorShape: Qt.PointingHandCursor
    }

    MouseArea {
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
