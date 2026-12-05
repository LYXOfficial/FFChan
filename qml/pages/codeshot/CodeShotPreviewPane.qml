import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Right column top: preview header (size + multi-page badge), the preview card
// and the inline canvas / pagination hints. The card Image is the lightbox
// source, so it is exposed to the page.
ColumnLayout {
    id: codeShotPreviewPane
    required property var page
    spacing: 0

    readonly property alias previewImageItem: previewImage

    // C++ emits stable warning tokens; the visible copy is localised here instead
    // of showing the Chinese diagnostic string from CodeShotService.
    readonly property string previewWarningText: {
        const _locale = i18n.locale
        const codes = codeShot.previewWarningCodes
        if (!codes || codes.length === 0) return codeShot.previewWarning
        let parts = []
        for (let i = 0; i < codes.length; ++i) {
            const copy = warningCopy(codes[i])
            if (copy.length > 0) parts.push(copy)
        }
        return parts.join("\n")
    }

    // Literal i18n keys (the lint pass verifies every key exists); C++ only sends
    // stable tokens such as "autoCanvasExpanded".
    function warningCopy(code) {
        if (code === "autoCanvasExpanded") return (i18n.locale, i18n.tr("codeShot.warning.autoCanvasExpanded"))
        if (code === "longEdgeClamped") return (i18n.locale, i18n.tr("codeShot.warning.longEdgeClamped"))
        if (code === "singleSideClamped") return (i18n.locale, i18n.tr("codeShot.warning.singleSideClamped"))
        if (code === "pixelBudgetClamped") return (i18n.locale, i18n.tr("codeShot.warning.pixelBudgetClamped"))
        return ""
    }

    // Keep the inspector clear of the floating queue button.
    Item { Layout.preferredHeight: 62 }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 16
        Layout.rightMargin: 16
        Layout.bottomMargin: 10
        spacing: 8

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("codeShot.preview"))
            color: theme.textColor
            font.pixelSize: 15
            font.weight: Font.Bold
        }

        Label {
            text: codeShot.previewRevision > 0
                  ? codeShot.previewWidth + " × " + codeShot.previewHeight
                  : "—"
            color: theme.accentTextColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }

        // Multi-page shots preview only the first page; this badge
        // reports how many files the export will write.
        Rectangle {
            objectName: "pageBadge"
            visible: codeShot.pageCount > 1
            implicitWidth: pageBadgeLabel.implicitWidth + 12
            implicitHeight: 20
            radius: 10
            color: theme.accentSoftColor

            Label {
                id: pageBadgeLabel
                anchors.centerIn: parent
                text: (i18n.locale, i18n.tr("codeShot.pageBadge")).arg(codeShot.pageCount)
                color: theme.accentTextColor
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 216
        Layout.leftMargin: 14
        Layout.rightMargin: 14
        radius: 12
        color: theme.subtleColor
        border.width: 1
        border.color: theme.borderColor
        clip: true

        Image {
            id: previewImage
            anchors.fill: parent
            anchors.margins: 10
            source: codeShot.previewRevision > 0
                    ? "image://codeshot/preview?v=" + codeShot.previewRevision
                    : ""
            cache: false
            asynchronous: false
            smooth: true
            mipmap: true
            fillMode: Image.PreserveAspectFit
        }

        Label {
            visible: codeShot.previewRevision === 0
            anchors.centerIn: parent
            text: (i18n.locale, i18n.tr("codeShot.previewHint"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }

        Rectangle {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 8
            width: 26
            height: 26
            radius: 8
            color: theme.surfaceColor
            border.width: 1
            border.color: theme.borderColor
            opacity: previewHover.hovered ? 1.0 : 0.72

            FaIcon {
                anchors.centerIn: parent
                name: "expand-arrows-alt"
                size: 11
                color: theme.accentTextColor
            }
        }

        Label {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: 8
            visible: previewHover.hovered && codeShot.previewRevision > 0
            text: (i18n.locale, i18n.tr("codeShot.enlarge"))
            color: "#f0f0f0"
            font.pixelSize: 10
            font.weight: Font.DemiBold
        }

        HoverHandler {
            id: previewHover
            cursorShape: Qt.PointingHandCursor
        }

        TapHandler {
            onTapped: page.openPreviewLightbox()
        }
    }

    // Long files / clamped canvases report here instead of failing silently.
    Label {
        Layout.fillWidth: true
        Layout.leftMargin: 16
        Layout.rightMargin: 16
        Layout.topMargin: 6
        visible: previewWarningText.length > 0
        text: previewWarningText
        color: "#E59400"
        font.pixelSize: 11
        wrapMode: Text.WordWrap
    }

    // A very tall auto canvas is intentionally kept readable, so the
    // scaled-down preview looks like a narrow strip.
    Label {
        Layout.fillWidth: true
        Layout.leftMargin: 16
        Layout.rightMargin: 16
        Layout.topMargin: 2
        visible: page.widthText.length === 0
                 && page.heightText.length === 0
                 && codeShot.naturalHeight > 5120
        text: (i18n.locale, i18n.tr("codeShot.previewStripHint"))
        color: theme.mutedTextColor
        font.pixelSize: 10
        wrapMode: Text.WordWrap
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        Layout.topMargin: 12
        color: theme.borderColor
    }
}
