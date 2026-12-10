import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Title + mode switch + one-line status strip for the text-codec page.
ColumnLayout {
    id: root

    required property var page

    spacing: 10

    RowLayout {
        Layout.fillWidth: true
        spacing: 12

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
            Layout.maximumWidth: 560
            Layout.preferredWidth: Math.min(statusLabel.implicitWidth, 560)
            Layout.preferredHeight: 16

            Label {
                id: statusLabel
                anchors.fill: parent
                text: root.page.statusText
                color: root.page.statusIsError ? "#D9534F" : theme.mutedTextColor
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

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            text: (i18n.locale, i18n.tr("textCodec.charset.source"))
            color: theme.mutedTextColor
            font.pixelSize: 11
        }

        CharsetMenu {
            Layout.preferredWidth: 150
            currentId: root.page.sourceCharset
            catalog: root.page.formatCatalog
            isTarget: false
            onSelected: (id) => root.page.sourceCharset = id
        }

        Label {
            text: (i18n.locale, i18n.tr("textCodec.charset.target"))
            color: theme.mutedTextColor
            font.pixelSize: 11
        }

        CharsetMenu {
            Layout.preferredWidth: 170
            currentId: root.page.targetCharset
            catalog: root.page.formatCatalog
            isTarget: true
            onSelected: (id) => root.page.targetCharset = id
        }

        PillButton {
            visible: root.page.mode === "convert"
            text: (i18n.locale, i18n.tr("textCodec.charset.reinterpret"))
            active: root.page.optReinterpret
            boldWhenActive: false
            verticalPadding: 4
            horizontalPadding: 9
            onClicked: root.page.optReinterpret = !root.page.optReinterpret
        }

        HelpTip {
            text: (i18n.locale, i18n.tr("textCodec.charset.help"))
        }

        Item { Layout.fillWidth: true }
    }

}
