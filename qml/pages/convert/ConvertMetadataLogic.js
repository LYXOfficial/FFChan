// Container metadata editing state logic for the Convert page.
//
// Every function takes the page object as its first argument; the body sits in a
// `with (page)` block so the moved code keeps reading/writing the same page
// properties as the original inline methods (see ConvertSubtitleLogic.js).

function syncMetadataFromMediaInfo(page) {
    with (page) {
        const f = (mediaInfo && mediaInfo.metadataFields) ? mediaInfo.metadataFields : ({})
        origMetaFields = ({
            title: f.title || "",
            artist: f.artist || "",
            album: f.album || "",
            albumArtist: f.albumArtist || "",
            date: f.date || "",
            genre: f.genre || "",
            track: f.track || "",
            copyright: f.copyright || "",
            comment: f.comment || "",
            description: f.description || "",
            encoder: f.encoder || "",
            location: f.location || "",
            make: f.make || "",
            model: f.model || ""
        })
        metaTitle = origMetaFields.title
        metaArtist = origMetaFields.artist
        metaAlbum = origMetaFields.album
        metaAlbumArtist = origMetaFields.albumArtist
        metaDate = origMetaFields.date
        metaGenre = origMetaFields.genre
        metaTrack = origMetaFields.track
        metaCopyright = origMetaFields.copyright
        metaComment = origMetaFields.comment
        metaDescription = origMetaFields.description
        metaEncoder = origMetaFields.encoder
        metaLocation = origMetaFields.location
        metaMake = origMetaFields.make
        metaModel = origMetaFields.model
        metaRawEdits = ({})
        metaCustomTags = []
        metaSyncRevision = metaSyncRevision + 1
        metaMode = "preserve"
    }
}

function metaRawKeyFor(page, streamIndex, key) {
    with (page) {
        const s = (streamIndex !== undefined && Number(streamIndex) >= 0) ? ("s" + Number(streamIndex)) : "c"
        return s + ":" + String(key || "")
    }
}

function setMetaRawEdit(page, streamIndex, key, value, removed) {
    with (page) {
        if (!key || key.length === 0) return
        const sIdx = (streamIndex !== undefined && Number(streamIndex) >= 0) ? Number(streamIndex) : -1
        const rk = metaRawKeyFor(sIdx, key)
        let next = Object.assign({}, metaRawEdits)
        next[rk] = { streamIndex: sIdx, key: key, value: value, removed: removed === true }
        metaRawEdits = next
        markMetadataEdited()
    }
}

function restoreMetaRawEdit(page, rowKey) {
    with (page) {
        if (!rowKey || !metaRawEdits[rowKey]) return
        let next = Object.assign({}, metaRawEdits)
        delete next[rowKey]
        metaRawEdits = next
        metaSyncRevision = metaSyncRevision + 1
    }
}

function resetAllMetaRawEdits(page) {
    with (page) {
        metaRawEdits = ({})
        metaCustomTags = []
        metaSyncRevision = metaSyncRevision + 1
    }
}

function addMetaCustomTag(page, key, value) {
    with (page) {
        const k = String(key || "").trim()
        const v = String(value || "").trim()
        if (k.length === 0 || k.indexOf("=") !== -1) return false
        let next = metaCustomTags.slice()
        for (let i = 0; i < next.length; i++) {
            if (next[i].key === k) {
                next[i] = { key: k, value: v }
                metaCustomTags = next
                markMetadataEdited()
                return true
            }
        }
        next.push({ key: k, value: v })
        metaCustomTags = next
        markMetadataEdited()
        return true
    }
}

function updateMetaCustomTagValue(page, idx, value) {
    with (page) {
        if (idx < 0 || idx >= metaCustomTags.length) return
        metaCustomTags[idx].value = value
        markMetadataEdited()
    }
}

function removeMetaCustomTag(page, idx) {
    with (page) {
        if (idx < 0 || idx >= metaCustomTags.length) return
        let next = metaCustomTags.slice()
        next.splice(idx, 1)
        metaCustomTags = next
        markMetadataEdited()
    }
}

function buildMetadataRawEditsList(page) {
    with (page) {
        let out = []
        const keys = Object.keys(metaRawEdits)
        for (let i = 0; i < keys.length; i++) {
            const e = metaRawEdits[keys[i]]
            if (e) out.push({ streamIndex: e.streamIndex, key: e.key, value: e.value || "", removed: e.removed === true })
        }
        for (let j = 0; j < metaCustomTags.length; j++) {
            const c = metaCustomTags[j]
            if (c && c.key) out.push({ streamIndex: -1, key: c.key, value: c.value || "", removed: false })
        }
        return out
    }
}

function buildMetadataFieldsMap(page) {
    with (page) {
        return {
            title: metaTitle,
            artist: metaArtist,
            album: metaAlbum,
            albumArtist: metaAlbumArtist,
            date: metaDate,
            genre: metaGenre,
            track: metaTrack,
            copyright: metaCopyright,
            comment: metaComment,
            description: metaDescription,
            encoder: metaEncoder,
            location: metaLocation,
            make: metaMake,
            model: metaModel
        }
    }
}

function clearedMetadataKeys(page) {
    with (page) {
        if (metaMode !== "edit") return []
        const cur = buildMetadataFieldsMap()
        let out = []
        const keys = Object.keys(cur)
        for (let i = 0; i < keys.length; i++) {
            const k = keys[i]
            if (String(cur[k] || "").trim().length === 0 && String(origMetaFields[k] || "").trim().length > 0) {
                out.push(k)
            }
        }
        return out
    }
}

function markMetadataEdited(page) {
    with (page) {
        metaMode = "edit"
        markParamsDirty()
    }
}

function clearDeviceAndLocationMetadata(page) {
    with (page) {
        metaLocation = ""
        metaMake = ""
        metaModel = ""
        markMetadataEdited()
    }
}

function clearAllMetadataFields(page) {
    with (page) {
        metaTitle = ""
        metaArtist = ""
        metaAlbum = ""
        metaAlbumArtist = ""
        metaDate = ""
        metaGenre = ""
        metaTrack = ""
        metaCopyright = ""
        metaComment = ""
        metaDescription = ""
        metaEncoder = ""
        metaLocation = ""
        metaMake = ""
        metaModel = ""
        metaRawEdits = ({})
        metaCustomTags = []
        metaSyncRevision = metaSyncRevision + 1
        metaMode = "clear"
        markParamsDirty()
    }
}
