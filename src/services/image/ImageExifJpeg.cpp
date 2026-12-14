#include "core/Localization.h"
#include "services/image/ImageExifInternal.h"
#include <QList>

namespace FFChan {
namespace image_detail {

QByteArray extractJpegExif(const QByteArray &data) {
  if (data.size() < 4 || static_cast<quint8>(data[0]) != 0xFF || static_cast<quint8>(data[1]) != 0xD8)
    return {};
  qsizetype pos = 2;
  while (pos + 2 <= data.size()) {
    while (pos < data.size() && static_cast<quint8>(data[pos]) == 0xFF)
      ++pos;
    if (pos >= data.size())
      break;
    const quint8 marker = static_cast<quint8>(data[pos]);
    ++pos;
    if (marker == 0xD9 || marker == 0xDA) // EOI or SOS
      break;
    if (marker == 0x00 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7))
      continue;
    if (pos + 2 > data.size())
      break;
    const quint16 segLen = static_cast<quint16>(
        (static_cast<quint32>(static_cast<quint8>(data[pos])) << 8u) |
        static_cast<quint32>(static_cast<quint8>(data[pos + 1])));
    if (segLen < 2 || pos + segLen > data.size())
      break;
    if (marker == 0xE1 && segLen >= 8) {
      const QByteArray payload = data.mid(pos + 2, segLen - 2);
      if (payload.startsWith(QByteArray("Exif\0\0", 6))) {
        return payload.mid(6);
      }
    }
    pos += segLen;
  }
  return {};
}

bool injectJpegExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError) {
  if (src.size() < 4 || static_cast<quint8>(src[0]) != 0xFF || static_cast<quint8>(src[1]) != 0xD8) {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 JPEG 文件头"));
    return false;
  }

  QByteArray boundedTiff = tiffBytes;
  if (boundedTiff.size() > kJpegMaxExifTiffBytes) {
    ExifDocument tmpDoc;
    if (parseTiffExif(boundedTiff, tmpDoc, false)) {
      boundedTiff = serializeTiffExif(tmpDoc, kJpegMaxExifTiffBytes);
    }
    if (boundedTiff.size() > kJpegMaxExifTiffBytes) {
      if (outError)
        *outError = localizeText(QStringLiteral("EXIF 数据超过 JPEG APP1 64 KB 上限"));
      return false;
    }
  }

  out.clear();
  out.reserve(src.size() + boundedTiff.size() + aux.iccProfile.size() + aux.xmpPacket.size() + 64);
  out.append("\xFF\xD8", 2);

  QByteArray app0;
  QList<QByteArray> otherSegments;
  bool hasExistingIcc = false;
  bool hasExistingXmp = false;
  bool hasExistingIptc = false;
  qsizetype tailStart = src.size();

  static const QByteArray kXmpPrefix("http://ns.adobe.com/xap/1.0/\0", 29);
  static const QByteArray kIccPrefix("ICC_PROFILE\0", 12);

  qsizetype pos = 2;
  while (pos + 2 <= src.size()) {
    const qsizetype markerStart = pos;
    while (pos < src.size() && static_cast<quint8>(src[pos]) == 0xFF)
      ++pos;
    if (pos >= src.size()) {
      tailStart = markerStart;
      break;
    }
    const quint8 marker = static_cast<quint8>(src[pos]);
    ++pos;
    if (marker == 0xDA || marker == 0xD9) {
      tailStart = markerStart;
      break;
    }
    if (marker == 0x00 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
      otherSegments.append(src.mid(markerStart, pos - markerStart));
      continue;
    }
    if (pos + 2 > src.size()) {
      tailStart = markerStart;
      break;
    }
    const quint16 segLen = static_cast<quint16>(
        (static_cast<quint32>(static_cast<quint8>(src[pos])) << 8u) |
        static_cast<quint32>(static_cast<quint8>(src[pos + 1])));
    if (segLen < 2 || pos + segLen > src.size()) {
      tailStart = markerStart;
      break;
    }
    const qsizetype segEnd = pos + segLen;
    const QByteArray payload = src.mid(pos + 2, segLen - 2);
    // Drop an existing EXIF APP1, FFmpeg's auto-injected Lavc/Lavf COM
    // segments, and XMP/IPTC/COM when clearing all metadata.
    const bool replaceExifApp1 = marker == 0xE1 && payload.startsWith(QByteArray("Exif\0\0", 6));
    const bool dropEncoderComment = marker == 0xFE && isEncoderGeneratedComment(payload);
    const bool dropClearedMetadata = stripAllMetadata && (marker == 0xE1 || marker == 0xED || marker == 0xFE);
    if (marker == 0xE0 && app0.isEmpty()) {
      app0 = src.mid(markerStart, segEnd - markerStart);
    } else if (!replaceExifApp1 && !dropEncoderComment && !dropClearedMetadata) {
      if (marker == 0xE2 && payload.startsWith(kIccPrefix))
        hasExistingIcc = true;
      else if (marker == 0xE1 && payload.startsWith(kXmpPrefix))
        hasExistingXmp = true;
      else if (marker == 0xED)
        hasExistingIptc = true;
      otherSegments.append(src.mid(markerStart, segEnd - markerStart));
    }
    pos = segEnd;
  }

  if (!app0.isEmpty())
    out.append(app0);

  auto appendJpegSegment = [&](quint8 markerByte, const QByteArray &payload) {
    if (payload.size() + 2 > 65535)
      return;
    const quint16 len = static_cast<quint16>(payload.size() + 2);
    out.append(static_cast<char>(0xFF));
    out.append(static_cast<char>(markerByte));
    out.append(static_cast<char>((static_cast<quint32>(len) >> 8u) & 0xFFu));
    out.append(static_cast<char>(static_cast<quint32>(len) & 0xFFu));
    out.append(payload);
  };

  if (!stripAllMetadata && !boundedTiff.isEmpty()) {
    QByteArray exifSeg;
    exifSeg.reserve(6 + boundedTiff.size());
    exifSeg.append("Exif\0\0", 6);
    exifSeg.append(boundedTiff);
    appendJpegSegment(0xE1, exifSeg);
  }

  if (!stripAllMetadata) {
    if (!hasExistingXmp && !aux.xmpPacket.isEmpty() && kXmpPrefix.size() + aux.xmpPacket.size() <= 65533) {
      QByteArray xmpSeg = kXmpPrefix;
      xmpSeg.append(aux.xmpPacket);
      appendJpegSegment(0xE1, xmpSeg);
    }
    if (!hasExistingIcc && !aux.iccProfile.isEmpty()) {
      constexpr qsizetype kIccChunkMax = 65533 - 14; // 12 ("ICC_PROFILE\0") + 2 (seq/total)
      const qsizetype totalChunks = (aux.iccProfile.size() + kIccChunkMax - 1) / kIccChunkMax;
      if (totalChunks >= 1 && totalChunks <= 255) {
        for (qsizetype i = 0; i < totalChunks; ++i) {
          const QByteArray slice = aux.iccProfile.mid(i * kIccChunkMax, kIccChunkMax);
          QByteArray iccSeg;
          iccSeg.reserve(14 + slice.size());
          iccSeg.append(kIccPrefix);
          iccSeg.append(static_cast<char>(i + 1));
          iccSeg.append(static_cast<char>(totalChunks));
          iccSeg.append(slice);
          appendJpegSegment(0xE2, iccSeg);
        }
      }
    }
    const QByteArray app13 = !aux.iptcApp13.isEmpty() ? aux.iptcApp13 : wrapIptcIimToApp13(aux.tiffIptc, true);
    if (!hasExistingIptc && !app13.isEmpty() && app13.size() <= 65533) {
      appendJpegSegment(0xED, app13);
    }
    for (const QByteArray &c : aux.comments) {
      if (!c.isEmpty() && !isEncoderGeneratedComment(c) && c.size() <= 65533)
        appendJpegSegment(0xFE, c);
    }
  }

  for (const QByteArray &seg : otherSegments)
    out.append(seg);
  if (tailStart < src.size())
    out.append(src.constData() + tailStart, src.size() - tailStart);
  return true;
}

} // namespace image_detail
} // namespace FFChan
