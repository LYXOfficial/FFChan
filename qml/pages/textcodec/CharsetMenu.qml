import QtQuick
import "../../components"

// Charset picker for the text-codec page. Wraps SubMenuComboBox with the
// charset families as groups, and the page-level entries (Auto / Raw on the
// source side, "follow source" on the target side) as top-level items.
SubMenuComboBox {
    id: control

    property var catalog: null
    property bool isTarget: false

    currentLabel: control.labelFor(currentId)

    topItems: {
        i18n.locale
        return control.isTarget
                ? [{ id: "source", label: control.labelFor("source") }]
                : [{ id: "auto", label: control.labelFor("auto") },
                   { id: "raw", label: control.labelFor("raw") }]
    }

    groups: {
        i18n.locale
        return control.charsetGroups()
    }

    function labelFor(id) {
        if (!catalog) return id
        return catalog.charsetName(id, isTarget)
    }

    function charsetGroups() {
        const defs = [
            { key: "utf8", title: "UTF-8", items: ["utf-8", "utf-8-bom"] },
            { key: "utf16", title: "UTF-16",
              items: ["utf-16", "utf-16-be-bom", "utf-16le", "utf-16be"] },
            { key: "utf32", title: "UTF-32",
              items: ["utf-32", "utf-32-be-bom", "utf-32le", "utf-32be"] },
            { key: "cjk", title: i18n.tr("textCodec.charset.group.cjk"),
              items: ["gb18030", "gbk", "gb2312", "big5", "shift_jis", "euc-kr"] },
            { key: "other", title: i18n.tr("textCodec.charset.group.other"),
              items: ["windows-1252", "iso-8859-1"] }
        ]
        const out = []
        for (let i = 0; i < defs.length; ++i) {
            const items = []
            for (let j = 0; j < defs[i].items.length; ++j) {
                const id = defs[i].items[j]
                items.push({ id: id, label: control.labelFor(id) })
            }
            out.push({ key: defs[i].key, title: defs[i].title, items: items })
        }
        return out
    }
}
