import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"
import "pages"

ApplicationWindow {
    id: mainWindow

    property int currentTab: 0

    function selectTab(index) {
        if (index >= 0 && index < 7) {
            currentTab = index
        }
    }

    // The macOS build takes file drops at the window level in
    // AppShell::eventFilter (the QML DropArea never saw them), so the overlay
    // highlight is driven from there through this flag.
    property bool externalDragActive: false
    function setExternalDragActive(active) { externalDragActive = active === true }

    function routeDroppedFile(localPath) { dropRouter.routeDroppedFile(localPath) }
    function routeDroppedFiles(paths) { dropRouter.routeDroppedFiles(paths) }

    // Transient bottom-centre hint (rejected drops, short user-facing notices).
    function showDropToast(text) {
        dropToast.show(text)
    }

    function openInConvert(filePath, presetId, preserveParams, skipConfirm) {
        currentTab = 1
        if (presetId && presetId.length > 0) convertPage.applyPreset(presetId)
        if (filePath && filePath.length > 0)
            convertPage.requestLoadInputFile(filePath, preserveParams === true, skipConfirm === true)
    }

    function openInPictures(filePath, targetExt, preserveParams, skipConfirm) {
        currentTab = 2
        if (targetExt && targetExt.length > 0) picturesPage.selectFormat(targetExt)
        if (filePath && filePath.length > 0)
            picturesPage.requestLoadInputFile(filePath, preserveParams === true, skipConfirm === true)
    }

    function openInDocuments(filePath, preserveParams) {
        currentTab = 3
        if (filePath && filePath.length > 0) docsPage.loadInputFile(filePath, preserveParams === true)
    }

    function openInCodeShot(filePath) {
        currentTab = 4
        if (!filePath || filePath.length === 0) return
        codeShotPage.openCodePath(filePath)
    }

    // Entry point for files handed over from outside the window: the floating
    // drop widget, the Windows context menu, "open with" and second launches.
    // |action| is a Convert-page preset id ("mp4_h264", ...) or empty for plain
    // routing; it only applies to media files, everything else routes normally.
    function openExternalFiles(paths, action) {
        dropRouter.openExternalFiles(paths, action)
    }

    MainWindowDropRouter {
        id: dropRouter
        mainWindow: mainWindow
        convertPage: convertPage
        picturesPage: picturesPage
        codeShotPage: codeShotPage
        docsPage: docsPage
        textCodecPage: textCodecPage
        globalConfirm: globalConfirm
    }

    // Background residency: lets the tray / floating widget / command line find
    // this window and deliver files to it.
    Component.onCompleted: appShell.attachMainWindow(mainWindow)

    function requestCloseConfirmation() {
        if (!closeConfirmDialog.opened)
            closeConfirmDialog.openPrompt()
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

        // Sleek Left Navigation Rail (7 clean sections; Queue moved to top-right floating flyout!)
        SidebarRail {
            Layout.preferredWidth: 188
            Layout.fillHeight: true
            currentTab: mainWindow.currentTab
            onTabSelected: (index) => mainWindow.selectTab(index)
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
                    onOpenFiles: (paths) => mainWindow.routeDroppedFiles(paths)
                    onOpenTextCodec: mainWindow.selectTab(5)
                    onOpenSettings: mainWindow.selectTab(6)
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
                    confirmDialog: globalConfirm
                    onOpenSettings: mainWindow.selectTab(6)
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 4
                CodeShotPage {
                    id: codeShotPage
                    anchors.fill: parent
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 5
                TextCodecPage {
                    id: textCodecPage
                    anchors.fill: parent
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 6
                SettingsPage {
                    id: settingsPage
                    anchors.fill: parent
                }
            }
        }
    }

    // Persistent Top-Right Large Elevated Floating Queue Button (True GPU Gaussian Shadow + Opaque Surface)
    QueueTriggerButton {
        id: queueTriggerBtn
        opened: queueFlyout.opened
        onActivated: {
            if (queueFlyout.opened || queueFlyout.visible) {
                queueFlyout.close()
            } else if (Date.now() - queueFlyout.lastHideMs > 250) {
                queueFlyout.open()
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

    CloseConfirmDialog {
        id: closeConfirmDialog
    }

    // Transient bottom-centre hint for rejected drops (unrecognized file types).
    DropToast {
        id: dropToast
    }

    // Full-Window Global Drag-and-Drop Support (drop ANYWHERE on the app!)
    DropArea {
        id: globalDropArea
        anchors.fill: parent
        z: 100
        onDropped: (drop) => {
            // M-11: convert the whole URL list in C++ so one malformed entry can
            // never throw inside QML and drop the entire batch.
            if (drop.hasUrls) {
                const paths = sysfetch.localPathsFromUrls(drop.urls)
                if (paths.length > 0) mainWindow.routeDroppedFiles(paths)
            }
        }
    }

    // Translucent Full-Window Drop Hint Overlay
    DropHintOverlay {
        dragActive: globalDropArea.containsDrag || mainWindow.externalDragActive
    }
}
