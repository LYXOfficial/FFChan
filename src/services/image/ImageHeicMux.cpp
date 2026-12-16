#include "services/image/ImageHeicMux.h"

#include <QList>
#include <QtGlobal>

#include <limits>

namespace FFChan {
namespace image_export_detail {

namespace {

void appendU16BE(QByteArray &out, quint16 v) {
  out.append(static_cast<char>((v >> 8u) & 0xFFu));
  out.append(static_cast<char>(v & 0xFFu));
}

void appendU32BE(QByteArray &out, quint32 v) {
  out.append(static_cast<char>((v >> 24u) & 0xFFu));
  out.append(static_cast<char>((v >> 16u) & 0xFFu));
  out.append(static_cast<char>((v >> 8u) & 0xFFu));
  out.append(static_cast<char>(v & 0xFFu));
}

void appendI32BE(QByteArray &out, qint32 v) { appendU32BE(out, static_cast<quint32>(v)); }

quint32 readU32BE(const QByteArray &b, qsizetype off) {
  const auto *p = reinterpret_cast<const quint8 *>(b.constData() + off);
  return (static_cast<quint32>(p[0]) << 24u) | (static_cast<quint32>(p[1]) << 16u) |
         (static_cast<quint32>(p[2]) << 8u) | static_cast<quint32>(p[3]);
}

quint64 readU64BE(const QByteArray &b, qsizetype off) {
  return (static_cast<quint64>(readU32BE(b, off)) << 32u) | static_cast<quint64>(readU32BE(b, off + 4));
}

QByteArray makeBox(const char type[4], const QByteArray &payload) {
  QByteArray out;
  out.reserve(8 + payload.size());
  appendU32BE(out, static_cast<quint32>(8 + payload.size()));
  out.append(type, 4);
  out.append(payload);
  return out;
}

QByteArray makeFullBox(const char type[4], quint8 version, quint32 flags, const QByteArray &payload) {
  QByteArray full;
  full.reserve(4 + payload.size());
  appendU32BE(full, (static_cast<quint32>(version) << 24u) | (flags & 0x00FFFFFFu));
  full.append(payload);
  return makeBox(type, full);
}

struct BoxSlice {
  qsizetype start = 0;
  qsizetype payloadStart = 0;
  qsizetype end = 0;
};

bool findIsoBox(const QByteArray &buf, qsizetype start, qsizetype limit, const char target[4], BoxSlice &out) {
  qsizetype pos = start;
  while (pos + 8 <= limit) {
    const quint32 sz32 = readU32BE(buf, pos);
    const char *typ = buf.constData() + pos + 4;
    quint64 sz = sz32;
    qsizetype hdr = 8;
    if (sz32 == 1) {
      if (pos + 16 > limit)
        return false;
      sz = readU64BE(buf, pos + 8);
      hdr = 16;
    } else if (sz32 == 0) {
      sz = static_cast<quint64>(limit - pos);
    }
    if (sz < static_cast<quint64>(hdr) || static_cast<quint64>(pos) + sz > static_cast<quint64>(limit))
      return false;
    const qsizetype boxEnd = pos + static_cast<qsizetype>(sz);
    if (typ[0] == target[0] && typ[1] == target[1] && typ[2] == target[2] && typ[3] == target[3]) {
      out.start = pos;
      out.payloadStart = pos + hdr;
      out.end = boxEnd;
      return true;
    }
    pos = boxEnd;
  }
  return false;
}

} // namespace

bool extractMp4HevcData(const QByteArray &mp4, QByteArray &outHvcCBox, QByteArray &outSample) {
  BoxSlice moov, trak, mdia, minf, stbl, stsd;
  if (!findIsoBox(mp4, 0, mp4.size(), "moov", moov) ||
      !findIsoBox(mp4, moov.payloadStart, moov.end, "trak", trak) ||
      !findIsoBox(mp4, trak.payloadStart, trak.end, "mdia", mdia) ||
      !findIsoBox(mp4, mdia.payloadStart, mdia.end, "minf", minf) ||
      !findIsoBox(mp4, minf.payloadStart, minf.end, "stbl", stbl) ||
      !findIsoBox(mp4, stbl.payloadStart, stbl.end, "stsd", stsd) || stsd.payloadStart + 8 > stsd.end) {
    return false;
  }

  BoxSlice sampleEntry;
  if (!findIsoBox(mp4, stsd.payloadStart + 8, stsd.end, "hvc1", sampleEntry) &&
      !findIsoBox(mp4, stsd.payloadStart + 8, stsd.end, "hev1", sampleEntry)) {
    return false;
  }
  // VisualSampleEntry has 78 bytes before nested child boxes.
  if (sampleEntry.payloadStart + 78 > sampleEntry.end)
    return false;
  BoxSlice hvcC;
  if (!findIsoBox(mp4, sampleEntry.payloadStart + 78, sampleEntry.end, "hvcC", hvcC))
    return false;
  outHvcCBox = mp4.mid(hvcC.start, hvcC.end - hvcC.start);

  BoxSlice stsz;
  if (!findIsoBox(mp4, stbl.payloadStart, stbl.end, "stsz", stsz) || stsz.payloadStart + 12 > stsz.end)
    return false;
  quint32 sampleSize = readU32BE(mp4, stsz.payloadStart + 4);
  if (sampleSize == 0) {
    if (stsz.payloadStart + 16 > stsz.end)
      return false;
    sampleSize = readU32BE(mp4, stsz.payloadStart + 12);
  }
  if (sampleSize == 0)
    return false;

  quint64 sampleOffset = 0;
  BoxSlice stco, co64;
  if (findIsoBox(mp4, stbl.payloadStart, stbl.end, "stco", stco) && stco.payloadStart + 12 <= stco.end) {
    sampleOffset = readU32BE(mp4, stco.payloadStart + 8);
  } else if (findIsoBox(mp4, stbl.payloadStart, stbl.end, "co64", co64) && co64.payloadStart + 16 <= co64.end) {
    sampleOffset = readU64BE(mp4, co64.payloadStart + 8);
  } else {
    return false;
  }

  if (sampleOffset > static_cast<quint64>(mp4.size()) ||
      static_cast<quint64>(sampleSize) > static_cast<quint64>(mp4.size()) - sampleOffset) {
    return false;
  }
  outSample = mp4.mid(static_cast<qsizetype>(sampleOffset), static_cast<qsizetype>(sampleSize));
  return !outHvcCBox.isEmpty() && !outSample.isEmpty();
}

QByteArray buildHeicBytes(const HeicMuxInput &in) {
  if (in.origW <= 0 || in.origH <= 0 || in.codedW <= 0 || in.codedH <= 0 || in.colorHvcC.isEmpty() ||
      in.colorSample.isEmpty()) {
    return {};
  }

  QByteArray ftypPayload;
  ftypPayload.append("heic", 4);
  appendU32BE(ftypPayload, 0);
  ftypPayload.append("mif1", 4);
  ftypPayload.append("heic", 4);
  ftypPayload.append("miaf", 4);
  const QByteArray ftyp = makeBox("ftyp", ftypPayload);

  QByteArray hdlrPayload;
  appendU32BE(hdlrPayload, 0);
  hdlrPayload.append("pict", 4);
  appendU32BE(hdlrPayload, 0);
  appendU32BE(hdlrPayload, 0);
  appendU32BE(hdlrPayload, 0);
  hdlrPayload.append('\0');
  const QByteArray hdlr = makeFullBox("hdlr", 0, 0, hdlrPayload);

  QByteArray pitmPayload;
  appendU16BE(pitmPayload, 1);
  const QByteArray pitm = makeFullBox("pitm", 0, 0, pitmPayload);

  quint16 nextId = 1;
  const quint16 colorId = nextId++;
  const quint16 alphaId = in.hasAlpha ? nextId++ : 0;
  const quint16 exifId = !in.exifTiff.isEmpty() ? nextId++ : 0;
  const quint16 xmpId = !in.xmpPacket.isEmpty() ? nextId++ : 0;

  auto makeInfe = [](quint16 itemId, quint32 flags, const char itemType[4], const QByteArray &extra) {
    QByteArray p;
    appendU16BE(p, itemId);
    appendU16BE(p, 0); // item_protection_index
    p.append(itemType, 4);
    p.append('\0'); // item_name
    p.append(extra);
    return makeFullBox("infe", 2, flags, p);
  };

  QByteArray iinfItems;
  quint16 itemCount = 1;
  iinfItems.append(makeInfe(colorId, 0, "hvc1", {}));
  if (alphaId != 0) {
    ++itemCount;
    iinfItems.append(makeInfe(alphaId, 1, "hvc1", {})); // hidden auxiliary alpha item
  }
  if (exifId != 0) {
    ++itemCount;
    iinfItems.append(makeInfe(exifId, 0, "Exif", {}));
  }
  if (xmpId != 0) {
    ++itemCount;
    iinfItems.append(makeInfe(xmpId, 0, "mime", QByteArray("application/rdf+xml\0\0", 21)));
  }
  QByteArray iinfPayload;
  appendU16BE(iinfPayload, itemCount);
  iinfPayload.append(iinfItems);
  const QByteArray iinf = makeFullBox("iinf", 0, 0, iinfPayload);

  QByteArray ipcoPayload;
  quint8 propIdx = 0;
  auto addProp = [&](const QByteArray &propBox) -> quint8 {
    ipcoPayload.append(propBox);
    return ++propIdx;
  };

  const quint8 colorHvcCIdx = addProp(in.colorHvcC);

  QByteArray nclxPayload;
  nclxPayload.append("nclx", 4);
  appendU16BE(nclxPayload, 1);  // BT.709 primaries
  appendU16BE(nclxPayload, 13); // sRGB transfer
  appendU16BE(nclxPayload, 6);  // BT.601 matrix
  nclxPayload.append(static_cast<char>(0x80));
  const quint8 nclxIdx = addProp(makeBox("colr", nclxPayload));

  quint8 iccIdx = 0;
  if (!in.iccProfile.isEmpty()) {
    QByteArray profPayload;
    profPayload.append("prof", 4);
    profPayload.append(in.iccProfile);
    iccIdx = addProp(makeBox("colr", profPayload));
  }

  QByteArray ispePayload;
  appendU32BE(ispePayload, static_cast<quint32>(in.codedW));
  appendU32BE(ispePayload, static_cast<quint32>(in.codedH));
  const quint8 ispeIdx = addProp(makeFullBox("ispe", 0, 0, ispePayload));

  quint8 clapIdx = 0;
  if (in.codedW != in.origW || in.codedH != in.origH) {
    QByteArray clapPayload;
    appendI32BE(clapPayload, in.origW);
    appendI32BE(clapPayload, 1);
    appendI32BE(clapPayload, in.origH);
    appendI32BE(clapPayload, 1);
    appendI32BE(clapPayload, -(in.codedW - in.origW));
    appendI32BE(clapPayload, 2);
    appendI32BE(clapPayload, -(in.codedH - in.origH));
    appendI32BE(clapPayload, 2);
    clapIdx = addProp(makeBox("clap", clapPayload));
  }

  QByteArray pixiColorPayload;
  pixiColorPayload.append(static_cast<char>(3));
  pixiColorPayload.append(static_cast<char>(in.bitDepth));
  pixiColorPayload.append(static_cast<char>(in.bitDepth));
  pixiColorPayload.append(static_cast<char>(in.bitDepth));
  const quint8 pixiColorIdx = addProp(makeFullBox("pixi", 0, 0, pixiColorPayload));

  quint8 alphaHvcCIdx = 0;
  quint8 pixiAlphaIdx = 0;
  quint8 auxCIdx = 0;
  if (alphaId != 0) {
    alphaHvcCIdx = addProp(in.alphaHvcC);
    QByteArray pixiAlphaPayload;
    pixiAlphaPayload.append(static_cast<char>(1));
    pixiAlphaPayload.append(static_cast<char>(in.bitDepth));
    pixiAlphaIdx = addProp(makeFullBox("pixi", 0, 0, pixiAlphaPayload));
    auxCIdx = addProp(makeFullBox("auxC", 0, 0, QByteArray("urn:mpeg:hevc:2015:auxid:1\0", 27)));
  }

  const QByteArray ipco = makeBox("ipco", ipcoPayload);

  QList<quint8> colorAssocs;
  colorAssocs << static_cast<quint8>(0x80u | colorHvcCIdx) << nclxIdx;
  if (iccIdx != 0)
    colorAssocs << iccIdx;
  colorAssocs << ispeIdx;
  if (clapIdx != 0)
    colorAssocs << static_cast<quint8>(0x80u | clapIdx);
  colorAssocs << pixiColorIdx;

  QByteArray ipmaPayload;
  appendU32BE(ipmaPayload, alphaId != 0 ? 2u : 1u);
  appendU16BE(ipmaPayload, colorId);
  ipmaPayload.append(static_cast<char>(colorAssocs.size()));
  for (quint8 a : colorAssocs)
    ipmaPayload.append(static_cast<char>(a));

  if (alphaId != 0) {
    QList<quint8> alphaAssocs;
    alphaAssocs << static_cast<quint8>(0x80u | alphaHvcCIdx) << ispeIdx;
    if (clapIdx != 0)
      alphaAssocs << static_cast<quint8>(0x80u | clapIdx);
    alphaAssocs << pixiAlphaIdx << static_cast<quint8>(0x80u | auxCIdx);
    appendU16BE(ipmaPayload, alphaId);
    ipmaPayload.append(static_cast<char>(alphaAssocs.size()));
    for (quint8 a : alphaAssocs)
      ipmaPayload.append(static_cast<char>(a));
  }
  const QByteArray ipma = makeFullBox("ipma", 0, 0, ipmaPayload);
  const QByteArray iprp = makeBox("iprp", ipco + ipma);

  QByteArray irefPayload;
  auto addRef = [&](const char refType[4], quint16 fromId, quint16 toId) {
    QByteArray ref;
    appendU16BE(ref, fromId);
    appendU16BE(ref, 1);
    appendU16BE(ref, toId);
    irefPayload.append(makeBox(refType, ref));
  };
  if (alphaId != 0)
    addRef("auxl", alphaId, colorId);
  if (exifId != 0)
    addRef("cdsc", exifId, colorId);
  if (xmpId != 0)
    addRef("cdsc", xmpId, colorId);
  const QByteArray iref = irefPayload.isEmpty() ? QByteArray() : makeFullBox("iref", 0, 0, irefPayload);

  QByteArray exifBlock;
  if (exifId != 0) {
    exifBlock.reserve(4 + in.exifTiff.size());
    appendU32BE(exifBlock, 0);
    exifBlock.append(in.exifTiff);
  }

  struct IlocItem {
    quint16 id = 0;
    quint32 offset = 0;
    quint32 length = 0;
  };
  auto buildIloc = [&](const QList<IlocItem> &items) -> QByteArray {
    QByteArray p;
    p.append(static_cast<char>(0x44));
    p.append(static_cast<char>(0x00));
    appendU16BE(p, static_cast<quint16>(items.size()));
    for (const IlocItem &it : items) {
      appendU16BE(p, it.id);
      appendU16BE(p, 0);
      appendU16BE(p, 1);
      appendU32BE(p, it.offset);
      appendU32BE(p, it.length);
    }
    return makeFullBox("iloc", 0, 0, p);
  };

  QByteArray mdatPayload;
  mdatPayload.reserve(in.colorSample.size() + in.alphaSample.size() + exifBlock.size() + in.xmpPacket.size());

  QList<IlocItem> items;
  auto pushMdatItem = [&](quint16 id, const QByteArray &bytes) {
    if (id == 0 || bytes.isEmpty())
      return;
    IlocItem it;
    it.id = id;
    it.offset = static_cast<quint32>(mdatPayload.size());
    it.length = static_cast<quint32>(bytes.size());
    items.append(it);
    mdatPayload.append(bytes);
  };
  pushMdatItem(colorId, in.colorSample);
  pushMdatItem(alphaId, in.alphaSample);
  pushMdatItem(exifId, exifBlock);
  pushMdatItem(xmpId, in.xmpPacket);

  if (static_cast<quint64>(ftyp.size()) + mdatPayload.size() + 4096ULL >
      static_cast<quint64>(std::numeric_limits<quint32>::max())) {
    return {};
  }

  const QByteArray ilocProbe = buildIloc(items);
  const QByteArray metaProbe = makeFullBox("meta", 0, 0, hdlr + pitm + ilocProbe + iinf + iprp + iref);
  const quint32 mdatDataStart = static_cast<quint32>(ftyp.size() + metaProbe.size() + 8);
  for (IlocItem &it : items)
    it.offset += mdatDataStart;
  const QByteArray ilocFinal = buildIloc(items);
  const QByteArray metaFinal = makeFullBox("meta", 0, 0, hdlr + pitm + ilocFinal + iinf + iprp + iref);
  if (metaFinal.size() != metaProbe.size())
    return {};

  const QByteArray mdat = makeBox("mdat", mdatPayload);
  QByteArray out;
  out.reserve(ftyp.size() + metaFinal.size() + mdat.size());
  out.append(ftyp);
  out.append(metaFinal);
  out.append(mdat);
  return out;
}

} // namespace image_export_detail
} // namespace FFChan
