import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Shared font chooser popup used by the subtitle burn-in style editors and the
// Code Shot page.
//
// Usage:
//   FontPicker {
//       id: fontPicker
//       onFontSelected: (family) => styleEditor.font = family
//   }
//   PillButton { onClicked: fontPicker.openWithFont(styleEditor.font) }
//
// Recent families are persisted through the `font/recent` settings key as a
// JSON array string (newest first, max 8). Entries are treated as available
// even when the local system does not list them (config copied from another
// machine), so they stay usable.
Popup {
    id: picker

    property string currentFont: ""
    // Recently picked families, newest first.
    property var recentFonts: []
    // Pre-installed families that are worth surfacing in the "common" block.
    property var commonFonts: []

    signal fontSelected(string family)
    // Alias signal kept for callers that wire the chooser as a fontFamily source.
    signal fontFamily(string family)

    readonly property var allFonts: codeShot.fontFamilies()
    readonly property var preferredFonts: [
        "Noto Sans CJK SC", "Microsoft YaHei", "PingFang SC", "Source Han Sans SC",
        "WenQuanYi Micro Hei", "Noto Sans", "DejaVu Sans", "Liberation Sans",
        "Segoe UI", "Arial", "Noto Sans Mono", "JetBrains Mono", "Fira Code",
        "Consolas", "Courier New"
    ]
    readonly property var filteredFonts: {
        const needle = searchField.text.trim().toLowerCase()
        const out = []
        for (let i = 0; i < allFonts.length; i++) {
            const family = String(allFonts[i] || "")
            if (family.length === 0) continue
            if (needle.length === 0 || family.toLowerCase().indexOf(needle) >= 0) out.push(family)
        }
        return out
    }

    function loadRecent() {
        let parsed = []
        try {
            const raw = settings.get("font/recent", "")
            if (raw && raw.length > 0) {
                const value = JSON.parse(raw)
                if (Array.isArray(value)) {
                    for (let i = 0; i < value.length; i++) {
                        const family = String(value[i] || "").trim()
                        if (family.length > 0 && parsed.indexOf(family) < 0) parsed.push(family)
                    }
                }
            }
        } catch (error) {
            parsed = []
        }
        recentFonts = parsed.slice(0, 8)
    }

    function loadCommonFonts() {
        let present = []
        const lower = []
        for (let i = 0; i < allFonts.length; i++) lower.push(String(allFonts[i] || "").toLowerCase())
        for (let p = 0; p < preferredFonts.length; p++) {
            const family = preferredFonts[p]
            if (lower.indexOf(family.toLowerCase()) >= 0) present.push(family)
        }
        if (present.length === 0) {
            // Minimal installs (containers/CI) may only have generic families.
            for (let f = 0; f < allFonts.length && present.length < 6; f++) {
                const family = String(allFonts[f] || "")
                if (family.length > 0 && present.indexOf(family) < 0) present.push(family)
            }
        }
        commonFonts = present
    }

    function rememberFamily(family) {
        if (!family || family.length === 0) return
        const list = [family]
        for (let i = 0; i < recentFonts.length && list.length < 8; i++) {
            if (recentFonts[i] !== family) list.push(recentFonts[i])
        }
        recentFonts = list
        try {
            settings.set("font/recent", JSON.stringify(list))
        } catch (error) {
            // Persisting recents is best-effort; the picker still works.
        }
    }

    function choose(family) {
        if (!family || family.length === 0) return
        currentFont = family
        rememberFamily(family)
        fontSelected(family)
        fontFamily(family)
        close()
    }

    function openWithFont(family) {
        currentFont = family || ""
        searchField.text = ""
        loadRecent()
        loadCommonFonts()
        open()
    }

    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: 360
    implicitHeight: 460
    padding: 16

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.95; to: 1.0; duration: 170; easing.type: Easing.OutBack }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110; easing.type: Easing.InQuad }
    }

    background: Rectangle {
        radius: 16
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.dark ? 0.55 : 0.28)
    }

    function chipDelegate(family) {
        return family
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                text: (i18n.locale, i18n.tr("fontPicker.title"))
                color: theme.textColor
                font.pixelSize: 15
                font.weight: Font.Bold
            }
            Item { Layout.fillWidth: true }
            Label {
                Layout.maximumWidth: 150
                text: picker.currentFont.length > 0
                      ? picker.currentFont
                      : (i18n.locale, i18n.tr("fontPicker.auto"))
                color: theme.mutedTextColor
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        AppTextField {
            id: searchField
            Layout.fillWidth: true
            placeholderText: (i18n.locale, i18n.tr("fontPicker.search"))
            onTextChanged: fontList.positionViewAtBeginning()
        }

        Label {
            Layout.fillWidth: true
            visible: picker.recentFonts.length > 0
            text: (i18n.locale, i18n.tr("fontPicker.recent"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }

        Flow {
            Layout.fillWidth: true
            Layout.preferredHeight: picker.recentFonts.length > 0 ? implicitHeight : 0
            spacing: 6
            Repeater {
                model: picker.recentFonts
                delegate: Rectangle {
                    required property string modelData
                    implicitWidth: recentLabel.implicitWidth + 16
                    implicitHeight: 26
                    radius: 13
                    color: recentHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                    border.width: 1
                    border.color: picker.currentFont === modelData ? theme.accentTextColor : theme.borderColor

                    HoverHandler { id: recentHover; cursorShape: Qt.PointingHandCursor }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: picker.choose(modelData)
                    }
                    Label {
                        id: recentLabel
                        anchors.centerIn: parent
                        text: modelData
                        font.family: modelData
                        color: theme.textColor
                        font.pixelSize: 11
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: picker.commonFonts.length > 0
            text: (i18n.locale, i18n.tr("fontPicker.common"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }

        Flow {
            Layout.fillWidth: true
            Layout.preferredHeight: picker.commonFonts.length > 0 ? implicitHeight : 0
            spacing: 6
            Repeater {
                model: picker.commonFonts
                delegate: Rectangle {
                    required property string modelData
                    implicitWidth: commonLabel.implicitWidth + 16
                    implicitHeight: 26
                    radius: 13
                    color: commonHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                    border.width: 1
                    border.color: picker.currentFont === modelData ? theme.accentTextColor : theme.borderColor

                    HoverHandler { id: commonHover; cursorShape: Qt.PointingHandCursor }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: picker.choose(modelData)
                    }
                    Label {
                        id: commonLabel
                        anchors.centerIn: parent
                        text: modelData
                        font.family: modelData
                        color: theme.textColor
                        font.pixelSize: 11
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("fontPicker.all"))
            color: theme.mutedTextColor
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 10
            color: theme.inputColor
            border.width: 1
            border.color: theme.borderColor
            clip: true

            ListView {
                id: fontList
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                model: picker.filteredFonts
                spacing: 1
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {
                    policy: fontList.contentHeight > fontList.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                }

                delegate: ItemDelegate {
                    id: fontRow
                    required property string modelData
                    width: fontList.width
                    height: 30
                    padding: 0
                    hoverEnabled: true

                    readonly property bool isSelected: picker.currentFont === modelData

                    background: Rectangle {
                        radius: 6
                        color: fontRow.isSelected
                               ? theme.accentSoftColor
                               : fontRow.hovered ? theme.surfaceHoverColor : "transparent"
                    }
                    contentItem: Text {
                        leftPadding: 10
                        rightPadding: 10
                        text: fontRow.modelData
                        font.family: fontRow.modelData
                        font.pixelSize: 12
                        color: fontRow.isSelected ? theme.accentTextColor : theme.textColor
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                    }
                    onClicked: picker.choose(modelData)
                }
            }

            Label {
                anchors.centerIn: parent
                visible: picker.filteredFonts.length === 0
                text: (i18n.locale, i18n.tr("fontPicker.empty"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            PillButton {
                text: (i18n.locale, i18n.tr("common.cancel"))
                verticalPadding: 6
                onClicked: picker.close()
            }
        }
    }
}
