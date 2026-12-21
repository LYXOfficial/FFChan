import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// EXIF tab: all parsed EXIF tags plus custom raw tag editor.
Card {
    required property var page
    required property var tab

    Layout.fillWidth: true
    subtle: true
    contentPadding: 11
    contentSpacing: 0

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        MouseArea {
            Layout.fillWidth: true
            implicitHeight: headerRow.implicitHeight
            cursorShape: Qt.PointingHandCursor
            onClicked: tab.showAllTags = !tab.showAllTags

            RowLayout {
                id: headerRow
                anchors.left: parent.left
                anchors.right: parent.right
                spacing: 6

                FaIcon {
                    name: "chevron-right"
                    size: 11
                    color: theme.mutedTextColor
                    rotation: tab.showAllTags ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                }
                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("pictures.exif.allTags")) + " (" + tab.totalRawTagCount + ")"
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }
            }
        }

        PicturesExifResetButton {
            enabled: page.exifWritable
            dirty: Object.keys(page.exifRawEdits).length > 0 || page.exifCustomTags.length > 0
            onTriggered: page.resetAllExifRawEdits()
        }
    }

    Item {
        id: exifBodyClip
        Layout.fillWidth: true
        Layout.topMargin: tab.showAllTags ? 6 : 0
        Layout.preferredHeight: tab.showAllTags ? exifBodyCol.implicitHeight : 0
        clip: true
        visible: height > 0.5 || tab.showAllTags
        opacity: tab.showAllTags ? 1.0 : 0.0

        Behavior on Layout.topMargin { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        Behavior on Layout.preferredHeight { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

        ColumnLayout {
            id: exifBodyCol
            width: parent.width
            spacing: 6

            AppTextField {
                visible: tab.allTags.length > 8
                Layout.fillWidth: true
                implicitHeight: 30
                font.pixelSize: 11
                text: tab.tagFilter
                placeholderText: (i18n.locale, i18n.tr("pictures.exif.searchPlaceholder"))
                onTextEdited: tab.tagFilter = text
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

        Repeater {
            model: tab.allTags
            delegate: Rectangle {
                id: rawTagRow
                readonly property string rowKey: (modelData.ifd || "IFD0") + ":" + (modelData.tagHex || "")
                readonly property var editEntry: page.exifRawEdits[rowKey] || null
                readonly property bool isRemoved: editEntry ? (editEntry.removed === true) : false
                readonly property bool isEditable: modelData.editable === true
                readonly property string q: tab.tagFilter.trim().toLowerCase()
                readonly property bool matches: q.length === 0
                                                || String(modelData.name || "").toLowerCase().indexOf(q) !== -1
                                                || String(modelData.value || "").toLowerCase().indexOf(q) !== -1
                                                || String(modelData.tagHex || "").toLowerCase().indexOf(q) !== -1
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
                    spacing: 6

                    Label {
                        text: modelData.name || ""
                        color: theme.textColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.strikeout: rawTagRow.isRemoved
                        elide: Text.ElideRight
                        Layout.preferredWidth: 112
                    }

                    AppTextField {
                        id: rawValField
                        visible: rawTagRow.isEditable
                        Layout.fillWidth: true
                        implicitHeight: 24
                        font.pixelSize: 11
                        readOnly: !page.exifWritable || rawTagRow.isRemoved
                        enabled: !rawTagRow.isRemoved
                        text: String(modelData.rawValue !== undefined ? modelData.rawValue : (modelData.value || ""))
                        onTextEdited: if (page.exifWritable) page.setExifRawEdit(modelData.ifd, modelData.tagHex, modelData.type, text, false)

                        Connections {
                            target: page
                            function onExifSyncRevisionChanged() {
                                const ed = page.exifRawEdits[rawTagRow.rowKey]
                                rawValField.text = ed ? String(ed.value || "")
                                                      : String(modelData.rawValue !== undefined ? modelData.rawValue : (modelData.value || ""))
                            }
                        }
                    }

                    Label {
                        visible: !rawTagRow.isEditable
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignRight
                        text: modelData.value || ""
                        color: theme.mutedTextColor
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }

                    PicturesExifResetButton {
                        enabled: page.exifWritable
                        dirty: rawTagRow.editEntry !== null
                        onTriggered: page.restoreExifRawEdit(rawTagRow.rowKey)
                    }

                    PillButton {
                        iconName: rawTagRow.isRemoved ? "undo" : "trash"
                        verticalPadding: 2
                        horizontalPadding: 6
                        boldWhenActive: false
                        enabled: page.exifWritable
                        onClicked: {
                            if (rawTagRow.isRemoved)
                                page.restoreExifRawEdit(rawTagRow.rowKey)
                            else
                                page.setExifRawEdit(modelData.ifd, modelData.tagHex, modelData.type, "", true)
                        }
                    }
                }

                HoverHandler { id: tagRowHover }
                HelpToolTip {
                    visible: tagRowHover.hovered
                    text: (modelData.ifd || "") + " · " + (modelData.tagHex || "") + " [" + (modelData.type || "") + "] " + (modelData.name || "") + ": " + (modelData.value || "")
                }
            }
        }

        // Custom added EXIF tags
        Repeater {
            model: page.exifCustomTags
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
                        text: (modelData.ifd || "IFD0") + ":" + (modelData.tagHex || "")
                        color: theme.accentTextColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.preferredWidth: 112
                    }

                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 24
                        font.pixelSize: 11
                        readOnly: !page.exifWritable
                        text: String(modelData.value || "")
                        onTextEdited: if (page.exifWritable) page.updateExifCustomTagValue(index, text)
                    }

                    PillButton {
                        iconName: "times"
                        verticalPadding: 2
                        horizontalPadding: 6
                        boldWhenActive: false
                        enabled: page.exifWritable
                        onClicked: page.removeExifCustomTag(index)
                    }
                }
            }
        }

        // Add custom raw EXIF tag form
        ColumnLayout {
            visible: page.exifWritable
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 4

            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                AppComboBox {
                    Layout.preferredWidth: 86
                    implicitHeight: 28
                    model: tab.ifdChoices
                    currentIndex: Math.max(0, tab.ifdChoices.indexOf(tab.newTagIfd))
                    onActivated: (idx) => { tab.newTagIfd = tab.ifdChoices[idx] }
                }

                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 28
                    font.pixelSize: 11
                    text: tab.newTagSpec
                    placeholderText: (i18n.locale, i18n.tr("pictures.exif.customTagPlaceholder"))
                    onTextEdited: tab.newTagSpec = text
                }

                AppComboBox {
                    Layout.preferredWidth: 92
                    implicitHeight: 28
                    model: tab.typeChoices
                    currentIndex: Math.max(0, tab.typeChoices.indexOf(tab.newTagType))
                    onActivated: (idx) => { tab.newTagType = tab.typeChoices[idx] }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 28
                    font.pixelSize: 11
                    text: tab.newTagValue
                    placeholderText: (i18n.locale, i18n.tr("pictures.exif.customValPlaceholder"))
                    onTextEdited: tab.newTagValue = text
                    onAccepted: {
                        if (page.addExifCustomTag(tab.newTagIfd, tab.newTagSpec, tab.newTagType, tab.newTagValue)) {
                            tab.newTagSpec = ""
                            tab.newTagValue = ""
                        }
                    }
                }

                PillButton {
                    iconName: "plus"
                    text: (i18n.locale, i18n.tr("pictures.exif.addTag"))
                    verticalPadding: 3
                    horizontalPadding: 8
                    boldWhenActive: false
                    enabled: tab.newTagSpec.trim().length > 0
                    onClicked: {
                        if (page.addExifCustomTag(tab.newTagIfd, tab.newTagSpec, tab.newTagType, tab.newTagValue)) {
                            tab.newTagSpec = ""
                            tab.newTagValue = ""
                        }
                    }
                }
            }
        }
            }
        }
    }
}
