import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

ColumnLayout {
    required property var page

    spacing: 5

    RowLayout {
        Layout.fillWidth: true
        spacing: 0

        Repeater {
            model: page.stepCount
            delegate: RowLayout {
                Layout.fillWidth: index < page.lastStep
                spacing: 0

                Rectangle {
                    implicitWidth: 22
                    implicitHeight: 22
                    radius: 11
                    color: index < page.step
                           ? theme.color
                           : index === page.step ? theme.accentSoftColor : theme.subtleColor
                    border.width: 1
                    border.color: index <= page.step ? theme.accentTextColor : theme.borderColor

                    Label {
                        anchors.centerIn: parent
                        visible: index >= page.step
                        text: String(index + 1)
                        color: index === page.step ? theme.accentTextColor : theme.mutedTextColor
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                    FaIcon {
                        anchors.centerIn: parent
                        visible: index < page.step
                        name: "check"
                        size: 10
                        color: theme.onAccentColor
                    }
                }

                Rectangle {
                    visible: index < page.lastStep
                    Layout.fillWidth: true
                    Layout.leftMargin: 3
                    Layout.rightMargin: 3
                    implicitHeight: 2
                    radius: 1
                    color: index < page.step ? theme.color : theme.borderColor
                    Behavior on color { ColorAnimation { duration: 160 } }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            Layout.fillWidth: true
            text: page.stepTitle(page.step)
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Label {
            text: (page.step + 1) + " / " + page.stepCount
            color: theme.mutedTextColor
            font.pixelSize: 11
        }
    }
}
