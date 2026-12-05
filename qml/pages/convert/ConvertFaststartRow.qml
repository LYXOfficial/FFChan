import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// MP4 faststart switch (+ tooltip).
RowLayout {
    required property var page
    Layout.fillWidth: true
    visible: page.currentContainer() === "mp4"
    Label {
        Layout.fillWidth: true
        text: (i18n.locale, i18n.tr("convert.faststart"))
        color: theme.textColor
        font.pixelSize: 13
    }
    Item {
        id: faststartHelp
        implicitWidth: 16
        implicitHeight: 16
        FaIcon {
            anchors.centerIn: parent
            name: "question-circle"
            size: 11
            color: theme.mutedTextColor
        }
        HoverHandler {
            id: faststartHover
            cursorShape: Qt.WhatHandCursor
        }
        HelpToolTip {
            visible: faststartHover.hovered
            text: (i18n.locale, i18n.tr("convert.faststartHint"))
        }
    }
    AppSwitch { id: faststartSwitch; checked: true; onToggled: page.markParamsDirty() }

    Component.onCompleted: page.faststartSwitch = faststartSwitch
}
