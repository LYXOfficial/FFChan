import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Sub-tab 0: video encoder, HLS, subtitles, rate control, target size,
// resolution/fps options and parallelism.
ColumnLayout {
    id: videoTab
    required property var page

    visible: page.inspectorTab === 0
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
    Layout.fillWidth: true; spacing: 12

    ConvertVideoSourceSection { page: videoTab.page }
    ConvertHlsSection { page: videoTab.page }
    ConvertSubtitleSection { page: videoTab.page }
    ConvertRateControlSection { page: videoTab.page }
    ConvertTargetSizeCard { page: videoTab.page }
    ConvertVideoQualitySections { page: videoTab.page }
    ConvertParallelismCard { page: videoTab.page }
    ConvertFaststartRow { page: videoTab.page }
    ConvertGifLoopSection { page: videoTab.page }
}
