import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Single-segment trim, independent reverse and advanced parameters.
ColumnLayout {
    required property var page
    visible: page.inspectorTab === 4
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; spacing: 12

    RowLayout {
        Layout.fillWidth: true; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.startTime")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.trimStart")) }
            }
            AppTextField { Layout.fillWidth: true; text: page.startSec > 0 ? String(page.startSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
            onEditingFinished: page.applyTrimStart(text) }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label { text: (i18n.locale, i18n.tr("convert.endTime")); color: theme.mutedTextColor; font.pixelSize: 12 }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.trimEnd")) }
            }
            AppTextField { Layout.fillWidth: true; text: page.endSec > 0 ? String(page.endSec) : ""; placeholderText: "0.0 s"; validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
            onEditingFinished: page.applyTrimEnd(text) }
        }
    }

    // Independent Video & Audio Reverse toggles
    RowLayout {
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.reverseVideo")); color: theme.textColor; font.pixelSize: 13 }
        AppSwitch { checked: page.reverseVideo; onToggled: { page.reverseVideo = checked; page.hasUnsavedChanges = true } }
    }
    RowLayout {
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.reverseAudio")); color: theme.textColor; font.pixelSize: 13 }
        AppSwitch { checked: page.reverseAudio; onToggled: { page.reverseAudio = checked; page.hasUnsavedChanges = true } }
    }
    RowLayout {
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("convert.stripMeta")); color: theme.textColor; font.pixelSize: 13 }
        HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.stripMeta")) }
        AppSwitch { id: stripMetaSwitch; checked: false; onToggled: page.markParamsDirty() }
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("convert.extraArgs")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.extraArgs")) }
        }
        AppTextField { id: extraArgsField; Layout.fillWidth: true; placeholderText: "-tune animation"; onTextEdited: page.markParamsDirty() }
    }

    Component.onCompleted: {
        page.stripMetaSwitch = stripMetaSwitch
        page.extraArgsField = extraArgsField
    }
}
