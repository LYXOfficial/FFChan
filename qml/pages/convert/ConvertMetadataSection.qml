import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- SUB-TAB 5: VIDEO / AUDIO CONTAINER METADATA INSPECTOR & EDITOR ---
ColumnLayout {
    id: metaSection
    required property var page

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
        ConvertMetadataSummaryCard {
            id: metaSummary
            page: metaSection.page
            section: metaSection
        }

        // 2. All Parsed & Custom Raw Tags Editor (collapsed by default)
        ConvertMetadataRawTagsCard {
            page: metaSection.page
            section: metaSection
        }

        // 3. Content Metadata
        ConvertMetadataContentCard {
            page: metaSection.page
        }

        // 4. Rights & Description
        ConvertMetadataRightsCard {
            page: metaSection.page
        }

        // 5. Location & Device (GPS / Camera)
        ConvertMetadataDeviceCard {
            page: metaSection.page
        }
    }

    Component.onCompleted: {
        page.stripMetaSwitch = metaSummary.stripMetaSwitch
    }
}
