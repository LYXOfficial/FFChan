import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

// Persistent top-right floating queue button. Its surface reflects the queue
// flyout/task state; the main window decides what a click does.
Item {
    id: root

    // The flyout is open (surface styling); a click is forwarded to the window,
    // which owns the open/close timing guard around queueFlyout.lastHideMs.
    property bool opened: false
    signal activated()

    z: 50
    anchors.top: parent.top
    anchors.right: parent.right
    anchors.topMargin: 10
    anchors.rightMargin: 18
    height: 44
    width: queueBtnRow.implicitWidth + 34

    Rectangle {
        id: queueBtnFace
        anchors.fill: parent
        radius: height / 2
        // Always 100% opaque so shadow NEVER bleeds through!
        color: root.opened
               ? Qt.tint(theme.surfaceColor, theme.accentSoftColor)
               : queueBtnHover.hovered
                 ? theme.surfaceHoverColor
                 : theme.surfaceColor
        border.width: (root.opened || taskQueue.running) ? 1.5 : 1
        border.color: (root.opened || taskQueue.running) ? theme.accentBorderColor : theme.borderColor
        scale: queueBtnMouse.pressed ? 0.96 : (queueBtnHover.hovered ? 1.02 : 1.0)
        visible: false

        Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }

        RowLayout {
            id: queueBtnRow
            anchors.centerIn: parent
            spacing: 9

            FaIcon {
                name: taskQueue.paused ? "pause" : "tasks"
                size: 15
                color: (taskQueue.activeCount > 0 || root.opened) ? theme.accentTextColor : theme.textColor
            }

            Label {
                id: queueBtnLabel
                // Keep the glyphs centred inside the label box so the icon +
                // percentage pair stays symmetric even if the box is wider
                // than the text (shorter progress strings, font fallbacks).
                horizontalAlignment: Text.AlignHCenter
                text: taskQueue.running
                      ? (taskQueue.runningCount > 1
                         ? (taskQueue.runningCount + "×")
                         : (Math.round(taskQueue.runningProgress * 100) + "%"))
                      : (i18n.locale, i18n.tr("app.tab.queue"))
                color: theme.textColor
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }

            Rectangle {
                // Zero the hints while hidden: some Qt versions still count a
                // hidden child's Layout.preferred* in the RowLayout's
                // implicitWidth, which pads the right side and pushes the pill
                // content off-centre.
                visible: taskQueue.activeCount > 0
                Layout.preferredWidth: visible ? Math.max(20, qCntLbl.implicitWidth + 10) : 0
                Layout.preferredHeight: visible ? 20 : 0
                radius: 10
                color: taskQueue.paused ? "#E59400" : theme.color

                Label {
                    id: qCntLbl
                    anchors.centerIn: parent
                    text: taskQueue.activeCount
                    color: theme.onAccentColor
                    font.pixelSize: 11
                    font.weight: Font.Bold
                }
            }
        }
    }

    MultiEffect {
        source: queueBtnFace
        anchors.fill: queueBtnFace
        shadowEnabled: true
        shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.22)
        shadowBlur: 0.7
        shadowVerticalOffset: queueBtnHover.hovered ? 5 : 3
        shadowHorizontalOffset: 0
        autoPaddingEnabled: true
    }

    HoverHandler { id: queueBtnHover; cursorShape: Qt.PointingHandCursor }
    MouseArea {
        id: queueBtnMouse
        anchors.fill: parent
        onClicked: root.activated()
    }
}
