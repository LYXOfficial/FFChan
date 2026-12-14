import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// Six inspector tab pills.
Flow {
    required property var page

    visible: page.studioMode === 0
    Layout.fillWidth: true
    Layout.margins: 12
    spacing: 6
    PillButton { horizontalPadding: 9; verticalPadding: 5; boldWhenActive: false; iconName: "video"; text: (i18n.locale, i18n.tr("convert.tab.video")); active: page.inspectorTab === 0; onClicked: page.inspectorTab = 0 }
    PillButton { horizontalPadding: 9; verticalPadding: 5; boldWhenActive: false; iconName: "volume-up"; text: (i18n.locale, i18n.tr("convert.tab.audio")); active: page.inspectorTab === 1; onClicked: page.inspectorTab = 1 }
    PillButton { horizontalPadding: 9; verticalPadding: 5; boldWhenActive: false; iconName: "sliders-h"; text: (i18n.locale, i18n.tr("convert.tab.mix")); active: page.inspectorTab === 2; onClicked: page.inspectorTab = 2 }
    PillButton { horizontalPadding: 9; verticalPadding: 5; boldWhenActive: false; iconName: "swatchbook"; enabled: page.allowVideoFx; text: (i18n.locale, i18n.tr("convert.tab.fx")); active: page.inspectorTab === 3; onClicked: page.inspectorTab = 3 }
    PillButton { horizontalPadding: 9; verticalPadding: 5; boldWhenActive: false; iconName: "cut"; enabled: !page.batchMode; text: (i18n.locale, i18n.tr("convert.tab.output")); active: page.inspectorTab === 4; onClicked: page.inspectorTab = 4 }
    PillButton { horizontalPadding: 9; verticalPadding: 5; boldWhenActive: false; iconName: "info-circle"; text: (i18n.locale, i18n.tr("convert.tab.metadata")); active: page.inspectorTab === 5; onClicked: page.inspectorTab = 5 }
}