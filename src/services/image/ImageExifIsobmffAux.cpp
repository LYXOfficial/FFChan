#include "services/image/ImageExifIsobmffInternal.h"

#include <QSet>

#include <utility>

namespace FFChan {
namespace image_detail {

bool readIsoU64BE(const QByteArray &b, qsizetype off, quint64 &out) {
  if (off < 0 || off + 8 > b.size())
    return false;
  quint32 hi = 0, lo = 0;
  readU32(b, off, true, hi);
  readU32(b, off + 4, true, lo);
  out = (static_cast<quint64>(hi) << 32u) | static_cast<quint64>(lo);
  return true;
}

bool readIsoVarUintBE(const QByteArray &b, qsizetype &pos, qsizetype end, int sizeBytes, quint64 &out) {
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

bool readIsoBox(const QByteArray &data, qsizetype pos, qsizetype limit, IsoBox &out) {
  if (pos < 0 || pos + 8 > limit)
    return false;
  quint32 size32 = 0;
  readU32(data, pos, true, size32);
  out.type = data.mid(pos + 4, 4);
  out.start = pos;
  quint64 boxSize = size32;
  qsizetype hdr = 8;
  out.sizeIs64 = (size32 == 1);
  if (size32 == 1) {
    if (!readIsoU64BE(data, pos + 8, boxSize))
      return false;
    hdr = 16;
  } else if (size32 == 0) {
    boxSize = static_cast<quint64>(limit - pos);
  }
  if (out.type == "uuid")
    hdr += 16;
  if (boxSize < static_cast<quint64>(hdr) || static_cast<quint64>(pos) + boxSize > static_cast<quint64>(limit))
    return false;
  out.headerSize = hdr;
  out.end = pos + static_cast<qsizetype>(boxSize);
  return true;
}

bool isKnownIsoMetaChildBox(const QByteArray &type) {
  return type == "hdlr" || type == "pitm" || type == "iinf" || type == "iloc" || type == "iref" || type == "iprp" ||
         type == "idat" || type == "dinf" || type == "grpl" || type == "free" || type == "skip";
}

bool parseIsoIlocBox(const QByteArray &data, const IsoBox &ilocBox, quint8 &outVer, int &outOffsetSize,
                     int &outLengthSize, int &outBaseOffsetSize, int &outIndexSize, QVector<IlocItemRec> &outItems) {
  outItems.clear();
  if (ilocBox.payloadSize() < 8)
    return false;
  qsizetype p = ilocBox.payloadStart();
  outVer = static_cast<quint8>(data[p]);
  p += 4;
  const quint8 b0 = static_cast<quint8>(data[p++]);
  const quint8 b1 = static_cast<quint8>(data[p++]);
  outOffsetSize = static_cast<int>((static_cast<quint32>(b0) >> 4u) & 0x0Fu);
  outLengthSize = static_cast<int>(static_cast<quint32>(b0) & 0x0Fu);
  outBaseOffsetSize = static_cast<int>((static_cast<quint32>(b1) >> 4u) & 0x0Fu);
  outIndexSize = (outVer == 1 || outVer == 2) ? static_cast<int>(static_cast<quint32>(b1) & 0x0Fu) : 0;
  auto validSize = [](int s) { return s == 0 || s == 4 || s == 8; };
  if (!validSize(outOffsetSize) || !validSize(outLengthSize) || !validSize(outBaseOffsetSize) ||
      !validSize(outIndexSize)) {
    return false;
  }

  quint32 itemCount = 0;
  if (outVer < 2) {
    quint16 c16 = 0;
    if (!readU16(data, p, true, c16))
      return false;
    itemCount = c16;
    p += 2;
  } else if (outVer == 2) {
    if (!readU32(data, p, true, itemCount))
      return false;
    p += 4;
  } else {
    return false;
  }

  for (quint32 i = 0; i < itemCount && p < ilocBox.end; ++i) {
    IlocItemRec rec;
    if (outVer < 2) {
      quint16 id16 = 0;
      if (!readU16(data, p, true, id16))
        return false;
      rec.itemId = id16;
      p += 2;
    } else {
      if (!readU32(data, p, true, rec.itemId))
        return false;
      p += 4;
    }
    if (outVer == 1 || outVer == 2) {
      quint16 cmRaw = 0;
      if (!readU16(data, p, true, cmRaw))
        return false;
      rec.constructionMethod = cmRaw & 0x000Fu;
      p += 2;
    }
    if (!readU16(data, p, true, rec.dataRefIdx))
      return false;
    p += 2;
    if (!readIsoVarUintBE(data, p, ilocBox.end, outBaseOffsetSize, rec.baseOffset))
      return false;
    quint16 extCount = 0;
    if (!readU16(data, p, true, extCount))
      return false;
    p += 2;
    rec.extents.reserve(extCount);
    for (quint16 e = 0; e < extCount; ++e) {
      IlocExtentRec ext;
      if ((outVer == 1 || outVer == 2) && outIndexSize > 0) {
        if (!readIsoVarUintBE(data, p, ilocBox.end, outIndexSize, ext.index))
          return false;
      }
      if (!readIsoVarUintBE(data, p, ilocBox.end, outOffsetSize, ext.offset))
        return false;
      if (!readIsoVarUintBE(data, p, ilocBox.end, outLengthSize, ext.length))
        return false;
      rec.extents.append(ext);
    }
    outItems.append(std::move(rec));
  }
  return true;
}

bool extractIsobmffAuxiliary(const QByteArray &data, AuxiliaryMetadata &outAux) {
  qsizetype pos = 0;
  const qsizetype limit = data.size();
  IsoBox metaBox;
  bool foundMeta = false;
  while (pos + 8 <= limit) {
    IsoBox box;
    if (!readIsoBox(data, pos, limit, box) || box.end <= pos)
      break;
    if (box.type == "meta") {
      metaBox = box;
      foundMeta = true;
      break;
    }
    pos = box.end;
  }
  if (!foundMeta || metaBox.payloadSize() < 12)
    return false;

  qsizetype childPos = metaBox.payloadStart();
  IsoBox probe;
  const bool hasFullBoxPrefix =
      childPos + 4 <= metaBox.end && readIsoBox(data, childPos + 4, metaBox.end, probe) &&
      isKnownIsoMetaChildBox(probe.type);
  if (hasFullBoxPrefix || !(readIsoBox(data, childPos, metaBox.end, probe) && isKnownIsoMetaChildBox(probe.type)))
    childPos += 4;

  IsoBox iprpBox, iinfBox, ilocBox, idatBox;
  bool hasIprp = false, hasIinf = false, hasIloc = false, hasIdat = false;
  while (childPos + 8 <= metaBox.end) {
    IsoBox child;
    if (!readIsoBox(data, childPos, metaBox.end, child) || child.end <= childPos)
      break;
    if (child.type == "iprp" && !hasIprp) {
      iprpBox = child;
      hasIprp = true;
    } else if (child.type == "iinf" && !hasIinf) {
      iinfBox = child;
      hasIinf = true;
    } else if (child.type == "iloc" && !hasIloc) {
      ilocBox = child;
      hasIloc = true;
    } else if (child.type == "idat" && !hasIdat) {
      idatBox = child;
      hasIdat = true;
    }
    childPos = child.end;
  }

  // ICC profile from iprp -> ipco -> colr ("prof" / "rICC")
  if (hasIprp && outAux.iccProfile.isEmpty()) {
    qsizetype ip = iprpBox.payloadStart();
    while (ip + 8 <= iprpBox.end) {
      IsoBox sub;
      if (!readIsoBox(data, ip, iprpBox.end, sub) || sub.end <= ip)
        break;
      if (sub.type == "ipco") {
        qsizetype cp = sub.payloadStart();
        while (cp + 8 <= sub.end) {
          IsoBox prop;
          if (!readIsoBox(data, cp, sub.end, prop) || prop.end <= cp)
            break;
          if (prop.type == "colr" && prop.payloadSize() > 4) {
            const QByteArray colourType = data.mid(prop.payloadStart(), 4);
            if (colourType == "prof" || colourType == "rICC") {
              outAux.iccProfile = data.mid(prop.payloadStart() + 4, prop.payloadSize() - 4);
              break;
            }
          }
          cp = prop.end;
        }
        break;
      }
      ip = sub.end;
    }
  }

  // XMP packet from iinf mime ("application/rdf+xml") + iloc
  if (hasIinf && hasIloc && outAux.xmpPacket.isEmpty() && iinfBox.payloadSize() >= 6) {
    QSet<quint32> xmpIds;
    qsizetype p = iinfBox.payloadStart();
    const quint8 ver = static_cast<quint8>(data[p]);
    p += 4;
    quint32 entryCount = 0;
    if (ver == 0) {
      quint16 c16 = 0;
      if (readU16(data, p, true, c16)) {
        entryCount = c16;
        p += 2;
      }
    } else if (readU32(data, p, true, entryCount)) {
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
      const quint8 iv = static_cast<quint8>(data[ip]);
      if (iv == 2 && ip + 12 <= infe.end) {
        quint16 id16 = 0;
        readU16(data, ip + 4, true, id16);
        if (data.mid(ip + 8, 4) == "mime" && infe.end > ip + 12) {
          const QByteArray rest = data.mid(ip + 12, infe.end - (ip + 12));
          if (rest.contains("application/rdf+xml"))
            xmpIds.insert(id16);
        }
      } else if (iv == 3 && ip + 14 <= infe.end) {
        quint32 id32 = 0;
        readU32(data, ip + 4, true, id32);
        if (data.mid(ip + 10, 4) == "mime" && infe.end > ip + 14) {
          const QByteArray rest = data.mid(ip + 14, infe.end - (ip + 14));
          if (rest.contains("application/rdf+xml"))
            xmpIds.insert(id32);
        }
      }
    }

    if (!xmpIds.isEmpty()) {
      quint8 iv = 0;
      int os = 0, ls = 0, bs = 0, is = 0;
      QVector<IlocItemRec> items;
      if (parseIsoIlocBox(data, ilocBox, iv, os, ls, bs, is, items)) {
        for (const IlocItemRec &it : items) {
          if (!xmpIds.contains(it.itemId) || it.dataRefIdx != 0 ||
              (it.constructionMethod != 0 && it.constructionMethod != 1)) {
            continue;
          }
          QByteArray assembled;
          for (const IlocExtentRec &ext : it.extents) {
            const quint64 origin = (it.constructionMethod == 1 && hasIdat) ? static_cast<quint64>(idatBox.payloadStart()) : 0;
            const quint64 maxEnd = (it.constructionMethod == 1 && hasIdat) ? static_cast<quint64>(idatBox.end)
                                                                         : static_cast<quint64>(data.size());
            if (it.baseOffset > maxEnd || ext.offset > maxEnd || origin > maxEnd)
              continue;
            const quint64 absOff = origin + it.baseOffset + ext.offset;
            if (absOff < maxEnd && ext.length <= maxEnd - absOff &&
                static_cast<quint64>(assembled.size()) + ext.length <= 8ULL * 1024 * 1024) {
              assembled.append(data.constData() + static_cast<qsizetype>(absOff), static_cast<qsizetype>(ext.length));
            }
          }
          if (!assembled.isEmpty()) {
            outAux.xmpPacket = std::move(assembled);
            break;
          }
        }
      }
    }
  }
  return !outAux.isEmpty();
}

} // namespace image_detail
} // namespace FFChan
