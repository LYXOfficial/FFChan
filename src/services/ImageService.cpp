#include "services/ImageService.h"
#include "app/Settings.h"
#include "core/ToolOutputCleanup.h"

#include <QBuffer>
#include <algorithm>
#include <cmath>
#include <memory>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QQueue>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextStream>
#include <QTransform>
#include <QtMath>

namespace FFChan {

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
// Refuse absurd export canvases before any full-resolution allocation happens.
// The limit mirrors the documented "<= 100 MP per still image" guidance while
// still allowing extreme aspect ratios such as 100000x1.
constexpr qint64 kMaxExportPixels = 100000000;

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
    *errorMessage = QStringLiteral("无法启动 %1：%2")
                        .arg(program, proc.errorString().isEmpty() ? QStringLiteral("未知错误") : proc.errorString());
  }
  return false;
}

// Builds a user-facing failure message that is never empty. Exited/ crashed
// encoder processes contribute their stderr tail; a missing FFmpeg binary or a
// timeout gets an explicit, actionable message instead of an empty string.
QString processFailureMessage(QProcess &proc, const QString &toolLabel, bool timedOut) {
  if (proc.error() == QProcess::FailedToStart) {
    return QStringLiteral("无法启动 %1，请检查设置中的路径").arg(toolLabel);
  }
  if (proc.state() != QProcess::NotRunning) {
    proc.kill();
    proc.waitForFinished(2000);
  }
  const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
  if (!err.isEmpty())
    return err.right(240);
  if (timedOut)
    return QStringLiteral("%1 执行超时").arg(toolLabel);
  return QStringLiteral("%1 执行失败（退出码 %2）").arg(toolLabel).arg(proc.exitCode());
}

QString tempOutputSuffix(const QString &format) {
  if (format == QLatin1String("jpg") || format == QLatin1String("jpeg"))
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
    *errorMessage = QStringLiteral("目标尺寸过大（%1×%2，约 %3 万像素），单张图片最多支持 %4 万像素，请减小导出尺寸")
                        .arg(estimated.width())
                        .arg(estimated.height())
                        .arg(pixels / 10000)
                        .arg(kMaxExportPixels / 10000);
  }
  return false;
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
      animated ? opts.value(QStringLiteral("gifStatsMode"), QStringLiteral("diff")).toString()
               : QStringLiteral("full");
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
  const QString p = getSetting("ffmpeg-path");
  return p.isEmpty() ? QStringLiteral("ffmpeg") : p;
}

QString resolvedFFprobePath() {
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

struct BgCluster {
  double rSum = 0.0;
  double gSum = 0.0;
  double bSum = 0.0;
  int count = 0;
  QRgb rep = 0;
};

// Samples opaque border pixels along the 4 edges of [rx1..rx2, ry1..ry2] (probing
// slightly inward if the border itself is transparent) and clusters them into
// dominant background colors. Minor border clusters (e.g. a portrait torso
// touching the bottom edge) are rejected so they don't get treated as background.
QVector<QRgb> sampleBorderPalette(const QImage &img, const QVector<quint8> &origAlpha, int w, int rx1, int ry1, int rx2,
                                  int ry2, double mergeThresh) {
  const int bw = rx2 - rx1 + 1;
  const int bh = ry2 - ry1 + 1;
  if (bw <= 0 || bh <= 0)
    return {};

  const int maxProbe = qBound(1, qMin(bw, bh) / 8, 16);
  auto findOpaqueInward = [&](int sx, int sy, int dx, int dy, QRgb &outRgb) -> bool {
    for (int step = 0; step <= maxProbe; ++step) {
      const int x = sx + dx * step;
      const int y = sy + dy * step;
      if (x < rx1 || x > rx2 || y < ry1 || y > ry2)
        break;
      if (origAlpha[y * w + x] > 16) {
        outRgb = reinterpret_cast<const QRgb *>(img.constScanLine(y))[x];
        return true;
      }
    }
    return false;
  };

  QVector<QRgb> samples;
  const int xStep = qMax(1, bw / 64);
  const int yStep = qMax(1, bh / 64);
  samples.reserve(260);
  QRgb c = 0;
  for (int x = rx1; x <= rx2; x += xStep) {
    if (findOpaqueInward(x, ry1, 0, 1, c))
      samples.append(c);
    if (ry2 > ry1 && findOpaqueInward(x, ry2, 0, -1, c))
      samples.append(c);
  }
  for (int y = ry1 + yStep; y < ry2; y += yStep) {
    if (findOpaqueInward(rx1, y, 1, 0, c))
      samples.append(c);
    if (rx2 > rx1 && findOpaqueInward(rx2, y, -1, 0, c))
      samples.append(c);
  }
  if (samples.isEmpty())
    return {};

  QVector<BgCluster> clusters;
  const double effectiveMerge = qBound(16.0, mergeThresh, 64.0);
  for (QRgb px : samples) {
    int bestIdx = -1;
    double bestDist = effectiveMerge;
    for (int i = 0; i < clusters.size(); ++i) {
      const double d = colorDistanceRgb(px, clusters[i].rep);
      if (d <= bestDist) {
        bestDist = d;
        bestIdx = i;
      }
    }
    if (bestIdx >= 0) {
      BgCluster &cl = clusters[bestIdx];
      cl.rSum += qRed(px);
      cl.gSum += qGreen(px);
      cl.bSum += qBlue(px);
      cl.count++;
      cl.rep = qRgb(qRound(cl.rSum / cl.count), qRound(cl.gSum / cl.count), qRound(cl.bSum / cl.count));
    } else if (clusters.size() < 12) {
      BgCluster cl;
      cl.rSum = qRed(px);
      cl.gSum = qGreen(px);
      cl.bSum = qBlue(px);
      cl.count = 1;
      cl.rep = px;
      clusters.append(cl);
    }
  }

  std::sort(clusters.begin(), clusters.end(), [](const BgCluster &a, const BgCluster &b) {
    return a.count > b.count;
  });

  QVector<QRgb> palette;
  const int minSupport = qMax(2, static_cast<int>(samples.size()) * 16 / 100);
  for (int i = 0; i < clusters.size() && palette.size() < 5; ++i) {
    if (i == 0 || clusters[i].count >= minSupport) {
      palette.append(clusters[i].rep);
    }
  }
  return palette;
}

double minPaletteDistance(QRgb px, const QVector<QRgb> &palette, QRgb *outClosest = nullptr) {
  double best = 1e9;
  QRgb bestRgb = palette.isEmpty() ? px : palette.first();
  for (QRgb ref : palette) {
    const double d = colorDistanceRgb(px, ref);
    if (d < best) {
      best = d;
      bestRgb = ref;
    }
  }
  if (outClosest)
    *outClosest = bestRgb;
  return best;
}

// Separable 1D box blur pass on an 8-bit alpha buffer (strictly O(w*h)).
void boxBlurMaskPass(const QVector<quint8> &src, QVector<quint8> &tmp, QVector<quint8> &dst, int w, int h, int r) {
  for (int y = 0; y < h; ++y) {
    const int rowOff = y * w;
    int sum = 0;
    int cnt = 0;
    for (int i = 0; i <= r && i < w; ++i) {
      sum += src[rowOff + i];
      ++cnt;
    }
    for (int x = 0; x < w; ++x) {
      tmp[rowOff + x] = static_cast<quint8>((sum + cnt / 2) / cnt);
      const int addX = x + r + 1;
      const int dropX = x - r;
      if (addX < w) {
        sum += src[rowOff + addX];
        ++cnt;
      }
      if (dropX >= 0) {
        sum -= src[rowOff + dropX];
        --cnt;
      }
    }
  }
  for (int x = 0; x < w; ++x) {
    int sum = 0;
    int cnt = 0;
    for (int j = 0; j <= r && j < h; ++j) {
      sum += tmp[j * w + x];
      ++cnt;
    }
    for (int y = 0; y < h; ++y) {
      dst[y * w + x] = static_cast<quint8>((sum + cnt / 2) / cnt);
      const int addY = y + r + 1;
      const int dropY = y - r;
      if (addY < h) {
        sum += tmp[addY * w + x];
        ++cnt;
      }
      if (dropY >= 0) {
        sum -= tmp[dropY * w + x];
        --cnt;
      }
    }
  }
}

// Inward spatial feathering strictly along matting-created edges (never touches
// pre-existing transparent pixels or interior solid pixels).
void applySpatialEdgeFeather(QVector<quint8> &mask, const QVector<quint8> &origAlpha, int w, int h, int feather) {
  if (feather <= 0 || w <= 0 || h <= 0)
    return;
  const int r = qBound(1, (feather + 3) / 5, 8);
  const qsizetype n = static_cast<qsizetype>(w) * h;

  QVector<quint8> hEdge(n, 0);
  QVector<quint8> nearEdge(n, 0);
  for (int y = 0; y < h; ++y) {
    const int rowOff = y * w;
    int active = 0;
    for (int i = 0; i <= r && i < w; ++i) {
      if (mask[rowOff + i] < 245 && origAlpha[rowOff + i] > 0)
        ++active;
    }
    for (int x = 0; x < w; ++x) {
      hEdge[rowOff + x] = active > 0 ? 1 : 0;
      const int addX = x + r + 1;
      const int dropX = x - r;
      if (addX < w && mask[rowOff + addX] < 245 && origAlpha[rowOff + addX] > 0)
        ++active;
      if (dropX >= 0 && mask[rowOff + dropX] < 245 && origAlpha[rowOff + dropX] > 0)
        --active;
    }
  }
  bool anyEdge = false;
  for (int x = 0; x < w; ++x) {
    int active = 0;
    for (int j = 0; j <= r && j < h; ++j) {
      active += hEdge[j * w + x];
    }
    for (int y = 0; y < h; ++y) {
      if (active > 0) {
        nearEdge[y * w + x] = 1;
        anyEdge = true;
      }
      const int addY = y + r + 1;
      const int dropY = y - r;
      if (addY < h)
        active += hEdge[addY * w + x];
      if (dropY >= 0)
        active -= hEdge[dropY * w + x];
    }
  }
  if (!anyEdge)
    return;

  QVector<quint8> tmp(n);
  QVector<quint8> blurred(n);
  QVector<quint8> blurred2(n);
  boxBlurMaskPass(mask, tmp, blurred, w, h, r);
  boxBlurMaskPass(blurred, tmp, blurred2, w, h, r);

  for (qsizetype i = 0; i < n; ++i) {
    if (nearEdge[i] && mask[i] > 0) {
      mask[i] = qMin(mask[i], blurred2[i]);
    }
  }
}

void applyBrushStrokes(const QImage &img, const QVector<quint8> &origAlpha, QVector<quint8> &mask,
                       const QVector<MattingStroke> &strokes, double thresh) {
  const int w = img.width();
  const int h = img.height();
  if (w <= 0 || h <= 0)
    return;

  static const int dx8[8] = {1, -1, 0, 0, 1, 1, -1, -1};
  static const int dy8[8] = {0, 0, 1, -1, 1, -1, 1, -1};
  auto rowAt = [&img](int y) { return reinterpret_cast<const QRgb *>(img.constScanLine(y)); };

  struct SmartNode {
    int x;
    int y;
    QRgb seedRgb;
  };

  auto renderStrokeMask = [&](const MattingStroke &stroke, int bx0, int by0, int bw, int bh, qreal widthPx) {
    QImage m(bw, bh, QImage::Format_Grayscale8);
    m.fill(0);
    QPainter p(&m);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(Qt::white, widthPx, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.translate(-bx0, -by0);
    if (stroke.points.size() == 1) {
      p.drawPoint(QPointF(stroke.points[0].x() * w, stroke.points[0].y() * h));
    } else {
      QPainterPath path;
      path.moveTo(stroke.points[0].x() * w, stroke.points[0].y() * h);
      for (int i = 1; i < stroke.points.size(); ++i) {
        path.lineTo(stroke.points[i].x() * w, stroke.points[i].y() * h);
      }
      p.drawPath(path);
    }
    p.end();
    return m;
  };

  for (const MattingStroke &stroke : strokes) {
    if (stroke.points.isEmpty())
      continue;
    const qreal penRadius = qMax(1.0, stroke.radiusNorm * qMin(w, h));
    const qreal penWidth = penRadius * 2.0;
    const qreal margin = penRadius + 3.0;

    double minX = stroke.points.first().x() * w;
    double maxX = minX;
    double minY = stroke.points.first().y() * h;
    double maxY = minY;
    for (const QPointF &pt : stroke.points) {
      minX = qMin(minX, pt.x() * w);
      maxX = qMax(maxX, pt.x() * w);
      minY = qMin(minY, pt.y() * h);
      maxY = qMax(maxY, pt.y() * h);
    }
    const int bx0 = qBound(0, static_cast<int>(std::floor(minX - margin)), w - 1);
    const int by0 = qBound(0, static_cast<int>(std::floor(minY - margin)), h - 1);
    const int bx1 = qBound(bx0, static_cast<int>(std::ceil(maxX + margin)), w - 1);
    const int by1 = qBound(by0, static_cast<int>(std::ceil(maxY + margin)), h - 1);
    const int bw = bx1 - bx0 + 1;
    const int bh = by1 - by0 + 1;

    const QImage reachMask = renderStrokeMask(stroke, bx0, by0, bw, bh, penWidth);

    if (!stroke.smart) {
      for (int y = by0; y <= by1; ++y) {
        const uchar *sLine = reachMask.constScanLine(y - by0);
        for (int x = bx0; x <= bx1; ++x) {
          const uchar cov = sLine[x - bx0];
          if (cov == 0)
            continue;
          const int idx = y * w + x;
          if (stroke.keep) {
            if (origAlpha[idx] == 0)
              continue;
            const quint8 target = origAlpha[idx];
            const quint8 blended =
                (cov >= 245) ? target : static_cast<quint8>(qRound(mask[idx] + (target - mask[idx]) * (cov / 255.0)));
            mask[idx] = qMax(mask[idx], blended);
          } else {
            const quint8 blended = (cov >= 245) ? 0 : static_cast<quint8>(qRound(mask[idx] * (1.0 - cov / 255.0)));
            mask[idx] = qMin(mask[idx], blended);
          }
        }
      }
      continue;
    }

    // Smart Edge-Aware Brush: seed along the inner brush core (where the user
    // aimed) and expand strictly inside the Euclidean circular brush footprint
    // (`reachMask`), stopping cleanly at color edges without ever cutting off
    // in a diamond or spilling outside the cursor circle.
    const qreal coreWidth = qMax(2.0, qMin(penWidth, penRadius * 0.55));
    const QImage coreMask = renderStrokeMask(stroke, bx0, by0, bw, bh, coreWidth);

    auto seenIndex = [bw, bx0, by0](int x, int y) { return (y - by0) * bw + (x - bx0); };
    QQueue<SmartNode> q;
    QVector<quint8> seen(static_cast<qsizetype>(bw) * bh, 0);

    for (int y = by0; y <= by1; ++y) {
      const uchar *cLine = coreMask.constScanLine(y - by0);
      const uchar *rLine = reachMask.constScanLine(y - by0);
      const QRgb *imgLine = rowAt(y);
      for (int x = bx0; x <= bx1; ++x) {
        const uchar coreCov = cLine[x - bx0];
        if (coreCov < 64)
          continue;
        const uchar reachCov = rLine[x - bx0];
        const uchar cov = qMax(coreCov, reachCov);
        const int idx = y * w + x;
        if (stroke.keep) {
          if (origAlpha[idx] == 0)
            continue;
          const quint8 target = origAlpha[idx];
          const quint8 blended =
              (cov >= 245) ? target : static_cast<quint8>(qRound(mask[idx] + (target - mask[idx]) * (cov / 255.0)));
          mask[idx] = qMax(mask[idx], blended);
        } else {
          const quint8 blended = (cov >= 245) ? 0 : static_cast<quint8>(qRound(mask[idx] * (1.0 - cov / 255.0)));
          mask[idx] = qMin(mask[idx], blended);
        }
        seen[seenIndex(x, y)] = 1;
        q.enqueue({x, y, imgLine[x]});
      }
    }

    const double sens = qBound(0.05, stroke.sensitivity, 1.0);
    const double baseThresh = qMax(24.0, thresh * 0.75);
    const double smartSeedThresh = baseThresh * (0.25 + sens * 1.25);
    const double smartStepThresh = qMax(12.0, smartSeedThresh * 0.58);
    const double softStart = smartSeedThresh * 0.72;
    const double softSpan = smartSeedThresh - softStart;

    while (!q.isEmpty()) {
      const SmartNode pt = q.dequeue();
      const QRgb curRgb = rowAt(pt.y)[pt.x];
      for (int k = 0; k < 8; ++k) {
        const int nx = pt.x + dx8[k];
        const int ny = pt.y + dy8[k];
        if (nx < bx0 || nx > bx1 || ny < by0 || ny > by1)
          continue;
        const int sIdx = seenIndex(nx, ny);
        if (seen[sIdx])
          continue;
        const uchar reachCov = reachMask.constScanLine(ny - by0)[nx - bx0];
        if (reachCov == 0)
          continue;
        seen[sIdx] = 1;
        const int nIdx = ny * w + nx;
        if (stroke.keep && origAlpha[nIdx] == 0)
          continue;

        const QRgb nbrRgb = rowAt(ny)[nx];
        const double seedDist = colorDistanceRgb(nbrRgb, pt.seedRgb);
        if (seedDist > smartSeedThresh)
          continue;
        if (colorDistanceRgb(nbrRgb, curRgb) > smartStepThresh)
          continue;

        const double edgeSoft = (seedDist <= softStart || softSpan <= 0.0)
                                    ? 1.0
                                    : qBound(0.0, 1.0 - (seedDist - softStart) / softSpan, 1.0);
        const double strength = edgeSoft * (reachCov / 255.0);
        if (stroke.keep) {
          const quint8 target =
              static_cast<quint8>(qRound(mask[nIdx] + (origAlpha[nIdx] - mask[nIdx]) * strength));
          mask[nIdx] = qMax(mask[nIdx], qMin(origAlpha[nIdx], target));
        } else {
          const quint8 target = static_cast<quint8>(qRound(mask[nIdx] * (1.0 - strength)));
          mask[nIdx] = qMin(mask[nIdx], target);
        }
        if (seedDist <= smartSeedThresh * 0.88) {
          q.enqueue({nx, ny, pt.seedRgb});
        }
      }
    }
  }
}

// Catmull-Rom cubic kernel (a = -0.5) for sharp anti-aliased rotation.
double catmullRomWeight(double x) {
  const double ax = std::abs(x);
  if (ax >= 2.0)
    return 0.0;
  if (ax < 1.0)
    return 1.5 * ax * ax * ax - 2.5 * ax * ax + 1.0;
  return -0.5 * ax * ax * ax + 2.5 * ax * ax - 4.0 * ax + 2.0;
}

// Inverse-mapped affine rotation/scaling in premultiplied RGBA space so outer
// borders and diagonal edges anti-alias cleanly without dark fringes.
// Supported algorithms: "supersample" (default 2x2 AA), "bicubic", "bilinear", "neighbor".
QImage rotateAffineWithAlgo(const QImage &src, int outW, int outH, double srcCenterX, double srcCenterY,
                            double dstCenterX, double dstCenterY, double angleDeg, double scale,
                            const QString &algo) {
  if (src.isNull() || outW <= 0 || outH <= 0 || scale <= 0.0)
    return {};

  const QImage pmSrc = (src.format() == QImage::Format_ARGB32_Premultiplied)
                           ? src
                           : src.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  const int sw = pmSrc.width();
  const int sh = pmSrc.height();
  if (sw <= 0 || sh <= 0)
    return {};

  QImage pmOut(outW, outH, QImage::Format_ARGB32_Premultiplied);
  if (pmOut.isNull())
    return {};
  pmOut.fill(0);

  const double rad = qDegreesToRadians(angleDeg);
  const double cosA = std::cos(rad);
  const double sinA = std::sin(rad);
  const double invScale = 1.0 / scale;

  auto samplePremul = [&](int ix, int iy, double &r, double &g, double &b, double &a) {
    if (ix < 0 || ix >= sw || iy < 0 || iy >= sh) {
      r = g = b = a = 0.0;
      return;
    }
    const QRgb px = reinterpret_cast<const QRgb *>(pmSrc.constScanLine(iy))[ix];
    r = qRed(px);
    g = qGreen(px);
    b = qBlue(px);
    a = qAlpha(px);
  };

  auto sampleBilinear = [&](double sx, double sy, double &r, double &g, double &b, double &a) {
    if (sx <= -0.5 || sx >= sw + 0.5 || sy <= -0.5 || sy >= sh + 0.5) {
      r = g = b = a = 0.0;
      return;
    }
    const double fx = sx - 0.5;
    const double fy = sy - 0.5;
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const double tx = fx - x0;
    const double ty = fy - y0;
    const double wx0 = 1.0 - tx;
    const double wy0 = 1.0 - ty;

    double r00 = 0.0, g00 = 0.0, b00 = 0.0, a00 = 0.0;
    double r10 = 0.0, g10 = 0.0, b10 = 0.0, a10 = 0.0;
    double r01 = 0.0, g01 = 0.0, b01 = 0.0, a01 = 0.0;
    double r11 = 0.0, g11 = 0.0, b11 = 0.0, a11 = 0.0;
    samplePremul(x0, y0, r00, g00, b00, a00);
    samplePremul(x0 + 1, y0, r10, g10, b10, a10);
    samplePremul(x0, y0 + 1, r01, g01, b01, a01);
    samplePremul(x0 + 1, y0 + 1, r11, g11, b11, a11);

    const double w00 = wx0 * wy0;
    const double w10 = tx * wy0;
    const double w01 = wx0 * ty;
    const double w11 = tx * ty;
    r = r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11;
    g = g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11;
    b = b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11;
    a = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
  };

  auto sampleBicubic = [&](double sx, double sy, double &r, double &g, double &b, double &a) {
    if (sx <= -1.5 || sx >= sw + 1.5 || sy <= -1.5 || sy >= sh + 1.5) {
      r = g = b = a = 0.0;
      return;
    }
    const double fx = sx - 0.5;
    const double fy = sy - 0.5;
    const int xInt = static_cast<int>(std::floor(fx));
    const int yInt = static_cast<int>(std::floor(fy));
    const double tx = fx - xInt;
    const double ty = fy - yInt;

    double wx[4];
    double wy[4];
    for (int i = 0; i < 4; ++i) {
      wx[i] = catmullRomWeight(tx - (i - 1));
      wy[i] = catmullRomWeight(ty - (i - 1));
    }

    double sumR = 0.0, sumG = 0.0, sumB = 0.0, sumA = 0.0;
    for (int j = 0; j < 4; ++j) {
      const int iy = yInt + (j - 1);
      if (iy < 0 || iy >= sh)
        continue;
      const QRgb *line = reinterpret_cast<const QRgb *>(pmSrc.constScanLine(iy));
      const double wyj = wy[j];
      for (int i = 0; i < 4; ++i) {
        const int ix = xInt + (i - 1);
        if (ix < 0 || ix >= sw)
          continue;
        const double w = wx[i] * wyj;
        const QRgb px = line[ix];
        sumR += qRed(px) * w;
        sumG += qGreen(px) * w;
        sumB += qBlue(px) * w;
        sumA += qAlpha(px) * w;
      }
    }
    a = qBound(0.0, sumA, 255.0);
    r = qBound(0.0, sumR, a);
    g = qBound(0.0, sumG, a);
    b = qBound(0.0, sumB, a);
  };

  const int mode = (algo == QLatin1String("neighbor") || algo == QLatin1String("nearest")) ? 0
                   : (algo == QLatin1String("bilinear") || algo == QLatin1String("smooth")) ? 1
                   : (algo == QLatin1String("bicubic"))                                     ? 2
                                                                                            : 3; // supersample

  for (int oy = 0; oy < outH; ++oy) {
    QRgb *dstLine = reinterpret_cast<QRgb *>(pmOut.scanLine(oy));
    const double dyCenter = oy + 0.5 - dstCenterY;
    for (int ox = 0; ox < outW; ++ox) {
      const double dxCenter = ox + 0.5 - dstCenterX;
      if (mode == 0) {
        const double ux = dxCenter * invScale;
        const double uy = dyCenter * invScale;
        const int ix = qRound(srcCenterX + ux * cosA + uy * sinA - 0.5);
        const int iy = qRound(srcCenterY - ux * sinA + uy * cosA - 0.5);
        if (ix >= 0 && ix < sw && iy >= 0 && iy < sh) {
          dstLine[ox] = reinterpret_cast<const QRgb *>(pmSrc.constScanLine(iy))[ix];
        }
        continue;
      }

      double r = 0.0, g = 0.0, b = 0.0, a = 0.0;
      if (mode == 1) {
        const double ux = dxCenter * invScale;
        const double uy = dyCenter * invScale;
        sampleBilinear(srcCenterX + ux * cosA + uy * sinA, srcCenterY - ux * sinA + uy * cosA, r, g, b, a);
      } else if (mode == 2) {
        const double ux = dxCenter * invScale;
        const double uy = dyCenter * invScale;
        sampleBicubic(srcCenterX + ux * cosA + uy * sinA, srcCenterY - ux * sinA + uy * cosA, r, g, b, a);
      } else {
        // 2x2 subpixel grid supersampling for anti-aliased rotation edges.
        static constexpr double kSub[2] = {-0.25, 0.25};
        for (double syOff : kSub) {
          const double uy = (dyCenter + syOff) * invScale;
          for (double sxOff : kSub) {
            const double ux = (dxCenter + sxOff) * invScale;
            double sr = 0.0, sg = 0.0, sb = 0.0, sa = 0.0;
            sampleBilinear(srcCenterX + ux * cosA + uy * sinA, srcCenterY - ux * sinA + uy * cosA, sr, sg, sb, sa);
            r += sr;
            g += sg;
            b += sb;
            a += sa;
          }
        }
        r *= 0.25;
        g *= 0.25;
        b *= 0.25;
        a *= 0.25;
      }

      const int outA = qBound(0, static_cast<int>(qRound(a)), 255);
      const int outR = qBound(0, static_cast<int>(qRound(r)), outA);
      const int outG = qBound(0, static_cast<int>(qRound(g)), outA);
      const int outB = qBound(0, static_cast<int>(qRound(b)), outA);
      dstLine[ox] = qRgba(outR, outG, outB, outA);
    }
  }
  return pmOut.convertToFormat(QImage::Format_ARGB32);
}

bool isAllowedImageExt(const QString &ext) {
  static const QStringList exts = {"png", "jpg", "jpeg", "webp", "avif", "gif", "bmp", "ico", "tiff",
                                   "tif", "tga", "ppm",  "pgm",  "pbm",  "pnm", "jp2", "j2k", "qoi",
                                   "hdr", "exr", "heic", "heif", "svg",  "dds", "pcx", "xbm", "xpm"};
  return exts.contains(ext.toLower());
}

} // namespace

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
  return {QStringLiteral("png"), QStringLiteral("webp"), QStringLiteral("jpg"), QStringLiteral("avif"),
          QStringLiteral("gif"), QStringLiteral("bmp"),  QStringLiteral("ico"), QStringLiteral("tiff"),
          QStringLiteral("tga"), QStringLiteral("ppm"),  QStringLiteral("jp2"), QStringLiteral("qoi"),
          QStringLiteral("exr"), QStringLiteral("hdr")};
}

QString ImageService::previewExportCommand(const QVariantMap &opts) const {
  const QString format = opts.value("format", "png").toString().toLower();
  const QString inputPath = opts.value("inputPath", m_sourcePath).toString();
  const QString outputPath = opts.value("outputPath").toString();
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};

  // Conversion-only sources always go through FFmpeg (format + size), so the
  // command preview must show that real command instead of the Qt-writer cases.
  if (m_largeSource) {
    const QStringList ffArgs = buildLargeExportArgs(opts);
    if (ffArgs.isEmpty())
      return {};
    QStringList parts;
    parts << resolvedFFmpegPath();
    for (const QString &arg : ffArgs) {
      parts << (arg.contains(QLatin1Char(' ')) ? QStringLiteral("\"%1\"").arg(arg) : arg);
    }
    return parts.join(QLatin1Char(' '));
  }

  const int quality = qBound(1, opts.value("quality", 90).toInt(), 100);
  const bool exportAnimated = opts.value("exportAnimated", true).toBool();
  const bool animatedExport = isAnimated() && exportAnimated && (format == "gif" || format == "webp");

  // Formats that are written entirely by Qt's image writer (no FFmpeg child).
  if (format == "ico" || format == "bmp" || format == "ppm")
    return {};
  if (format == "png" && opts.value("pngColorMode", "auto").toString() != "indexed8")
    return {};
  if (format == "jpg" || format == "jpeg") {
    const bool progressive = opts.value("jpgProgressive", false).toBool();
    const QString sub = opts.value("jpgSubsampling", "420").toString();
    if (progressive && (sub == "420" || QStandardPaths::findExecutable(QStringLiteral("jpegtran")).isEmpty()))
      return {};
  }

  auto gifPaletteFilter = [&](bool animated) -> QString {
    const int maxColors = qBound(4, opts.value("gifMaxColors", 256).toInt(), 256);
    const bool reserveTrans = opts.value("gifReserveTransparent", true).toBool();
    const QString statsMode = animated ? opts.value("gifStatsMode", "diff").toString() : QStringLiteral("full");
    const QString dither = opts.value("gifDither", "bayer").toString();
    const int bayerScale = qBound(0, opts.value("gifBayerScale", 3).toInt(), 5);
    QString pgen = QStringLiteral("palettegen=max_colors=%1:reserve_transparent=%2:stats_mode=%3")
                       .arg(maxColors)
                       .arg(reserveTrans ? 1 : 0)
                       .arg(statsMode);
    QString puse = QStringLiteral("paletteuse=dither=%1").arg(dither);
    if (dither == "bayer")
      puse += QStringLiteral(":bayer_scale=%1").arg(bayerScale);
    if (animated && statsMode == "single")
      puse += QStringLiteral(":new=1");
    return QStringLiteral("split[s0][s1];[s0]%1[p];[s1][p]%2").arg(pgen, puse);
  };

  QStringList args;
  args << QStringLiteral("-y");
  if (animatedExport) {
    // The real export renders edited PNG frames first; the frame list itself is temporary.
    args << QStringLiteral("-f") << QStringLiteral("concat") << QStringLiteral("-safe") << QStringLiteral("0")
         << QStringLiteral("-i") << QStringLiteral("<FFChan 临时帧序列>");
  } else {
    // The real export encodes a processed temporary PNG; the source file is shown
    // so the command stays readable and close to what the encode stage runs.
    args << QStringLiteral("-i") << inputPath;
  }

  if (format == "gif") {
    args << QStringLiteral("-vf") << gifPaletteFilter(animatedExport);
    if (animatedExport)
      args << QStringLiteral("-loop") << QString::number(qMax(0, opts.value("gifLoop", 0).toInt()));
    else
      args << QStringLiteral("-frames:v") << QStringLiteral("1");
  } else if (format == "png") { // indexed palette PNG
    const int pngComp = qBound(0, opts.value("pngCompression", 6).toInt(), 9);
    args << QStringLiteral("-vf")
         << QStringLiteral("split[s0][s1];[s0]palettegen=max_colors=256:reserve_transparent=1[p];[s1][p]paletteuse="
                           "dither=floyd_steinberg")
         << QStringLiteral("-compression_level") << QString::number(pngComp);
  } else if (format == "webp") {
    const bool lossless = opts.value("webpLossless", false).toBool();
    const int method = qBound(0, opts.value("webpMethod", 4).toInt(), 6);
    args << QStringLiteral("-c:v") << (animatedExport ? QStringLiteral("libwebp_anim") : QStringLiteral("libwebp"))
         << QStringLiteral("-lossless") << (lossless ? QStringLiteral("1") : QStringLiteral("0"))
         << QStringLiteral("-compression_level") << QString::number(method) << QStringLiteral("-quality")
         << QString::number(quality);
    if (animatedExport)
      args << QStringLiteral("-loop") << QString::number(qMax(0, opts.value("gifLoop", 0).toInt()));
  } else if (format == "avif") {
    const int crf = qBound(0, 63 - (quality * 63) / 100, 63);
    const int speed = qBound(0, opts.value("avifSpeed", 6).toInt(), 8);
    const int bitDepth = opts.value("avifBitDepth", 8).toInt();
    args << QStringLiteral("-c:v") << QStringLiteral("libaom-av1") << QStringLiteral("-still-picture")
         << QStringLiteral("1") << QStringLiteral("-crf") << QString::number(crf) << QStringLiteral("-cpu-used")
         << QString::number(speed) << QStringLiteral("-pix_fmt")
         << (bitDepth == 10 ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p"));
  } else if (format == "jpg" || format == "jpeg") {
    const QString sub = opts.value("jpgSubsampling", "420").toString();
    const QString pixFmt = (sub == "444")   ? QStringLiteral("yuvj444p")
                           : (sub == "422") ? QStringLiteral("yuvj422p")
                                            : QStringLiteral("yuvj420p");
    const int qscale = qBound(2, 31 - (quality * 29) / 100, 31);
    args << QStringLiteral("-c:v") << QStringLiteral("mjpeg") << QStringLiteral("-pix_fmt") << pixFmt
         << QStringLiteral("-q:v") << QString::number(qscale);
  } else if (format == "jp2") {
    const bool lossless = opts.value("jp2Lossless", false).toBool();
    args << QStringLiteral("-c:v") << QStringLiteral("jpeg2000");
    if (lossless)
      args << QStringLiteral("-pred") << QStringLiteral("1");
    else
      args << QStringLiteral("-q:v") << QString::number(qBound(1, 31 - (quality * 29) / 100, 31));
  } else if (format == "tiff") {
    args << QStringLiteral("-c:v") << QStringLiteral("tiff") << QStringLiteral("-compression_algo")
         << opts.value("tiffCompression", "deflate").toString();
  } else if (format == "tga") {
    args << QStringLiteral("-c:v") << QStringLiteral("targa") << QStringLiteral("-rle")
         << (opts.value("tgaRle", true).toBool() ? QStringLiteral("1") : QStringLiteral("0"));
  } else if (format == "qoi") {
    args << QStringLiteral("-c:v") << QStringLiteral("qoi");
  } else if (format == "exr") {
    args << QStringLiteral("-c:v") << QStringLiteral("exr") << QStringLiteral("-compression")
         << opts.value("exrCompression", "zip1").toString();
  } else if (format == "hdr") {
    args << QStringLiteral("-c:v") << QStringLiteral("hdr");
  } else {
    return {};
  }
  args << outputPath;

  QStringList parts;
  parts << resolvedFFmpegPath();
  for (const QString &arg : args) {
    parts << (arg.contains(' ') ? QStringLiteral("\"%1\"").arg(arg) : arg);
  }
  return parts.join(QLatin1Char(' '));
}

QStringList ImageService::largeExportArguments(const QVariantMap &opts) const {
  return buildLargeExportArgs(opts);
}

QStringList ImageService::buildLargeExportArgs(const QVariantMap &opts) const {
  const QString inputPath = opts.value(QStringLiteral("inputPath"), m_sourcePath).toString();
  const QString outputPath = opts.value(QStringLiteral("outputPath")).toString();
  const QString format = opts.value(QStringLiteral("format"), QStringLiteral("png")).toString().toLower();
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};
  // ICO has no FFmpeg muxer; exportImageWithSnapshot() writes it from the
  // bounded preview, so the command preview stays empty for that format.
  if (format == QLatin1String("ico"))
    return {};

  const QSize sourceSize = probeImageDimensions(inputPath);
  if (!sourceSize.isValid() || sourceSize.width() <= 0 || sourceSize.height() <= 0)
    return {};

  const int quality = qBound(1, opts.value(QStringLiteral("quality"), 90).toInt(), 100);
  const QString scaleAlgo = opts.value(QStringLiteral("scaleAlgo"), QStringLiteral("lanczos")).toString();
  const bool stripMetadata = opts.value(QStringLiteral("stripMetadata"), false).toBool();
  const bool animatedOut =
      opts.value(QStringLiteral("exportAnimated"), false).toBool() &&
      (format == QLatin1String("gif") || format == QLatin1String("webp"));
  // Only format, output size, and axis-aligned ±90°/180° rotation/flip are
  // supported in large-image mode; ignore crop/free-angle/matting/filter edits.
  const double rawRot = opts.value(QStringLiteral("rotateDeg"), 0.0).toDouble();
  const double nearestQuarter = qRound(rawRot / 90.0) * 90.0;
  const int quarterTurns =
      (!qFuzzyIsNull(rawRot) && std::abs(rawRot - nearestQuarter) < 1e-6)
          ? (((qRound(nearestQuarter / 90.0) % 4) + 4) % 4)
          : 0;
  const bool flipH = opts.value(QStringLiteral("flipH"), false).toBool();
  const bool flipV = opts.value(QStringLiteral("flipV"), false).toBool();

  const QSize orientedSize =
      (quarterTurns == 1 || quarterTurns == 3) ? QSize(sourceSize.height(), sourceSize.width()) : sourceSize;

  QVariantMap scaleOpts = opts;
  scaleOpts[QStringLiteral("cropEnabled")] = false;
  scaleOpts[QStringLiteral("rotateDeg")] = 0;
  scaleOpts[QStringLiteral("flipH")] = false;
  scaleOpts[QStringLiteral("flipV")] = false;
  const QSize targetSize = estimateExportSize(orientedSize, scaleOpts);

  QStringList args;
  args << QStringLiteral("-y") << QStringLiteral("-i") << inputPath;
  if (stripMetadata)
    args << QStringLiteral("-map_metadata") << QStringLiteral("-1");

  QStringList vfilters;
  if (flipH)
    vfilters << QStringLiteral("hflip");
  if (flipV)
    vfilters << QStringLiteral("vflip");
  if (quarterTurns == 1)
    vfilters << QStringLiteral("transpose=1");
  else if (quarterTurns == 2)
    vfilters << QStringLiteral("hflip,vflip");
  else if (quarterTurns == 3)
    vfilters << QStringLiteral("transpose=2");
  if (targetSize.isValid() && targetSize.width() > 0 && targetSize.height() > 0 &&
      (targetSize.width() != orientedSize.width() || targetSize.height() != orientedSize.height())) {
    vfilters << QStringLiteral("scale=%1:%2:flags=%3")
                    .arg(targetSize.width())
                    .arg(targetSize.height())
                    .arg(ffmpegScaleFlags(scaleAlgo));
  }
  QString filter = vfilters.join(QLatin1Char(','));

  const QString pngColorMode = opts.value(QStringLiteral("pngColorMode"), QStringLiteral("auto")).toString();
  const bool nonAlphaFormat =
      format == QLatin1String("jpg") || format == QLatin1String("jpeg") || format == QLatin1String("bmp") ||
      format == QLatin1String("ppm") || format == QLatin1String("hdr") ||
      (format == QLatin1String("gif") && !opts.value(QStringLiteral("gifReserveTransparent"), true).toBool()) ||
      (format == QLatin1String("png") && pngColorMode == QLatin1String("rgb24"));
  const bool flattenAlpha = opts.value(QStringLiteral("flattenAlpha"), false).toBool() && nonAlphaFormat;
  if (flattenAlpha) {
    const QSize canvas = targetSize.isValid() ? targetSize : orientedSize;
    QString background;
    if (opts.value(QStringLiteral("alphaFillMode"), QStringLiteral("color")).toString() == QLatin1String("checker")) {
      // Checkerboard background: white/light-grey cells, same visual as the Qt
      // preview's alpha replacement.
      const int step = qMax(8, qMin(canvas.width(), canvas.height()) / 40);
      background =
          QStringLiteral("color=c=white:s=%1x%2,geq=r='if(mod(floor(X/%3)+floor(Y/%3),2),255,220)'"
                         ":g='if(mod(floor(X/%3)+floor(Y/%3),2),255,223)'"
                         ":b='if(mod(floor(X/%3)+floor(Y/%3),2),255,230)'"
                         ":a=255[bg]")
              .arg(canvas.width())
              .arg(canvas.height())
              .arg(step);
    } else {
      const QColor fill(opts.value(QStringLiteral("alphaFillColor"), QStringLiteral("#ffffff")).toString());
      const QRgb rgb = fill.isValid() ? fill.rgb() : qRgb(255, 255, 255);
      const quint32 rgbValue = static_cast<quint32>(rgb) & 0xffffffu;
      const QString hex =
          QStringLiteral("0x%1").arg(QString::number(rgbValue, 16).rightJustified(6, QLatin1Char('0')));
      background = QStringLiteral("color=c=%1:s=%2x%3[bg]").arg(hex).arg(canvas.width()).arg(canvas.height());
    }
    const QString foreground = filter.isEmpty() ? QStringLiteral("format=rgba[fg]")
                                                : (filter + QStringLiteral(",format=rgba[fg]"));
    filter = foreground + QLatin1Char(';') + background +
             QStringLiteral(";[bg][fg]overlay=shortest=1:format=auto");
  }

  QString palette;
  if (format == QLatin1String("gif")) {
    palette = gifPaletteFilterGraph(opts, animatedOut);
  } else if (format == QLatin1String("png") && pngColorMode == QLatin1String("indexed8")) {
    palette = QStringLiteral(
        "split[s0][s1];[s0]palettegen=max_colors=256:reserve_transparent=1[p];[s1][p]paletteuse="
        "dither=floyd_steinberg");
  }
  if (!palette.isEmpty())
    filter = filter.isEmpty() ? palette : (filter + QLatin1Char(',') + palette);
  if (!filter.isEmpty())
    args << QStringLiteral("-vf") << filter;

  if (format == QLatin1String("png")) {
    args << QStringLiteral("-c:v") << QStringLiteral("png") << QStringLiteral("-compression_level")
         << QString::number(qBound(0, opts.value(QStringLiteral("pngCompression"), 6).toInt(), 9));
    if (pngColorMode == QLatin1String("rgb24"))
      args << QStringLiteral("-pix_fmt") << QStringLiteral("rgb24");

  } else if (format == QLatin1String("jpg") || format == QLatin1String("jpeg")) {
    const QString sub = opts.value(QStringLiteral("jpgSubsampling"), QStringLiteral("420")).toString();
    const QString pixFmt = (sub == QLatin1String("444"))   ? QStringLiteral("yuvj444p")
                           : (sub == QLatin1String("422")) ? QStringLiteral("yuvj422p")
                                                           : QStringLiteral("yuvj420p");
    const int qscale = qBound(2, 31 - (quality * 29) / 100, 31);
    // Progressive JPEG needs jpegtran/Qt post-processing; the large-image path
    // uses FFmpeg's baseline MJPEG encoder and ignores that toggle.
    args << QStringLiteral("-c:v") << QStringLiteral("mjpeg") << QStringLiteral("-pix_fmt") << pixFmt
         << QStringLiteral("-q:v") << QString::number(qscale);
  } else if (format == QLatin1String("webp")) {
    const bool lossless = opts.value(QStringLiteral("webpLossless"), false).toBool();
    const int method = qBound(0, opts.value(QStringLiteral("webpMethod"), 4).toInt(), 6);
    args << QStringLiteral("-c:v")
         << (animatedOut ? QStringLiteral("libwebp_anim") : QStringLiteral("libwebp"))
         << QStringLiteral("-lossless") << (lossless ? QStringLiteral("1") : QStringLiteral("0"))
         << QStringLiteral("-compression_level") << QString::number(method) << QStringLiteral("-quality")
         << QString::number(quality);
    if (animatedOut)
      args << QStringLiteral("-loop") << QString::number(qMax(0, opts.value(QStringLiteral("gifLoop"), 0).toInt()));
  } else if (format == QLatin1String("gif")) {
    args << QStringLiteral("-c:v") << QStringLiteral("gif");
    if (animatedOut)
      args << QStringLiteral("-loop") << QString::number(qMax(0, opts.value(QStringLiteral("gifLoop"), 0).toInt()));
  } else if (format == QLatin1String("avif")) {
    const int crf = qBound(0, 63 - (quality * 63) / 100, 63);
    const int speed = qBound(0, opts.value(QStringLiteral("avifSpeed"), 6).toInt(), 8);
    const int bitDepth = opts.value(QStringLiteral("avifBitDepth"), 8).toInt();
    args << QStringLiteral("-c:v") << QStringLiteral("libaom-av1") << QStringLiteral("-still-picture")
         << QStringLiteral("1") << QStringLiteral("-crf") << QString::number(crf) << QStringLiteral("-cpu-used")
         << QString::number(speed) << QStringLiteral("-pix_fmt")
         << (bitDepth == 10 ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p"));
  } else if (format == QLatin1String("jp2")) {
    const bool lossless = opts.value(QStringLiteral("jp2Lossless"), false).toBool();
    args << QStringLiteral("-c:v") << QStringLiteral("jpeg2000");
    if (lossless)
      args << QStringLiteral("-pred") << QStringLiteral("1");
    else
      args << QStringLiteral("-q:v") << QString::number(qBound(1, 31 - (quality * 29) / 100, 31));
  } else if (format == QLatin1String("tiff")) {
    args << QStringLiteral("-c:v") << QStringLiteral("tiff") << QStringLiteral("-compression_algo")
         << opts.value(QStringLiteral("tiffCompression"), QStringLiteral("deflate")).toString();
  } else if (format == QLatin1String("tga")) {
    args << QStringLiteral("-c:v") << QStringLiteral("targa") << QStringLiteral("-rle")
         << (opts.value(QStringLiteral("tgaRle"), true).toBool() ? QStringLiteral("1") : QStringLiteral("0"));
  } else if (format == QLatin1String("qoi")) {
    args << QStringLiteral("-c:v") << QStringLiteral("qoi");
  } else if (format == QLatin1String("exr")) {
    args << QStringLiteral("-c:v") << QStringLiteral("exr") << QStringLiteral("-compression")
         << opts.value(QStringLiteral("exrCompression"), QStringLiteral("zip1")).toString();
  } else if (format == QLatin1String("bmp")) {
    args << QStringLiteral("-c:v") << QStringLiteral("bmp");
  } else if (format == QLatin1String("ppm")) {
    args << QStringLiteral("-c:v") << QStringLiteral("ppm");
  } else if (format == QLatin1String("hdr")) {
    args << QStringLiteral("-c:v") << QStringLiteral("hdr");
  } else {
    return {};
  }

  if (!animatedOut)
    args << QStringLiteral("-frames:v") << QStringLiteral("1");
  args << outputPath;
  return args;
}

QVariantMap ImageService::sourceInfo() const {
  QVariantMap info;
  if (m_sourcePath.isEmpty() || m_sourceImage.isNull() || m_sourceWidth <= 0 || m_sourceHeight <= 0) {
    info[QStringLiteral("valid")] = false;
    return info;
  }
  const QFileInfo fi(m_sourcePath);
  info[QStringLiteral("valid")] = true;
  info[QStringLiteral("fileName")] = fi.fileName();
  info[QStringLiteral("format")] = fi.suffix().toUpper();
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
    return fail(QStringLiteral("图片文件不存在"));
  }

  ensureProcessImageAllocationLimit();

  QImage img;
  QImageReader reader(filePath);
  reader.setAutoTransform(true);

  // Budget the declared dimensions before Qt allocates a full-size buffer. The
  // reader size can be invalid for a few exotic formats; those are decoded and
  // checked afterwards instead of being rejected blindly.
  const QSize declaredSize = reader.size();
  const bool declaredValid = declaredSize.isValid() && declaredSize.width() > 0 && declaredSize.height() > 0;
  const qint64 sourcePixelBudget = maxSourcePixels();
  if (declaredValid && static_cast<qint64>(declaredSize.width()) * declaredSize.height() > sourcePixelBudget) {
    return fail(QStringLiteral("图片尺寸过大（%1×%2），超过 %3 万像素的处理上限")
                    .arg(declaredSize.width())
                    .arg(declaredSize.height())
                    .arg(sourcePixelBudget / 10000));
  }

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
            return fail(QStringLiteral("动图单帧过大（%1×%2），超过 %3 MB 的内存预算")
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
      const qint64 frameBytes = static_cast<qint64>(frame.width()) * frame.height() * 4;
      if (outAnimFrames.isEmpty()) {
        if (frameBytes > frameBudget) {
          return fail(QStringLiteral("动图单帧过大（%1×%2），超过 %3 MB 的内存预算")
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
    if (!img.isNull() && outTotalFrameCount)
      *outTotalFrameCount = 1;
    if (!img.isNull() && static_cast<qint64>(img.width()) * img.height() > sourcePixelBudget) {
      return fail(QStringLiteral("图片尺寸过大（%1×%2），超过 %3 万像素的处理上限")
                      .arg(img.width())
                      .arg(img.height())
                      .arg(sourcePixelBudget / 10000));
    }
  }

  if (img.isNull()) {
    // Fallback: decode uncommon image formats (AVIF/HEIC/EXR/TGA/QOI/JP2) via FFmpeg
    QTemporaryFile tmp(QDir::tempPath() + "/ffchan_dec_XXXXXX.png");
    if (tmp.open()) {
      const QString tmpName = tmp.fileName();
      tmp.close();
      QProcess proc;
      proc.start(resolvedFFmpegPath(), QStringList() << "-y" << "-i" << filePath << "-frames:v" << "1" << tmpName);
      if (proc.waitForFinished(5000) && proc.exitCode() == 0) {
        img.load(tmpName);
      }
      if (!img.isNull() && outTotalFrameCount && *outTotalFrameCount == 0)
        *outTotalFrameCount = 1;
    }
  }

  if (img.isNull())
    return fail(QStringLiteral("无法解码该图片文件"));
  outStatic = std::move(img);
  return true;
}

QSize ImageService::probeImageDimensions(const QString &filePath) const {
  QImageReader reader(filePath);
  QSize declared = reader.size();
  if (declared.isValid() && declared.width() > 0 && declared.height() > 0) {
    // Report the orientation-corrected (display) size so preview, UI metadata
    // and FFmpeg output-size math all agree for EXIF-rotated sources. Any
    // transformation carrying the Rotate90 flag (4..7) transposes the axes.
    if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)) {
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
                                QStringLiteral("csv=p=0:s=x"), filePath},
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

  // Preferred path: Qt decodes the first frame directly at the preview size.
  // Some handlers ignore setScaledSize internally, but the retained image is
  // still bounded; the fallback below covers formats that fail entirely.
  const QSize rawSize = QImageReader(filePath).size();
  if (rawSize.isValid() && rawSize.width() > 0 && rawSize.height() > 0) {
    QImageReader reader(filePath);
    // Scale the raw bitmap, then apply EXIF orientation ourselves: Qt's
    // autoTransform + scaledSize combination transposes the aspect ratio.
    reader.setAutoTransform(false);
    QSize target = rawSize;
    if (rawSize.width() > 640 || rawSize.height() > 640)
      target = rawSize.scaled(QSize(640, 640), Qt::KeepAspectRatio);
    reader.setScaledSize(target);
    QImage img = reader.read();
    if (!img.isNull()) {
      outPreview = applyImageTransformation(img, reader.transformation());
      return true;
    }
  }

  QTemporaryFile tmp(QDir::tempPath() + QStringLiteral("/ffchan_large_prev_XXXXXX.png"));
  if (!tmp.open()) {
    if (outError)
      *outError = QStringLiteral("无法创建超大图片预览的临时文件");
    return false;
  }
  const QString tmpName = tmp.fileName();
  tmp.close();

  QProcess proc;
  QString procError;
  const QStringList args{QStringLiteral("-y"),
                         QStringLiteral("-i"),
                         filePath,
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
                      ? QStringLiteral("生成超大图片预览失败：%1")
                            .arg(cleanEngineOutput(QString::fromUtf8(proc.readAllStandardError())).left(240))
                      : QStringLiteral("生成超大图片预览超时");
    }
    return false;
  }
  if (!outPreview.load(tmpName)) {
    if (outError)
      *outError = QStringLiteral("超大图片预览解码失败");
    return false;
  }
  return true;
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
  m_loadWarning =
      QStringLiteral("超大图片（%1×%2，%3 万像素）：已关闭编辑，仅支持格式转换与输出尺寸调整")
          .arg(m_sourceWidth)
          .arg(m_sourceHeight)
          .arg((static_cast<qint64>(m_sourceWidth) * m_sourceHeight) / 10000);
  // The pictures page shows the localized `pictures.largeMode.notice` for this
  // mode; a keyed duplicate banner would only repeat it in another language.
  m_loadWarningKey.clear();
  m_loadWarningArgs.clear();
  m_lastSuccess = true;
  m_lastMessage = m_loadWarning;

  emit strokesChanged();
  emit sourceChanged();
  emit currentFrameChanged();
  emit animPlayingChanged();
  emit previewChanged();
  emit statusChanged();
}

bool ImageService::loadLargeImage(const QString &filePath, const QSize &declaredSize) {
  QImage preview;
  QString error;
  if (!decodeLargePreview(filePath, preview, &error)) {
    m_lastSuccess = false;
    m_lastMessage = error.isEmpty() ? QStringLiteral("无法解码该图片文件") : error;
    emit statusChanged();
    return false;
  }
  activateLargeMode(filePath, declaredSize, preview);
  return true;
}

bool ImageService::loadImage(const QString &filePath) {
  if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
    m_lastSuccess = false;
    m_lastMessage = QStringLiteral("图片文件不存在");
    emit statusChanged();
    return false;
  }

  const QString ext = QFileInfo(filePath).suffix().toLower();
  if (!isAllowedImageExt(ext)) {
    m_lastSuccess = false;
    m_lastMessage = QStringLiteral("仅支持图片格式，无法导入音视频或文档");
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
    m_lastMessage = QStringLiteral("图片尺寸过大（%1×%2），超过 %3 万像素的处理上限")
                        .arg(declaredSize.width())
                        .arg(declaredSize.height())
                        .arg(absoluteBudget / 10000);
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
    m_lastMessage = decodeError.isEmpty() ? QStringLiteral("无法解码该图片文件") : decodeError;
    emit statusChanged();
    return false;
  }

  const QString warning = framesTruncated ? QStringLiteral("动图帧数过多，仅加载前 %1 帧（共 %2 帧，内存上限 %3 MB）")
                                                .arg(animFrames.size())
                                                .arg(totalFrameCount)
                                                .arg(animFrameBudgetBytes() / (1024 * 1024))
                                          : QString();
  m_loadWarningKey = framesTruncated ? QStringLiteral("pictures.loadWarning.animTruncated") : QString();
  m_loadWarningArgs =
      framesTruncated
          ? QVariantList{static_cast<qlonglong>(animFrames.size()), totalFrameCount,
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

  emit strokesChanged();
  emit sourceChanged();
  emit currentFrameChanged();
  emit animPlayingChanged();
  emit previewChanged();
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
  m_lastSuccess = true;
  emit strokesChanged();
  emit sourceChanged();
  emit currentFrameChanged();
  emit animPlayingChanged();
  emit previewChanged();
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
    const double snappedDeg = (!qFuzzyIsNull(rawRot) && std::abs(rawRot - nearestQuarter) < 1e-6) ? nearestQuarter : 0.0;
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

QImage ImageService::applyCrop(const QImage &src, const QVariantMap &opts) const {
  if (!opts.value("cropEnabled", false).toBool() || src.isNull())
    return src;
  const int w = src.width();
  const int h = src.height();
  const int cx = qBound(0, static_cast<int>(qRound(opts.value("cropX", 0.0).toDouble() * w)), w - 1);
  const int cy = qBound(0, static_cast<int>(qRound(opts.value("cropY", 0.0).toDouble() * h)), h - 1);
  const int cw = qBound(1, static_cast<int>(qRound(opts.value("cropW", 1.0).toDouble() * w)), w - cx);
  const int ch = qBound(1, static_cast<int>(qRound(opts.value("cropH", 1.0).toDouble() * h)), h - cy);

  // Crop-frame rotation: the crop rectangle itself is tilted by +angle on the
  // upright source picture. Cutting it out upright rotates the picture by -angle
  // about the crop centre, keeping exact 1:1 correspondence with the preview.
  const double rawAngle = opts.value("cropAngle", 0.0).toDouble();
  const double angle = std::fmod(rawAngle, 360.0);
  if (!qFuzzyIsNull(angle)) {
    const double centerX = (opts.value("cropX", 0.0).toDouble() + opts.value("cropW", 1.0).toDouble() / 2.0) * w;
    const double centerY = (opts.value("cropY", 0.0).toDouble() + opts.value("cropH", 1.0).toDouble() / 2.0) * h;
    const QString rotateAlgo = opts.value(QStringLiteral("rotateAlgo"), QStringLiteral("supersample")).toString();
    return rotateAffineWithAlgo(src, cw, ch, centerX, centerY, cw / 2.0, ch / 2.0, -angle, 1.0, rotateAlgo);
  }

  if (cx == 0 && cy == 0 && cw == w && ch == h)
    return src;
  return src.copy(cx, cy, cw, ch);
}

QImage ImageService::applyTransform(const QImage &src, double rotateDeg, bool flipH, bool flipV, bool fast,
                                    bool rotateScale, bool rotateCropOverflow, const QString &rotateAlgo) const {
  Q_UNUSED(fast);
  QImage img = src;
  if (flipH || flipV) {
    Qt::Orientations orient;
    if (flipH)
      orient |= Qt::Horizontal;
    if (flipV)
      orient |= Qt::Vertical;
    img = flippedImage(img, orient);
  }
  img = img.convertToFormat(QImage::Format_ARGB32);
  if (qFuzzyIsNull(rotateDeg))
    return img;

  // Exact quarter turns are pixel-perfect and swap the canvas dimensions;
  // all modes behave identically there (nothing to fit or crop).
  const double nearestQuarter = qRound(rotateDeg / 90.0) * 90.0;
  if (std::abs(rotateDeg - nearestQuarter) < 1e-6) {
    QTransform tf;
    tf.rotate(rotateDeg);
    return img.transformed(tf).convertToFormat(QImage::Format_ARGB32);
  }

  // rotateScale OFF + rotateCropOverflow OFF: keep the picture at 100% scale
  // and expand the canvas to the rotated bounding box.
  if (!rotateScale && !rotateCropOverflow) {
    const int sw = img.width();
    const int sh = img.height();
    const double rad = qDegreesToRadians(rotateDeg);
    const int outW = qMax(1, static_cast<int>(qCeil(sw * std::abs(std::cos(rad)) + sh * std::abs(std::sin(rad)))));
    const int outH = qMax(1, static_cast<int>(qCeil(sw * std::abs(std::sin(rad)) + sh * std::abs(std::cos(rad)))));
    return rotateAffineWithAlgo(img, outW, outH, sw / 2.0, sh / 2.0, outW / 2.0, outH / 2.0, rotateDeg, 1.0,
                                rotateAlgo);
  }

  // Otherwise keep the original canvas orientation/size (180-degree multiples
  // preserve WxH): either scale the rotated picture down to fit completely
  // inside (rotateScale=true), or keep 1:1 scale and crop overflow (rotateCropOverflow=true).
  const int orientationQuarter = qRound(rotateDeg / 180.0) * 2; // 0, +/-2
  if (orientationQuarter != 0) {
    QTransform tf;
    tf.rotate(orientationQuarter * 90.0);
    img = img.transformed(tf);
  }
  const double residual = rotateDeg - orientationQuarter * 90.0;
  if (qFuzzyIsNull(residual))
    return img.convertToFormat(QImage::Format_ARGB32);

  const int outW = img.width();
  const int outH = img.height();
  if (outW <= 0 || outH <= 0)
    return img.convertToFormat(QImage::Format_ARGB32);

  double scale = 1.0;
  if (rotateScale) {
    const double rad = qDegreesToRadians(residual);
    const double cosR = std::abs(std::cos(rad));
    const double sinR = std::abs(std::sin(rad));

    // Bounding box of the rotated picture must stay inside outW x outH.
    const double bboxW = outW * cosR + outH * sinR;
    const double bboxH = outW * sinR + outH * cosR;
    if (bboxW > 0.0 && bboxH > 0.0)
      scale = std::min(1.0, std::min(outW / bboxW, outH / bboxH));
  }

  return rotateAffineWithAlgo(img, outW, outH, outW / 2.0, outH / 2.0, outW / 2.0, outH / 2.0, residual, scale,
                              rotateAlgo);
}

QImage ImageService::applyMatting(const QImage &src, const QVariantMap &opts,
                                  const QVector<MattingStroke> *strokesOverride) const {
  const QVector<MattingStroke> &strokes = strokesOverride ? *strokesOverride : m_strokes;
  const QString mode = opts.value("mattingMode", "none").toString();
  const bool hasRegion = opts.value("useRegionBox", false).toBool();
  const bool hasStrokes = !opts.value("ignoreStrokes", false).toBool() && !strokes.isEmpty();

  // "Off" really means off: while no matting mode is selected neither the region
  // box nor leftover brush strokes may touch the picture (painting a stroke
  // auto-selects a mode in the UI, so strokes never exist with mode "none" in
  // normal use).
  if (mode.isEmpty() || mode == "none")
    return src;

  QImage img = src.convertToFormat(QImage::Format_ARGB32);
  const int w = img.width();
  const int h = img.height();
  if (w <= 0 || h <= 0)
    return src;

  const QColor keyColor(opts.value("keyColor", "#ffffff").toString());
  const QRgb keyRgb = keyColor.rgb();
  const int tolerance = qBound(0, opts.value("mattingTolerance", 22).toInt(), 100);
  const int feather = qBound(0, opts.value("mattingFeather", 10).toInt(), 40);
  const double thresh = (tolerance / 100.0) * 260.0;
  const double featherRange = (feather / 100.0) * 130.0;
  const double outerThresh = thresh + featherRange;

  // Alpha mask (0..255), initialized from source alpha; keep origAlpha so "Keep" never turns transparent areas black!
  QVector<quint8> origAlpha(static_cast<qsizetype>(w) * h);
  QVector<quint8> mask(static_cast<qsizetype>(w) * h);
  for (int y = 0; y < h; ++y) {
    const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
    for (int x = 0; x < w; ++x) {
      const quint8 a = static_cast<quint8>(qAlpha(line[x]));
      origAlpha[y * w + x] = a;
      mask[y * w + x] = a;
    }
  }

  // Step A: PPT-style Region Bounding Box (outside box is auto-removed unless painted Keep)
  int rx1 = 0, ry1 = 0, rx2 = w - 1, ry2 = h - 1;
  if (hasRegion) {
    const double regX = opts.value("regionX", 0.0).toDouble();
    const double regY = opts.value("regionY", 0.0).toDouble();
    const double regW = opts.value("regionW", 1.0).toDouble();
    const double regH = opts.value("regionH", 1.0).toDouble();
    rx1 = qBound(0, static_cast<int>(regX * w), w - 1);
    ry1 = qBound(0, static_cast<int>(regY * h), h - 1);
    rx2 = qBound(rx1, static_cast<int>((regX + regW) * w), w - 1);
    ry2 = qBound(ry1, static_cast<int>((regY + regH) * h), h - 1);

    if (rx1 > 0 || ry1 > 0 || rx2 < w - 1 || ry2 < h - 1) {
      for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
          if (x < rx1 || x > rx2 || y < ry1 || y > ry2) {
            mask[y * w + x] = 0;
          }
        }
      }
    }
  }

  // Step B: Base Color Key / Flood-Fill / Adaptive Border-Model Matting
  QVector<QRgb> bgPalette;
  if (mode == "global") {
    bgPalette.append(keyRgb);
    for (int y = ry1; y <= ry2; ++y) {
      const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
      for (int x = rx1; x <= rx2; ++x) {
        const int idx = y * w + x;
        if (mask[idx] == 0)
          continue;
        const double dist = colorDistanceRgb(line[x], keyRgb);
        if (dist <= thresh) {
          mask[idx] = 0;
        } else if (featherRange > 0.0 && dist < outerThresh) {
          mask[idx] = static_cast<quint8>(qRound(mask[idx] * ((dist - thresh) / featherRange)));
        }
      }
    }
  } else if (mode == "flood" || mode == "ppt") {
    if (mode == "ppt" && opts.value("autoBorderColor", true).toBool()) {
      bgPalette = sampleBorderPalette(img, origAlpha, w, rx1, ry1, rx2, ry2, qMax(22.0, thresh * 0.55));
    }
    if (bgPalette.isEmpty()) {
      bgPalette.append(keyRgb);
    }

    QVector<quint8> visited(static_cast<qsizetype>(w) * h, 0);
    QQueue<QPoint> queue;
    auto rowAt = [&img](int y) { return reinterpret_cast<const QRgb *>(img.constScanLine(y)); };

    const bool isPpt = (mode == "ppt");
    const double effectiveOuter = isPpt ? (thresh + featherRange * 1.15 + (featherRange == 0.0 ? 8.0 : 0.0)) : outerThresh;
    const double stepLimit = qMax(20.0, thresh * 0.65);

    auto trySeed = [&](int x, int y) {
      const int idx = y * w + x;
      if (visited[idx])
        return;
      if (origAlpha[idx] == 0 || minPaletteDistance(rowAt(y)[x], bgPalette) <= effectiveOuter) {
        visited[idx] = 1;
        queue.enqueue(QPoint(x, y));
      }
    };

    for (int x = rx1; x <= rx2; ++x) {
      trySeed(x, ry1);
      trySeed(x, ry2);
    }
    for (int y = ry1; y <= ry2; ++y) {
      trySeed(rx1, y);
      trySeed(rx2, y);
    }

    static const int dx[4] = {1, -1, 0, 0};
    static const int dy[4] = {0, 0, 1, -1};
    while (!queue.isEmpty()) {
      const QPoint pt = queue.dequeue();
      const int x = pt.x(), y = pt.y();
      const int idx = y * w + x;
      const QRgb px = rowAt(y)[x];
      const bool wasTransparent = (origAlpha[idx] == 0);
      const double dist = wasTransparent ? 0.0 : minPaletteDistance(px, bgPalette);
      if (wasTransparent || dist <= thresh) {
        if (!wasTransparent)
          mask[idx] = 0;
        for (int k = 0; k < 4; ++k) {
          const int nx = x + dx[k], ny = y + dy[k];
          if (nx < rx1 || nx > rx2 || ny < ry1 || ny > ry2)
            continue;
          const int nIdx = ny * w + nx;
          if (visited[nIdx])
            continue;
          if (origAlpha[nIdx] == 0) {
            visited[nIdx] = 1;
            queue.enqueue(QPoint(nx, ny));
            continue;
          }
          const QRgb nPx = rowAt(ny)[nx];
          if (minPaletteDistance(nPx, bgPalette) <= effectiveOuter) {
            if (isPpt && !wasTransparent && colorDistanceRgb(nPx, px) > stepLimit)
              continue;
            visited[nIdx] = 1;
            queue.enqueue(QPoint(nx, ny));
          }
        }
      } else if (featherRange > 0.0 && dist < effectiveOuter) {
        mask[idx] = static_cast<quint8>(qRound(mask[idx] * ((dist - thresh) / (effectiveOuter - thresh))));
      }
    }
  }

  // Step B2: True spatial edge feathering along matting-cut boundaries
  if (feather > 0 && (mode != "none" || hasRegion)) {
    applySpatialEdgeFeather(mask, origAlpha, w, h, feather);
  }

  // Step C: Apply Keep (Foreground) & Remove (Background) Brush Strokes
  if (hasStrokes) {
    applyBrushStrokes(img, origAlpha, mask, strokes, thresh);
  }

  // Write final alpha back to image (with edge color decontamination & optional PPT magenta preview tint)
  const bool showPptOverlay = opts.value("showPptOverlay", false).toBool();
  const bool canDecontaminate = !bgPalette.isEmpty();
  for (int y = 0; y < h; ++y) {
    QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
    for (int x = 0; x < w; ++x) {
      const QRgb px = line[x];
      const int idx = y * w + x;
      const quint8 a = mask[idx];
      if (showPptOverlay && a < 128 && origAlpha[idx] > 0) {
        // PowerPoint-style soft magenta highlight ONLY for opaque pixels marked to be removed
        const int r = qMin(255, (qRed(px) * 4 + 215 * 6) / 10);
        const int g = (qGreen(px) * 4 + 65 * 6) / 10;
        const int b = qMin(255, (qBlue(px) * 4 + 175 * 6) / 10);
        line[x] = qRgba(r, g, b, 220);
      } else if (canDecontaminate && a > 0 && a < 245 && a < origAlpha[idx]) {
        const double alphaFrac = a / 255.0;
        if (alphaFrac >= 0.12) {
          QRgb bg = bgPalette.first();
          if (bgPalette.size() > 1)
            minPaletteDistance(px, bgPalette, &bg);
          const double inv = 1.0 - alphaFrac;
          const double fr = qBound(0.0, (qRed(px) - inv * qRed(bg)) / alphaFrac, 255.0);
          const double fg = qBound(0.0, (qGreen(px) - inv * qGreen(bg)) / alphaFrac, 255.0);
          const double fb = qBound(0.0, (qBlue(px) - inv * qBlue(bg)) / alphaFrac, 255.0);
          const int nr = qBound(0, qRound(qRed(px) + 0.65 * (fr - qRed(px))), 255);
          const int ng = qBound(0, qRound(qGreen(px) + 0.65 * (fg - qGreen(px))), 255);
          const int nb = qBound(0, qRound(qBlue(px) + 0.65 * (fb - qBlue(px))), 255);
          line[x] = qRgba(nr, ng, nb, a);
        } else {
          line[x] = qRgba(qRed(px), qGreen(px), qBlue(px), a);
        }
      } else {
        line[x] = qRgba(qRed(px), qGreen(px), qBlue(px), a);
      }
    }
  }

  return img;
}

QImage ImageService::applyColorAdjust(const QImage &src, int brightness, int contrast, int saturation,
                                      int hueShift) const {
  if (brightness == 0 && contrast == 0 && saturation == 0 && hueShift == 0) {
    return src;
  }

  QImage img = src.convertToFormat(QImage::Format_ARGB32);
  const double brightShift = brightness * 2.55;
  const double contrastFactor = (100.0 + contrast) / 100.0;
  const double satFactor = (100.0 + saturation) / 100.0;

  for (int y = 0; y < img.height(); ++y) {
    QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
    for (int x = 0; x < img.width(); ++x) {
      const QRgb px = line[x];
      const int a = qAlpha(px);
      if (a == 0)
        continue;

      double r = (qRed(px) - 128.0) * contrastFactor + 128.0 + brightShift;
      double g = (qGreen(px) - 128.0) * contrastFactor + 128.0 + brightShift;
      double b = (qBlue(px) - 128.0) * contrastFactor + 128.0 + brightShift;

      if (saturation != 0) {
        const double luma = 0.299 * r + 0.587 * g + 0.114 * b;
        r = luma + (r - luma) * satFactor;
        g = luma + (g - luma) * satFactor;
        b = luma + (b - luma) * satFactor;
      }

      int ri = qBound(0, static_cast<int>(qRound(r)), 255);
      int gi = qBound(0, static_cast<int>(qRound(g)), 255);
      int bi = qBound(0, static_cast<int>(qRound(b)), 255);

      if (hueShift != 0) {
        QColor c(ri, gi, bi);
        int h = c.hslHue();
        if (h >= 0) {
          c.setHsl((h + hueShift + 360) % 360, c.hslSaturation(), c.lightness(), a);
          ri = c.red();
          gi = c.green();
          bi = c.blue();
        }
      }

      line[x] = qRgba(ri, gi, bi, a);
    }
  }
  return img;
}

QImage ImageService::applyBoxBlur(const QImage &src, int radius) const {
  if (radius <= 0 || src.isNull())
    return src;
  const int r = qBound(1, radius, 25);
  const int w = src.width();
  const int h = src.height();
  QImage tmp(w, h, QImage::Format_ARGB32);
  QImage out(w, h, QImage::Format_ARGB32);

  // Two separable sliding-window passes keep the blur O(w*h) instead of
  // O(w*h*radius); a 6000x4000 export with r=25 used to run ~1.2 G inner
  // iterations per pass.
  for (int y = 0; y < h; ++y) {
    const QRgb *inLine = reinterpret_cast<const QRgb *>(src.constScanLine(y));
    QRgb *tmpLine = reinterpret_cast<QRgb *>(tmp.scanLine(y));
    int sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
    for (int i = 0; i <= r && i < w; ++i) {
      const QRgb px = inLine[i];
      sr += qRed(px);
      sg += qGreen(px);
      sb += qBlue(px);
      sa += qAlpha(px);
      ++cnt;
    }
    for (int x = 0; x < w; ++x) {
      tmpLine[x] = qRgba(sr / cnt, sg / cnt, sb / cnt, sa / cnt);
      const int addX = x + r + 1;
      const int dropX = x - r;
      if (addX < w) {
        const QRgb px = inLine[addX];
        sr += qRed(px);
        sg += qGreen(px);
        sb += qBlue(px);
        sa += qAlpha(px);
        ++cnt;
      }
      if (dropX >= 0) {
        const QRgb px = inLine[dropX];
        sr -= qRed(px);
        sg -= qGreen(px);
        sb -= qBlue(px);
        sa -= qAlpha(px);
        --cnt;
      }
    }
  }

  for (int x = 0; x < w; ++x) {
    int sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
    for (int j = 0; j <= r && j < h; ++j) {
      const QRgb px = reinterpret_cast<const QRgb *>(tmp.constScanLine(j))[x];
      sr += qRed(px);
      sg += qGreen(px);
      sb += qBlue(px);
      sa += qAlpha(px);
      ++cnt;
    }
    for (int y = 0; y < h; ++y) {
      reinterpret_cast<QRgb *>(out.scanLine(y))[x] = qRgba(sr / cnt, sg / cnt, sb / cnt, sa / cnt);
      const int addY = y + r + 1;
      const int dropY = y - r;
      if (addY < h) {
        const QRgb px = reinterpret_cast<const QRgb *>(tmp.constScanLine(addY))[x];
        sr += qRed(px);
        sg += qGreen(px);
        sb += qBlue(px);
        sa += qAlpha(px);
        ++cnt;
      }
      if (dropY >= 0) {
        const QRgb px = reinterpret_cast<const QRgb *>(tmp.constScanLine(dropY))[x];
        sr -= qRed(px);
        sg -= qGreen(px);
        sb -= qBlue(px);
        sa -= qAlpha(px);
        --cnt;
      }
    }
  }
  return out;
}

QImage applyMotionBlur(const QImage &src, int radius) {
  if (radius <= 0 || src.isNull())
    return src;
  const QImage img = src.convertToFormat(QImage::Format_ARGB32);
  const int w = img.width();
  const int h = img.height();
  const int r = qBound(1, radius, 40);
  QImage out(w, h, QImage::Format_ARGB32);

  for (int y = 0; y < h; ++y) {
    const QRgb *inLine = reinterpret_cast<const QRgb *>(img.constScanLine(y));
    QRgb *outLine = reinterpret_cast<QRgb *>(out.scanLine(y));
    int sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
    for (int i = 0; i <= r && i < w; ++i) {
      const QRgb px = inLine[i];
      sr += qRed(px);
      sg += qGreen(px);
      sb += qBlue(px);
      sa += qAlpha(px);
      ++cnt;
    }
    for (int x = 0; x < w; ++x) {
      outLine[x] = qRgba(sr / cnt, sg / cnt, sb / cnt, sa / cnt);
      const int addX = x + r + 1;
      const int dropX = x - r;
      if (addX < w) {
        const QRgb px = inLine[addX];
        sr += qRed(px);
        sg += qGreen(px);
        sb += qBlue(px);
        sa += qAlpha(px);
        ++cnt;
      }
      if (dropX >= 0) {
        const QRgb px = inLine[dropX];
        sr -= qRed(px);
        sg -= qGreen(px);
        sb -= qBlue(px);
        sa -= qAlpha(px);
        --cnt;
      }
    }
  }
  return out;
}

QImage ImageService::applyFilters(const QImage &src, const QVariantMap &opts) const {
  const QString preset = opts.value("filterPreset", "none").toString();
  const int blurRadius = qBound(0, opts.value("blurRadius", 0).toInt(), 25);
  const QString blurAlgo = opts.value("blurAlgo", "gaussian").toString();
  const int sharpen = qBound(0, opts.value("sharpen", 0).toInt(), 100);
  const QColor tintColor(opts.value("tintColor", "#ff9ec4").toString());
  const int tintStrength = qBound(0, opts.value("tintStrength", 0).toInt(), 100);
  const int vignette = qBound(0, opts.value("vignette", 0).toInt(), 100);

  if (preset == "none" && blurRadius == 0 && sharpen == 0 && tintStrength == 0 && vignette == 0) {
    return src;
  }

  QImage img = src.convertToFormat(QImage::Format_ARGB32);

  // 1. Blur
  if (blurRadius > 0) {
    if (blurAlgo == QStringLiteral("box")) {
      img = applyBoxBlur(img, blurRadius);
    } else if (blurAlgo == QStringLiteral("motion")) {
      img = applyMotionBlur(img, blurRadius);
    } else {
      const int r = qMax(1, (blurRadius + 1) / 2);
      img = applyBoxBlur(applyBoxBlur(applyBoxBlur(img, r), r), r);
    }
  }

  // 2. Unsharp mask sharpen
  if (sharpen > 0) {
    QImage blurred = applyBoxBlur(img, 2);
    const double amt = (sharpen / 100.0) * 1.6;
    for (int y = 0; y < img.height(); ++y) {
      QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
      const QRgb *bLine = reinterpret_cast<const QRgb *>(blurred.constScanLine(y));
      for (int x = 0; x < img.width(); ++x) {
        const QRgb o = line[x];
        const QRgb b = bLine[x];
        int r = qBound(0, static_cast<int>(qRed(o) + (qRed(o) - qRed(b)) * amt), 255);
        int g = qBound(0, static_cast<int>(qGreen(o) + (qGreen(o) - qGreen(b)) * amt), 255);
        int bl = qBound(0, static_cast<int>(qBlue(o) + (qBlue(o) - qBlue(b)) * amt), 255);
        line[x] = qRgba(r, g, bl, qAlpha(o));
      }
    }
  }

  // 3. Preset + Color Tint + Vignette (single pixel pass!)
  if (preset != "none" || tintStrength > 0 || vignette > 0) {
    const int w = img.width();
    const int h = img.height();
    const double cx = w * 0.5;
    const double cy = h * 0.5;
    const double maxDistSq = cx * cx + cy * cy;
    const double tintA = tintStrength / 100.0;
    const double vigA = vignette / 100.0;

    for (int y = 0; y < h; ++y) {
      QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
      for (int x = 0; x < w; ++x) {
        const QRgb px = line[x];
        const int a = qAlpha(px);
        if (a == 0)
          continue;

        double r = qRed(px);
        double g = qGreen(px);
        double b = qBlue(px);

        if (preset == "grayscale") {
          const double l = 0.299 * r + 0.587 * g + 0.114 * b;
          r = g = b = l;
        } else if (preset == "sepia") {
          const double nr = 0.393 * r + 0.769 * g + 0.189 * b;
          const double ng = 0.349 * r + 0.686 * g + 0.168 * b;
          const double nb = 0.272 * r + 0.534 * g + 0.131 * b;
          r = nr;
          g = ng;
          b = nb;
        } else if (preset == "invert") {
          r = 255.0 - r;
          g = 255.0 - g;
          b = 255.0 - b;
        } else if (preset == "cool") {
          r *= 0.88;
          g *= 0.98;
          b = qMin(255.0, b * 1.16 + 10.0);
        } else if (preset == "warm") {
          r = qMin(255.0, r * 1.12 + 10.0);
          g = qMin(255.0, g * 1.04 + 4.0);
          b *= 0.86;
        } else if (preset == "vintage") {
          r = (r - 128.0) * 0.88 + 136.0;
          g = (g - 128.0) * 0.86 + 130.0;
          b = (b - 128.0) * 0.80 + 118.0;
        } else if (preset == "cyber") {
          r = qMin(255.0, (r - 120.0) * 1.28 + 135.0);
          g = (g - 128.0) * 1.10 + 120.0;
          b = qMin(255.0, (b - 115.0) * 1.32 + 145.0);
        }

        if (tintStrength > 0 && tintColor.isValid()) {
          r = r * (1.0 - tintA) + tintColor.red() * tintA;
          g = g * (1.0 - tintA) + tintColor.green() * tintA;
          b = b * (1.0 - tintA) + tintColor.blue() * tintA;
        }

        if (vignette > 0 && maxDistSq > 1.0) {
          const double dx = x - cx;
          const double dy = y - cy;
          const double norm = (dx * dx + dy * dy) / maxDistSq;
          const double factor = qMax(0.15, 1.0 - norm * vigA * 0.85);
          r *= factor;
          g *= factor;
          b *= factor;
        }

        line[x] = qRgba(qBound(0, static_cast<int>(qRound(r)), 255), qBound(0, static_cast<int>(qRound(g)), 255),
                        qBound(0, static_cast<int>(qRound(b)), 255), a);
      }
    }
  }

  return img;
}

QImage ImageService::applyRoundedCorners(const QImage &src, int radiusPercent) const {
  if (radiusPercent <= 0 || src.isNull())
    return src;

  QImage result(src.size(), QImage::Format_ARGB32);
  result.fill(Qt::transparent);

  const qreal minDim = qMin(src.width(), src.height());
  const qreal radius = (qBound(0, radiusPercent, 50) / 100.0) * minDim;

  QPainter painter(&result);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

  QPainterPath path;
  path.addRoundedRect(QRectF(0, 0, src.width(), src.height()), radius, radius);
  painter.setClipPath(path);
  painter.drawImage(0, 0, src);
  painter.end();

  return result;
}

QImage ImageService::applyAlphaReplacement(const QImage &src, const QString &mode, const QColor &fillColor) const {
  if (src.isNull())
    return src;
  QImage out(src.size(), QImage::Format_RGB32);
  QPainter p(&out);
  if (mode == "checker") {
    const int step = qMax(8, qMin(src.width(), src.height()) / 40);
    out.fill(QColor("#FFFFFF"));
    const QColor grey("#DCDFE6");
    for (int y = 0; y < out.height(); y += step) {
      for (int x = 0; x < out.width(); x += step) {
        if (((x / step) + (y / step)) % 2 == 1) {
          p.fillRect(x, y, step, step, grey);
        }
      }
    }
  } else {
    out.fill(fillColor.isValid() ? fillColor : Qt::white);
  }
  p.drawImage(0, 0, src);
  p.end();
  return out;
}

QImage ImageService::scaleWithAlgorithm(const QImage &src, int targetW, int targetH, const QString &algo) const {
  if (src.isNull() || (targetW <= 0 && targetH <= 0))
    return src;

  int outW = targetW;
  int outH = targetH;
  if (outW > 0 && outH <= 0) {
    outH = qMax(1, qRound(static_cast<double>(src.height()) * outW / src.width()));
  } else if (outH > 0 && outW <= 0) {
    outW = qMax(1, qRound(static_cast<double>(src.width()) * outH / src.height()));
  }
  // Defense in depth for direct callers: never allocate an absurd intermediate.
  if (outW > 0 && outH > 0 && static_cast<qint64>(outW) * outH > kMaxExportPixels) {
    const double factor = std::sqrt(static_cast<double>(kMaxExportPixels) / (static_cast<double>(outW) * outH));
    outW = qMax(1, static_cast<int>(outW * factor));
    outH = qMax(1, static_cast<int>(outH * factor));
  }
  if (outW == src.width() && outH == src.height())
    return src;

  // Pure naive point sampling (取单像素)
  if (algo == "single_pixel") {
    QImage in = src.convertToFormat(QImage::Format_ARGB32);
    QImage out(outW, outH, QImage::Format_ARGB32);
    const int sw = in.width(), sh = in.height();
    for (int y = 0; y < outH; ++y) {
      const int sy = qBound(0, static_cast<int>((static_cast<double>(y) + 0.5) * sh / outH), sh - 1);
      const QRgb *sLine = reinterpret_cast<const QRgb *>(in.constScanLine(sy));
      QRgb *dLine = reinterpret_cast<QRgb *>(out.scanLine(y));
      for (int x = 0; x < outW; ++x) {
        const int sx = qBound(0, static_cast<int>((static_cast<double>(x) + 0.5) * sw / outW), sw - 1);
        dLine[x] = sLine[sx];
      }
    }
    return out;
  }

  // Pure naive box mean averaging (取平均色)
  if (algo == "box_average") {
    QImage in = src.convertToFormat(QImage::Format_ARGB32);
    QImage out(outW, outH, QImage::Format_ARGB32);
    const int sw = in.width(), sh = in.height();
    for (int y = 0; y < outH; ++y) {
      const int y0 = qBound(0, static_cast<int>(std::floor(static_cast<double>(y) * sh / outH)), sh - 1);
      const int y1 = qBound(y0, static_cast<int>(std::ceil(static_cast<double>(y + 1) * sh / outH)) - 1, sh - 1);
      QRgb *dLine = reinterpret_cast<QRgb *>(out.scanLine(y));
      for (int x = 0; x < outW; ++x) {
        const int x0 = qBound(0, static_cast<int>(std::floor(static_cast<double>(x) * sw / outW)), sw - 1);
        const int x1 = qBound(x0, static_cast<int>(std::ceil(static_cast<double>(x + 1) * sw / outW)) - 1, sw - 1);
        qint64 sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
        for (int sy = y0; sy <= y1; ++sy) {
          const QRgb *sLine = reinterpret_cast<const QRgb *>(in.constScanLine(sy));
          for (int sx = x0; sx <= x1; ++sx) {
            const QRgb px = sLine[sx];
            sr += qRed(px);
            sg += qGreen(px);
            sb += qBlue(px);
            sa += qAlpha(px);
            cnt++;
          }
        }
        dLine[x] = cnt > 0 ? qRgba(sr / cnt, sg / cnt, sb / cnt, sa / cnt) : qRgba(0, 0, 0, 0);
      }
    }
    return out;
  }

  if (algo == "neighbor") {
    return src.scaled(outW, outH, Qt::IgnoreAspectRatio, Qt::FastTransformation);
  }

  QTemporaryFile inTmp(QDir::tempPath() + "/ffchan_sc_in_XXXXXX.png");
  QTemporaryFile outTmp(QDir::tempPath() + "/ffchan_sc_out_XXXXXX.png");
  if (inTmp.open() && outTmp.open()) {
    const QString inName = inTmp.fileName();
    const QString outName = outTmp.fileName();
    inTmp.close();
    outTmp.close();

    if (src.save(inName, "PNG")) {
      static const QStringList valid = {"lanczos", "bicubic", "bilinear", "neighbor", "spline", "area"};
      const QString safeAlgo = valid.contains(algo) ? algo : QStringLiteral("lanczos");
      QProcess proc;
      proc.start(resolvedFFmpegPath(),
                 QStringList() << "-y" << "-i" << inName << "-vf"
                               << QStringLiteral("scale=%1:%2:flags=%3").arg(outW).arg(outH).arg(safeAlgo) << outName);
      if (proc.waitForFinished(8000) && proc.exitCode() == 0) {
        QImage scaled(outName);
        if (!scaled.isNull()) {
          return scaled.convertToFormat(QImage::Format_ARGB32);
        }
      }
    }
  }

  return src.scaled(outW, outH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QImage ImageService::processImage(const QImage &src, const QVariantMap &opts, bool forPreview,
                                  const QVector<MattingStroke> *strokesOverride) const {
  QImage img = src;

  // While the crop overlay is being adjusted the preview shows the picture BEFORE
  // crop AND before rotation/flip: the crop rectangle is defined in source-image
  // coordinates, so rotating underneath it would make the box and handles drift
  // away from the area they actually select.
  const bool editingCropOverlay = forPreview && opts.value("editingCropOverlay", false).toBool();

  // 1. Independent Crop
  if (!editingCropOverlay) {
    img = applyCrop(img, opts);
  }

  // 2. PPT-style Matting (box + flood/key + keep/remove brush strokes)
  QVariantMap matOpts = opts;
  if (!forPreview)
    matOpts["showPptOverlay"] = false;
  img = applyMatting(img, matOpts, strokesOverride);

  // 3. Color Adjustments
  img = applyColorAdjust(img, opts.value("brightness", 0).toInt(), opts.value("contrast", 0).toInt(),
                         opts.value("saturation", 0).toInt(), opts.value("hueShift", 0).toInt());

  // 4. Filters (Preset, Blur, Sharpen, Tint, Vignette)
  img = applyFilters(img, opts);

  // 5. Rounded Corners. By default they are baked in BEFORE the rotation so the
  // rounded corners turn together with the picture ("follow rotation").
  const int cornerRadius = qBound(0, opts.value("cornerRadius", 0).toInt(), 50);
  const bool cornerFollowRotation = opts.value("cornerFollowRotation", true).toBool();
  const bool rotateScale = opts.value("rotateScale", false).toBool();
  const bool rotateCropOverflow = opts.value("rotateCropOverflow", true).toBool();
  const QString rotateAlgo = opts.value(QStringLiteral("rotateAlgo"), QStringLiteral("supersample")).toString();
  if (cornerRadius > 0 && cornerFollowRotation && !editingCropOverlay)
    img = applyRoundedCorners(img, cornerRadius);
  const int preRotateMinDim = qMax(1, qMin(img.width(), img.height()));

  // 6. Transform (Rotate & Flip — anti-aliased in both preview and export!)
  if (!editingCropOverlay) {
    img = applyTransform(img, opts.value("rotateDeg", 0.0).toDouble(), opts.value("flipH", false).toBool(),
                         opts.value("flipV", false).toBool(), forPreview, rotateScale, rotateCropOverflow, rotateAlgo);
  }

  // 6b. "Follow rotation" off: round the final (axis-aligned) canvas instead,
  // keeping the same absolute radius the pre-rotation frame would have used.
  if (cornerRadius > 0 && !cornerFollowRotation && !editingCropOverlay) {
    const int postRotateMinDim = qMax(1, qMin(img.width(), img.height()));
    const int percentAfter =
        qBound(0, qRound(cornerRadius * static_cast<double>(preRotateMinDim) / postRotateMinDim), 50);
    img = applyRoundedCorners(img, percentAfter);
  }

  // 7. Resize on export
  if (!forPreview) {
    const QString scaleMode = opts.value("scaleMode", "exact").toString();
    const QString scaleAlgo = opts.value("scaleAlgo", "lanczos").toString();
    if (scaleMode == QLatin1String("percent")) {
      const int pct = qBound(1, opts.value("scalePercent", 100).toInt(), 800);
      if (pct != 100 && img.width() > 0 && img.height() > 0) {
        const int outW = qMax(1, static_cast<int>(qRound(img.width() * (pct / 100.0))));
        const int outH = qMax(1, static_cast<int>(qRound(img.height() * (pct / 100.0))));
        img = scaleWithAlgorithm(img, outW, outH, scaleAlgo);
      }
    } else if (scaleMode == QLatin1String("maxLongEdge")) {
      const int maxEdge = opts.value("maxLongEdge", 0).toInt();
      const int curLong = qMax(img.width(), img.height());
      if (maxEdge > 0 && curLong > maxEdge) {
        const double ratio = static_cast<double>(maxEdge) / curLong;
        const int outW = qMax(1, static_cast<int>(qRound(img.width() * ratio)));
        const int outH = qMax(1, static_cast<int>(qRound(img.height() * ratio)));
        img = scaleWithAlgorithm(img, outW, outH, scaleAlgo);
      }
    } else {
      const int targetW = opts.value("width", 0).toInt();
      const int targetH = opts.value("height", 0).toInt();
      if (targetW > 0 || targetH > 0) {
        img = scaleWithAlgorithm(img, targetW, targetH, scaleAlgo);
      }
    }
  }

  return img;
}

bool ImageService::writeIcoFile(const QImage &baseImage, const QString &outputPath, const QList<int> &sizes,
                                const QString &algo, QString *outError) const {
  auto fail = [outError](const QString &message) {
    if (outError)
      *outError = message;
    return false;
  };
  if (baseImage.isNull() || sizes.isEmpty()) {
    return fail(QStringLiteral("ICO 源图像为空"));
  }

  QImage squareBase = baseImage;
  if (baseImage.width() != baseImage.height()) {
    const int side = qMax(baseImage.width(), baseImage.height());
    squareBase = QImage(side, side, QImage::Format_ARGB32);
    if (squareBase.isNull())
      return fail(QStringLiteral("ICO 图像分配失败"));
    squareBase.fill(Qt::transparent);
    QPainter p(&squareBase);
    p.drawImage((side - baseImage.width()) / 2, (side - baseImage.height()) / 2, baseImage);
    p.end();
  }

  struct IconFrame {
    int size;
    QByteArray pngData;
  };
  QList<IconFrame> frames;

  for (int sz : sizes) {
    const int clamped = qBound(16, sz, 256);
    QImage scaled = scaleWithAlgorithm(squareBase, clamped, clamped, algo);
    if (scaled.isNull())
      return fail(QStringLiteral("ICO 尺寸缩放失败"));
    QByteArray bytes;
    QBuffer buf(&bytes);
    if (!buf.open(QIODevice::WriteOnly))
      return fail(QStringLiteral("ICO 编码缓冲创建失败"));
    if (!scaled.save(&buf, "PNG"))
      return fail(QStringLiteral("ICO 帧 PNG 编码失败"));
    frames.append({clamped, bytes});
  }

  // QSaveFile writes to a hidden temp file in the same directory and only
  // replaces the target on commit(), so a crash/disk-full failure can never
  // truncate a pre-existing icon.
  QSaveFile file(outputPath);
  if (!file.open(QIODevice::WriteOnly)) {
    return fail(QStringLiteral("无法写入 ICO 文件：%1").arg(file.errorString()));
  }

  QDataStream out(&file);
  out.setByteOrder(QDataStream::LittleEndian);

  out << quint16(0) << quint16(1) << quint16(frames.size());

  quint32 offset = 6 + 16 * static_cast<quint32>(frames.size());
  for (const IconFrame &f : frames) {
    const quint8 dim = (f.size >= 256) ? 0 : static_cast<quint8>(f.size);
    out << dim << dim << quint8(0) << quint8(0) << quint16(1) << quint16(32) << quint32(f.pngData.size()) << offset;
    offset += static_cast<quint32>(f.pngData.size());
  }

  for (const IconFrame &f : frames) {
    if (out.writeRawData(f.pngData.constData(), f.pngData.size()) != f.pngData.size()) {
      file.cancelWriting();
      return fail(QStringLiteral("ICO 数据写入失败（磁盘空间不足？）"));
    }
  }
  if (out.status() != QDataStream::Ok) {
    file.cancelWriting();
    return fail(QStringLiteral("ICO 数据写入失败"));
  }
  if (!file.commit()) {
    return fail(QStringLiteral("无法保存 ICO 文件：%1").arg(file.errorString()));
  }
  return true;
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
  return snap;
}

bool ImageService::exportImage(const QVariantMap &opts) {
  const QVariantMap res = exportImageWithSnapshot(opts, captureExportSnapshot());
  m_lastSuccess = res.value(QStringLiteral("ok"), false).toBool();
  m_lastMessage = res.value(QStringLiteral("message")).toString();
  emit statusChanged();
  return m_lastSuccess;
}

QVariantMap ImageService::exportImageWithSnapshot(const QVariantMap &opts, const ExportSnapshot &snap) const {
  auto finish = [](bool ok, const QString &msg) -> QVariantMap {
    return QVariantMap{{QStringLiteral("ok"), ok}, {QStringLiteral("message"), msg}};
  };

  QVariantMap effectiveOpts = opts;
  const QString reqInput = opts.value("inputPath").toString();
  // Conversion-only export: the original file is processed by FFmpeg, so the
  // in-process image (when present) is only a <=640 px preview. The decision is
  // per input file, not per currently-previewed image, so a batch containing a
  // small file still uses the normal Qt editing path while a large one streams
  // through FFmpeg.
  const bool largeExport =
      reqInput.isEmpty() ? (snap.largeSource || m_largeSource)
                         : (isLargeImage(reqInput) || (reqInput == snap.sourcePath && snap.largeSource));
  QImage localStatic;
  QVector<QImage> localAnimFrames;
  QVector<int> localAnimDelays;
  const bool useExternalInput =
      !largeExport && !reqInput.isEmpty() && (reqInput != snap.sourcePath || snap.sourceImage.isNull());
  if (useExternalInput) {
    QString decodeError;
    if (!decodeImageFile(reqInput, localStatic, localAnimFrames, localAnimDelays, nullptr, &decodeError, nullptr,
                         nullptr)) {
      const QString detail = decodeError.isEmpty() ? QString() : QStringLiteral("（%1）").arg(decodeError);
      return finish(false, QStringLiteral("无法解码图片：%1%2").arg(QFileInfo(reqInput).fileName(), detail));
    }
    localStatic = localStatic.convertToFormat(QImage::Format_ARGB32);
    effectiveOpts[QStringLiteral("ignoreStrokes")] = true;
  }

  const QImage &srcImage = useExternalInput ? localStatic : snap.sourceImage;
  const QVector<QImage> &animFrames = useExternalInput ? localAnimFrames : snap.animFrames;
  const QVector<int> &animDelays = useExternalInput ? localAnimDelays : snap.animDelaysMs;
  const QVector<MattingStroke> *strokesPtr = useExternalInput ? nullptr : &snap.strokes;

  if (!largeExport && srcImage.isNull()) {
    return finish(false, QStringLiteral("尚未加载图片"));
  }

  const QString outputPath = effectiveOpts.value("outputPath").toString();
  const QString format = effectiveOpts.value("format", "png").toString().toLower();
  const int quality = qBound(1, effectiveOpts.value("quality", 90).toInt(), 100);
  const QString scaleAlgo = effectiveOpts.value("scaleAlgo", "lanczos").toString();

  if (outputPath.isEmpty()) {
    return finish(false, QStringLiteral("输出路径不能为空"));
  }

  const bool exportAnimated = effectiveOpts.value("exportAnimated", true).toBool();
  const int defaultFrameIdx = useExternalInput ? 0 : snap.animIndex;
  const int selectedFrame = animFrames.isEmpty()
                                ? 0
                                : qBound(0, effectiveOpts.value("selectedFrame", defaultFrameIdx).toInt(),
                                         static_cast<int>(animFrames.size()) - 1);
  const QImage &baseFrame = animFrames.isEmpty() ? srcImage : animFrames[selectedFrame];

  // Every encoder below writes into a temporary file next to the target and
  // only publishes it with an atomic rename. A failed/interrupted export can
  // therefore never truncate or half-overwrite an existing user file.
  auto makeTempOutput = [&](QString *errorMessage) -> std::unique_ptr<QTemporaryFile> {
    const QFileInfo targetInfo(outputPath);
    const QString directory = targetInfo.absolutePath();
    auto temp =
        std::make_unique<QTemporaryFile>(directory + QStringLiteral("/.ffchan_exp_XXXXXX.") + tempOutputSuffix(format));
    if (!temp->open()) {
      if (errorMessage) {
        *errorMessage = QStringLiteral("无法在目标目录创建临时文件：%1").arg(QDir::toNativeSeparators(directory));
      }
      return nullptr;
    }
    temp->close();
    return temp;
  };
  auto publishTemp = [&](const QString &tempPath) -> QString {
    if (commitTempOutput(tempPath, outputPath))
      return QString();
    return QStringLiteral("无法写出 %1 文件：%2").arg(formatLabel(format), QDir::toNativeSeparators(outputPath));
  };

  if (largeExport) {
    const QString inputPath = reqInput.isEmpty() ? snap.sourcePath : reqInput;
    if (inputPath.isEmpty()) {
      return finish(false, QStringLiteral("尚未加载图片"));
    }
    effectiveOpts[QStringLiteral("inputPath")] = inputPath;
    effectiveOpts[QStringLiteral("outputPath")] = outputPath;

    // ICO is the one format without an FFmpeg muxer. The bounded preview is
    // more than enough for 16..256 px icon layers.
    if (format == QLatin1String("ico")) {
      QImage base;
      if (inputPath == snap.sourcePath && !snap.sourceImage.isNull())
        base = snap.sourceImage;
      if (base.isNull()) {
        QString previewError;
        if (!decodeLargePreview(inputPath, base, &previewError))
          return finish(false, previewError);
      }
      if (base.width() > 640 || base.height() > 640)
        base = base.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation);
      const double rawRot = effectiveOpts.value(QStringLiteral("rotateDeg"), 0.0).toDouble();
      const double nearestQuarter = qRound(rawRot / 90.0) * 90.0;
      const double snappedDeg =
          (!qFuzzyIsNull(rawRot) && std::abs(rawRot - nearestQuarter) < 1e-6) ? nearestQuarter : 0.0;
      const bool flipH = effectiveOpts.value(QStringLiteral("flipH"), false).toBool();
      const bool flipV = effectiveOpts.value(QStringLiteral("flipV"), false).toBool();
      if (!qFuzzyIsNull(snappedDeg) || flipH || flipV)
        base = applyTransform(base, snappedDeg, flipH, flipV, false, false, true, QStringLiteral("neighbor"));
      QList<int> sizes;
      for (const QVariant &v : effectiveOpts.value(QStringLiteral("icoSizes")).toList())
        sizes.append(v.toInt());
      QString tempError;
      std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(&tempError);
      if (!outTemp)
        return finish(false, tempError);
      QString icoError;
      if (!writeIcoFile(base, outTemp->fileName(), sizes, scaleAlgo, &icoError))
        return finish(false, icoError.isEmpty() ? QStringLiteral("ICO 编码失败") : icoError);
      const QString publishError = publishTemp(outTemp->fileName());
      return finish(publishError.isEmpty(), publishError.isEmpty() ? QStringLiteral("图片导出成功") : publishError);
    }

    QStringList args = buildLargeExportArgs(effectiveOpts);
    if (args.isEmpty())
      return finish(false, QStringLiteral("当前格式不支持超大图片导出"));
    QString tempError;
    std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(&tempError);
    if (!outTemp)
      return finish(false, tempError);
    if (!args.isEmpty())
      args.last() = outTemp->fileName();

    QProcess proc;
    QString startError;
    if (!startProcess(proc, resolvedFFmpegPath(), args, &startError))
      return finish(false, startError);
    // Full-resolution decode + Lanczos scaling of a 100 MP+ source can take a
    // while on slower machines; 180 s is generous but still bounded.
    if (!proc.waitForFinished(180000))
      return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), true));
    if (proc.exitCode() != 0)
      return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), false));
    const QString publishError = publishTemp(outTemp->fileName());
    return finish(publishError.isEmpty(), publishError.isEmpty() ? QStringLiteral("图片导出成功") : publishError);
  }

  // Helper to build accurate GIF palettegen + paletteuse filtergraph (solves GIF color conversion/banding!)
  auto buildGifPaletteFilter = [&](bool isAnimatedExport) -> QString {
    const int maxColors = qBound(4, effectiveOpts.value("gifMaxColors", 256).toInt(), 256);
    const bool reserveTrans = effectiveOpts.value("gifReserveTransparent", true).toBool();
    const QString statsMode =
        isAnimatedExport ? effectiveOpts.value("gifStatsMode", "diff").toString() : QStringLiteral("full");
    const QString dither = effectiveOpts.value("gifDither", "bayer").toString();
    const int bayerScale = qBound(0, effectiveOpts.value("gifBayerScale", 3).toInt(), 5);

    QString pgen = QStringLiteral("palettegen=max_colors=%1:reserve_transparent=%2:stats_mode=%3")
                       .arg(maxColors)
                       .arg(reserveTrans ? 1 : 0)
                       .arg(statsMode);
    QString puse = QStringLiteral("paletteuse=dither=%1").arg(dither);
    if (dither == "bayer") {
      puse += QStringLiteral(":bayer_scale=%1").arg(bayerScale);
    }
    if (isAnimatedExport && statsMode == "single") {
      puse += QStringLiteral(":new=1");
    }
    return QStringLiteral("split[s0][s1];[s0]%1[p];[s1][p]%2").arg(pgen, puse);
  };

  if (format == "ico") {
    QVariantMap icoOpts = effectiveOpts;
    icoOpts["scaleMode"] = QStringLiteral("exact");
    icoOpts["width"] = 0;
    icoOpts["height"] = 0;
    const QImage processed = processImage(baseFrame, icoOpts, false, strokesPtr);
    if (processed.isNull()) {
      return finish(false, QStringLiteral("图像处理失败（内存不足或参数过大）"));
    }

    QList<int> sizes;
    const QVariantList rawSizes = effectiveOpts.value("icoSizes").toList();
    for (const QVariant &v : rawSizes) {
      const int s = v.toInt();
      if (s >= 16 && s <= 256 && !sizes.contains(s))
        sizes.append(s);
    }
    if (sizes.isEmpty())
      sizes = {16, 32, 48, 64, 128, 256};

    QString icoError;
    const bool ok = writeIcoFile(processed, outputPath, sizes, scaleAlgo, &icoError);
    return finish(ok, ok ? QStringLiteral("已生成多尺寸 ICO · %1 种尺寸").arg(sizes.size())
                         : (icoError.isEmpty() ? QStringLiteral("ICO 写入失败") : icoError));
  }

  // Reject absurd canvases before any full-resolution allocation happens.
  QString sizeError;
  if (!validateExportSize(baseFrame.size(), effectiveOpts, &sizeError)) {
    return finish(false, sizeError);
  }

  // Multi-frame animated GIF / WebP export (ONLY when input is animated AND user chose animated mode!)
  if (animFrames.size() > 1 && exportAnimated && (format == "gif" || format == "webp")) {
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) {
      return finish(false, QStringLiteral("无法创建临时目录"));
    }

    const bool gifReserveTrans = effectiveOpts.value("gifReserveTransparent", true).toBool();
    const QString fillMode = effectiveOpts.value("alphaFillMode", "color").toString();
    const QColor fillColor(effectiveOpts.value("alphaFillColor", "#ffffff").toString());

    const QString listPath = tmpDir.filePath(QStringLiteral("frames.txt"));
    QFile listFile(listPath);
    if (!listFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
      return finish(false, QStringLiteral("无法写入动图帧序列"));
    }
    QTextStream ts(&listFile);
    QString lastFramePath;
    int writtenFrames = 0;
    for (int i = 0; i < animFrames.size(); ++i) {
      QImage processedFrame = processImage(animFrames[i], effectiveOpts, false, strokesPtr);
      if (processedFrame.isNull()) {
        return finish(false, QStringLiteral("动图第 %1 帧处理失败（内存不足或参数过大）").arg(i + 1));
      }
      if (format == "gif" && !gifReserveTrans) {
        processedFrame = applyAlphaReplacement(processedFrame, fillMode, fillColor);
      }
      const QString fp = tmpDir.filePath(QStringLiteral("f_%1.png").arg(i, 4, 10, QLatin1Char('0')));
      if (!processedFrame.save(fp, "PNG")) {
        return finish(false, QStringLiteral("动图第 %1 帧写入临时文件失败").arg(i + 1));
      }
      ++writtenFrames;
      lastFramePath = fp;
      QString escaped = fp;
      escaped.replace(QStringLiteral("'"), QStringLiteral("'\\''"));
      const double durSec = qMax(0.02, animDelays.value(i, 80) / 1000.0);
      ts << "file '" << escaped << "'\n";
      ts << "duration " << QString::number(durSec, 'f', 3) << "\n";
    }
    if (writtenFrames == 0) {
      return finish(false, QStringLiteral("没有可导出的动图帧"));
    }
    if (!lastFramePath.isEmpty()) {
      QString escaped = lastFramePath;
      escaped.replace(QStringLiteral("'"), QStringLiteral("'\\''"));
      ts << "file '" << escaped << "'\n";
    }
    listFile.close();

    const int loopCount = qMax(0, effectiveOpts.value("gifLoop", 0).toInt());
    QStringList args;
    args << QStringLiteral("-y") << QStringLiteral("-f") << QStringLiteral("concat") << QStringLiteral("-safe")
         << QStringLiteral("0") << QStringLiteral("-i") << listPath;
    if (format == "gif") {
      args << QStringLiteral("-vf") << buildGifPaletteFilter(true) << QStringLiteral("-loop")
           << QString::number(loopCount);
    } else {
      const bool lossless = effectiveOpts.value("webpLossless", false).toBool();
      const int method = qBound(0, effectiveOpts.value("webpMethod", 4).toInt(), 6);
      args << QStringLiteral("-c:v") << QStringLiteral("libwebp_anim") << QStringLiteral("-lossless")
           << (lossless ? QStringLiteral("1") : QStringLiteral("0")) << QStringLiteral("-compression_level")
           << QString::number(method) << QStringLiteral("-quality") << QString::number(quality)
           << QStringLiteral("-loop") << QString::number(loopCount);
    }

    QString tempError;
    std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(&tempError);
    if (!outTemp)
      return finish(false, tempError);
    args << outTemp->fileName();

    QProcess proc;
    if (!startProcess(proc, resolvedFFmpegPath(), args, &tempError)) {
      return finish(false, tempError);
    }
    const bool finished = proc.waitForFinished(45000);
    if (!finished) {
      return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), true));
    }
    if (proc.exitCode() != 0) {
      return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), false));
    }
    const QString publishError = publishTemp(outTemp->fileName());
    if (!publishError.isEmpty())
      return finish(false, publishError);
    return finish(true, QStringLiteral("动图导出成功 · %1 帧").arg(writtenFrames));
  }

  // Static Single-Frame Export (uses exact selectedFrame when input is animated!)
  QImage processed = processImage(baseFrame, effectiveOpts, false, strokesPtr);
  if (processed.isNull()) {
    return finish(false, QStringLiteral("图像处理失败（内存不足或参数过大）"));
  }

  const bool gifStaticNoAlpha = (format == "gif" && !effectiveOpts.value("gifReserveTransparent", true).toBool());
  const bool pngRgb24 = (format == "png" && effectiveOpts.value("pngColorMode", "auto").toString() == "rgb24");
  if (format == "jpg" || format == "jpeg" || format == "bmp" || format == "ppm" || gifStaticNoAlpha || pngRgb24) {
    const QString fillMode = effectiveOpts.value("alphaFillMode", "color").toString();
    const QColor fillColor(effectiveOpts.value("alphaFillColor", "#ffffff").toString());
    processed = applyAlphaReplacement(processed, fillMode, fillColor);
    if (processed.isNull()) {
      return finish(false, QStringLiteral("透明度合成失败（内存不足）"));
    }
  }

  if (format == "bmp" || format == "ppm") {
    QString tempError;
    std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(&tempError);
    if (!outTemp)
      return finish(false, tempError);
    QImageWriter writer(outTemp->fileName(), format.toUpper().toLatin1().constData());
    if (!writer.write(processed)) {
      return finish(false, writer.errorString().isEmpty() ? QStringLiteral("图片保存失败") : writer.errorString());
    }
    const QString publishError = publishTemp(outTemp->fileName());
    return finish(publishError.isEmpty(), publishError.isEmpty() ? QStringLiteral("图片导出成功") : publishError);
  }

  if (format == "png") {
    const QString pngColorMode = effectiveOpts.value("pngColorMode", "auto").toString();
    const int pngComp = qBound(0, effectiveOpts.value("pngCompression", 6).toInt(), 9);
    if (pngColorMode != "indexed8") {
      QString tempError;
      std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(&tempError);
      if (!outTemp)
        return finish(false, tempError);
      QImageWriter writer(outTemp->fileName(), "PNG");
      // Qt's PNG handler maps quality 0..100 inversely to zlib level 9..0;
      // calling setCompression() is unsupported by QPngHandler and suppresses setQuality().
      const int pngQuality = (pngComp >= 9) ? 0 : qBound(0, 100 - pngComp * 11, 100);
      writer.setQuality(pngQuality);
      if (!writer.write(processed)) {
        return finish(false, writer.errorString().isEmpty() ? QStringLiteral("PNG 编码失败") : writer.errorString());
      }
      const QString publishError = publishTemp(outTemp->fileName());
      return finish(publishError.isEmpty(), publishError.isEmpty() ? QStringLiteral("图片导出成功") : publishError);
    }
    // indexed8 falls through to FFmpeg palette quantization below!
  }

  // Encode WebP / AVIF / JPG / GIF (static) / PNG (indexed8) / TIFF / TGA / JP2 / QOI / EXR / HDR via FFmpeg
  QTemporaryFile tmp(QDir::tempPath() + "/ffchan_img_exp_XXXXXX.png");
  if (!tmp.open()) {
    return finish(false, QStringLiteral("无法创建临时文件"));
  }
  const QString tmpName = tmp.fileName();
  tmp.close();

  if (!processed.save(tmpName, "PNG")) {
    return finish(false, QStringLiteral("临时图像写入失败"));
  }

  QStringList args;
  args << "-y" << "-i" << tmpName;
  if (effectiveOpts.value(QStringLiteral("stripMetadata"), false).toBool())
    args << "-map_metadata" << "-1";
  if (format == "gif") {
    args << "-vf" << buildGifPaletteFilter(false) << "-frames:v" << "1";
  } else if (format == "png") {
    // 8-bit indexed palette PNG for ultra-compact file size
    const int pngComp = qBound(0, effectiveOpts.value("pngCompression", 6).toInt(), 9);
    args << "-vf"
         << "split[s0][s1];[s0]palettegen=max_colors=256:reserve_transparent=1[p];[s1][p]paletteuse=dither=floyd_"
            "steinberg"
         << "-compression_level" << QString::number(pngComp);
  } else if (format == "webp") {
    const bool lossless = effectiveOpts.value("webpLossless", false).toBool();
    const int method = qBound(0, effectiveOpts.value("webpMethod", 4).toInt(), 6);
    args << "-c:v" << "libwebp"
         << "-lossless" << (lossless ? "1" : "0") << "-compression_level" << QString::number(method) << "-quality"
         << QString::number(quality);
  } else if (format == "avif") {
    const int crf = qBound(0, 63 - (quality * 63) / 100, 63);
    const int speed = qBound(0, effectiveOpts.value("avifSpeed", 6).toInt(), 8);
    const int bitDepth = effectiveOpts.value("avifBitDepth", 8).toInt();
    args << "-c:v" << "libaom-av1" << "-still-picture" << "1"
         << "-crf" << QString::number(crf) << "-cpu-used" << QString::number(speed) << "-pix_fmt"
         << (bitDepth == 10 ? "yuv420p10le" : "yuv420p");
  } else if (format == "jpg" || format == "jpeg") {
    const QString sub = effectiveOpts.value("jpgSubsampling", "420").toString();
    const bool progressive = effectiveOpts.value("jpgProgressive", false).toBool();
    const QString jpegtranBin = progressive ? QStandardPaths::findExecutable(QStringLiteral("jpegtran")) : QString();
    if (progressive && (sub == "420" || jpegtranBin.isEmpty())) {
      QString tempError;
      std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(&tempError);
      if (!outTemp)
        return finish(false, tempError);
      QImageWriter writer(outTemp->fileName(), "JPG");
      writer.setQuality(quality);
      writer.setProgressiveScanWrite(true);
      if (!writer.write(processed)) {
        return finish(false, writer.errorString().isEmpty() ? QStringLiteral("JPG 编码失败") : writer.errorString());
      }
      const QString publishError = publishTemp(outTemp->fileName());
      return finish(publishError.isEmpty(), publishError.isEmpty() ? QStringLiteral("图片导出成功") : publishError);
    }
    const int qscale = qBound(2, 31 - (quality * 29) / 100, 31);
    const QString pixFmt = (sub == "444")   ? QStringLiteral("yuvj444p")
                           : (sub == "422") ? QStringLiteral("yuvj422p")
                                            : QStringLiteral("yuvj420p");
    if (progressive && !jpegtranBin.isEmpty()) {
      QTemporaryFile tmpJpg(QDir::tempPath() + "/ffchan_jpg_prog_XXXXXX.jpg");
      if (tmpJpg.open()) {
        const QString tmpJpgName = tmpJpg.fileName();
        tmpJpg.close();
        QProcess encProc;
        QString procError;
        if (startProcess(encProc, resolvedFFmpegPath(),
                         QStringList() << "-y" << "-i" << tmpName << "-c:v" << "mjpeg"
                                       << "-pix_fmt" << pixFmt << "-q:v" << QString::number(qscale) << tmpJpgName,
                         &procError)) {
          if (encProc.waitForFinished(25000) && encProc.exitCode() == 0) {
            QString tempError;
            std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(&tempError);
            if (!outTemp)
              return finish(false, tempError);
            QProcess jtProc;
            const QString jtCopyMode = effectiveOpts.value(QStringLiteral("stripMetadata"), false).toBool()
                                           ? QStringLiteral("none")
                                           : QStringLiteral("all");
            if (!startProcess(jtProc, jpegtranBin,
                              QStringList() << "-progressive" << "-copy" << jtCopyMode << "-outfile"
                                            << outTemp->fileName() << tmpJpgName,
                              &procError)) {
              return finish(false, procError);
            }
            const bool jtFinished = jtProc.waitForFinished(15000);
            if (!jtFinished || jtProc.exitCode() != 0) {
              return finish(false, processFailureMessage(jtProc, QStringLiteral("jpegtran"), !jtFinished));
            }
            const QString publishError = publishTemp(outTemp->fileName());
            return finish(publishError.isEmpty(),
                          publishError.isEmpty() ? QStringLiteral("图片导出成功") : publishError);
          }
        }
      }
    }
    args << "-c:v" << "mjpeg" << "-pix_fmt" << pixFmt << "-q:v" << QString::number(qscale);
  } else if (format == "jp2") {
    const bool lossless = effectiveOpts.value("jp2Lossless", false).toBool();
    args << "-c:v" << "jpeg2000";
    if (lossless)
      args << "-pred" << "1";
    else
      args << "-q:v" << QString::number(qBound(1, 31 - (quality * 29) / 100, 31));
  } else if (format == "tiff") {
    const QString comp = effectiveOpts.value("tiffCompression", "deflate").toString();
    args << "-c:v" << "tiff" << "-compression_algo" << comp;
  } else if (format == "tga") {
    const bool rle = effectiveOpts.value("tgaRle", true).toBool();
    args << "-c:v" << "targa" << "-rle" << (rle ? "1" : "0");
  } else if (format == "qoi") {
    args << "-c:v" << "qoi";
  } else if (format == "exr") {
    const QString comp = effectiveOpts.value("exrCompression", "zip1").toString();
    args << "-c:v" << "exr" << "-compression" << comp;
  } else if (format == "hdr") {
    args << "-c:v" << "hdr";
  }

  QString tempError;
  std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(&tempError);
  if (!outTemp)
    return finish(false, tempError);
  args << outTemp->fileName();

  QProcess proc;
  if (!startProcess(proc, resolvedFFmpegPath(), args, &tempError)) {
    return finish(false, tempError);
  }
  const bool finished = proc.waitForFinished(25000);
  if (!finished) {
    return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), true));
  }
  if (proc.exitCode() != 0) {
    return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), false));
  }
  const QString publishError = publishTemp(outTemp->fileName());
  return finish(publishError.isEmpty(), publishError.isEmpty() ? QStringLiteral("图片导出成功") : publishError);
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
