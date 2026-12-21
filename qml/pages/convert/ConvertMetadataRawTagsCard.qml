import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Container metadata tab: all parsed tags plus custom raw tag editor.
Card {
    required property var page
    required property var section

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 0

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        MouseArea {
            Layout.fillWidth: true
            implicitHeight: metaHeaderRow.implicitHeight
            cursorShape: Qt.PointingHandCursor
            onClicked: section.showAllTags = !section.showAllTags

            RowLayout {
                id: metaHeaderRow
                anchors.left: parent.left
                anchors.right: parent.right
                spacing: 6

                FaIcon {
                    name: "chevron-right"
                    size: 11
                    color: theme.mutedTextColor
                    rotation: section.showAllTags ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                }
                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("pictures.exif.allTags")) + " (" + section.totalRawTagCount + ")"
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }
            }
        }

        ConvertMetadataResetButton {
            dirty: Object.keys(page.metaRawEdits).length > 0 || page.metaCustomTags.length > 0
            onTriggered: page.resetAllMetaRawEdits()
        }
    }

    Item {
        id: metaBodyClip
        Layout.fillWidth: true
        Layout.topMargin: section.showAllTags ? 6 : 0
        Layout.preferredHeight: section.showAllTags ? metaBodyCol.implicitHeight : 0
        clip: true
        visible: height > 0.5 || section.showAllTags
        opacity: section.showAllTags ? 1.0 : 0.0

        Behavior on Layout.topMargin { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        Behavior on Layout.preferredHeight { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

        ColumnLayout {
            id: metaBodyCol
            width: parent.width
            spacing: 6

            AppTextField {
                visible: section.metaTags.length > 8
                Layout.fillWidth: true
                implicitHeight: 30
                font.pixelSize: 11
                text: section.tagFilter
                placeholderText: (i18n.locale, i18n.tr("convert.meta.searchPlaceholder"))
                onTextEdited: section.tagFilter = text
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

        Repeater {
            model: section.metaTags
            delegate: Rectangle {
                id: metaTagRow
                readonly property int sIdx: modelData.streamIndex !== undefined ? Number(modelData.streamIndex) : -1
                readonly property string tagKey: String(modelData.key || "")
                readonly property string rowKey: page.metaRawKeyFor(sIdx, tagKey)
                readonly property var editEntry: page.metaRawEdits[rowKey] || null
                readonly property bool isRemoved: editEntry ? (editEntry.removed === true) : false
                readonly property string q: section.tagFilter.trim().toLowerCase()
                readonly property bool matches: q.length === 0
                                                || tagKey.toLowerCase().indexOf(q) !== -1
                                                || String(modelData.value || "").toLowerCase().indexOf(q) !== -1
                                                || String(modelData.scope || "").toLowerCase().indexOf(q) !== -1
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
                        text: (metaTagRow.sIdx >= 0 ? ("#" + metaTagRow.sIdx + " ") : "") + metaTagRow.tagKey
                        color: theme.textColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.strikeout: metaTagRow.isRemoved
                        elide: Text.ElideRight
                        Layout.preferredWidth: 102
                    }

                    AppTextField {
                        id: metaRawValField
                        Layout.fillWidth: true
                        implicitHeight: 24
                        font.pixelSize: 11
                        enabled: !metaTagRow.isRemoved
                        text: String(modelData.value || "")
                        onTextEdited: page.setMetaRawEdit(metaTagRow.sIdx, metaTagRow.tagKey, text, false)

                        Connections {
                            target: page
                            function onMetaSyncRevisionChanged() {
                                const ed = page.metaRawEdits[metaTagRow.rowKey]
                                metaRawValField.text = ed ? String(ed.value || "") : String(modelData.value || "")
                            }
                        }
                    }

                    ConvertMetadataResetButton {
                        dirty: metaTagRow.editEntry !== null
                        onTriggered: page.restoreMetaRawEdit(metaTagRow.rowKey)
                    }

                    PillButton {
                        iconName: metaTagRow.isRemoved ? "undo" : "trash"
                        verticalPadding: 2
                        horizontalPadding: 6
                        boldWhenActive: false
                        onClicked: {
                            if (metaTagRow.isRemoved)
                                page.restoreMetaRawEdit(metaTagRow.rowKey)
                            else
                                page.setMetaRawEdit(metaTagRow.sIdx, metaTagRow.tagKey, "", true)
                        }
                    }
                }

                HoverHandler { id: metaTagHover }
                HelpToolTip {
                    visible: metaTagHover.hovered
                    text: (modelData.scope || "") + " · " + metaTagRow.tagKey + ": " + (modelData.value || "")
                }
            }
        }

        // Custom added raw tags
        Repeater {
            model: page.metaCustomTags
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
                        Layout.preferredWidth: 108
                    }

                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 24
                        font.pixelSize: 11
                        text: String(modelData.value || "")
                        onTextEdited: page.updateMetaCustomTagValue(index, text)
                    }

                    PillButton {
                        iconName: "times"
                        verticalPadding: 2
                        horizontalPadding: 6
                        boldWhenActive: false
                        onClicked: page.removeMetaCustomTag(index)
                    }
                }
            }
        }

        // Add custom raw tag bar
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2
            spacing: 4

            AppTextField {
                Layout.preferredWidth: 108
                implicitHeight: 28
                font.pixelSize: 11
                text: section.newTagKey
                placeholderText: (i18n.locale, i18n.tr("convert.meta.customKeyPlaceholder"))
                onTextEdited: section.newTagKey = text
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 28
                font.pixelSize: 11
                text: section.newTagValue
                placeholderText: (i18n.locale, i18n.tr("pictures.exif.customValPlaceholder"))
                onTextEdited: section.newTagValue = text
                onAccepted: {
                    if (page.addMetaCustomTag(section.newTagKey, section.newTagValue)) {
                        section.newTagKey = ""
                        section.newTagValue = ""
                    }
                }
            }
            PillButton {
                iconName: "plus"
                verticalPadding: 3
                horizontalPadding: 7
                boldWhenActive: false
                enabled: section.newTagKey.trim().length > 0
                onClicked: {
                    if (page.addMetaCustomTag(section.newTagKey, section.newTagValue)) {
                        section.newTagKey = ""
                        section.newTagValue = ""
                    }
                }
            }
        }
            }
        }
    }
}
