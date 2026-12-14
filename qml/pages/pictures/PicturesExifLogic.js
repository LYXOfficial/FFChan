// EXIF metadata editing state logic for the Pictures page.
//
// Every function takes the page object as its first argument; `with (page)` keeps
// the moved bodies identical to the original inline methods (see PicturesViewMath.js).
// The ImageService is reached through the page's imageServiceRef property because
// imported .js modules cannot see QML context properties.

function exifFieldValueFor(page, fieldKey) {
    with (page) {
        switch (fieldKey) {
        case "make": return exifMake
        case "model": return exifModel
        case "lensModel": return exifLensModel
        case "dateTimeOriginal": return exifDateTime
        case "dateTimeDigitized": return exifDateTimeDigitized
        case "dateTime": return exifDateTimeModified
        case "exposureTime": return exifExposureTime
        case "fNumber": return exifFNumber
        case "iso": return exifIso
        case "focalLength": return exifFocalLength
        case "artist": return exifArtist
        case "copyright": return exifCopyright
        case "description": return exifDescription
        case "userComment": return exifUserComment
        case "software": return exifSoftware
        case "orientation": return exifOrientation
        case "gpsLatitude": return exifGpsLat
        case "gpsLongitude": return exifGpsLon
        case "gpsAltitude": return exifGpsAlt
        default: return ""
        }
    }
}

function applyExifPropValue(page, fieldKey, val) {
    with (page) {
        switch (fieldKey) {
        case "make": exifMake = String(val || ""); break
        case "model": exifModel = String(val || ""); break
        case "lensModel": exifLensModel = String(val || ""); break
        case "dateTimeOriginal": exifDateTime = String(val || ""); break
        case "dateTimeDigitized": exifDateTimeDigitized = String(val || ""); break
        case "dateTime": exifDateTimeModified = String(val || ""); break
        case "exposureTime": exifExposureTime = String(val || ""); break
        case "fNumber": exifFNumber = String(val || ""); break
        case "iso": exifIso = String(val || ""); break
        case "focalLength": exifFocalLength = String(val || ""); break
        case "artist": exifArtist = String(val || ""); break
        case "copyright": exifCopyright = String(val || ""); break
        case "description": exifDescription = String(val || ""); break
        case "userComment": exifUserComment = String(val || ""); break
        case "software": exifSoftware = String(val || ""); break
        case "orientation": exifOrientation = Number(val || 0); break
        case "gpsLatitude": exifGpsLat = String(val || ""); break
        case "gpsLongitude": exifGpsLon = String(val || ""); break
        case "gpsAltitude": exifGpsAlt = String(val || ""); break
        }
    }
}

function origExifFieldValue(page, fieldKey) {
    with (page) {
        if (fieldKey === "orientation") return Number(origExifFields.orientation || 0)
        return String(origExifFields[fieldKey] || "")
    }
}

function isExifFieldDirty(page, fieldKey) {
    with (page) {
        if (exifMode === "clear") return true
        if (batchMode) return Object.prototype.hasOwnProperty.call(batchExifEdits, fieldKey)
        return exifFieldValueFor(fieldKey) !== origExifFieldValue(fieldKey)
    }
}

function hasAnyExifEdits(page) {
    with (page) {
        if (Object.keys(exifRawEdits).length > 0 || exifCustomTags.length > 0) return true
        if (batchMode) return Object.keys(batchExifEdits).length > 0
        for (let i = 0; i < exifStructuredKeys.length; i++) {
            const k = exifStructuredKeys[i]
            if (exifFieldValueFor(k) !== origExifFieldValue(k)) return true
        }
        return false
    }
}

function recomputeExifMode(page) {
    with (page) {
        if (hasAnyExifEdits()) {
            if (!hasUnsavedChanges && inputPath.length > 0) exifOnlyDirty = true
            exifMode = "edit"
            if (inputPath.length > 0) hasUnsavedChanges = true
        } else {
            exifMode = "preserve"
            if (exifOnlyDirty) {
                hasUnsavedChanges = false
                exifOnlyDirty = false
            }
        }
    }
}

function setExifField(page, fieldKey, val) {
    with (page) {
        const normalized = (fieldKey === "orientation") ? Number(val || 0) : String(val || "")
        applyExifPropValue(fieldKey, normalized)
        if (batchMode) {
            let next = Object.assign({}, batchExifEdits)
            next[fieldKey] = normalized
            batchExifEdits = next
        }
        recomputeExifMode()
    }
}

function resetExifField(page, fieldKey) {
    with (page) {
        applyExifPropValue(fieldKey, origExifFieldValue(fieldKey))
        if (batchMode && Object.prototype.hasOwnProperty.call(batchExifEdits, fieldKey)) {
            let next = Object.assign({}, batchExifEdits)
            delete next[fieldKey]
            batchExifEdits = next
        }
        recomputeExifMode()
    }
}

function syncExifFromService(page, preserveBatchEdits) {
    with (page) {
        const info = imageServiceRef.exifInfo || ({})
        const f = info.fields || ({})
        origExifFields = ({
            make: f.make || "",
            model: f.model || "",
            lensModel: f.lensModel || "",
            dateTimeOriginal: f.dateTimeOriginal || "",
            dateTimeDigitized: f.dateTimeDigitized || "",
            dateTime: f.dateTime || "",
            exposureTime: f.exposureTime || "",
            fNumber: f.fNumber || "",
            iso: f.iso || "",
            focalLength: f.focalLength || "",
            artist: f.artist || "",
            copyright: f.copyright || "",
            description: f.description || "",
            userComment: f.userComment || "",
            software: f.software || "",
            orientation: Number(f.orientation || 0),
            gpsLatitude: f.gpsLatitude || "",
            gpsLongitude: f.gpsLongitude || "",
            gpsAltitude: f.gpsAltitude || ""
        })
        if (preserveBatchEdits === true && batchMode) {
            for (let i = 0; i < exifStructuredKeys.length; i++) {
                const k = exifStructuredKeys[i]
                if (exifMode === "clear") {
                    applyExifPropValue(k, k === "orientation" ? 0 : "")
                } else if (Object.prototype.hasOwnProperty.call(batchExifEdits, k)) {
                    applyExifPropValue(k, batchExifEdits[k])
                } else {
                    applyExifPropValue(k, origExifFieldValue(k))
                }
            }
            exifSyncRevision = exifSyncRevision + 1
            return
        }
        for (let i = 0; i < exifStructuredKeys.length; i++) {
            const k = exifStructuredKeys[i]
            applyExifPropValue(k, origExifFieldValue(k))
        }
        batchExifEdits = ({})
        exifRawEdits = ({})
        exifCustomTags = []
        exifSyncRevision = exifSyncRevision + 1
        exifMode = "preserve"
        if (exifOnlyDirty) {
            hasUnsavedChanges = false
            exifOnlyDirty = false
        }
    }
}

function setExifRawEdit(page, ifd, tagHex, type, value, removed) {
    with (page) {
        const key = (ifd || "IFD0") + ":" + (tagHex || "")
        if (key.length <= 1) return
        let next = Object.assign({}, exifRawEdits)
        if (removed !== true) {
            const all = (imageServiceRef.exifInfo && imageServiceRef.exifInfo.allTags) ? imageServiceRef.exifInfo.allTags : []
            for (let i = 0; i < all.length; i++) {
                const row = all[i]
                const rk = (row.ifd || "IFD0") + ":" + (row.tagHex || "")
                if (rk === key) {
                    const origRaw = String(row.rawValue !== undefined ? row.rawValue : (row.value || ""))
                    if (String(value || "") === origRaw) {
                        delete next[key]
                        exifRawEdits = next
                        recomputeExifMode()
                        return
                    }
                    break
                }
            }
        }
        next[key] = {
            ifd: ifd || "IFD0",
            tagHex: tagHex || "",
            type: type || "ASCII",
            value: value || "",
            removed: removed === true
        }
        exifRawEdits = next
        recomputeExifMode()
    }
}

function restoreExifRawEdit(page, rowKey) {
    with (page) {
        if (!rowKey || !exifRawEdits[rowKey]) return
        let next = Object.assign({}, exifRawEdits)
        delete next[rowKey]
        exifRawEdits = next
        exifSyncRevision = exifSyncRevision + 1
        recomputeExifMode()
    }
}

function resetAllExifRawEdits(page) {
    with (page) {
        exifRawEdits = ({})
        exifCustomTags = []
        exifSyncRevision = exifSyncRevision + 1
        recomputeExifMode()
    }
}

function addExifCustomTag(page, ifd, tagSpec, type, value) {
    with (page) {
        const t = String(tagSpec || "").trim()
        const v = String(value || "").trim()
        if (t.length === 0) return false
        const targetIfd = ifd || "IFD0"
        const targetType = type || "ASCII"
        let next = exifCustomTags.slice()
        for (let i = 0; i < next.length; i++) {
            if (next[i].ifd === targetIfd && next[i].tagHex.toLowerCase() === t.toLowerCase()) {
                next[i] = { ifd: targetIfd, tagHex: t, type: targetType, value: v }
                exifCustomTags = next
                recomputeExifMode()
                return true
            }
        }
        next.push({ ifd: targetIfd, tagHex: t, type: targetType, value: v })
        exifCustomTags = next
        recomputeExifMode()
        return true
    }
}

function updateExifCustomTagValue(page, idx, value) {
    with (page) {
        if (idx < 0 || idx >= exifCustomTags.length) return
        exifCustomTags[idx].value = value
        recomputeExifMode()
    }
}

function removeExifCustomTag(page, idx) {
    with (page) {
        if (idx < 0 || idx >= exifCustomTags.length) return
        let next = exifCustomTags.slice()
        next.splice(idx, 1)
        exifCustomTags = next
        recomputeExifMode()
    }
}

function buildExifRawEditsList(page) {
    with (page) {
        let out = []
        const keys = Object.keys(exifRawEdits)
        for (let i = 0; i < keys.length; i++) {
            const e = exifRawEdits[keys[i]]
            if (e) {
                out.push({
                    ifd: e.ifd,
                    tagHex: e.tagHex,
                    type: e.type,
                    value: e.value || "",
                    removed: e.removed === true
                })
            }
        }
        for (let j = 0; j < exifCustomTags.length; j++) {
            const c = exifCustomTags[j]
            if (c && c.tagHex) {
                out.push({
                    ifd: c.ifd || "IFD0",
                    tagHex: c.tagHex,
                    type: c.type || "ASCII",
                    value: c.value || "",
                    removed: false
                })
            }
        }
        return out
    }
}

function buildExifFieldsMap(page) {
    with (page) {
        let out = {}
        if (batchMode) {
            const keys = Object.keys(batchExifEdits)
            for (let i = 0; i < keys.length; i++) {
                const k = keys[i]
                out[k] = batchExifEdits[k]
            }
            if (Object.prototype.hasOwnProperty.call(batchExifEdits, "software") &&
                String(batchExifEdits.software || "").trim().length === 0) {
                out.softwareCleared = true
            }
        } else {
            for (let i = 0; i < exifStructuredKeys.length; i++) {
                const k = exifStructuredKeys[i]
                const cur = exifFieldValueFor(k)
                if (cur !== origExifFieldValue(k)) {
                    out[k] = cur
                }
            }
            if (exifSoftware.trim().length === 0 && (origExifFields.software || "").trim().length > 0) {
                out.softwareCleared = true
            }
        }
        out.rawEdits = buildExifRawEditsList()
        return out
    }
}

function markExifEdited(page) {
    with (page) {
        recomputeExifMode()
    }
}

function clearGpsFields(page) {
    with (page) {
        exifGpsLat = ""
        exifGpsLon = ""
        exifGpsAlt = ""
        if (batchMode) {
            let next = Object.assign({}, batchExifEdits)
            next.gpsLatitude = ""
            next.gpsLongitude = ""
            next.gpsAltitude = ""
            batchExifEdits = next
        }
        recomputeExifMode()
    }
}

function clearAllExifFields(page) {
    with (page) {
        for (let i = 0; i < exifStructuredKeys.length; i++) {
            const k = exifStructuredKeys[i]
            applyExifPropValue(k, k === "orientation" ? 0 : "")
        }
        batchExifEdits = ({})
        exifRawEdits = ({})
        exifCustomTags = []
        exifSyncRevision = exifSyncRevision + 1
        if (!hasUnsavedChanges && inputPath.length > 0) exifOnlyDirty = true
        exifMode = "clear"
        if (inputPath.length > 0) hasUnsavedChanges = true
    }
}
