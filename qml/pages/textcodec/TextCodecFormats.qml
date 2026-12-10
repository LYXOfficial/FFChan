import QtQuick

// Format and charset catalogues for the text-codec page. Kept in its own QML
// object so the page logic stays inside the per-file size budget; every entry
// is an id the C++ codec service understands. Header entries are rendered as
// non-selectable section labels by AppComboBox.
QtObject {
    id: formats

    readonly property var sourceFormats: [
        { header: true, name: (i18n.locale, i18n.tr("textCodec.group.text")) },
        { id: "text", name: (i18n.locale, i18n.tr("textCodec.format.text")) },
        { header: true, name: (i18n.locale, i18n.tr("textCodec.group.bytes")) },
        { id: "hex", name: (i18n.locale, i18n.tr("textCodec.format.hex")) },
        { id: "hex0x", name: (i18n.locale, i18n.tr("textCodec.format.hex0x")) },
        { id: "dec", name: (i18n.locale, i18n.tr("textCodec.format.dec")) },
        { id: "oct", name: (i18n.locale, i18n.tr("textCodec.format.oct")) },
        { id: "bin", name: (i18n.locale, i18n.tr("textCodec.format.bin")) },
        { id: "escape", name: (i18n.locale, i18n.tr("textCodec.format.escape")) },
        { id: "url", name: (i18n.locale, i18n.tr("textCodec.format.url")) },
        { id: "urlform", name: (i18n.locale, i18n.tr("textCodec.format.urlform")) },
        { id: "qp", name: (i18n.locale, i18n.tr("textCodec.format.qp")) },
        { header: true, name: (i18n.locale, i18n.tr("textCodec.group.unicode")) },
        { id: "uescape", name: (i18n.locale, i18n.tr("textCodec.format.uescape")) },
        { id: "ubraces", name: (i18n.locale, i18n.tr("textCodec.format.ubraces")) },
        { id: "html", name: (i18n.locale, i18n.tr("textCodec.format.html")) },
        { id: "unicode", name: (i18n.locale, i18n.tr("textCodec.format.unicode")) },
        { id: "urlunicode", name: (i18n.locale, i18n.tr("textCodec.format.urlunicode")) },
        { id: "utf16", name: (i18n.locale, i18n.tr("textCodec.format.utf16")) },
        { id: "utf32", name: (i18n.locale, i18n.tr("textCodec.format.utf32")) },
        { header: true, name: (i18n.locale, i18n.tr("textCodec.group.base")) },
        { id: "base16", name: (i18n.locale, i18n.tr("textCodec.format.base16")) },
        { id: "base32", name: (i18n.locale, i18n.tr("textCodec.format.base32")) },
        { id: "base32hex", name: (i18n.locale, i18n.tr("textCodec.format.base32hex")) },
        { id: "base32crockford", name: (i18n.locale, i18n.tr("textCodec.format.base32crockford")) },
        { id: "base36", name: (i18n.locale, i18n.tr("textCodec.format.base36")) },
        { id: "base45", name: (i18n.locale, i18n.tr("textCodec.format.base45")) },
        { id: "base58btc", name: (i18n.locale, i18n.tr("textCodec.format.base58btc")) },
        { id: "base58xrp", name: (i18n.locale, i18n.tr("textCodec.format.base58xrp")) },
        { id: "base58flickr", name: (i18n.locale, i18n.tr("textCodec.format.base58flickr")) },
        { id: "base62", name: (i18n.locale, i18n.tr("textCodec.format.base62")) },
        { id: "base64", name: (i18n.locale, i18n.tr("textCodec.format.base64")) },
        { id: "base64url", name: (i18n.locale, i18n.tr("textCodec.format.base64url")) },
        { id: "base85", name: (i18n.locale, i18n.tr("textCodec.format.base85")) },
        { id: "z85", name: (i18n.locale, i18n.tr("textCodec.format.z85")) },
        { id: "base91", name: (i18n.locale, i18n.tr("textCodec.format.base91")) }
    ]

    readonly property var targetFormats: [
        { header: true, name: (i18n.locale, i18n.tr("textCodec.group.text")) },
        { id: "text", name: (i18n.locale, i18n.tr("textCodec.format.text")) },
        { header: true, name: (i18n.locale, i18n.tr("textCodec.group.bytes")) },
        { id: "hex", name: (i18n.locale, i18n.tr("textCodec.format.hex")) },
        { id: "hex0x", name: (i18n.locale, i18n.tr("textCodec.format.hex0x")) },
        { id: "dec", name: (i18n.locale, i18n.tr("textCodec.format.dec")) },
        { id: "oct", name: (i18n.locale, i18n.tr("textCodec.format.oct")) },
        { id: "bin", name: (i18n.locale, i18n.tr("textCodec.format.bin")) },
        { id: "escape", name: (i18n.locale, i18n.tr("textCodec.format.escape")) },
        { id: "url", name: (i18n.locale, i18n.tr("textCodec.format.url")) },
        { id: "urlform", name: (i18n.locale, i18n.tr("textCodec.format.urlform")) },
        { id: "qp", name: (i18n.locale, i18n.tr("textCodec.format.qp")) },
        { header: true, name: (i18n.locale, i18n.tr("textCodec.group.unicode")) },
        { id: "uescape", name: (i18n.locale, i18n.tr("textCodec.format.uescape")) },
        { id: "ubraces", name: (i18n.locale, i18n.tr("textCodec.format.ubraces")) },
        { id: "html", name: (i18n.locale, i18n.tr("textCodec.format.html")) },
        { id: "unicode", name: (i18n.locale, i18n.tr("textCodec.format.unicode")) },
        { id: "urlunicode", name: (i18n.locale, i18n.tr("textCodec.format.urlunicode")) },
        { id: "utf16", name: (i18n.locale, i18n.tr("textCodec.format.utf16")) },
        { id: "utf32", name: (i18n.locale, i18n.tr("textCodec.format.utf32")) },
        { header: true, name: (i18n.locale, i18n.tr("textCodec.group.base")) },
        { id: "base16", name: (i18n.locale, i18n.tr("textCodec.format.base16")) },
        { id: "base32", name: (i18n.locale, i18n.tr("textCodec.format.base32")) },
        { id: "base32hex", name: (i18n.locale, i18n.tr("textCodec.format.base32hex")) },
        { id: "base32crockford", name: (i18n.locale, i18n.tr("textCodec.format.base32crockford")) },
        { id: "base36", name: (i18n.locale, i18n.tr("textCodec.format.base36")) },
        { id: "base45", name: (i18n.locale, i18n.tr("textCodec.format.base45")) },
        { id: "base58btc", name: (i18n.locale, i18n.tr("textCodec.format.base58btc")) },
        { id: "base58xrp", name: (i18n.locale, i18n.tr("textCodec.format.base58xrp")) },
        { id: "base58flickr", name: (i18n.locale, i18n.tr("textCodec.format.base58flickr")) },
        { id: "base62", name: (i18n.locale, i18n.tr("textCodec.format.base62")) },
        { id: "base64", name: (i18n.locale, i18n.tr("textCodec.format.base64")) },
        { id: "base64url", name: (i18n.locale, i18n.tr("textCodec.format.base64url")) },
        { id: "base85", name: (i18n.locale, i18n.tr("textCodec.format.base85")) },
        { id: "z85", name: (i18n.locale, i18n.tr("textCodec.format.z85")) },
        { id: "base91", name: (i18n.locale, i18n.tr("textCodec.format.base91")) }
    ]

    readonly property var sourceCharsets: [
        { id: "auto", name: (i18n.locale, i18n.tr("textCodec.charset.auto")) },
        { id: "raw", name: (i18n.locale, i18n.tr("textCodec.charset.raw")) },
        { id: "utf-8", name: "UTF-8" },
        { id: "utf-8-bom", name: "UTF-8 (BOM)" },
        { id: "utf-16", name: "UTF-16 (BOM)" },
        { id: "utf-16-be-bom", name: "UTF-16 (BOM, BE)" },
        { id: "utf-16le", name: "UTF-16LE" },
        { id: "utf-16be", name: "UTF-16BE" },
        { id: "utf-32", name: "UTF-32 (BOM)" },
        { id: "utf-32-be-bom", name: "UTF-32 (BOM, BE)" },
        { id: "utf-32le", name: "UTF-32LE" },
        { id: "utf-32be", name: "UTF-32BE" },
        { id: "gb18030", name: "GB18030" },
        { id: "gbk", name: "GBK" },
        { id: "gb2312", name: "GB2312" },
        { id: "big5", name: "Big5" },
        { id: "shift_jis", name: "Shift_JIS" },
        { id: "euc-kr", name: "EUC-KR" },
        { id: "windows-1252", name: "Windows-1252" },
        { id: "iso-8859-1", name: "ISO-8859-1" }
    ]

    readonly property var targetCharsets: [
        { id: "source", name: (i18n.locale, i18n.tr("textCodec.charset.followSource")) },
        { id: "utf-8", name: "UTF-8" },
        { id: "utf-8-bom", name: "UTF-8 (BOM)" },
        { id: "utf-16", name: "UTF-16 (BOM, LE)" },
        { id: "utf-16-be-bom", name: "UTF-16 (BOM, BE)" },
        { id: "utf-16le", name: "UTF-16LE" },
        { id: "utf-16be", name: "UTF-16BE" },
        { id: "utf-32", name: "UTF-32 (BOM, LE)" },
        { id: "utf-32-be-bom", name: "UTF-32 (BOM, BE)" },
        { id: "utf-32le", name: "UTF-32LE" },
        { id: "utf-32be", name: "UTF-32BE" },
        { id: "gb18030", name: "GB18030" },
        { id: "gbk", name: "GBK" },
        { id: "gb2312", name: "GB2312" },
        { id: "big5", name: "Big5" },
        { id: "shift_jis", name: "Shift_JIS" },
        { id: "euc-kr", name: "EUC-KR" },
        { id: "windows-1252", name: "Windows-1252" },
        { id: "iso-8859-1", name: "ISO-8859-1" }
    ]

    readonly property var wrapFormats: [
        "hex", "hex0x", "hexraw", "dec", "oct", "bin", "unicode", "utf16", "utf32",
        "base16", "base32", "base32hex", "base32crockford", "base36", "base45",
        "base58btc", "base58xrp", "base58flickr", "base62",
        "base64", "base64url", "base85", "z85", "base91"
    ]

    function supportsUppercase(id) {
        return ["hex", "hex0x", "base16"].indexOf(id) >= 0
    }

    function supportsSpacing(id) {
        if (id === "hex" || id === "base16")
            return true
        if (id.indexOf("base32") === 0)
            return true
        return ["base36", "base58btc", "base58xrp", "base58flickr", "base62",
                "base64", "base64url", "base85", "z85", "base91"].indexOf(id) >= 0
    }

    function supportsWrap(id) {
        return wrapFormats.indexOf(id) >= 0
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

    // The flat lists above keep their `header` rows as the single source of
    // truth for grouping; the pickers consume them as SubMenuComboBox groups.
    function buildGroups(list) {
        const groups = []
        let current = null
        for (let i = 0; i < list.length; ++i) {
            const entry = list[i]
            if (entry.header) {
                current = { key: "group" + i, title: entry.name, items: [] }
                groups.push(current)
            } else if (current) {
                current.items.push({ id: entry.id, label: entry.name })
            }
        }
        return groups
    }

    readonly property var sourceGroups: {
        i18n.locale
        return buildGroups(sourceFormats)
    }

    readonly property var targetGroups: {
        i18n.locale
        return buildGroups(targetFormats)
    }

    function nameFor(id) {
        if (!id) return ""
        for (let i = 0; i < sourceFormats.length; ++i) {
            if (!sourceFormats[i].header && sourceFormats[i].id === id) return sourceFormats[i].name
        }
        for (let i = 0; i < targetFormats.length; ++i) {
            if (!targetFormats[i].header && targetFormats[i].id === id) return targetFormats[i].name
        }
        return id
    }

    function charsetName(id, target) {
        const list = target ? targetCharsets : sourceCharsets
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === id) return list[i].name
        }
        for (let i = 0; i < sourceCharsets.length; ++i) {
            if (sourceCharsets[i].id === id) return sourceCharsets[i].name
        }
        return id
    }
}
