import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Title, mode switch, one-click presets, status strip and the bridge.
ColumnLayout {
    id: root

    required property var page

    spacing: 10

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2

        Label {
            text: (i18n.locale, i18n.tr("textCodec.title"))
            color: theme.textColor
            font.pixelSize: 22
            font.weight: Font.Bold
        }

        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("textCodec.subtitle"))
            color: theme.mutedTextColor
            font.pixelSize: 12
            elide: Text.ElideRight
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        PillButton {
            iconName: "exchange-alt"
            text: (i18n.locale, i18n.tr("textCodec.mode.convert"))
            active: root.page.mode === "convert"
            boldWhenActive: false
            verticalPadding: 5
            horizontalPadding: 11
            onClicked: root.page.mode = "convert"
        }

        PillButton {
            iconName: "hashtag"
            text: (i18n.locale, i18n.tr("textCodec.mode.hash"))
            active: root.page.mode === "hash"
            boldWhenActive: false
            verticalPadding: 5
            horizontalPadding: 11
            onClicked: root.page.mode = "hash"
        }

        Item { Layout.fillWidth: true }

        Item {
            visible: root.page.statusText.length > 0 && !root.page.statusIsError
            Layout.maximumWidth: 420
            Layout.preferredWidth: Math.min(statusLabel.implicitWidth, 420)
            Layout.preferredHeight: 16

            Label {
                id: statusLabel
                anchors.fill: parent
                text: root.page.statusText
                color: theme.mutedTextColor
                font.pixelSize: 11
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignRight
            }

            HoverHandler { id: statusHover }

            HelpToolTip {
                visible: statusHover.hovered && statusLabel.truncated
                text: root.page.statusText
                maxTextWidth: 420
            }
        }
    }

    TextCodecBridge {
        Layout.fillWidth: true
        page: root.page
    }
}
