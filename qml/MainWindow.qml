import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"
import "pages"

ApplicationWindow {
    id: mainWindow

    property int currentTab: 0

    function selectTab(index) {
        if (index >= 0 && index < 6) {
            currentTab = index
        }
    }

    // Dropped-file behavior, configurable in Settings (defaults: replace + clear + confirm).
    function dropBehavior() { return settings.get("open/behavior", "replace") }
    function dropClearParams() { return settings.get("open/clear-params", "true") === "true" }
    function dropConfirmClear() { return settings.get("open/confirm-clear", "true") === "true" }

    function routeDroppedFile(localPath) {
        if (!localPath || localPath.length === 0) return
        const isMedia = ffmpeg.isMediaFile(localPath)
        const isImage = ffmpeg.isImageFile(localPath)
        const isDoc = ffmpeg.isDocumentFile(localPath)
        const isCode = codeShot.isCodeFile(localPath)
        const append = dropBehavior() === "append"
        const keepParams = !dropClearParams()

        // A subtitle file dropped while a video is open is appended as another
        // subtitle track; only the container decides whether it can be carried.
        if (currentTab === 1 && ffmpeg.isSubtitleFile(localPath) && convertPage.inputPath.length > 0) {
            if (convertPage.appendSubtitleFile(localPath))
                return
        }

        // Keep dual-purpose media/image files (e.g. GIF) in Media workbench when dropped there
        if (currentTab === 1 && isMedia) {
            if (append && convertPage.inputPath.length > 0) convertPage.loadInputFiles([localPath], true)
            else confirmThenLoad("media", function() { openInConvert(localPath, "", keepParams, true) })
            return
        }
        // The current page wins when it supports the dropped file. This matters for
        // dual-purpose formats (Markdown/HTML/XML/JSON/YAML): dropping one while the
        // document page is open must NOT jump to the code-shot page.
        if (currentTab === 3 && isCode) {
            confirmThenLoad("codeshot", function() { openInCodeShot(localPath) })
            return
        }
        if (currentTab === 4 && isDoc) {
            if (append && docsPage.inputPath.length > 0) docsPage.loadInputFiles([localPath], true)
            else confirmThenLoad("document", function() { openInDocuments(localPath, keepParams) })
            return
        }
        if (isImage) {
            if (currentTab === 2 && append && picturesPage.inputPath.length > 0) picturesPage.loadInputFiles([localPath], true)
            else confirmThenLoad("image", function() { openInPictures(localPath, "", keepParams, true) })
        } else if (isCode) {
            // Markdown/HTML/XML/JSON/YAML are both office documents and code; away from
            // their own pages the code screenshot page wins by default.
            confirmThenLoad("codeshot", function() { openInCodeShot(localPath) })
        } else if (isDoc) {
            if (currentTab === 4 && append && docsPage.inputPath.length > 0) docsPage.loadInputFiles([localPath], true)
            else confirmThenLoad("document", function() { openInDocuments(localPath, keepParams) })
        } else if (isMedia) {
            if (currentTab === 1 && append && convertPage.inputPath.length > 0) convertPage.loadInputFiles([localPath], true)
            else confirmThenLoad("media", function() { openInConvert(localPath, "", keepParams, true) })
        } else {
            // Unrecognized drop: never route it to the media page. That used to
            // ask to clear media parameters and jump pages for unrelated files.
            showDropToast((i18n.locale, i18n.tr("drop.unsupportedType")).replace("%1", sysfetch.fileName(localPath)))
        }
    }

    // Transient bottom-centre hint (rejected drops, short user-facing notices).
    function showDropToast(text) {
        dropToast.show(text)
    }

    // Confirm before replacing a loaded file when parameters will be cleared.
    function confirmThenLoad(kind, loadCallback) {
        const pageHasFile = (kind === "media" && convertPage.inputPath.length > 0)
                          || (kind === "image" && picturesPage.inputPath.length > 0)
                          || (kind === "document" && docsPage.inputPath.length > 0)
                          || (kind === "codeshot" && codeShotPage.openedFileName.length > 0)
        if (!pageHasFile || !dropClearParams() || !dropConfirmClear()) {
            loadCallback()
            return
        }
        // The replacement copy is page-specific: clearing media parameters makes no
        // sense on the code-shot page, which only swaps the editor content and keeps
        // its style/canvas settings.
        const copyPrefix = kind === "image" ? "confirm.dropReplaceImage"
                         : kind === "document" ? "confirm.dropReplaceDocument"
                         : kind === "codeshot" ? "confirm.dropReplaceCode"
                         : "confirm.dropReplace"
        globalConfirm.ask(
            (i18n.locale, i18n.tr(copyPrefix + "Title")),
            (i18n.locale, i18n.tr(copyPrefix + "Body")),
            (i18n.locale, i18n.tr(copyPrefix + "Action")),
            loadCallback
        )
    }

    function routeDroppedFiles(paths) {
        if (!paths || paths.length === 0) return
        const append = dropBehavior() === "append"
        if (paths.length === 1) {
            routeDroppedFile(paths[0])
            return
        }
        let mediaFiles = []
        let imageFiles = []
        let codeFiles = []
        let docFiles = []
        let subtitleFiles = []
        // On the documents page dual-purpose formats stay documents; elsewhere the
        // code-shot page is preferred (user setting: code shot > documents).
        const preferCode = currentTab !== 4
        for (let i = 0; i < paths.length; i++) {
            const p = paths[i]
            if (!p || p.length === 0) continue
            if (currentTab === 1 && ffmpeg.isSubtitleFile(p)) {
                subtitleFiles.push(p)
            } else if (currentTab === 1 && ffmpeg.isMediaFile(p)) {
                mediaFiles.push(p)
            } else if (ffmpeg.isImageFile(p)) {
                imageFiles.push(p)
            } else if (preferCode && codeShot.isCodeFile(p)) {
                codeFiles.push(p)
            } else if (ffmpeg.isDocumentFile(p)) {
                docFiles.push(p)
            } else if (!preferCode && codeShot.isCodeFile(p)) {
                codeFiles.push(p)
            } else if (ffmpeg.isMediaFile(p)) {
                mediaFiles.push(p)
            }
        }
        let target = ""
        let load = null
        if (currentTab === 1 && subtitleFiles.length > 0
                && mediaFiles.length === 0 && imageFiles.length === 0
                && codeFiles.length === 0 && docFiles.length === 0) {
            for (let i = 0; i < subtitleFiles.length; i++)
                convertPage.appendSubtitleFile(subtitleFiles[i])
            return
        } else if (currentTab === 1 && mediaFiles.length > 0) {
            target = "media"
            load = () => convertPage.loadInputFiles(mediaFiles, append)
        } else if (currentTab === 2 && imageFiles.length > 0) {
            target = "image"
            load = () => picturesPage.loadInputFiles(imageFiles, append)
        } else if (currentTab === 3 && codeFiles.length > 0) {
            target = "codeshot"
            load = () => { currentTab = 3; codeShotPage.openCodePath(codeFiles[0]) }
        } else if (currentTab === 4 && docFiles.length > 0) {
            target = "document"
            load = () => docsPage.loadInputFiles(docFiles, append)
        } else if (mediaFiles.length >= imageFiles.length && mediaFiles.length >= docFiles.length
                   && mediaFiles.length >= codeFiles.length && mediaFiles.length > 0) {
            target = "media"
            load = () => { currentTab = 1; convertPage.loadInputFiles(mediaFiles, append) }
        } else if (imageFiles.length >= docFiles.length && imageFiles.length >= codeFiles.length && imageFiles.length > 0) {
            target = "image"
            load = () => { currentTab = 2; picturesPage.loadInputFiles(imageFiles, append) }
        } else if (codeFiles.length > 0) {
            // Office-document formats that the code-shot lexer also understands
            // (Markdown/HTML/XML/JSON/YAML) prefer the code screenshot page.
            target = "codeshot"
            load = () => { currentTab = 3; codeShotPage.openCodePath(codeFiles[0]) }
        } else if (docFiles.length > 0) {
            target = "document"
            load = () => { currentTab = 4; docsPage.loadInputFiles(docFiles, append) }
        }
        if (!load) return
        if (append) {
            load()
        } else {
            const savedTarget = target
            confirmThenLoad(savedTarget, load)
        }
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
        currentTab = 4
        if (filePath && filePath.length > 0) docsPage.loadInputFile(filePath, preserveParams === true)
    }

    function openInCodeShot(filePath) {
        currentTab = 3
        if (!filePath || filePath.length === 0) return
        codeShotPage.openCodePath(filePath)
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
                    onOpenSettings: mainWindow.selectTab(5)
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
                CodeShotPage {
                    id: codeShotPage
                    anchors.fill: parent
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 4
                DocumentsPage {
                    id: docsPage
                    anchors.fill: parent
                    confirmDialog: globalConfirm
                    onOpenSettings: mainWindow.selectTab(5)
                }
            }

            AnimatedTabContainer {
                anchors.fill: parent
                active: mainWindow.currentTab === 5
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
            if (drop.hasUrls && drop.urls.length > 0) {
                let paths = []
                for (let i = 0; i < drop.urls.length; i++) {
                    const p = sysfetch.urlToLocalPath(drop.urls[i])
                    if (p && p.length > 0) paths.push(p)
                }
                mainWindow.routeDroppedFiles(paths)
            }
        }
    }

    // Translucent Full-Window Drop Hint Overlay
    DropHintOverlay {
        dragActive: globalDropArea.containsDrag
    }
}
