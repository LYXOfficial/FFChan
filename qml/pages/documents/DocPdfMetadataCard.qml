import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// PDF Metadata Inspector & Editor card (shown when input or target is PDF).
ColumnLayout {
    id: pdfMetaCard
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

    readonly property var metaInfo: page.pdfMetaInfo || ({})
    readonly property bool isPdfInput: page.inputPath.length > 0 && sysfetch.fileExtension(page.inputPath).toLowerCase() === "pdf"
    readonly property bool isPdfTarget: page.currentTargetExt().toLowerCase() === "pdf"
    readonly property bool isEncrypted: metaInfo.encrypted === true
    readonly property var allTags: metaInfo.allTags || []
    readonly property int totalRawTagCount: allTags.length + (page.pdfMetaCustomTags ? page.pdfMetaCustomTags.length : 0)
    readonly property bool canStrip: page.batchMode || !isPdfInput || allTags.length > 0

    spacing: 10

    // 1. Summary, Strip Toggle & Quick Actions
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
                text: pdfMetaCard.isPdfInput
                      ? (pdfMetaCard.allTags.length > 0
                         ? (i18n.locale, i18n.tr("docs.pdfMeta.summaryHas")).replace("%1", String(pdfMetaCard.allTags.length))
                         : (i18n.locale, i18n.tr("docs.pdfMeta.summaryNone")))
                      : (i18n.locale, i18n.tr("docs.pdfMeta.targetHint"))
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            Rectangle {
                radius: 6
                color: theme.accentSoftColor
                implicitWidth: pdfBadgeLbl.implicitWidth + 12
                implicitHeight: 20
                Label {
                    id: pdfBadgeLbl
                    anchors.centerIn: parent
                    text: "PDF"
                    color: theme.accentTextColor
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }
            }
        }

        Label {
            visible: pdfMetaCard.isEncrypted
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("docs.pdfMeta.encryptedHint"))
            color: "#E54D42"
            font.pixelSize: 11
        }

        Label {
            visible: pdfMetaCard.isPdfInput && !pdfMetaCard.isPdfTarget
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("docs.pdfMeta.selectPdfToWrite"))
            color: theme.mutedTextColor
            font.pixelSize: 11
        }

        RowLayout {
            Layout.fillWidth: true
            visible: pdfMetaCard.isPdfTarget && !pdfMetaCard.isEncrypted
            enabled: pdfMetaCard.canStrip
            opacity: enabled ? 1.0 : 0.45

            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("convert.stripMeta"))
                color: theme.textColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.help.pdfStripMeta"))
            }
            AppSwitch {
                checked: page.pdfMetaMode === "clear"
                onToggled: {
                    if (checked) {
                        page.clearAllPdfMetadataFields()
                    } else {
                        page.syncPdfMetadataFromFile()
                    }
                }
            }
        }

        Flow {
            visible: pdfMetaCard.isPdfTarget && !pdfMetaCard.isEncrypted
            Layout.fillWidth: true
            spacing: 6

            PillButton {
                iconName: "undo"
                text: (i18n.locale, i18n.tr("convert.meta.reset"))
                verticalPadding: 4
                horizontalPadding: 9
                boldWhenActive: false
                onClicked: page.syncPdfMetadataFromFile()
            }
            PillButton {
                iconName: "trash"
                text: (i18n.locale, i18n.tr("pictures.exif.clearAll"))
                verticalPadding: 4
                horizontalPadding: 9
                boldWhenActive: false
                enabled: pdfMetaCard.canStrip || page.pdfMetaMode === "edit"
                onClicked: page.clearAllPdfMetadataFields()
            }
        }
    }

    // 2. All Raw Tags Editor (collapsed by default)
    Card {
        visible: !pdfMetaCard.isEncrypted
        Layout.fillWidth: true
        subtle: true
        contentPadding: 11
        contentSpacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            MouseArea {
                Layout.fillWidth: true
                implicitHeight: pdfRawHdr.implicitHeight
                cursorShape: Qt.PointingHandCursor
                onClicked: pdfMetaCard.showAllTags = !pdfMetaCard.showAllTags

                RowLayout {
                    id: pdfRawHdr
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 6

                    FaIcon {
                        name: pdfMetaCard.showAllTags ? "chevron-down" : "chevron-right"
                        size: 11
                        color: theme.mutedTextColor
                    }
                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("pictures.exif.allTags")) + " (" + pdfMetaCard.totalRawTagCount + ")"
                        color: theme.textColor
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                }
            }

            FieldResetBtn {
                visible: pdfMetaCard.isPdfTarget
                dirty: Object.keys(page.pdfMetaRawEdits).length > 0 || page.pdfMetaCustomTags.length > 0
                onTriggered: page.resetAllPdfMetaRawEdits()
            }
        }

        AppTextField {
            visible: pdfMetaCard.showAllTags && pdfMetaCard.allTags.length > 8
            Layout.fillWidth: true
            implicitHeight: 30
            font.pixelSize: 11
            text: pdfMetaCard.tagFilter
            placeholderText: (i18n.locale, i18n.tr("convert.meta.searchPlaceholder"))
            onTextEdited: pdfMetaCard.tagFilter = text
        }

        ColumnLayout {
            visible: pdfMetaCard.showAllTags
            Layout.fillWidth: true
            spacing: 4

            Repeater {
                model: pdfMetaCard.allTags
                delegate: Rectangle {
                    id: pdfTagRow
                    readonly property string rowKey: String(modelData.key || "")
                    readonly property var editEntry: page.pdfMetaRawEdits[rowKey] || null
                    readonly property bool isRemoved: editEntry ? (editEntry.removed === true) : false
                    readonly property string q: pdfMetaCard.tagFilter.trim().toLowerCase()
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
                            enabled: pdfMetaCard.isPdfTarget && !pdfTagRow.isRemoved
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

                        FieldResetBtn {
                            visible: pdfMetaCard.isPdfTarget
                            dirty: pdfTagRow.editEntry !== null
                            onTriggered: page.restorePdfMetaRawEdit(pdfTagRow.rowKey)
                        }

                        PillButton {
                            visible: pdfMetaCard.isPdfTarget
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
                            enabled: pdfMetaCard.isPdfTarget
                            text: String(modelData.value || "")
                            onTextEdited: page.updatePdfMetaCustomTagValue(index, text)
                        }

                        PillButton {
                            visible: pdfMetaCard.isPdfTarget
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
                visible: pdfMetaCard.isPdfTarget
                Layout.fillWidth: true
                Layout.topMargin: 2
                spacing: 4

                AppTextField {
                    Layout.preferredWidth: 100
                    implicitHeight: 28
                    font.pixelSize: 11
                    text: pdfMetaCard.newTagKey
                    placeholderText: (i18n.locale, i18n.tr("convert.meta.customKeyPlaceholder"))
                    onTextEdited: pdfMetaCard.newTagKey = text
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 28
                    font.pixelSize: 11
                    text: pdfMetaCard.newTagValue
                    placeholderText: (i18n.locale, i18n.tr("pictures.exif.customValPlaceholder"))
                    onTextEdited: pdfMetaCard.newTagValue = text
                    onAccepted: {
                        if (page.addPdfMetaCustomTag(pdfMetaCard.newTagKey, pdfMetaCard.newTagValue)) {
                            pdfMetaCard.newTagKey = ""
                            pdfMetaCard.newTagValue = ""
                        }
                    }
                }
                PillButton {
                    iconName: "plus"
                    verticalPadding: 3
                    horizontalPadding: 7
                    boldWhenActive: false
                    enabled: pdfMetaCard.newTagKey.trim().length > 0
                    onClicked: {
                        if (page.addPdfMetaCustomTag(pdfMetaCard.newTagKey, pdfMetaCard.newTagValue)) {
                            pdfMetaCard.newTagKey = ""
                            pdfMetaCard.newTagValue = ""
                        }
                    }
                }
            }
        }
    }

    // 3. Structured PDF Document Properties
    Card {
        visible: pdfMetaCard.isPdfTarget && !pdfMetaCard.isEncrypted
        Layout.fillWidth: true
        subtle: true
        contentPadding: 11
        contentSpacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                text: (i18n.locale, i18n.tr("docs.pdfMeta.fieldsSection"))
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.help.pdfMetaFields"))
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.meta.title")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                FieldResetBtn { dirty: page.pdfMetaTitle !== (page.origPdfMetaFields.title || ""); onTriggered: { page.pdfMetaTitle = page.origPdfMetaFields.title || ""; page.markPdfMetaEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.pdfMetaTitle
                onTextEdited: { page.pdfMetaTitle = text; page.markPdfMetaEdited() }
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
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.artist")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { dirty: page.pdfMetaAuthor !== (page.origPdfMetaFields.author || ""); onTriggered: { page.pdfMetaAuthor = page.origPdfMetaFields.author || ""; page.markPdfMetaEdited() } }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    text: page.pdfMetaAuthor
                    onTextEdited: { page.pdfMetaAuthor = text; page.markPdfMetaEdited() }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("docs.pdfMeta.subject")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { dirty: page.pdfMetaSubject !== (page.origPdfMetaFields.subject || ""); onTriggered: { page.pdfMetaSubject = page.origPdfMetaFields.subject || ""; page.markPdfMetaEdited() } }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    text: page.pdfMetaSubject
                    onTextEdited: { page.pdfMetaSubject = text; page.markPdfMetaEdited() }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("docs.pdfMeta.keywords")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                FieldResetBtn { dirty: page.pdfMetaKeywords !== (page.origPdfMetaFields.keywords || ""); onTriggered: { page.pdfMetaKeywords = page.origPdfMetaFields.keywords || ""; page.markPdfMetaEdited() } }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.pdfMetaKeywords
                onTextEdited: { page.pdfMetaKeywords = text; page.markPdfMetaEdited() }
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
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("docs.pdfMeta.creator")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { dirty: page.pdfMetaCreator !== (page.origPdfMetaFields.creator || ""); onTriggered: { page.pdfMetaCreator = page.origPdfMetaFields.creator || ""; page.markPdfMetaEdited() } }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    text: page.pdfMetaCreator
                    onTextEdited: { page.pdfMetaCreator = text; page.markPdfMetaEdited() }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("docs.pdfMeta.producer")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { dirty: page.pdfMetaProducer !== (page.origPdfMetaFields.producer || ""); onTriggered: { page.pdfMetaProducer = page.origPdfMetaFields.producer || ""; page.markPdfMetaEdited() } }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    text: page.pdfMetaProducer
                    onTextEdited: { page.pdfMetaProducer = text; page.markPdfMetaEdited() }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { text: (i18n.locale, i18n.tr("docs.pdfMeta.creationDate")); color: theme.mutedTextColor; font.pixelSize: 11 }
                Item { Layout.fillWidth: true }
                FieldResetBtn { dirty: page.pdfMetaCreationDate !== (page.origPdfMetaFields.creationDate || ""); onTriggered: { page.pdfMetaCreationDate = page.origPdfMetaFields.creationDate || ""; page.markPdfMetaEdited() } }
                PillButton {
                    iconName: "clock"
                    text: (i18n.locale, i18n.tr("pictures.exif.now"))
                    verticalPadding: 1
                    horizontalPadding: 6
                    onClicked: {
                        page.pdfMetaCreationDate = Qt.formatDateTime(new Date(), "yyyy-MM-dd HH:mm:ss")
                        page.markPdfMetaEdited()
                    }
                }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.pdfMetaCreationDate
                placeholderText: "2026-12-14 14:00:00"
                onTextEdited: { page.pdfMetaCreationDate = text; page.markPdfMetaEdited() }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true; spacing: 4
                Label { text: (i18n.locale, i18n.tr("docs.pdfMeta.modDate")); color: theme.mutedTextColor; font.pixelSize: 11 }
                Item { Layout.fillWidth: true }
                FieldResetBtn { dirty: page.pdfMetaModDate !== (page.origPdfMetaFields.modDate || ""); onTriggered: { page.pdfMetaModDate = page.origPdfMetaFields.modDate || ""; page.markPdfMetaEdited() } }
                PillButton {
                    iconName: "clock"
                    text: (i18n.locale, i18n.tr("pictures.exif.now"))
                    verticalPadding: 1
                    horizontalPadding: 6
                    onClicked: {
                        page.pdfMetaModDate = Qt.formatDateTime(new Date(), "yyyy-MM-dd HH:mm:ss")
                        page.markPdfMetaEdited()
                    }
                }
            }
            AppTextField {
                Layout.fillWidth: true
                implicitHeight: 32
                font.pixelSize: 12
                text: page.pdfMetaModDate
                placeholderText: "2026-12-14 14:00:00"
                onTextEdited: { page.pdfMetaModDate = text; page.markPdfMetaEdited() }
            }
        }
    }
}
