#include "core/Localization.h"
#include "services/image/ImageInternal.h"
#ifndef FFCHAN_MOBILE
#include "app/Settings.h"
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QProcess>
#include <QTransform>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace FFChan {
namespace image_detail {

namespace {

// Full-resolution editing is capped at 144 MP: decoding, every filter pass and
// the export pipeline keep several ARGB32 copies of the bitmap alive, so beyond
// this budget the UI switches to conversion-only mode instead.
constexpr qint64 kMaxEditablePixels = 144000000;
// Hard ceiling for conversion-only sources. FFmpeg decodes/scales these in a
// child process and the application itself only keeps a <=640 px preview, so
// the old 160 MP in-process ceiling no longer applies. 400 MP covers current
// 200 MP sensor output and large stitched panoramas while still bounding the
// FFmpeg frame buffers to a few gigabytes.
constexpr qint64 kMaxSourcePixels = 400000000;
// Total retained memory for animated frames. Frames beyond the budget are
// dropped (the UI keeps working with the frames that fit) and the load reports
// a warning instead of silently ballooning to gigabytes.
constexpr qint64 kDefaultAnimFrameBudgetBytes = 512LL * 1024 * 1024;
// Maximum decoded image size Qt is allowed to allocate. Qt's default 256 MiB
// rejects valid 12000x12000 inputs (576 MB as ARGB32), which the application
// explicitly supports, so the process-wide limit is raised exactly once.
constexpr int kProcessAllocationLimitMiB = 1024;
} // namespace

// The UI hides the "transparent background replacement" controls for opaque
// pictures, so we need to know whether any pixel is actually translucent - a
// PNG with an alpha channel but 100% opaque content must count as opaque.
bool imageHasTransparentPixels(const QImage &img) {
  if (img.isNull() || !img.hasAlphaChannel())
    return false;
  const QImage argb = img.format() == QImage::Format_ARGB32 || img.format() == QImage::Format_ARGB32_Premultiplied
                          ? img
                          : img.convertToFormat(QImage::Format_ARGB32);
  for (int y = 0; y < argb.height(); ++y) {
    const QRgb *line = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
    for (int x = 0; x < argb.width(); ++x) {
      if (qAlpha(line[x]) != 255)
        return true;
    }
  }
  return false;
}

qint64 maxSourcePixels() {
  // Test/QA hook: the unit test shrinks the budget to 1000 pixels so the
  // rejection path is covered without crafting a 400 MP image.
  bool ok = false;
  const int overridePixels = qEnvironmentVariableIntValue("FFCHAN_MAX_SOURCE_PIXELS", &ok);
  if (ok && overridePixels > 0)
    return overridePixels;
  return kMaxSourcePixels;
}

qint64 maxEditablePixels() {
  // Test/QA hook: forces conversion-only mode on a small fixture.
  bool ok = false;
  const int overridePixels = qEnvironmentVariableIntValue("FFCHAN_MAX_EDITABLE_PIXELS", &ok);
  if (ok && overridePixels > 0)
    return overridePixels;
  return kMaxEditablePixels;
}

qint64 animFrameBudgetBytes() {
  // Test/QA hook: lets the unit tests exercise the truncation path with a tiny
  // budget instead of allocating half a gigabyte of frames.
  bool ok = false;
  const int overrideMb = qEnvironmentVariableIntValue("FFCHAN_ANIM_FRAME_BUDGET_MB", &ok);
  if (ok && overrideMb > 0)
    return static_cast<qint64>(overrideMb) * 1024 * 1024;
  return kDefaultAnimFrameBudgetBytes;
}

void ensureProcessImageAllocationLimit() {
  // Function-local static => executed exactly once, thread-safely. Several
  // ImageService instances (preview + export snapshots) share the same process
  // limit, so setting it on every decode was a redundant global side effect.
  static const bool applied = [] {
    if (QImageReader::allocationLimit() > 0 && QImageReader::allocationLimit() < kProcessAllocationLimitMiB) {
      QImageReader::setAllocationLimit(kProcessAllocationLimitMiB);
    }
    return true;
  }();
  Q_UNUSED(applied);
}

bool startProcess(QProcess &proc, const QString &program, const QStringList &args, QString *errorMessage) {
  proc.start(program, args);
  if (proc.waitForStarted(5000))
    return true;
  if (errorMessage) {
    *errorMessage =
        localizeText(QStringLiteral("无法启动 %1：%2"))
            .arg(program, proc.errorString().isEmpty() ? localizeText(QStringLiteral("未知错误")) : proc.errorString());
  }
  return false;
}

// Builds a user-facing failure message that is never empty. Exited/ crashed
// encoder processes contribute their stderr tail; a missing FFmpeg binary or a
// timeout gets an explicit, actionable message instead of an empty string.
QString processFailureMessage(QProcess &proc, const QString &toolLabel, bool timedOut) {
  if (proc.error() == QProcess::FailedToStart) {
    return localizeText(QStringLiteral("无法启动 %1，请检查设置中的路径")).arg(toolLabel);
  }
  if (proc.state() != QProcess::NotRunning) {
    proc.kill();
    proc.waitForFinished(2000);
  }
  const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
  if (!err.isEmpty())
    return err.right(240);
  if (timedOut)
    return localizeText(QStringLiteral("%1 执行超时")).arg(toolLabel);
  return localizeText(QStringLiteral("%1 执行失败（退出码 %2）")).arg(toolLabel).arg(proc.exitCode());
}

QString tempOutputSuffix(const QString &format) {
  if (format == QLatin1String("jpg") || format == QLatin1String("jpeg") || format == QLatin1String("jfif"))
    return QStringLiteral("jpg");
  if (format.isEmpty())
    return QStringLiteral("png");
  return format;
}

// Replaces targetPath with tempPath. QFile::rename does not overwrite an
// existing file on every platform (notably Windows), so retry once after
// removing the old target. The freshly encoded temp file is still intact if the
// second rename fails, and the caller reports the error.
bool commitTempOutput(const QString &tempPath, const QString &targetPath) {
  if (QFile::rename(tempPath, targetPath))
    return true;
  const QFileInfo targetInfo(targetPath);
  // Never delete a directory the user picked as the output path.
  if (targetInfo.isDir())
    return false;
  if (targetInfo.exists() && QFile::remove(targetPath)) {
    return QFile::rename(tempPath, targetPath);
  }
  return false;
}

// Estimates the final exported size after crop/rotation/resize. Used to reject
// absurd canvas requests (D30) before touching any multi-hundred-MB buffer.
QSize estimateExportSize(const QSize &sourceSize, const QVariantMap &opts) {
  double w = sourceSize.width();
  double h = sourceSize.height();
  if (opts.value(QStringLiteral("cropEnabled"), false).toBool()) {
    const double cw = qBound(0.0, opts.value(QStringLiteral("cropW"), 1.0).toDouble(), 1.0);
    const double ch = qBound(0.0, opts.value(QStringLiteral("cropH"), 1.0).toDouble(), 1.0);
    w *= qMax(0.0, cw);
    h *= qMax(0.0, ch);
  }
  w = qMax(1.0, w);
  h = qMax(1.0, h);

  const double rotate = opts.value(QStringLiteral("rotateDeg"), 0.0).toDouble();
  const bool rotateScale = opts.value(QStringLiteral("rotateScale"), false).toBool();
  const bool rotateCropOverflow = opts.value(QStringLiteral("rotateCropOverflow"), true).toBool();
  if (!qFuzzyIsNull(rotate)) {
    const double nearestQuarter = qRound(rotate / 90.0) * 90.0;
    if (std::abs(rotate - nearestQuarter) < 1e-6) {
      if (qAbs(qRound(rotate / 90.0)) % 2 == 1)
        std::swap(w, h);
    } else if (!rotateScale && !rotateCropOverflow) {
      const double rad = qDegreesToRadians(rotate);
      const double c = qAbs(qCos(rad));
      const double s = qAbs(qSin(rad));
      const double rw = w * c + h * s;
      const double rh = w * s + h * c;
      w = rw;
      h = rh;
    }
  }

  const QString scaleMode = opts.value(QStringLiteral("scaleMode"), QStringLiteral("exact")).toString();
  if (scaleMode == QLatin1String("percent")) {
    const int pct = qBound(1, opts.value(QStringLiteral("scalePercent"), 100).toInt(), 800);
    w *= pct / 100.0;
    h *= pct / 100.0;
  } else if (scaleMode == QLatin1String("maxLongEdge")) {
    const int maxEdge = opts.value(QStringLiteral("maxLongEdge"), 0).toInt();
    const double longest = qMax(w, h);
    if (maxEdge > 0 && longest > maxEdge) {
      const double ratio = maxEdge / longest;
      w *= ratio;
      h *= ratio;
    }
  } else {
    const int targetW = opts.value(QStringLiteral("width"), 0).toInt();
    const int targetH = opts.value(QStringLiteral("height"), 0).toInt();
    if (targetW > 0 || targetH > 0) {
      int outW = targetW;
      int outH = targetH;
      if (outW > 0 && outH <= 0) {
        outH = qMax(1, qRound(h * outW / w));
      } else if (outH > 0 && outW <= 0) {
        outW = qMax(1, qRound(w * outH / h));
      }
      if (outW > 0 && outH > 0) {
        w = outW;
        h = outH;
      }
    }
  }
  return QSize(qMax(1, qCeil(w)), qMax(1, qCeil(h)));
}

bool validateExportSize(const QSize &sourceSize, const QVariantMap &opts, QString *errorMessage) {
  const QSize estimated = estimateExportSize(sourceSize, opts);
  const qint64 pixels = static_cast<qint64>(estimated.width()) * estimated.height();
  if (pixels <= kMaxExportPixels)
    return true;
  if (errorMessage) {
    *errorMessage =
        localizeText(QStringLiteral("目标尺寸过大（%1×%2，约 %3），单张图片最多支持 %4，请减小导出尺寸"))
            .arg(estimated.width())
            .arg(estimated.height())
            .arg(formatPixelLabel(pixels), formatPixelLabel(kMaxExportPixels));
  }
  return false;
}

QString formatPixelLabel(qint64 pixels) {
  const QString lang = interfaceLanguage().trimmed().toLower();
  const bool isZh = lang.isEmpty() || lang.startsWith(QLatin1String("zh"));
  auto trimDecimal = [](double val, int decimals) {
    QString s = QString::number(val, 'f', decimals);
    if (s.contains(QLatin1Char('.'))) {
      while (s.endsWith(QLatin1Char('0')))
        s.chop(1);
      if (s.endsWith(QLatin1Char('.')))
        s.chop(1);
    }
    return s;
  };
  if (isZh) {
    if (pixels >= 100000000)
      return QStringLiteral("%1 亿像素").arg(trimDecimal(pixels / 100000000.0, 2));
    if (pixels >= 10000)
      return QStringLiteral("%1 万像素").arg(pixels / 10000);
    return QStringLiteral("%1 像素").arg(pixels);
  }
  if (pixels >= 1000000)
    return QStringLiteral("%1 MP").arg(trimDecimal(pixels / 1000000.0, 1));
  if (pixels >= 1000)
    return QStringLiteral("%1 K pixels").arg(pixels / 1000);
  return QStringLiteral("%1 pixels").arg(pixels);
}

QString formatLabel(const QString &format) {
  if (format == QLatin1String("jpg") || format == QLatin1String("jpeg"))
    return QStringLiteral("JPG");
  return format.toUpper();
}

// Map FFChan's Qt scaling algorithm ids onto FFmpeg's swscale flags. Lanczos is
// the default because large images are usually downscaled for sharing and it
// keeps more detail than bilinear/bicubic at high reduction ratios.
QString ffmpegScaleFlags(const QString &algo) {
  if (algo == QLatin1String("neighbor") || algo == QLatin1String("single_pixel"))
    return QStringLiteral("neighbor");
  if (algo == QLatin1String("box_average") || algo == QLatin1String("area"))
    return QStringLiteral("area");
  if (algo == QLatin1String("bilinear"))
    return QStringLiteral("bilinear");
  if (algo == QLatin1String("bicubic"))
    return QStringLiteral("bicubic");
  if (algo == QLatin1String("spline"))
    return QStringLiteral("spline");
  return QStringLiteral("lanczos");
}

// QImage::flipped() only exists since Qt 6.9; the Windows/macOS/Linux CI kits
// still ship Qt 6.8, so fall back to the equivalent mirrored() call there.
// Both branches produce identical pixels.
QImage flippedImage(const QImage &image, Qt::Orientations orientations) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
  return image.flipped(orientations);
#else
  return image.mirrored(orientations.testFlag(Qt::Horizontal), orientations.testFlag(Qt::Vertical));
#endif
}

// Apply the EXIF/container orientation ourselves for the preview: combining
// QImageReader::setScaledSize() with setAutoTransform(true) scales the RAW
// bitmap and only then rotates it, which produces a transposed aspect ratio.
QImage applyImageTransformation(const QImage &src, QImageIOHandler::Transformations transformation) {
  // Qt encodes orientation as a flag combination: 1 mirror, 2 flip, 3 rotate180,
  // 4 rotate90, 5 mirror+rotate90, 6 flip+rotate90, 7 rotate270.
  switch (transformation.toInt()) {
  case QImageIOHandler::TransformationMirror:
    return flippedImage(src, Qt::Horizontal);
  case QImageIOHandler::TransformationFlip:
    return flippedImage(src, Qt::Vertical);
  case QImageIOHandler::TransformationRotate180:
    return src.transformed(QTransform().rotate(180));
  case QImageIOHandler::TransformationRotate90:
    return src.transformed(QTransform().rotate(90));
  case QImageIOHandler::TransformationMirrorAndRotate90:
    return flippedImage(src, Qt::Horizontal).transformed(QTransform().rotate(90));
  case QImageIOHandler::TransformationFlipAndRotate90:
    return flippedImage(src, Qt::Vertical).transformed(QTransform().rotate(90));
  case QImageIOHandler::TransformationRotate270:
    return src.transformed(QTransform().rotate(270));
  case QImageIOHandler::TransformationNone:
  default:
    break;
  }
  return src;
}

QString gifPaletteFilterGraph(const QVariantMap &opts, bool animated) {
  const int maxColors = qBound(4, opts.value(QStringLiteral("gifMaxColors"), 256).toInt(), 256);
  const bool reserveTrans = opts.value(QStringLiteral("gifReserveTransparent"), true).toBool();
  const QString statsMode =
      animated ? opts.value(QStringLiteral("gifStatsMode"), QStringLiteral("diff")).toString() : QStringLiteral("full");
  const QString dither = opts.value(QStringLiteral("gifDither"), QStringLiteral("bayer")).toString();
  const int bayerScale = qBound(0, opts.value(QStringLiteral("gifBayerScale"), 3).toInt(), 5);
  QString pgen = QStringLiteral("palettegen=max_colors=%1:reserve_transparent=%2:stats_mode=%3")
                     .arg(maxColors)
                     .arg(reserveTrans ? 1 : 0)
                     .arg(statsMode);
  QString puse = QStringLiteral("paletteuse=dither=%1").arg(dither);
  if (dither == QLatin1String("bayer"))
    puse += QStringLiteral(":bayer_scale=%1").arg(bayerScale);
  if (animated && statsMode == QLatin1String("single"))
    puse += QStringLiteral(":new=1");
  return QStringLiteral("split[s0][s1];[s0]%1[p];[s1][p]%2").arg(pgen, puse);
}

QString resolvedFFmpegPath() {
#ifdef FFCHAN_MOBILE
  const QString p = qEnvironmentVariable("FFCHAN_MOBILE_FFMPEG");
  return p.isEmpty() ? QStringLiteral("ffmpeg") : p;
#else
  const QString p = getSetting("ffmpeg-path");
  return p.isEmpty() ? QStringLiteral("ffmpeg") : p;
#endif
}

QString resolvedFFprobePath() {
#ifdef FFCHAN_MOBILE
  const QString probe = qEnvironmentVariable("FFCHAN_MOBILE_FFPROBE");
  return probe.isEmpty() ? QStringLiteral("ffprobe") : probe;
#else
  const QString ff = resolvedFFmpegPath();
  const QFileInfo info(ff);
  QString name = info.fileName();
  if (name.isEmpty() || (!name.startsWith(QLatin1String("ffmpeg"))))
    return QStringLiteral("ffprobe");
  name.replace(0, 6, QStringLiteral("ffprobe"));
  // A bare "ffmpeg" is resolved through PATH; do the same for ffprobe instead
  // of looking for "./ffprobe" in the current directory.
  if (info.dir().path() == QLatin1String(".") && !ff.contains(QLatin1Char('/')) && !ff.contains(QLatin1Char('\\')))
    return QStringLiteral("ffprobe");
  return info.dir().filePath(name);
#endif
}

// Fast perceptual "redmean" color distance normalized to [0, 441.67]
// (matches Euclidean RGB scale so tolerance thresholds remain consistent).
double colorDistanceRgb(QRgb a, QRgb b) {
  const int r1 = qRed(a), g1 = qGreen(a), b1 = qBlue(a);
  const int r2 = qRed(b), g2 = qGreen(b), b2 = qBlue(b);
  const int dr = r1 - r2;
  const int dg = g1 - g2;
  const int db = b1 - b2;
  const double rMean = 0.5 * (r1 + r2);
  const double wR = 2.0 + rMean / 256.0;
  const double wG = 4.0;
  const double wB = 2.0 + (255.0 - rMean) / 256.0;
  return std::sqrt(wR * dr * dr + wG * dg * dg + wB * db * db) * 0.5773502691896257;
}

bool isAllowedImageExt(const QString &ext) {
  static const QStringList exts = {"png", "jpg", "jpeg", "jfif", "webp", "avif", "gif",  "bmp",  "ico", "tiff",
                                   "tif", "tga", "ppm",  "pgm",  "pbm",  "pnm",  "jp2",  "j2k",  "qoi", "hdr",
                                   "exr", "heic", "heif", "hif", "livp", "pvt",  "svg",  "dds",  "pcx", "xbm",
                                   "xpm"};
  return exts.contains(ext.toLower());
}

} // namespace image_detail
} // namespace FFChan
