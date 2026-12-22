#include "services/image/ImageExifInternal.h"
#include <QMap>
#include <QSet>
#include <algorithm>
#include <utility>

namespace FFChan {
namespace image_detail {

namespace {

QByteArray swapEndianPayload(quint16 tag, quint16 type, quint32 count, const QByteArray &raw, bool swap) {
  if (!swap || tag == kTagIptcNaa || tag == kTagMakerNote)
    return raw;
  QByteArray out = raw;
  const int unit = typeUnitSize(type);
  if (unit <= 1) {
    // UserComment UNICODE\0 uses UTF-16BE in MM TIFF and UTF-16LE in II TIFF.
    if (tag == kTagUserComment && out.size() >= 10 && out.startsWith("UNICODE\0")) {
      for (qsizetype i = 8; i + 1 < out.size(); i += 2) {
        std::swap(out[i], out[i + 1]);
      }
    }
    return out;
  }
  if (type == kTypeRational || type == kTypeSRational) {
    // Two 32-bit values per rational
    for (quint32 i = 0; i < count * 2; ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 4;
      if (off + 4 <= out.size()) {
        std::swap(out[off], out[off + 3]);
        std::swap(out[off + 1], out[off + 2]);
      }
    }
    return out;
  }
  for (quint32 i = 0; i < count; ++i) {
    const qsizetype off = static_cast<qsizetype>(i) * unit;
    if (off + unit > out.size())
      break;
    for (int k = 0; k < unit / 2; ++k) {
      std::swap(out[off + k], out[off + unit - 1 - k]);
    }
  }
  return out;
}

void appendU16(QByteArray &out, quint16 v, bool be) {
  if (be) {
    out.append(static_cast<char>((static_cast<quint32>(v) >> 8u) & 0xFFu));
    out.append(static_cast<char>(static_cast<quint32>(v) & 0xFFu));
  } else {
    appendU16LE(out, v);
  }
}

void appendU32(QByteArray &out, quint32 v, bool be) {
  if (be)
    appendU32BE(out, v);
  else
    appendU32LE(out, v);
}

void writeU16At(QByteArray &out, qsizetype off, quint16 v, bool be) {
  if (off < 0 || off + 2 > out.size())
    return;
  const quint32 uv = static_cast<quint32>(v);
  if (be) {
    out[off] = static_cast<char>((uv >> 8u) & 0xFFu);
    out[off + 1] = static_cast<char>(uv & 0xFFu);
  } else {
    out[off] = static_cast<char>(uv & 0xFFu);
    out[off + 1] = static_cast<char>((uv >> 8u) & 0xFFu);
  }
}

} // namespace

bool parseIfdBlock(const QByteArray &tiff, quint32 offset, bool be, QSet<quint32> &visited, QVector<ExifEntry> &outEntries,
                   quint32 &outNextIfd, QMap<quint16, quint32> *outValueOffsets) {
  outEntries.clear();
  outNextIfd = 0;
  if (offset == 0 || offset >= static_cast<quint32>(tiff.size()) || visited.contains(offset))
    return false;
  visited.insert(offset);

  quint16 count = 0;
  if (!readU16(tiff, offset, be, count))
    return false;
  if (count > 2048)
    return false;

  const qsizetype entriesStart = static_cast<qsizetype>(offset) + 2;
  const qsizetype entriesEnd = entriesStart + static_cast<qsizetype>(count) * 12;
  if (entriesEnd > tiff.size())
    return false;

  for (quint16 i = 0; i < count; ++i) {
    const qsizetype pos = entriesStart + static_cast<qsizetype>(i) * 12;
    quint16 tag = 0, type = 0;
    quint32 valCount = 0;
    readU16(tiff, pos, be, tag);
    readU16(tiff, pos + 2, be, type);
    readU32(tiff, pos + 4, be, valCount);

    const int unit = typeUnitSize(type);
    if (unit <= 0)
      continue;
    const quint64 totalBytes = static_cast<quint64>(valCount) * static_cast<quint64>(unit);
    if (totalBytes > 4ULL * 1024 * 1024)
      continue;

    QByteArray raw;
    if (totalBytes <= 4) {
      raw = tiff.mid(pos + 8, static_cast<qsizetype>(totalBytes));
    } else {
      quint32 valOffset = 0;
      readU32(tiff, pos + 8, be, valOffset);
      if (static_cast<quint64>(valOffset) + totalBytes > static_cast<quint64>(tiff.size()))
        continue;
      raw = tiff.mid(static_cast<qsizetype>(valOffset), static_cast<qsizetype>(totalBytes));
      if (outValueOffsets)
        outValueOffsets->insert(tag, valOffset);
    }

    ExifEntry entry;
    entry.tag = tag;
    entry.type = type;
    entry.count = valCount;
    entry.data = swapEndianPayload(tag, type, valCount, raw, be);
    outEntries.append(std::move(entry));
  }

  if (entriesEnd + 4 <= tiff.size())
    readU32(tiff, entriesEnd, be, outNextIfd);
  return true;
}

namespace {

// Optional reserved slot for MakerNote (0x927C) so camera MakerNotes whose
// internal offsets are relative to the outer TIFF header stay at their exact
// original byte offset after editing.
struct PinnedMakerNoteSlot {
  bool active = false;
  bool written = false;
  quint32 offset = 0;
  QByteArray payload;

  void flushIfReached(QByteArray &out, qsizetype nextWriteBytes) {
    if (!active || written)
      return;
    const qsizetype alignedPos = (out.size() % 2 != 0) ? (out.size() + 1) : out.size();
    const qsizetype slotStart = static_cast<qsizetype>(offset);
    const qsizetype slotEnd = slotStart + payload.size();
    if (alignedPos < slotEnd && alignedPos + nextWriteBytes > slotStart) {
      if (out.size() < slotStart)
        out.append(QByteArray(slotStart - out.size(), '\0'));
      out.append(payload);
      written = true;
    }
  }

  void flushAtEnd(QByteArray &out) {
    if (!active || written)
      return;
    const qsizetype slotStart = static_cast<qsizetype>(offset);
    if (out.size() <= slotStart) {
      if (out.size() < slotStart)
        out.append(QByteArray(slotStart - out.size(), '\0'));
      out.append(payload);
      written = true;
    }
  }
};

// Write one IFD block sequentially into `out`, returning the start offset of
// its directory header and patching internal pointers if provided.
struct IfdWriteResult {
  quint32 offset = 0;
  qsizetype nextIfdFieldOffset = -1;
};

IfdWriteResult writeIfdSorted(QByteArray &out, QVector<ExifEntry> entries, bool be,
                              PinnedMakerNoteSlot *pinnedMakerNote = nullptr,
                              const QMap<quint16, qsizetype *> *pointerOffsetsOut = nullptr) {
  std::sort(entries.begin(), entries.end(), [](const ExifEntry &a, const ExifEntry &b) { return a.tag < b.tag; });
  const qsizetype dirTotalBytes = 2 + static_cast<qsizetype>(entries.size()) * 12 + 4;
  if (pinnedMakerNote)
    pinnedMakerNote->flushIfReached(out, dirTotalBytes);
  // Align start on 2-byte boundary
  if (out.size() % 2 != 0)
    out.append('\0');

  IfdWriteResult res;
  res.offset = static_cast<quint32>(out.size());
  appendU16(out, static_cast<quint16>(entries.size()), be);

  const qsizetype dirStart = out.size();
  // Reserve 12 bytes per entry + 4 bytes for nextIfd
  out.append(QByteArray(entries.size() * 12 + 4, '\0'));
  res.nextIfdFieldOffset = dirStart + entries.size() * 12;

  for (int i = 0; i < entries.size(); ++i) {
    const ExifEntry &e = entries[i];
    const qsizetype recPos = dirStart + i * 12;
    const int unit = typeUnitSize(e.type);
    const quint32 expectedLen = static_cast<quint32>(unit) * e.count;
    QByteArray payload = swapEndianPayload(e.tag, e.type, e.count, e.data, be);
    if (static_cast<quint32>(payload.size()) < expectedLen)
      payload.append(QByteArray(expectedLen - payload.size(), '\0'));
    else if (static_cast<quint32>(payload.size()) > expectedLen && expectedLen > 0)
      payload.truncate(expectedLen);

    writeU16At(out, recPos + 0, e.tag, be);
    writeU16At(out, recPos + 2, e.type, be);
    writeU32At(out, recPos + 4, e.count, be);

    if (pointerOffsetsOut && pointerOffsetsOut->contains(e.tag)) {
      *pointerOffsetsOut->value(e.tag) = recPos + 8;
    }

    if (payload.size() <= 4) {
      for (int k = 0; k < payload.size(); ++k)
        out[recPos + 8 + k] = payload.at(k);
    } else if (e.tag == kTagMakerNote && pinnedMakerNote && pinnedMakerNote->active) {
      writeU32At(out, recPos + 8, pinnedMakerNote->offset, be);
    } else {
      if (pinnedMakerNote)
        pinnedMakerNote->flushIfReached(out, payload.size());
      if (out.size() % 2 != 0)
        out.append('\0');
      const quint32 valOff = static_cast<quint32>(out.size());
      writeU32At(out, recPos + 8, valOff, be);
      out.append(payload);
    }
  }
  return res;
}

QByteArray serializeInternal(ExifDocument doc, bool includeIfd1, bool includeMakerNote, bool pinMakerNote) {
  if (!includeIfd1) {
    doc.ifd1.clear();
    doc.thumbnailBytes.clear();
  }
  if (!includeMakerNote) {
    removeEntry(doc.exifIfd, kTagMakerNote);
  }

  // Strip stale pointer tags; we recompute exact pointers below.
  removeEntry(doc.ifd0, kTagExifIfdPointer);
  removeEntry(doc.ifd0, kTagGpsIfdPointer);
  removeEntry(doc.exifIfd, kTagInteropIfdPointer);

  if (doc.isEmpty())
    return {};

  if (!doc.interopIfd.isEmpty()) {
    setOrReplaceEntry(doc.exifIfd, makeLongEntry(kTagInteropIfdPointer, 0));
  }
  if (!doc.exifIfd.isEmpty()) {
    setOrReplaceEntry(doc.ifd0, makeLongEntry(kTagExifIfdPointer, 0));
  }
  if (!doc.gpsIfd.isEmpty()) {
    setOrReplaceEntry(doc.ifd0, makeLongEntry(kTagGpsIfdPointer, 0));
  }

  const bool be = doc.sourceBigEndian;
  PinnedMakerNoteSlot pinnedSlot;
  if (pinMakerNote && includeMakerNote && doc.makerNoteOffset >= 8) {
    if (const ExifEntry *mn = findEntry(doc.exifIfd, kTagMakerNote)) {
      const int unit = typeUnitSize(mn->type);
      const quint32 expectedLen = static_cast<quint32>(unit) * mn->count;
      QByteArray mnPayload = mn->data;
      if (static_cast<quint32>(mnPayload.size()) < expectedLen)
        mnPayload.append(QByteArray(expectedLen - mnPayload.size(), '\0'));
      else if (static_cast<quint32>(mnPayload.size()) > expectedLen && expectedLen > 0)
        mnPayload.truncate(expectedLen);
      const qsizetype ifd0HeaderBytes = 2 + static_cast<qsizetype>(doc.ifd0.size()) * 12 + 4;
      if (mnPayload.size() > 4 && 8 + ifd0HeaderBytes <= static_cast<qsizetype>(doc.makerNoteOffset) &&
          static_cast<quint64>(doc.makerNoteOffset) + static_cast<quint64>(mnPayload.size()) <= 4ULL * 1024 * 1024) {
        pinnedSlot.active = true;
        pinnedSlot.offset = doc.makerNoteOffset;
        pinnedSlot.payload = std::move(mnPayload);
      }
    }
  }

  QByteArray out;
  out.append(be ? "MM" : "II", 2);
  appendU16(out, 42, be);
  appendU32(out, 8, be);

  qsizetype exifPtrPos = -1;
  qsizetype gpsPtrPos = -1;
  QMap<quint16, qsizetype *> ifd0Ptrs;
  ifd0Ptrs.insert(kTagExifIfdPointer, &exifPtrPos);
  ifd0Ptrs.insert(kTagGpsIfdPointer, &gpsPtrPos);

  const IfdWriteResult ifd0Res = writeIfdSorted(out, doc.ifd0, be, &pinnedSlot, &ifd0Ptrs);

  if (!doc.exifIfd.isEmpty()) {
    qsizetype interopPtrPos = -1;
    QMap<quint16, qsizetype *> exifPtrs;
    exifPtrs.insert(kTagInteropIfdPointer, &interopPtrPos);
    const IfdWriteResult exifRes = writeIfdSorted(out, doc.exifIfd, be, &pinnedSlot, &exifPtrs);
    if (exifPtrPos >= 0)
      writeU32At(out, exifPtrPos, exifRes.offset, be);

    if (!doc.interopIfd.isEmpty()) {
      const IfdWriteResult interopRes = writeIfdSorted(out, doc.interopIfd, be, &pinnedSlot);
      if (interopPtrPos >= 0)
        writeU32At(out, interopPtrPos, interopRes.offset, be);
    }
  }

  if (!doc.gpsIfd.isEmpty()) {
    const IfdWriteResult gpsRes = writeIfdSorted(out, doc.gpsIfd, be, &pinnedSlot);
    if (gpsPtrPos >= 0)
      writeU32At(out, gpsPtrPos, gpsRes.offset, be);
  }

  if (!doc.ifd1.isEmpty()) {
    QVector<ExifEntry> ifd1 = doc.ifd1;
    qsizetype thumbPtrPos = -1;
    if (!doc.thumbnailBytes.isEmpty()) {
      setOrReplaceEntry(ifd1, makeLongEntry(kTagJpegInterchangeFormat, 0));
      setOrReplaceEntry(ifd1, makeLongEntry(kTagJpegInterchangeLen, static_cast<quint32>(doc.thumbnailBytes.size())));
    } else {
      removeEntry(ifd1, kTagJpegInterchangeFormat);
      removeEntry(ifd1, kTagJpegInterchangeLen);
    }
    QMap<quint16, qsizetype *> ifd1Ptrs;
    ifd1Ptrs.insert(kTagJpegInterchangeFormat, &thumbPtrPos);
    const IfdWriteResult ifd1Res = writeIfdSorted(out, ifd1, be, &pinnedSlot, &ifd1Ptrs);
    writeU32At(out, ifd0Res.nextIfdFieldOffset, ifd1Res.offset, be);
    if (thumbPtrPos >= 0 && !doc.thumbnailBytes.isEmpty()) {
      pinnedSlot.flushIfReached(out, doc.thumbnailBytes.size());
      if (out.size() % 2 != 0)
        out.append('\0');
      const quint32 thumbOff = static_cast<quint32>(out.size());
      writeU32At(out, thumbPtrPos, thumbOff, be);
      out.append(doc.thumbnailBytes);
    }
  }

  pinnedSlot.flushAtEnd(out);
  return out;
}

} // namespace

bool parseTiffExif(const QByteArray &tiffBytes, ExifDocument &outDoc, bool stripImageLayoutTags) {
  outDoc.clear();
  if (tiffBytes.size() < 8)
    return false;

  bool be = false;
  if (tiffBytes[0] == 'I' && tiffBytes[1] == 'I')
    be = false;
  else if (tiffBytes[0] == 'M' && tiffBytes[1] == 'M')
    be = true;
  else
    return false;

  quint16 magic = 0;
  quint32 ifd0Offset = 0;
  if (!readU16(tiffBytes, 2, be, magic) || magic != 42 || !readU32(tiffBytes, 4, be, ifd0Offset))
    return false;

  outDoc.sourceBigEndian = be;

  QSet<quint32> visited;
  quint32 ifd1Offset = 0;
  if (!parseIfdBlock(tiffBytes, ifd0Offset, be, visited, outDoc.ifd0, ifd1Offset))
    return false;

  if (const ExifEntry *exifPtr = findEntry(outDoc.ifd0, kTagExifIfdPointer)) {
    if (exifPtr->data.size() >= 4) {
      quint32 dummy = 0;
      QMap<quint16, quint32> exifOffsets;
      parseIfdBlock(tiffBytes, readU32LE(exifPtr->data), be, visited, outDoc.exifIfd, dummy, &exifOffsets);
      outDoc.makerNoteOffset = exifOffsets.value(kTagMakerNote, 0);
    }
  }
  if (const ExifEntry *gpsPtr = findEntry(outDoc.ifd0, kTagGpsIfdPointer)) {
    if (gpsPtr->data.size() >= 4) {
      quint32 dummy = 0;
      parseIfdBlock(tiffBytes, readU32LE(gpsPtr->data), be, visited, outDoc.gpsIfd, dummy);
    }
  }
  if (const ExifEntry *interopPtr = findEntry(outDoc.exifIfd, kTagInteropIfdPointer)) {
    if (interopPtr->data.size() >= 4) {
      quint32 dummy = 0;
      parseIfdBlock(tiffBytes, readU32LE(interopPtr->data), be, visited, outDoc.interopIfd, dummy);
    }
  }
  if (ifd1Offset > 0) {
    quint32 dummy = 0;
    QVector<ExifEntry> candIfd1;
    if (parseIfdBlock(tiffBytes, ifd1Offset, be, visited, candIfd1, dummy)) {
      const ExifEntry *thumbOff = findEntry(candIfd1, kTagJpegInterchangeFormat);
      const ExifEntry *thumbLen = findEntry(candIfd1, kTagJpegInterchangeLen);
      const bool hasThumb = thumbOff && thumbLen && thumbOff->data.size() >= 4 && thumbLen->data.size() >= 4;
      if (!stripImageLayoutTags || hasThumb) {
        outDoc.ifd1 = std::move(candIfd1);
        if (hasThumb) {
          const quint32 off = readU32LE(thumbOff->data);
          const quint32 len = readU32LE(thumbLen->data);
          if (len > 0 && len < 256 * 1024 &&
              static_cast<quint64>(off) + len <= static_cast<quint64>(tiffBytes.size())) {
            outDoc.thumbnailBytes = tiffBytes.mid(static_cast<qsizetype>(off), static_cast<qsizetype>(len));
          }
        }
      }
    }
  }

  if (stripImageLayoutTags) {
    outDoc.ifd0.erase(
        std::remove_if(outDoc.ifd0.begin(), outDoc.ifd0.end(),
                       [](const ExifEntry &e) { return isImageLayoutTag(e.tag); }),
        outDoc.ifd0.end());
  }
  return true;
}

QByteArray serializeTiffExif(const ExifDocument &doc, int maxBytes) {
  QByteArray res = serializeInternal(doc, true, true, true);
  if (maxBytes > 0 && res.size() > maxBytes)
    res = serializeInternal(doc, false, true, true);
  if (maxBytes > 0 && res.size() > maxBytes)
    res = serializeInternal(doc, false, true, false);
  if (maxBytes > 0 && res.size() > maxBytes)
    res = serializeInternal(doc, false, false, false);
  return res;
}

} // namespace image_detail
} // namespace FFChan
