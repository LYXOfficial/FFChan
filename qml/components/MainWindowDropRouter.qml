import QtQuick

// Routes dropped and externally-opened files into the matching MainWindow page
// while recording accepted drops into the shared session recent-files list.
QtObject {
    id: router

    required property var mainWindow
    required property var convertPage
    required property var picturesPage
    required property var codeShotPage
    required property var docsPage
    required property var textCodecPage
    required property var globalConfirm

    function dropBehavior() { return settings.get("open/behavior", "replace") }
    function dropClearParams() { return settings.get("open/clear-params", "true") === "true" }
    function dropConfirmClear() { return settings.get("open/confirm-clear", "true") === "true" }

    function routeDroppedFile(localPath) {
        if (!localPath || localPath.length === 0) return
        // The text-codec page accepts any file type straight into its input;
        // current-page priority wins over the usual media/document routing.
        if (mainWindow.currentTab === 5) {
            textCodecPage.loadFile(localPath)
            return
        }
        const isMedia = ffmpeg.isMediaFile(localPath)
        const isImage = ffmpeg.isImageFile(localPath)
        const isDoc = ffmpeg.isDocumentFile(localPath)
        const isCode = codeShot.isCodeFile(localPath)
        const append = dropBehavior() === "append"
        const keepParams = !dropClearParams()

        if (mainWindow.currentTab === 1 && ffmpeg.isSubtitleFile(localPath) && convertPage.inputPath.length > 0) {
            if (convertPage.appendSubtitleFile(localPath)) {
                appShell.recordRecentFiles([localPath])
                return
            }
            // M-7: a dropped subtitle is not "unknown type" when the container just cannot
            // carry a soft track; say why instead of falling through to the generic toast.
            if (!ffmpeg.softSubtitleSupported(convertPage.currentContainer())) {
                mainWindow.showDropToast((i18n.locale, i18n.tr("convert.subtitleSoftUnsupported")))
                return
            }
        }
        if (mainWindow.currentTab === 1 && isMedia) {
            appShell.recordRecentFiles([localPath])
            if (append && convertPage.inputPath.length > 0) convertPage.loadInputFiles([localPath], true)
            else confirmThenLoad("media", function() { mainWindow.openInConvert(localPath, "", keepParams, true) })
            return
        }
        if (mainWindow.currentTab === 4 && isCode) {
            appShell.recordRecentFiles([localPath])
            confirmThenLoad("codeshot", function() { mainWindow.openInCodeShot(localPath) })
            return
        }
        if (mainWindow.currentTab === 3 && docsPage.specialTab !== "convert" && (isImage || isDoc)) {
            // A special compose tab (images -> PDF / matrix handout) is open:
            // feed its input list instead of the single-file conversion wizard.
            appShell.recordRecentFiles([localPath])
            docsPage.addToCompose([localPath])
            return
        }
        if (mainWindow.currentTab === 3 && isDoc) {
            appShell.recordRecentFiles([localPath])
            if (append && docsPage.inputPath.length > 0) docsPage.loadInputFiles([localPath], true)
            else confirmThenLoad("document", function() { mainWindow.openInDocuments(localPath, keepParams) })
            return
        }
        if (isImage) {
            appShell.recordRecentFiles([localPath])
            if (mainWindow.currentTab === 2 && append && picturesPage.inputPath.length > 0)
                picturesPage.loadInputFiles([localPath], true)
            else
                confirmThenLoad("image", function() { mainWindow.openInPictures(localPath, "", keepParams, true) })
        } else if (isCode) {
            // Code-shot wins over the office formats sharing the extension
            // (Markdown / HTML / XML / JSON / YAML): the lexer knows them, so
            // the highlighted code view is the better fit.
            appShell.recordRecentFiles([localPath])
            confirmThenLoad("codeshot", function() { mainWindow.openInCodeShot(localPath) })
        } else if (isDoc) {
            appShell.recordRecentFiles([localPath])
            if (mainWindow.currentTab === 3 && append && docsPage.inputPath.length > 0)
                docsPage.loadInputFiles([localPath], true)
            else
                confirmThenLoad("document", function() { mainWindow.openInDocuments(localPath, keepParams) })
        } else if (isMedia) {
            appShell.recordRecentFiles([localPath])
            if (mainWindow.currentTab === 1 && append && convertPage.inputPath.length > 0)
                convertPage.loadInputFiles([localPath], true)
            else
                confirmThenLoad("media", function() { mainWindow.openInConvert(localPath, "", keepParams, true) })
        } else {
            const name = sysfetch.fileName(localPath)
            mainWindow.showDropToast((i18n.locale, i18n.tr("drop.unsupportedType")).replace("%1", () => name))
        }
    }

    function confirmThenLoad(kind, loadCallback) {
        const hasPendingEdits = (kind === "media" && convertPage.inputPath.length > 0 && convertPage.hasUnsavedChanges)
                              || (kind === "image" && picturesPage.inputPath.length > 0 && picturesPage.hasUnsavedChanges)
                              || (kind === "document" && docsPage.inputPath.length > 0 && docsPage.hasUnsavedChanges)
                              || (kind === "codeshot" && codeShotPage.openedFileName.length > 0 && codeShotPage.hasUnsavedChanges)
        if (!hasPendingEdits || !dropClearParams() || !dropConfirmClear()) {
            loadCallback()
            return
        }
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
        if (mainWindow.currentTab === 5) {
            textCodecPage.loadFile(paths[0])
            mainWindow.showDropToast(
                (i18n.locale, i18n.tr("textCodec.dropSingle")).replace("%1", paths.length - 1))
            return
        }
        if (mainWindow.currentTab === 3 && docsPage.specialTab !== "convert") {
            // A special compose tab (images -> PDF / matrix handout) is open:
            // feed the whole batch into its input list instead of re-routing it
            // to another page. The tab itself skips what it cannot use (and says
            // so), so a mixed drop keeps the usable files.
            const accepted = []
            for (let i = 0; i < paths.length; i++) {
                const p = paths[i]
                if (!p || p.length === 0) continue
                if (ffmpeg.isImageFile(p) || ffmpeg.isDocumentFile(p)) accepted.push(p)
            }
            if (accepted.length > 0) {
                appShell.recordRecentFiles(accepted)
                docsPage.addToCompose(accepted)
                if (accepted.length < paths.length) {
                    mainWindow.showDropToast((i18n.locale, i18n.tr("drop.mixedIgnored"))
                                             .replace("%1", accepted.length)
                                             .replace("%2", paths.length - accepted.length))
                }
                return
            }
        }
        let mediaFiles = []
        let imageFiles = []
        let codeFiles = []
        let docFiles = []
        let subtitleFiles = []
        for (let i = 0; i < paths.length; i++) {
            const p = paths[i]
            if (!p || p.length === 0) continue
            if (mainWindow.currentTab === 1 && ffmpeg.isSubtitleFile(p)) {
                subtitleFiles.push(p)
            } else if (mainWindow.currentTab === 1 && ffmpeg.isMediaFile(p)) {
                mediaFiles.push(p)
            } else if (ffmpeg.isImageFile(p)) {
                imageFiles.push(p)
            } else if (codeShot.isCodeFile(p)) {
                codeFiles.push(p)
            } else if (ffmpeg.isDocumentFile(p)) {
                docFiles.push(p)
            } else if (ffmpeg.isMediaFile(p)) {
                mediaFiles.push(p)
            }
        }
        let target = ""
        let load = null
        if (mainWindow.currentTab === 1 && subtitleFiles.length > 0
                && mediaFiles.length === 0 && imageFiles.length === 0
                && codeFiles.length === 0 && docFiles.length === 0) {
            appShell.recordRecentFiles(subtitleFiles)
            for (let i = 0; i < subtitleFiles.length; i++)
                convertPage.appendSubtitleFile(subtitleFiles[i])
            return
        } else if (mainWindow.currentTab === 1 && mediaFiles.length > 0) {
            target = "media"
            appShell.recordRecentFiles(mediaFiles)
            load = () => convertPage.loadInputFiles(mediaFiles, append)
        } else if (mainWindow.currentTab === 2 && imageFiles.length > 0) {
            target = "image"
            appShell.recordRecentFiles(imageFiles)
            load = () => picturesPage.loadInputFiles(imageFiles, append)
        } else if (mainWindow.currentTab === 4 && codeFiles.length > 0) {
            target = "codeshot"
            appShell.recordRecentFiles(codeFiles)
            load = () => { mainWindow.currentTab = 4; codeShotPage.openCodePath(codeFiles[0]) }
        } else if (mainWindow.currentTab === 3 && docFiles.length > 0) {
            target = "document"
            appShell.recordRecentFiles(docFiles)
            load = () => docsPage.loadInputFiles(docFiles, append)
        } else if (mediaFiles.length >= imageFiles.length && mediaFiles.length >= docFiles.length
                   && mediaFiles.length >= codeFiles.length && mediaFiles.length > 0) {
            target = "media"
            appShell.recordRecentFiles(mediaFiles)
            load = () => { mainWindow.currentTab = 1; convertPage.loadInputFiles(mediaFiles, append) }
        } else if (imageFiles.length >= docFiles.length && imageFiles.length >= codeFiles.length && imageFiles.length > 0) {
            target = "image"
            appShell.recordRecentFiles(imageFiles)
            load = () => { mainWindow.currentTab = 2; picturesPage.loadInputFiles(imageFiles, append) }
        } else if (codeFiles.length > 0) {
            target = "codeshot"
            appShell.recordRecentFiles(codeFiles)
            load = () => { mainWindow.currentTab = 4; codeShotPage.openCodePath(codeFiles[0]) }
        } else if (docFiles.length > 0) {
            target = "document"
            appShell.recordRecentFiles(docFiles)
            load = () => { mainWindow.currentTab = 3; docsPage.loadInputFiles(docFiles, append) }
        }
        if (!load) {
            if (paths.length > 0) {
                const name = sysfetch.fileName(paths[0])
                mainWindow.showDropToast((i18n.locale, i18n.tr("drop.unsupportedType")).replace("%1", () => name))
            }
            return
        }
        const chosenCount = target === "media" ? mediaFiles.length
                          : target === "image" ? imageFiles.length
                          : target === "document" ? docFiles.length
                          : target === "codeshot" ? codeFiles.length : 0
        const totalCount = mediaFiles.length + imageFiles.length + docFiles.length + codeFiles.length
        if (chosenCount > 0 && chosenCount < totalCount) {
            mainWindow.showDropToast((i18n.locale, i18n.tr("drop.mixedIgnored"))
                                     .replace("%1", chosenCount).replace("%2", totalCount - chosenCount))
        }
        if (append) {
            load()
        } else {
            const savedTarget = target
            confirmThenLoad(savedTarget, load)
        }
    }

    function openExternalFiles(paths, action) {
        if (!paths || paths.length === 0) return
        if (action && action.length > 0) {
            const media = []
            for (let i = 0; i < paths.length; i++) {
                if (ffmpeg.isMediaFile(paths[i])) media.push(paths[i])
            }
            if (media.length > 0) {
                mainWindow.openInConvert(media[0], action, false, true)
                if (media.length > 1) convertPage.loadInputFiles(media, true)
                return
            }
        }
        routeDroppedFiles(paths)
    }
}
