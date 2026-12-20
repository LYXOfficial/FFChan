#include "core/Localization.h"
#include "services/image/ImageContainer.h"
#include "services/image/ImageExif.h"
#include "services/image/ImageExportInternal.h"
#include "services/image/ImageInternal.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <utility>

namespace FFChan {
namespace image_export_detail {

using namespace image_detail;

ExportOutcome exportLosslessCopy(const QVariantMap &opts, const QString &reqInput, const QString &snapSourcePath,
                                 const QByteArray &snapSourceExifTiff) {
  const QString srcPath = reqInput.isEmpty() ? snapSourcePath : reqInput;
  const QString outputPath = opts.value(QStringLiteral("outputPath")).toString();
  if (srcPath.isEmpty())
    return {false, localizeText(QStringLiteral("尚未加载图片"))};
  if (outputPath.isEmpty())
    return {false, localizeText(QStringLiteral("输出路径不能为空"))};
  const ImageContainerInfo probe = probeImageContainer(srcPath);
  if (probe.isLivePhotoArchive)
    return {false, localizeText(QStringLiteral("实况照片包不支持无损复制图片流"))};
  if (probe.mismatch) {
    return {false, localizeText(QStringLiteral("源文件扩展名（%1）与实际图片格式（%2）不匹配，不支持无损复制图片流"))
                       .arg(probe.extFormat.toUpper(), probe.magicFormat.toUpper())};
  }
  if (!probe.losslessSupported)
    return {false, localizeText(QStringLiteral("当前格式不支持无损复制图片流"))};

  const QString dstExt = QFileInfo(outputPath).suffix().toLower();
  if (!dstExt.isEmpty() && canonicalImageExtension(dstExt) != probe.magicFormat) {
    return {false, localizeText(QStringLiteral("无损复制要求目标格式（%1）与源文件（%2）一致"))
                       .arg(dstExt.toUpper(), probe.magicFormat.toUpper())};
  }

  const bool stripMeta = opts.value(QStringLiteral("stripMetadata"), false).toBool();
  const QString exifMode = opts.value(QStringLiteral("exifMode"), QStringLiteral("preserve")).toString();
  QString err;
  if (stripMeta || exifMode == QLatin1String("clear")) {
    if (!writeExifLosslessToFile(srcPath, outputPath, {}, true, &err))
      return {false, err.isEmpty() ? localizeText(QStringLiteral("无损写出失败")) : err};
    return {true, localizeText(QStringLiteral("已无损复制图片流并清除 EXIF"))};
  }
  if (exifMode == QLatin1String("edit")) {
    ExifDocument doc;
    if (srcPath == snapSourcePath && !snapSourceExifTiff.isEmpty()) {
      parseTiffExif(snapSourceExifTiff, doc, false);
    } else {
      QByteArray tmpTiff;
      readExifFromImageFile(srcPath, tmpTiff, doc, false);
    }
    applyExifFieldEdits(doc, opts.value(QStringLiteral("exifFields")).toMap());
    const int maxBytes = (probe.magicFormat == QLatin1String("jpg")) ? 65527 : 0;
    const QByteArray finalTiff = doc.isEmpty() ? QByteArray() : serializeTiffExif(doc, maxBytes);
    if (!writeExifLosslessToFile(srcPath, outputPath, finalTiff, finalTiff.isEmpty(), &err))
      return {false, err.isEmpty() ? localizeText(QStringLiteral("无损写出失败")) : err};
    return {true, localizeText(QStringLiteral("已无损复制图片流并写入 EXIF"))};
  }

  // exifMode == "preserve": exact atomic byte-for-byte copy
  const QFileInfo dstInfo(outputPath);
  QString tmpPath;
  {
    QTemporaryFile tmp(dstInfo.absolutePath() + QStringLiteral("/.ffchan_copy_XXXXXX.") +
                       tempOutputSuffix(probe.magicFormat));
    if (!tmp.open())
      return {false, localizeText(QStringLiteral("无法创建临时文件"))};
    tmpPath = tmp.fileName();
    tmp.setAutoRemove(false);
    tmp.close();
  }
  TempOutputFile tmpGuard(tmpPath);
  QFile inFile(srcPath);
  if (!inFile.open(QIODevice::ReadOnly)) {
    return {false, localizeText(QStringLiteral("无法读取源文件"))};
  }
  QFile outFile(tmpGuard.path());
  if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return {false, localizeText(QStringLiteral("无法写入临时文件"))};
  }
  constexpr qint64 kBufSize = 256 * 1024;
  QByteArray buf(kBufSize, Qt::Uninitialized);
  while (!inFile.atEnd()) {
    const qint64 n = inFile.read(buf.data(), kBufSize);
    if (n < 0 || outFile.write(buf.constData(), n) != n) {
      outFile.close();
      return {false, localizeText(QStringLiteral("复制图片流失败"))};
    }
  }
  if (!outFile.flush()) {
    outFile.close();
    return {false, localizeText(QStringLiteral("复制图片流失败"))};
  }
  outFile.close();
  const QFile::Permissions perms =
      QFileInfo::exists(outputPath) ? QFile::permissions(outputPath) : QFile::permissions(srcPath);
  if (perms != QFile::Permissions{})
    QFile::setPermissions(tmpGuard.path(), perms);
  if (!commitTempOutput(tmpGuard.path(), outputPath)) {
    return {false, localizeText(QStringLiteral("无法写出目标文件"))};
  }
  tmpGuard.release();
  return {true, localizeText(QStringLiteral("已无损复制图片流"))};
}

PreparedExportMetadata prepareExportMetadata(const QVariantMap &opts, const QString &reqInput,
                                             const QString &snapSourcePath, const QByteArray &snapSourceExifTiff,
                                             bool useExternalInput, const QString &format, const QString &backendName,
                                             const QString &overrideSourcePath, bool pixelsAutoOriented) {
  PreparedExportMetadata out;
  const bool stripMetadata = opts.value(QStringLiteral("stripMetadata"), false).toBool();
  const QString exifMode = opts.value(QStringLiteral("exifMode"), QStringLiteral("preserve")).toString();
  out.clearMode = stripMetadata || exifMode == QLatin1String("clear");
  if (out.clearMode)
    return out;

  const QString metaSrcPath =
      !overrideSourcePath.isEmpty() ? overrideSourcePath : (reqInput.isEmpty() ? snapSourcePath : reqInput);

  ExifDocument doc;
  if (useExternalInput || (!metaSrcPath.isEmpty() && metaSrcPath != snapSourcePath)) {
    QByteArray extTiff;
    readExifFromImageFile(metaSrcPath, extTiff, doc, true);
  } else if (!snapSourceExifTiff.isEmpty()) {
    parseTiffExif(snapSourceExifTiff, doc, true);
  }

  if (!metaSrcPath.isEmpty())
    extractAuxiliaryMetadataFromFile(metaSrcPath, out.aux);

  const QString defaultSoftware =
      backendName.isEmpty() ? QStringLiteral("FFChan " FFCHAN_VERSION_STRING)
                            : QStringLiteral("FFChan " FFCHAN_VERSION_STRING " with %1").arg(backendName);
  if (exifMode == QLatin1String("edit")) {
    const QVariantMap fields = opts.value(QStringLiteral("exifFields")).toMap();
    applyExifFieldEdits(doc, fields);
    // When pixels were actually re-encoded and the user edited EXIF without
    // writing (or explicitly clearing) Software, stamp `FFChan <ver> with <backend>`.
    const bool hasSoftware =
        std::any_of(doc.ifd0.cbegin(), doc.ifd0.cend(), [](const ExifEntry &e) { return e.tag == 0x0131; });
    const bool explicitlyCleared = fields.value(QStringLiteral("softwareCleared"), false).toBool();
    bool removedInRaw = false;
    for (const QVariant &rv : fields.value(QStringLiteral("rawEdits")).toList()) {
      const QVariantMap rm = rv.toMap();
      if (rm.value(QStringLiteral("removed"), false).toBool() && isSoftwareRawEditEntry(rm)) {
        removedInRaw = true;
        break;
      }
    }
    if (!hasSoftware && !explicitlyCleared && !removedInRaw) {
      applyExifFieldEdits(doc, QVariantMap{{QStringLiteral("software"), defaultSoftware}});
    }
  } else if (exifMode == QLatin1String("preserve")) {
    applyExifFieldEdits(doc, QVariantMap{{QStringLiteral("software"), defaultSoftware}});
  }

  if (pixelsAutoOriented) {
    normalizeExifOrientationForExport(doc);
  } else {
    // Even when FFmpeg streams a large image directly, embedded thumbnails no longer match.
    doc.ifd1.clear();
    doc.thumbnailBytes.clear();
  }

  const int maxBytes =
      (format == QLatin1String("jpg") || format == QLatin1String("jpeg") || format == QLatin1String("jfif")) ? 65527
                                                                                                             : 0;
  out.tiffBytes = doc.isEmpty() ? QByteArray() : serializeTiffExif(doc, maxBytes);
  return out;
}

bool applyExportExif(const QVariantMap &opts, const QString &reqInput, const QString &snapSourcePath,
                     const QByteArray &snapSourceExifTiff, bool useExternalInput, const QString &format,
                     const QString &encodedPath, const QString &backendName, const QString &overrideSourcePath,
                     bool pixelsAutoOriented, QString *outError) {
  if (!canLosslesslyWriteExifFormat(format))
    return true;

  const PreparedExportMetadata meta =
      prepareExportMetadata(opts, reqInput, snapSourcePath, snapSourceExifTiff, useExternalInput, format, backendName,
                            overrideSourcePath, pixelsAutoOriented);

  auto rewriteEncodedFile = [&](const QByteArray &finalTiff, const AuxiliaryMetadata &aux, bool stripAll) -> bool {
    QFile encodedFile(encodedPath);
    if (!encodedFile.open(QIODevice::ReadOnly)) {
      if (outError)
        *outError = localizeText(QStringLiteral("无法读取编码临时文件"));
      return false;
    }
    const QByteArray raw = encodedFile.readAll();
    encodedFile.close();

    QByteArray patched;
    if (!injectMetadataIntoBytes(raw, format, finalTiff, aux, stripAll, patched, outError))
      return false;

    if (!encodedFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      if (outError)
        *outError = localizeText(QStringLiteral("无法写入元数据到临时文件"));
      return false;
    }
    const qint64 written = encodedFile.write(patched);
    const bool flushed = encodedFile.flush();
    encodedFile.close();
    if (written != patched.size() || !flushed) {
      if (outError)
        *outError = localizeText(QStringLiteral("写入临时文件失败（磁盘空间可能不足）"));
      return false;
    }
    return true;
  };

  // Clear mode still runs container scrubbing so encoder-emitted tags
  // (such as FFmpeg mjpeg COM=Lavc... or TIFF Software=Lavc...) are stripped.
  if (meta.clearMode) {
    return rewriteEncodedFile({}, AuxiliaryMetadata{}, true);
  }

  if (meta.tiffBytes.isEmpty() && meta.aux.isEmpty() && format != QLatin1String("jpg") &&
      format != QLatin1String("jpeg") && format != QLatin1String("jfif"))
    return true;
  return rewriteEncodedFile(meta.tiffBytes, meta.aux, false);
}

TempOutputFile makeTempOutput(const QString &outputPath, const QString &format, QString *errorMessage) {
  const QFileInfo targetInfo(outputPath);
  const QString directory = targetInfo.absolutePath();
  QString tempPath;
  {
    QTemporaryFile temp(directory + QStringLiteral("/.ffchan_exp_XXXXXX.") + tempOutputSuffix(format));
    if (!temp.open()) {
      if (errorMessage) {
        *errorMessage =
            localizeText(QStringLiteral("无法在目标目录创建临时文件：%1")).arg(QDir::toNativeSeparators(directory));
      }
      return {};
    }
    tempPath = temp.fileName();
    temp.setAutoRemove(false);
    temp.close();
  }
  return TempOutputFile(std::move(tempPath));
}

QString publishTemp(TempOutputFile &temp, const QString &outputPath, const QString &format) {
  if (commitTempOutput(temp.path(), outputPath)) {
    temp.release();
    return QString();
  }
  return localizeText(QStringLiteral("无法写出 %1 文件：%2"))
      .arg(formatLabel(format), QDir::toNativeSeparators(outputPath));
}

} // namespace image_export_detail
} // namespace FFChan
