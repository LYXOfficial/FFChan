import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import "components"
import "pages"

ApplicationWindow {
    id: mainWindow

    property int currentTab: 0

    function selectTab(index) {
        if (index >= 0 && index < 5) {
            currentTab = index
        }
    }

    function routeDroppedFile(localPath) {
        if (!localPath || localPath.length === 0) return
        // Keep dual-purpose media/image files (e.g. GIF) in Media workbench when dropped there
        if (currentTab === 1 && ffmpeg.isMediaFile(localPath)) {
            openInConvert(localPath, "")
            return
        }
        if (ffmpeg.isImageFile(localPath)) {
            openInPictures(localPath, "")
        } else if (ffmpeg.isDocumentFile(localPath)) {
            openInDocuments(localPath)
        } else if (ffmpeg.isMediaFile(localPath)) {
            openInConvert(localPath, "")
        } else {
            // Fallback to current studio or media
            openInConvert(localPath, "")
        }
    }

    function openInConvert(filePath, presetId) {
        currentTab = 1
        if (presetId && presetId.length > 0) convertPage.applyPreset(presetId)
        if (filePath && filePath.length > 0) convertPage.requestLoadInputFile(filePath)
    }

    function openInPictures(filePath, targetExt) {
        currentTab = 2
        if (targetExt && targetExt.length > 0) picturesPage.selectFormat(targetExt)
        if (filePath && filePath.length > 0) picturesPage.requestLoadInputFile(filePath)
    }

    function openInDocuments(filePath) {
        currentTab = 3
        if (filePath && filePath.length > 0) docsPage.loadInputFile(filePath)
    }

    Connections {
        target: taskQueue
        function onTaskEnqueued(id) {
            if (!queueFlyout.opened) {
                queueFlyout.open()
            }
        }
    }

    flags: Qt.Window
    visible: true
    width: 1180
    height: 730
    minimumWidth: 960
    minimumHeight: 620
    title: (i18n.locale, i18n.tr("app.title"))
    color: theme.canvasColor

    palette.window: theme.canvasColor
    palette.windowText: theme.textColor
    palette.base: theme.surfaceColor
    palette.alternateBase: theme.subtleColor
    palette.text: theme.textColor
    palette.placeholderText: theme.mutedTextColor
    palette.button: theme.surfaceColor
    palette.buttonText: theme.textColor
    palette.highlight: theme.color
    palette.highlightedText: theme.onAccentColor
    palette.accent: theme.color
    palette.link: theme.accentTextColor
    palette.mid: theme.borderColor

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Sleek Left Navigation Rail (5 clean sections; Queue moved to top-right floating flyout!)
        Rectangle {
            Layout.preferredWidth: 188
            Layout.fillHeight: true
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
                        { titleKey: "app.tab.settings", icon: "cog" }
                    ]

                    delegate: Rectangle {
                        id: navItem
                        Layout.fillWidth: true
                        Layout.preferredHeight: 40
                        radius: 10

                        readonly property bool selected: mainWindow.currentTab === index
                        readonly property color clearHover: Qt.rgba(theme.sidebarHoverColor.r, theme.sidebarHoverColor.g, theme.sidebarHoverColor.b, 0.0)

                        color: selected
                               ? theme.accentSoftColor
                               : navHover.hovered
                                 ? theme.sidebarHoverColor
                                 : clearHover

                        Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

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
                            }

                            Label {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr(modelData.titleKey))
                                color: navItem.selected ? theme.textColor : theme.mutedTextColor
                                font.pixelSize: 13
                                font.weight: navItem.selected ? Font.DemiBold : Font.Medium
                                elide: Text.ElideRight
                            }
                        }

                        HoverHandler { id: navHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: mainWindow.selectTab(index) }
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
                    TapHandler { onTapped: settings.set("theme/mode", theme.nextMode()) }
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
                    TapHandler { onTapped: mainWindow.selectTab(4) }
                }
            }
        }

        Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

        // Main Workspace Area with Fluent EntranceNavigationTransition
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 0
                HomePage {
                    id: homePage
                    anchors.fill: parent
                    onOpenMedia: (path, presetId) => mainWindow.openInConvert(path, presetId)
                    onOpenImage: (path, targetExt) => mainWindow.openInPictures(path, targetExt)
                    onOpenDocument: (path) => mainWindow.openInDocuments(path)
                    onOpenSettings: mainWindow.selectTab(4)
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 1
                ConvertPage {
                    id: convertPage
                    anchors.fill: parent
                    isActivePage: mainWindow.currentTab === 1
                    confirmDialog: globalConfirm
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 2
                PicturesPage {
                    id: picturesPage
                    anchors.fill: parent
                    confirmDialog: globalConfirm
                    onConvertToVideo: (path) => mainWindow.openInConvert(path, "gif_to_video")
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 3
                DocumentsPage {
                    id: docsPage
                    anchors.fill: parent
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 4
                SettingsPage {
                    id: settingsPage
                    anchors.fill: parent
                }
            }
        }
    }

    // Persistent Top-Right Large Elevated Floating Queue Button (True GPU Gaussian Shadow + Opaque Surface)
    Item {
        id: queueTriggerBtn
        z: 50
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 10
        anchors.rightMargin: 18
        height: 44
        width: queueBtnRow.implicitWidth + 34

        Rectangle {
            id: queueBtnFace
            anchors.fill: parent
            radius: height / 2
            // Always 100% opaque so shadow NEVER bleeds through!
            color: queueFlyout.opened
                   ? Qt.tint(theme.surfaceColor, theme.accentSoftColor)
                   : queueBtnHover.hovered
                     ? theme.surfaceHoverColor
                     : theme.surfaceColor
            border.width: (queueFlyout.opened || taskQueue.running) ? 1.5 : 1
            border.color: (queueFlyout.opened || taskQueue.running) ? theme.accentBorderColor : theme.borderColor
            scale: queueBtnMouse.pressed ? 0.96 : (queueBtnHover.hovered ? 1.02 : 1.0)
            visible: false

            Behavior on color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
            Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }

            RowLayout {
                id: queueBtnRow
                anchors.centerIn: parent
                spacing: 9

                FaIcon {
                    name: taskQueue.paused ? "pause" : "tasks"
                    size: 15
                    color: (taskQueue.activeCount > 0 || queueFlyout.opened) ? theme.accentTextColor : theme.textColor
                }

                Label {
                    text: taskQueue.running
                          ? (taskQueue.runningCount > 1
                             ? (taskQueue.runningCount + "×")
                             : (Math.round(taskQueue.runningProgress * 100) + "%"))
                          : (i18n.locale, i18n.tr("app.tab.queue"))
                    color: theme.textColor
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    visible: taskQueue.activeCount > 0
                    Layout.preferredWidth: Math.max(20, qCntLbl.implicitWidth + 10)
                    Layout.preferredHeight: 20
                    radius: 10
                    color: taskQueue.paused ? "#E59400" : theme.color

                    Label {
                        id: qCntLbl
                        anchors.centerIn: parent
                        text: taskQueue.activeCount
                        color: theme.onAccentColor
                        font.pixelSize: 11
                        font.weight: Font.Bold
                    }
                }
            }
        }

        MultiEffect {
            source: queueBtnFace
            anchors.fill: queueBtnFace
            shadowEnabled: true
            shadowColor: theme.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.22)
            shadowBlur: 0.7
            shadowVerticalOffset: queueBtnHover.hovered ? 5 : 3
            shadowHorizontalOffset: 0
            autoPaddingEnabled: true
        }

        HoverHandler { id: queueBtnHover; cursorShape: Qt.PointingHandCursor }
        MouseArea {
            id: queueBtnMouse
            anchors.fill: parent
            onClicked: {
                if (queueFlyout.opened || queueFlyout.visible) {
                    queueFlyout.close()
                } else if (Date.now() - queueFlyout.lastHideMs > 250) {
                    queueFlyout.open()
                }
            }
        }
    }

    // Floating Top-Right Queue Flyout
    QueueFlyout {
        property double lastHideMs: 0
        confirmDialog: globalConfirm
        id: queueFlyout
        parent: Overlay.overlay
        x: Math.max(12, mainWindow.width - width - 18)
        y: queueTriggerBtn.y + queueTriggerBtn.height + 10
        onAboutToHide: lastHideMs = Date.now()
    }

    // Shared Unsaved-Changes Confirmation Dialog
    ConfirmDialog {
        id: globalConfirm
    }

    // Full-Window Global Drag-and-Drop Support (drop ANYWHERE on the app!)
    DropArea {
        id: globalDropArea
        anchors.fill: parent
        z: 100
        onDropped: (drop) => {
            if (drop.hasUrls && drop.urls.length > 0) {
                mainWindow.routeDroppedFile(sysfetch.urlToLocalPath(drop.urls[0]))
            }
        }
    }

    // Translucent Full-Window Drop Hint Overlay
    Rectangle {
        z: 99
        anchors.fill: parent
        visible: opacity > 0.01
        opacity: globalDropArea.containsDrag ? 1.0 : 0.0
        color: Qt.rgba(theme.canvasColor.r, theme.canvasColor.g, theme.canvasColor.b, 0.78)
        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

        Rectangle {
            anchors.centerIn: parent
            width: 360
            height: 140
            radius: 20
            color: theme.surfaceColor
            border.width: 2
            border.color: theme.accentTextColor

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 10
                FaIcon { Layout.alignment: Qt.AlignHCenter; name: "cloud-upload-alt"; size: 28; color: theme.accentTextColor }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: (i18n.locale, i18n.tr("drop.globalHint"))
                    color: theme.textColor
                    font.pixelSize: 15
                    font.weight: Font.Bold
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: (i18n.locale, i18n.tr("home.smartDropSubtitle"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                }
            }
        }
    }
}
