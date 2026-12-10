import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "textcodec"

Item {
    id: page

    // Shared state for the input / output panels. The C++ service owns the
    // actual bytes; this page only routes user intent and displays results.
    property string mode: "convert" // convert | hash
    property bool rawInput: false
    property string sourceFormat: "text"
    property string targetFormat: "text"
    property bool optUppercase: true
    property bool optPadding: true
    property bool optWrap: false
    property int optWrapWidth: 76
    property bool optSpaced: true
    property string sourceCharset: "auto"
    property string targetCharset: "source"
    property bool suppressCharsetReload: false
    property bool optReinterpret: false
    property string detectedCharset: ""
    property string resolvedTargetCharset: ""

    property string inputText: ""
    property string outputText: ""
    property string outputPreview: ""
    property bool outputBinary: false
    property bool outputTruncated: false
    property int inputByteCount: 0
    property int outputCharCount: 0
    property int outputByteCount: 0
    property bool hasResult: false

    property string statusText: ""
    property bool statusIsError: false
    property string warningText: ""

    property bool hasFile: false
    property string loadedPath: ""
    property string loadedName: ""
    property string loadedEncoding: ""
    property int loadedSize: 0
    property string loadedKind: ""
    property string loadedWarning: ""

    property string hashKey: ""
    property bool hashBase64: false
    property var hashRows: []
    property string hashStatus: ""
    property bool hashError: false

    readonly property bool showUppercase: ["hex", "hex0x", "base16"].indexOf(targetFormat) >= 0
    readonly property bool showSpaced: {
        if (targetFormat === "hex" || targetFormat === "base16")
            return true
        if (targetFormat.indexOf("base32") === 0)
            return true
        return ["base36", "base58btc", "base58xrp", "base58flickr", "base62",
                "base64", "base64url", "base85", "z85", "base91"].indexOf(targetFormat) >= 0
    }
    readonly property bool showPadding: (targetFormat.indexOf("base32") === 0
                                          && targetFormat !== "base32crockford")
                                          || targetFormat === "base64" || targetFormat === "base64url"
    readonly property var wrapFormats: [
        "hex", "hex0x", "hexraw", "dec", "oct", "bin", "unicode", "utf16", "utf32",
        "base16", "base32", "base32hex", "base32crockford", "base36", "base45",
        "base58btc", "base58xrp", "base58flickr", "base62",
        "base64", "base64url", "base85", "z85", "base91"
    ]
    readonly property bool showWrap: wrapFormats.indexOf(targetFormat) >= 0

    TextCodecFormats { id: formats }
    readonly property var formatCatalog: formats

    function formatOptions() {
        return {
            uppercase: optUppercase,
            padding: optPadding,
            wrap: optWrap,
            wrapWidth: optWrapWidth,
            spaced: optSpaced,
            sourceCharset: sourceCharset,
            targetCharset: targetCharset,
            reinterpret: optReinterpret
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
        hasResult = false
        warningText = ""
    }

    function runConvert() {
        if (mode !== "convert") return
        if (!rawInput && inputText.length === 0) {
            clearOutput()
            inputByteCount = 0
            outputCharCount = 0
            outputByteCount = 0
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
        inputByteCount = res.inputBytes
        outputBinary = res.binary === true
        outputText = res.output
        outputPreview = res.preview ? res.preview : ""
        outputTruncated = res.truncated === true
        outputCharCount = res.outputChars
        outputByteCount = res.outputBytes
        detectedCharset = res.charset ? res.charset : ""
        resolvedTargetCharset = res.targetCharset ? res.targetCharset : ""
        warningText = res.warningCode ? warningFor(res.warningCode) : ""

        if (outputBinary) {
            setStatus(i18n.tr("textCodec.status.binary")
                      .replace("%1", formats.formatBytes(inputByteCount))
                      .replace("%2", formats.formatBytes(outputByteCount)), false)
        } else if (targetFormat === "text") {
            setStatus(i18n.tr("textCodec.status.convertText")
                      .replace("%1", formats.formatBytes(inputByteCount))
                      .replace("%2", outputCharCount), false)
        } else {
            setStatus(i18n.tr("textCodec.status.convert")
                      .replace("%1", formats.formatBytes(inputByteCount))
                      .replace("%2", outputCharCount), false)
        }
    }

    function runHashes() {
        if (mode !== "hash") return
        const res = textCodec.hashes(inputText, serviceSourceFormat(), formatOptions(), hashKey)
        if (!res.ok) {
            hashRows = []
            hashError = true
            hashStatus = errorText(res)
            setStatus(hashStatus, true)
            return
        }
        hashRows = res.rows
        hashError = false
        inputByteCount = res.inputBytes
        detectedCharset = res.charset ? res.charset : ""
        resolvedTargetCharset = res.charset ? res.charset : ""
        hashStatus = res.keyed
                ? i18n.tr("textCodec.hash.inputKeyed").replace("%1", formats.formatBytes(inputByteCount))
                : i18n.tr("textCodec.hash.input").replace("%1", formats.formatBytes(inputByteCount))
        setStatus(hashStatus, false)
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

    function loadFile(path) {
        // A new file starts on Auto; a charset picked afterwards forces that choice.
        const res = textCodec.loadFile(path, "auto")
        if (!res.ok) {
            setStatus(errorText(res), true)
            return
        }
        hasFile = true
        loadedPath = res.path
        loadedName = res.fileName
        loadedEncoding = res.encoding ? res.encoding : ""
        loadedSize = res.size
        loadedKind = res.kind
        loadedWarning = res.warningCode ? warningFor(res.warningCode) : ""
        detectedCharset = res.charset ? res.charset : ""
        if (sourceCharset !== "auto") {
            suppressCharsetReload = true
            sourceCharset = "auto"
            suppressCharsetReload = false
        }

        if (res.kind === "raw") {
            rawInput = true
            sourceFormat = "text"
            targetFormat = "base64"
            setInputText(res.hexPreview ? res.hexPreview : "")
            setStatus(i18n.tr("textCodec.status.loadedRaw").replace("%1", loadedName), false)
        } else {
            rawInput = false
            setInputText(res.text ? res.text : "")
            sourceFormat = "text"
            setStatus(i18n.tr("textCodec.status.loadedWithCharset")
                      .replace("%1", loadedName)
                      .replace("%2", formatCatalog.charsetName(loadedEncoding)), false)
        }
        if (appShell && appShell.recordRecentFiles) appShell.recordRecentFiles([path])
        refresh()
    }

    function closeFile() {
        textCodec.clearLoadedFile()
        hasFile = false
        loadedPath = ""
        loadedName = ""
        loadedEncoding = ""
        loadedSize = 0
        loadedKind = ""
        loadedWarning = ""
        rawInput = false
        detectedCharset = ""
        resolvedTargetCharset = ""
        sourceCharset = "auto"
        targetCharset = "source"
        setInputText("")
        clearOutput()
        inputByteCount = 0
        outputCharCount = 0
        outputByteCount = 0
        sourceFormat = "text"
        setStatus((i18n.locale, i18n.tr("textCodec.status.ready")), false)
    }

    function clearInput() {
        if (hasFile) {
            closeFile()
            return
        }
        setInputText("")
        clearOutput()
        setStatus((i18n.locale, i18n.tr("textCodec.status.ready")), false)
    }

    function saveOutput() {
        if (!hasResult) return
        const filter = outputBinary
                ? (i18n.locale, i18n.tr("textCodec.saveFilterAll"))
                : (i18n.locale, i18n.tr("textCodec.saveFilterText"))
        const path = sysfetch.saveFile(filter, (i18n.locale, i18n.tr("textCodec.saveTitle")),
                                       textCodec.suggestedPath(targetFormat))
        if (!path || path.length === 0) return
        const res = textCodec.saveResult(path)
        if (res.ok)
            setStatus(i18n.tr("textCodec.status.saved").replace("%1", sysfetch.fileName(path)), false)
        else
            setStatus(errorText(res), true)
    }

    function copyOutput() {
        if (!hasResult || outputBinary) return
        if (textCodec.copyResult())
            setStatus((i18n.locale, i18n.tr("textCodec.status.copied")), false)
    }

    function swapFormats() {
        if (!hasResult || outputBinary || outputTruncated || outputText.length === 0) return
        const previousSource = serviceSourceFormat()
        const previousTarget = targetFormat
        const resolvedSource = previousSource
        if (previousTarget === "raw" || previousTarget === "auto" || !resolvedSource || resolvedSource === "raw")
            return
        setInputText(outputText)
        rawInput = false
        sourceFormat = previousTarget
        targetFormat = resolvedSource
        refresh()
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
    onSourceFormatChanged: refresh()
    onTargetFormatChanged: {
        optSpaced = formats.defaultSpacing(targetFormat)
        refresh()
    }
    onOptUppercaseChanged: refresh()
    onOptPaddingChanged: refresh()
    onOptWrapChanged: refresh()
    onOptSpacedChanged: refresh()
    onOptWrapWidthChanged: refresh()
    onOptReinterpretChanged: refresh()
    onTargetCharsetChanged: refresh()
    onHashKeyChanged: if (mode === "hash") hashTimer.restart()
    onModeChanged: refresh()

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
