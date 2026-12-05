import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Input media info strip (format / size / duration / bitrate / streams).
Rectangle {
    required property var page

    visible: page.inputPath.length > 0 && page.mediaInfo.valid === true
    Layout.fillWidth: true
    implicitHeight: infoFlow.implicitHeight + 14
    radius: 10
    color: theme.subtleColor
    border.width: 1; border.color: theme.borderColor

    Flow {
        id: infoFlow
        anchors.fill: parent
        anchors.leftMargin: 12; anchors.rightMargin: 12
        anchors.topMargin: 7; anchors.bottomMargin: 7
        spacing: 12

        Label {
            text: {
                const m = page.mediaInfo || {}
                let parts = []
                const ext = sysfetch.fileExtension(page.inputPath).toUpperCase()
                if (ext.length > 0) parts.push(ext)
                const sz = page.formatFileSize(m.size)
                if (sz.length > 0) parts.push(sz)
                if (Number(m.duration || 0) > 0) parts.push(ffmpeg.formatTime(Number(m.duration)))
                const br = page.formatBitrate(m.bitRate)
                if (br.length > 0) parts.push(br)
                return parts.join(" · ")
            }
            color: theme.textColor
            font.pixelSize: 11; font.weight: Font.DemiBold
        }

        Label {
            visible: page.mediaInfo.hasVideo === true
            text: {
                const m = page.mediaInfo || {}
                let parts = [(i18n.locale, i18n.tr("convert.infoVideo")) + ": " + String(m.videoCodec || "").toUpperCase()]
                const w = Number(m.displayWidth || m.width || 0)
                const h = Number(m.displayHeight || m.height || 0)
                if (w > 0 && h > 0) parts.push(w + "×" + h)
                const fps = Number(m.fps || 0)
                if (fps > 0) parts.push((Math.round(fps * 100) / 100) + " fps")
                if (m.pixFmt) parts.push(String(m.pixFmt))
                return parts.join(" · ")
            }
            color: theme.accentTextColor
            font.pixelSize: 11; font.weight: Font.Medium
        }

        Label {
            visible: page.mediaInfo.hasAudio === true
            text: {
                const m = page.mediaInfo || {}
                let parts = [(i18n.locale, i18n.tr("convert.infoAudio")) + ": " + String(m.audioCodec || "").toUpperCase()]
                const sr = Number(m.sampleRate || 0)
                if (sr > 0) parts.push((sr / 1000.0).toFixed(1) + " kHz")
                const ch = Number(m.channels || 0)
                if (ch > 0) parts.push(ch + "ch")
                return parts.join(" · ")
            }
            color: theme.mutedTextColor
            font.pixelSize: 11
        }
    }
}