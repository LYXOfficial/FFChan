#include "services/ImageService.h"
#include "app/Settings.h"

#include <QBuffer>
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

// A single decoded ARGB32 frame costs 4 bytes per pixel. Sources up to this
// budget stay decodable (the 12000x12000 regression fixture is 144 MP); bigger
// inputs are rejected with a clear message instead of risking a multi-GB
// allocation that would OOM-kill the process.
constexpr qint64 kMaxSourcePixels = 160000000;
// Total retained memory for animated frames. Frames beyond the budget are
// dropped (the UI keeps working with the frames that fit) and the load reports
// a warning instead of silently ballooning to gigabytes.
constexpr qint64 kDefaultAnimFrameBudgetBytes = 512LL * 1024 * 1024;
// Maximum decoded image size Qt is allowed to allocate. Qt's default 256 MiB
// rejects valid 12000x12000 inputs (576 MB as ARGB32), which the application
// explicitly supports, so the process-wide limit is raised exactly once.
constexpr int kProcessAllocationLimitMiB = 1024;
// Refuse absurd export canvases before any full-resolution allocation happens.
// The limit mirrors the documented "<= 100 MP per still image" guidance while
// still allowing extreme aspect ratios such as 100000x1.
constexpr qint64 kMaxExportPixels = 100000000;

qint64 maxSourcePixels() {
  // Test/QA hook: the unit test shrinks the budget to 1000 pixels so the
  // rejection path is covered without crafting a 160 MP image.
  bool ok = false;
  const int overridePixels = qEnvironmentVariableIntValue("FFCHAN_MAX_SOURCE_PIXELS", &ok);
  if (ok && overridePixels > 0)
    return overridePixels;
  return kMaxSourcePixels;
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
  if (!qFuzzyIsNull(rotate)) {
    const double rad = qDegreesToRadians(rotate);
    const double c = qAbs(qCos(rad));
    const double s = qAbs(qSin(rad));
    const double rw = w * c + h * s;
    const double rh = w * s + h * c;
    w = rw;
    h = rh;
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

QString resolvedFFmpegPath() {
  const QString p = getSetting("ffmpeg-path");
  return p.isEmpty() ? QStringLiteral("ffmpeg") : p;
}

double colorDistance(QRgb a, const QColor &b) {
  const double dr = qRed(a) - b.red();
  const double dg = qGreen(a) - b.green();
  const double db = qBlue(a) - b.blue();
  return qSqrt(0.299 * dr * dr + 0.587 * dg * dg + 0.114 * db * db) * 1.732;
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

QVariantMap ImageService::sourceInfo() const {
  QVariantMap info;
  if (m_sourcePath.isEmpty() || m_sourceImage.isNull()) {
    info[QStringLiteral("valid")] = false;
    return info;
  }
  const QFileInfo fi(m_sourcePath);
  info[QStringLiteral("valid")] = true;
  info[QStringLiteral("fileName")] = fi.fileName();
  info[QStringLiteral("format")] = fi.suffix().toUpper();
  info[QStringLiteral("fileSize")] = fi.size();
  info[QStringLiteral("width")] = m_sourceImage.width();
  info[QStringLiteral("height")] = m_sourceImage.height();
  info[QStringLiteral("depth")] = m_origDepth > 0 ? m_origDepth : m_sourceImage.depth();
  info[QStringLiteral("hasAlpha")] = m_origHasAlpha;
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
  m_origDepth = decoded.depth();
  m_origHasAlpha = decoded.hasAlphaChannel();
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
  m_previewBase = QImage();
  m_previewProcessed = QImage();
  m_strokes.clear();
  m_previewRevision++;
  m_lastMessage.clear();
  m_loadWarning.clear();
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

void ImageService::beginStroke(bool keep, double normX, double normY, double radiusNorm) {
  MattingStroke s;
  s.keep = keep;
  s.radiusNorm = qBound(0.005, radiusNorm, 0.25);
  s.points.append(QPointF(qBound(0.0, normX, 1.0), qBound(0.0, normY, 1.0)));
  m_strokes.append(s);
  emit strokesChanged();
}

void ImageService::addStrokePoint(double normX, double normY) {
  if (m_strokes.isEmpty())
    return;
  m_strokes.last().points.append(QPointF(qBound(0.0, normX, 1.0), qBound(0.0, normY, 1.0)));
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
  m_previewProcessed = processImage(m_previewBase, opts, true);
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
  if (cx == 0 && cy == 0 && cw == w && ch == h)
    return src;
  return src.copy(cx, cy, cw, ch);
}

QImage ImageService::applyTransform(const QImage &src, double rotateDeg, bool flipH, bool flipV, bool fast) const {
  QImage img = src;
  if (flipH || flipV) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    Qt::Orientations orient;
    if (flipH)
      orient |= Qt::Horizontal;
    if (flipV)
      orient |= Qt::Vertical;
    img = img.flipped(orient);
#else
    img = img.mirrored(flipH, flipV);
#endif
  }
  if (!qFuzzyIsNull(rotateDeg)) {
    QTransform tf;
    tf.rotate(rotateDeg);
    img = img.transformed(tf, fast ? Qt::FastTransformation : Qt::SmoothTransformation);
  }
  return img.convertToFormat(QImage::Format_ARGB32);
}

QImage ImageService::applyMatting(const QImage &src, const QVariantMap &opts,
                                  const QVector<MattingStroke> *strokesOverride) const {
  const QVector<MattingStroke> &strokes = strokesOverride ? *strokesOverride : m_strokes;
  const QString mode = opts.value("mattingMode", "none").toString();
  const bool hasRegion = opts.value("useRegionBox", false).toBool();
  const bool hasStrokes = !opts.value("ignoreStrokes", false).toBool() && !strokes.isEmpty();

  if ((mode.isEmpty() || mode == "none") && !hasRegion && !hasStrokes) {
    return src;
  }

  QImage img = src.convertToFormat(QImage::Format_ARGB32);
  const int w = img.width();
  const int h = img.height();

  const QColor keyColor(opts.value("keyColor", "#ffffff").toString());
  const int tolerance = qBound(0, opts.value("mattingTolerance", 22).toInt(), 100);
  const int feather = qBound(0, opts.value("mattingFeather", 10).toInt(), 40);
  const double thresh = (tolerance / 100.0) * 260.0;
  const double featherRange = (feather / 100.0) * 130.0;
  const double outerThresh = thresh + featherRange;

  // Alpha mask (0..255), initialized from source alpha; keep origAlpha so "Keep" never turns transparent areas black!
  QVector<quint8> origAlpha(w * h);
  QVector<quint8> mask(w * h);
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
    rx1 = qBound(0, static_cast<int>(opts.value("regionX", 0.08).toDouble() * w), w - 1);
    ry1 = qBound(0, static_cast<int>(opts.value("regionY", 0.08).toDouble() * h), h - 1);
    rx2 = qBound(
        rx1, static_cast<int>((opts.value("regionX", 0.08).toDouble() + opts.value("regionW", 0.84).toDouble()) * w),
        w - 1);
    ry2 = qBound(
        ry1, static_cast<int>((opts.value("regionY", 0.08).toDouble() + opts.value("regionH", 0.84).toDouble()) * h),
        h - 1);

    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        if (x < rx1 || x > rx2 || y < ry1 || y > ry2) {
          mask[y * w + x] = 0;
        }
      }
    }
  }

  // Step B: Base Color Key / Flood-Fill Matting
  if (mode == "global") {
    for (int y = ry1; y <= ry2; ++y) {
      const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
      for (int x = rx1; x <= rx2; ++x) {
        const int idx = y * w + x;
        if (mask[idx] == 0)
          continue;
        const double dist = colorDistance(line[x], keyColor);
        if (dist <= thresh) {
          mask[idx] = 0;
        } else if (featherRange > 0.0 && dist < outerThresh) {
          mask[idx] = static_cast<quint8>(mask[idx] * ((dist - thresh) / featherRange));
        }
      }
    }
  } else if (mode == "flood" || mode == "ppt") {
    QVector<quint8> visited(w * h, 0);
    QQueue<QPoint> queue;

    // Sample background color from box corners if PPT mode and no explicit keyColor override
    QColor floodColor = keyColor;
    if (mode == "ppt" && opts.value("autoBorderColor", true).toBool()) {
      floodColor = img.pixelColor(rx1, ry1);
    }

    // Raw scanline access avoids constructing a QColor for every visited pixel.
    auto rowAt = [&img](int y) { return reinterpret_cast<const QRgb *>(img.constScanLine(y)); };

    auto trySeed = [&](int x, int y) {
      const int idx = y * w + x;
      if (visited[idx])
        return;
      if (colorDistance(rowAt(y)[x], floodColor) <= outerThresh) {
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
      const QRgb *line = rowAt(y);
      const double dist = colorDistance(line[x], floodColor);
      if (dist <= thresh) {
        mask[idx] = 0;
        for (int k = 0; k < 4; ++k) {
          const int nx = x + dx[k], ny = y + dy[k];
          if (nx >= rx1 && nx <= rx2 && ny >= ry1 && ny <= ry2) {
            const int nIdx = ny * w + nx;
            const QRgb *nLine = rowAt(ny);
            if (!visited[nIdx] && colorDistance(nLine[nx], floodColor) <= outerThresh) {
              visited[nIdx] = 1;
              queue.enqueue(QPoint(nx, ny));
            }
          }
        }
      } else if (featherRange > 0.0 && dist < outerThresh) {
        mask[idx] = static_cast<quint8>(mask[idx] * ((dist - thresh) / featherRange));
      }
    }
  }

  // Step C: Apply PPT-style Keep (Foreground) & Remove (Background) Brush Strokes
  if (hasStrokes) {
    const double localSpreadThresh = qMax(26.0, thresh * 0.72);
    static const int dx[4] = {1, -1, 0, 0};
    static const int dy[4] = {0, 0, 1, -1};
    auto rowAt = [&img](int y) { return reinterpret_cast<const QRgb *>(img.constScanLine(y)); };

    for (const MattingStroke &stroke : strokes) {
      // Rasterize the stroke only inside its bounding box. A single brush dab on
      // a multi-megapixel export used to allocate a full w*h QImage and a full
      // w*h "seen" array per stroke; the bbox keeps both proportional to the
      // painted area.
      const qreal penWidth = qMax(4.0, stroke.radiusNorm * qMin(w, h) * 2.0);
      const qreal margin = penWidth * 0.5 + 2.0;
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

      QImage strokeMask(bw, bh, QImage::Format_Grayscale8);
      strokeMask.fill(0);
      QPainter p(&strokeMask);
      p.setRenderHint(QPainter::Antialiasing, true);
      QPen pen(Qt::white, penWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
      p.setPen(pen);
      p.translate(-bx0, -by0);
      if (stroke.points.size() == 1) {
        const QPointF pt(stroke.points[0].x() * w, stroke.points[0].y() * h);
        p.drawPoint(pt);
      } else {
        QPainterPath path;
        path.moveTo(stroke.points[0].x() * w, stroke.points[0].y() * h);
        for (int i = 1; i < stroke.points.size(); ++i) {
          path.lineTo(stroke.points[i].x() * w, stroke.points[i].y() * h);
        }
        p.drawPath(path);
      }
      p.end();

      // Apply stroke pixels + smart connected-color region grow, all indexed
      // relative to the bbox (outside the bbox nothing was painted).
      auto seenIndex = [bw, bx0, by0](int x, int y) { return (y - by0) * bw + (x - bx0); };
      QQueue<QPoint> q;
      QVector<quint8> seen(static_cast<qsizetype>(bw) * bh, 0);
      const QColor seedColor = img.pixelColor(qBound(0, static_cast<int>(stroke.points[0].x() * w), w - 1),
                                              qBound(0, static_cast<int>(stroke.points[0].y() * h), h - 1));

      for (int y = by0; y <= by1; ++y) {
        const uchar *sLine = strokeMask.constScanLine(y - by0);
        for (int x = bx0; x <= bx1; ++x) {
          if (sLine[x - bx0] > 127) {
            const int idx = y * w + x;
            if (stroke.keep) {
              // Restore original alpha only — never turn originally transparent pixels opaque/black
              if (origAlpha[idx] == 0)
                continue;
              mask[idx] = origAlpha[idx];
            } else {
              mask[idx] = 0;
            }
            seen[seenIndex(x, y)] = 1;
            q.enqueue(QPoint(x, y));
          }
        }
      }

      // Smart region expansion for similar adjacent colors (like PowerPoint smart brush)
      int expanded = 0;
      const int maxExpand = (bw * bh) / 4;
      while (!q.isEmpty() && expanded < maxExpand) {
        const QPoint pt = q.dequeue();
        for (int k = 0; k < 4; ++k) {
          const int nx = pt.x() + dx[k];
          const int ny = pt.y() + dy[k];
          if (nx < bx0 || nx > bx1 || ny < by0 || ny > by1)
            continue;
          const int sIdx = seenIndex(nx, ny);
          if (seen[sIdx])
            continue;
          seen[sIdx] = 1;
          const int nIdx = ny * w + nx;
          if (stroke.keep && origAlpha[nIdx] == 0)
            continue;
          if (colorDistance(rowAt(ny)[nx], seedColor) <= localSpreadThresh) {
            mask[nIdx] = stroke.keep ? origAlpha[nIdx] : 0;
            q.enqueue(QPoint(nx, ny));
            expanded++;
          }
        }
      }
    }
  }

  // Write final alpha back to image (with optional PPT magenta preview tint when editing)
  const bool showPptOverlay = opts.value("showPptOverlay", false).toBool();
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

  // 1. Independent Crop (skipped while actively adjusting crop overlay on preview so user sees full image)
  if (!forPreview || !opts.value("editingCropOverlay", false).toBool()) {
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

  // 5. Rounded Corners BEFORE Rotation so rounded corners rotate naturally with the image!
  img = applyRoundedCorners(img, opts.value("cornerRadius", 0).toInt());

  // 6. Transform (Rotate & Flip — fast mode during interactive preview slider drag so 0 lag!)
  img = applyTransform(img, opts.value("rotateDeg", 0.0).toDouble(), opts.value("flipH", false).toBool(),
                       opts.value("flipV", false).toBool(), forPreview);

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
  QImage localStatic;
  QVector<QImage> localAnimFrames;
  QVector<int> localAnimDelays;
  const bool useExternalInput = !reqInput.isEmpty() && (reqInput != snap.sourcePath || snap.sourceImage.isNull());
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

  if (srcImage.isNull()) {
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
  if (effectiveOpts.value(QStringLiteral("stripMetadata"), true).toBool())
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
            const QString jtCopyMode = effectiveOpts.value(QStringLiteral("stripMetadata"), true).toBool()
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
