import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Image -> PDF placement options: fit mode, mixed-size handling, rotation,
// white-border trimming and resolution.
ColumnLayout {
    id: cardRoot
    property var panel: null
    spacing: 10

    readonly property bool pageFollowsImage: panel.paper === "image"

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        visible: !cardRoot.pageFollowsImage
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.compose.fit"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.compose.help.fit"))
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: [
                    { id: "contain", key: "docs.compose.fitContain" },
                    { id: "cover", key: "docs.compose.fitCover" },
                    { id: "stretch", key: "docs.compose.fitStretch" },
                    { id: "actual", key: "docs.compose.fitActual" }
                ]
                delegate: PillButton {
                    text: (i18n.locale, i18n.tr(modelData.key))
                    active: cardRoot.panel.fit === modelData.id
                    boldWhenActive: false
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: cardRoot.panel.fit = modelData.id
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        visible: !cardRoot.pageFollowsImage
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.uniformScale"))
            color: theme.mutedTextColor
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.compose.help.uniformScale"))
        }
        AppSwitch {
            checked: cardRoot.panel.uniformScale
            onToggled: cardRoot.panel.uniformScale = checked
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        visible: !cardRoot.pageFollowsImage && !cardRoot.panel.uniformScale
                 && (cardRoot.panel.fit === "contain" || cardRoot.panel.fit === "cover")
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.upscale"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.compose.help.upscale"))
        }
        AppSwitch {
            checked: cardRoot.panel.upscale
            onToggled: cardRoot.panel.upscale = checked
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.compose.rotation"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.compose.help.rotation"))
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: [0, 90, 180, 270]
                delegate: PillButton {
                    text: modelData + "°"
                    active: cardRoot.panel.rotationDeg === modelData
                    boldWhenActive: false
                    horizontalPadding: 10
                    verticalPadding: 4
                    onClicked: cardRoot.panel.rotationDeg = modelData
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.autoRotate"))
            color: theme.mutedTextColor
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.compose.help.autoRotate"))
        }
        AppSwitch {
            checked: cardRoot.panel.autoRotate
            onToggled: cardRoot.panel.autoRotate = checked
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.trimWhite"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.compose.help.trimWhite"))
        }
        AppSwitch {
            checked: cardRoot.panel.trimWhite
            onToggled: cardRoot.panel.trimWhite = checked
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        visible: cardRoot.panel.trimWhite
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.trimThreshold"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.compose.help.trimThreshold"))
        }
        AppSpinBox {
            compact: true
            value: cardRoot.panel.trimThreshold
            from: 16; to: 255; stepSize: 1
            onValueModified: (v) => cardRoot.panel.trimThreshold = v
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.dpi"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.compose.help.dpi"))
        }
        AppSpinBox {
            compact: true
            value: cardRoot.panel.dpi
            from: 36; to: 1200; stepSize: 10
            suffix: "DPI"
            onValueModified: (v) => cardRoot.panel.dpi = v
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.maxDpi"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.compose.help.maxDpi"))
        }
        AppSpinBox {
            compact: true
            value: cardRoot.panel.maxDpi
            from: 0; to: 1200; stepSize: 10
            suffix: "DPI"
            onValueModified: (v) => cardRoot.panel.maxDpi = v
        }
    }
}
