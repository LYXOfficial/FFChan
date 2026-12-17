#include "services/image/ImageContainer.h"
#include "services/image/ImageExifInternal.h"
#include <QFile>
#include <QMap>
#include <zlib.h>

namespace FFChan {
namespace image_detail {

// --- Container extractors & injectors ---

bool looksLikeTiffHeader(const QByteArray &b, qsizetype off) {
  if (off < 0 || off + 8 > b.size())
    return false;
  const auto *p = reinterpret_cast<const quint8 *>(b.constData() + off);
  const bool le = (p[0] == 'I' && p[1] == 'I' && p[2] == 0x2A && p[3] == 0x00);
  const bool be = (p[0] == 'M' && p[1] == 'M' && p[2] == 0x00 && p[3] == 0x2A);
  return le || be;
}

QByteArray unwrapExifOffsetBlock(const QByteArray &raw) {
  if (looksLikeTiffHeader(raw, 0))
    return raw;
  if (raw.size() >= 14 && raw.startsWith(QByteArray("Exif\0\0", 6)) && looksLikeTiffHeader(raw, 6))
    return raw.mid(6);
  if (raw.size() >= 12) {
    quint32 tiffOff = 0;
    readU32(raw, 0, true, tiffOff);
    const quint64 start = 4ULL + static_cast<quint64>(tiffOff);
    if (start + 8 <= static_cast<quint64>(raw.size()) && looksLikeTiffHeader(raw, static_cast<qsizetype>(start))) {
      return raw.mid(static_cast<qsizetype>(start));
    }
  }
  return {};
}

bool isEncoderGeneratedComment(const QByteArray &com) {
  const QByteArray trimmed = com.trimmed();
  return trimmed.startsWith("Lavc") || trimmed.startsWith("Lavf");
}

QByteArray zlibCompressBytes(const QByteArray &raw) {
  if (raw.isEmpty())
    return {};
  uLongf destLen = compressBound(static_cast<uLong>(raw.size()));
  QByteArray out(static_cast<qsizetype>(destLen), Qt::Uninitialized);
  const int rc = compress2(reinterpret_cast<Bytef *>(out.data()), &destLen,
                           reinterpret_cast<const Bytef *>(raw.constData()), static_cast<uLong>(raw.size()),
                           Z_DEFAULT_COMPRESSION);
  if (rc != Z_OK)
    return {};
  out.resize(static_cast<qsizetype>(destLen));
  return out;
}

QByteArray zlibDecompressBytes(const QByteArray &compressed, qsizetype maxOutBytes) {
  if (compressed.isEmpty())
    return {};
  z_stream strm{};
  strm.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(compressed.constData()));
  strm.avail_in = static_cast<uInt>(compressed.size());
  if (inflateInit(&strm) != Z_OK)
    return {};
  QByteArray out;
  char chunk[16384];
  int rc = Z_OK;
  while (rc == Z_OK) {
    strm.next_out = reinterpret_cast<Bytef *>(chunk);
    strm.avail_out = sizeof(chunk);
    rc = inflate(&strm, Z_NO_FLUSH);
    const qsizetype got = static_cast<qsizetype>(sizeof(chunk) - strm.avail_out);
    if (got > 0) {
      if (out.size() + got > maxOutBytes) {
        inflateEnd(&strm);
        return {};
      }
      out.append(chunk, got);
    }
  }
  inflateEnd(&strm);
  return (rc == Z_STREAM_END) ? out : QByteArray();
}

QByteArray extractIptcIimFromApp13(const QByteArray &app13) {
  if (app13.isEmpty())
    return {};
  static const QByteArray kPsPrefix("Photoshop 3.0\0", 14);
  qsizetype off = 0;
  if (app13.startsWith(kPsPrefix)) {
    off = kPsPrefix.size();
  } else if (app13.startsWith("\x1C\x01") || app13.startsWith("\x1C\x02")) {
    return app13;
  } else if (!app13.startsWith("8BIM")) {
    return {};
  }

  while (off + 12 <= app13.size()) {
    if (app13.mid(off, 4) != "8BIM")
      break;
    const quint16 resId = static_cast<quint16>(
        (static_cast<quint32>(static_cast<quint8>(app13[off + 4])) << 8u) |
        static_cast<quint32>(static_cast<quint8>(app13[off + 5])));
    const quint8 nameLen = static_cast<quint8>(app13[off + 6]);
    const qsizetype nameBytes =
        static_cast<qsizetype>((static_cast<quint64>(1) + static_cast<quint64>(nameLen) + 1) & ~quint64(1));
    const qsizetype sizeOff = off + 6 + nameBytes;
    if (sizeOff + 4 > app13.size())
      break;
    quint32 dataSize = 0;
    readU32(app13, sizeOff, true, dataSize);
    const qsizetype dataOff = sizeOff + 4;
    if (static_cast<quint64>(dataOff) + dataSize > static_cast<quint64>(app13.size()))
      break;
    if (resId == 0x0404 && dataSize > 0)
      return app13.mid(dataOff, static_cast<qsizetype>(dataSize));
    off = dataOff + static_cast<qsizetype>(dataSize) + (dataSize & 1u);
  }
  return {};
}

QByteArray wrapIptcIimToApp13(const QByteArray &iimBytes, bool includePhotoshopHeader) {
  if (iimBytes.isEmpty())
    return {};
  QByteArray out;
  out.reserve(iimBytes.size() + 32);
  if (includePhotoshopHeader)
    out.append("Photoshop 3.0\0", 14);
  out.append("8BIM", 4);
  out.append('\x04');
  out.append('\x04');
  out.append('\0');
  out.append('\0');
  appendU32BE(out, static_cast<quint32>(iimBytes.size()));
  out.append(iimBytes);
  if (iimBytes.size() % 2 != 0)
    out.append('\0');
  return out;
}

QByteArray decodePngRawIptcProfile(const QByteArray &textBody) {
  const QList<QByteArray> lines = textBody.split('\n');
  int idx = 0;
  while (idx < lines.size() && lines[idx].trimmed().isEmpty())
    ++idx;
  if (idx + 1 >= lines.size())
    return {};
  if (lines[idx].trimmed().toLower() != "iptc")
    return {};
  bool okLen = false;
  const int declaredLen = lines[idx + 1].trimmed().toInt(&okLen);
  if (!okLen || declaredLen <= 0 || declaredLen > 4 * 1024 * 1024)
    return {};
  QByteArray hex;
  hex.reserve(declaredLen * 2);
  for (int i = idx + 2; i < lines.size(); ++i) {
    for (char ch : lines[i]) {
      const unsigned char u = static_cast<unsigned char>(ch);
      if ((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F'))
        hex.append(ch);
    }
  }
  QByteArray bin = QByteArray::fromHex(hex);
  if (bin.size() > declaredLen)
    bin.truncate(declaredLen);
  return bin;
}

QByteArray encodePngRawIptcProfile(const QByteArray &bin) {
  const QByteArray hex = bin.toHex();
  QByteArray out;
  out.reserve(32 + hex.size() + hex.size() / 72);
  out.append("\niptc\n");
  out.append(QByteArray::number(bin.size()).rightJustified(8, ' '));
  out.append('\n');
  for (qsizetype i = 0; i < hex.size(); i += 72) {
    out.append(hex.constData() + i, qMin<qsizetype>(72, hex.size() - i));
    out.append('\n');
  }
  return out;
}

bool extractAuxiliaryMetadataFromFile(const QString &filePath, AuxiliaryMetadata &outAux) {
  outAux = AuxiliaryMetadata{};
  if (filePath.isEmpty())
    return false;
  QByteArray bytes;
  const ImageContainerInfo container = probeImageContainer(filePath);
  if (container.isLivePhotoArchive) {
    QString innerFmt;
    if (!extractLivePhotoStillImage(filePath, bytes, innerFmt) || bytes.size() > 128LL * 1024 * 1024)
      return false;
  } else {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 128LL * 1024 * 1024)
      return false;
    bytes = file.readAll();
    file.close();
  }

  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  const bool isJpeg =
      bytes.size() >= 4 && static_cast<quint8>(bytes[0]) == 0xFF && static_cast<quint8>(bytes[1]) == 0xD8;
  const bool isPng = bytes.size() >= 8 && bytes.startsWith(kPngSig);
  const bool isWebp = bytes.size() >= 12 && bytes.mid(0, 4) == "RIFF" && bytes.mid(8, 4) == "WEBP";
  const bool isTiff = looksLikeTiffHeader(bytes, 0);
  const bool isIsobmff = bytes.size() >= 12 && bytes.mid(4, 4) == "ftyp";

  if (isJpeg) {
    static const QByteArray kIccPrefix("ICC_PROFILE\0", 12);
    static const QByteArray kXmpPrefix("http://ns.adobe.com/xap/1.0/\0", 29);
    QMap<int, QByteArray> iccChunks;
    int iccTotal = 0;
    qsizetype pos = 2;
    while (pos + 2 <= bytes.size()) {
      while (pos < bytes.size() && static_cast<quint8>(bytes[pos]) == 0xFF)
        ++pos;
      if (pos >= bytes.size())
        break;
      const quint8 marker = static_cast<quint8>(bytes[pos]);
      ++pos;
      if (marker == 0xDA || marker == 0xD9)
        break;
      if (marker == 0x00 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7))
        continue;
      if (pos + 2 > bytes.size())
        break;
      const quint16 segLen = static_cast<quint16>(
          (static_cast<quint32>(static_cast<quint8>(bytes[pos])) << 8u) |
          static_cast<quint32>(static_cast<quint8>(bytes[pos + 1])));
      if (segLen < 2 || pos + segLen > bytes.size())
        break;
      const QByteArray payload = bytes.mid(pos + 2, segLen - 2);
      if (marker == 0xE2 && payload.size() > 14 && payload.startsWith(kIccPrefix)) {
        const int seq = static_cast<quint8>(payload[12]);
        const int tot = static_cast<quint8>(payload[13]);
        if (seq >= 1 && tot >= 1 && seq <= tot) {
          iccTotal = tot;
          iccChunks.insert(seq, payload.mid(14));
        }
      } else if (marker == 0xE1 && outAux.xmpPacket.isEmpty() && payload.startsWith(kXmpPrefix)) {
        outAux.xmpPacket = payload.mid(kXmpPrefix.size());
      } else if (marker == 0xED && outAux.iptcApp13.isEmpty()) {
        outAux.iptcApp13 = payload;
      } else if (marker == 0xFE && !payload.isEmpty() && !isEncoderGeneratedComment(payload)) {
        outAux.comments.append(payload);
      }
      pos += segLen;
    }
    if (iccTotal > 0 && iccChunks.size() == iccTotal) {
      for (int i = 1; i <= iccTotal; ++i)
        outAux.iccProfile.append(iccChunks.value(i));
    }
    if (outAux.tiffIptc.isEmpty() && !outAux.iptcApp13.isEmpty())
      outAux.tiffIptc = extractIptcIimFromApp13(outAux.iptcApp13);
  } else if (isPng) {
    qsizetype pos = 8;
    while (pos + 12 <= bytes.size()) {
      quint32 len = 0;
      readU32(bytes, pos, true, len);
      const QByteArray type = bytes.mid(pos + 4, 4);
      const qsizetype dataStart = pos + 8;
      if (static_cast<quint64>(dataStart) + len + 4 > static_cast<quint64>(bytes.size()))
        break;
      const QByteArray chunk = bytes.mid(dataStart, static_cast<qsizetype>(len));
      if (type == "iCCP" && outAux.iccProfile.isEmpty()) {
        const qsizetype nul = chunk.indexOf('\0');
        if (nul > 0 && nul + 2 < chunk.size() && chunk[nul + 1] == '\0') {
          outAux.iccProfile = zlibDecompressBytes(chunk.mid(nul + 2));
        }
      } else if (type == "iTXt" && outAux.xmpPacket.isEmpty()) {
        const qsizetype nul = chunk.indexOf('\0');
        if (nul > 0 && chunk.left(nul) == "XML:com.adobe.xmp" && nul + 3 <= chunk.size()) {
          const bool compressed = (chunk[nul + 1] == '\x01');
          const qsizetype lEnd = chunk.indexOf('\0', nul + 3);
          if (lEnd >= nul + 3) {
            const qsizetype tEnd = chunk.indexOf('\0', lEnd + 1);
            if (tEnd >= lEnd + 1) {
              const QByteArray body = chunk.mid(tEnd + 1);
              outAux.xmpPacket = compressed ? zlibDecompressBytes(body) : body;
            }
          }
        }
      } else if ((type == "zTXt" || type == "tEXt") && outAux.iptcApp13.isEmpty() && outAux.tiffIptc.isEmpty()) {
        const qsizetype nul = chunk.indexOf('\0');
        if (nul > 0 && chunk.left(nul) == "Raw profile type iptc") {
          QByteArray body;
          if (type == "tEXt") {
            body = chunk.mid(nul + 1);
          } else if (nul + 2 < chunk.size() && chunk[nul + 1] == '\0') {
            body = zlibDecompressBytes(chunk.mid(nul + 2));
          }
          const QByteArray bin = decodePngRawIptcProfile(body);
          if (!bin.isEmpty()) {
            if (bin.startsWith("8BIM")) {
              outAux.iptcApp13 = QByteArray("Photoshop 3.0\0", 14) + bin;
              outAux.tiffIptc = extractIptcIimFromApp13(bin);
            } else {
              outAux.tiffIptc = bin;
              outAux.iptcApp13 = wrapIptcIimToApp13(bin, true);
            }
          }
        }
      }
      pos = dataStart + static_cast<qsizetype>(len) + 4;
      if (type == "IEND")
        break;
    }
  } else if (isWebp) {
    qsizetype pos = 12;
    while (pos + 8 <= bytes.size()) {
      const QByteArray fourcc = bytes.mid(pos, 4);
      const quint32 chunkSize = readU32LE(bytes, pos + 4);
      const qsizetype dataStart = pos + 8;
      if (static_cast<quint64>(dataStart) + chunkSize > static_cast<quint64>(bytes.size()))
        break;
      if (fourcc == "ICCP" && outAux.iccProfile.isEmpty())
        outAux.iccProfile = bytes.mid(dataStart, static_cast<qsizetype>(chunkSize));
      else if (fourcc == "XMP " && outAux.xmpPacket.isEmpty())
        outAux.xmpPacket = bytes.mid(dataStart, static_cast<qsizetype>(chunkSize));
      pos = dataStart + static_cast<qsizetype>(chunkSize) + (chunkSize & 1u);
    }
  } else if (isIsobmff) {
    extractIsobmffAuxiliary(bytes, outAux);
  } else if (isTiff) {
    ExifDocument doc;
    if (parseTiffExif(bytes, doc, false)) {
      if (const ExifEntry *icc = findEntry(doc.ifd0, kTagIccProfile))
        outAux.iccProfile = icc->data;
      if (const ExifEntry *xmp = findEntry(doc.ifd0, kTagXmp))
        outAux.xmpPacket = xmp->data;
      if (const ExifEntry *iptc = findEntry(doc.ifd0, kTagIptcNaa)) {
        outAux.tiffIptc = iptc->data;
        if (outAux.iptcApp13.isEmpty() && !outAux.tiffIptc.isEmpty())
          outAux.iptcApp13 = wrapIptcIimToApp13(outAux.tiffIptc, true);
      }
    }
  }
  return !outAux.isEmpty();
}

} // namespace image_detail
} // namespace FFChan
