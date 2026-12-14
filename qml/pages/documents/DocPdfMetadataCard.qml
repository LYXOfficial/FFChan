import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// PDF Metadata Inspector & Editor card (shown when input or target is PDF).
ColumnLayout {
    id: pdfMetaCard
    required property var page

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
    DocPdfMetaRawTagsCard {
        page: pdfMetaCard.page
        card: pdfMetaCard
    }

    // 3. Structured PDF Document Properties
    DocPdfMetaFieldsCard {
        page: pdfMetaCard.page
        card: pdfMetaCard
    }
}
