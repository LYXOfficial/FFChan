#include "core/Localization.h"
#include "services/ImageService.h"
#include "services/image/ImageContainer.h"
#include "services/image/ImageExif.h"
#include "services/image/ImageInternal.h"

#include <QColor>
#include <QFileInfo>
#include <QImage>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace FFChan {

using namespace image_detail;

ImageService::ImageService(QObject *parent) : QObject(parent) {
  m_animTimer.setSingleShot(true);
  connect(&m_animTimer, &QTimer::timeout, this, [this]() {
    if (!m_animPlaying || m_animPreviewFrames.size() <= 1)
      return;
    m_animIndex = (m_animIndex + 1) % m_animPreviewFrames.size();
    m_previewBase = m_animPreviewFrames[m_animIndex];
    m_previewProcessed =
        m_lastPreviewOpts.isEmpty() ? m_previewBase : processImage(m_previewBase, m_lastPreviewOpts, true);
    m_previewRevision++;
    emit currentFrameChanged();
    emit previewChanged();
    const int delay =
        (m_animIndex < m_animDelaysMs.size() && m_animDelaysMs[m_animIndex] > 15) ? m_animDelaysMs[m_animIndex] : 80;
    m_animTimer.start(delay);
  });
}

QStringList ImageService::availableFormats() const {
  return {QStringLiteral("png"),  QStringLiteral("webp"), QStringLiteral("jpg"), QStringLiteral("jfif"),
          QStringLiteral("avif"), QStringLiteral("heic"), QStringLiteral("gif"), QStringLiteral("bmp"),
          QStringLiteral("ico"),  QStringLiteral("tiff"), QStringLiteral("tga"), QStringLiteral("ppm"),
          QStringLiteral("jp2"),  QStringLiteral("qoi"),  QStringLiteral("exr"), QStringLiteral("hdr")};
}

QVariantMap ImageService::sourceInfo() const {
  QVariantMap info;
  if (m_sourcePath.isEmpty() || m_sourceImage.isNull() || m_sourceWidth <= 0 || m_sourceHeight <= 0) {
    info[QStringLiteral("valid")] = false;
    return info;
  }
  const QFileInfo fi(m_sourcePath);
  const ImageContainerInfo container = probeImageContainer(m_sourcePath);
  const QString fmtLabel = !container.innerFormat.isEmpty()
                               ? container.innerFormat.toUpper()
                               : (!container.magicFormat.isEmpty() ? container.magicFormat.toUpper()
                                                                   : fi.suffix().toUpper());
  info[QStringLiteral("valid")] = true;
  info[QStringLiteral("fileName")] = fi.fileName();
  info[QStringLiteral("format")] = fmtLabel;
  info[QStringLiteral("extFormat")] = container.extFormat.toUpper();
  info[QStringLiteral("magicFormat")] = container.magicFormat.toUpper();
  info[QStringLiteral("innerFormat")] = container.innerFormat.toLower();
  info[QStringLiteral("formatMismatch")] = container.mismatch;
  info[QStringLiteral("isLivePhoto")] = container.isLivePhotoArchive || container.hasEmbeddedVideo;
  info[QStringLiteral("fileSize")] = fi.size();
  info[QStringLiteral("width")] = m_sourceWidth;
  info[QStringLiteral("height")] = m_sourceHeight;
  info[QStringLiteral("largeSource")] = m_largeSource;
  info[QStringLiteral("depth")] = m_origDepth > 0 ? m_origDepth : m_sourceImage.depth();
  info[QStringLiteral("hasAlpha")] = m_origHasAlpha;
  info[QStringLiteral("hasAlphaPixels")] = m_sourceHasAlphaPixels;
  info[QStringLiteral("isAnimated")] = m_animFrames.size() > 1;
  info[QStringLiteral("frameCount")] = qMax(1, static_cast<int>(m_animFrames.size()));
  info[QStringLiteral("loadedFrameCount")] = static_cast<int>(m_animFrames.size());
  info[QStringLiteral("sourceFrameCount")] = qMax(static_cast<int>(m_animFrames.size()), m_animTotalFrameCount);
  info[QStringLiteral("framesTruncated")] = m_animFramesTruncated;
  info[QStringLiteral("warning")] = m_loadWarning;
  int totalMs = 0;
  for (int d : m_animDelaysMs)
    totalMs += d;
  info[QStringLiteral("totalDurationMs")] = totalMs;
  return info;
}

void ImageService::activateLargeMode(const QString &filePath, const QSize &declaredSize, const QImage &preview) {
  m_animTimer.stop();
  m_animPlaying = false;
  m_animFrames.clear();
  m_animPreviewFrames.clear();
  m_animDelaysMs.clear();
  m_animIndex = 0;
  m_animTotalFrameCount = 1;
  m_animFramesTruncated = false;
  m_lastPreviewOpts.clear();
  m_strokes.clear();

  m_sourcePath = filePath;
  int width = declaredSize.width();
  int height = declaredSize.height();
  if (width <= 0 || height <= 0) {
    width = preview.width();
    height = preview.height();
  }
  // EXIF orientation may transpose the displayed image. Trust the preview's
  // aspect when it only matches the reciprocal of the header dimensions.
  if (preview.width() > 0 && preview.height() > 0 && width > 0 && height > 0) {
    const double declaredAspect = static_cast<double>(width) / height;
    const double previewAspect = static_cast<double>(preview.width()) / preview.height();
    if (qAbs(previewAspect - 1.0 / declaredAspect) < qAbs(previewAspect - declaredAspect)) {
      std::swap(width, height);
    }
  }
  m_sourceWidth = qMax(1, width);
  m_sourceHeight = qMax(1, height);
  m_largeSource = true;
  m_origDepth = preview.depth();
  m_origHasAlpha = preview.hasAlphaChannel();
  m_sourceHasAlphaPixels = imageHasTransparentPixels(preview);
  // Conversion-only mode keeps just the bounded preview in memory. The export
  // path re-reads the original file through FFmpeg, so the full-resolution
  // bitmap never has to be allocated in this process.
  m_sourceImage = preview;
  m_previewBase = preview;
  m_previewProcessed = preview;
  m_previewRevision++;
  m_loadWarning = localizeText(QStringLiteral("超大图片（%1×%2，%3）：已关闭编辑，仅支持格式转换与输出尺寸调整"))
                      .arg(m_sourceWidth)
                      .arg(m_sourceHeight)
                      .arg(formatPixelLabel(static_cast<qint64>(m_sourceWidth) * m_sourceHeight));
  // The pictures page shows the localized `pictures.largeMode.notice` for this
  // mode; a keyed duplicate banner would only repeat it in another language.
  m_loadWarningKey.clear();
  m_loadWarningArgs.clear();
  m_lastSuccess = true;
  m_lastMessage = m_loadWarning;

  {
    QByteArray exifTiff;
    ExifDocument exifDoc;
    readExifFromImageFile(filePath, exifTiff, exifDoc, true);
    m_sourceExifTiff = std::move(exifTiff);
    m_exifInfo = exifDocumentToVariantMap(exifDoc, filePath);
  }

  emit strokesChanged();
  emit sourceChanged();
  emit currentFrameChanged();
  emit animPlayingChanged();
  emit previewChanged();
  emit exifChanged();
  emit statusChanged();
}

bool ImageService::loadLargeImage(const QString &filePath, const QSize &declaredSize) {
  QImage preview;
  QString error;
  if (!decodeLargePreview(filePath, preview, &error)) {
    m_lastSuccess = false;
    m_lastMessage = error.isEmpty() ? localizeText(QStringLiteral("无法解码该图片文件")) : error;
    emit statusChanged();
    return false;
  }
  activateLargeMode(filePath, declaredSize, preview);
  return true;
}

bool ImageService::loadImage(const QString &filePath) {
  if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
    m_lastSuccess = false;
    m_lastMessage = localizeText(QStringLiteral("图片文件不存在"));
    emit statusChanged();
    return false;
  }

  const QString ext = QFileInfo(filePath).suffix().toLower();
  if (!isAllowedImageExt(ext)) {
    m_lastSuccess = false;
    m_lastMessage = localizeText(QStringLiteral("仅支持图片格式，无法导入音视频或文档"));
    emit statusChanged();
    return false;
  }

  // Header-only checks before any full-resolution allocation. Sources above the
  // editable budget take the conversion-only FFmpeg path; above the absolute
  // budget they are refused with a clear message.
  ensureProcessImageAllocationLimit();
  const qint64 editableBudget = maxEditablePixels();
  const qint64 absoluteBudget = maxSourcePixels();
  const QSize declaredSize = probeImageDimensions(filePath);
  const qint64 declaredPixels =
      declaredSize.isValid() ? static_cast<qint64>(declaredSize.width()) * declaredSize.height() : 0;
  if (declaredPixels > absoluteBudget) {
    m_lastSuccess = false;
    m_lastMessage = localizeText(QStringLiteral("图片尺寸过大（%1×%2），超过 %3的处理上限"))
                        .arg(declaredSize.width())
                        .arg(declaredSize.height())
                        .arg(formatPixelLabel(absoluteBudget));
    emit statusChanged();
    return false;
  }
  if (declaredPixels > editableBudget) {
    return loadLargeImage(filePath, declaredSize);
  }

  // Decode into local state first. A failed load must never leave the service
  // half-updated: the previously loaded image (including its animation state)
  // stays fully intact and QML keeps showing a consistent source.
  QImage decoded;
  QVector<QImage> animFrames;
  QVector<int> animDelays;
  QVector<QImage> animPreviewFrames;
  QString decodeError;
  bool framesTruncated = false;
  int totalFrameCount = 0;
  if (!decodeImageFile(filePath, decoded, animFrames, animDelays, &animPreviewFrames, &decodeError, &framesTruncated,
                       &totalFrameCount)) {
    m_lastSuccess = false;
    m_lastMessage = decodeError.isEmpty() ? localizeText(QStringLiteral("无法解码该图片文件")) : decodeError;
    emit statusChanged();
    return false;
  }

  const QString warning = framesTruncated
                              ? localizeText(QStringLiteral("动图帧数过多，仅加载前 %1 帧（共 %2 帧，内存上限 %3 MB）"))
                                    .arg(animFrames.size())
                                    .arg(totalFrameCount)
                                    .arg(animFrameBudgetBytes() / (1024 * 1024))
                              : QString();
  m_loadWarningKey = framesTruncated ? QStringLiteral("pictures.loadWarning.animTruncated") : QString();
  m_loadWarningArgs = framesTruncated ? QVariantList{static_cast<qlonglong>(animFrames.size()), totalFrameCount,
                                                     static_cast<qlonglong>(animFrameBudgetBytes() / (1024 * 1024))}
                                      : QVariantList();

  m_animTimer.stop();
  m_animPlaying = false;
  m_animFrames = std::move(animFrames);
  m_animDelaysMs = std::move(animDelays);
  m_animPreviewFrames = std::move(animPreviewFrames);
  m_animIndex = 0;
  m_animTotalFrameCount = totalFrameCount;
  m_animFramesTruncated = framesTruncated;
  m_lastPreviewOpts.clear();
  m_loadWarning = warning;

  m_sourcePath = filePath;
  m_sourceWidth = decoded.width();
  m_sourceHeight = decoded.height();
  m_largeSource = false;
  m_origDepth = decoded.depth();
  m_origHasAlpha = decoded.hasAlphaChannel();
  // Only the first frame is scanned: this drives UI visibility, while the export
  // path always honours the alpha fill option regardless.
  const QImage &alphaProbe = !m_animFrames.isEmpty() ? m_animFrames.first() : decoded;
  m_sourceHasAlphaPixels = imageHasTransparentPixels(alphaProbe);

  // A decoder that ignored the header (or lied about it) can still hand back an
  // over-budget bitmap. Never keep it: derive the bounded preview and switch to
  // conversion-only mode so the full-resolution buffer is released immediately.
  if (static_cast<qint64>(decoded.width()) * decoded.height() > editableBudget) {
    const QImage preview = decoded.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    activateLargeMode(filePath, decoded.size(), preview);
    return true;
  }

  m_sourceImage = decoded.convertToFormat(QImage::Format_ARGB32);
  m_strokes.clear();

  if (!m_animPreviewFrames.isEmpty()) {
    m_previewBase = m_animPreviewFrames.first();
  } else if (m_sourceImage.width() > 640 || m_sourceImage.height() > 640) {
    m_previewBase = m_sourceImage.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  } else {
    m_previewBase = m_sourceImage;
  }
  m_previewProcessed = m_previewBase;
  m_previewRevision++;
  m_lastSuccess = true;
  m_lastMessage = warning;

  m_animPlaying = (m_animPreviewFrames.size() > 1);
  if (m_animPlaying) {
    m_animTimer.start(m_animDelaysMs.value(0, 80));
  }

  {
    QByteArray exifTiff;
    ExifDocument exifDoc;
    readExifFromImageFile(filePath, exifTiff, exifDoc, true);
    m_sourceExifTiff = std::move(exifTiff);
    m_exifInfo = exifDocumentToVariantMap(exifDoc, filePath);
  }

  emit strokesChanged();
  emit sourceChanged();
  emit currentFrameChanged();
  emit animPlayingChanged();
  emit previewChanged();
  emit exifChanged();
  emit statusChanged();
  return true;
}

void ImageService::clearImage() {
  m_animTimer.stop();
  m_animPlaying = false;
  m_animFrames.clear();
  m_animPreviewFrames.clear();
  m_animDelaysMs.clear();
  m_animIndex = 0;
  m_animTotalFrameCount = 0;
  m_animFramesTruncated = false;
  m_lastPreviewOpts.clear();
  m_sourcePath.clear();
  m_sourceImage = QImage();
  m_sourceWidth = 0;
  m_sourceHeight = 0;
  m_largeSource = false;
  m_sourceHasAlphaPixels = false;
  m_previewBase = QImage();
  m_previewProcessed = QImage();
  m_strokes.clear();
  m_previewRevision++;
  m_lastMessage.clear();
  m_loadWarning.clear();
  m_loadWarningKey.clear();
  m_loadWarningArgs.clear();
  m_sourceExifTiff.clear();
  m_exifInfo.clear();
  m_lastSuccess = true;
  emit strokesChanged();
  emit sourceChanged();
  emit currentFrameChanged();
  emit animPlayingChanged();
  emit previewChanged();
  emit exifChanged();
  emit statusChanged();
}

void ImageService::setCurrentFrame(int frameIndex) {
  if (m_animPreviewFrames.isEmpty())
    return;
  const int clamped = qBound(0, frameIndex, static_cast<int>(m_animPreviewFrames.size()) - 1);
  if (m_animPlaying) {
    m_animTimer.stop();
    m_animPlaying = false;
    emit animPlayingChanged();
  }
  if (m_animIndex != clamped) {
    m_animIndex = clamped;
    m_previewBase = m_animPreviewFrames[m_animIndex];
    m_previewProcessed =
        m_lastPreviewOpts.isEmpty() ? m_previewBase : processImage(m_previewBase, m_lastPreviewOpts, true);
    m_previewRevision++;
    emit currentFrameChanged();
    emit previewChanged();
  }
}

void ImageService::setAnimPlaying(bool playing) {
  if (m_animPreviewFrames.size() <= 1) {
    if (m_animPlaying) {
      m_animTimer.stop();
      m_animPlaying = false;
      emit animPlayingChanged();
    }
    return;
  }
  if (m_animPlaying == playing)
    return;
  m_animPlaying = playing;
  if (m_animPlaying) {
    const int delay =
        (m_animIndex < m_animDelaysMs.size() && m_animDelaysMs[m_animIndex] > 15) ? m_animDelaysMs[m_animIndex] : 80;
    m_animTimer.start(delay);
  } else {
    m_animTimer.stop();
  }
  emit animPlayingChanged();
}

void ImageService::beginStroke(bool keep, double normX, double normY, double radiusNorm, bool smart,
                               double sensitivity) {
  MattingStroke s;
  s.keep = keep;
  s.smart = smart;
  s.sensitivity = qBound(0.05, sensitivity, 1.0);
  s.radiusNorm = qBound(0.0005, radiusNorm, 0.35);
  s.points.append(QPointF(qBound(0.0, normX, 1.0), qBound(0.0, normY, 1.0)));
  m_strokes.append(s);
  emit strokesChanged();
}

void ImageService::addStrokePoint(double normX, double normY) {
  if (m_strokes.isEmpty())
    return;
  const QPointF pt(qBound(0.0, normX, 1.0), qBound(0.0, normY, 1.0));
  const QPointF &prev = m_strokes.last().points.last();
  const double dx = pt.x() - prev.x();
  const double dy = pt.y() - prev.y();
  if (dx * dx + dy * dy < 1e-8)
    return;
  m_strokes.last().points.append(pt);
}

void ImageService::undoStroke() {
  if (m_strokes.isEmpty())
    return;
  m_strokes.removeLast();
  emit strokesChanged();
}

void ImageService::clearStrokes() {
  if (m_strokes.isEmpty())
    return;
  m_strokes.clear();
  emit strokesChanged();
}

void ImageService::updatePreview(const QVariantMap &opts) {
  if (m_previewBase.isNull())
    return;
  m_lastPreviewOpts = opts;
  // Large sources only support axis-aligned ±90°/180° rotation and H/V flip
  // (plus format/size), so reflect those exact transforms on the bounded preview.
  if (m_largeSource) {
    const double rawRot = opts.value(QStringLiteral("rotateDeg"), 0.0).toDouble();
    const double nearestQuarter = qRound(rawRot / 90.0) * 90.0;
    const double snappedDeg =
        (!qFuzzyIsNull(rawRot) && std::abs(rawRot - nearestQuarter) < 1e-6) ? nearestQuarter : 0.0;
    const bool flipH = opts.value(QStringLiteral("flipH"), false).toBool();
    const bool flipV = opts.value(QStringLiteral("flipV"), false).toBool();
    m_previewProcessed =
        (qFuzzyIsNull(snappedDeg) && !flipH && !flipV)
            ? m_previewBase
            : applyTransform(m_previewBase, snappedDeg, flipH, flipV, false, false, true, QStringLiteral("neighbor"));
  } else {
    m_previewProcessed = processImage(m_previewBase, opts, true);
  }
  m_previewRevision++;
  emit previewChanged();
}

QColor ImageService::pickColorAt(double normX, double normY) const {
  const QImage &ref = m_previewBase.isNull() ? m_sourceImage : m_previewBase;
  if (ref.isNull())
    return QColor("#ffffff");
  const int x = qBound(0, static_cast<int>(normX * ref.width()), ref.width() - 1);
  const int y = qBound(0, static_cast<int>(normY * ref.height()), ref.height() - 1);
  return ref.pixelColor(x, y);
}

QImage ImageService::currentPreview(bool original) const {
  if (original)
    return m_previewBase;
  return m_previewProcessed.isNull() ? m_previewBase : m_previewProcessed;
}

ImageService::ExportSnapshot ImageService::captureExportSnapshot() const {
  ExportSnapshot snap;
  snap.sourcePath = m_sourcePath;
  snap.sourceImage = m_sourceImage;
  snap.animFrames = m_animFrames;
  snap.animDelaysMs = m_animDelaysMs;
  snap.animIndex = m_animIndex;
  snap.strokes = m_strokes;
  snap.largeSource = m_largeSource;
  snap.sourceExifTiff = m_sourceExifTiff;
  return snap;
}

QVariantMap ImageService::readExifFromFile(const QString &filePath) const {
  QByteArray tiff;
  ExifDocument doc;
  readExifFromImageFile(filePath, tiff, doc, true);
  return exifDocumentToVariantMap(doc, filePath);
}

QVariantMap ImageService::inspectStreamCopySupport(const QStringList &paths) const {
  QVariantMap res;
  res[QStringLiteral("supported")] = false;
  res[QStringLiteral("hasMismatch")] = false;
  res[QStringLiteral("mismatchExt")] = QString();
  res[QStringLiteral("mismatchMagic")] = QString();
  res[QStringLiteral("hasLivePhoto")] = false;
  res[QStringLiteral("unsupportedFormat")] = QString();
  if (paths.isEmpty())
    return res;

  bool allSupported = true;
  bool anyMismatch = false;
  bool anyLivePhoto = false;
  QString mismatchExt, mismatchMagic, unsupportedFmt;
  for (const QString &p : paths) {
    if (p.isEmpty())
      continue;
    const ImageContainerInfo info = probeImageContainer(p);
    if (info.isLivePhotoArchive) {
      anyLivePhoto = true;
      allSupported = false;
    }
    if (info.mismatch) {
      anyMismatch = true;
      allSupported = false;
      if (mismatchExt.isEmpty()) {
        mismatchExt = info.extFormat.toUpper();
        mismatchMagic = info.magicFormat.toUpper();
      }
    }
    if (!info.losslessSupported) {
      allSupported = false;
      if (unsupportedFmt.isEmpty())
        unsupportedFmt = (!info.magicFormat.isEmpty() ? info.magicFormat : info.extFormat).toUpper();
    }
  }
  res[QStringLiteral("supported")] = allSupported;
  res[QStringLiteral("hasMismatch")] = anyMismatch;
  res[QStringLiteral("mismatchExt")] = mismatchExt;
  res[QStringLiteral("mismatchMagic")] = mismatchMagic;
  res[QStringLiteral("hasLivePhoto")] = anyLivePhoto;
  res[QStringLiteral("unsupportedFormat")] = unsupportedFmt;
  return res;
}

bool ImageService::saveExifLossless(const QString &targetPath, const QVariantMap &fields, bool clearAll) {
  if (m_sourcePath.isEmpty() || !QFileInfo::exists(m_sourcePath)) {
    m_lastSuccess = false;
    m_lastMessage = localizeText(QStringLiteral("尚未加载图片"));
    emit statusChanged();
    return false;
  }

  const QString effectiveTarget = targetPath.isEmpty() ? m_sourcePath : targetPath;
  QByteArray tiffBytes;
  if (!clearAll) {
    ExifDocument doc;
    if (!m_sourceExifTiff.isEmpty()) {
      parseTiffExif(m_sourceExifTiff, doc, false);
    }
    applyExifFieldEdits(doc, fields);
    if (!doc.isEmpty()) {
      const ImageContainerInfo probe = probeImageContainer(m_sourcePath);
      const int maxBytes = (probe.magicFormat == QLatin1String("jpg")) ? 65527 : 0;
      tiffBytes = serializeTiffExif(doc, maxBytes);
    }
  }

  QString error;
  if (!writeExifLosslessToFile(m_sourcePath, effectiveTarget, tiffBytes, clearAll, &error)) {
    m_lastSuccess = false;
    m_lastMessage = error.isEmpty() ? localizeText(QStringLiteral("EXIF 写入失败")) : error;
    emit statusChanged();
    return false;
  }

  const QString srcCanon = QFileInfo(m_sourcePath).canonicalFilePath();
  const QString dstCanon = QFileInfo(effectiveTarget).canonicalFilePath();
  const bool savedInPlace = (!srcCanon.isEmpty() && srcCanon == dstCanon) || (effectiveTarget == m_sourcePath);
  if (savedInPlace) {
    QByteArray newTiff;
    ExifDocument newDoc;
    readExifFromImageFile(m_sourcePath, newTiff, newDoc, false);
    m_sourceExifTiff = std::move(newTiff);
    m_exifInfo = exifDocumentToVariantMap(newDoc, m_sourcePath);
    emit exifChanged();
  }

  m_lastSuccess = true;
  m_lastMessage = clearAll ? localizeText(QStringLiteral("已无损清除 EXIF 信息"))
                           : localizeText(QStringLiteral("已无损保存 EXIF 信息"));
  emit statusChanged();
  return true;
}

QImage ImagePreviewProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
  if (!m_service)
    return {};
  const bool wantOriginal = id.startsWith(QStringLiteral("original"));
  QImage img = m_service->currentPreview(wantOriginal);
  if (img.isNull())
    return {};
  if (requestedSize.isValid() && !requestedSize.isEmpty()) {
    img = img.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  if (size)
    *size = img.size();
  return img;
}

} // namespace FFChan
