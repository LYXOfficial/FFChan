import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- TAB 5: EXIF METADATA INSPECTOR & EDITOR ---

ColumnLayout {
    id: exifTab
    required property var page

    component FieldResetBtn : Rectangle {
        id: rstBtn
        property bool dirty: false
        signal triggered()
        readonly property bool active: rstBtn.dirty && rstBtn.enabled
        implicitWidth: 18
        implicitHeight: 18
        radius: 5
        color: rstBtn.active && rstMa.containsMouse ? theme.accentSoftColor : Qt.rgba(0, 0, 0, 0)
        opacity: rstBtn.active ? 1.0 : 0.3

        FaIcon {
            anchors.centerIn: parent
            name: "undo"
            size: 9
            color: rstBtn.active ? theme.accentTextColor : theme.mutedTextColor
        }

        MouseArea {
            id: rstMa
            anchors.fill: parent
            enabled: rstBtn.active
            hoverEnabled: true
            cursorShape: rstBtn.active ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: rstBtn.triggered()
        }

        HelpToolTip {
            visible: rstBtn.active && rstMa.containsMouse
            text: (i18n.locale, i18n.tr("pictures.exif.resetField"))
        }
    }

    property bool showAllTags: false
    property string tagFilter: ""
    property string newTagIfd: "IFD0"
    property string newTagSpec: ""
    property string newTagType: "ASCII"
    property string newTagValue: ""

    readonly property var exifInfo: imageService.exifInfo || ({})
    readonly property bool hasExif: exifInfo.hasExif === true
    readonly property bool hasEditableFields: exifInfo.hasEditableFields === true
    readonly property int tagCount: Number(exifInfo.tagCount || 0)
    readonly property var allTags: exifInfo.allTags || []
    readonly property int totalRawTagCount: allTags.length + (page.exifCustomTags ? page.exifCustomTags.length : 0)
    readonly property bool hasAnyGps: page.exifGpsLat.trim().length > 0 || page.exifGpsLon.trim().length > 0 || page.exifGpsAlt.trim().length > 0
    readonly property var ifdChoices: ["IFD0", "ExifIFD", "GPS", "Interop"]
    readonly property var typeChoices: ["ASCII", "SHORT", "LONG", "RATIONAL", "SRATIONAL"]

    readonly property var orientationOptions: [
        { id: 0, label: (i18n.locale, i18n.tr("pictures.exif.oriUnset")) },
        { id: 1, label: (i18n.locale, i18n.tr("pictures.exif.ori1")) },
        { id: 2, label: (i18n.locale, i18n.tr("pictures.exif.ori2")) },
        { id: 3, label: (i18n.locale, i18n.tr("pictures.exif.ori3")) },
        { id: 4, label: (i18n.locale, i18n.tr("pictures.exif.ori4")) },
        { id: 5, label: (i18n.locale, i18n.tr("pictures.exif.ori5")) },
        { id: 6, label: (i18n.locale, i18n.tr("pictures.exif.ori6")) },
        { id: 7, label: (i18n.locale, i18n.tr("pictures.exif.ori7")) },
        { id: 8, label: (i18n.locale, i18n.tr("pictures.exif.ori8")) }
    ]

    function orientationIndexFor(val) {
        for (let i = 0; i < orientationOptions.length; i++) {
            if (orientationOptions[i].id === val) return i
        }
        return 0
    }

    visible: page.inspectorTab === 5
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true
    Layout.leftMargin: 16
    Layout.rightMargin: 16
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
            text: (i18n.locale, i18n.tr("pictures.exif.emptyPrompt"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
    }

    // Main content when an image is loaded
    ColumnLayout {
        visible: page.inputPath.length > 0
        Layout.fillWidth: true
        spacing: 12

        // 1. Summary & Quick Actions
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
                    text: exifTab.hasExif
                          ? (i18n.locale, i18n.tr("pictures.exif.summaryHas")).replace("%1", String(exifTab.tagCount))
                          : (i18n.locale, i18n.tr("pictures.exif.summaryNone"))
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                Rectangle {
                    visible: (exifTab.exifInfo.containerFormat || "").length > 0
                    radius: 6
                    color: theme.accentSoftColor
                    implicitWidth: fmtPillLabel.implicitWidth + 12
                    implicitHeight: 20

                    Label {
                        id: fmtPillLabel
                        anchors.centerIn: parent
                        text: exifTab.exifInfo.containerFormat || ""
                        color: theme.accentTextColor
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                }
            }

            Label {
                visible: !page.exifWritable
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr("pictures.exif.readOnlyHint")).replace("%1", page.currentFormat().toUpperCase())
                color: theme.accentTextColor
                font.pixelSize: 11
            }

            Label {
                visible: exifTab.hasExif && !exifTab.hasEditableFields
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr("pictures.exif.onlyBasicHint"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }

            Label {
                visible: page.batchMode && page.exifWritable
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: (i18n.locale, i18n.tr("pictures.exif.batchHint"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }

            Flow {
                Layout.fillWidth: true
                spacing: 6

                PillButton {
                    iconName: "undo"
                    text: (i18n.locale, i18n.tr("pictures.exif.reset"))
                    verticalPadding: 4
                    horizontalPadding: 9
                    boldWhenActive: false
                    enabled: page.exifWritable
                    onClicked: page.syncExifFromService(false)
                }
                PillButton {
                    iconName: "eraser"
                    text: (i18n.locale, i18n.tr("pictures.exif.clearGps"))
                    verticalPadding: 4
                    horizontalPadding: 9
                    boldWhenActive: false
                    enabled: page.exifWritable && (page.batchMode || exifTab.hasAnyGps)
                    onClicked: page.clearGpsFields()
                }
                PillButton {
                    iconName: "trash"
                    text: (i18n.locale, i18n.tr("pictures.exif.clearAll"))
                    verticalPadding: 4
                    horizontalPadding: 9
                    boldWhenActive: false
                    enabled: page.exifWritable && (page.batchMode || exifTab.hasExif || page.exifMode === "edit")
                    onClicked: page.clearAllExifFields()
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
                    implicitHeight: headerRow.implicitHeight
                    cursorShape: Qt.PointingHandCursor
                    onClicked: exifTab.showAllTags = !exifTab.showAllTags

                    RowLayout {
                        id: headerRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        spacing: 6

                        FaIcon {
                            name: exifTab.showAllTags ? "chevron-down" : "chevron-right"
                            size: 11
                            color: theme.mutedTextColor
                        }
                        Label {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("pictures.exif.allTags")) + " (" + exifTab.totalRawTagCount + ")"
                            color: theme.textColor
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                }

                FieldResetBtn {
                    enabled: page.exifWritable
                    dirty: Object.keys(page.exifRawEdits).length > 0 || page.exifCustomTags.length > 0
                    onTriggered: page.resetAllExifRawEdits()
                }
            }

            AppTextField {
                visible: exifTab.showAllTags && exifTab.allTags.length > 8
                Layout.fillWidth: true
                implicitHeight: 30
                font.pixelSize: 11
                text: exifTab.tagFilter
                placeholderText: (i18n.locale, i18n.tr("pictures.exif.searchPlaceholder"))
                onTextEdited: exifTab.tagFilter = text
            }

            ColumnLayout {
                visible: exifTab.showAllTags
                Layout.fillWidth: true
                spacing: 4

                Repeater {
                    model: exifTab.allTags
                    delegate: Rectangle {
                        id: rawTagRow
                        readonly property string rowKey: (modelData.ifd || "IFD0") + ":" + (modelData.tagHex || "")
                        readonly property var editEntry: page.exifRawEdits[rowKey] || null
                        readonly property bool isRemoved: editEntry ? (editEntry.removed === true) : false
                        readonly property bool isEditable: modelData.editable === true
                        readonly property string q: exifTab.tagFilter.trim().toLowerCase()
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

                            FieldResetBtn {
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
                            model: exifTab.ifdChoices
                            currentIndex: Math.max(0, exifTab.ifdChoices.indexOf(exifTab.newTagIfd))
                            onActivated: (idx) => { exifTab.newTagIfd = exifTab.ifdChoices[idx] }
                        }

                        AppTextField {
                            Layout.fillWidth: true
                            implicitHeight: 28
                            font.pixelSize: 11
                            text: exifTab.newTagSpec
                            placeholderText: (i18n.locale, i18n.tr("pictures.exif.customTagPlaceholder"))
                            onTextEdited: exifTab.newTagSpec = text
                        }

                        AppComboBox {
                            Layout.preferredWidth: 92
                            implicitHeight: 28
                            model: exifTab.typeChoices
                            currentIndex: Math.max(0, exifTab.typeChoices.indexOf(exifTab.newTagType))
                            onActivated: (idx) => { exifTab.newTagType = exifTab.typeChoices[idx] }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        AppTextField {
                            Layout.fillWidth: true
                            implicitHeight: 28
                            font.pixelSize: 11
                            text: exifTab.newTagValue
                            placeholderText: (i18n.locale, i18n.tr("pictures.exif.customValPlaceholder"))
                            onTextEdited: exifTab.newTagValue = text
                            onAccepted: {
                                if (page.addExifCustomTag(exifTab.newTagIfd, exifTab.newTagSpec, exifTab.newTagType, exifTab.newTagValue)) {
                                    exifTab.newTagSpec = ""
                                    exifTab.newTagValue = ""
                                }
                            }
                        }

                        PillButton {
                            iconName: "plus"
                            text: (i18n.locale, i18n.tr("pictures.exif.addTag"))
                            verticalPadding: 3
                            horizontalPadding: 8
                            boldWhenActive: false
                            enabled: exifTab.newTagSpec.trim().length > 0
                            onClicked: {
                                if (page.addExifCustomTag(exifTab.newTagIfd, exifTab.newTagSpec, exifTab.newTagType, exifTab.newTagValue)) {
                                    exifTab.newTagSpec = ""
                                    exifTab.newTagValue = ""
                                }
                            }
                        }
                    }
                }
            }
        }

        // 2. Camera & Capture Parameters
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 11
            contentSpacing: 8

            Label {
                text: (i18n.locale, i18n.tr("pictures.exif.cameraSection"))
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
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.make")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("make"); onTriggered: page.resetExifField("make") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifMake
                        placeholderText: "Canon / Sony / Apple"
                        onTextEdited: if (page.exifWritable) page.setExifField("make", text)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.model")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("model"); onTriggered: page.resetExifField("model") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifModel
                        placeholderText: "EOS R5 / iPhone 16"
                        onTextEdited: if (page.exifWritable) page.setExifField("model", text)
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.lensModel")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("lensModel"); onTriggered: page.resetExifField("lensModel") }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    readOnly: !page.exifWritable
                    text: page.exifLensModel
                    placeholderText: "RF 35mm F1.8"
                    onTextEdited: if (page.exifWritable) page.setExifField("lensModel", text)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label { text: (i18n.locale, i18n.tr("pictures.exif.dateTime")); color: theme.mutedTextColor; font.pixelSize: 11 }
                    HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.exifDateTime")) }
                    Item { Layout.fillWidth: true }
                    FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("dateTimeOriginal"); onTriggered: page.resetExifField("dateTimeOriginal") }
                    PillButton {
                        iconName: "clock"
                        text: (i18n.locale, i18n.tr("pictures.exif.now"))
                        verticalPadding: 2
                        horizontalPadding: 7
                        enabled: page.exifWritable
                        onClicked: page.setExifField("dateTimeOriginal", Qt.formatDateTime(new Date(), "yyyy:MM:dd HH:mm:ss"))
                    }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    readOnly: !page.exifWritable
                    text: page.exifDateTime
                    placeholderText: "2026:12:14 13:00:00"
                    onTextEdited: if (page.exifWritable) page.setExifField("dateTimeOriginal", text)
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
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.dateTimeDigitized")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("dateTimeDigitized"); onTriggered: page.resetExifField("dateTimeDigitized") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifDateTimeDigitized
                        placeholderText: "2026:12:14 13:00:00"
                        onTextEdited: if (page.exifWritable) page.setExifField("dateTimeDigitized", text)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.dateTimeModified")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("dateTime"); onTriggered: page.resetExifField("dateTime") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifDateTimeModified
                        placeholderText: "2026:12:14 13:00:00"
                        onTextEdited: if (page.exifWritable) page.setExifField("dateTime", text)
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
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.exposure")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("exposureTime"); onTriggered: page.resetExifField("exposureTime") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifExposureTime
                        placeholderText: "1/250"
                        onTextEdited: if (page.exifWritable) page.setExifField("exposureTime", text)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.fNumber")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("fNumber"); onTriggered: page.resetExifField("fNumber") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifFNumber
                        placeholderText: "2.8"
                        onTextEdited: if (page.exifWritable) page.setExifField("fNumber", text)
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
                        Label { Layout.fillWidth: true; text: "ISO"; color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("iso"); onTriggered: page.resetExifField("iso") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifIso
                        placeholderText: "400"
                        validator: IntValidator { bottom: 1; top: 1000000 }
                        onTextEdited: if (page.exifWritable) page.setExifField("iso", text)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.focalLength")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("focalLength"); onTriggered: page.resetExifField("focalLength") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifFocalLength
                        placeholderText: "35"
                        onTextEdited: if (page.exifWritable) page.setExifField("focalLength", text)
                    }
                }
            }
        }

        // 3. Author, Rights & Description
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 11
            contentSpacing: 8

            Label {
                text: (i18n.locale, i18n.tr("pictures.exif.authorSection"))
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
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.artist")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("artist"); onTriggered: page.resetExifField("artist") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifArtist
                        onTextEdited: if (page.exifWritable) page.setExifField("artist", text)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.copyright")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("copyright"); onTriggered: page.resetExifField("copyright") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifCopyright
                        onTextEdited: if (page.exifWritable) page.setExifField("copyright", text)
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.description")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("description"); onTriggered: page.resetExifField("description") }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    readOnly: !page.exifWritable
                    text: page.exifDescription
                    onTextEdited: if (page.exifWritable) page.setExifField("description", text)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.userComment")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("userComment"); onTriggered: page.resetExifField("userComment") }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    readOnly: !page.exifWritable
                    text: page.exifUserComment
                    onTextEdited: if (page.exifWritable) page.setExifField("userComment", text)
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
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.software")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("software"); onTriggered: page.resetExifField("software") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifSoftware
                        onTextEdited: if (page.exifWritable) page.setExifField("software", text)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Label { text: (i18n.locale, i18n.tr("pictures.exif.orientation")); color: theme.mutedTextColor; font.pixelSize: 11 }
                        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.exifOrientation")) }
                        Item { Layout.fillWidth: true }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("orientation"); onTriggered: page.resetExifField("orientation") }
                    }
                    AppComboBox {
                        Layout.fillWidth: true
                        enabled: page.exifWritable
                        model: exifTab.orientationOptions
                        textRole: "label"
                        currentIndex: exifTab.orientationIndexFor(page.exifOrientation)
                        onActivated: (idx) => {
                            if (page.exifWritable) page.setExifField("orientation", exifTab.orientationOptions[idx].id)
                        }
                    }
                }
            }
        }

        // 4. GPS Coordinates
        Card {
            Layout.fillWidth: true
            subtle: true
            contentPadding: 11
            contentSpacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    text: (i18n.locale, i18n.tr("pictures.exif.gpsSection"))
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.exifGps")) }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.latitude")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("gpsLatitude"); onTriggered: page.resetExifField("gpsLatitude") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifGpsLat
                        placeholderText: "39.9042"
                        onTextEdited: if (page.exifWritable) page.setExifField("gpsLatitude", text)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.longitude")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                        FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("gpsLongitude"); onTriggered: page.resetExifField("gpsLongitude") }
                    }
                    AppTextField {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        font.pixelSize: 12
                        readOnly: !page.exifWritable
                        text: page.exifGpsLon
                        placeholderText: "116.4074"
                        onTextEdited: if (page.exifWritable) page.setExifField("gpsLongitude", text)
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("pictures.exif.altitude")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
                    FieldResetBtn { enabled: page.exifWritable; dirty: page.isExifFieldDirty("gpsAltitude"); onTriggered: page.resetExifField("gpsAltitude") }
                }
                AppTextField {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    font.pixelSize: 12
                    readOnly: !page.exifWritable
                    text: page.exifGpsAlt
                    placeholderText: "45.5"
                    onTextEdited: if (page.exifWritable) page.setExifField("gpsAltitude", text)
                }
            }
        }
    }
}
