#include "core/Localization.h"
#include "services/image/ImageExifIsobmffInternal.h"

#include <QMap>
#include <QSet>

#include <algorithm>
#include <limits>
#include <utility>

namespace FFChan {
namespace image_detail {

namespace {

void appendU16BE(QByteArray &out, quint16 v) {
  out.append(static_cast<char>((static_cast<quint32>(v) >> 8u) & 0xFFu));
  out.append(static_cast<char>(static_cast<quint32>(v) & 0xFFu));
}

void appendU64BE(QByteArray &out, quint64 v) {
  appendU32BE(out, static_cast<quint32>((v >> 32u) & 0xFFFFFFFFULL));
  appendU32BE(out, static_cast<quint32>(v & 0xFFFFFFFFULL));
}

void appendVarUintBE(QByteArray &out, int sizeBytes, quint64 v) {
  if (sizeBytes == 4) {
    appendU32BE(out, static_cast<quint32>(v & 0xFFFFFFFFULL));
  } else if (sizeBytes == 8) {
    appendU64BE(out, v);
  }
}

QByteArray makeIsoBox(const char type[4], const QByteArray &payload) {
  QByteArray out;
  out.reserve(8 + payload.size());
  appendU32BE(out, static_cast<quint32>(8 + payload.size()));
  out.append(type, 4);
  out.append(payload);
  return out;
}

QByteArray makeIsoFullBox(const char type[4], quint8 version, quint32 flags, const QByteArray &payload) {
  QByteArray full;
  full.reserve(4 + payload.size());
  appendU32BE(full, (static_cast<quint32>(version) << 24u) | (flags & 0x00FFFFFFu));
  full.append(payload);
  return makeIsoBox(type, full);
}

QByteArray serializeIlocBox(quint8 ver, int offsetSize, int lengthSize, int baseOffsetSize, int indexSize,
                            const QVector<IlocItemRec> &items) {
  QByteArray p;
  const unsigned uOff = static_cast<unsigned>(offsetSize) & 0x0Fu;
  const unsigned uLen = static_cast<unsigned>(lengthSize) & 0x0Fu;
  const unsigned uBase = static_cast<unsigned>(baseOffsetSize) & 0x0Fu;
  const unsigned uIdx = static_cast<unsigned>(ver >= 1 ? indexSize : 0) & 0x0Fu;
  p.append(static_cast<char>((uOff << 4u) | uLen));
  p.append(static_cast<char>((uBase << 4u) | uIdx));
  if (ver < 2)
    appendU16BE(p, static_cast<quint16>(items.size()));
  else
    appendU32BE(p, static_cast<quint32>(items.size()));

  for (const IlocItemRec &rec : items) {
    if (ver < 2)
      appendU16BE(p, static_cast<quint16>(rec.itemId));
    else
      appendU32BE(p, rec.itemId);
    if (ver >= 1)
      appendU16BE(p, rec.constructionMethod);
    appendU16BE(p, rec.dataRefIdx);
    appendVarUintBE(p, baseOffsetSize, rec.baseOffset);
    appendU16BE(p, static_cast<quint16>(rec.extents.size()));
    for (const IlocExtentRec &ext : rec.extents) {
      if (ver >= 1 && indexSize > 0)
        appendVarUintBE(p, indexSize, ext.index);
      appendVarUintBE(p, offsetSize, ext.offset);
      appendVarUintBE(p, lengthSize, ext.length);
    }
  }
  return makeIsoFullBox("iloc", ver, 0, p);
}

QByteArray makeInfeExifBox(quint32 itemId) {
  QByteArray p;
  if (itemId <= 65535) {
    appendU16BE(p, static_cast<quint16>(itemId));
    appendU16BE(p, 0); // item_protection_index
    p.append("Exif", 4);
    p.append('\0');
    return makeIsoFullBox("infe", 2, 0, p);
  }
  appendU32BE(p, itemId);
  appendU16BE(p, 0);
  p.append("Exif", 4);
  p.append('\0');
  return makeIsoFullBox("infe", 3, 0, p);
}

QByteArray makeCdscRefBox(quint8 irefVer, quint32 fromId, quint32 toId) {
  QByteArray p;
  if (irefVer == 0) {
    appendU16BE(p, static_cast<quint16>(fromId));
    appendU16BE(p, 1);
    appendU16BE(p, static_cast<quint16>(toId));
  } else {
    appendU32BE(p, fromId);
    appendU16BE(p, 1);
    appendU32BE(p, toId);
  }
  return makeIsoBox("cdsc", p);
}

} // namespace

bool injectIsobmffExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                       bool stripAllMetadata, QByteArray &out, QString *outError) {
  Q_UNUSED(aux);
  out.clear();
  if (src.size() < 12 || src.mid(4, 4) != "ftyp") {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 HEIC 文件头"));
    return false;
  }

  bool hasMeta = false;
  IsoBox metaBox;
  bool hasMdat = false;
  IsoBox mdatBox;
  bool hasMoov = false;
  IsoBox moovBox;

  qsizetype pos = 0;
  while (pos + 8 <= src.size()) {
    IsoBox box;
    if (!readIsoBox(src, pos, src.size(), box) || box.end <= pos) {
      if (outError)
        *outError = localizeText(QStringLiteral("HEIC 容器结构损坏"));
      return false;
    }
    if (box.type == "meta" && !hasMeta) {
      metaBox = box;
      hasMeta = true;
    } else if (box.type == "mdat") {
      mdatBox = box;
      hasMdat = true;
    } else if (box.type == "moov" && !hasMoov) {
      moovBox = box;
      hasMoov = true;
    }
    pos = box.end;
  }

  if (!hasMeta || metaBox.payloadSize() < 12) {
    if (outError)
      *outError = localizeText(QStringLiteral("未找到 HEIC meta 元数据容器"));
    return false;
  }

  const qsizetype metaChildStart = metaBox.payloadStart() + 4;
  IsoBox probe;
  if (metaChildStart > metaBox.end || !readIsoBox(src, metaChildStart, metaBox.end, probe) ||
      !isKnownIsoMetaChildBox(probe.type)) {
    if (outError)
      *outError = localizeText(QStringLiteral("不支持非标准格式的 HEIC meta 容器"));
    return false;
  }

  QVector<IsoBox> metaChildren;
  IsoBox pitmBox, iinfBox, irefBox, ilocBox;
  bool hasPitm = false, hasIinf = false, hasIref = false, hasIloc = false;
  qsizetype cp = metaChildStart;
  while (cp + 8 <= metaBox.end) {
    IsoBox child;
    if (!readIsoBox(src, cp, metaBox.end, child) || child.end <= cp) {
      if (outError)
        *outError = localizeText(QStringLiteral("HEIC meta 子容器损坏"));
      return false;
    }
    metaChildren.append(child);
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
    }
    cp = child.end;
  }

  if (!hasIinf || !hasIloc) {
    if (outError)
      *outError = localizeText(QStringLiteral("HEIC 缺少必要的索引结构（iinf/iloc）"));
    return false;
  }

  quint32 primaryItemId = 1;
  if (hasPitm && pitmBox.payloadSize() >= 6) {
    const qsizetype p = pitmBox.payloadStart();
    if (static_cast<quint8>(src[p]) == 0) {
      quint16 id16 = 0;
      if (readU16(src, p + 4, true, id16))
        primaryItemId = id16;
    } else if (pitmBox.payloadSize() >= 8) {
      readU32(src, p + 4, true, primaryItemId);
    }
  }

  // Parse iinf entries
  if (iinfBox.payloadSize() < 6) {
    if (outError)
      *outError = localizeText(QStringLiteral("HEIC iinf 结构无效"));
    return false;
  }
  QVector<QByteArray> keptInfeBoxes;
  QSet<quint32> removedItemIds;
  QVector<quint32> oldExifIds;
  quint32 maxItemId = 0;
  quint8 iinfVer = static_cast<quint8>(src[iinfBox.payloadStart()]);
  {
    qsizetype p = iinfBox.payloadStart() + 4;
    quint32 count = 0;
    if (iinfVer == 0) {
      quint16 c16 = 0;
      if (!readU16(src, p, true, c16))
        return false;
      count = c16;
      p += 2;
    } else {
      if (!readU32(src, p, true, count))
        return false;
      p += 4;
    }
    for (quint32 i = 0; i < count && p + 8 <= iinfBox.end; ++i) {
      IsoBox infe;
      if (!readIsoBox(src, p, iinfBox.end, infe) || infe.end <= p)
        break;
      p = infe.end;
      bool drop = false;
      if (infe.type == "infe" && infe.payloadSize() >= 12) {
        const qsizetype ip = infe.payloadStart();
        const quint8 iv = static_cast<quint8>(src[ip]);
        quint32 itemId = 0;
        QByteArray itemType;
        QByteArray tail;
        if (iv == 2 && ip + 12 <= infe.end) {
          quint16 id16 = 0;
          readU16(src, ip + 4, true, id16);
          itemId = id16;
          itemType = src.mid(ip + 8, 4);
          tail = src.mid(ip + 12, infe.end - (ip + 12));
        } else if (iv == 3 && ip + 14 <= infe.end) {
          readU32(src, ip + 4, true, itemId);
          itemType = src.mid(ip + 10, 4);
          tail = src.mid(ip + 14, infe.end - (ip + 14));
        }
        maxItemId = std::max(maxItemId, itemId);
        if (itemType == "Exif") {
          oldExifIds.append(itemId);
          removedItemIds.insert(itemId);
          drop = true;
        } else if (stripAllMetadata && itemType == "mime" && tail.contains("application/rdf+xml")) {
          removedItemIds.insert(itemId);
          drop = true;
        }
      }
      if (!drop)
        keptInfeBoxes.append(src.mid(infe.start, infe.size()));
    }
  }

  // Parse iloc
  quint8 ilocVer = 0;
  int origOffsetSize = 4, origLengthSize = 4, origBaseSize = 0, origIndexSize = 0;
  QVector<IlocItemRec> ilocItems;
  if (!parseIsoIlocBox(src, ilocBox, ilocVer, origOffsetSize, origLengthSize, origBaseSize, origIndexSize, ilocItems)) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法解析 HEIC iloc 偏移表"));
    return false;
  }

  QVector<IlocItemRec> keptIlocItems;
  keptIlocItems.reserve(ilocItems.size());
  for (IlocItemRec rec : ilocItems) {
    if (removedItemIds.contains(rec.itemId))
      continue;
    if (rec.constructionMethod == 0 && rec.dataRefIdx == 0 && rec.baseOffset > 0) {
      for (IlocExtentRec &ext : rec.extents)
        ext.offset += rec.baseOffset;
      rec.baseOffset = 0;
    }
    keptIlocItems.append(std::move(rec));
  }

  const bool wantExif = !stripAllMetadata && !tiffBytes.isEmpty();
  const quint32 newExifId = wantExif ? (!oldExifIds.isEmpty() ? oldExifIds.first() : (maxItemId + 1)) : 0;

  if (wantExif) {
    keptInfeBoxes.append(makeInfeExifBox(newExifId));
    if (newExifId > 65535 && iinfVer == 0)
      iinfVer = 1;
  }

  QByteArray iinfPayload;
  if (iinfVer == 0)
    appendU16BE(iinfPayload, static_cast<quint16>(keptInfeBoxes.size()));
  else
    appendU32BE(iinfPayload, static_cast<quint32>(keptInfeBoxes.size()));
  for (const QByteArray &b : keptInfeBoxes)
    iinfPayload.append(b);
  const QByteArray newIinfBox = makeIsoFullBox("iinf", iinfVer, 0, iinfPayload);

  // Rebuild iref
  quint8 irefVer = (newExifId > 65535 || primaryItemId > 65535) ? 1 : 0;
  QByteArray irefPayload;
  if (hasIref && irefBox.payloadSize() >= 4) {
    const quint8 origIrefVer = static_cast<quint8>(src[irefBox.payloadStart()]);
    if (origIrefVer > irefVer)
      irefVer = origIrefVer;
    qsizetype rp = irefBox.payloadStart() + 4;
    while (rp + 8 <= irefBox.end) {
      IsoBox ref;
      if (!readIsoBox(src, rp, irefBox.end, ref) || ref.end <= rp)
        break;
      rp = ref.end;
      bool dropRef = false;
      if (ref.payloadSize() >= (origIrefVer == 0 ? 4 : 6)) {
        quint32 fromId = 0;
        if (origIrefVer == 0) {
          quint16 id16 = 0;
          readU16(src, ref.payloadStart(), true, id16);
          fromId = id16;
        } else {
          readU32(src, ref.payloadStart(), true, fromId);
        }
        if (removedItemIds.contains(fromId))
          dropRef = true;
      }
      if (!dropRef) {
        if (origIrefVer == irefVer) {
          irefPayload.append(src.constData() + ref.start, ref.size());
        } else {
          // Promote v0 (16-bit IDs) to v1 (32-bit IDs)
          qsizetype sp = ref.payloadStart();
          quint16 from16 = 0, cnt16 = 0;
          if (readU16(src, sp, true, from16) && readU16(src, sp + 2, true, cnt16)) {
            QByteArray up;
            appendU32BE(up, from16);
            appendU16BE(up, cnt16);
            sp += 4;
            for (quint16 k = 0; k < cnt16; ++k) {
              quint16 to16 = 0;
              if (readU16(src, sp, true, to16))
                appendU32BE(up, to16);
              sp += 2;
            }
            irefPayload.append(makeIsoBox(ref.type.constData(), up));
          }
        }
      }
    }
  }
  if (wantExif && primaryItemId != 0)
    irefPayload.append(makeCdscRefBox(irefVer, newExifId, primaryItemId));
  const QByteArray newIrefBox = irefPayload.isEmpty() ? QByteArray() : makeIsoFullBox("iref", irefVer, 0, irefPayload);

  QByteArray exifBlock;
  if (wantExif) {
    exifBlock.reserve(4 + tiffBytes.size());
    appendU32BE(exifBlock, 0);
    exifBlock.append(tiffBytes);
  }

  // Decide iloc version and fixed field widths (4 or 8 bytes) so Pass 1 and Pass 2 have identical size.
  quint8 newIlocVer = ilocVer;
  if (newExifId > 65535 && newIlocVer < 2)
    newIlocVer = 2;
  const quint64 estMaxSize = static_cast<quint64>(src.size()) + static_cast<quint64>(exifBlock.size()) + 4096ULL;
  const int newOffsetSize = (estMaxSize > std::numeric_limits<quint32>::max() || origOffsetSize == 8) ? 8 : 4;
  const int newLengthSize = (estMaxSize > std::numeric_limits<quint32>::max() || origLengthSize == 8) ? 8 : 4;
  const int newBaseSize = origBaseSize;
  const int newIndexSize = (newIlocVer >= 1) ? origIndexSize : 0;

  if (wantExif) {
    IlocItemRec exifRec;
    exifRec.itemId = newExifId;
    exifRec.constructionMethod = 0;
    exifRec.dataRefIdx = 0;
    exifRec.baseOffset = 0;
    IlocExtentRec ext;
    ext.index = 0;
    ext.offset = 0;
    ext.length = static_cast<quint64>(exifBlock.size());
    exifRec.extents.append(ext);
    keptIlocItems.append(std::move(exifRec));
  }

  auto assembleMeta = [&](const QByteArray &ilocBytes, qsizetype freePadBytes = 0) -> QByteArray {
    QByteArray body;
    bool wroteIref = false;
    for (const IsoBox &child : metaChildren) {
      if (child.type == "iinf") {
        body.append(newIinfBox);
      } else if (child.type == "iloc") {
        body.append(ilocBytes);
      } else if (child.type == "iref") {
        if (!newIrefBox.isEmpty())
          body.append(newIrefBox);
        wroteIref = true;
      } else if (child.type == "free" || child.type == "skip") {
        // Drop old free padding when compacting meta
      } else {
        body.append(src.constData() + child.start, child.size());
      }
    }
    if (!wroteIref && !newIrefBox.isEmpty())
      body.append(newIrefBox);
    if (freePadBytes >= 8)
      body.append(makeIsoBox("free", QByteArray(freePadBytes - 8, '\0')));
    return makeIsoFullBox("meta", 0, 0, body);
  };

  const QByteArray ilocProbe =
      serializeIlocBox(newIlocVer, newOffsetSize, newLengthSize, newBaseSize, newIndexSize, keptIlocItems);
  QByteArray metaProbe = assembleMeta(ilocProbe);
  qint64 delta = static_cast<qint64>(metaProbe.size()) - static_cast<qint64>(metaBox.size());

  const bool moovAfterMeta = hasMoov && moovBox.start >= metaBox.end;
  qsizetype freePad = 0;
  if (moovAfterMeta && delta != 0) {
    if (delta < 0 && (-delta) >= 8) {
      freePad = static_cast<qsizetype>(-delta);
      metaProbe = assembleMeta(ilocProbe, freePad);
      delta = static_cast<qint64>(metaProbe.size()) - static_cast<qint64>(metaBox.size());
    }
    if (delta != 0) {
      if (outError)
        *outError = localizeText(QStringLiteral("含内嵌视频轨的 HEIC 不支持扩容无损写入 EXIF"));
      return false;
    }
  }

  // Decide where exifBlock lives: append into mdat if mdat is after meta and at EOF (no trailing boxes).
  const bool appendIntoMdat =
      wantExif && hasMdat && mdatBox.start >= metaBox.end && mdatBox.end == src.size() && !mdatBox.sizeIs64 &&
      (static_cast<quint64>(mdatBox.size()) + static_cast<quint64>(exifBlock.size()) <=
       std::numeric_limits<quint32>::max());

  for (IlocItemRec &rec : keptIlocItems) {
    if (wantExif && rec.itemId == newExifId) {
      if (appendIntoMdat)
        rec.extents[0].offset = static_cast<quint64>(static_cast<qint64>(mdatBox.end) + delta);
      else
        rec.extents[0].offset = static_cast<quint64>(static_cast<qint64>(src.size()) + delta + 8);
      continue;
    }
    if (rec.constructionMethod == 0 && rec.dataRefIdx == 0) {
      for (IlocExtentRec &ext : rec.extents) {
        if (ext.offset >= static_cast<quint64>(metaBox.end))
          ext.offset = static_cast<quint64>(static_cast<qint64>(ext.offset) + delta);
      }
    }
  }

  const QByteArray ilocFinal =
      serializeIlocBox(newIlocVer, newOffsetSize, newLengthSize, newBaseSize, newIndexSize, keptIlocItems);
  const QByteArray metaFinal = assembleMeta(ilocFinal, freePad);
  if (metaFinal.size() != metaProbe.size()) {
    if (outError)
      *outError = localizeText(QStringLiteral("HEIC 元数据重排长度不一致"));
    return false;
  }

  out.reserve(src.size() + static_cast<qsizetype>(delta) + exifBlock.size() + 16);
  out.append(src.constData(), metaBox.start);
  out.append(metaFinal);
  if (appendIntoMdat) {
    out.append(src.constData() + metaBox.end, mdatBox.start - metaBox.end);
    const quint32 newMdatSize = static_cast<quint32>(mdatBox.size() + exifBlock.size());
    appendU32BE(out, newMdatSize);
    out.append("mdat", 4);
    out.append(src.constData() + mdatBox.payloadStart(), mdatBox.payloadSize());
    out.append(exifBlock);
  } else {
    out.append(src.constData() + metaBox.end, src.size() - metaBox.end);
    if (wantExif)
      out.append(makeIsoBox("mdat", exifBlock));
  }
  return true;
}

} // namespace image_detail
} // namespace FFChan
