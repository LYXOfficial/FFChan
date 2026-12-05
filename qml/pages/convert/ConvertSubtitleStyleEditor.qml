import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// lint:allow-long-file: single-track ASS style editor; the controls are only meaningful together

// Inline ASS style editor for one subtitle track (font, size, colours, outline,
// shadow, background box, margins and numpad alignment).
Rectangle {
    id: styleEditorBox
    objectName: "subtitleStyleEditor"
    required property var page
    required property int trackIndex
    required property var trackStyle
    property string trackLanguage: ""
    required property bool expanded
    required property bool burnTrack
    required property bool assSource
    required property bool followSourceStyle
    Layout.fillWidth: true
    visible: expanded &&
             page.subtitlePanelMode === 2 &&
             burnTrack
    implicitHeight: visible ? (styleEditorCol.implicitHeight + 14 + (followRow.visible ? 30 : 0)) : 0
    radius: 8
    color: theme.surfaceColor
    border.width: 1
    border.color: theme.borderColor

    // DEC-04: ASS/SSA tracks can keep their own styling; while following it the
    // custom style controls below are disabled instead of silently ignored.
    RowLayout {
        id: followRow
        visible: styleEditorBox.assSource
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 7
        anchors.rightMargin: 7
        anchors.topMargin: 7
        height: visible ? 24 : 0
        spacing: 6
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("convert.subtitleFollowSource"))
            color: theme.mutedTextColor
            font.pixelSize: 11
        }
        AppSwitch {
            checked: styleEditorBox.followSourceStyle
            onToggled: page.setSubtitleTrackFollowSourceStyle(trackIndex, checked)
        }
    }

    ColumnLayout {
        id: styleEditorCol
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: followRow.visible ? followRow.bottom : parent.top
        anchors.leftMargin: 7
        anchors.rightMargin: 7
        anchors.bottomMargin: 7
        anchors.topMargin: followRow.visible ? 2 : 7
        enabled: !styleEditorBox.followSourceStyle
        opacity: styleEditorBox.followSourceStyle ? 0.55 : 1.0
        spacing: 5

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label {
                text: (i18n.locale, i18n.tr("convert.subtitleFont"))
                color: theme.mutedTextColor
                font.pixelSize: 10
                font.weight: Font.Medium
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 28
                radius: 7
                color: fontBtnHover.hovered ? theme.surfaceHoverColor : theme.inputColor
                border.width: 1
                border.color: fontBtnHover.hovered ? theme.accentBorderColor : theme.borderColor

                Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
                Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

                HoverHandler { id: fontBtnHover; cursorShape: Qt.PointingHandCursor }
                MouseArea {
                    anchors.fill: parent
                    onClicked: page.openSubtitleFont(trackIndex)
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 6
                    FaIcon {
                        name: "font"
                        size: 11
                        color: theme.accentTextColor
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        readonly property string effectiveFont: {
                            const explicit = String(trackStyle.font || "").trim()
                            if (explicit.length > 0)
                                return explicit
                            const lang = String(trackLanguage || "").trim() || (i18n.locale === "zh_CN" ? "zho" : "eng")
                            return ffmpeg.defaultSubtitleFontForLanguage(lang)
                        }
                        text: effectiveFont.length > 0 ? effectiveFont : (i18n.locale, i18n.tr("convert.subtitleFontAuto"))
                        font.family: effectiveFont.length > 0 ? effectiveFont : Qt.application.font.family
                        color: theme.textColor
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                    FaIcon {
                        name: "chevron-right"
                        size: 10
                        color: theme.mutedTextColor
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleColor"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                ConvertSubtitleColorField {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    value: String(trackStyle.color || "#FFFFFF")
                    onClicked: page.openSubtitleColor(trackIndex, "color")
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleOutlineColor"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                ConvertSubtitleColorField {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    value: String(trackStyle.outlineColor || "#000000")
                    onClicked: page.openSubtitleColor(trackIndex, "outlineColor")
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 3
            columnSpacing: 6
            rowSpacing: 4

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleFontSize"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                AppSpinBox {
                    id: fontSizeSpin
                    compact: true
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    value: Math.round(Number(trackStyle.fontSize || 24))
                    from: 4
                    to: 200
                    stepSize: 1
                    suffix: "pt"
                    onValueModified: (v) => page.setSubtitleTrackStyle(trackIndex, "fontSize", v)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleOutlineWidth"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                AppSpinBox {
                    id: outlineWidthSpin
                    compact: true
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    value: Math.round(Number(trackStyle.outlineWidth || 0))
                    from: 0
                    to: 10
                    stepSize: 1
                    onValueModified: (v) => page.setSubtitleTrackStyle(trackIndex, "outlineWidth", v)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleShadow"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                AppSpinBox {
                    id: shadowSpin
                    compact: true
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    value: Math.round(Number(trackStyle.shadow || 0))
                    from: 0
                    to: 10
                    stepSize: 1
                    onValueModified: (v) => page.setSubtitleTrackStyle(trackIndex, "shadow", v)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleMarginH"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                AppSpinBox {
                    id: marginHSpin
                    compact: true
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    value: Math.round(Number(trackStyle.marginH || 0))
                    from: 0
                    to: 640
                    stepSize: 2
                    onValueModified: (v) => page.setSubtitleTrackStyle(trackIndex, "marginH", v)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleMarginV"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                AppSpinBox {
                    id: marginVSpin
                    compact: true
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    value: Math.round(Number(trackStyle.marginV || 0))
                    from: 0
                    to: 640
                    stepSize: 2
                    onValueModified: (v) => page.setSubtitleTrackStyle(trackIndex, "marginV", v)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            ColumnLayout {
                id: backBoxSection
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                readonly property bool hasBackBox: String(trackStyle.backColor || "").length > 0
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleBackground"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    PillButton {
                        Layout.fillWidth: !backBoxSection.hasBackBox
                        active: backBoxSection.hasBackBox
                        iconName: backBoxSection.hasBackBox ? "check" : ""
                        text: (i18n.locale, i18n.tr("convert.subtitleBackgroundBox"))
                        verticalPadding: 4
                        horizontalPadding: 8
                        onClicked: {
                            const enabled = backBoxSection.hasBackBox
                            page.setSubtitleTrackStyle(trackIndex, "backColor", enabled ? "" : "#CC000000")
                        }
                    }
                    ConvertSubtitleColorField {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: backBoxSection.hasBackBox
                        value: String(trackStyle.backColor || "#CC000000")
                        onClicked: page.openSubtitleColor(trackIndex, "backColor")
                    }
                }
            }

            ColumnLayout {
                Layout.preferredWidth: 84
                Layout.maximumWidth: 84
                spacing: 2
                Label {
                    text: (i18n.locale, i18n.tr("convert.subtitleAlignment"))
                    color: theme.mutedTextColor
                    font.pixelSize: 10
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 28
                    radius: 7
                    color: theme.inputColor
                    border.width: 1
                    border.color: theme.borderColor

                    Grid {
                        anchors.centerIn: parent
                        columns: 3
                        spacing: 2
                        Repeater {
                            // ASS numpad layout: 7-9 top, 4-6 middle, 1-3 bottom.
                            model: [7, 8, 9, 4, 5, 6, 1, 2, 3]
                            delegate: Rectangle {
                                required property int modelData
                                readonly property bool selected: Number(trackStyle.alignment || 2) === modelData
                                width: 16
                                height: 6
                                radius: 2
                                color: selected
                                       ? theme.accentTextColor
                                       : (alignCellHover.hovered ? theme.accentSoftColor : theme.subtleColor)
                                border.width: 1
                                border.color: selected
                                              ? theme.accentTextColor
                                              : (alignCellHover.hovered ? theme.accentBorderColor : theme.borderColor)
                                HoverHandler { id: alignCellHover; cursorShape: Qt.PointingHandCursor }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: page.setSubtitleTrackStyle(trackIndex, "alignment", modelData)
                                }
                            }
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: (i18n.locale, i18n.tr("convert.subtitleStyleHint"))
            color: theme.mutedTextColor
            font.pixelSize: 10
        }
    }

    // Spin boxes lose their value bindings after a user edit; push external
    // style changes back explicitly when the track model changes.
    Connections {
        target: page
        function onSubtitleRevisionChanged() {
            fontSizeSpin.value = Math.round(Number(trackStyle.fontSize || 24))
            outlineWidthSpin.value = Math.round(Number(trackStyle.outlineWidth || 0))
            shadowSpin.value = Math.round(Number(trackStyle.shadow || 0))
            marginHSpin.value = Math.round(Number(trackStyle.marginH || 0))
            marginVSpin.value = Math.round(Number(trackStyle.marginV || 0))
        }
    }
}
