import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Left navigation rail: brand header, page navigation, quick theme switch and
// the FFmpeg engine status footer. The main window owns the active tab and
// handles every navigation request through tabSelected().
Rectangle {
    id: root

    required property int currentTab
    signal tabSelected(int index)

    color: theme.sidebarColor

    Behavior on color { ColorAnimation { duration: 150 } }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 5

        // Brand Header (borderless crisp logo!)
        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 12
            Layout.leftMargin: 4
            spacing: 10

            Image {
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                sourceSize: Qt.size(72, 72)
                source: "qrc:/icon.png"
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                Row {
                    spacing: 6
                Label {
                    text: "FFChan"
                    color: theme.textColor
                    font.pixelSize: 15
                    font.weight: Font.Bold
                }
                    Label {
                        anchors.baseline: parent.children[0].baseline
                        text: appVersion
                        color: theme.mutedTextColor
                        opacity: 0.6
                        font.pixelSize: 11
                    }
                }

                Label {
                    text: (i18n.locale, i18n.tr("app.tagline"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        // Navigation Items
        Repeater {
            model: [
                { titleKey: "app.tab.home", icon: "home" },
                { titleKey: "app.tab.convert", icon: "film" },
                { titleKey: "app.tab.pictures", icon: "image" },
                { titleKey: "app.tab.documents", icon: "file-alt" },
                { titleKey: "app.tab.codeShot", icon: "code" },
                { titleKey: "app.tab.textCodec", icon: "square-binary" },
                { titleKey: "app.tab.settings", icon: "cog" }
            ]

            delegate: Rectangle {
                id: navItem
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                radius: 10

                readonly property bool selected: root.currentTab === index
                readonly property color clearHover: Qt.rgba(theme.sidebarHoverColor.r, theme.sidebarHoverColor.g, theme.sidebarHoverColor.b, 0.0)

                color: selected
                       ? theme.accentSoftColor
                       : navHover.hovered
                         ? theme.sidebarHoverColor
                         : clearHover

                Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
                scale: navTap.pressed ? 0.97 : 1.0
                Behavior on scale { NumberAnimation { duration: 100; easing.type: Easing.OutCubic } }

                Rectangle {
                    width: 3
                    height: navItem.selected ? 18 : 0
                    radius: 1.5
                    color: theme.accentTextColor
                    anchors.left: parent.left
                    anchors.leftMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    Behavior on height { NumberAnimation { duration: 180; easing.type: Easing.OutExpo } }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 10

                    FaIcon {
                        name: modelData.icon
                        size: 15
                        color: navItem.selected ? theme.accentTextColor : theme.mutedTextColor
                        scale: (navItem.selected || navHover.hovered) ? 1.06 : 1.0

                        Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
                        Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr(modelData.titleKey))
                        color: navItem.selected ? theme.textColor : theme.mutedTextColor
                        font.pixelSize: 13
                        font.weight: navItem.selected ? Font.DemiBold : Font.Medium
                        elide: Text.ElideRight

                        Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
                    }
                }

                activeFocusOnTab: true
                border.width: navItem.activeFocus ? 1 : 0
                border.color: theme.accentTextColor
                Accessible.role: Accessible.Button
                Accessible.name: (i18n.locale, i18n.tr(modelData.titleKey))
                Accessible.onPressAction: root.tabSelected(index)
                Keys.onSpacePressed: (event) => { root.tabSelected(index); event.accepted = true }
                Keys.onReturnPressed: (event) => { root.tabSelected(index); event.accepted = true }
                Keys.onEnterPressed: (event) => { root.tabSelected(index); event.accepted = true }

                HoverHandler { id: navHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { id: navTap; onTapped: root.tabSelected(index) }
            }
        }

        Item { Layout.fillHeight: true }

        // Quick Theme Switcher
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            radius: 10
            color: themeToggleHover.hovered ? theme.sidebarHoverColor : theme.subtleColor
            border.width: 1
            border.color: theme.borderColor

            Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
            scale: themeToggleTap.pressed ? 0.97 : 1.0
            Behavior on scale { NumberAnimation { duration: 100; easing.type: Easing.OutCubic } }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12; anchors.rightMargin: 12
                spacing: 9

                FaIcon {
                    name: theme.mode === "light" ? "sun"
                          : theme.mode === "dark" ? "moon"
                          : "adjust"
                    size: 13
                    color: theme.accentTextColor
                    rotation: themeToggleHover.hovered ? 24 : 0

                    Behavior on rotation { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                }

                Label {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("wizard.theme.mode." + theme.mode))
                    color: theme.textColor
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
            }

            HoverHandler { id: themeToggleHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { id: themeToggleTap; onTapped: settings.set("theme/mode", theme.nextMode()) }
        }

        // Engine Status Footer
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            radius: 8
            color: footerHover.hovered ? theme.sidebarHoverColor : Qt.rgba(theme.sidebarHoverColor.r, theme.sidebarHoverColor.g, theme.sidebarHoverColor.b, 0.0)
            Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10; anchors.rightMargin: 10
                spacing: 8

                Rectangle {
                    Layout.preferredWidth: 8; Layout.preferredHeight: 8; radius: 4
                    color: ffmpeg.ffmpegVersion.length > 0 ? "#2EB872" : "#E54D42"
                }

                Label {
                    Layout.fillWidth: true
                    text: ffmpeg.ffmpegVersion.length > 0
                          ? (i18n.locale, i18n.tr("home.ffmpegReady"))
                          : (i18n.locale, i18n.tr("home.ffmpegMissing"))
                    color: theme.mutedTextColor
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            HoverHandler { id: footerHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.tabSelected(6) }
        }
    }
}
