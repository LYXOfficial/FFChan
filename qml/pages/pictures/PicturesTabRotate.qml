import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// --- TAB 1 (continued): ROTATE, FLIP, ROUNDED CORNERS ---

ColumnLayout {
    required property var page
    visible: page.inspectorTab === 1
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16
    spacing: 14

    Label {
        text: (i18n.locale, i18n.tr("pictures.tab.transform"))
        color: theme.accentTextColor
        font.pixelSize: 13
        font.weight: Font.DemiBold
    }

    Flow {
        Layout.fillWidth: true; spacing: 6
        PillButton { iconName: "undo"; text: "-90°"; horizontalPadding: 10; verticalPadding: 5; onClicked: page.stepQuarterRotation(-90) }
        PillButton { iconName: "redo"; text: "+90°"; horizontalPadding: 10; verticalPadding: 5; onClicked: page.stepQuarterRotation(90) }
        PillButton { text: "180°"; active: Math.abs(page.rotateDeg) === 180; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.rotateDeg = Math.abs(page.rotateDeg) === 180 ? 0 : 180; page.schedulePreview(true) } }
        PillButton { iconName: "arrows-alt-h"; text: (i18n.locale, i18n.tr("pictures.flipH")); active: page.flipH; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.flipH = !page.flipH; page.schedulePreview(true) } }
        PillButton { iconName: "arrows-alt-v"; text: (i18n.locale, i18n.tr("pictures.flipV")); active: page.flipV; horizontalPadding: 10; verticalPadding: 5; onClicked: { page.flipV = !page.flipV; page.schedulePreview(true) } }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.angle")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: Math.round(page.rotateDeg) + "°"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: -180; to: 180; stepSize: 1; value: page.rotateDeg; onMoved: { page.rotateDeg = value; page.schedulePreview(true) } }
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("pictures.rotateScale"))
            color: theme.textColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("pictures.help.rotateScale"))
        }
        AppSwitch {
            checked: page.rotateScale
            onToggled: {
                page.rotateScale = checked
                page.hasUnsavedChanges = true
                page.schedulePreview(true)
            }
        }
    }

    RowLayout {
        visible: !page.rotateScale
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: (i18n.locale, i18n.tr("pictures.rotateCropOverflow"))
            color: theme.textColor
            font.pixelSize: 12
        }
        HelpTip {
            Layout.alignment: Qt.AlignVCenter
            text: (i18n.locale, i18n.tr("pictures.help.rotateCropOverflow"))
        }
        AppSwitch {
            checked: page.rotateCropOverflow
            onToggled: {
                page.rotateCropOverflow = checked
                page.hasUnsavedChanges = true
                page.schedulePreview(true)
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 5
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label { text: (i18n.locale, i18n.tr("pictures.rotateAlgo")); color: theme.mutedTextColor; font.pixelSize: 12 }
            HelpTip { Layout.alignment: Qt.AlignVCenter; text: (i18n.locale, i18n.tr("pictures.help.rotateAlgo")) }
        }
        AppComboBox {
            Layout.fillWidth: true
            textRole: "label"
            model: [
                { id: "supersample", label: (i18n.locale, i18n.tr("rotateAlgo.supersample")) },
                { id: "bicubic", label: (i18n.locale, i18n.tr("rotateAlgo.bicubic")) },
                { id: "bilinear", label: (i18n.locale, i18n.tr("rotateAlgo.bilinear")) },
                { id: "neighbor", label: (i18n.locale, i18n.tr("rotateAlgo.neighbor")) }
            ]
            currentIndex: page.rotateAlgo === "bicubic" ? 1
                          : (page.rotateAlgo === "bilinear" ? 2
                             : (page.rotateAlgo === "neighbor" ? 3 : 0))
            onActivated: (idx) => {
                page.rotateAlgo = model[idx].id
                page.schedulePreview(true)
            }
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 6
        RowLayout {
            Layout.fillWidth: true
            Label { text: (i18n.locale, i18n.tr("pictures.cornerRadius")); color: theme.mutedTextColor; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: page.cornerRadius + "%"; color: theme.textColor; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        AppSlider { Layout.fillWidth: true; from: 0; to: 50; stepSize: 1; value: page.cornerRadius; onMoved: { page.cornerRadius = Math.round(value); page.schedulePreview(true) } }
        Flow {
            Layout.fillWidth: true; spacing: 6
            PillButton { text: (i18n.locale, i18n.tr("pictures.cornerNone")); active: page.cornerRadius === 0; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.cornerRadius = 0; page.schedulePreview(true) } }
            PillButton { text: "12%"; active: page.cornerRadius === 12; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.cornerRadius = 12; page.schedulePreview(true) } }
            PillButton { text: "24%"; active: page.cornerRadius === 24; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.cornerRadius = 24; page.schedulePreview(true) } }
            PillButton { iconName: "circle"; text: (i18n.locale, i18n.tr("pictures.cornerCircle")); active: page.cornerRadius === 50; horizontalPadding: 10; verticalPadding: 4; onClicked: { page.cornerRadius = 50; page.schedulePreview(true) } }
        }
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: (i18n.locale, i18n.tr("pictures.cornerFollow"))
                color: theme.textColor
                font.pixelSize: 12
            }
            HelpTip {
                Layout.alignment: Qt.AlignVCenter
                text: (i18n.locale, i18n.tr("pictures.help.cornerFollow"))
            }
            AppSwitch {
                checked: page.cornerFollowRotation
                onToggled: {
                    page.cornerFollowRotation = checked
                    page.hasUnsavedChanges = true
                    page.schedulePreview(true)
                }
            }
        }
    }
}
