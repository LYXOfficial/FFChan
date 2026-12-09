import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Paper, orientation, margins, header and page numbers shared by both compose
// tabs.
ColumnLayout {
    id: cardRoot
    property var panel: null
    spacing: 10

    readonly property var paperOptions: {
        const uiLocale = i18n.locale
        void uiLocale
        const list = [
            { id: "a4", label: "A4 · 210×297 mm" },
            { id: "a3", label: "A3 · 297×420 mm" },
            { id: "a5", label: "A5 · 148×210 mm" },
            { id: "b5", label: "B5 · 176×250 mm" },
            { id: "letter", label: "Letter · 215.9×279.4 mm" },
            { id: "legal", label: "Legal · 215.9×355.6 mm" },
            { id: "custom", label: i18n.tr("docs.compose.paperCustom") }
        ]
        if (!cardRoot.panel.isMatrix)
            list.unshift({ id: "image", label: i18n.tr("docs.compose.paperImage") })
        return list
    }

    function paperIndex(id) {
        for (let i = 0; i < paperOptions.length; i++) {
            if (paperOptions[i].id === id)
                return i
        }
        return 0
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.compose.paper"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.compose.help.paper"))
            }
        }
        AppComboBox {
            Layout.fillWidth: true
            model: cardRoot.paperOptions
            textRole: "label"
            currentIndex: cardRoot.paperIndex(cardRoot.panel.paper)
            onActivated: (idx) => cardRoot.panel.paper = cardRoot.paperOptions[idx].id
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: cardRoot.panel.paper === "custom"
            AppSpinBox {
                Layout.fillWidth: true
                value: cardRoot.panel.customWidthMm
                from: 20; to: 5000; stepSize: 1
                suffix: "mm"
                onValueModified: (v) => cardRoot.panel.customWidthMm = v
            }
            Label { text: "×"; color: theme.mutedTextColor; font.pixelSize: 13 }
            AppSpinBox {
                Layout.fillWidth: true
                value: cardRoot.panel.customHeightMm
                from: 20; to: 5000; stepSize: 1
                suffix: "mm"
                onValueModified: (v) => cardRoot.panel.customHeightMm = v
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        visible: cardRoot.panel.paper !== "image"
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: (i18n.locale, i18n.tr("docs.compose.orientation"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.compose.help.orientation"))
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("docs.compose.orientationAuto"))
                active: cardRoot.panel.orientation === "auto"
                verticalPadding: 6
                onClicked: cardRoot.panel.orientation = "auto"
            }
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("docs.compose.orientationPortrait"))
                active: cardRoot.panel.orientation === "portrait"
                verticalPadding: 6
                onClicked: cardRoot.panel.orientation = "portrait"
            }
            PillButton {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("docs.compose.orientationLandscape"))
                active: cardRoot.panel.orientation === "landscape"
                verticalPadding: 6
                onClicked: cardRoot.panel.orientation = "landscape"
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
                text: (i18n.locale, i18n.tr("docs.compose.margin"))
                color: theme.mutedTextColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("docs.compose.help.margin"))
            }
            Item { Layout.fillWidth: true }
            AppSpinBox {
                compact: true
                value: cardRoot.panel.marginMm
                from: 0; to: 120; stepSize: 1
                suffix: "mm"
                onValueModified: (v) => cardRoot.panel.marginMm = v
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        Label {
            text: (i18n.locale, i18n.tr("docs.compose.header"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        AppTextField {
            Layout.fillWidth: true
            text: cardRoot.panel.headerText
            placeholderText: (i18n.locale, i18n.tr("docs.compose.headerPlaceholder"))
            onTextEdited: cardRoot.panel.headerText = text
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("docs.compose.pageNumbers"))
            color: theme.mutedTextColor
            font.pixelSize: 12
        }
        AppSwitch {
            checked: cardRoot.panel.pageNumbers
            onToggled: cardRoot.panel.pageNumbers = checked
        }
    }
}
