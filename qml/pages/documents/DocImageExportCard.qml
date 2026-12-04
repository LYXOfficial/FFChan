import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    property var page: null
    spacing: 12

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        Label {
            text: (i18n.locale, i18n.tr("docs.imageMode"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("docs.help.imageMode"))
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PillButton {
                Layout.fillWidth: true
                iconName: "arrows-alt-v"
                text: (i18n.locale, i18n.tr("docs.longImage"))
                active: page.stitchLongImage
                verticalPadding: 6
                onClicked: page.stitchLongImage = true
            }
            PillButton {
                Layout.fillWidth: true
                iconName: "copy"
                text: (i18n.locale, i18n.tr("docs.perPage"))
                active: !page.stitchLongImage
                verticalPadding: 6
                onClicked: page.stitchLongImage = false
            }
        }
    }

    // Grid Stitching Layout (C x R, shown in stitched long-image mode)
    ColumnLayout {
        visible: page.stitchLongImage
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.stitchGrid"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.help.stitchGrid"))
            }
            Item { Layout.fillWidth: true }
            AppTextField {
                Layout.preferredWidth: 46
                text: String(page.stitchCols)
                horizontalAlignment: Text.AlignHCenter
                validator: IntValidator { bottom: 1; top: 10 }
                onEditingFinished: {
                    const v = parseInt(text)
                    if (!isNaN(v)) page.stitchCols = Math.max(1, Math.min(10, v))
                    else text = String(page.stitchCols)
                }
            }
            Label {
                text: "×"
                color: theme.mutedTextColor
                font.pixelSize: 13
            }
            AppTextField {
                Layout.preferredWidth: 46
                text: page.stitchRows > 0 ? String(page.stitchRows) : ""
                placeholderText: "N"
                horizontalAlignment: Text.AlignHCenter
                validator: IntValidator { bottom: 0; top: 50 }
                onEditingFinished: {
                    if (text.trim().length === 0) {
                        page.stitchRows = 0
                        return
                    }
                    const v = parseInt(text)
                    if (!isNaN(v)) page.stitchRows = Math.max(0, Math.min(50, v))
                    else text = page.stitchRows > 0 ? String(page.stitchRows) : ""
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: page.gridPresets
                delegate: PillButton {
                    text: modelData.label
                    active: page.stitchCols === modelData.c && page.stitchRows === modelData.r
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: {
                        page.stitchCols = modelData.c
                        page.stitchRows = modelData.r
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
            spacing: 8
            Label {
                text: (i18n.locale, i18n.tr("docs.renderDpi"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.help.renderDpi"))
            }
            Item { Layout.fillWidth: true }
            AppTextField {
                Layout.preferredWidth: 74
                text: String(page.renderDpi)
                horizontalAlignment: Text.AlignHCenter
                validator: IntValidator { bottom: 72; top: 1200 }
                onEditingFinished: {
                    const v = parseInt(text)
                    if (!isNaN(v)) page.renderDpi = Math.max(72, Math.min(1200, v))
                    else text = String(page.renderDpi)
                }
            }
            Label {
                text: "DPI"
                color: theme.mutedTextColor
                font.pixelSize: 11
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: page.dpiPresets
                delegate: PillButton {
                    text: modelData + " DPI"
                    active: page.renderDpi === modelData
                    horizontalPadding: 9
                    verticalPadding: 4
                    onClicked: page.renderDpi = modelData
                }
            }
        }
    }
}
