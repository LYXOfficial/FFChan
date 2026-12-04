import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    property var page: null
    anchors.centerIn: parent
    spacing: 10

    Rectangle {
        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: 72; Layout.preferredHeight: 72; radius: 20
        color: theme.accentSoftColor
        border.width: 1; border.color: theme.accentBorderColor
        FaIcon {
            anchors.centerIn: parent
            name: {
                const ext = sysfetch.fileExtension(page.inputPath)
                if (ext === "pdf") return "file-pdf"
                if (ext === "ppt" || ext === "pptx" || ext === "odp") return "file-powerpoint"
                if (ext === "xls" || ext === "xlsx" || ext === "ods") return "file-excel"
                return "file-word"
            }
            size: 30
            color: theme.accentTextColor
        }
    }

    Label {
        Layout.alignment: Qt.AlignHCenter
        Layout.maximumWidth: 340
        text: sysfetch.fileName(page.inputPath)
        color: theme.textColor
        font.pixelSize: 15
        font.weight: Font.DemiBold
        elide: Text.ElideMiddle
    }

    Label {
        Layout.alignment: Qt.AlignHCenter
        text: sysfetch.fileExtension(page.inputPath).toUpperCase()
        color: theme.accentTextColor
        font.pixelSize: 12
        font.weight: Font.Medium
    }
}
