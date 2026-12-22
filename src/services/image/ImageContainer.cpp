#include "services/image/ImageContainer.h"
#include "core/Localization.h"
#include "core/ZipMini.h"
#include "services/image/ImageExif.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTemporaryFile>

#include <algorithm>

namespace FFChan {
namespace image_detail {

namespace {

bool looksLikeTiffMagic(const QByteArray &b) {
  if (b.size() < 4)
    return false;
  const auto *p = reinterpret_cast<const quint8 *>(b.constData());
  return (p[0] == 'I' && p[1] == 'I' && p[2] == 0x2A && p[3] == 0x00) ||
         (p[0] == 'M' && p[1] == 'M' && p[2] == 0x00 && p[3] == 0x2A);
}

QString sniffIsobmffBrand(const QByteArray &header) {
  if (header.size() < 12 || header.mid(4, 4) != "ftyp")
    return {};
  const QByteArray major = header.mid(8, 4);
  if (major == "avif" || major == "avis")
    return QStringLiteral("avif");
  if (major == "heic" || major == "heix" || major == "hevc" || major == "hevx" || major == "heim" ||
      major == "heis" || major == "hevm" || major == "hevs") {
    return QStringLiteral("heic");
  }

  // Scan compatible brands inside the ftyp box (starting at offset 16).
  const quint32 ftypSizeRaw =
      (static_cast<quint32>(static_cast<quint8>(header[0])) << 24u) |
      (static_cast<quint32>(static_cast<quint8>(header[1])) << 16u) |
      (static_cast<quint32>(static_cast<quint8>(header[2])) << 8u) |
      static_cast<quint32>(static_cast<quint8>(header[3]));
  const qsizetype limit = qMin<qsizetype>(header.size(), qMax<qsizetype>(16, static_cast<qsizetype>(ftypSizeRaw)));
  bool sawHeif = false;
  for (qsizetype off = 16; off + 4 <= limit; off += 4) {
    const QByteArray brand = header.mid(off, 4);
    if (brand == "avif" || brand == "avis")
      return QStringLiteral("avif");
    if (brand == "heic" || brand == "heix" || brand == "hevc" || brand == "hevx" || brand == "heim" ||
        brand == "heis" || brand == "hevm" || brand == "hevs" || brand == "mif1" || brand == "msf1") {
      sawHeif = true;
    }
  }
  if (sawHeif || major == "mif1" || major == "msf1")
    return QStringLiteral("heic");
  return {};
}

bool isIgnoredArchiveEntryName(const QString &name) {
  const QString norm = QDir::fromNativeSeparators(name);
  if (norm.startsWith(QStringLiteral("__MACOSX/")) || norm.contains(QStringLiteral("/__MACOSX/")))
    return true;
  const QString base = QFileInfo(norm).fileName();
  return base.isEmpty() || base.startsWith(QStringLiteral("._"));
}

int stillCandidatePriority(const QString &fmt) {
  if (fmt == QLatin1String("heic"))
    return 5;
  if (fmt == QLatin1String("jpg"))
    return 4;
  if (fmt == QLatin1String("png"))
    return 3;
  if (fmt == QLatin1String("webp") || fmt == QLatin1String("avif"))
    return 2;
  if (!fmt.isEmpty())
    return 1;
  return 0;
}

bool isStillImageCandidateFormat(const QString &fmt) {
  return fmt == QLatin1String("heic") || fmt == QLatin1String("jpg") || fmt == QLatin1String("png") ||
         fmt == QLatin1String("webp") || fmt == QLatin1String("avif") || fmt == QLatin1String("tiff") ||
         fmt == QLatin1String("bmp");
}

bool isZipMagic(const QByteArray &header) {
  return header.size() >= 4 && header[0] == 'P' && header[1] == 'K' &&
         ((header[2] == 0x03 && header[3] == 0x04) || (header[2] == 0x05 && header[3] == 0x06));
}

bool hasTopLevelIsobmffBox(QFile &file, const char target[4]) {
  const qint64 fileSize = file.size();
  qint64 pos = 0;
  while (pos + 8 <= fileSize) {
    if (!file.seek(pos))
      break;
    const QByteArray hdrBytes = file.read(16);
    if (hdrBytes.size() < 8)
      break;
    const auto *p = reinterpret_cast<const quint8 *>(hdrBytes.constData());
    const quint32 sz32 = (static_cast<quint32>(p[0]) << 24u) | (static_cast<quint32>(p[1]) << 16u) |
                         (static_cast<quint32>(p[2]) << 8u) | static_cast<quint32>(p[3]);
    const char *typ = hdrBytes.constData() + 4;
    quint64 sz = sz32;
    qint64 hdr = 8;
    if (sz32 == 1) {
      if (hdrBytes.size() < 16)
        break;
      sz = (static_cast<quint64>(p[8]) << 56u) | (static_cast<quint64>(p[9]) << 48u) |
           (static_cast<quint64>(p[10]) << 40u) | (static_cast<quint64>(p[11]) << 32u) |
           (static_cast<quint64>(p[12]) << 24u) | (static_cast<quint64>(p[13]) << 16u) |
           (static_cast<quint64>(p[14]) << 8u) | static_cast<quint64>(p[15]);
      hdr = 16;
    } else if (sz32 == 0) {
      sz = static_cast<quint64>(fileSize - pos);
    }
    if (sz < static_cast<quint64>(hdr) || static_cast<quint64>(pos) + sz > static_cast<quint64>(fileSize))
      break;
    if (typ[0] == target[0] && typ[1] == target[1] && typ[2] == target[2] && typ[3] == target[3])
      return true;
    pos += static_cast<qint64>(sz);
  }
  return false;
}

} // namespace

QString canonicalImageExtension(const QString &ext) {
  QString l = ext.trimmed().toLower();
  if (l == QLatin1String("jpeg") || l == QLatin1String("jpe") || l == QLatin1String("jfif"))
    return QStringLiteral("jpg");
  if (l == QLatin1String("tif"))
    return QStringLiteral("tiff");
  if (l == QLatin1String("heif") || l == QLatin1String("hif"))
    return QStringLiteral("heic");
  if (l == QLatin1String("avifs"))
    return QStringLiteral("avif");
  if (l == QLatin1String("j2k"))
    return QStringLiteral("jp2");
  if (l == QLatin1String("pgm") || l == QLatin1String("pbm") || l == QLatin1String("pnm"))
    return QStringLiteral("ppm");
  if (l == QLatin1String("svgz"))
    return QStringLiteral("svg");
  return l;
}

QString sniffImageFormatFromBytes(const QByteArray &header, const QString &extHint) {
  if (header.isEmpty())
    return {};

  if (header.size() >= 2 && static_cast<quint8>(header[0]) == 0xFF && static_cast<quint8>(header[1]) == 0xD8)
    return QStringLiteral("jpg");

  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  if (header.size() >= 8 && header.startsWith(kPngSig))
    return QStringLiteral("png");

  if (header.size() >= 12 && header.mid(0, 4) == "RIFF" && header.mid(8, 4) == "WEBP")
    return QStringLiteral("webp");

  if (looksLikeTiffMagic(header))
    return QStringLiteral("tiff");

  if (header.size() >= 6 && (header.startsWith("GIF87a") || header.startsWith("GIF89a")))
    return QStringLiteral("gif");

  if (header.size() >= 12 && header.mid(4, 4) == "ftyp") {
    QString isoFmt = sniffIsobmffBrand(header);
    if (!isoFmt.isEmpty())
      return isoFmt;
  }

  static const QByteArray kJxlBoxSig("\x00\x00\x00\x0CJXL \r\n\x87\n", 12);
  if ((header.size() >= 2 && static_cast<quint8>(header[0]) == 0xFF && static_cast<quint8>(header[1]) == 0x0A) ||
      (header.size() >= 12 && header.startsWith(kJxlBoxSig))) {
    return QStringLiteral("jxl");
  }

  static const QByteArray kJp2BoxSig("\x00\x00\x00\x0CjP  \r\n\x87\n", 12);
  if ((header.size() >= 12 && header.startsWith(kJp2BoxSig)) ||
      (header.size() >= 4 && static_cast<quint8>(header[0]) == 0xFF && static_cast<quint8>(header[1]) == 0x4F &&
       static_cast<quint8>(header[2]) == 0xFF && static_cast<quint8>(header[3]) == 0x51)) {
    return QStringLiteral("jp2");
  }

  if (header.size() >= 4 && header.startsWith("qoif"))
    return QStringLiteral("qoi");

  if (header.size() >= 4 && static_cast<quint8>(header[0]) == 0x76 && static_cast<quint8>(header[1]) == 0x2F &&
      static_cast<quint8>(header[2]) == 0x31 && static_cast<quint8>(header[3]) == 0x01) {
    return QStringLiteral("exr");
  }

  if (header.startsWith("#?RADIANCE") || header.startsWith("#?RGBE"))
    return QStringLiteral("hdr");

  if (header.size() >= 4 && header[0] == '\x00' && header[1] == '\x00' &&
      (header[2] == '\x01' || header[2] == '\x02') && header[3] == '\x00') {
    return QStringLiteral("ico");
  }

  if (header.size() >= 14 && header[0] == 'B' && header[1] == 'M')
    return QStringLiteral("bmp");

  if (header.size() >= 3 && header[0] == 'P' && header[1] >= '1' && header[1] <= '6' &&
      (header[2] == ' ' || header[2] == '\n' || header[2] == '\r' || header[2] == '\t')) {
    return QStringLiteral("ppm");
  }

  if (isZipMagic(header) && canonicalImageExtension(extHint) == QLatin1String("livp"))
    return QStringLiteral("livp");

  const QByteArray trimmed = header.left(512).trimmed();
  if (trimmed.startsWith("<svg") || (trimmed.startsWith("<?xml") && trimmed.contains("<svg")))
    return QStringLiteral("svg");

  return {};
}

bool extractLivePhotoStillImage(const QString &livePhotoPath, QByteArray &outBytes, QString &outInnerFormat,
                                QString *outError) {
  outBytes.clear();
  outInnerFormat.clear();
  if (livePhotoPath.isEmpty() || !QFileInfo::exists(livePhotoPath)) {
    if (outError)
      *outError = localizeText(QStringLiteral("实况照片文件不存在"));
    return false;
  }

  const QFileInfo fi(livePhotoPath);
  if (fi.isDir()) {
    QDir dir(livePhotoPath);
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
    int bestScore = -1;
    qint64 bestSize = -1;
    QString bestPath;
    QString bestFmt;
    for (const QFileInfo &ef : entries) {
      if (isIgnoredArchiveEntryName(ef.fileName()))
        continue;
      QFile f(ef.absoluteFilePath());
      if (!f.open(QIODevice::ReadOnly))
        continue;
      const QByteArray hdr = f.read(512);
      f.close();
      const QString extFmt = canonicalImageExtension(ef.suffix());
      const QString sniff = sniffImageFormatFromBytes(hdr, extFmt);
      const QString fmt = !sniff.isEmpty() ? sniff : extFmt;
      if (!isStillImageCandidateFormat(fmt))
        continue;
      const int pri = stillCandidatePriority(fmt);
      if (pri > bestScore || (pri == bestScore && ef.size() > bestSize)) {
        bestScore = pri;
        bestSize = ef.size();
        bestPath = ef.absoluteFilePath();
        bestFmt = fmt;
      }
    }
    if (bestPath.isEmpty()) {
      if (outError)
        *outError = localizeText(QStringLiteral("实况照片包中未找到静态图片"));
      return false;
    }
    QFile f(bestPath);
    if (!f.open(QIODevice::ReadOnly)) {
      if (outError)
        *outError = localizeText(QStringLiteral("无法读取实况照片中的静态图片"));
      return false;
    }
    outBytes = f.readAll();
    outInnerFormat = std::move(bestFmt);
    return !outBytes.isEmpty();
  }

  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(livePhotoPath, entries)) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法解析实况照片压缩包"));
    return false;
  }

  int bestScore = -1;
  qsizetype bestSize = -1;
  QString bestKey;
  QString bestFmt;
  for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
    if (isIgnoredArchiveEntryName(it.key()) || it.value().isEmpty())
      continue;
    const QString extFmt = canonicalImageExtension(QFileInfo(it.key()).suffix());
    const QString sniff = sniffImageFormatFromBytes(it.value().left(512), extFmt);
    const QString fmt = !sniff.isEmpty() ? sniff : extFmt;
    if (!isStillImageCandidateFormat(fmt))
      continue;
    const int pri = stillCandidatePriority(fmt);
    if (pri > bestScore || (pri == bestScore && it.value().size() > bestSize)) {
      bestScore = pri;
      bestSize = it.value().size();
      bestKey = it.key();
      bestFmt = fmt;
    }
  }
  if (bestKey.isEmpty()) {
    if (outError)
      *outError = localizeText(QStringLiteral("实况照片包中未找到静态图片"));
    return false;
  }
  outBytes = entries.value(bestKey);
  outInnerFormat = std::move(bestFmt);
  return !outBytes.isEmpty();
}

ImageContainerInfo probeImageContainer(const QString &filePath) {
  ImageContainerInfo info;
  if (filePath.isEmpty())
    return info;
  const QFileInfo fi(filePath);
  info.extFormat = canonicalImageExtension(fi.suffix());
  if (!fi.exists())
    return info;

  if (fi.isDir()) {
    if (info.extFormat == QLatin1String("pvt")) {
      info.magicFormat = QStringLiteral("pvt");
      info.isLivePhotoArchive = true;
      info.hasEmbeddedVideo = true;
      QByteArray dummy;
      QString inner;
      if (extractLivePhotoStillImage(filePath, dummy, inner))
        info.innerFormat = std::move(inner);
    }
    return info;
  }

  QFile f(filePath);
  if (!f.open(QIODevice::ReadOnly))
    return info;
  const QByteArray header = f.read(4096);
  f.close();

  if (isZipMagic(header)) {
    QByteArray dummy;
    QString inner;
    if (info.extFormat == QLatin1String("livp") || extractLivePhotoStillImage(filePath, dummy, inner)) {
      info.magicFormat = QStringLiteral("livp");
      info.isLivePhotoArchive = true;
      info.hasEmbeddedVideo = true;
      info.innerFormat = std::move(inner);
      info.mismatch = !info.extFormat.isEmpty() && info.extFormat != QLatin1String("livp");
      info.losslessSupported = false;
      return info;
    }
  }

  info.magicFormat = sniffImageFormatFromBytes(header, info.extFormat);
  if (info.magicFormat == QLatin1String("heic")) {
    QFile full(filePath);
    if (full.open(QIODevice::ReadOnly)) {
      info.hasEmbeddedVideo = hasTopLevelIsobmffBox(full, "moov");
    }
  }
  info.mismatch = !info.magicFormat.isEmpty() && !info.extFormat.isEmpty() && info.magicFormat != info.extFormat;
  info.losslessSupported = !info.mismatch && !info.magicFormat.isEmpty() && canLosslesslyWriteExifFormat(info.magicFormat);
  return info;
}

QString resolveImageInputFile(const QString &filePath, std::unique_ptr<QTemporaryFile> &outTemp,
                              QString *outInnerFormat, QString *outError) {
  outTemp.reset();
  if (outInnerFormat)
    outInnerFormat->clear();
  if (filePath.isEmpty())
    return filePath;

  const ImageContainerInfo info = probeImageContainer(filePath);
  if (!info.isLivePhotoArchive)
    return filePath;

  QByteArray stillBytes;
  QString innerFmt;
  if (!extractLivePhotoStillImage(filePath, stillBytes, innerFmt, outError))
    return {};

  const QString suffix = innerFmt.isEmpty() ? QStringLiteral("heic") : innerFmt;
  auto tmp = std::make_unique<QTemporaryFile>(QDir::tempPath() + QStringLiteral("/ffchan_live_XXXXXX.") + suffix);
  if (!tmp->open()) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法创建实况照片临时文件"));
    return {};
  }
  if (tmp->write(stillBytes) != stillBytes.size() || !tmp->flush()) {
    if (outError)
      *outError = localizeText(QStringLiteral("写入实况照片临时文件失败"));
    return {};
  }
  tmp->close();
  if (outInnerFormat)
    *outInnerFormat = std::move(innerFmt);
  QString path = tmp->fileName();
  outTemp = std::move(tmp);
  return path;
}

} // namespace image_detail
} // namespace FFChan
