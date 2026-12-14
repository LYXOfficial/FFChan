#include "core/Localization.h"
#include "services/image/ImageExifInternal.h"
#include <QList>
#include <QPair>

namespace FFChan {
namespace image_detail {

namespace {

bool probeWebpCanvas(const QList<QPair<QByteArray, QByteArray>> &chunks, quint32 &outW, quint32 &outH, bool &outAlpha,
                     bool &outAnim) {
  outW = 0;
  outH = 0;
  outAlpha = false;
  outAnim = false;
  for (const auto &c : chunks) {
    if (c.first == "ALPH")
      outAlpha = true;
    else if (c.first == "ANIM")
      outAnim = true;
    else if (c.first == "VP8X" && c.second.size() >= 10) {
      const quint32 flags = readU32LE(c.second, 0);
      outAlpha = outAlpha || ((flags & 0x10u) != 0);
      outAnim = outAnim || ((flags & 0x02u) != 0);
      const auto *p = reinterpret_cast<const quint8 *>(c.second.constData());
      outW = 1u + (quint32(p[4]) | (quint32(p[5]) << 8u) | (quint32(p[6]) << 16u));
      outH = 1u + (quint32(p[7]) | (quint32(p[8]) << 8u) | (quint32(p[9]) << 16u));
    } else if (c.first == "VP8 " && c.second.size() >= 10 && outW == 0) {
      const auto *p = reinterpret_cast<const quint8 *>(c.second.constData());
      if (p[3] == 0x9D && p[4] == 0x01 && p[5] == 0x2A) {
        outW = (quint32(p[6]) | (quint32(p[7]) << 8u)) & 0x3FFFu;
        outH = (quint32(p[8]) | (quint32(p[9]) << 8u)) & 0x3FFFu;
      }
    } else if (c.first == "VP8L" && c.second.size() >= 5 && outW == 0) {
      const auto *p = reinterpret_cast<const quint8 *>(c.second.constData());
      if (p[0] == 0x2F) {
        const quint32 bits =
            quint32(p[1]) | (quint32(p[2]) << 8u) | (quint32(p[3]) << 16u) | (quint32(p[4]) << 24u);
        outW = (bits & 0x3FFFu) + 1u;
        outH = ((bits >> 14u) & 0x3FFFu) + 1u;
        outAlpha = outAlpha || (((bits >> 28u) & 1u) != 0);
      }
    }
  }
  return outW > 0 && outH > 0;
}

} // namespace

QByteArray extractWebpExif(const QByteArray &data) {
  if (data.size() < 12 || data.mid(0, 4) != "RIFF" || data.mid(8, 4) != "WEBP")
    return {};
  qsizetype pos = 12;
  while (pos + 8 <= data.size()) {
    const QByteArray fourcc = data.mid(pos, 4);
    const quint32 chunkSize = readU32LE(data, pos + 4);
    const qsizetype dataStart = pos + 8;
    if (static_cast<quint64>(dataStart) + chunkSize > static_cast<quint64>(data.size()))
      break;
    if (fourcc == "EXIF") {
      return unwrapExifOffsetBlock(data.mid(dataStart, static_cast<qsizetype>(chunkSize)));
    }
    pos = dataStart + static_cast<qsizetype>(chunkSize) + (chunkSize & 1u);
  }
  return {};
}

bool injectWebpExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError) {
  if (src.size() < 12 || src.mid(0, 4) != "RIFF" || src.mid(8, 4) != "WEBP") {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 WebP 文件头"));
    return false;
  }

  QList<QPair<QByteArray, QByteArray>> chunks;
  bool hasIccp = false;
  bool hasXmp = false;
  qsizetype pos = 12;
  while (pos + 8 <= src.size()) {
    const QByteArray fourcc = src.mid(pos, 4);
    const quint32 chunkSize = readU32LE(src, pos + 4);
    const qsizetype dataStart = pos + 8;
    if (static_cast<quint64>(dataStart) + chunkSize > static_cast<quint64>(src.size())) {
      if (outError)
        *outError = localizeText(QStringLiteral("WebP RIFF 数据块损坏"));
      return false;
    }
    if (fourcc == "EXIF" || (stripAllMetadata && fourcc == "XMP ")) {
      // Drop existing EXIF (and XMP if stripping)
    } else {
      if (fourcc == "ICCP")
        hasIccp = true;
      else if (fourcc == "XMP ")
        hasXmp = true;
      chunks.append({fourcc, src.mid(dataStart, static_cast<qsizetype>(chunkSize))});
    }
    pos = dataStart + static_cast<qsizetype>(chunkSize) + (chunkSize & 1u);
  }

  const bool wantExif = !stripAllMetadata && !tiffBytes.isEmpty();
  const bool wantIccp = !stripAllMetadata && !hasIccp && !aux.iccProfile.isEmpty();
  const bool wantXmp = !stripAllMetadata && !hasXmp && !aux.xmpPacket.isEmpty();
  const bool needVp8x = wantExif || wantIccp || wantXmp;

  bool hasVp8x = false;
  for (auto &c : chunks) {
    if (c.first == "VP8X" && c.second.size() >= 10) {
      hasVp8x = true;
      quint32 flags = readU32LE(c.second, 0);
      if (wantExif)
        flags |= 0x08u;
      else
        flags &= ~0x08u;
      if (wantIccp || hasIccp)
        flags |= 0x20u;
      if (wantXmp || hasXmp)
        flags |= 0x04u;
      if (stripAllMetadata)
        flags &= ~0x04u; // XMP flag
      writeU32At(c.second, 0, flags, false);
      break;
    }
  }

  if (needVp8x && !hasVp8x) {
    quint32 w = 0, h = 0;
    bool hasAlpha = false, hasAnim = false;
    if (!probeWebpCanvas(chunks, w, h, hasAlpha, hasAnim)) {
      if (outError)
        *outError = localizeText(QStringLiteral("无法读取 WebP 画布尺寸"));
      return false;
    }
    quint32 flags = 0;
    if (wantExif)
      flags |= 0x08u;
    if (hasAlpha)
      flags |= 0x10u;
    if (hasAnim)
      flags |= 0x02u;
    if (wantIccp || hasIccp)
      flags |= 0x20u;
    if (wantXmp || hasXmp)
      flags |= 0x04u;
    QByteArray vp8x(10, '\0');
    writeU32At(vp8x, 0, flags, false);
    const quint32 wm1 = w - 1;
    const quint32 hm1 = h - 1;
    vp8x[4] = static_cast<char>(wm1 & 0xFFu);
    vp8x[5] = static_cast<char>((wm1 >> 8u) & 0xFFu);
    vp8x[6] = static_cast<char>((wm1 >> 16u) & 0xFFu);
    vp8x[7] = static_cast<char>(hm1 & 0xFFu);
    vp8x[8] = static_cast<char>((hm1 >> 8u) & 0xFFu);
    vp8x[9] = static_cast<char>((hm1 >> 16u) & 0xFFu);
    chunks.prepend({QByteArray("VP8X", 4), vp8x});
  }

  // Per WebP RIFF spec, ICCP immediately follows VP8X, while EXIF and XMP go at the end.
  if (wantIccp) {
    const qsizetype insertIdx = (!chunks.isEmpty() && chunks.first().first == "VP8X") ? 1 : 0;
    chunks.insert(insertIdx, {QByteArray("ICCP", 4), aux.iccProfile});
  }
  if (wantExif)
    chunks.append({QByteArray("EXIF", 4), tiffBytes});
  if (wantXmp)
    chunks.append({QByteArray("XMP ", 4), aux.xmpPacket});

  out.clear();
  out.append("RIFF\0\0\0\0WEBP", 12);
  for (const auto &c : chunks) {
    out.append(c.first);
    appendU32LE(out, static_cast<quint32>(c.second.size()));
    out.append(c.second);
    if (c.second.size() % 2 != 0)
      out.append('\0');
  }
  writeU32At(out, 4, static_cast<quint32>(out.size() - 8), false);
  return true;
}

} // namespace image_detail
} // namespace FFChan
