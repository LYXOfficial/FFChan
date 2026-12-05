import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Subtitle track editor: mode selector, external/embedded track rows and the
// embedded-stream picker popup.
ColumnLayout {
    id: subtitleSection
    required property var page
    readonly property alias modeBox: subtitleModeBox
    readonly property alias repeater: subtitleTrackRepeater
    Layout.fillWidth: true
    spacing: 6
    visible: !ffmpeg.isAudioOnlyContainer(page.currentContainer()) &&
             page.allowVideoTools

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Label {
            text: (i18n.locale, i18n.tr("convert.subtitle"))
            color: theme.mutedTextColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("convert.subtitleHint"))
        }
        Item { Layout.fillWidth: true }
        Label {
            visible: page.subtitlePanelActive && page.subtitleTrackCount > 0
            text: page.subtitleTrackCount + " " + (i18n.locale, i18n.tr("convert.subtitleTrackUnit"))
            color: theme.mutedTextColor
            font.pixelSize: 10
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        AppComboBox {
            id: subtitleModeBox
            objectName: "subtitleModeBox"
            Layout.fillWidth: true
            textRole: "label"
            // M-8: the label list is rebuilt on locale changes, which makes ComboBox reset
            // currentIndex to 0. Remember the requested mode and restore it afterwards.
            property int requestedMode: 0
            model: [
                { id: "none", label: (i18n.locale, i18n.tr("convert.subtitleMode.none")) },
                { id: "soft", label: (i18n.locale, i18n.tr("convert.subtitleMode.soft")) },
                { id: "burn", label: (i18n.locale, i18n.tr("convert.subtitleMode.burn")) }
            ]
            onModelChanged: currentIndex = requestedMode
            onActivated: page.setSubtitlePanelMode(currentIndex)
        }
        PillButton {
            objectName: "subtitleAddFileButton"
            iconName: "plus"
            text: (i18n.locale, i18n.tr("convert.subtitleAddFile"))
            verticalPadding: 5
            enabled: page.inputPath.length > 0 && page.subtitlePanelMode > 0
            onClicked: {
                const chosen = sysfetch.openFile(
                    "Subtitle Files (*.srt *.ass *.ssa *.vtt *.sub);;All Files (*)",
                    (i18n.locale, i18n.tr("convert.subtitleAddFile")))
                if (chosen && chosen.length > 0) {
                    page.addSubtitleTrack({
                        source: "external",
                        path: chosen,
                        language: page.resolveSubtitleLanguage(chosen, "")
                    })
                }
            }
        }
        PillButton {
            visible: !page.batchMode &&
                     page.embeddedSubtitleStreams.length > 0
            enabled: page.subtitlePanelMode > 0
            iconName: "layer-group"
            text: (i18n.locale, i18n.tr("convert.subtitleAddEmbedded"))
            verticalPadding: 5
            onClicked: embeddedSubtitlePopup.open()
        }
    }

    Label {
        Layout.fillWidth: true
        visible: page.subtitleBurnMode && !ffmpeg.subtitleBurnAvailable
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("convert.subtitleBurnUnavailable"))
        color: "#E59400"
        font.pixelSize: 10
    }
    Label {
        Layout.fillWidth: true
        visible: page.subtitleSoftMode &&
                 !ffmpeg.softSubtitleSupported(page.currentContainer())
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("convert.subtitleSoftUnsupported"))
        color: theme.accentTextColor
        font.pixelSize: 10
    }
    Label {
        Layout.fillWidth: true
        visible: page.subtitleBurnMode &&
                 page.subtitleTrackCount > 0 &&
                 page.selectedVideoCodecId() === "copy" &&
                 ffmpeg.subtitleBurnAvailable
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("convert.subtitleBurnReencode"))
        color: theme.accentTextColor
        font.pixelSize: 10
    }
    Label {
        Layout.fillWidth: true
        visible: page.batchMode && page.subtitlePanelActive
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("convert.subtitleBatchHint"))
        color: theme.mutedTextColor
        font.pixelSize: 10
    }

    Label {
        Layout.fillWidth: true
        visible: page.combinationError.length > 0
        wrapMode: Text.WordWrap
        text: page.combinationError
        color: "#E54D42"
        font.pixelSize: 10
    }

    Repeater {
        model: page.subtitlePlanReasonTokens
        delegate: Label {
            required property var modelData
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: page.subtitlePlanReasonText(modelData)
            color: "#E59400"
            font.pixelSize: 10
        }
    }


    Repeater {
        id: subtitleTrackRepeater
        objectName: "subtitleTrackRepeater"
        model: page.subtitleTrackModel
        delegate: ConvertSubtitleTrackCard {
            page: subtitleSection.page
        }
    }

    Popup {
        id: embeddedSubtitlePopup
        modal: true
        focus: true
        anchors.centerIn: Overlay.overlay
        width: 340
        padding: 14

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
            radius: 14
            color: theme.surfaceColor
            border.width: 1
            border.color: theme.borderColor
        }

        Overlay.modal: Rectangle {
            color: Qt.rgba(0, 0, 0, theme.dark ? 0.55 : 0.28)
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            Label {
                text: (i18n.locale, i18n.tr("convert.subtitlePickEmbedded"))
                color: theme.textColor
                font.pixelSize: 14
                font.weight: Font.Bold
            }
            Repeater {
                model: page.embeddedSubtitleStreams
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 38
                    radius: 8
                    color: streamHover.hovered ? theme.surfaceHoverColor : theme.inputColor
                    border.width: 1
                    border.color: theme.borderColor

                    HoverHandler { id: streamHover; cursorShape: Qt.PointingHandCursor }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            page.addEmbeddedSubtitleTrack(modelData)
                            embeddedSubtitlePopup.close()
                        }
                    }
                    Label {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: {
                            const lang = String(modelData.language || "")
                            const title = String(modelData.title || "")
                            let label = "#" + Number(modelData.index) + " · " + String(modelData.codec || "")
                            if (lang.length > 0) label += " · " + lang
                            if (title.length > 0) label += " · " + title
                            return label
                        }
                        color: theme.textColor
                        font.pixelSize: 12
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                PillButton {
                    text: (i18n.locale, i18n.tr("common.cancel"))
                    verticalPadding: 5
                    onClicked: embeddedSubtitlePopup.close()
                }
            }
        }
    }

    Component.onCompleted: {
        page.subtitleModeBox = subtitleModeBox
        page.subtitleTrackRepeater = subtitleTrackRepeater
    }
}
