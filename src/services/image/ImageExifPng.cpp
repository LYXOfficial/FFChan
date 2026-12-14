#include "core/Localization.h"
#include "services/image/ImageExifInternal.h"
#include <zlib.h>

namespace FFChan {
namespace image_detail {

namespace {

void appendPngChunk(QByteArray &out, const char type[4], const QByteArray &payload) {
  appendU32BE(out, static_cast<quint32>(payload.size()));
  out.append(type, 4);
  out.append(payload);
  uLong crc = crc32(0L, Z_NULL, 0);
  crc = crc32(crc, reinterpret_cast<const Bytef *>(type), 4);
  if (!payload.isEmpty())
    crc = crc32(crc, reinterpret_cast<const Bytef *>(payload.constData()), static_cast<uInt>(payload.size()));
  appendU32BE(out, static_cast<quint32>(crc));
}

} // namespace

QByteArray extractPngExif(const QByteArray &data, ExifDocument *textFallbackDoc) {
  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  if (data.size() < 8 || !data.startsWith(kPngSig))
    return {};

  QByteArray exifPayload;
  qsizetype pos = 8;
  while (pos + 12 <= data.size()) {
    quint32 len = 0;
    readU32(data, pos, true, len);
    const QByteArray type = data.mid(pos + 4, 4);
    const qsizetype dataStart = pos + 8;
    if (static_cast<quint64>(dataStart) + len + 4 > static_cast<quint64>(data.size()))
      break;
    const QByteArray chunkData = data.mid(dataStart, static_cast<qsizetype>(len));
    if (type == "eXIf" && exifPayload.isEmpty()) {
      exifPayload = unwrapExifOffsetBlock(chunkData);
    } else if (textFallbackDoc && (type == "tEXt" || type == "iTXt")) {
      const qsizetype nul = chunkData.indexOf('\0');
      if (nul > 0) {
        const QString key = QString::fromLatin1(chunkData.left(nul)).trimmed();
        QString val;
        if (type == "tEXt") {
          val = QString::fromLatin1(chunkData.mid(nul + 1)).trimmed();
        } else {
          // iTXt: key\0 compressionFlag(1) compressionMethod(1) langTag\0 transKey\0 text
          qsizetype p = nul + 3;
          if (p <= chunkData.size() && chunkData[nul + 1] == '\0') {
            const qsizetype lEnd = chunkData.indexOf('\0', p);
            if (lEnd >= p) {
              const qsizetype tEnd = chunkData.indexOf('\0', lEnd + 1);
              if (tEnd >= lEnd + 1)
                val = QString::fromUtf8(chunkData.mid(tEnd + 1)).trimmed();
            }
          }
        }
        if (!val.isEmpty()) {
          if (key.compare(QLatin1String("Author"), Qt::CaseInsensitive) == 0 ||
              key.compare(QLatin1String("Artist"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->ifd0, makeAsciiEntry(kTagArtist, val));
          else if (key.compare(QLatin1String("Copyright"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->ifd0, makeAsciiEntry(kTagCopyright, val));
          else if (key.compare(QLatin1String("Description"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->ifd0, makeAsciiEntry(kTagImageDescription, val));
          else if (key.compare(QLatin1String("Software"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->ifd0, makeAsciiEntry(kTagSoftware, val));
          else if (key.compare(QLatin1String("Creation Time"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->exifIfd, makeAsciiEntry(kTagDateTimeOriginal, val));
          else if (key.compare(QLatin1String("Comment"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->exifIfd, makeUserCommentEntry(val));
        }
      }
    }
    pos = dataStart + static_cast<qsizetype>(len) + 4;
    if (type == "IEND")
      break;
  }
  return exifPayload;
}

bool injectPngExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                   bool stripAllMetadata, QByteArray &out, QString *outError) {
  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  if (src.size() < 8 || !src.startsWith(kPngSig)) {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 PNG 文件头"));
    return false;
  }

  // First pass: check whether output already contains iCCP / XMP iTXt / IPTC profile
  bool hasIccp = false;
  bool hasXmp = false;
  bool hasIptc = false;
  {
    qsizetype p = 8;
    while (p + 12 <= src.size()) {
      quint32 len = 0;
      readU32(src, p, true, len);
      const QByteArray type = src.mid(p + 4, 4);
      const qsizetype ds = p + 8;
      if (static_cast<quint64>(ds) + len + 4 > static_cast<quint64>(src.size()))
        break;
      if (type == "iCCP")
        hasIccp = true;
      else if (type == "iTXt" && src.mid(ds, qMin<qsizetype>(18, static_cast<qsizetype>(len)))
                                     .startsWith(QByteArray("XML:com.adobe.xmp\0", 18)))
        hasXmp = true;
      else if ((type == "zTXt" || type == "tEXt") && src.mid(ds, qMin<qsizetype>(22, static_cast<qsizetype>(len)))
                                                         .startsWith(QByteArray("Raw profile type iptc\0", 22)))
        hasIptc = true;
      p = ds + static_cast<qsizetype>(len) + 4;
      if (type == "IEND")
        break;
    }
  }

  out.clear();
  out.reserve(src.size() + tiffBytes.size() + aux.iccProfile.size() + aux.xmpPacket.size() + 64);
  out.append(kPngSig);

  bool insertedAfterIhdr = false;
  qsizetype pos = 8;
  while (pos + 12 <= src.size()) {
    quint32 len = 0;
    readU32(src, pos, true, len);
    const QByteArray type = src.mid(pos + 4, 4);
    const qsizetype dataStart = pos + 8;
    const qsizetype chunkEnd = dataStart + static_cast<qsizetype>(len) + 4;
    if (static_cast<quint64>(dataStart) + len + 4 > static_cast<quint64>(src.size())) {
      if (outError)
        *outError = localizeText(QStringLiteral("PNG 数据块损坏"));
      return false;
    }

    const bool isMetaText = (type == "tEXt" || type == "zTXt" || type == "iTXt" || type == "tIME");
    // Drop old eXIf (and text chunks when stripping metadata). PNG spec forbids
    // both iCCP and sRGB chunks together, so drop the default sRGB chunk when
    // injecting a real ICC profile.
    const bool dropChunk = type == "eXIf" || (stripAllMetadata && isMetaText) ||
                           (!stripAllMetadata && !hasIccp && !aux.iccProfile.isEmpty() && type == "sRGB");
    if (!dropChunk) {
      out.append(src.constData() + pos, chunkEnd - pos);
      if (type == "IHDR" && !insertedAfterIhdr && !stripAllMetadata) {
        if (!hasIccp && !aux.iccProfile.isEmpty()) {
          const QByteArray zicc = zlibCompressBytes(aux.iccProfile);
          if (!zicc.isEmpty()) {
            QByteArray iccpPayload("ICC Profile\0\0", 13);
            iccpPayload.append(zicc);
            appendPngChunk(out, "iCCP", iccpPayload);
          }
        }
        if (!tiffBytes.isEmpty())
          appendPngChunk(out, "eXIf", tiffBytes);
        if (!hasXmp && !aux.xmpPacket.isEmpty()) {
          QByteArray itxt("XML:com.adobe.xmp\0\0\0\0\0", 22);
          itxt.append(aux.xmpPacket);
          appendPngChunk(out, "iTXt", itxt);
        }
        if (!hasIptc && (!aux.iptcApp13.isEmpty() || !aux.tiffIptc.isEmpty())) {
          QByteArray pngIptcBin;
          static const QByteArray kPsPrefix("Photoshop 3.0\0", 14);
          if (!aux.iptcApp13.isEmpty()) {
            if (aux.iptcApp13.startsWith(kPsPrefix))
              pngIptcBin = aux.iptcApp13.mid(kPsPrefix.size());
            else if (aux.iptcApp13.startsWith("8BIM"))
              pngIptcBin = aux.iptcApp13;
            else
              pngIptcBin = wrapIptcIimToApp13(extractIptcIimFromApp13(aux.iptcApp13), false);
          } else {
            pngIptcBin = wrapIptcIimToApp13(aux.tiffIptc, false);
          }
          if (!pngIptcBin.isEmpty()) {
            const QByteArray ziptc = zlibCompressBytes(encodePngRawIptcProfile(pngIptcBin));
            if (!ziptc.isEmpty()) {
              QByteArray iptcPayload("Raw profile type iptc\0\0", 23);
              iptcPayload.append(ziptc);
              appendPngChunk(out, "zTXt", iptcPayload);
            }
          }
        }
        insertedAfterIhdr = true;
      }
    }

    pos = chunkEnd;
    if (type == "IEND")
      break;
  }
  return true;
}

} // namespace image_detail
} // namespace FFChan
