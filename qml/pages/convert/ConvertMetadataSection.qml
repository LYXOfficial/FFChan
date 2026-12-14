import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- SUB-TAB 5: VIDEO / AUDIO CONTAINER METADATA INSPECTOR & EDITOR ---
ColumnLayout {
    id: metaSection
    required property var page

    component FieldResetBtn : Rectangle {
        id: rstBtn
        property bool dirty: false
        signal triggered()
        implicitWidth: 18
        implicitHeight: 18
        radius: 5
        color: rstBtn.dirty && rstMa.containsMouse ? theme.accentSoftColor : Qt.rgba(0, 0, 0, 0)
        opacity: rstBtn.dirty ? 1.0 : 0.3

        FaIcon {
            anchors.centerIn: parent
            name: "undo"
            size: 9
            color: rstBtn.dirty ? theme.accentTextColor : theme.mutedTextColor
        }

        MouseArea {
            id: rstMa
            anchors.fill: parent
            enabled: rstBtn.dirty
            hoverEnabled: true
            cursorShape: rstBtn.dirty ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: rstBtn.triggered()
        }

        HelpToolTip {
            visible: rstBtn.dirty && rstMa.containsMouse
            text: (i18n.locale, i18n.tr("pictures.exif.resetField"))
        }
    }

    property bool showAllTags: false
    property string tagFilter: ""
    property string newTagKey: ""
    property string newTagValue: ""

    readonly property var metaTags: (page.mediaInfo && page.mediaInfo.metadataTags) ? page.mediaInfo.metadataTags : []
    readonly property int totalRawTagCount: metaTags.length + (page.metaCustomTags ? page.metaCustomTags.length : 0)

    visible: page.inspectorTab === 5
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true
    spacing: 12

    // Empty state
    Card {
        visible: page.inputPath.length === 0
        Layout.fillWidth: true
        subtle: true
        contentPadding: 14
        contentSpacing: 6

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("convert.meta.emptyPrompt"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
    }

    ColumnLayout {
        visible: page.inputPath.length > 0
        Layout.fillWidth: true
        spacing: 12

        // 1. Summary, Strip toggle & Quick actions
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 11
            contentSpacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    text: metaSection.metaTags.length > 0
                          ? (i18n.locale, i18n.tr("convert.meta.summaryHas")).replace("%1", String(metaSection.metaTags.length))
                          : (i18n.locale, i18n.tr("convert.meta.summaryNone"))
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                Rectangle {
                    radius: 6
                    color: theme.accentSoftColor
                    implicitWidth: contPillLabel.implicitWidth + 12
                    implicitHeight: 20

                    Label {
                        id: contPillLabel
                        anchors.centerIn: parent
                        text: page.currentContainer().toUpperCase()
                        color: theme.accentTextColor
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                }
            }

            Label {
                visible: page.batchMode
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr("convert.meta.batchHint"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }

            RowLayout {
                Layout.fillWidth: true
                enabled: page.batchMode || metaSection.metaTags.length > 0
                opacity: enabled ? 1.0 : 0.45
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.stripMeta")); color: theme.textColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.stripMeta")) }
                AppSwitch {
                    id: stripMetaSwitch
                    checked: false
                    onToggled: {
                        if (checked && page.metaMode === "preserve") {
                            page.metaMode = "clear"
                        }
                        page.markParamsDirty()
                    }
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: 6

                PillButton {
                    iconName: "undo"
                    text: (i18n.locale, i18n.tr("convert.meta.reset"))
                    verticalPadding: 4
                    horizontalPadding: 9
                    boldWhenActive: false
                    onClicked: {
                        stripMetaSwitch.checked = false
                        page.syncMetadataFromMediaInfo()
                        page.markParamsDirty()
                    }
                }
                PillButton {
                    iconName: "eraser"
                    text: (i18n.locale, i18n.tr("convert.meta.clearDevice"))
                    verticalPadding: 4
                    horizontalPadding: 9
                    boldWhenActive: false
                    onClicked: page.clearDeviceAndLocationMetadata()
                }
                PillButton {
                    iconName: "trash"
                    text: (i18n.locale, i18n.tr("pictures.exif.clearAll"))
                    verticalPadding: 4
                    horizontalPadding: 9
                    boldWhenActive: false
                    onClicked: {
                        if (stripMetaSwitch.enabled) stripMetaSwitch.checked = true
                        page.clearAllMetadataFields()
                    }
                }
            }
        }

        // 2. All Parsed & Custom Raw Tags Editor (collapsed by default)
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 11
            contentSpacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                MouseArea {
                    Layout.fillWidth: true
                    implicitHeight: metaHeaderRow.implicitHeight
                    cursorShape: Qt.PointingHandCursor
                    onClicked: metaSection.showAllTags = !metaSection.showAllTags

                    RowLayout {
                        id: metaHeaderRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        spacing: 6

                        FaIcon {
                            name: metaSection.showAllTags ? "chevron-down" : "chevron-right"
                            size: 11
                            color: theme.mutedTextColor
                        }
                        Label {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("pictures.exif.allTags")) + " (" + metaSection.totalRawTagCount + ")"
                            color: theme.textColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                }

                FieldResetBtn {
                    dirty: Object.keys(page.metaRawEdits).length > 0 || page.metaCustomTags.length > 0
                    onTriggered: page.resetAllMetaRawEdits()
                }
            }

            AppTextField {
                visible: metaSection.showAllTags && metaSection.metaTags.length > 8
                Layout.fillWidth: true
                implicitHeight: 30
                font.pixelSize: 11
                text: metaSection.tagFilter
                placeholderText: (i18n.locale, i18n.tr("convert.meta.searchPlaceholder"))
                onTextEdited: metaSection.tagFilter = text
            }

            ColumnLayout {
                visible: metaSection.showAllTags
                Layout.fillWidth: true
                spacing: 4

                Repeater {
                    model: metaSection.metaTags
                    delegate: Rectangle {
                        id: metaTagRow
                        readonly property int sIdx: modelData.streamIndex !== undefined ? Number(modelData.streamIndex) : -1
                        readonly property string tagKey: String(modelData.key || "")
                        readonly property string rowKey: page.metaRawKeyFor(sIdx, tagKey)
                        readonly property var editEntry: page.metaRawEdits[rowKey] || null
                        readonly property bool isRemoved: editEntry ? (editEntry.removed === true) : false
                        readonly property string q: metaSection.tagFilter.trim().toLowerCase()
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

                            FieldResetBtn {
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
                        text: metaSection.newTagKey
                        placeholderText: (i18n.locale, i18n.tr("convert.meta.customKeyPlaceholder"))
                        onTextEdited: metaSection.newTagKey = text
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 28
                        font.pixelSize: 11
                        text: metaSection.newTagValue
                        placeholderText: (i18n.locale, i18n.tr("pictures.exif.customValPlaceholder"))
                        onTextEdited: metaSection.newTagValue = text
                        onAccepted: {
                            if (page.addMetaCustomTag(metaSection.newTagKey, metaSection.newTagValue)) {
                                metaSection.newTagKey = ""
                                metaSection.newTagValue = ""
                            }
                        }
                    }
                    PillButton {
                        iconName: "plus"
                        verticalPadding: 3
                        horizontalPadding: 7
                        boldWhenActive: false
                        enabled: metaSection.newTagKey.trim().length > 0
                        onClicked: {
                            if (page.addMetaCustomTag(metaSection.newTagKey, metaSection.newTagValue)) {
                                metaSection.newTagKey = ""
                                metaSection.newTagValue = ""
                            }
                        }
                    }
                }
            }
        }

        // 3. Content Metadata
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 11
            contentSpacing: 8

            Label {
                text: (i18n.locale, i18n.tr("convert.meta.contentSection"))
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.title")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { dirty: page.metaTitle !== (page.origMetaFields.title || ""); onTriggered: { page.metaTitle = page.origMetaFields.title || ""; page.markMetadataEdited() } }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    text: page.metaTitle
                    onTextEdited: { page.metaTitle = text; page.markMetadataEdited() }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.artist")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaArtist !== (page.origMetaFields.artist || ""); onTriggered: { page.metaArtist = page.origMetaFields.artist || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaArtist
                        onTextEdited: { page.metaArtist = text; page.markMetadataEdited() }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.album")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaAlbum !== (page.origMetaFields.album || ""); onTriggered: { page.metaAlbum = page.origMetaFields.album || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaAlbum
                        onTextEdited: { page.metaAlbum = text; page.markMetadataEdited() }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.albumArtist")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaAlbumArtist !== (page.origMetaFields.albumArtist || ""); onTriggered: { page.metaAlbumArtist = page.origMetaFields.albumArtist || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaAlbumArtist
                        onTextEdited: { page.metaAlbumArtist = text; page.markMetadataEdited() }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Label { text: (i18n.locale, i18n.tr("convert.meta.date")); color: theme.mutedTextColor; font.pixelSize: 11 }
                        Item { Layout.fillWidth: true }
                        FieldResetBtn { dirty: page.metaDate !== (page.origMetaFields.date || ""); onTriggered: { page.metaDate = page.origMetaFields.date || ""; page.markMetadataEdited() } }
                        PillButton {
                            iconName: "clock"
                            text: (i18n.locale, i18n.tr("pictures.exif.now"))
                            verticalPadding: 1
                            horizontalPadding: 6
                            onClicked: {
                                page.metaDate = Qt.formatDateTime(new Date(), "yyyy-MM-dd")
                                page.markMetadataEdited()
                            }
                        }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaDate
                        placeholderText: "2026-12-14"
                        onTextEdited: { page.metaDate = text; page.markMetadataEdited() }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.genre")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaGenre !== (page.origMetaFields.genre || ""); onTriggered: { page.metaGenre = page.origMetaFields.genre || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaGenre
                        onTextEdited: { page.metaGenre = text; page.markMetadataEdited() }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.track")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaTrack !== (page.origMetaFields.track || ""); onTriggered: { page.metaTrack = page.origMetaFields.track || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaTrack
                        placeholderText: "1/12"
                        onTextEdited: { page.metaTrack = text; page.markMetadataEdited() }
                    }
                }
            }
        }

        // 4. Rights & Description
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 11
            contentSpacing: 8

            Label {
                text: (i18n.locale, i18n.tr("convert.meta.rightsSection"))
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.copyright")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaCopyright !== (page.origMetaFields.copyright || ""); onTriggered: { page.metaCopyright = page.origMetaFields.copyright || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaCopyright
                        onTextEdited: { page.metaCopyright = text; page.markMetadataEdited() }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.encoder")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaEncoder !== (page.origMetaFields.encoder || ""); onTriggered: { page.metaEncoder = page.origMetaFields.encoder || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaEncoder
                        onTextEdited: { page.metaEncoder = text; page.markMetadataEdited() }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.description")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { dirty: page.metaDescription !== (page.origMetaFields.description || ""); onTriggered: { page.metaDescription = page.origMetaFields.description || ""; page.markMetadataEdited() } }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    text: page.metaDescription
                    onTextEdited: { page.metaDescription = text; page.markMetadataEdited() }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.userComment")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { dirty: page.metaComment !== (page.origMetaFields.comment || ""); onTriggered: { page.metaComment = page.origMetaFields.comment || ""; page.markMetadataEdited() } }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    text: page.metaComment
                    onTextEdited: { page.metaComment = text; page.markMetadataEdited() }
                }
            }
        }

        // 5. Location & Device (GPS / Camera)
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 11
            contentSpacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    text: (i18n.locale, i18n.tr("convert.meta.deviceSection"))
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.metaLocation")) }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.location")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { dirty: page.metaLocation !== (page.origMetaFields.location || ""); onTriggered: { page.metaLocation = page.origMetaFields.location || ""; page.markMetadataEdited() } }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    text: page.metaLocation
                    placeholderText: "+39.9042+116.4074/"
                    onTextEdited: { page.metaLocation = text; page.markMetadataEdited() }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.make")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaMake !== (page.origMetaFields.make || ""); onTriggered: { page.metaMake = page.origMetaFields.make || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaMake
                        onTextEdited: { page.metaMake = text; page.markMetadataEdited() }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.model")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { dirty: page.metaModel !== (page.origMetaFields.model || ""); onTriggered: { page.metaModel = page.origMetaFields.model || ""; page.markMetadataEdited() } }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        text: page.metaModel
                        onTextEdited: { page.metaModel = text; page.markMetadataEdited() }
                    }
                }
            }
        }
    }

    Component.onCompleted: {
        page.stripMetaSwitch = stripMetaSwitch
    }
}
