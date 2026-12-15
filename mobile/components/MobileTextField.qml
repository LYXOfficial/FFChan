import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Theme-aware single-line input for mobile forms.
ColumnLayout {
    id: root

    property string label: ""
    property alias text: field.text
    property alias placeholderText: field.placeholderText
    property alias maximumLength: field.maximumLength
    property alias inputMethodHints: field.inputMethodHints
    property alias horizontalAlignment: field.horizontalAlignment
    property bool readOnly: false

    signal accepted()

    spacing: 6

    Text {
        visible: root.label.length > 0
        Layout.fillWidth: true
        text: root.label
        color: theme.mutedTextColor
        font.pixelSize: 12
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }

    TextField {
        id: field
        Layout.fillWidth: true
        implicitHeight: 50
        leftPadding: 14
        rightPadding: 14
        topPadding: 0
        bottomPadding: 0
        verticalAlignment: TextInput.AlignVCenter
        readOnly: root.readOnly
        color: theme.textColor
        placeholderTextColor: theme.mutedTextColor
        selectionColor: theme.accentTextColor
        selectedTextColor: theme.onAccentColor
        font.pixelSize: 15
        selectByMouse: true
        onAccepted: root.accepted()

        background: Rectangle {
            radius: 14
            color: theme.inputColor
            border.width: 1
            border.color: field.activeFocus ? theme.accentBorderColor : theme.borderColor
            Behavior on border.color {
                ColorAnimation { duration: 120 }
            }
        }
    }
}
