import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// PDF metadata card: raw tag list plus custom tag editor.
Card {
    required property var page
    required property var card

    visible: !card.isEncrypted
    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 0

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        MouseArea {
            Layout.fillWidth: true
            implicitHeight: pdfRawHdr.implicitHeight
            cursorShape: Qt.PointingHandCursor
            onClicked: card.showAllTags = !card.showAllTags

            RowLayout {
                id: pdfRawHdr
                anchors.left: parent.left
                anchors.right: parent.right
                spacing: 6

                FaIcon {
                    name: "chevron-right"
                    size: 11
                    color: theme.mutedTextColor
                    rotation: card.showAllTags ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                }
                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("pictures.exif.allTags")) + " (" + card.totalRawTagCount + ")"
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }
            }
        }

        DocPdfMetaResetButton {
            visible: card.isPdfTarget
            dirty: Object.keys(page.pdfMetaRawEdits).length > 0 || page.pdfMetaCustomTags.length > 0
            onTriggered: page.resetAllPdfMetaRawEdits()
        }
    }

    Item {
        id: pdfBodyClip
        Layout.fillWidth: true
        Layout.topMargin: card.showAllTags ? 6 : 0
        Layout.preferredHeight: card.showAllTags ? pdfBodyCol.implicitHeight : 0
        clip: true
        visible: height > 0.5 || card.showAllTags
        opacity: card.showAllTags ? 1.0 : 0.0

        Behavior on Layout.topMargin { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        Behavior on Layout.preferredHeight { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

        ColumnLayout {
            id: pdfBodyCol
            width: parent.width
            spacing: 6

            AppTextField {
                visible: card.allTags.length > 8
                Layout.fillWidth: true
                implicitHeight: 30
                font.pixelSize: 11
                text: card.tagFilter
                placeholderText: (i18n.locale, i18n.tr("convert.meta.searchPlaceholder"))
                onTextEdited: card.tagFilter = text
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

        Repeater {
            model: card.allTags
            delegate: Rectangle {
                id: pdfTagRow
                readonly property string rowKey: String(modelData.key || "")
                readonly property var editEntry: page.pdfMetaRawEdits[rowKey] || null
                readonly property bool isRemoved: editEntry ? (editEntry.removed === true) : false
                readonly property string q: card.tagFilter.trim().toLowerCase()
                readonly property bool matches: q.length === 0
                                                || rowKey.toLowerCase().indexOf(q) !== -1
                                                || String(modelData.value || "").toLowerCase().indexOf(q) !== -1
                visible: matches
                Layout.fillWidth: true
                implicitHeight: 32
                radius: 7
                color: theme.surfaceColor
                border.width: 1
                border.color: editEntry ? theme.accentBorderColor : theme.borderColor
                opacity: isRemoved ? 0.45 : 1.0

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 7
                    anchors.rightMargin: 4
                    spacing: 5

                    Label {
                        text: pdfTagRow.rowKey
                        color: theme.textColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.strikeout: pdfTagRow.isRemoved
                        elide: Text.ElideRight
                        Layout.preferredWidth: 100
                    }

                    AppTextField {
                        id: pdfRawValField
                        Layout.fillWidth: true
                        implicitHeight: 24
                        font.pixelSize: 11
                        enabled: card.isPdfTarget && !pdfTagRow.isRemoved
                        text: String(modelData.rawValue || "")
                        onTextEdited: page.setPdfMetaRawEdit(pdfTagRow.rowKey, text, false)

                        Connections {
                            target: page
                            function onPdfMetaSyncRevisionChanged() {
                                const ed = page.pdfMetaRawEdits[pdfTagRow.rowKey]
                                pdfRawValField.text = ed ? String(ed.value || "") : String(modelData.rawValue || "")
                            }
                        }
                    }

                    DocPdfMetaResetButton {
                        visible: card.isPdfTarget
                        dirty: pdfTagRow.editEntry !== null
                        onTriggered: page.restorePdfMetaRawEdit(pdfTagRow.rowKey)
                    }

                    PillButton {
                        visible: card.isPdfTarget
                        iconName: pdfTagRow.isRemoved ? "undo" : "trash"
                        verticalPadding: 2
                        horizontalPadding: 6
                        boldWhenActive: false
                        onClicked: {
                            if (pdfTagRow.isRemoved)
                                page.restorePdfMetaRawEdit(pdfTagRow.rowKey)
                            else
                                page.setPdfMetaRawEdit(pdfTagRow.rowKey, "", true)
                        }
                    }
                }

                HoverHandler { id: pdfTagHover }
                HelpToolTip {
                    visible: pdfTagHover.hovered
                    text: "/" + pdfTagRow.rowKey + ": " + (modelData.value || "")
                }
            }
        }

        Repeater {
            model: page.pdfMetaCustomTags
            delegate: Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: 7
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.accentBorderColor

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 7
                    anchors.rightMargin: 4
                    spacing: 6

                    Label {
                        text: modelData.key || ""
                        color: theme.accentTextColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.preferredWidth: 100
                    }

                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 24
                        font.pixelSize: 11
                        enabled: card.isPdfTarget
                        text: String(modelData.value || "")
                        onTextEdited: page.updatePdfMetaCustomTagValue(index, text)
                    }

                    PillButton {
                        visible: card.isPdfTarget
                        iconName: "times"
                        verticalPadding: 2
                        horizontalPadding: 6
                        boldWhenActive: false
                        onClicked: page.removePdfMetaCustomTag(index)
                    }
                }
            }
        }

        RowLayout {
            visible: card.isPdfTarget
            Layout.fillWidth: true
            Layout.topMargin: 2
            spacing: 4

            AppTextField {
                Layout.preferredWidth: 100
                implicitHeight: 28
                font.pixelSize: 11
                text: card.newTagKey
                placeholderText: (i18n.locale, i18n.tr("convert.meta.customKeyPlaceholder"))
                onTextEdited: card.newTagKey = text
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 28
                font.pixelSize: 11
                text: card.newTagValue
                placeholderText: (i18n.locale, i18n.tr("pictures.exif.customValPlaceholder"))
                onTextEdited: card.newTagValue = text
                onAccepted: {
                    if (page.addPdfMetaCustomTag(card.newTagKey, card.newTagValue)) {
                        card.newTagKey = ""
                        card.newTagValue = ""
                    }
                }
            }
            PillButton {
                iconName: "plus"
                verticalPadding: 3
                horizontalPadding: 7
                boldWhenActive: false
                enabled: card.newTagKey.trim().length > 0
                onClicked: {
                    if (page.addPdfMetaCustomTag(card.newTagKey, card.newTagValue)) {
                        card.newTagKey = ""
                        card.newTagValue = ""
                    }
                }
            }
        }
            }
        }
    }
}
