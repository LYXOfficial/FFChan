import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "textcodec"

// lint:allow-long-file: input / bridge / output state is one machine; splitting
// the page would scatter the conversion routing.

Item {
    id: page

    // Shared state for the input / bridge / output panels. The C++ service
    // owns the actual bytes; this page only routes user intent and displays
    // results.
    property string mode: "convert" // convert | hash
    readonly property bool rawInput: sourceFormat === "raw"
    property string sourceFormat: "text"
    property string targetFormat: "text"
    property bool optUppercase: true
    property bool optPadding: true
    property bool optWrap: false
    property int optWrapWidth: 76
    property bool optSpaced: true

    // The bridge between input and output (see TextCodecBridge.qml).
    property string readCharset: "auto"
    property string writeCharset: "utf-8"
    property string saveCharset: "utf-8"
    property bool viaBytes: false
    property string resolvedReadCharset: ""

    property string inputText: ""
    property string outputText: ""
    property string outputPreview: ""
    property bool outputBinary: false
    property bool outputTruncated: false
    property int inputByteCount: 0
    property int outputCharCount: 0
    property int outputByteCount: 0
    property int saveByteCount: 0
    property bool hasResult: false

    property string statusText: ""
    property bool statusIsError: false
    property string warningText: ""

    property bool hasFile: false
    property string loadedPath: ""
    property string loadedName: ""
    property string loadedKind: ""
    property string fileCharset: "auto"
    property string loadedEncoding: ""
    property string loadedText: ""
    property string loadedHexPreview: ""
    property int loadedSize: 0
    property string loadedWarning: ""
    property bool suppressFileReload: false
    signal aboutToUpdateOutput()

    property string hashKey: ""
    property bool hashBase64: false
    property var hashRows: []
    property string hashStatus: ""
    property bool hashError: false

    TextCodecFormats { id: formats }
    readonly property var formatCatalog: formats

    readonly property bool inputIsBytes: rawInput || formats.isBytes(sourceFormat)
    readonly property bool outputIsBytes: formats.isBytes(targetFormat)
    // 0 = direct, 1 = one charset step, 2 = explicit round trip through bytes.
    readonly property int bridgeSteps: mode === "hash"
                                       ? (inputIsBytes ? 0 : 1)
                                       : (inputIsBytes === outputIsBytes ? (viaBytes ? 2 : 0) : 1)
    readonly property string activeTextCharset: {
        if ((inputIsBytes && !outputIsBytes) || viaBytes)
            return readCharset === "auto" ? resolvedReadCharset : readCharset
        if (hasFile)
            return fileCharset === "auto" ? loadedEncoding : fileCharset
        return "utf-8"
    }
    readonly property bool allowUnicodeNotations: activeTextCharset.length === 0
                                                  || formats.isUnicodeCharset(activeTextCharset)

    readonly property bool showUppercase: formats.supportsUppercase(targetFormat)
    readonly property bool showSpaced: formats.supportsSpacing(targetFormat)
    readonly property bool showPadding: formats.supportsPadding(targetFormat)
    readonly property bool showWrap: formats.supportsWrap(targetFormat)

    function formatOptions() {
        return {
            uppercase: optUppercase,
            padding: optPadding,
            wrap: optWrap,
            wrapWidth: optWrapWidth,
            spaced: optSpaced,
            readCharset: readCharset,
            writeCharset: writeCharset,
            saveCharset: saveCharset,
            viaBytes: viaBytes
        }
    }

    function serviceSourceFormat() {
        return rawInput ? "raw" : sourceFormat
    }

    function errorText(res) {
        const code = (res && res.errorCode && res.errorCode.length > 0) ? res.errorCode : "generic"
        const key = "textCodec.error." + code
        let text = i18n.tr(key)
        if (text === key) text = i18n.tr("textCodec.error.generic")
        const arg = (res && res.errorArg !== undefined && res.errorArg !== null) ? String(res.errorArg) : ""
        if (arg.length > 0 && text.indexOf("%1") >= 0) text = text.replace("%1", arg)
        return text
    }

    function warningFor(code) {
        if (!code) return ""
        const key = "textCodec.warning." + code
        const text = i18n.tr(key)
        return text === key ? "" : text
    }

    function setStatus(text, isError) {
        statusText = text
        statusIsError = isError === true
    }

    function setInputText(value) {
        inputText = value
    }

    function clearOutput() {
        outputText = ""
        outputPreview = ""
        outputBinary = false
        outputTruncated = false
        outputCharCount = 0
        outputByteCount = 0
        saveByteCount = 0
        hasResult = false
        warningText = ""
    }

    function runConvert() {
        if (mode !== "convert") return
        if (!rawInput && inputText.length === 0) {
            clearOutput()
            inputByteCount = 0
            setStatus((i18n.locale, i18n.tr("textCodec.status.ready")), false)
            return
        }
        const res = textCodec.convert(inputText, serviceSourceFormat(), targetFormat, formatOptions())
        if (!res.ok) {
            clearOutput()
            setStatus(errorText(res), true)
            return
        }
        hasResult = true
        aboutToUpdateOutput()
        inputByteCount = res.inputBytes
        outputBinary = res.binary === true
        outputText = res.output
        outputPreview = res.preview ? res.preview : ""
        outputTruncated = res.truncated === true
        outputCharCount = res.outputChars
        outputByteCount = res.outputBytes
        saveByteCount = res.saveBytes
        resolvedReadCharset = res.readCharset ? res.readCharset : ""
        warningText = res.warningCode ? warningFor(res.warningCode) : ""
        setStatus("", false)
    }

    function runHashes() {
        if (mode !== "hash") return
        const res = textCodec.hashes(inputText, serviceSourceFormat(), formatOptions(), hashKey)
        if (!res.ok) {
            hashRows = []
            hashError = true
            warningText = ""
            hashStatus = errorText(res)
            setStatus(hashStatus, true)
            return
        }
        hashRows = res.rows
        hashError = false
        inputByteCount = res.inputBytes
        warningText = res.warningCode ? warningFor(res.warningCode) : ""
        hashStatus = res.keyed
                ? i18n.tr("textCodec.hash.inputKeyed").replace("%1", formats.formatBytes(inputByteCount))
                : i18n.tr("textCodec.hash.input").replace("%1", formats.formatBytes(inputByteCount))
        setStatus(hashStatus, false)
    }

    function flushPendingConvert() {
        if (mode === "convert" && convertTimer.running) {
            convertTimer.stop()
            runConvert()
        }
    }

    function refresh() {
        if (mode === "hash") hashTimer.restart()
        else convertTimer.restart()
    }

    function openFile() {
        const path = sysfetch.openFile(
            "All Files (*);;Text (*.txt *.hex *.b64 *.base64 *.json *.log *.csv *.md *.c *.h *.cpp *.js *.py *.xml *.yaml *.yml);;Binary (*.bin *.dat)",
            (i18n.locale, i18n.tr("textCodec.openTitle")))
        if (!path || path.length === 0) return
        loadFile(path)
    }

    function applyLoaded(res) {
        loadedKind = res.kind ? res.kind : ""
        loadedEncoding = res.charset ? res.charset : ""
        loadedWarning = res.warningCode ? warningFor(res.warningCode) : ""
        loadedHexPreview = res.hexPreview ? res.hexPreview : ""
        if (res.kind === "raw") {
            loadedText = ""
            sourceFormat = "raw"
            setInputText(loadedHexPreview)
        } else {
            loadedText = res.text ? res.text : ""
            if (sourceFormat !== "raw")
                setInputText(loadedText)
            // Writing the text back out should give the file's own bytes.
            writeCharset = loadedEncoding.length > 0 ? loadedEncoding : "utf-8"
        }
    }

    function loadFile(path) {
        // A new file starts on Auto; picking an encoding afterwards forces it.
        const res = textCodec.loadFile(path, "auto")
        if (!res.ok) {
            setStatus(errorText(res), true)
            return
        }
        hasFile = true
        loadedPath = res.path
        loadedName = res.fileName
        loadedSize = res.size
        if (fileCharset !== "auto") {
            suppressFileReload = true
            fileCharset = "auto"
            suppressFileReload = false
        }
        viaBytes = false
        if (res.kind !== "raw")
            sourceFormat = "text"
        applyLoaded(res)
        if (rawInput && !outputIsBytes)
            targetFormat = "base64"
        setStatus(i18n.tr("textCodec.status.loaded").replace("%1", loadedName), false)
        if (appShell && appShell.recordRecentFiles) appShell.recordRecentFiles([path])
        refresh()
    }

    function reloadFile() {
        const res = textCodec.loadFile(loadedPath, fileCharset)
        if (!res.ok) {
            setStatus(errorText(res), true)
            return
        }
        applyLoaded(res)
        refresh()
    }

    function closeFile() {
        textCodec.clearLoadedFile()
        hasFile = false
        loadedPath = ""
        loadedName = ""
        loadedKind = ""
        loadedEncoding = ""
        loadedText = ""
        loadedHexPreview = ""
        loadedSize = 0
        loadedWarning = ""
        suppressFileReload = true
        fileCharset = "auto"
        suppressFileReload = false
        setInputText("")
        clearOutput()
        inputByteCount = 0
        sourceFormat = "text"
        setStatus((i18n.locale, i18n.tr("textCodec.status.ready")), false)
    }

    function clearInput() {
        if (hasFile) {
            closeFile()
            return
        }
        setInputText("")
    }

    function saveOutput() {
        flushPendingConvert()
        if (!hasResult) return
        const filter = outputBinary
                ? (i18n.locale, i18n.tr("textCodec.saveFilterAll"))
                : (i18n.locale, i18n.tr("textCodec.saveFilterText"))
        const path = sysfetch.saveFile(filter, (i18n.locale, i18n.tr("textCodec.saveTitle")),
                                       textCodec.suggestedPath(targetFormat))
        if (!path || path.length === 0) return
        const res = textCodec.saveResult(path, saveCharset)
        if (res.ok) {
            const key = res.lossy ? "textCodec.status.savedLossy" : "textCodec.status.saved"
            setStatus(i18n.tr(key).replace("%1", sysfetch.fileName(path)), false)
        } else {
            setStatus(errorText(res), true)
        }
    }

    function copyOutput() {
        flushPendingConvert()
        if (!hasResult || outputBinary) return
        if (textCodec.copyResult())
            setStatus((i18n.locale, i18n.tr("textCodec.status.copied")), false)
    }

    readonly property bool canSwap: mode === "convert" && hasResult && !rawInput && !outputBinary
                                    && !outputTruncated && outputText.length > 0

    // Output becomes the input, both formats trade places and the bridge runs
    // backwards: what was written with X is now read with X.
    function swapFormats() {
        flushPendingConvert()
        if (!canSwap) return
        const previousSource = sourceFormat
        const previousRead = readCharset === "auto"
                ? (resolvedReadCharset.length > 0 ? resolvedReadCharset : "utf-8")
                : readCharset
        setInputText(outputText)
        sourceFormat = targetFormat
        targetFormat = previousSource
        readCharset = writeCharset
        writeCharset = previousRead
    }

    function swapBridgeCharsets() {
        const nextWrite = readCharset === "auto"
                ? (resolvedReadCharset.length > 0 ? resolvedReadCharset : "utf-8")
                : readCharset
        const nextRead = writeCharset
        writeCharset = nextWrite
        readCharset = nextRead
    }

    function copyHashRow(row) {
        if (!row) return
        const value = hashBase64 ? row.base64 : row.hex
        if (sysfetch.copyToClipboard(value))
            setStatus((i18n.locale, i18n.tr("textCodec.status.copied")), false)
    }

    Timer {
        id: convertTimer
        interval: 160
        onTriggered: page.runConvert()
    }

    Timer {
        id: hashTimer
        interval: 260
        onTriggered: page.runHashes()
    }

    onInputTextChanged: refresh()
    onSourceFormatChanged: {
        if (hasFile) {
            if (sourceFormat === "raw")
                setInputText(loadedHexPreview)
            else if (inputText === loadedHexPreview && loadedText.length > 0)
                setInputText(loadedText)
        }
        refresh()
    }
    onTargetFormatChanged: {
        optSpaced = formats.defaultSpacing(targetFormat)
        refresh()
    }
    onOptUppercaseChanged: refresh()
    onOptPaddingChanged: refresh()
    onOptWrapChanged: refresh()
    onOptSpacedChanged: refresh()
    onOptWrapWidthChanged: refresh()
    onReadCharsetChanged: refresh()
    onWriteCharsetChanged: refresh()
    onSaveCharsetChanged: {
        if (hasResult)
            saveByteCount = textCodec.estimateSaveBytes(saveCharset)
    }
    onViaBytesChanged: refresh()
    onFileCharsetChanged: if (!suppressFileReload && hasFile) reloadFile()
    onAllowUnicodeNotationsChanged: {
        if (!allowUnicodeNotations && formats.isUnicodeOnly(targetFormat))
            targetFormat = "text"
    }
    onHashKeyChanged: if (mode === "hash") hashTimer.restart()
    onModeChanged: {
        warningText = ""
        setStatus("", false)
        refresh()
    }

    Component.onCompleted: runConvert()

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 18
        anchors.rightMargin: 14
        anchors.topMargin: 16
        anchors.bottomMargin: 16
        spacing: 10

        TextCodecHeader {
            Layout.fillWidth: true
            page: page
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            TextCodecInputPanel {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 320
                page: page
            }

            TextCodecOutputPanel {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 320
                page: page
            }
        }
    }
}
