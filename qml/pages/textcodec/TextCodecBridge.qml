import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Explains and controls the charset boundary between input and output.
// Hidden controls never appear: 0-step conversions show a single line plus an
// optional round-trip toggle; 1-step conversions show the one active charset;
// 2-step round trips spell out both directions with verbs.
Rectangle {
    id: root

    required property var page

    readonly property bool showEscapeHint: root.page.mode === "convert"
                                           && !root.page.rawInput
                                           && root.page.sourceFormat === "escape"
                                           && root.page.inputText.indexOf("\\u") >= 0

    implicitHeight: layout.implicitHeight + 14
    radius: 10
    color: theme.subtleColor
    border.width: 1
    border.color: theme.borderColor

    ColumnLayout {
        id: layout
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        anchors.topMargin: 7
        anchors.bottomMargin: 7
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FaIcon {
                name: "arrow-right"
                size: 11
                color: theme.accentTextColor
            }

            // ---- Hash mode ------------------------------------------------
            Label {
                visible: root.page.mode === "hash" && root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.hashBytes"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            Label {
                visible: root.page.mode === "hash" && !root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.hashWritePrefix"))
                color: theme.textColor
                font.pixelSize: 12
            }

            CharsetMenu {
                visible: root.page.mode === "hash" && !root.page.inputIsBytes
                Layout.preferredWidth: 164
                Layout.preferredHeight: 30
                catalog: root.page.formatCatalog
                allowAuto: false
                currentId: root.page.writeCharset
                onSelected: (id) => root.page.writeCharset = id
            }

            Label {
                visible: root.page.mode === "hash" && !root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.hashWriteSuffix"))
                color: theme.textColor
                font.pixelSize: 12
            }

            // ---- Convert: 0 steps (direct) --------------------------------
            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 0
                text: root.page.inputIsBytes
                      ? (i18n.locale, i18n.tr("textCodec.bridge.directBytes"))
                      : (i18n.locale, i18n.tr("textCodec.bridge.directText"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }

            PillButton {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 0
                text: root.page.inputIsBytes
                      ? (i18n.locale, i18n.tr("textCodec.bridge.enableTranscode"))
                      : (i18n.locale, i18n.tr("textCodec.bridge.enableMojibake"))
                boldWhenActive: false
                verticalPadding: 3
                horizontalPadding: 9
                onClicked: root.page.viaBytes = true
            }

            // ---- Convert: 1 step (text -> bytes) --------------------------
            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 1 && !root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.writePrefix"))
                color: theme.textColor
                font.pixelSize: 12
            }

            CharsetMenu {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 1 && !root.page.inputIsBytes
                Layout.preferredWidth: 164
                Layout.preferredHeight: 30
                catalog: root.page.formatCatalog
                allowAuto: false
                currentId: root.page.writeCharset
                onSelected: (id) => root.page.writeCharset = id
            }

            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 1 && !root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.writeSuffix"))
                color: theme.textColor
                font.pixelSize: 12
            }

            // ---- Convert: 1 step (bytes -> text) --------------------------
            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 1 && root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.readPrefix"))
                color: theme.textColor
                font.pixelSize: 12
            }

            CharsetMenu {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 1 && root.page.inputIsBytes
                Layout.preferredWidth: 164
                Layout.preferredHeight: 30
                catalog: root.page.formatCatalog
                allowAuto: true
                currentId: root.page.readCharset
                onSelected: (id) => root.page.readCharset = id
            }

            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 1 && root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.readSuffix"))
                color: theme.textColor
                font.pixelSize: 12
            }

            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 1
                         && root.page.inputIsBytes && root.page.readCharset === "auto"
                         && root.page.resolvedReadCharset.length > 0
                text: "· " + (i18n.locale, i18n.tr("textCodec.bridge.detectedAs"))
                      .replace("%1", root.page.formatCatalog.charsetName(root.page.resolvedReadCharset))
                color: theme.accentTextColor
                font.pixelSize: 11
            }

            // ---- Convert: 2 steps (text -> text mojibake) -----------------
            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && !root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.mojibakeWrite"))
                color: theme.textColor
                font.pixelSize: 12
            }

            CharsetMenu {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && !root.page.inputIsBytes
                Layout.preferredWidth: 158
                Layout.preferredHeight: 30
                catalog: root.page.formatCatalog
                allowAuto: false
                currentId: root.page.writeCharset
                onSelected: (id) => root.page.writeCharset = id
            }

            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && !root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.mojibakeRead"))
                color: theme.textColor
                font.pixelSize: 12
            }

            CharsetMenu {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && !root.page.inputIsBytes
                Layout.preferredWidth: 158
                Layout.preferredHeight: 30
                catalog: root.page.formatCatalog
                allowAuto: true
                currentId: root.page.readCharset
                onSelected: (id) => root.page.readCharset = id
            }

            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && !root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.mojibakeEnd"))
                color: theme.textColor
                font.pixelSize: 12
            }

            // ---- Convert: 2 steps (bytes -> bytes transcode) --------------
            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.transcodeRead"))
                color: theme.textColor
                font.pixelSize: 12
            }

            CharsetMenu {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && root.page.inputIsBytes
                Layout.preferredWidth: 158
                Layout.preferredHeight: 30
                catalog: root.page.formatCatalog
                allowAuto: true
                currentId: root.page.readCharset
                onSelected: (id) => root.page.readCharset = id
            }

            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.transcodeWrite"))
                color: theme.textColor
                font.pixelSize: 12
            }

            CharsetMenu {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && root.page.inputIsBytes
                Layout.preferredWidth: 158
                Layout.preferredHeight: 30
                catalog: root.page.formatCatalog
                allowAuto: false
                currentId: root.page.writeCharset
                onSelected: (id) => root.page.writeCharset = id
            }

            Label {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2 && root.page.inputIsBytes
                text: (i18n.locale, i18n.tr("textCodec.bridge.transcodeEnd"))
                color: theme.textColor
                font.pixelSize: 12
            }

            PillButton {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2
                iconName: "exchange-alt"
                text: ""
                boldWhenActive: false
                verticalPadding: 4
                horizontalPadding: 8
                onClicked: root.page.swapBridgeCharsets()
            }

            Item { Layout.fillWidth: true }

            PillButton {
                visible: root.page.mode === "convert" && root.page.bridgeSteps === 2
                iconName: "times"
                text: (i18n.locale, i18n.tr("textCodec.bridge.cancelVia"))
                boldWhenActive: false
                verticalPadding: 3
                horizontalPadding: 8
                onClicked: root.page.viaBytes = false
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: root.showEscapeHint

            Label {
                text: (i18n.locale, i18n.tr("textCodec.bridge.escapeHint"))
                color: theme.accentTextColor
                font.pixelSize: 11
            }

            PillButton {
                text: (i18n.locale, i18n.tr("textCodec.bridge.switchToUescape"))
                boldWhenActive: false
                verticalPadding: 2
                horizontalPadding: 8
                onClicked: root.page.sourceFormat = "uescape"
            }

            Item { Layout.fillWidth: true }
        }
    }
}
