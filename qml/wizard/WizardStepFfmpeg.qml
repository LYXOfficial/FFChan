import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

ColumnLayout {
    required property var page
    required property var downloadDialog

    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Label { text: (i18n.locale, i18n.tr("wizard.ffmpegPath")); color: theme.textColor; font.pixelSize: 16; font.weight: Font.Bold }
        Item { Layout.fillWidth: true }
        Label {
            text: page.ffmpegOk ? (i18n.locale, i18n.tr("home.ffmpegReady")) : (i18n.locale, i18n.tr("wizard.ffmpegPath.invalidFFmpeg"))
            color: page.ffmpegOk ? "#2EB872" : "#E54D42"
            font.pixelSize: 12; font.weight: Font.DemiBold
        }
    }

    Label {
        Layout.fillWidth: true; wrapMode: Text.WordWrap
        text: (i18n.locale, i18n.tr("wizard.ffmpegExplain"))
        color: theme.mutedTextColor; font.pixelSize: 12
    }

    RowLayout {
        Layout.fillWidth: true; spacing: 8
        AppTextField {
            Layout.fillWidth: true
            Layout.minimumWidth: 120
            text: page.selectedFFmpeg
            placeholderText: Qt.platform.os === "windows" ? "C:/ffmpeg/bin/ffmpeg.exe" : "/usr/bin/ffmpeg"
            onTextEdited: { page.selectedFFmpeg = text; page.verifyCurrent() }
        }
        PillButton {
            iconName: "folder-open"
            text: (i18n.locale, i18n.tr("common.browse"))
            onClicked: {
                const p = sysfetch.openFile(Qt.platform.os === "windows" ? "ffmpeg.exe (ffmpeg.exe);;All (*)" : "ffmpeg*", (i18n.locale, i18n.tr("wizard.ffmpegPath.browse")))
                if (p && p.length > 0) { page.selectedFFmpeg = p; page.verifyCurrent() }
            }
        }
    }

    // Auto-scanned candidates: one eliding row per valid binary so a
    // long Windows path can never widen the wizard past the window.
    ColumnLayout {
        visible: page.scannedPaths.length > 0
        Layout.fillWidth: true; spacing: 5
        Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("wizard.ffmpegPath.hint")); color: theme.mutedTextColor; font.pixelSize: 11; elide: Text.ElideRight }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            Repeater {
                model: page.scannedPaths
                delegate: Rectangle {
                    id: candidateRow
                    required property string modelData
                    readonly property bool isSelected: page.selectedFFmpeg === modelData
                    Layout.fillWidth: true
                    implicitHeight: 32
                    radius: 8
                    color: isSelected ? theme.accentSoftColor
                                      : candidateHover.hovered ? theme.surfaceHoverColor : theme.subtleColor
                    border.width: 1
                    border.color: isSelected ? theme.accentTextColor : theme.borderColor

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 6
                        FaIcon {
                            visible: candidateRow.isSelected
                            name: "check"
                            size: 10
                            color: theme.accentTextColor
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: candidateRow.modelData
                            color: candidateRow.isSelected ? theme.accentTextColor : theme.textColor
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                        }
                    }

                    HoverHandler { id: candidateHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        onTapped: {
                            page.selectedFFmpeg = modelData
                            page.verifyCurrent()
                        }
                    }
                }
            }
        }
    }

    // Compact install-source selector. The dialog itself carries the
    // full dual-track list (package manager vs binary download).
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        visible: page.isWindows || linuxFFmpegSetup.supported

        Label {
            text: (i18n.locale, i18n.tr("ffmpegSource.label"))
            color: theme.mutedTextColor
            font.pixelSize: 11
        }

        AppComboBox {
            id: wizardSourceBox
            Layout.fillWidth: true
            Layout.minimumWidth: 120
            model: downloadDialog.platformSources
            textRole: "label"
            currentIndex: {
                const sources = downloadDialog.platformSources
                const chosen = downloadDialog.sourceId.length > 0
                               ? downloadDialog.sourceId
                               : downloadDialog.defaultSource()
                for (let i = 0; i < sources.length; i++) {
                    if (sources[i].id === chosen) return i
                }
                return 0
            }
            onActivated: (idx) => {
                if (idx >= 0 && idx < model.length) {
                    downloadDialog.userPickedSource = true
                    downloadDialog.sourceId = model[idx].id
                }
            }
        }

        PillButton {
            iconName: "download"
            text: (i18n.locale, i18n.tr("ffmpegDownload.openButton"))
            verticalPadding: 5
            horizontalPadding: 11
            onClicked: downloadDialog.openDialog(downloadDialog.sourceId)
        }
    }

    // Helpful OS install tip when not found
    Rectangle {
        visible: !page.ffmpegOk
        Layout.fillWidth: true
        implicitHeight: tipLbl.implicitHeight + 16
        radius: 10
        color: theme.subtleColor
        Label {
            id: tipLbl
            anchors.fill: parent; anchors.margins: 8
            wrapMode: Text.WordWrap
            color: theme.mutedTextColor; font.pixelSize: 11
            text: Qt.platform.os === "windows"
                  ? (i18n.locale, i18n.tr("wizard.ffmpegPath.winHint"))
                  : (i18n.locale, i18n.tr("wizard.ffmpegPath.linuxHint"))
        }
    }

    Item { Layout.fillHeight: true }
}
