import QtQuick
import "../../components"

// Charset picker used by the bridge and the file-encoding chip. Only a "read"
// step can offer Auto: bytes can be sniffed, text has nothing to detect.
SubMenuComboBox {
    id: control

    property var catalog: null
    property bool allowAuto: false
    property string detectedId: ""

    leftWidth: 170
    rightWidth: 190
    currentLabel: {
        i18n.locale
        if (!catalog) return currentId
        if (currentId === "auto" && detectedId.length > 0)
            return catalog.charsetName("auto") + " · " + catalog.charsetName(detectedId)
        return catalog.charsetName(currentId)
    }
    topItems: (i18n.locale, allowAuto && catalog ? [{ id: "auto", label: catalog.charsetName("auto") }] : [])
    groups: catalog ? catalog.charsetGroups : []
}
