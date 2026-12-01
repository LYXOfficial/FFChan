import QtQuick

Item {
    id: root
    property bool active: false

    // Do NOT bind opacity directly to `active` — that causes a 1-frame flash at opacity=1 before enterAnim starts!
    visible: opacity > 0.005
    opacity: 0.0

    Component.onCompleted: {
        opacity = active ? 1.0 : 0.0
        slideTx.y = 0
    }

    transform: Translate {
        id: slideTx
        y: 0
    }

    onActiveChanged: {
        if (active) {
            exitAnim.stop()
            opacity = 0.0
            slideTx.y = 46
            enterAnim.restart()
        } else {
            enterAnim.stop()
            exitAnim.restart()
        }
    }

    // Authentic Windows 11 / WinUI 3 EntranceNavigationTransition (smooth decelerating upward glide + fade)
    ParallelAnimation {
        id: enterAnim
        NumberAnimation {
            target: slideTx
            property: "y"
            from: 46
            to: 0
            duration: 460
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.1, 0.9, 0.2, 1.0, 1.0, 1.0]
        }
        NumberAnimation {
            target: root
            property: "opacity"
            from: 0.0
            to: 1.0
            duration: 340
            easing.type: Easing.OutCubic
        }
    }

    // Outgoing page fades out softly in place without colliding with incoming glide
    NumberAnimation {
        id: exitAnim
        target: root
        property: "opacity"
        to: 0.0
        duration: 120
        easing.type: Easing.OutQuad
    }
}
