import QtQuick

// Format and charset catalogues for the text-codec page. Every entry is an id
// the C++ codec service understands. Each format is one of two kinds:
//   text  – a way to write characters (plain text, \u escapes, entities ...)
//   bytes – a way to write bytes (hex, C escapes, URL, Base-N, raw bytes)
// The kind decides whether the bridge needs a charset; the pickers group the
// formats by kind so the label already says which side a format sits on.
QtObject {
    id: formats

    readonly property var generalTextIds: ["text", "html"]
    readonly property var unicodeOnlyIds: ["uescape", "ubraces", "unicode", "urlunicode", "utf16", "utf32"]
    readonly property var textIds: generalTextIds.concat(unicodeOnlyIds)
    readonly property var byteIds: ["hex", "hex0x", "dec", "oct", "bin", "escape", "url", "urlform", "qp"]
    readonly property var baseIds: ["base16", "base32", "base32hex", "base32crockford", "base36", "base45",
                                    "base58btc", "base58xrp", "base58flickr", "base62",
                                    "base64", "base64url", "base85", "z85", "base91"]

    function isBytes(id) {
        return id === "raw" || byteIds.indexOf(id) >= 0 || baseIds.indexOf(id) >= 0
    }

    function isUnicodeOnly(id) {
        return unicodeOnlyIds.indexOf(id) >= 0
    }

    function isUnicodeCharset(id) {
        return id === "utf-8" || id === "utf-8-bom"
                || id.indexOf("utf-16") === 0 || id.indexOf("utf-32") === 0
    }

    function nameFor(id) {
        if (!id) return ""
        const key = "textCodec.format." + id
        const text = i18n.tr(key)
        return text === key ? id : text
    }

    function itemsFor(ids) {
        const items = []
        for (let i = 0; i < ids.length; ++i)
            items.push({ id: ids[i], label: nameFor(ids[i]) })
        return items
    }

    function buildGroups(withRaw, withUnicodeNotations) {
        const tIds = withUnicodeNotations === false ? generalTextIds : textIds
        return [
            { key: "text", title: i18n.tr("textCodec.group.text"), items: itemsFor(tIds) },
            { key: "bytes", title: i18n.tr("textCodec.group.bytes"),
              items: itemsFor(withRaw ? ["raw"].concat(byteIds) : byteIds) },
            { key: "base", title: i18n.tr("textCodec.group.base"), items: itemsFor(baseIds) }
        ]
    }

    readonly property var sourceGroups: {
        i18n.locale
        return buildGroups(false, true)
    }

    // When a file is loaded, the input picker also offers "raw" so the user
    // can switch between text preview and the file's binary hexdump.
    readonly property var sourceFileGroups: {
        i18n.locale
        return buildGroups(true, true)
    }

    readonly property var targetGroups: {
        i18n.locale
        return buildGroups(true, true)
    }

    readonly property var targetNonUnicodeGroups: {
        i18n.locale
        return buildGroups(true, false)
    }

    readonly property var charsetGroups: {
        i18n.locale
        const defs = [
            { key: "utf8", title: "UTF-8", items: ["utf-8", "utf-8-bom"] },
            { key: "utf16", title: "UTF-16", items: ["utf-16", "utf-16-be-bom", "utf-16le", "utf-16be"] },
            { key: "utf32", title: "UTF-32", items: ["utf-32", "utf-32-be-bom", "utf-32le", "utf-32be"] },
            { key: "cjk", title: i18n.tr("textCodec.charset.group.cjk"),
              items: ["gb18030", "gbk", "gb2312", "big5", "shift_jis", "euc-kr"] },
            { key: "other", title: i18n.tr("textCodec.charset.group.other"),
              items: ["ascii", "windows-1252", "iso-8859-1"] }
        ]
        const out = []
        for (let i = 0; i < defs.length; ++i) {
            const items = []
            for (let j = 0; j < defs[i].items.length; ++j)
                items.push({ id: defs[i].items[j], label: charsetName(defs[i].items[j]) })
            out.push({ key: defs[i].key, title: defs[i].title, items: items })
        }
        return out
    }

    readonly property var charsetNames: ({
        "utf-8": "UTF-8", "utf-8-bom": "UTF-8 (BOM)",
        "utf-16": "UTF-16 (BOM, LE)", "utf-16-be-bom": "UTF-16 (BOM, BE)",
        "utf-16le": "UTF-16LE", "utf-16be": "UTF-16BE",
        "utf-32": "UTF-32 (BOM, LE)", "utf-32-be-bom": "UTF-32 (BOM, BE)",
        "utf-32le": "UTF-32LE", "utf-32be": "UTF-32BE",
        "gb18030": "GB18030", "gbk": "GBK", "gb2312": "GB2312", "big5": "Big5",
        "shift_jis": "Shift_JIS", "euc-kr": "EUC-KR",
        "ascii": "ASCII", "windows-1252": "Windows-1252", "iso-8859-1": "ISO-8859-1"
    })

    function charsetName(id) {
        if (id === "auto") return i18n.tr("textCodec.charset.auto")
        return charsetNames[id] !== undefined ? charsetNames[id] : id
    }

    function supportsUppercase(id) {
        return ["hex", "hex0x", "base16"].indexOf(id) >= 0
    }

    function supportsSpacing(id) {
        if (id === "hex" || id === "base16" || id.indexOf("base32") === 0)
            return true
        return ["base36", "base58btc", "base58xrp", "base58flickr", "base62",
                "base64", "base64url", "base85", "z85", "base91"].indexOf(id) >= 0
    }

    function supportsPadding(id) {
        return (id.indexOf("base32") === 0 && id !== "base32crockford") || id === "base64" || id === "base64url"
    }

    function supportsWrap(id) {
        return ["hex", "hex0x", "dec", "oct", "bin", "unicode", "utf16", "utf32"].indexOf(id) >= 0
                || baseIds.indexOf(id) >= 0
    }

    // Hex is the human-readable byte list, so its spaces default on; Base
    // encodings default to the compact form.
    function defaultSpacing(id) {
        return id === "hex"
    }

    function formatBytes(count) {
        if (count < 1024) return count + " B"
        if (count < 1024 * 1024) return (count / 1024).toFixed(1) + " KB"
        return (count / (1024 * 1024)).toFixed(1) + " MB"
    }
}
