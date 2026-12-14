#include "services/image/ImageExifInternal.h"
#include <QMap>
#include <QSet>
#include <algorithm>
#include <utility>

namespace FFChan {
namespace image_detail {

namespace {

bool readU64BE(const QByteArray &b, qsizetype off, quint64 &out) {
  if (off < 0 || off + 8 > b.size())
    return false;
  quint32 hi = 0, lo = 0;
  readU32(b, off, true, hi);
  readU32(b, off + 4, true, lo);
  out = (static_cast<quint64>(hi) << 32u) | static_cast<quint64>(lo);
  return true;
}

bool readVarUintBE(const QByteArray &b, qsizetype &pos, qsizetype end, int sizeBytes, quint64 &out) {
  if (sizeBytes == 0) {
    out = 0;
    return true;
  }
  if (sizeBytes < 0 || sizeBytes > 8 || pos < 0 || pos + sizeBytes > end)
    return false;
  quint64 v = 0;
  const auto *p = reinterpret_cast<const quint8 *>(b.constData() + pos);
  for (int i = 0; i < sizeBytes; ++i)
    v = (v << 8u) | static_cast<quint64>(p[i]);
  pos += sizeBytes;
  out = v;
  return true;
}

struct IsoBox {
  QByteArray type;
  qsizetype start = 0;
  qsizetype headerSize = 0;
  qsizetype end = 0;
  qsizetype payloadStart() const { return start + headerSize; }
  qsizetype payloadSize() const { return end - payloadStart(); }
};

bool readIsoBox(const QByteArray &data, qsizetype pos, qsizetype limit, IsoBox &out) {
  if (pos < 0 || pos + 8 > limit)
    return false;
  quint32 size32 = 0;
  readU32(data, pos, true, size32);
  out.type = data.mid(pos + 4, 4);
  out.start = pos;
  quint64 boxSize = size32;
  qsizetype hdr = 8;
  if (size32 == 1) {
    if (!readU64BE(data, pos + 8, boxSize))
      return false;
    hdr = 16;
  } else if (size32 == 0) {
    boxSize = static_cast<quint64>(limit - pos);
  }
  if (out.type == "uuid")
    hdr += 16;
  if (boxSize < static_cast<quint64>(hdr))
    return false;
  if (static_cast<quint64>(pos) + boxSize > static_cast<quint64>(limit))
    return false;
  out.headerSize = hdr;
  out.end = pos + static_cast<qsizetype>(boxSize);
  return true;
}

bool isKnownMetaChildBox(const QByteArray &type) {
  return type == "hdlr" || type == "pitm" || type == "iinf" || type == "iloc" || type == "iref" || type == "iprp" ||
         type == "idat" || type == "dinf" || type == "grpl" || type == "free" || type == "skip";
}

QByteArray extractIsobmffMetaExif(const QByteArray &data, const IsoBox &meta) {
  if (meta.payloadSize() < 12)
    return {};

  // ISO/IEC 14496-12 defines `meta` as a FullBox (4-byte version+flags before
  // child boxes). Detect non-FullBox QuickTime-style `meta` defensively.
  qsizetype childPos = meta.payloadStart();
  IsoBox probe;
  // Skip the FullBox header when children start after it, or when the payload
  // itself does not begin with a known child box.
  const bool hasFullBoxPrefix =
      childPos + 4 <= meta.end && readIsoBox(data, childPos + 4, meta.end, probe) && isKnownMetaChildBox(probe.type);
  if (hasFullBoxPrefix || !(readIsoBox(data, childPos, meta.end, probe) && isKnownMetaChildBox(probe.type)))
    childPos += 4;

  bool hasPitm = false, hasIinf = false, hasIref = false, hasIloc = false, hasIdat = false;
  IsoBox pitmBox, iinfBox, irefBox, ilocBox, idatBox;
  while (childPos + 8 <= meta.end) {
    IsoBox child;
    if (!readIsoBox(data, childPos, meta.end, child) || child.end <= childPos)
      break;
    if (child.type == "pitm" && !hasPitm) {
      pitmBox = child;
      hasPitm = true;
    } else if (child.type == "iinf" && !hasIinf) {
      iinfBox = child;
      hasIinf = true;
    } else if (child.type == "iref" && !hasIref) {
      irefBox = child;
      hasIref = true;
    } else if (child.type == "iloc" && !hasIloc) {
      ilocBox = child;
      hasIloc = true;
    } else if (child.type == "idat" && !hasIdat) {
      idatBox = child;
      hasIdat = true;
    }
    childPos = child.end;
  }

  if (!hasIinf || !hasIloc)
    return {};

  bool hasPrimary = false;
  quint32 primaryItemId = 0;
  if (hasPitm && pitmBox.payloadSize() >= 6) {
    const qsizetype p = pitmBox.payloadStart();
    const quint8 ver = static_cast<quint8>(data[p]);
    if (ver == 0) {
      quint16 id16 = 0;
      if (readU16(data, p + 4, true, id16)) {
        primaryItemId = id16;
        hasPrimary = true;
      }
    } else if (pitmBox.payloadSize() >= 8) {
      if (readU32(data, p + 4, true, primaryItemId))
        hasPrimary = true;
    }
  }

  QVector<quint32> exifItemIds;
  QSet<quint32> exifItemSet;
  if (iinfBox.payloadSize() >= 6) {
    qsizetype p = iinfBox.payloadStart();
    const quint8 ver = static_cast<quint8>(data[p]);
    p += 4;
    quint32 entryCount = 0;
    if (ver == 0) {
      quint16 c16 = 0;
      if (!readU16(data, p, true, c16))
        return {};
      entryCount = c16;
      p += 2;
    } else {
      if (!readU32(data, p, true, entryCount))
        return {};
      p += 4;
    }
    for (quint32 i = 0; i < entryCount && p + 8 <= iinfBox.end; ++i) {
      IsoBox infe;
      if (!readIsoBox(data, p, iinfBox.end, infe) || infe.end <= p)
        break;
      p = infe.end;
      if (infe.type != "infe" || infe.payloadSize() < 12)
        continue;
      const qsizetype ip = infe.payloadStart();
      const quint8 infeVer = static_cast<quint8>(data[ip]);
      if (infeVer == 2 && ip + 12 <= infe.end) {
        quint16 id16 = 0;
        readU16(data, ip + 4, true, id16);
        if (data.mid(ip + 8, 4) == "Exif" && !exifItemSet.contains(id16)) {
          exifItemIds.append(id16);
          exifItemSet.insert(id16);
        }
      } else if (infeVer == 3 && ip + 14 <= infe.end) {
        quint32 id32 = 0;
        readU32(data, ip + 4, true, id32);
        if (data.mid(ip + 10, 4) == "Exif" && !exifItemSet.contains(id32)) {
          exifItemIds.append(id32);
          exifItemSet.insert(id32);
        }
      }
    }
  }

  if (exifItemIds.isEmpty())
    return {};

  // Prioritize the Exif item that explicitly describes (`cdsc`) the primary image.
  if (hasIref && hasPrimary && exifItemIds.size() > 1 && irefBox.payloadSize() >= 4) {
    qsizetype p = irefBox.payloadStart();
    const quint8 ver = static_cast<quint8>(data[p]);
    p += 4;
    QSet<quint32> primaryExifIds;
    while (p + 8 <= irefBox.end) {
      IsoBox refBox;
      if (!readIsoBox(data, p, irefBox.end, refBox) || refBox.end <= p)
        break;
      p = refBox.end;
      if (refBox.type != "cdsc")
        continue;
      qsizetype rp = refBox.payloadStart();
      quint32 fromId = 0;
      if (ver == 0) {
        quint16 id16 = 0;
        if (!readU16(data, rp, true, id16))
          continue;
        fromId = id16;
        rp += 2;
      } else {
        if (!readU32(data, rp, true, fromId))
          continue;
        rp += 4;
      }
      quint16 refCount = 0;
      if (!readU16(data, rp, true, refCount))
        continue;
      rp += 2;
      for (quint16 k = 0; k < refCount; ++k) {
        quint32 toId = 0;
        if (ver == 0) {
          quint16 id16 = 0;
          if (!readU16(data, rp, true, id16))
            break;
          toId = id16;
          rp += 2;
        } else {
          if (!readU32(data, rp, true, toId))
            break;
          rp += 4;
        }
        if (toId == primaryItemId && exifItemSet.contains(fromId))
          primaryExifIds.insert(fromId);
      }
    }
    if (!primaryExifIds.isEmpty()) {
      QVector<quint32> ordered;
      ordered.reserve(exifItemIds.size());
      for (quint32 id : exifItemIds) {
        if (primaryExifIds.contains(id))
          ordered.append(id);
      }
      for (quint32 id : exifItemIds) {
        if (!primaryExifIds.contains(id))
          ordered.append(id);
      }
      exifItemIds = std::move(ordered);
    }
  }

  if (ilocBox.payloadSize() < 8)
    return {};
  qsizetype p = ilocBox.payloadStart();
  const quint8 ver = static_cast<quint8>(data[p]);
  p += 4;
  const quint8 b0 = static_cast<quint8>(data[p++]);
  const quint8 b1 = static_cast<quint8>(data[p++]);
  const int offsetSize = static_cast<int>((static_cast<quint32>(b0) >> 4u) & 0x0Fu);
  const int lengthSize = static_cast<int>(static_cast<quint32>(b0) & 0x0Fu);
  const int baseOffsetSize = static_cast<int>((static_cast<quint32>(b1) >> 4u) & 0x0Fu);
  const int indexSize =
      (ver == 1 || ver == 2) ? static_cast<int>(static_cast<quint32>(b1) & 0x0Fu) : 0;
  auto validFieldSize = [](int s) { return s == 0 || s == 4 || s == 8; };
  if (!validFieldSize(offsetSize) || !validFieldSize(lengthSize) || !validFieldSize(baseOffsetSize) ||
      !validFieldSize(indexSize))
    return {};

  quint32 itemCount = 0;
  if (ver < 2) {
    quint16 c16 = 0;
    if (!readU16(data, p, true, c16))
      return {};
    itemCount = c16;
    p += 2;
  } else if (ver == 2) {
    if (!readU32(data, p, true, itemCount))
      return {};
    p += 4;
  } else {
    return {};
  }

  QMap<quint32, QByteArray> payloads;
  for (quint32 i = 0; i < itemCount && p < ilocBox.end; ++i) {
    quint32 itemId = 0;
    if (ver < 2) {
      quint16 id16 = 0;
      if (!readU16(data, p, true, id16))
        break;
      itemId = id16;
      p += 2;
    } else {
      if (!readU32(data, p, true, itemId))
        break;
      p += 4;
    }

    quint16 constructionMethod = 0;
    if (ver == 1 || ver == 2) {
      quint16 cmRaw = 0;
      if (!readU16(data, p, true, cmRaw))
        break;
      constructionMethod = cmRaw & 0x000Fu;
      p += 2;
    }

    quint16 dataRefIdx = 0;
    if (!readU16(data, p, true, dataRefIdx))
      break;
    p += 2;

    quint64 baseOffset = 0;
    if (!readVarUintBE(data, p, ilocBox.end, baseOffsetSize, baseOffset))
      break;

    quint16 extentCount = 0;
    if (!readU16(data, p, true, extentCount))
      break;
    p += 2;

    const bool want = exifItemSet.contains(itemId);
    QByteArray assembled;
    for (quint16 e = 0; e < extentCount; ++e) {
      quint64 extIndex = 0;
      if ((ver == 1 || ver == 2) && indexSize > 0) {
        if (!readVarUintBE(data, p, ilocBox.end, indexSize, extIndex))
          return {};
      }
      quint64 extOffset = 0, extLength = 0;
      if (!readVarUintBE(data, p, ilocBox.end, offsetSize, extOffset))
        return {};
      if (!readVarUintBE(data, p, ilocBox.end, lengthSize, extLength))
        return {};

      if (want && dataRefIdx == 0 && (constructionMethod == 0 || constructionMethod == 1)) {
        quint64 origin = 0;
        quint64 maxEnd = static_cast<quint64>(data.size());
        if (constructionMethod == 1) {
          if (!hasIdat)
            continue;
          origin = static_cast<quint64>(idatBox.payloadStart());
          maxEnd = static_cast<quint64>(idatBox.end);
        }
        if (baseOffset > maxEnd || extOffset > maxEnd || origin > maxEnd)
          continue;
        const quint64 absOff = origin + baseOffset + extOffset;
        if (absOff >= maxEnd)
          continue;
        if (extLength == 0 && lengthSize == 0)
          extLength = std::min<quint64>(maxEnd - absOff, 4ULL * 1024 * 1024);
        if (extLength <= maxEnd - absOff &&
            static_cast<quint64>(assembled.size()) + extLength <= 16ULL * 1024 * 1024) {
          assembled.append(data.constData() + static_cast<qsizetype>(absOff), static_cast<qsizetype>(extLength));
        }
      }
    }
    if (want && !assembled.isEmpty())
      payloads.insert(itemId, assembled);
  }

  for (quint32 id : exifItemIds) {
    if (!payloads.contains(id))
      continue;
    const QByteArray tiff = unwrapExifOffsetBlock(payloads.value(id));
    if (!tiff.isEmpty())
      return tiff;
  }
  return {};
}

} // namespace

QByteArray extractIsobmffExif(const QByteArray &data) {
  qsizetype pos = 0;
  const qsizetype limit = data.size();
  while (pos + 8 <= limit) {
    IsoBox box;
    if (!readIsoBox(data, pos, limit, box) || box.end <= pos)
      break;
    if (box.type == "meta") {
      const QByteArray tiff = extractIsobmffMetaExif(data, box);
      if (!tiff.isEmpty())
        return tiff;
    } else if (box.type == "Exif") {
      const QByteArray tiff = unwrapExifOffsetBlock(data.mid(box.payloadStart(), box.payloadSize()));
      if (!tiff.isEmpty())
        return tiff;
    }
    pos = box.end;
  }
  return {};
}

} // namespace image_detail
} // namespace FFChan
