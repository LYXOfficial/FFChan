#include "services/image/ImageHeicMux.h"

#include <QList>
#include <QtGlobal>

#include <limits>

namespace FFChan {
namespace image_export_detail {

namespace {

void appendU16BE(QByteArray &out, quint16 v) {
  out.append(static_cast<char>((static_cast<quint32>(v) >> 8u) & 0xFFu));
  out.append(static_cast<char>(static_cast<quint32>(v) & 0xFFu));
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

bool extractMp4HevcSamples(const QByteArray &mp4, QByteArray &outHvcCBox, QList<QByteArray> &outSamples) {
  outHvcCBox.clear();
  outSamples.clear();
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
  const quint32 constSize = readU32BE(mp4, stsz.payloadStart + 4);
  const quint32 sampleCount = readU32BE(mp4, stsz.payloadStart + 8);
  if (sampleCount == 0 || sampleCount > 4096)
    return false;
  QList<quint32> sampleSizes;
  sampleSizes.reserve(static_cast<qsizetype>(sampleCount));
  if (constSize != 0) {
    for (quint32 i = 0; i < sampleCount; ++i)
      sampleSizes.append(constSize);
  } else {
    if (stsz.payloadStart + 12 + static_cast<qsizetype>(sampleCount) * 4 > stsz.end)
      return false;
    for (quint32 i = 0; i < sampleCount; ++i) {
      const quint32 sz = readU32BE(mp4, stsz.payloadStart + 12 + static_cast<qsizetype>(i) * 4);
      if (sz == 0)
        return false;
      sampleSizes.append(sz);
    }
  }

  QList<quint64> chunkOffsets;
  BoxSlice stco, co64;
  if (findIsoBox(mp4, stbl.payloadStart, stbl.end, "stco", stco) && stco.payloadStart + 8 <= stco.end) {
    const quint32 cnt = readU32BE(mp4, stco.payloadStart + 4);
    if (stco.payloadStart + 8 + static_cast<qsizetype>(cnt) * 4 > stco.end)
      return false;
    for (quint32 i = 0; i < cnt; ++i)
      chunkOffsets.append(readU32BE(mp4, stco.payloadStart + 8 + static_cast<qsizetype>(i) * 4));
  } else if (findIsoBox(mp4, stbl.payloadStart, stbl.end, "co64", co64) && co64.payloadStart + 8 <= co64.end) {
    const quint32 cnt = readU32BE(mp4, co64.payloadStart + 4);
    if (co64.payloadStart + 8 + static_cast<qsizetype>(cnt) * 8 > co64.end)
      return false;
    for (quint32 i = 0; i < cnt; ++i)
      chunkOffsets.append(readU64BE(mp4, co64.payloadStart + 8 + static_cast<qsizetype>(i) * 8));
  } else {
    return false;
  }
  if (chunkOffsets.isEmpty())
    return false;

  struct StscEntry {
    quint32 firstChunk = 1;
    quint32 samplesPerChunk = 1;
  };
  QList<StscEntry> stscEntries;
  BoxSlice stsc;
  if (findIsoBox(mp4, stbl.payloadStart, stbl.end, "stsc", stsc) && stsc.payloadStart + 8 <= stsc.end) {
    const quint32 cnt = readU32BE(mp4, stsc.payloadStart + 4);
    for (quint32 i = 0; i < cnt && stsc.payloadStart + 8 + static_cast<qsizetype>(i) * 12 + 12 <= stsc.end; ++i) {
      const qsizetype off = stsc.payloadStart + 8 + static_cast<qsizetype>(i) * 12;
      stscEntries.append({readU32BE(mp4, off), readU32BE(mp4, off + 4)});
    }
  }
  if (stscEntries.isEmpty())
    stscEntries.append({1, sampleCount});

  qsizetype sampleIdx = 0;
  for (qsizetype ci = 0; ci < chunkOffsets.size() && sampleIdx < sampleSizes.size(); ++ci) {
    const quint32 chunkNum = static_cast<quint32>(ci + 1);
    quint32 spc = 1;
    for (const StscEntry &e : stscEntries) {
      if (chunkNum >= e.firstChunk)
        spc = e.samplesPerChunk;
      else
        break;
    }
    quint64 off = chunkOffsets[ci];
    for (quint32 k = 0; k < spc && sampleIdx < sampleSizes.size(); ++k) {
      const quint32 sz = sampleSizes[sampleIdx++];
      if (off > static_cast<quint64>(mp4.size()) || static_cast<quint64>(sz) > static_cast<quint64>(mp4.size()) - off)
        return false;
      outSamples.append(mp4.mid(static_cast<qsizetype>(off), static_cast<qsizetype>(sz)));
      off += sz;
    }
  }
  return !outHvcCBox.isEmpty() && outSamples.size() == sampleSizes.size();
}

bool extractMp4HevcData(const QByteArray &mp4, QByteArray &outHvcCBox, QByteArray &outSample) {
  QList<QByteArray> samples;
  if (!extractMp4HevcSamples(mp4, outHvcCBox, samples) || samples.isEmpty())
    return false;
  outSample = samples.first();
  return !outSample.isEmpty();
}

QByteArray buildHeicBytes(const HeicMuxInput &in) {
  const bool isGrid = in.gridCols > 0 && in.gridRows > 0 && in.tileW > 0 && in.tileH > 0 &&
                      in.colorSamples.size() == in.gridCols * in.gridRows &&
                      (!in.hasAlpha || in.alphaSamples.size() == in.colorSamples.size());
  if (in.origW <= 0 || in.origH <= 0 || in.codedW <= 0 || in.codedH <= 0 || in.colorHvcC.isEmpty() ||
      (!isGrid && in.colorSample.isEmpty())) {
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

  quint16 nextId = 1;
  const quint16 colorId = nextId++;
  QList<quint16> colorTileIds;
  if (isGrid) {
    for (qsizetype i = 0; i < in.colorSamples.size(); ++i)
      colorTileIds.append(nextId++);
  }
  const quint16 alphaId = in.hasAlpha ? nextId++ : 0;
  QList<quint16> alphaTileIds;
  if (isGrid && in.hasAlpha) {
    for (qsizetype i = 0; i < in.alphaSamples.size(); ++i)
      alphaTileIds.append(nextId++);
  }
  const quint16 exifId = !in.exifTiff.isEmpty() ? nextId++ : 0;
  const quint16 xmpId = !in.xmpPacket.isEmpty() ? nextId++ : 0;

  QByteArray pitmPayload;
  appendU16BE(pitmPayload, colorId);
  const QByteArray pitm = makeFullBox("pitm", 0, 0, pitmPayload);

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
  iinfItems.append(makeInfe(colorId, 0, isGrid ? "grid" : "hvc1", {}));
  for (quint16 tid : colorTileIds) {
    ++itemCount;
    iinfItems.append(makeInfe(tid, 1, "hvc1", {}));
  }
  if (alphaId != 0) {
    ++itemCount;
    iinfItems.append(makeInfe(alphaId, 1, isGrid ? "grid" : "hvc1", {})); // hidden auxiliary alpha item
    for (quint16 tid : alphaTileIds) {
      ++itemCount;
      iinfItems.append(makeInfe(tid, 1, "hvc1", {}));
    }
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

  auto makeIspe = [](int w, int h) {
    QByteArray p;
    appendU32BE(p, static_cast<quint32>(w));
    appendU32BE(p, static_cast<quint32>(h));
    return makeFullBox("ispe", 0, 0, p);
  };
  const quint8 ispeFullIdx = addProp(makeIspe(isGrid ? in.origW : in.codedW, isGrid ? in.origH : in.codedH));
  const quint8 ispeTileIdx = isGrid ? addProp(makeIspe(in.tileW, in.tileH)) : 0;

  quint8 clapIdx = 0;
  if (!isGrid && (in.codedW != in.origW || in.codedH != in.origH)) {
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

  QByteArray ipmaPayload;
  const quint32 ipmaEntryCount =
      1u + static_cast<quint32>(colorTileIds.size()) + (alphaId != 0 ? 1u + static_cast<quint32>(alphaTileIds.size()) : 0u);
  appendU32BE(ipmaPayload, ipmaEntryCount);

  auto appendIpmaAssocs = [&](quint16 itemId, const QList<quint8> &assocs) {
    appendU16BE(ipmaPayload, itemId);
    ipmaPayload.append(static_cast<char>(assocs.size()));
    for (quint8 a : assocs)
      ipmaPayload.append(static_cast<char>(a));
  };

  QList<quint8> colorMainAssocs;
  if (!isGrid)
    colorMainAssocs << static_cast<quint8>(0x80u | colorHvcCIdx);
  colorMainAssocs << nclxIdx;
  if (iccIdx != 0)
    colorMainAssocs << iccIdx;
  colorMainAssocs << ispeFullIdx;
  if (clapIdx != 0)
    colorMainAssocs << static_cast<quint8>(0x80u | clapIdx);
  colorMainAssocs << pixiColorIdx;
  appendIpmaAssocs(colorId, colorMainAssocs);

  if (isGrid) {
    QList<quint8> tileAssocs;
    tileAssocs << static_cast<quint8>(0x80u | colorHvcCIdx) << nclxIdx;
    if (iccIdx != 0)
      tileAssocs << iccIdx;
    tileAssocs << ispeTileIdx << pixiColorIdx;
    for (quint16 tid : colorTileIds)
      appendIpmaAssocs(tid, tileAssocs);
  }

  if (alphaId != 0) {
    QList<quint8> alphaMainAssocs;
    if (!isGrid)
      alphaMainAssocs << static_cast<quint8>(0x80u | alphaHvcCIdx);
    alphaMainAssocs << ispeFullIdx;
    if (clapIdx != 0)
      alphaMainAssocs << static_cast<quint8>(0x80u | clapIdx);
    alphaMainAssocs << pixiAlphaIdx << static_cast<quint8>(0x80u | auxCIdx);
    appendIpmaAssocs(alphaId, alphaMainAssocs);

    if (isGrid) {
      QList<quint8> alphaTileAssocs;
      alphaTileAssocs << static_cast<quint8>(0x80u | alphaHvcCIdx) << ispeTileIdx << pixiAlphaIdx;
      for (quint16 tid : alphaTileIds)
        appendIpmaAssocs(tid, alphaTileAssocs);
    }
  }
  const QByteArray ipma = makeFullBox("ipma", 0, 0, ipmaPayload);
  const QByteArray iprp = makeBox("iprp", ipco + ipma);

  QByteArray irefPayload;
  auto addRefs = [&](const char refType[4], quint16 fromId, const QList<quint16> &toIds) {
    QByteArray ref;
    appendU16BE(ref, fromId);
    appendU16BE(ref, static_cast<quint16>(toIds.size()));
    for (quint16 toId : toIds)
      appendU16BE(ref, toId);
    irefPayload.append(makeBox(refType, ref));
  };
  if (isGrid)
    addRefs("dimg", colorId, colorTileIds);
  if (alphaId != 0) {
    if (isGrid)
      addRefs("dimg", alphaId, alphaTileIds);
    addRefs("auxl", alphaId, {colorId});
  }
  if (exifId != 0)
    addRefs("cdsc", exifId, {colorId});
  if (xmpId != 0)
    addRefs("cdsc", xmpId, {colorId});
  const QByteArray iref = irefPayload.isEmpty() ? QByteArray() : makeFullBox("iref", 0, 0, irefPayload);

  const bool use32BitGrid = isGrid && (in.origW > 65535 || in.origH > 65535);
  const quint32 gridPayloadSize = use32BitGrid ? 12u : 8u;
  QByteArray idatPayload;
  QByteArray idat;
  if (isGrid) {
    auto makeImageGrid = [&]() {
      QByteArray g;
      g.append(static_cast<char>(0));                         // version
      g.append(static_cast<char>(use32BitGrid ? 1 : 0));      // flags: bit 0 = 32-bit output dimensions
      g.append(static_cast<char>(in.gridRows - 1));
      g.append(static_cast<char>(in.gridCols - 1));
      if (use32BitGrid) {
        appendU32BE(g, static_cast<quint32>(in.origW));
        appendU32BE(g, static_cast<quint32>(in.origH));
      } else {
        appendU16BE(g, static_cast<quint16>(in.origW));
        appendU16BE(g, static_cast<quint16>(in.origH));
      }
      return g;
    };
    idatPayload.append(makeImageGrid());
    if (alphaId != 0)
      idatPayload.append(makeImageGrid());
    idat = makeBox("idat", idatPayload);
  }

  QByteArray exifBlock;
  if (exifId != 0) {
    exifBlock.reserve(4 + in.exifTiff.size());
    appendU32BE(exifBlock, 0);
    exifBlock.append(in.exifTiff);
  }

  struct IlocItem {
    quint16 id = 0;
    quint16 method = 0;
    quint32 offset = 0;
    quint32 length = 0;
  };
  const quint8 ilocVer = isGrid ? 1 : 0;
  auto buildIloc = [&](const QList<IlocItem> &items) -> QByteArray {
    QByteArray p;
    p.append(static_cast<char>(0x44));
    p.append(static_cast<char>(0x00));
    appendU16BE(p, static_cast<quint16>(items.size()));
    for (const IlocItem &it : items) {
      appendU16BE(p, it.id);
      if (ilocVer >= 1)
        appendU16BE(p, it.method);
      appendU16BE(p, 0);
      appendU16BE(p, 1);
      appendU32BE(p, it.offset);
      appendU32BE(p, it.length);
    }
    return makeFullBox("iloc", ilocVer, 0, p);
  };

  QByteArray mdatPayload;
  QList<IlocItem> items;
  auto pushMdatItem = [&](quint16 id, const QByteArray &bytes) {
    if (id == 0 || bytes.isEmpty())
      return;
    items.append({id, 0, static_cast<quint32>(mdatPayload.size()), static_cast<quint32>(bytes.size())});
    mdatPayload.append(bytes);
  };
  if (isGrid) {
    items.append({colorId, 1, 0, gridPayloadSize});
    for (qsizetype i = 0; i < colorTileIds.size(); ++i)
      pushMdatItem(colorTileIds[i], in.colorSamples[i]);
    if (alphaId != 0) {
      items.append({alphaId, 1, gridPayloadSize, gridPayloadSize});
      for (qsizetype i = 0; i < alphaTileIds.size(); ++i)
        pushMdatItem(alphaTileIds[i], in.alphaSamples[i]);
    }
  } else {
    pushMdatItem(colorId, in.colorSample);
    pushMdatItem(alphaId, in.alphaSample);
  }
  pushMdatItem(exifId, exifBlock);
  pushMdatItem(xmpId, in.xmpPacket);

  if (static_cast<quint64>(ftyp.size()) + mdatPayload.size() + 8192ULL >
      static_cast<quint64>(std::numeric_limits<quint32>::max())) {
    return {};
  }

  const QByteArray ilocProbe = buildIloc(items);
  const QByteArray metaProbe = makeFullBox("meta", 0, 0, hdlr + pitm + ilocProbe + iinf + iprp + iref + idat);
  const quint32 mdatDataStart = static_cast<quint32>(ftyp.size() + metaProbe.size() + 8);
  for (IlocItem &it : items) {
    if (it.method == 0)
      it.offset += mdatDataStart;
  }
  const QByteArray ilocFinal = buildIloc(items);
  const QByteArray metaFinal = makeFullBox("meta", 0, 0, hdlr + pitm + ilocFinal + iinf + iprp + iref + idat);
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
