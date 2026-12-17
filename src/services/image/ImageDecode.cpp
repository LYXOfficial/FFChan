#include "core/Localization.h"
#include "services/ImageService.h"
#include "services/image/ImageContainer.h"
#include "services/image/ImageExif.h"
#include "services/image/ImageInternal.h"
#include "core/ToolOutputCleanup.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QVector>

#include <memory>
#include <utility>

namespace FFChan {

using namespace image_detail;

namespace {

// Qt's PNG and WebP image handlers do not report EXIF Orientation via
// QImageReader::transformation(), whereas JPEG/TIFF report it and
// AVIF/HEIC/JXL plugins apply orientation internally while reporting
// TransformationNone. Only apply the raw-EXIF fallback to PNG and WebP so
// already-oriented AVIF images are never rotated twice.
QImageIOHandler::Transformations exifOrientationFallback(const QString &filePath, const QByteArray &readerFormat,
                                                         QImageIOHandler::Transformations qtTransform) {
  if (qtTransform != QImageIOHandler::TransformationNone)
    return QImageIOHandler::TransformationNone;
  const QByteArray fmt = readerFormat.toLower();
  if (fmt != "png" && fmt != "webp")
    return QImageIOHandler::TransformationNone;
  switch (readExifOrientationFromFile(filePath)) {
  case 2:
    return QImageIOHandler::TransformationMirror;
  case 3:
    return QImageIOHandler::TransformationRotate180;
  case 4:
    return QImageIOHandler::TransformationFlip;
  case 5:
    return QImageIOHandler::TransformationMirrorAndRotate90;
  case 6:
    return QImageIOHandler::TransformationRotate90;
  case 7:
    return QImageIOHandler::TransformationFlipAndRotate90;
  case 8:
    return QImageIOHandler::TransformationRotate270;
  default:
    return QImageIOHandler::TransformationNone;
  }
}

} // namespace

bool ImageService::decodeImageFile(const QString &filePath, QImage &outStatic, QVector<QImage> &outAnimFrames,
                                   QVector<int> &outAnimDelays, QVector<QImage> *outPreviewFrames, QString *outError,
                                   bool *outFramesTruncated, int *outTotalFrameCount) const {
  outStatic = QImage();
  outAnimFrames.clear();
  outAnimDelays.clear();
  if (outPreviewFrames)
    outPreviewFrames->clear();
  if (outFramesTruncated)
    *outFramesTruncated = false;
  if (outTotalFrameCount)
    *outTotalFrameCount = 0;
  auto fail = [&](const QString &message) {
    if (outError)
      *outError = message;
    outStatic = QImage();
    outAnimFrames.clear();
    outAnimDelays.clear();
    if (outPreviewFrames)
      outPreviewFrames->clear();
    return false;
  };

  if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
    return fail(localizeText(QStringLiteral("图片文件不存在")));
  }

  std::unique_ptr<QTemporaryFile> livePhotoTemp;
  QString liveError;
  const QString effectivePath = resolveImageInputFile(filePath, livePhotoTemp, nullptr, &liveError);
  if (effectivePath.isEmpty()) {
    return fail(liveError.isEmpty() ? localizeText(QStringLiteral("无法解码该图片文件")) : liveError);
  }

  ensureProcessImageAllocationLimit();

  QImage img;
  QImageReader reader(effectivePath);
  reader.setAutoTransform(true);

  // Budget the declared dimensions before Qt allocates a full-size buffer. The
  // reader size can be invalid for a few exotic formats; those are decoded and
  // checked afterwards instead of being rejected blindly.
  const QSize declaredSize = reader.size();
  const bool declaredValid = declaredSize.isValid() && declaredSize.width() > 0 && declaredSize.height() > 0;
  const qint64 sourcePixelBudget = maxSourcePixels();
  if (declaredValid && static_cast<qint64>(declaredSize.width()) * declaredSize.height() > sourcePixelBudget) {
    return fail(localizeText(QStringLiteral("图片尺寸过大（%1×%2），超过 %3的处理上限"))
                    .arg(declaredSize.width())
                    .arg(declaredSize.height())
                    .arg(formatPixelLabel(sourcePixelBudget)));
  }

  const QImageIOHandler::Transformations fallbackTransform =
      exifOrientationFallback(effectivePath, reader.format(), reader.transformation());
  const int declaredFrameCount = reader.supportsAnimation() ? reader.imageCount() : 0;
  if (reader.supportsAnimation() && declaredFrameCount > 1) {
    const int maxFrames = qMin(declaredFrameCount, 240);
    const qint64 frameBudget = animFrameBudgetBytes();
    qint64 retainedBytes = 0;
    const qint64 declaredFrameBytes =
        declaredValid ? static_cast<qint64>(declaredSize.width()) * declaredSize.height() * 4 : -1;
    bool truncated = false;
    for (int i = 0; i < maxFrames; ++i) {
      // Stop before decoding a frame that would not fit the retained budget.
      if (declaredFrameBytes > 0) {
        if (outAnimFrames.isEmpty()) {
          if (declaredFrameBytes > frameBudget) {
            return fail(localizeText(QStringLiteral("动图单帧过大（%1×%2），超过 %3 MB 的内存预算"))
                            .arg(declaredSize.width())
                            .arg(declaredSize.height())
                            .arg(frameBudget / (1024 * 1024)));
          }
        } else if (retainedBytes + declaredFrameBytes > frameBudget) {
          truncated = true;
          break;
        }
      }
      QImage frame = reader.read();
      if (frame.isNull())
        break;
      if (fallbackTransform != QImageIOHandler::TransformationNone)
        frame = applyImageTransformation(frame, fallbackTransform);
      const qint64 frameBytes = static_cast<qint64>(frame.width()) * frame.height() * 4;
      if (outAnimFrames.isEmpty()) {
        if (frameBytes > frameBudget) {
          return fail(localizeText(QStringLiteral("动图单帧过大（%1×%2），超过 %3 MB 的内存预算"))
                          .arg(frame.width())
                          .arg(frame.height())
                          .arg(frameBudget / (1024 * 1024)));
        }
      } else if (retainedBytes + frameBytes > frameBudget) {
        truncated = true;
        break;
      }
      QImage argb = frame.convertToFormat(QImage::Format_ARGB32);
      if (argb.isNull())
        break;
      retainedBytes += frameBytes;
      outAnimFrames.append(argb);
      if (outPreviewFrames) {
        QImage pv = (argb.width() > 640 || argb.height() > 640)
                        ? argb.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                        : argb;
        outPreviewFrames->append(pv);
      }
      int d = reader.nextImageDelay();
      if (d < 20)
        d = 80;
      outAnimDelays.append(d);
    }
    if (outFramesTruncated)
      *outFramesTruncated = truncated;
    if (outTotalFrameCount) {
      *outTotalFrameCount = qMax(declaredFrameCount, static_cast<int>(outAnimFrames.size()));
    }
    if (!outAnimFrames.isEmpty()) {
      img = outAnimFrames.first();
    }
  } else {
    img = reader.read();
    if (!img.isNull() && fallbackTransform != QImageIOHandler::TransformationNone)
      img = applyImageTransformation(img, fallbackTransform);
    if (!img.isNull() && outTotalFrameCount)
      *outTotalFrameCount = 1;
    if (!img.isNull() && static_cast<qint64>(img.width()) * img.height() > sourcePixelBudget) {
      return fail(localizeText(QStringLiteral("图片尺寸过大（%1×%2），超过 %3的处理上限"))
                      .arg(img.width())
                      .arg(img.height())
                      .arg(formatPixelLabel(sourcePixelBudget)));
    }
  }

  if (img.isNull()) {
    // Fallback: decode uncommon image formats (AVIF/HEIC/EXR/TGA/QOI/JP2) via FFmpeg
    QTemporaryFile tmp(QDir::tempPath() + "/ffchan_dec_XXXXXX.png");
    if (tmp.open()) {
      const QString tmpName = tmp.fileName();
      tmp.close();
      QProcess proc;
      proc.start(resolvedFFmpegPath(), QStringList() << "-y" << "-i" << effectivePath << "-frames:v" << "1" << tmpName);
      if (proc.waitForFinished(5000) && proc.exitCode() == 0) {
        img.load(tmpName);
      }
      if (img.isNull()) {
        const QString heifConvert = QStandardPaths::findExecutable(QStringLiteral("heif-convert"));
        if (!heifConvert.isEmpty()) {
          QProcess hproc;
          hproc.start(heifConvert, QStringList() << effectivePath << tmpName);
          if (hproc.waitForFinished(8000) && hproc.exitCode() == 0) {
            img.load(tmpName);
          }
        }
      }
      if (!img.isNull() && outTotalFrameCount && *outTotalFrameCount == 0)
        *outTotalFrameCount = 1;
    }
  }

  if (img.isNull()) {
    const ImageContainerInfo container = probeImageContainer(effectivePath);
    if (container.mismatch && !container.magicFormat.isEmpty()) {
      return fail(localizeText(QStringLiteral("无法解码该图片文件（扩展名为 %1，实际容器为 %2）"))
                      .arg(container.extFormat.toUpper(), container.magicFormat.toUpper()));
    }
    return fail(localizeText(QStringLiteral("无法解码该图片文件")));
  }
  outStatic = std::move(img);
  return true;
}

QSize ImageService::probeImageDimensions(const QString &filePath) const {
  std::unique_ptr<QTemporaryFile> livePhotoTemp;
  const QString effectivePath = resolveImageInputFile(filePath, livePhotoTemp);
  if (effectivePath.isEmpty())
    return {};

  QImageReader reader(effectivePath);
  QSize declared = reader.size();
  if (declared.isValid() && declared.width() > 0 && declared.height() > 0) {
    // Report the orientation-corrected (display) size so preview, UI metadata
    // and FFmpeg output-size math all agree for EXIF-rotated sources. Any
    // transformation carrying the Rotate90 flag (4..7) transposes the axes.
    const QImageIOHandler::Transformations qtTransform = reader.transformation();
    const QImageIOHandler::Transformations effTransform =
        (qtTransform != QImageIOHandler::TransformationNone)
            ? qtTransform
            : exifOrientationFallback(effectivePath, reader.format(), qtTransform);
    if (effTransform.testFlag(QImageIOHandler::TransformationRotate90)) {
      declared.transpose();
    }
    return declared;
  }

  // QImageReader cannot always report dimensions (AVIF/HEIC/EXR variants), so
  // ask FFprobe for the header values. This still never decodes the bitmap.
  QProcess proc;
  if (!startProcess(proc, resolvedFFprobePath(),
                    QStringList{QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-select_streams"),
                                QStringLiteral("v:0"), QStringLiteral("-show_entries"),
                                QStringLiteral("stream=width,height"), QStringLiteral("-of"),
                                QStringLiteral("csv=p=0:s=x"), effectivePath},
                    nullptr)) {
    return {};
  }
  if (!proc.waitForFinished(8000) || proc.exitCode() != 0)
    return {};
  const QString out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
  const QString first = out.split(QLatin1Char('\n')).value(0).trimmed();
  const QStringList parts = first.split(QLatin1Char('x'), Qt::SkipEmptyParts);
  if (parts.size() >= 2) {
    const int w = parts.at(0).trimmed().toInt();
    const int h = parts.at(1).trimmed().toInt();
    if (w > 0 && h > 0)
      return QSize(w, h);
  }
  return {};
}

bool ImageService::isLargeImage(const QString &filePath) const {
  if (filePath.isEmpty())
    return false;
  const QSize size = probeImageDimensions(filePath);
  if (!size.isValid() || size.width() <= 0 || size.height() <= 0)
    return false;
  return static_cast<qint64>(size.width()) * size.height() > maxEditablePixels();
}

bool ImageService::decodeLargePreview(const QString &filePath, QImage &outPreview, QString *outError) const {
  outPreview = QImage();

  std::unique_ptr<QTemporaryFile> livePhotoTemp;
  const QString effectivePath = resolveImageInputFile(filePath, livePhotoTemp, nullptr, outError);
  if (effectivePath.isEmpty())
    return false;

  // Preferred path: Qt decodes the first frame directly at the preview size.
  // Some handlers ignore setScaledSize internally, but the retained image is
  // still bounded; the fallback below covers formats that fail entirely.
  const QSize rawSize = QImageReader(effectivePath).size();
  if (rawSize.isValid() && rawSize.width() > 0 && rawSize.height() > 0) {
    QImageReader reader(effectivePath);
    // Scale the raw bitmap, then apply EXIF orientation ourselves: Qt's
    // autoTransform + scaledSize combination transposes the aspect ratio.
    reader.setAutoTransform(false);
    QSize target = rawSize;
    if (rawSize.width() > 640 || rawSize.height() > 640)
      target = rawSize.scaled(QSize(640, 640), Qt::KeepAspectRatio);
    reader.setScaledSize(target);
    // Capture reader.format() before read(): some Qt handlers (e.g. PNG) clear
    // their detected format string once the stream reaches EOF.
    const QByteArray readerFormat = reader.format();
    QImage img = reader.read();
    if (!img.isNull()) {
      const QImageIOHandler::Transformations qtTransform = reader.transformation();
      const QImageIOHandler::Transformations effTransform =
          (qtTransform != QImageIOHandler::TransformationNone)
              ? qtTransform
              : exifOrientationFallback(effectivePath, readerFormat, qtTransform);
      outPreview = applyImageTransformation(img, effTransform);
      return true;
    }
  }

  QTemporaryFile tmp(QDir::tempPath() + QStringLiteral("/ffchan_large_prev_XXXXXX.png"));
  if (!tmp.open()) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法创建超大图片预览的临时文件"));
    return false;
  }
  const QString tmpName = tmp.fileName();
  tmp.close();

  QProcess proc;
  QString procError;
  const QStringList args{QStringLiteral("-y"),
                         QStringLiteral("-i"),
                         effectivePath,
                         QStringLiteral("-frames:v"),
                         QStringLiteral("1"),
                         QStringLiteral("-vf"),
                         QStringLiteral("scale=640:640:force_original_aspect_ratio=decrease"),
                         tmpName};
  if (!startProcess(proc, resolvedFFmpegPath(), args, &procError)) {
    if (outError)
      *outError = std::move(procError);
    return false;
  }
  if (!proc.waitForFinished(60000) || proc.exitCode() != 0) {
    if (outError) {
      *outError = proc.exitCode() != 0
                      ? localizeText(QStringLiteral("生成超大图片预览失败：%1"))
                            .arg(cleanEngineOutput(QString::fromUtf8(proc.readAllStandardError())).left(240))
                      : localizeText(QStringLiteral("生成超大图片预览超时"));
    }
    return false;
  }
  if (!outPreview.load(tmpName)) {
    if (outError)
      *outError = localizeText(QStringLiteral("超大图片预览解码失败"));
    return false;
  }
  return true;
}

} // namespace FFChan
