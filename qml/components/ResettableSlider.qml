import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Labeled integer slider with value readout and a per-field reset button.
ColumnLayout {
    id: root
    required property string label
    property int value: 0
    property int defaultValue: 0
    property int from: -100
    property int to: 100
    property int stepSize: 1
    property string valueSuffix: ""
    property bool showReset: root.from < root.defaultValue && root.defaultValue < root.to
    signal edited(int nextValue)

    Layout.fillWidth: true
    spacing: 4

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Label { text: root.label; color: theme.mutedTextColor; font.pixelSize: 12 }
        Item { Layout.fillWidth: true }
        FieldResetButton {
            visible: root.showReset
            dirty: root.value !== root.defaultValue
            onTriggered: root.edited(root.defaultValue)
        }
        Label {
            text: root.value + root.valueSuffix
            color: theme.textColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
    }

    AppSlider {
        Layout.fillWidth: true
        from: root.from
        to: root.to
        stepSize: root.stepSize
        value: root.value
        onMoved: root.edited(Math.round(value))
    }
}
