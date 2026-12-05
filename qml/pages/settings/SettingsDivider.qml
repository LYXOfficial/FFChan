import QtQuick

// One hairline row separator. Settings cards draw these between rows and under
// the card header so every card has the same internal rhythm.
Rectangle {
    implicitHeight: 1
    color: theme.borderColor
}
