import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Transparent Alpha Replacement (shown when converting to non-alpha JPG/BMP/PPM/no-alpha GIF/RGB24 PNG)

ColumnLayout {
    required property var page
    visible: page.isNonAlphaFormat() && page.outputMayHaveTransparency
    Layout.fillWidth: true; spacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        Label { text: (i18n.locale, i18n.tr("pictures.alphaFill")); color: theme.mutedTextColor; font.pixelSize: 12 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.alphaFill")) }
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 6
        PillButton {
            text: (i18n.locale, i18n.tr("pictures.alphaSolid"))
            active: page.alphaFillMode === "color"
            verticalPadding: 5; horizontalPadding: 10
            onClicked: { page.alphaFillMode = "color"; page.hasUnsavedChanges = true }
        }
        PillButton {
            text: (i18n.locale, i18n.tr("pictures.alphaChecker"))
            active: page.alphaFillMode === "checker"
            verticalPadding: 5; horizontalPadding: 10
            onClicked: { page.alphaFillMode = "checker"; page.hasUnsavedChanges = true }
        }
        Item { Layout.fillWidth: true }
        Rectangle {
            visible: page.alphaFillMode === "color"
            Layout.preferredWidth: 26; Layout.preferredHeight: 26; radius: 7
            color: page.alphaFillColor
            border.width: 1; border.color: theme.borderColor
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: page.openColorPicker("alphaFill", page.alphaFillColor)
            }
        }
    }
}
