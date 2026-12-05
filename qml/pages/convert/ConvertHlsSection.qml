import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// HLS playlist parameters (m3u8/m3u only).
ColumnLayout {
    required property var page
    Layout.fillWidth: true
    spacing: 6
    visible: ["m3u8", "m3u"].indexOf(page.currentContainer()) >= 0
    Label {
        text: (i18n.locale, i18n.tr("convert.hlsOptions"))
        color: theme.mutedTextColor
        font.pixelSize: 12
        font.weight: Font.DemiBold
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    text: (i18n.locale, i18n.tr("convert.hlsSegmentDuration"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hlsTime")) }
            }
            AppSpinBox {
                id: hlsTimeField
                Layout.fillWidth: true
                value: 2
                from: 1
                to: 60
                stepSize: 1
                suffix: "s"
                onValueModified: page.markParamsDirty()
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    text: (i18n.locale, i18n.tr("convert.hlsSegmentCount"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                }
                HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hlsList")) }
            }
            AppSpinBox {
                id: hlsListSizeField
                Layout.fillWidth: true
                value: 0
                from: 0
                to: 1000
                stepSize: 1
                onValueModified: page.markParamsDirty()
            }
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                text: (i18n.locale, i18n.tr("convert.hlsSegmentType"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("convert.help.hlsType")) }
        }
        AppComboBox {
            id: hlsSegmentTypeBox
            Layout.fillWidth: true
            model: [
                { id: "mpegts", label: "MPEG-TS" },
                { id: "fmp4", label: "fMP4" }
            ]
            textRole: "label"
            onActivated: page.markParamsDirty()
        }
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("convert.hlsSegmentHint"))
        color: theme.mutedTextColor
        font.pixelSize: 10
    }

    Component.onCompleted: {
        page.hlsTimeField = hlsTimeField
        page.hlsListSizeField = hlsListSizeField
        page.hlsSegmentTypeBox = hlsSegmentTypeBox
    }
}
