import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    property string iconName: ""
    property string title: ""
    property string subtitle: ""
    property string state: "planned"
    property string stateText: ""

    readonly property bool available: state === "available"

    signal activated()

    implicitHeight: 148
    radius: 22
    color: theme.surfaceColor
    border.width: 1
    border.color: available ? theme.accentBorderColor : theme.borderColor
    opacity: available ? 1.0 : 0.82
    scale: tap.pressed && available ? 0.985 : 1.0

    Behavior on scale {
        NumberAnimation { duration: 110; easing.type: Easing.OutCubic }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Rectangle {
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                radius: 14
                color: root.available ? theme.accentSoftColor : theme.subtleColor

                MobileIcon {
                    anchors.centerIn: parent
                    name: root.iconName
                    size: 22
                    color: root.available ? theme.accentTextColor : theme.mutedTextColor
                }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                Layout.preferredHeight: 26
                Layout.preferredWidth: stateLabel.implicitWidth + 20
                radius: 13
                color: root.available ? theme.accentSoftColor : theme.subtleColor

                Text {
                    id: stateLabel
                    anchors.centerIn: parent
                    text: root.stateText
                    color: root.available ? theme.accentTextColor : theme.mutedTextColor
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }
            }
        }

        Text {
            Layout.fillWidth: true
            text: root.title
            color: theme.textColor
            font.pixelSize: 16
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        Text {
            Layout.fillWidth: true
            text: root.subtitle
            color: theme.mutedTextColor
            font.pixelSize: 13
            lineHeight: 1.25
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
    }

    TapHandler {
        id: tap
        enabled: root.available
        onTapped: root.activated()
    }

    Accessible.role: Accessible.Button
    Accessible.name: root.title
    Accessible.description: root.subtitle
    Accessible.onPressAction: if (root.available) root.activated()
}
