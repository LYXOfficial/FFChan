#include "core/Localization.h"
#include "services/image/ImageExifInternal.h"
#include <QMap>
#include <QSet>
#include <algorithm>
#include <utility>

namespace FFChan {
namespace image_detail {

namespace {

QVector<quint32> readTiffUintArray(const ExifEntry &e) {
  QVector<quint32> vals;
  if (e.type == kTypeShort) {
    vals.reserve(static_cast<qsizetype>(e.count));
    for (quint32 i = 0; i < e.count; ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 2;
      if (off + 2 > e.data.size())
        break;
      vals.append(readU16LE(e.data, off));
    }
  } else if (e.type == kTypeLong || e.type == kTypeIfd) {
    vals.reserve(static_cast<qsizetype>(e.count));
    for (quint32 i = 0; i < e.count; ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 4;
      if (off + 4 > e.data.size())
        break;
      vals.append(readU32LE(e.data, off));
    }
  }
  return vals;
}

ExifEntry makeLongArrayEntry(quint16 tag, const QVector<quint32> &vals, quint16 type = kTypeLong) {
  ExifEntry e;
  e.tag = tag;
  e.type = type;
  e.count = static_cast<quint32>(vals.size());
  e.data.reserve(vals.size() * 4);
  for (quint32 v : vals)
    appendU32LE(e.data, v);
  return e;
}

} // namespace

bool injectTiffExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError) {
  if (src.size() < 8) {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 TIFF 文件头"));
    return false;
  }
  bool be = false;
  if (src[0] == 'I' && src[1] == 'I')
    be = false;
  else if (src[0] == 'M' && src[1] == 'M')
    be = true;
  else {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 TIFF 字节序标记"));
    return false;
  }
  quint16 magic = 0;
  quint32 firstIfdOff = 0;
  readU16(src, 2, be, magic);
  readU32(src, 4, be, firstIfdOff);
  if (magic != 42 || firstIfdOff == 0) {
    if (outError)
      *outError = localizeText(QStringLiteral("仅支持标准 32 位 TIFF 文件"));
    return false;
  }

  // Walk the full IFD chain of `src` so multi-page TIFFs and IFD1 thumbnails
  // are preserved while rebuilding a clean, compact file with zero stale bytes.
  struct RawTiffPage {
    QVector<ExifEntry> entries;
    bool isThumb = false;
  };
  QVector<RawTiffPage> srcPages;
  QSet<quint32> visited;
  quint32 curOff = firstIfdOff;
  while (curOff != 0 && srcPages.size() < 512) {
    QVector<ExifEntry> pageEntries;
    quint32 nextOff = 0;
    if (!parseIfdBlock(src, curOff, be, visited, pageEntries, nextOff))
      break;
    const bool hasStripsOrTiles =
        findEntry(pageEntries, kTagStripOffsets) != nullptr || findEntry(pageEntries, kTagTileOffsets) != nullptr;
    const bool hasJpegThumb = findEntry(pageEntries, kTagJpegInterchangeFormat) != nullptr;
    quint32 subfileType = 0;
    if (const ExifEntry *sf = findEntry(pageEntries, kTagNewSubfileType)) {
      const QVector<quint32> v = readTiffUintArray(*sf);
      if (!v.isEmpty())
        subfileType = v.first();
    }
    const bool isThumb = (srcPages.size() > 0) && (hasJpegThumb || ((subfileType & 1u) != 0 && !hasStripsOrTiles) ||
                                                   ((subfileType & 1u) != 0 && hasStripsOrTiles));
    srcPages.append({std::move(pageEntries), isThumb});
    curOff = nextOff;
  }
  if (srcPages.isEmpty()) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法解析原 TIFF 目录"));
    return false;
  }

  // Build Page 0 merged IFD + sub-IFDs
  ExifDocument merged;
  for (const ExifEntry &e : srcPages[0].entries) {
    if (isImageLayoutTag(e.tag) || e.tag == kTagIccProfile ||
        (!stripAllMetadata && (e.tag == kTagSubIfds || e.tag == kTagXmp || e.tag == kTagIptcNaa)))
      merged.ifd0.append(e);
  }

  if (!stripAllMetadata && !tiffBytes.isEmpty()) {
    ExifDocument newExif;
    if (parseTiffExif(tiffBytes, newExif, true)) {
      for (const ExifEntry &e : newExif.ifd0) {
        if (!isImageLayoutTag(e.tag) && e.tag != kTagSubIfds)
          setOrReplaceEntry(merged.ifd0, e);
      }
      merged.exifIfd = newExif.exifIfd;
      merged.gpsIfd = newExif.gpsIfd;
      merged.interopIfd = newExif.interopIfd;
    }
  }
  if (!stripAllMetadata) {
    if (!aux.iccProfile.isEmpty() && !findEntry(merged.ifd0, kTagIccProfile)) {
      ExifEntry e;
      e.tag = kTagIccProfile;
      e.type = kTypeUndefined;
      e.count = static_cast<quint32>(aux.iccProfile.size());
      e.data = aux.iccProfile;
      setOrReplaceEntry(merged.ifd0, e);
    }
    if (!aux.xmpPacket.isEmpty() && !findEntry(merged.ifd0, kTagXmp)) {
      ExifEntry e;
      e.tag = kTagXmp;
      e.type = kTypeByte;
      e.count = static_cast<quint32>(aux.xmpPacket.size());
      e.data = aux.xmpPacket;
      setOrReplaceEntry(merged.ifd0, e);
    }
    if (!aux.tiffIptc.isEmpty() || !aux.iptcApp13.isEmpty()) {
      const QByteArray iptcIim = !aux.tiffIptc.isEmpty() ? aux.tiffIptc : extractIptcIimFromApp13(aux.iptcApp13);
      if (!iptcIim.isEmpty() && !findEntry(merged.ifd0, kTagIptcNaa)) {
        ExifEntry e;
        e.tag = kTagIptcNaa;
        e.type = kTypeUndefined;
        e.count = static_cast<quint32>(iptcIim.size());
        e.data = iptcIim;
        setOrReplaceEntry(merged.ifd0, e);
      }
    }
  }

  // Helper to convert Little-Endian entry payload back to target byte order
  auto toTargetOrder = [be](const ExifEntry &e) -> QByteArray {
    if (!be || e.tag == kTagIptcNaa)
      return e.data;
    QByteArray d = e.data;
    const int unit = typeUnitSize(e.type);
    if (unit <= 1) {
      if (e.tag == kTagUserComment && d.size() >= 10 && d.startsWith("UNICODE\0")) {
        for (qsizetype i = 8; i + 1 < d.size(); i += 2)
          std::swap(d[i], d[i + 1]);
      }
      return d;
    }
    if (e.type == kTypeRational || e.type == kTypeSRational) {
      for (quint32 i = 0; i < e.count * 2; ++i) {
        const qsizetype off = static_cast<qsizetype>(i) * 4;
        if (off + 4 <= d.size()) {
          std::swap(d[off], d[off + 3]);
          std::swap(d[off + 1], d[off + 2]);
        }
      }
      return d;
    }
    for (quint32 i = 0; i < e.count; ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * unit;
      if (off + unit > d.size())
        break;
      for (int k = 0; k < unit / 2; ++k)
        std::swap(d[off + k], d[off + unit - 1 - k]);
    }
    return d;
  };

  auto appendU16Order = [be](QByteArray &buf, quint16 v) {
    if (be) {
      buf.append(static_cast<char>((static_cast<quint32>(v) >> 8u) & 0xFFu));
      buf.append(static_cast<char>(static_cast<quint32>(v) & 0xFFu));
    } else {
      appendU16LE(buf, v);
    }
  };

  auto writeIfdOrdered = [&](QByteArray &buf, QVector<ExifEntry> entries,
                             const QMap<quint16, qsizetype *> *ptrMap = nullptr,
                             qsizetype *nextIfdFieldOut = nullptr) -> quint32 {
    std::sort(entries.begin(), entries.end(), [](const ExifEntry &a, const ExifEntry &b) { return a.tag < b.tag; });
    if (buf.size() % 2 != 0)
      buf.append('\0');
    const quint32 startOff = static_cast<quint32>(buf.size());
    appendU16Order(buf, static_cast<quint16>(entries.size()));
    const qsizetype dirStart = buf.size();
    buf.append(QByteArray(entries.size() * 12 + 4, '\0'));
    if (nextIfdFieldOut)
      *nextIfdFieldOut = dirStart + entries.size() * 12;
    for (int i = 0; i < entries.size(); ++i) {
      const ExifEntry &e = entries[i];
      const qsizetype rec = dirStart + i * 12;
      const int unit = typeUnitSize(e.type);
      const quint32 expected = static_cast<quint32>(unit) * e.count;
      QByteArray payload = toTargetOrder(e);
      if (static_cast<quint32>(payload.size()) < expected)
        payload.append(QByteArray(expected - payload.size(), '\0'));
      else if (static_cast<quint32>(payload.size()) > expected && expected > 0)
        payload.truncate(expected);

      if (be) {
        buf[rec + 0] = static_cast<char>((static_cast<quint32>(e.tag) >> 8u) & 0xFFu);
        buf[rec + 1] = static_cast<char>(static_cast<quint32>(e.tag) & 0xFFu);
        buf[rec + 2] = static_cast<char>((static_cast<quint32>(e.type) >> 8u) & 0xFFu);
        buf[rec + 3] = static_cast<char>(static_cast<quint32>(e.type) & 0xFFu);
      } else {
        buf[rec + 0] = static_cast<char>(static_cast<quint32>(e.tag) & 0xFFu);
        buf[rec + 1] = static_cast<char>((static_cast<quint32>(e.tag) >> 8u) & 0xFFu);
        buf[rec + 2] = static_cast<char>(static_cast<quint32>(e.type) & 0xFFu);
        buf[rec + 3] = static_cast<char>((static_cast<quint32>(e.type) >> 8u) & 0xFFu);
      }
      writeU32At(buf, rec + 4, e.count, be);
      if (ptrMap && ptrMap->contains(e.tag))
        *ptrMap->value(e.tag) = rec + 8;

      if (payload.size() <= 4) {
        for (int k = 0; k < payload.size(); ++k)
          buf[rec + 8 + k] = payload.at(k);
      } else {
        if (buf.size() % 2 != 0)
          buf.append('\0');
        writeU32At(buf, rec + 8, static_cast<quint32>(buf.size()), be);
        buf.append(payload);
      }
    }
    return startOff;
  };

  // Copy pixel/thumbnail byte ranges referenced by an IFD into `out` and
  // rewrite its offset tags in place so zero bytes from `src` leak behind.
  auto relocateDataBlocks = [&](QVector<ExifEntry> &entries) -> bool {
    removeEntry(entries, kTagFreeOffsets);
    removeEntry(entries, kTagFreeByteCounts);

    auto relocatePairedArray = [&](quint16 offTag, quint16 cntTag) -> bool {
      const ExifEntry *offE = findEntry(entries, offTag);
      const ExifEntry *cntE = findEntry(entries, cntTag);
      if (!offE || !cntE)
        return true;
      const QVector<quint32> offs = readTiffUintArray(*offE);
      const QVector<quint32> cnts = readTiffUintArray(*cntE);
      if (offs.size() != cnts.size())
        return false;
      QVector<quint32> newOffs;
      newOffs.reserve(offs.size());
      for (qsizetype i = 0; i < offs.size(); ++i) {
        const quint64 sOff = offs[i];
        const quint64 sLen = cnts[i];
        if (sOff + sLen > static_cast<quint64>(src.size()))
          return false;
        if (out.size() % 2 != 0)
          out.append('\0');
        newOffs.append(static_cast<quint32>(out.size()));
        if (sLen > 0)
          out.append(src.constData() + static_cast<qsizetype>(sOff), static_cast<qsizetype>(sLen));
      }
      setOrReplaceEntry(entries, makeLongArrayEntry(offTag, newOffs, kTypeLong));
      return true;
    };

    if (!relocatePairedArray(kTagStripOffsets, kTagStripByteCounts))
      return false;
    if (!relocatePairedArray(kTagTileOffsets, kTagTileByteCounts))
      return false;
    if (!relocatePairedArray(kTagJpegInterchangeFormat, kTagJpegInterchangeLen))
      return false;
    return true;
  };

  // Recursively relocate & emit SubIFDs when preserved
  auto relocateSubIfds = [&](QVector<ExifEntry> &entries) {
    const ExifEntry *subE = findEntry(entries, kTagSubIfds);
    if (!subE)
      return;
    if (stripAllMetadata) {
      removeEntry(entries, kTagSubIfds);
      return;
    }
    const QVector<quint32> subOffs = readTiffUintArray(*subE);
    QVector<quint32> newSubOffs;
    QSet<quint32> subVisited = visited;
    for (quint32 so : subOffs) {
      QVector<ExifEntry> subEntries;
      quint32 dummyNext = 0;
      if (!parseIfdBlock(src, so, be, subVisited, subEntries, dummyNext))
        continue;
      removeEntry(subEntries, kTagSubIfds);
      removeEntry(subEntries, kTagExifIfdPointer);
      removeEntry(subEntries, kTagGpsIfdPointer);
      if (!relocateDataBlocks(subEntries))
        continue;
      newSubOffs.append(writeIfdOrdered(out, subEntries));
    }
    if (newSubOffs.isEmpty())
      removeEntry(entries, kTagSubIfds);
    else
      setOrReplaceEntry(entries, makeLongArrayEntry(kTagSubIfds, newSubOffs, kTypeLong));
  };

  // Fresh TIFF header in original byte order
  out.clear();
  out.reserve(src.size() + tiffBytes.size() + 256);
  if (be)
    out.append("MM\x00\x2A\x00\x00\x00\x00", 8);
  else
    out.append("II\x2A\x00\x00\x00\x00\x00", 8);

  // Page 0
  removeEntry(merged.ifd0, kTagExifIfdPointer);
  removeEntry(merged.ifd0, kTagGpsIfdPointer);
  removeEntry(merged.exifIfd, kTagInteropIfdPointer);
  if (!merged.interopIfd.isEmpty())
    setOrReplaceEntry(merged.exifIfd, makeLongEntry(kTagInteropIfdPointer, 0));
  if (!merged.exifIfd.isEmpty())
    setOrReplaceEntry(merged.ifd0, makeLongEntry(kTagExifIfdPointer, 0));
  if (!merged.gpsIfd.isEmpty())
    setOrReplaceEntry(merged.ifd0, makeLongEntry(kTagGpsIfdPointer, 0));

  if (!relocateDataBlocks(merged.ifd0)) {
    if (outError)
      *outError = localizeText(QStringLiteral("TIFF 图像数据偏移无效"));
    return false;
  }
  relocateSubIfds(merged.ifd0);

  qsizetype exifPtr = -1, gpsPtr = -1, prevNextIfdField = -1;
  QMap<quint16, qsizetype *> p0;
  p0.insert(kTagExifIfdPointer, &exifPtr);
  p0.insert(kTagGpsIfdPointer, &gpsPtr);
  const quint32 newIfd0Off = writeIfdOrdered(out, merged.ifd0, &p0, &prevNextIfdField);
  writeU32At(out, 4, newIfd0Off, be);

  if (!merged.exifIfd.isEmpty()) {
    qsizetype interopPtr = -1;
    QMap<quint16, qsizetype *> pe;
    pe.insert(kTagInteropIfdPointer, &interopPtr);
    const quint32 exifOff = writeIfdOrdered(out, merged.exifIfd, &pe);
    if (exifPtr >= 0)
      writeU32At(out, exifPtr, exifOff, be);
    if (!merged.interopIfd.isEmpty()) {
      const quint32 interopOff = writeIfdOrdered(out, merged.interopIfd);
      if (interopPtr >= 0)
        writeU32At(out, interopPtr, interopOff, be);
    }
  }
  if (!merged.gpsIfd.isEmpty()) {
    const quint32 gpsOff = writeIfdOrdered(out, merged.gpsIfd);
    if (gpsPtr >= 0)
      writeU32At(out, gpsPtr, gpsOff, be);
  }

  // Subsequent pages (multi-page TIFF pages & IFD1 thumbnails)
  for (qsizetype p = 1; p < srcPages.size(); ++p) {
    if (stripAllMetadata && srcPages[p].isThumb)
      continue;
    QVector<ExifEntry> pageEntries;
    if (stripAllMetadata) {
      for (const ExifEntry &e : srcPages[p].entries) {
        if (isImageLayoutTag(e.tag) || e.tag == kTagIccProfile)
          pageEntries.append(e);
      }
    } else {
      pageEntries = srcPages[p].entries;
      removeEntry(pageEntries, kTagExifIfdPointer);
      removeEntry(pageEntries, kTagGpsIfdPointer);
    }
    if (!relocateDataBlocks(pageEntries)) {
      if (outError)
        *outError = localizeText(QStringLiteral("TIFF 附加页数据偏移无效"));
      return false;
    }
    relocateSubIfds(pageEntries);
    qsizetype nextField = -1;
    const quint32 pageOff = writeIfdOrdered(out, pageEntries, nullptr, &nextField);
    if (prevNextIfdField >= 0)
      writeU32At(out, prevNextIfdField, pageOff, be);
    prevNextIfdField = nextField;
  }

  return true;
}

} // namespace image_detail
} // namespace FFChan
