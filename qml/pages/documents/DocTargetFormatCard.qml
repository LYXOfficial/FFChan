import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    property var page: null
    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: (i18n.locale, i18n.tr("docs.targetFormat"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        Item { Layout.fillWidth: true }
        PillButton {
            visible: page.formatPartitions.extra.length > 0
            text: page.showAllFormats
                  ? ((i18n.locale, i18n.tr("docs.lessFormats")) + " ▴")
                  : ((i18n.locale, i18n.tr("docs.moreFormats")) + " (+" + page.formatPartitions.extra.length + ") ▾")
            horizontalPadding: 8
            verticalPadding: 3
            onClicked: page.showAllFormats = !page.showAllFormats
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6

        Repeater {
            model: page.formatPartitions.primary
            delegate: PillButton {
                text: modelData.ext.toUpperCase()
                active: page.targetIndex === modelData.idx
                horizontalPadding: 10
                verticalPadding: 4
                onClicked: {
                    page.targetIndex = modelData.idx
                    page.updateOutputSuggestion()
                    page.markParamsDirty()
                }
            }
        }
    }

    Flow {
        visible: page.showAllFormats && page.formatPartitions.extra.length > 0
        Layout.fillWidth: true
        spacing: 6

        Repeater {
            model: page.formatPartitions.extra
            delegate: PillButton {
                text: modelData.ext.toUpperCase()
                active: page.targetIndex === modelData.idx
                horizontalPadding: 10
                verticalPadding: 4
                onClicked: {
                    page.targetIndex = modelData.idx
                    page.updateOutputSuggestion()
                    page.markParamsDirty()
                }
            }
        }
    }
    // Contextual Missing Engine Hint (only shown when the selected format pair benefits from an external engine)
    Rectangle {
        visible: page.missingEngineHint.length > 0
        Layout.fillWidth: true
        implicitHeight: hintRow.implicitHeight + 14
        radius: 10
        color: theme.accentSoftColor
        border.width: 1
        border.color: theme.accentBorderColor

        RowLayout {
            id: hintRow
            anchors.left: parent.left; anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 10; anchors.rightMargin: 8
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: page.missingEngineHint
                color: theme.accentTextColor
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            PillButton {
                text: (i18n.locale, i18n.tr("docs.goToSettings"))
                horizontalPadding: 8
                verticalPadding: 3
                onClicked: page.openSettings()
            }
        }
    }
}
