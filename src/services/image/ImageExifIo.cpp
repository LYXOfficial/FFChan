#include "core/Localization.h"
#include "services/image/ImageContainer.h"
#include "services/image/ImageExif.h"
#include "services/image/ImageExifInternal.h"
#include "services/image/ImageInternal.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryFile>
#include <memory>
#include <utility>

namespace FFChan {
namespace image_detail {

namespace {

void populateFromFfprobe(const QString &filePath, ExifDocument &doc) {
  QProcess proc;
  const QStringList args{QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-print_format"),
                         QStringLiteral("json"), QStringLiteral("-show_entries"),
                         QStringLiteral("format_tags:stream_tags:frame_tags"), filePath};
  if (!startProcess(proc, resolvedFFprobePath(), args, nullptr))
    return;
  if (!proc.waitForFinished(5000) || proc.exitCode() != 0)
    return;
  const QJsonDocument json = QJsonDocument::fromJson(proc.readAllStandardOutput());
  if (!json.isObject())
    return;

  QVariantMap flat;
  auto collectTags = [&](const QJsonObject &tagsObj) {
    for (auto it = tagsObj.begin(); it != tagsObj.end(); ++it) {
      const QString val = it.value().toVariant().toString().trimmed();
      if (!val.isEmpty())
        flat.insert(it.key(), val);
    }
  };
  const QJsonObject root = json.object();
  if (root.contains(QStringLiteral("format")))
    collectTags(root.value(QStringLiteral("format")).toObject().value(QStringLiteral("tags")).toObject());
  for (const auto &sv : root.value(QStringLiteral("streams")).toArray())
    collectTags(sv.toObject().value(QStringLiteral("tags")).toObject());
  for (const auto &fv : root.value(QStringLiteral("frames")).toArray())
    collectTags(fv.toObject().value(QStringLiteral("tags")).toObject());

  auto getTag = [&](const QStringList &keys) -> QString {
    for (const QString &k : keys) {
      if (flat.contains(k))
        return flat.value(k).toString().trimmed();
    }
    return {};
  };

  QVariantMap fields;
  const QString make = getTag({QStringLiteral("Make"), QStringLiteral("make")});
  const QString model = getTag({QStringLiteral("Model"), QStringLiteral("model")});
  const QString lens = getTag({QStringLiteral("ExifIFD/LensModel"), QStringLiteral("LensModel")});
  const QString dt = getTag(
      {QStringLiteral("ExifIFD/DateTimeOriginal"), QStringLiteral("DateTimeOriginal"), QStringLiteral("creation_time")});
  const QString artist = getTag({QStringLiteral("Artist"), QStringLiteral("artist")});
  const QString copy = getTag({QStringLiteral("Copyright"), QStringLiteral("copyright")});
  const QString desc = getTag({QStringLiteral("ImageDescription"), QStringLiteral("description")});
  const QString sw = getTag({QStringLiteral("Software"), QStringLiteral("encoder")});
  if (!make.isEmpty()) fields[QStringLiteral("make")] = make;
  if (!model.isEmpty()) fields[QStringLiteral("model")] = model;
  if (!lens.isEmpty()) fields[QStringLiteral("lensModel")] = lens;
  if (!dt.isEmpty()) fields[QStringLiteral("dateTimeOriginal")] = dt;
  if (!artist.isEmpty()) fields[QStringLiteral("artist")] = artist;
  if (!copy.isEmpty()) fields[QStringLiteral("copyright")] = copy;
  if (!desc.isEmpty()) fields[QStringLiteral("description")] = desc;
  if (!sw.isEmpty()) fields[QStringLiteral("software")] = sw;
  if (!fields.isEmpty())
    applyExifFieldEdits(doc, fields);
}

} // namespace

bool readExifFromImageFile(const QString &filePath, QByteArray &outTiffBytes, ExifDocument &outDoc,
                           bool allowFfprobeFallback) {
  outTiffBytes.clear();
  outDoc.clear();
  if (filePath.isEmpty())
    return false;

  QByteArray bytes;
  QString ext = QFileInfo(filePath).suffix().toLower();
  const ImageContainerInfo container = probeImageContainer(filePath);
  if (container.isLivePhotoArchive) {
    QString innerFmt;
    if (!extractLivePhotoStillImage(filePath, bytes, innerFmt) || bytes.size() > 128LL * 1024 * 1024)
      return false;
    if (!innerFmt.isEmpty())
      ext = innerFmt;
  } else {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
      return false;
    // Cap read at 128 MB so even huge files stay safe; for JPEG/PNG/WebP/TIFF
    // metadata is in headers anyway, or we skip files exceeding 128 MB here and
    // let FFprobe read headers.
    if (file.size() > 128LL * 1024 * 1024) {
      file.close();
      if (allowFfprobeFallback)
        populateFromFfprobe(filePath, outDoc);
      return !outDoc.isEmpty();
    }
    bytes = file.readAll();
    file.close();
  }
  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  static const QByteArray kJxlBoxSig("\x00\x00\x00\x0CJXL \r\n\x87\n", 12);

  const bool isJpegMagic =
      bytes.size() >= 2 && static_cast<quint8>(bytes[0]) == 0xFF && static_cast<quint8>(bytes[1]) == 0xD8;
  const bool isPngMagic = bytes.size() >= 8 && bytes.startsWith(kPngSig);
  const bool isWebpMagic = bytes.size() >= 12 && bytes.mid(0, 4) == "RIFF" && bytes.mid(8, 4) == "WEBP";
  const bool isTiffMagic = looksLikeTiffHeader(bytes, 0);
  const bool isIsobmffMagic =
      (bytes.size() >= 12 && bytes.mid(4, 4) == "ftyp") || (bytes.size() >= 12 && bytes.startsWith(kJxlBoxSig));

  // Prefer container magic bytes over the file extension; both map to the same
  // extraction path below.
  enum class ContainerKind { None, Jpeg, Png, Webp, Isobmff, Tiff };
  ContainerKind kind = ContainerKind::None;
  if (isJpegMagic)
    kind = ContainerKind::Jpeg;
  else if (isPngMagic)
    kind = ContainerKind::Png;
  else if (isWebpMagic)
    kind = ContainerKind::Webp;
  else if (isIsobmffMagic)
    kind = ContainerKind::Isobmff;
  else if (isTiffMagic)
    kind = ContainerKind::Tiff;

  if (kind == ContainerKind::None) {
    if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg") || ext == QLatin1String("jfif"))
      kind = ContainerKind::Jpeg;
    else if (ext == QLatin1String("png"))
      kind = ContainerKind::Png;
    else if (ext == QLatin1String("webp"))
      kind = ContainerKind::Webp;
    else if (ext == QLatin1String("heic") || ext == QLatin1String("heif") || ext == QLatin1String("hif") ||
             ext == QLatin1String("avif") || ext == QLatin1String("avifs") || ext == QLatin1String("jxl"))
      kind = ContainerKind::Isobmff;
    else if (ext == QLatin1String("tif") || ext == QLatin1String("tiff"))
      kind = ContainerKind::Tiff;
  }

  auto extractRawTiff = [&](const QByteArray &rawTiff) {
    outTiffBytes = rawTiff;
    if (!outTiffBytes.isEmpty())
      parseTiffExif(outTiffBytes, outDoc, false);
  };
  switch (kind) {
  case ContainerKind::Jpeg:
    extractRawTiff(extractJpegExif(bytes));
    break;
  case ContainerKind::Png:
    outTiffBytes = extractPngExif(bytes, &outDoc);
    if (!outTiffBytes.isEmpty()) {
      ExifDocument parsed;
      if (parseTiffExif(outTiffBytes, parsed, true))
        outDoc = std::move(parsed);
    }
    break;
  case ContainerKind::Webp:
    extractRawTiff(extractWebpExif(bytes));
    break;
  case ContainerKind::Isobmff:
    extractRawTiff(extractIsobmffExif(bytes));
    break;
  case ContainerKind::Tiff:
    if (parseTiffExif(bytes, outDoc, true))
      outTiffBytes = serializeTiffExif(outDoc);
    break;
  case ContainerKind::None:
    break;
  }

  if (outDoc.isEmpty() && outTiffBytes.isEmpty() && allowFfprobeFallback) {
    std::unique_ptr<QTemporaryFile> liveTemp;
    const QString probePath = resolveImageInputFile(filePath, liveTemp);
    if (!probePath.isEmpty())
      populateFromFfprobe(probePath, outDoc);
    if (!outDoc.isEmpty())
      outTiffBytes = serializeTiffExif(outDoc);
  }
  return !outDoc.isEmpty() || !outTiffBytes.isEmpty();
}

int readExifOrientationFromFile(const QString &filePath) {
  QByteArray tiff;
  ExifDocument doc;
  if (!readExifFromImageFile(filePath, tiff, doc, false))
    return 0;
  if (const ExifEntry *e = findEntry(doc.ifd0, kTagOrientation)) {
    if (e->data.size() >= 2) {
      const int ori = static_cast<int>(readU16LE(e->data, 0));
      if (ori >= 1 && ori <= 8)
        return ori;
    }
  }
  return 0;
}

bool canLosslesslyWriteExifFormat(const QString &ext) {
  const QString lower = ext.toLower();
  return lower == QLatin1String("jpg") || lower == QLatin1String("jpeg") || lower == QLatin1String("jfif") ||
         lower == QLatin1String("png") || lower == QLatin1String("webp") || lower == QLatin1String("tif") ||
         lower == QLatin1String("tiff") || lower == QLatin1String("heic") || lower == QLatin1String("heif") ||
         lower == QLatin1String("hif");
}

bool injectMetadataIntoBytes(const QByteArray &fileBytes, const QString &ext, const QByteArray &tiffBytes,
                             const AuxiliaryMetadata &aux, bool clearMetadata, QByteArray &outBytes,
                             QString *outError) {
  const QString lower = ext.toLower();
  if (lower == QLatin1String("jpg") || lower == QLatin1String("jpeg") || lower == QLatin1String("jfif"))
    return injectJpegExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (lower == QLatin1String("png"))
    return injectPngExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (lower == QLatin1String("webp"))
    return injectWebpExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (lower == QLatin1String("tif") || lower == QLatin1String("tiff"))
    return injectTiffExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (lower == QLatin1String("heic") || lower == QLatin1String("heif") || lower == QLatin1String("hif"))
    return injectIsobmffExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (outError)
    *outError = localizeText(QStringLiteral("当前格式不支持无损写入 EXIF：%1")).arg(ext.toUpper());
  return false;
}

bool injectExifIntoBytes(const QByteArray &fileBytes, const QString &ext, const QByteArray &tiffBytes,
                         bool clearMetadata, QByteArray &outBytes, QString *outError) {
  return injectMetadataIntoBytes(fileBytes, ext, tiffBytes, AuxiliaryMetadata{}, clearMetadata, outBytes, outError);
}

bool writeExifLosslessToFile(const QString &sourcePath, const QString &targetPath, const QByteArray &tiffBytes,
                             bool clearMetadata, QString *outError) {
  if (sourcePath.isEmpty() || targetPath.isEmpty()) {
    if (outError)
      *outError = localizeText(QStringLiteral("文件路径不能为空"));
    return false;
  }

  const ImageContainerInfo probe = probeImageContainer(sourcePath);
  if (probe.isLivePhotoArchive) {
    if (outError)
      *outError = localizeText(QStringLiteral("实况照片包不支持无损写回 EXIF，请通过「导出图片」转换格式后写入"));
    return false;
  }
  if (probe.mismatch) {
    if (outError)
      *outError = localizeText(QStringLiteral("源文件扩展名（%1）与实际图片格式（%2）不匹配，不支持无损写回 EXIF"))
                      .arg(probe.extFormat.toUpper(), probe.magicFormat.toUpper());
    return false;
  }
  if (!probe.losslessSupported) {
    const QString fmtLabel =
        (!probe.magicFormat.isEmpty() ? probe.magicFormat : QFileInfo(sourcePath).suffix()).toUpper();
    if (outError)
      *outError = localizeText(QStringLiteral("当前格式（%1）不支持无损写回 EXIF，请通过「导出图片」转换格式后写入"))
                      .arg(fmtLabel);
    return false;
  }
  const QString dstExt = QFileInfo(targetPath).suffix().toLower();
  if (!dstExt.isEmpty() && canonicalImageExtension(dstExt) != probe.magicFormat) {
    if (outError)
      *outError = localizeText(QStringLiteral("无损写回要求目标格式（%1）与源文件（%2）一致"))
                      .arg(dstExt.toUpper(), probe.magicFormat.toUpper());
    return false;
  }

  QFile inFile(sourcePath);
  if (!inFile.open(QIODevice::ReadOnly)) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法读取原图片文件"));
    return false;
  }
  const QByteArray srcBytes = inFile.readAll();
  inFile.close();

  QByteArray outBytes;
  if (!injectExifIntoBytes(srcBytes, probe.magicFormat, tiffBytes, clearMetadata, outBytes, outError))
    return false;

  const QFileInfo targetInfo(targetPath);
  const QString dir = targetInfo.absolutePath();
  QString tempPath;
  {
    QTemporaryFile temp(dir + QStringLiteral("/.ffchan_exif_XXXXXX.") + tempOutputSuffix(probe.magicFormat));
    if (!temp.open()) {
      if (outError)
        *outError = localizeText(QStringLiteral("无法在目标目录创建临时文件：%1")).arg(QDir::toNativeSeparators(dir));
      return false;
    }
    if (temp.write(outBytes) != outBytes.size() || !temp.flush()) {
      if (outError)
        *outError = localizeText(QStringLiteral("写入临时文件失败"));
      return false;
    }
    tempPath = temp.fileName();
    // Destroy QTemporaryFile before renaming so its Windows OS handle is closed.
    temp.setAutoRemove(false);
    temp.close();
  }

  const QFile::Permissions preservePerms =
      QFileInfo::exists(targetPath) ? QFile::permissions(targetPath) : QFile::permissions(sourcePath);
  if (preservePerms != QFile::Permissions{}) {
    QFile::setPermissions(tempPath, preservePerms);
  }

  if (!commitTempOutput(tempPath, targetPath)) {
    QFile::remove(tempPath);
    if (outError)
      *outError = localizeText(QStringLiteral("无法保存文件：%1")).arg(QDir::toNativeSeparators(targetPath));
    return false;
  }
  return true;
}

} // namespace image_detail
} // namespace FFChan
