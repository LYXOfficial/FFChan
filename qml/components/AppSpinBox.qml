import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Compact discrete numeric control: [- value +] with an editable centre and a
// unit suffix. Small ranges only (thread counts, HLS segment seconds, subtitle
// font size, outline width, margins, tab size, page lines, ...).
//
// Usage:
//   AppSpinBox {
//       value: convertPage.subtitleFontSize
//       from: 8; to: 96
//       suffix: "pt"
//       onValueModified: (v) => convertPage.subtitleFontSize = v
//   }
//
// `value` is normalised (clamped to [from, to] and snapped to stepSize) before
// `valueModified` is emitted. For programmatic resets prefer writing `.value`;
// handlers bound from the outside stay in sync because the control rewrites its
// own display text whenever `value` changes while unfocused.
Rectangle {
    id: control

    property int value: 0
    property int from: 0
    property int to: 100
    property int stepSize: 1
    property string suffix: ""
    property bool editable: true
    property bool compact: false

    signal valueModified(int newValue)

    readonly property bool atMin: value <= from
    readonly property bool atMax: value >= to
    readonly property int effectiveStep: Math.max(1, Math.round(stepSize))

    implicitHeight: compact ? 28 : 36
    implicitWidth: Math.max(compact ? 70 : 96, contentRow.implicitWidth + (compact ? 6 : 10))
    radius: compact ? 7 : 9
    opacity: enabled ? 1.0 : 0.45

    color: !control.enabled
           ? theme.subtleColor
           : input.activeFocus
             ? theme.surfaceColor
             : minusArea.hovered || plusArea.hovered
               ? theme.surfaceHoverColor
               : theme.inputColor
    border.width: input.activeFocus ? 1.5 : 1
    border.color: input.activeFocus
                  ? theme.accentTextColor
                  : (minusArea.hovered || plusArea.hovered)
                    ? theme.accentBorderColor
                    : theme.borderColor

    Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
    Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

    function normalize(raw) {
        const step = effectiveStep
        const clamped = Math.max(from, Math.min(to, Math.round(raw)))
        // Snap to the grid anchored at `from` so 1..60 stays 1,4,7 when step=3.
        const snapped = from + Math.round((clamped - from) / step) * step
        return Math.max(from, Math.min(to, snapped))
    }

    function setValue(raw) {
        const next = normalize(raw)
        if (next === value) return
        value = next
        if (!input.activeFocus) input.text = String(next)
        valueModified(next)
    }

    function stepBy(delta) {
        if (!enabled) return
        control.forceActiveFocus()
        setValue(value + delta)
    }

    onValueChanged: {
        if (!input.activeFocus)
            input.text = String(value)
    }

    Component.onCompleted: input.text = String(value)

    RowLayout {
        id: contentRow
        anchors.fill: parent
        anchors.leftMargin: control.compact ? 2 : 4
        anchors.rightMargin: control.compact ? 2 : 4
        spacing: control.compact ? 1 : 2

        Rectangle {
            id: minusButton
            readonly property color clearHover: Qt.rgba(
                theme.surfaceHoverColor.r, theme.surfaceHoverColor.g, theme.surfaceHoverColor.b, 0.0)
            Layout.preferredWidth: control.compact ? 20 : 26
            Layout.fillHeight: true
            Layout.topMargin: control.compact ? 2 : 3
            Layout.bottomMargin: control.compact ? 2 : 3
            radius: control.compact ? 5 : 7
            color: (!control.enabled || control.atMin)
                   ? clearHover
                   : minusClick.pressed
                     ? theme.accentSoftColor
                     : minusArea.hovered
                       ? theme.surfaceHoverColor
                       : clearHover
            scale: (control.enabled && !control.atMin && minusClick.pressed) ? 0.90 : 1.0

            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
            Behavior on scale { NumberAnimation { duration: 100; easing.type: Easing.OutCubic } }

            HoverHandler {
                id: minusArea
                enabled: control.enabled && !control.atMin
                cursorShape: Qt.PointingHandCursor
            }
            MouseArea {
                id: minusClick
                anchors.fill: parent
                enabled: control.enabled && !control.atMin
                onClicked: control.stepBy(-control.effectiveStep)
            }
            FaIcon {
                anchors.centerIn: parent
                name: "minus"
                size: control.compact ? 9 : 10
                color: (control.enabled && !control.atMin) ? theme.textColor : theme.mutedTextColor

                Behavior on color { ColorAnimation { duration: 120 } }
            }
        }

        TextInput {
            id: input
            Layout.fillWidth: true
            Layout.preferredWidth: control.compact ? 24 : 34
            Layout.alignment: Qt.AlignVCenter
            verticalAlignment: TextInput.AlignVCenter
            horizontalAlignment: TextInput.AlignHCenter
            readOnly: !control.editable
            enabled: control.enabled
            selectByMouse: true
            font.pixelSize: control.compact ? 12 : 13
            color: control.enabled ? theme.textColor : theme.mutedTextColor
            selectionColor: theme.color
            selectedTextColor: theme.onAccentColor
            inputMethodHints: Qt.ImhDigitsOnly

            function commit() {
                const parsed = parseInt(text, 10)
                if (isNaN(parsed)) {
                    text = String(control.value)
                    return
                }
                const before = control.value
                control.setValue(parsed)
                // setValue() never rewrites the text while focused; keep the
                // field showing the committed (clamped) value.
                if (control.value !== parsed)
                    text = String(control.value)
                else if (before !== control.value)
                    text = String(control.value)
            }

            onActiveFocusChanged: {
                if (activeFocus) {
                    selectAll()
                } else if (!spinMenu.visible) {
                    commit()
                }
            }
            Keys.onUpPressed: (event) => { control.setValue(control.value + control.effectiveStep); event.accepted = true }
            Keys.onDownPressed: (event) => { control.setValue(control.value - control.effectiveStep); event.accepted = true }
            Keys.onReturnPressed: (event) => { commit(); event.accepted = true }
            Keys.onEnterPressed: (event) => { commit(); event.accepted = true }
            Keys.onEscapePressed: (event) => { text = String(control.value); event.accepted = true }

            TextContextMenuArea {
                editor: input
                contextMenu: spinMenu
            }
            AppContextMenu {
                id: spinMenu
                editor: input
                onClosed: if (!input.activeFocus) input.commit()
            }
        }

        Label {
            id: suffixLabel
            visible: control.suffix.length > 0
            text: control.suffix
            color: theme.mutedTextColor
            font.pixelSize: control.compact ? 10 : 11
        }

        Rectangle {
            id: plusButton
            readonly property color clearHover: Qt.rgba(
                theme.surfaceHoverColor.r, theme.surfaceHoverColor.g, theme.surfaceHoverColor.b, 0.0)
            Layout.preferredWidth: control.compact ? 20 : 26
            Layout.fillHeight: true
            Layout.topMargin: control.compact ? 2 : 3
            Layout.bottomMargin: control.compact ? 2 : 3
            radius: control.compact ? 5 : 7
            color: (!control.enabled || control.atMax)
                   ? clearHover
                   : plusClick.pressed
                     ? theme.accentSoftColor
                     : plusArea.hovered
                       ? theme.surfaceHoverColor
                       : clearHover
            scale: (control.enabled && !control.atMax && plusClick.pressed) ? 0.90 : 1.0

            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
            Behavior on scale { NumberAnimation { duration: 100; easing.type: Easing.OutCubic } }

            HoverHandler {
                id: plusArea
                enabled: control.enabled && !control.atMax
                cursorShape: Qt.PointingHandCursor
            }
            MouseArea {
                id: plusClick
                anchors.fill: parent
                enabled: control.enabled && !control.atMax
                onClicked: control.stepBy(control.effectiveStep)
            }
            FaIcon {
                anchors.centerIn: parent
                name: "plus"
                size: control.compact ? 9 : 10
                color: (control.enabled && !control.atMax) ? theme.textColor : theme.mutedTextColor

                Behavior on color { ColorAnimation { duration: 120 } }
            }
        }
    }
}
