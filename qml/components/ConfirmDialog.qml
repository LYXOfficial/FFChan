import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dialog

    property string titleText: ""
    property string bodyText: ""
    property string confirmText: ""
    property var onConfirmedCallback: null

    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: 380
    padding: 20

    function ask(title, body, confirmLabel, callback) {
        titleText = title
        bodyText = body
        confirmText = confirmLabel
        onConfirmedCallback = callback
        open()
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.94; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110; easing.type: Easing.InQuad }
            NumberAnimation { property: "scale"; from: 1.0; to: 0.96; duration: 110; easing.type: Easing.InQuad }
        }
    }

    background: Rectangle {
        radius: 16
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.dark ? 0.55 : 0.28)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            FaIcon { name: "exclamation-circle"; size: 18; color: "#E59400" }
            Label {
                Layout.fillWidth: true
                text: dialog.titleText
                color: theme.textColor
                font.pixelSize: 15
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }
        }

        Label {
            Layout.fillWidth: true
            text: dialog.bodyText
            color: theme.mutedTextColor
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            Item { Layout.fillWidth: true }
            PillButton {
                text: (i18n.locale, i18n.tr("common.cancel"))
                verticalPadding: 6
                onClicked: dialog.close()
            }
            PillButton {
                primary: true
                text: dialog.confirmText.length > 0 ? dialog.confirmText : (i18n.locale, i18n.tr("common.confirm"))
                verticalPadding: 6
                onClicked: {
                    const cb = dialog.onConfirmedCallback
                    dialog.close()
                    if (cb) cb()
                }
            }
        }
    }
}
