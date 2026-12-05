import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// One subtitle track row: source label, language/title, mode/default/forced and
// the expandable burn-in style editor.
Rectangle {
    id: trackCard
    required property var page
    required property int index
    required property string source
    required property string path
    required property int streamIndex
    required property string language
    required property string title
    required property bool isDefault
    required property bool forced
    required property string mode
    required property string styleJson
    required property bool followSourceStyle
    objectName: "subtitleTrackRow"
    Layout.fillWidth: true
    implicitHeight: trackColumn.implicitHeight + 16
    radius: 9
    color: theme.inputColor
    border.width: 1
    border.color: theme.borderColor

    // The model roles are provided as delegate context
    // properties; capture the row index for callbacks.
    readonly property int trackIndex: index
    property bool styleExpanded: false
    property bool pendingStyleScroll: false
    property bool customLanguage: page.subtitleLanguageIsCustom(language)
    readonly property var languageOptions: page.subtitleLanguageOptions(language)
    readonly property var trackStyle: page.parseSubtitleStyleJson(styleJson)
    readonly property bool burnTrack: mode === "burnMain" || mode === "burnSub"
    readonly property bool assSource: {
        const p = String(path || "").toLowerCase()
        return source === "external" && (p.endsWith(".ass") || p.endsWith(".ssa"))
    }

    Timer {
        id: styleScrollTimer
        interval: 40
        repeat: false
        onTriggered: {
            if (trackCard.pendingStyleScroll && trackCard.styleExpanded) {
                trackCard.pendingStyleScroll = false
                page.scrollSubtitleTrackIntoView(trackCard)
            }
        }
    }

    onStyleExpandedChanged: {
        if (styleExpanded) {
            pendingStyleScroll = true
            styleScrollTimer.restart()
        } else {
            pendingStyleScroll = false
            styleScrollTimer.stop()
        }
    }

    onHeightChanged: {
        if (pendingStyleScroll && styleExpanded)
            styleScrollTimer.restart()
    }

    Component.onCompleted: {
        modeBox.currentIndex = page.subtitleModeIndex(mode)
        languageBox.currentIndex = page.subtitleLanguageIndex(language, languageOptions)
    }

    Connections {
        target: page
        function onSubtitleRevisionChanged() {
            trackCard.customLanguage = page.subtitleLanguageIsCustom(language)
            modeBox.currentIndex = page.subtitleModeIndex(mode)
            languageBox.currentIndex = page.subtitleLanguageIndex(language, trackCard.languageOptions)
            if (!titleField.activeFocus)
                titleField.text = title
            if (!customLanguageField.activeFocus && trackCard.customLanguage)
                customLanguageField.text = language
        }
    }

    ColumnLayout {
        id: trackColumn
        // Anchor only left/right/top: the card height is
        // driven by this layout's implicitHeight, so the
        // expanded style editor grows the row instead of
        // being clipped by the following sections.
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            FaIcon {
                name: source === "embedded" ? "layer-group" : "file-alt"
                size: 11
                color: theme.accentTextColor
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: page.subtitleTrackLabel({
                    source: source, title: title, path: path, streamIndex: streamIndex
                })
                color: theme.textColor
                font.pixelSize: 12
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            PillButton {
                iconName: "times"
                verticalPadding: 3
                horizontalPadding: 6
                onClicked: page.removeSubtitleTrack(trackCard.trackIndex)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            AppComboBox {
                id: languageBox
                Layout.preferredWidth: 126
                textRole: "label"
                toolTipText: page.subtitleLanguageAliases(language)
                toolTipWhenNotElided: true
                model: trackCard.languageOptions
                onModelChanged: currentIndex = page.subtitleLanguageIndex(language, trackCard.languageOptions)
                onActivated: {
                    const picked = trackCard.languageOptions[currentIndex]
                    if (!picked) return
                    if (picked.id === "custom") {
                        trackCard.customLanguage = true
                    } else {
                        trackCard.customLanguage = false
                        page.setSubtitleTrackField(trackCard.trackIndex, "language", picked.id)
                    }
                }
            }
            AppTextField {
                id: customLanguageField
                Layout.preferredWidth: 70
                visible: trackCard.customLanguage
                text: language
                placeholderText: "zh / chi / zho"
                onEditingFinished: {
                    const code = text.trim().toLowerCase()
                    if (code.length > 0)
                        page.setSubtitleTrackField(trackCard.trackIndex, "language", code)
                }
            }
            AppTextField {
                id: titleField
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: title
                placeholderText: (i18n.locale, i18n.tr("convert.subtitleTitle"))
                onEditingFinished: page.setSubtitleTrackField(trackCard.trackIndex, "title", text)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            AppComboBox {
                id: modeBox
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                textRole: "label"
                model: page.subtitleModeOptions()
                onModelChanged: currentIndex = page.subtitleModeIndex(mode)
                onActivated: {
                    const options = page.subtitleModeOptions()
                    const picked = options[currentIndex]
                    if (picked)
                        page.setSubtitleTrackMode(trackCard.trackIndex, picked.id)
                }
            }
            PillButton {
                text: (i18n.locale, i18n.tr("convert.subtitleDefault"))
                active: isDefault === true
                verticalPadding: 4
                horizontalPadding: 8
                onClicked: page.setSubtitleTrackField(trackCard.trackIndex, "default", isDefault !== true)
            }
            PillButton {
                text: (i18n.locale, i18n.tr("convert.subtitleForced"))
                active: forced === true
                verticalPadding: 4
                horizontalPadding: 8
                onClicked: page.setSubtitleTrackField(trackCard.trackIndex, "forced", forced !== true)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: page.subtitlePanelMode === 2 && trackCard.burnTrack
            PillButton {
                active: trackCard.styleExpanded
                iconName: "magic"
                text: (i18n.locale, i18n.tr("convert.subtitleStyle"))
                verticalPadding: 4
                onClicked: trackCard.styleExpanded = !trackCard.styleExpanded
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: page.subtitleStyleSummary(trackCard.trackIndex)
                color: theme.mutedTextColor
                font.pixelSize: 10
                elide: Text.ElideRight
            }
        }
    ConvertSubtitleStyleEditor {
        id: styleEditorBox
        page: trackCard.page
        trackIndex: trackCard.trackIndex
        trackStyle: trackCard.trackStyle
        trackLanguage: trackCard.language
        expanded: trackCard.styleExpanded
        burnTrack: trackCard.burnTrack
        assSource: trackCard.assSource
        followSourceStyle: trackCard.followSourceStyle
    }
    }
}
