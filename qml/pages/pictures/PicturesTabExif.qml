import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- TAB 5: EXIF METADATA INSPECTOR & EDITOR ---

ColumnLayout {
    id: exifTab
    required property var page

    property bool showAllTags: false
    property string tagFilter: ""
    property string newTagIfd: "IFD0"
    property string newTagSpec: ""
    property string newTagType: "ASCII"
    property string newTagValue: ""

    readonly property var exifInfo: page.imageServiceRef.exifInfo || ({})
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
        PicturesExifSummaryCard {
            page: exifTab.page
            tab: exifTab
        }

        // 2. All Parsed & Custom Raw Tags Editor (collapsed by default)
        PicturesExifRawTagsCard {
            page: exifTab.page
            tab: exifTab
        }

        // 3. Camera & Capture Parameters
        PicturesExifCameraCard {
            page: exifTab.page
        }

        // 4. Author, Rights & Description
        PicturesExifAuthorCard {
            page: exifTab.page
            tab: exifTab
        }

        // 5. GPS Coordinates
        PicturesExifGpsCard {
            page: exifTab.page
        }
    }
}
