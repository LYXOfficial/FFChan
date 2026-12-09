import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Matrix handout options: grid size, fill order, cell gap / frame / captions,
// render DPI and how each source is fitted into its cell.
ColumnLayout {
    id: cardRoot
    property var panel: null
    spacing: 10

    readonly property var gridPresets: [
        { c: 1, r: 1, label: "1×1" },
        { c: 2, r: 1, label: "2×1" },
        { c: 2, r: 2, label: "2×2" },
        { c: 3, r: 2, label: "3×2" },
        { c: 3, r: 3, label: "3×3" },
        { c: 4, r: 4, label: "4×4" }
    ]

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.compose.grid"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.compose.help.grid"))
            }
            Item { Layout.fillWidth: true }
            AppSpinBox {
                compact: true
                value: cardRoot.panel.cols
                from: 1; to: 12; stepSize: 1
                onValueModified: (v) => cardRoot.panel.cols = v
            }
            Label { text: "×"; color: theme.mutedTextColor; font.pixelSize: 13 }
            AppSpinBox {
                compact: true
                value: cardRoot.panel.rows
                from: 0; to: 12; stepSize: 1
                onValueModified: (v) => cardRoot.panel.rows = v
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: cardRoot.gridPresets
                delegate: PillButton {
                    text: modelData.label
                    active: cardRoot.panel.cols === modelData.c && cardRoot.panel.rows === modelData.r
                    boldWhenActive: false
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: {
                        cardRoot.panel.cols = modelData.c
                        cardRoot.panel.rows = modelData.r
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.compose.order"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.compose.help.order"))
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("docs.compose.orderRow"))
                active: cardRoot.panel.order === "row"
                verticalPadding: 6
                onClicked: cardRoot.panel.order = "row"
            }
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("docs.compose.orderColumn"))
                active: cardRoot.panel.order === "column"
                verticalPadding: 6
                onClicked: cardRoot.panel.order = "column"
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.gap"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        AppSpinBox {
            compact: true
            value: cardRoot.panel.gapMm
            from: 0; to: 60; stepSize: 1
            suffix: "mm"
            onValueModified: (v) => cardRoot.panel.gapMm = v
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.cellBorder"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        AppSwitch {
            checked: cardRoot.panel.cellBorder
            onToggled: cardRoot.panel.cellBorder = checked
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.compose.labels"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.compose.help.labels"))
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("docs.compose.labelsNone"))
                active: cardRoot.panel.labels === "none"
                verticalPadding: 6
                onClicked: cardRoot.panel.labels = "none"
            }
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("docs.compose.labelsIndex"))
                active: cardRoot.panel.labels === "index"
                verticalPadding: 6
                onClicked: cardRoot.panel.labels = "index"
            }
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("docs.compose.labelsName"))
                active: cardRoot.panel.labels === "name"
                verticalPadding: 6
                onClicked: cardRoot.panel.labels = "name"
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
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
                    { id: "stretch", key: "docs.compose.fitStretch" }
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
        AppSwitch {
            checked: cardRoot.panel.trimWhite
            onToggled: cardRoot.panel.trimWhite = checked
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.renderDpi"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.compose.help.renderDpi"))
        }
        AppSpinBox {
            compact: true
            value: cardRoot.panel.dpi
            from: 36; to: 1200; stepSize: 10
            suffix: "DPI"
            onValueModified: (v) => cardRoot.panel.dpi = v
        }
    }
}
