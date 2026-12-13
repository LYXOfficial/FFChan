import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Digest list for the text-codec page: the HMAC key field, the one-way warning
// and one copyable row per algorithm.
ColumnLayout {
    id: root

    required property var page

    spacing: 8

    function hashLabel(id) {
        const labels = {
            "md4": "MD4", "md5": "MD5", "sha1": "SHA-1", "sha224": "SHA-224",
            "sha256": "SHA-256", "sha384": "SHA-384", "sha512": "SHA-512",
            "sha3_256": "SHA3-256", "sha3_512": "SHA3-512",
            "blake2b256": "BLAKE2b-256", "blake2b512": "BLAKE2b-512",
            "blake2s256": "BLAKE2s-256", "crc32": "CRC32", "crc32c": "CRC32C",
            "adler32": "Adler-32", "hmac_md5": "HMAC-MD5", "hmac_sha1": "HMAC-SHA-1",
            "hmac_sha224": "HMAC-SHA-224", "hmac_sha256": "HMAC-SHA-256",
            "hmac_sha384": "HMAC-SHA-384", "hmac_sha512": "HMAC-SHA-512"
        }
        return labels[id] !== undefined ? labels[id] : id
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            text: (i18n.locale, i18n.tr("textCodec.hash.key"))
            color: theme.mutedTextColor
            font.pixelSize: 11
        }

        AppTextField {
            id: keyField
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            text: root.page.hashKey
            placeholderText: (i18n.locale, i18n.tr("textCodec.hash.keyPlaceholder"))
            font.pixelSize: 12
            onTextChanged: if (root.page.hashKey !== text) root.page.hashKey = text
        }

        HelpTip {
            text: (i18n.locale, i18n.tr("textCodec.hash.keyHelp"))
        }
    }

    Label {
        Layout.fillWidth: true
        text: (i18n.locale, i18n.tr("textCodec.hash.note"))
        color: theme.mutedTextColor
        font.pixelSize: 10
        wrapMode: Text.Wrap
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: theme.borderColor
    }

    ListView {
        id: hashList
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 2
        model: root.page.hashRows
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {
            policy: hashList.contentHeight > hashList.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
            width: 8
        }

        delegate: Item {
            id: hashRow
            required property var modelData
            width: hashList.width
            height: 32

            readonly property string value: root.page.hashBase64 ? modelData.base64 : modelData.hex

            RowLayout {
                anchors.fill: parent
                spacing: 6

                Label {
                    Layout.preferredWidth: 92
                    text: root.hashLabel(hashRow.modelData.id)
                    color: hashRow.modelData.keyed ? theme.accentTextColor : theme.mutedTextColor
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                Label {
                    id: valueLabel
                    Layout.fillWidth: true
                    text: hashRow.value
                    color: theme.textColor
                    font.family: "monospace"
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                    verticalAlignment: Text.AlignVCenter
                }

                HoverHandler { id: valueHover }

                HelpToolTip {
                    visible: valueHover.hovered && valueLabel.truncated
                    text: hashRow.value
                    monospace: true
                    wrapAnywhere: true
                    maxTextWidth: 520
                }

                PillButton {
                    iconName: "copy"
                    text: ""
                    boldWhenActive: false
                    verticalPadding: 4
                    horizontalPadding: 8
                    onClicked: root.page.copyHashRow(hashRow.modelData)
                }
            }
        }
    }

    Label {
        Layout.fillWidth: true
        visible: root.page.hashRows.length === 0 && !root.page.hashError
        text: (i18n.locale, i18n.tr("textCodec.hash.empty"))
        color: theme.mutedTextColor
        font.pixelSize: 11
    }

    Label {
        Layout.fillWidth: true
        visible: root.page.warningText.length > 0
        text: root.page.warningText
        color: theme.accentTextColor
        font.pixelSize: 10
        wrapMode: Text.Wrap
    }

    Connections {
        target: root.page
        function onHashKeyChanged() {
            if (keyField.text !== root.page.hashKey)
                keyField.text = root.page.hashKey
        }
    }
}
