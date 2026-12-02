#include "services/ImageService.h"
#include "app/Settings.h"

#include <QBuffer>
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
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextStream>
#include <QTransform>
#include <QtMath>

namespace FFChan {

namespace {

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
  static const QStringList exts = {
      "png", "jpg", "jpeg", "webp", "avif", "gif", "bmp", "ico",
      "tiff", "tif", "tga", "ppm", "pgm", "pbm", "pnm", "jp2",
      "j2k", "qoi", "hdr", "exr", "heic", "heif", "svg", "dds",
      "pcx", "xbm", "xpm"};
  return exts.contains(ext.toLower());
}

} // namespace

ImageService::ImageService(QObject *parent) : QObject(parent) {
  m_animTimer.setSingleShot(true);
  connect(&m_animTimer, &QTimer::timeout, this, [this]() {
    if (!m_animPlaying || m_animPreviewFrames.size() <= 1) return;
    m_animIndex = (m_animIndex + 1) % m_animPreviewFrames.size();
    m_previewBase = m_animPreviewFrames[m_animIndex];
    m_previewProcessed = m_lastPreviewOpts.isEmpty()
                             ? m_previewBase
                             : processImage(m_previewBase, m_lastPreviewOpts, true);
    m_previewRevision++;
    emit currentFrameChanged();
    emit previewChanged();
    const int delay = (m_animIndex < m_animDelaysMs.size() && m_animDelaysMs[m_animIndex] > 15)
                          ? m_animDelaysMs[m_animIndex]
                          : 80;
    m_animTimer.start(delay);
  });
}

QStringList ImageService::availableFormats() const {
  return {
      QStringLiteral("png"),  QStringLiteral("webp"), QStringLiteral("jpg"),
      QStringLiteral("avif"), QStringLiteral("gif"),  QStringLiteral("bmp"),
      QStringLiteral("ico"),  QStringLiteral("tiff"), QStringLiteral("tga"),
      QStringLiteral("ppm"),  QStringLiteral("jp2"),  QStringLiteral("qoi"),
      QStringLiteral("exr"),  QStringLiteral("hdr")};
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
  int totalMs = 0;
  for (int d : m_animDelaysMs) totalMs += d;
  info[QStringLiteral("totalDurationMs")] = totalMs;
  return info;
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

  const bool wasAnimPlaying = m_animPlaying;
  const bool hadAnimFrames = !m_animFrames.isEmpty();
  m_animTimer.stop();
  m_animPlaying = false;
  m_animFrames.clear();
  m_animPreviewFrames.clear();
  m_animDelaysMs.clear();
  m_animIndex = 0;
  m_lastPreviewOpts.clear();

  // Raise Qt's default 256 MiB allocation limit so large valid images (e.g. 12000x12000) decode natively
  if (QImageReader::allocationLimit() > 0 && QImageReader::allocationLimit() < 1024) {
    QImageReader::setAllocationLimit(1024);
  }

  // Read single or multi-frame animated GIF / WebP via QImageReader
  QImage img;
  QImageReader reader(filePath);
  reader.setAutoTransform(true);
  if (reader.supportsAnimation() && reader.imageCount() > 1) {
    const int maxFrames = qMin(reader.imageCount(), 240);
    for (int i = 0; i < maxFrames; ++i) {
      QImage frame = reader.read();
      if (frame.isNull()) break;
      QImage argb = frame.convertToFormat(QImage::Format_ARGB32);
      m_animFrames.append(argb);
      QImage pv = (argb.width() > 640 || argb.height() > 640)
                      ? argb.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                      : argb;
      m_animPreviewFrames.append(pv);
      int d = reader.nextImageDelay();
      if (d < 20) d = 80;
      m_animDelaysMs.append(d);
    }
    if (!m_animFrames.isEmpty()) {
      img = m_animFrames.first();
    }
  } else {
    img = reader.read();
  }

  if (img.isNull()) {
    // Fallback: decode uncommon image formats (AVIF/HEIC/EXR/TGA/QOI/JP2) via FFmpeg
    QTemporaryFile tmp(QDir::tempPath() + "/ffchan_dec_XXXXXX.png");
    if (tmp.open()) {
      const QString tmpName = tmp.fileName();
      tmp.close();
      QProcess proc;
      proc.start(resolvedFFmpegPath(),
                 QStringList() << "-y" << "-i" << filePath << "-frames:v" << "1" << tmpName);
      if (proc.waitForFinished(5000) && proc.exitCode() == 0) {
        img.load(tmpName);
      }
    }
  }

  if (img.isNull()) {
    m_lastSuccess = false;
    m_lastMessage = QStringLiteral("无法解码该图片文件");
    if (wasAnimPlaying) emit animPlayingChanged();
    if (hadAnimFrames) {
      emit sourceChanged();
      emit currentFrameChanged();
    }
    emit statusChanged();
    return false;
  }

  m_sourcePath = filePath;
  m_origDepth = img.depth();
  m_origHasAlpha = img.hasAlphaChannel();
  m_sourceImage = img.convertToFormat(QImage::Format_ARGB32);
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
  m_lastMessage.clear();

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
  m_lastPreviewOpts.clear();
  m_sourcePath.clear();
  m_sourceImage = QImage();
  m_previewBase = QImage();
  m_previewProcessed = QImage();
  m_strokes.clear();
  m_previewRevision++;
  m_lastMessage.clear();
  m_lastSuccess = true;
  emit strokesChanged();
  emit sourceChanged();
  emit currentFrameChanged();
  emit animPlayingChanged();
  emit previewChanged();
  emit statusChanged();
}

void ImageService::setCurrentFrame(int frameIndex) {
  if (m_animPreviewFrames.isEmpty()) return;
  const int clamped = qBound(0, frameIndex, static_cast<int>(m_animPreviewFrames.size()) - 1);
  if (m_animPlaying) {
    m_animTimer.stop();
    m_animPlaying = false;
    emit animPlayingChanged();
  }
  if (m_animIndex != clamped) {
    m_animIndex = clamped;
    m_previewBase = m_animPreviewFrames[m_animIndex];
    m_previewProcessed = m_lastPreviewOpts.isEmpty()
                             ? m_previewBase
                             : processImage(m_previewBase, m_lastPreviewOpts, true);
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
  if (m_animPlaying == playing) return;
  m_animPlaying = playing;
  if (m_animPlaying) {
    const int delay = (m_animIndex < m_animDelaysMs.size() && m_animDelaysMs[m_animIndex] > 15)
                          ? m_animDelaysMs[m_animIndex]
                          : 80;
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
  if (m_strokes.isEmpty()) return;
  m_strokes.last().points.append(QPointF(qBound(0.0, normX, 1.0), qBound(0.0, normY, 1.0)));
}

void ImageService::undoStroke() {
  if (m_strokes.isEmpty()) return;
  m_strokes.removeLast();
  emit strokesChanged();
}

void ImageService::clearStrokes() {
  if (m_strokes.isEmpty()) return;
  m_strokes.clear();
  emit strokesChanged();
}

void ImageService::updatePreview(const QVariantMap &opts) {
  if (m_previewBase.isNull()) return;
  m_lastPreviewOpts = opts;
  m_previewProcessed = processImage(m_previewBase, opts, true);
  m_previewRevision++;
  emit previewChanged();
}

QColor ImageService::pickColorAt(double normX, double normY) const {
  const QImage &ref = m_previewBase.isNull() ? m_sourceImage : m_previewBase;
  if (ref.isNull()) return QColor("#ffffff");
  const int x = qBound(0, static_cast<int>(normX * ref.width()), ref.width() - 1);
  const int y = qBound(0, static_cast<int>(normY * ref.height()), ref.height() - 1);
  return ref.pixelColor(x, y);
}

QImage ImageService::currentPreview(bool original) const {
  if (original) return m_previewBase;
  return m_previewProcessed.isNull() ? m_previewBase : m_previewProcessed;
}

QImage ImageService::applyCrop(const QImage &src, const QVariantMap &opts) const {
  if (!opts.value("cropEnabled", false).toBool() || src.isNull()) return src;
  const int w = src.width();
  const int h = src.height();
  const int cx = qBound(0, static_cast<int>(qRound(opts.value("cropX", 0.0).toDouble() * w)), w - 1);
  const int cy = qBound(0, static_cast<int>(qRound(opts.value("cropY", 0.0).toDouble() * h)), h - 1);
  const int cw = qBound(1, static_cast<int>(qRound(opts.value("cropW", 1.0).toDouble() * w)), w - cx);
  const int ch = qBound(1, static_cast<int>(qRound(opts.value("cropH", 1.0).toDouble() * h)), h - cy);
  if (cx == 0 && cy == 0 && cw == w && ch == h) return src;
  return src.copy(cx, cy, cw, ch);
}

QImage ImageService::applyTransform(const QImage &src,
                                    double rotateDeg,
                                    bool flipH,
                                    bool flipV,
                                    bool fast) const {
  QImage img = src;
  if (flipH || flipV) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    Qt::Orientations orient;
    if (flipH) orient |= Qt::Horizontal;
    if (flipV) orient |= Qt::Vertical;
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

QImage ImageService::applyMatting(const QImage &src, const QVariantMap &opts) const {
  const QString mode = opts.value("mattingMode", "none").toString();
  const bool hasRegion = opts.value("useRegionBox", false).toBool();
  const bool hasStrokes = !m_strokes.isEmpty();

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
    rx2 = qBound(rx1, static_cast<int>((opts.value("regionX", 0.08).toDouble() + opts.value("regionW", 0.84).toDouble()) * w), w - 1);
    ry2 = qBound(ry1, static_cast<int>((opts.value("regionY", 0.08).toDouble() + opts.value("regionH", 0.84).toDouble()) * h), h - 1);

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
        if (mask[idx] == 0) continue;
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

    auto trySeed = [&](int x, int y) {
      const int idx = y * w + x;
      if (visited[idx]) return;
      if (colorDistance(img.pixel(x, y), floodColor) <= outerThresh) {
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
      const double dist = colorDistance(img.pixel(x, y), floodColor);
      if (dist <= thresh) {
        mask[idx] = 0;
        for (int k = 0; k < 4; ++k) {
          const int nx = x + dx[k], ny = y + dy[k];
          if (nx >= rx1 && nx <= rx2 && ny >= ry1 && ny <= ry2) {
            const int nIdx = ny * w + nx;
            if (!visited[nIdx] && colorDistance(img.pixel(nx, ny), floodColor) <= outerThresh) {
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

    for (const MattingStroke &stroke : m_strokes) {
      // Rasterize stroke onto a fast alpha mask canvas
      QImage strokeMask(w, h, QImage::Format_Grayscale8);
      strokeMask.fill(0);
      QPainter p(&strokeMask);
      p.setRenderHint(QPainter::Antialiasing, true);
      const qreal penWidth = qMax(4.0, stroke.radiusNorm * qMin(w, h) * 2.0);
      QPen pen(Qt::white, penWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
      p.setPen(pen);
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

      // Apply stroke pixels + smart connected-color region grow (bounded radius)
      QQueue<QPoint> q;
      QVector<quint8> seen(w * h, 0);
      const QColor seedColor =
          img.pixelColor(qBound(0, static_cast<int>(stroke.points[0].x() * w), w - 1),
                         qBound(0, static_cast<int>(stroke.points[0].y() * h), h - 1));

      for (int y = 0; y < h; ++y) {
        const uchar *sLine = strokeMask.constScanLine(y);
        for (int x = 0; x < w; ++x) {
          if (sLine[x] > 127) {
            const int idx = y * w + x;
            if (stroke.keep) {
              // Restore original alpha only — never turn originally transparent pixels opaque/black
              if (origAlpha[idx] == 0) continue;
              mask[idx] = origAlpha[idx];
            } else {
              mask[idx] = 0;
            }
            seen[idx] = 1;
            q.enqueue(QPoint(x, y));
          }
        }
      }

      // Smart region expansion for similar adjacent colors (like PowerPoint smart brush)
      int expanded = 0;
      const int maxExpand = (w * h) / 4;
      while (!q.isEmpty() && expanded < maxExpand) {
        const QPoint pt = q.dequeue();
        for (int k = 0; k < 4; ++k) {
          const int nx = pt.x() + dx[k];
          const int ny = pt.y() + dy[k];
          if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
          const int nIdx = ny * w + nx;
          if (seen[nIdx]) continue;
          seen[nIdx] = 1;
          if (stroke.keep && origAlpha[nIdx] == 0) continue;
          if (colorDistance(img.pixel(nx, ny), seedColor) <= localSpreadThresh) {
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

QImage ImageService::applyColorAdjust(const QImage &src,
                                      int brightness,
                                      int contrast,
                                      int saturation,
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
      if (a == 0) continue;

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
  if (radius <= 0 || src.isNull()) return src;
  const int r = qBound(1, radius, 25);
  const int w = src.width();
  const int h = src.height();
  QImage tmp(w, h, QImage::Format_ARGB32);
  QImage out(w, h, QImage::Format_ARGB32);

  // Horizontal pass
  for (int y = 0; y < h; ++y) {
    const QRgb *inLine = reinterpret_cast<const QRgb *>(src.constScanLine(y));
    QRgb *tmpLine = reinterpret_cast<QRgb *>(tmp.scanLine(y));
    for (int x = 0; x < w; ++x) {
      int sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
      const int x0 = qMax(0, x - r);
      const int x1 = qMin(w - 1, x + r);
      for (int i = x0; i <= x1; ++i) {
        const QRgb px = inLine[i];
        sr += qRed(px); sg += qGreen(px); sb += qBlue(px); sa += qAlpha(px);
        cnt++;
      }
      tmpLine[x] = qRgba(sr / cnt, sg / cnt, sb / cnt, sa / cnt);
    }
  }

  // Vertical pass
  for (int x = 0; x < w; ++x) {
    for (int y = 0; y < h; ++y) {
      int sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
      const int y0 = qMax(0, y - r);
      const int y1 = qMin(h - 1, y + r);
      for (int j = y0; j <= y1; ++j) {
        const QRgb px = reinterpret_cast<const QRgb *>(tmp.constScanLine(j))[x];
        sr += qRed(px); sg += qGreen(px); sb += qBlue(px); sa += qAlpha(px);
        cnt++;
      }
      reinterpret_cast<QRgb *>(out.scanLine(y))[x] = qRgba(sr / cnt, sg / cnt, sb / cnt, sa / cnt);
    }
  }
  return out;
}

QImage ImageService::applyFilters(const QImage &src, const QVariantMap &opts) const {
  const QString preset = opts.value("filterPreset", "none").toString();
  const int blurRadius = qBound(0, opts.value("blurRadius", 0).toInt(), 25);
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
    img = applyBoxBlur(img, blurRadius);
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
        if (a == 0) continue;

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
          r = nr; g = ng; b = nb;
        } else if (preset == "invert") {
          r = 255.0 - r; g = 255.0 - g; b = 255.0 - b;
        } else if (preset == "cool") {
          r *= 0.88; g *= 0.98; b = qMin(255.0, b * 1.16 + 10.0);
        } else if (preset == "warm") {
          r = qMin(255.0, r * 1.12 + 10.0); g = qMin(255.0, g * 1.04 + 4.0); b *= 0.86;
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
          r *= factor; g *= factor; b *= factor;
        }

        line[x] = qRgba(qBound(0, static_cast<int>(qRound(r)), 255),
                        qBound(0, static_cast<int>(qRound(g)), 255),
                        qBound(0, static_cast<int>(qRound(b)), 255),
                        a);
      }
    }
  }

  return img;
}

QImage ImageService::applyRoundedCorners(const QImage &src, int radiusPercent) const {
  if (radiusPercent <= 0 || src.isNull()) return src;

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

QImage ImageService::applyAlphaReplacement(const QImage &src,
                                           const QString &mode,
                                           const QColor &fillColor) const {
  if (src.isNull()) return src;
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

QImage ImageService::scaleWithAlgorithm(const QImage &src,
                                        int targetW,
                                        int targetH,
                                        const QString &algo) const {
  if (src.isNull() || (targetW <= 0 && targetH <= 0)) return src;

  int outW = targetW;
  int outH = targetH;
  if (outW > 0 && outH <= 0) {
    outH = qMax(1, qRound(static_cast<double>(src.height()) * outW / src.width()));
  } else if (outH > 0 && outW <= 0) {
    outW = qMax(1, qRound(static_cast<double>(src.width()) * outH / src.height()));
  }
  if (outW == src.width() && outH == src.height()) return src;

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
            sr += qRed(px); sg += qGreen(px); sb += qBlue(px); sa += qAlpha(px);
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
                 QStringList() << "-y" << "-i" << inName
                               << "-vf" << QStringLiteral("scale=%1:%2:flags=%3").arg(outW).arg(outH).arg(safeAlgo)
                               << outName);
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

QImage ImageService::processImage(const QImage &src,
                                  const QVariantMap &opts,
                                  bool forPreview) const {
  QImage img = src;

  // 1. Independent Crop (skipped while actively adjusting crop overlay on preview so user sees full image)
  if (!forPreview || !opts.value("editingCropOverlay", false).toBool()) {
    img = applyCrop(img, opts);
  }

  // 2. PPT-style Matting (box + flood/key + keep/remove brush strokes)
  QVariantMap matOpts = opts;
  if (!forPreview) matOpts["showPptOverlay"] = false;
  img = applyMatting(img, matOpts);

  // 3. Color Adjustments
  img = applyColorAdjust(img,
                         opts.value("brightness", 0).toInt(),
                         opts.value("contrast", 0).toInt(),
                         opts.value("saturation", 0).toInt(),
                         opts.value("hueShift", 0).toInt());

  // 4. Filters (Preset, Blur, Sharpen, Tint, Vignette)
  img = applyFilters(img, opts);

  // 5. Rounded Corners BEFORE Rotation so rounded corners rotate naturally with the image!
  img = applyRoundedCorners(img, opts.value("cornerRadius", 0).toInt());

  // 6. Transform (Rotate & Flip — fast mode during interactive preview slider drag so 0 lag!)
  img = applyTransform(img,
                       opts.value("rotateDeg", 0.0).toDouble(),
                       opts.value("flipH", false).toBool(),
                       opts.value("flipV", false).toBool(),
                       forPreview);

  // 7. Resize on export
  if (!forPreview) {
    const int targetW = opts.value("width", 0).toInt();
    const int targetH = opts.value("height", 0).toInt();
    const QString scaleAlgo = opts.value("scaleAlgo", "lanczos").toString();
    if (targetW > 0 || targetH > 0) {
      img = scaleWithAlgorithm(img, targetW, targetH, scaleAlgo);
    }
  }

  return img;
}

bool ImageService::writeIcoFile(const QImage &baseImage,
                                const QString &outputPath,
                                const QList<int> &sizes,
                                const QString &algo) const {
  if (baseImage.isNull() || sizes.isEmpty()) return false;

  QImage squareBase = baseImage;
  if (baseImage.width() != baseImage.height()) {
    const int side = qMax(baseImage.width(), baseImage.height());
    squareBase = QImage(side, side, QImage::Format_ARGB32);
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
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    if (!scaled.save(&buf, "PNG")) return false;
    frames.append({clamped, bytes});
  }

  QFile file(outputPath);
  if (!file.open(QIODevice::WriteOnly)) return false;

  QDataStream out(&file);
  out.setByteOrder(QDataStream::LittleEndian);

  out << quint16(0) << quint16(1) << quint16(frames.size());

  quint32 offset = 6 + 16 * static_cast<quint32>(frames.size());
  for (const IconFrame &f : frames) {
    const quint8 dim = (f.size >= 256) ? 0 : static_cast<quint8>(f.size);
    out << dim << dim << quint8(0) << quint8(0)
        << quint16(1) << quint16(32)
        << quint32(f.pngData.size()) << offset;
    offset += static_cast<quint32>(f.pngData.size());
  }

  for (const IconFrame &f : frames) {
    file.write(f.pngData);
  }
  file.close();
  return true;
}

bool ImageService::exportImage(const QVariantMap &opts) {
  if (m_sourceImage.isNull()) {
    m_lastSuccess = false;
    m_lastMessage = QStringLiteral("尚未加载图片");
    emit statusChanged();
    return false;
  }

  const QString outputPath = opts.value("outputPath").toString();
  const QString format = opts.value("format", "png").toString().toLower();
  const int quality = qBound(1, opts.value("quality", 90).toInt(), 100);
  const QString scaleAlgo = opts.value("scaleAlgo", "lanczos").toString();

  if (outputPath.isEmpty()) {
    m_lastSuccess = false;
    m_lastMessage = QStringLiteral("输出路径不能为空");
    emit statusChanged();
    return false;
  }

  const bool exportAnimated = opts.value("exportAnimated", true).toBool();
  const int selectedFrame = m_animFrames.isEmpty()
                                ? 0
                                : qBound(0, opts.value("selectedFrame", m_animIndex).toInt(), static_cast<int>(m_animFrames.size()) - 1);
  const QImage &baseFrame = m_animFrames.isEmpty() ? m_sourceImage : m_animFrames[selectedFrame];

  // Helper to build accurate GIF palettegen + paletteuse filtergraph (solves GIF color conversion/banding!)
  auto buildGifPaletteFilter = [&](bool isAnimatedExport) -> QString {
    const int maxColors = qBound(4, opts.value("gifMaxColors", 256).toInt(), 256);
    const bool reserveTrans = opts.value("gifReserveTransparent", true).toBool();
    const QString statsMode = isAnimatedExport ? opts.value("gifStatsMode", "diff").toString() : QStringLiteral("full");
    const QString dither = opts.value("gifDither", "bayer").toString();
    const int bayerScale = qBound(0, opts.value("gifBayerScale", 3).toInt(), 5);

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
    QVariantMap icoOpts = opts;
    icoOpts["width"] = 0;
    icoOpts["height"] = 0;
    QImage processed = processImage(baseFrame, icoOpts, false);

    QList<int> sizes;
    const QVariantList rawSizes = opts.value("icoSizes").toList();
    for (const QVariant &v : rawSizes) {
      const int s = v.toInt();
      if (s >= 16 && s <= 256 && !sizes.contains(s)) sizes.append(s);
    }
    if (sizes.isEmpty()) sizes = {16, 32, 48, 64, 128, 256};

    const bool ok = writeIcoFile(processed, outputPath, sizes, scaleAlgo);
    m_lastSuccess = ok;
    m_lastMessage = ok ? QStringLiteral("已生成多尺寸 ICO · %1 种尺寸").arg(sizes.size())
                       : QStringLiteral("ICO 写入失败");
    emit statusChanged();
    return ok;
  }

  // Multi-frame animated GIF / WebP export (ONLY when input is animated AND user chose animated mode!)
  if (m_animFrames.size() > 1 && exportAnimated && (format == "gif" || format == "webp")) {
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) {
      m_lastSuccess = false;
      m_lastMessage = QStringLiteral("无法创建临时目录");
      emit statusChanged();
      return false;
    }

    const bool gifReserveTrans = opts.value("gifReserveTransparent", true).toBool();
    const QString fillMode = opts.value("alphaFillMode", "color").toString();
    const QColor fillColor(opts.value("alphaFillColor", "#ffffff").toString());

    const QString listPath = tmpDir.filePath(QStringLiteral("frames.txt"));
    QFile listFile(listPath);
    if (!listFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
      m_lastSuccess = false;
      m_lastMessage = QStringLiteral("无法写入动图帧序列");
      emit statusChanged();
      return false;
    }
    QTextStream ts(&listFile);
    QString lastFramePath;
    for (int i = 0; i < m_animFrames.size(); ++i) {
      QImage processedFrame = processImage(m_animFrames[i], opts, false);
      if (format == "gif" && !gifReserveTrans) {
        processedFrame = applyAlphaReplacement(processedFrame, fillMode, fillColor);
      }
      const QString fp = tmpDir.filePath(QStringLiteral("f_%1.png").arg(i, 4, 10, QLatin1Char('0')));
      if (!processedFrame.save(fp, "PNG")) continue;
      lastFramePath = fp;
      QString escaped = fp;
      escaped.replace(QStringLiteral("'"), QStringLiteral("'\\''"));
      const double durSec = qMax(0.02, m_animDelaysMs.value(i, 80) / 1000.0);
      ts << "file '" << escaped << "'\n";
      ts << "duration " << QString::number(durSec, 'f', 3) << "\n";
    }
    if (!lastFramePath.isEmpty()) {
      QString escaped = lastFramePath;
      escaped.replace(QStringLiteral("'"), QStringLiteral("'\\''"));
      ts << "file '" << escaped << "'\n";
    }
    listFile.close();

    const int loopCount = qMax(0, opts.value("gifLoop", 0).toInt());
    QStringList args;
    args << QStringLiteral("-y")
         << QStringLiteral("-f") << QStringLiteral("concat")
         << QStringLiteral("-safe") << QStringLiteral("0")
         << QStringLiteral("-i") << listPath;
    if (format == "gif") {
      args << QStringLiteral("-vf") << buildGifPaletteFilter(true)
           << QStringLiteral("-loop") << QString::number(loopCount);
    } else {
      const bool lossless = opts.value("webpLossless", false).toBool();
      const int method = qBound(0, opts.value("webpMethod", 4).toInt(), 6);
      args << QStringLiteral("-c:v") << QStringLiteral("libwebp_anim")
           << QStringLiteral("-lossless") << (lossless ? QStringLiteral("1") : QStringLiteral("0"))
           << QStringLiteral("-compression_level") << QString::number(method)
           << QStringLiteral("-quality") << QString::number(quality)
           << QStringLiteral("-loop") << QString::number(loopCount);
    }
    args << outputPath;

    QProcess proc;
    proc.start(resolvedFFmpegPath(), args);
    const bool ok = proc.waitForFinished(45000) && proc.exitCode() == 0;
    m_lastSuccess = ok;
    m_lastMessage = ok ? QStringLiteral("动图导出成功 · %1 帧").arg(m_animFrames.size())
                       : QString::fromUtf8(proc.readAllStandardError()).right(240).trimmed();
    emit statusChanged();
    return ok;
  }

  // Static Single-Frame Export (uses exact selectedFrame when input is animated!)
  QImage processed = processImage(baseFrame, opts, false);

  const bool gifStaticNoAlpha = (format == "gif" && !opts.value("gifReserveTransparent", true).toBool());
  const bool pngRgb24 = (format == "png" && opts.value("pngColorMode", "auto").toString() == "rgb24");
  if (format == "jpg" || format == "jpeg" || format == "bmp" || format == "ppm" || gifStaticNoAlpha || pngRgb24) {
    const QString fillMode = opts.value("alphaFillMode", "color").toString();
    const QColor fillColor(opts.value("alphaFillColor", "#ffffff").toString());
    processed = applyAlphaReplacement(processed, fillMode, fillColor);
  }

  if (format == "bmp" || format == "ppm") {
    const bool ok = processed.save(outputPath, format.toUpper().toLatin1().constData());
    m_lastSuccess = ok;
    m_lastMessage = ok ? QStringLiteral("图片导出成功") : QStringLiteral("图片保存失败");
    emit statusChanged();
    return ok;
  }

  if (format == "png") {
    const QString pngColorMode = opts.value("pngColorMode", "auto").toString();
    const int pngComp = qBound(0, opts.value("pngCompression", 6).toInt(), 9);
    if (pngColorMode != "indexed8") {
      QImageWriter writer(outputPath, "PNG");
      // Qt's PNG handler maps quality 0..100 inversely to zlib level 9..0;
      // calling setCompression() is unsupported by QPngHandler and suppresses setQuality().
      const int pngQuality = (pngComp >= 9) ? 0 : qBound(0, 100 - pngComp * 11, 100);
      writer.setQuality(pngQuality);
      const bool ok = writer.write(processed);
      m_lastSuccess = ok;
      m_lastMessage = ok ? QStringLiteral("图片导出成功") : writer.errorString();
      emit statusChanged();
      return ok;
    }
    // indexed8 falls through to FFmpeg palette quantization below!
  }

  // Encode WebP / AVIF / JPG / GIF (static) / PNG (indexed8) / TIFF / TGA / JP2 / QOI / EXR / HDR via FFmpeg
  QTemporaryFile tmp(QDir::tempPath() + "/ffchan_img_exp_XXXXXX.png");
  if (!tmp.open()) {
    m_lastSuccess = false;
    m_lastMessage = QStringLiteral("无法创建临时文件");
    emit statusChanged();
    return false;
  }
  const QString tmpName = tmp.fileName();
  tmp.close();

  if (!processed.save(tmpName, "PNG")) {
    m_lastSuccess = false;
    m_lastMessage = QStringLiteral("临时图像写入失败");
    emit statusChanged();
    return false;
  }

  QStringList args;
  args << "-y" << "-i" << tmpName;
  if (format == "gif") {
    args << "-vf" << buildGifPaletteFilter(false) << "-frames:v" << "1";
  } else if (format == "png") {
    // 8-bit indexed palette PNG for ultra-compact file size
    const int pngComp = qBound(0, opts.value("pngCompression", 6).toInt(), 9);
    args << "-vf" << "split[s0][s1];[s0]palettegen=max_colors=256:reserve_transparent=1[p];[s1][p]paletteuse=dither=floyd_steinberg"
         << "-compression_level" << QString::number(pngComp);
  } else if (format == "webp") {
    const bool lossless = opts.value("webpLossless", false).toBool();
    const int method = qBound(0, opts.value("webpMethod", 4).toInt(), 6);
    args << "-c:v" << "libwebp"
         << "-lossless" << (lossless ? "1" : "0")
         << "-compression_level" << QString::number(method)
         << "-quality" << QString::number(quality);
  } else if (format == "avif") {
    const int crf = qBound(0, 63 - (quality * 63) / 100, 63);
    const int speed = qBound(0, opts.value("avifSpeed", 6).toInt(), 8);
    const int bitDepth = opts.value("avifBitDepth", 8).toInt();
    args << "-c:v" << "libaom-av1" << "-still-picture" << "1"
         << "-crf" << QString::number(crf)
         << "-cpu-used" << QString::number(speed)
         << "-pix_fmt" << (bitDepth == 10 ? "yuv420p10le" : "yuv420p");
  } else if (format == "jpg" || format == "jpeg") {
    const QString sub = opts.value("jpgSubsampling", "420").toString();
    const bool progressive = opts.value("jpgProgressive", false).toBool();
    const QString jpegtranBin = progressive ? QStandardPaths::findExecutable(QStringLiteral("jpegtran")) : QString();
    if (progressive && (sub == "420" || jpegtranBin.isEmpty())) {
      QImageWriter writer(outputPath, "JPG");
      writer.setQuality(quality);
      writer.setProgressiveScanWrite(true);
      const bool ok = writer.write(processed);
      m_lastSuccess = ok;
      m_lastMessage = ok ? QStringLiteral("图片导出成功") : writer.errorString();
      emit statusChanged();
      return ok;
    }
    const int qscale = qBound(2, 31 - (quality * 29) / 100, 31);
    const QString pixFmt = (sub == "444") ? QStringLiteral("yuvj444p")
                                          : (sub == "422") ? QStringLiteral("yuvj422p")
                                                           : QStringLiteral("yuvj420p");
    if (progressive && !jpegtranBin.isEmpty()) {
      QTemporaryFile tmpJpg(QDir::tempPath() + "/ffchan_jpg_prog_XXXXXX.jpg");
      if (tmpJpg.open()) {
        const QString tmpJpgName = tmpJpg.fileName();
        tmpJpg.close();
        QProcess encProc;
        encProc.start(resolvedFFmpegPath(),
                      QStringList() << "-y" << "-i" << tmpName << "-c:v" << "mjpeg"
                                    << "-pix_fmt" << pixFmt << "-q:v" << QString::number(qscale)
                                    << tmpJpgName);
        if (encProc.waitForFinished(25000) && encProc.exitCode() == 0) {
          QProcess jtProc;
          jtProc.start(jpegtranBin,
                       QStringList() << "-progressive" << "-copy" << "all"
                                     << "-outfile" << outputPath << tmpJpgName);
          const bool ok = jtProc.waitForFinished(15000) && jtProc.exitCode() == 0;
          m_lastSuccess = ok;
          m_lastMessage = ok ? QStringLiteral("图片导出成功")
                             : QString::fromUtf8(jtProc.readAllStandardError()).right(240).trimmed();
          emit statusChanged();
          return ok;
        }
      }
    }
    args << "-c:v" << "mjpeg" << "-pix_fmt" << pixFmt << "-q:v" << QString::number(qscale);
  } else if (format == "jp2") {
    const bool lossless = opts.value("jp2Lossless", false).toBool();
    args << "-c:v" << "jpeg2000";
    if (lossless) args << "-pred" << "1";
    else args << "-q:v" << QString::number(qBound(1, 31 - (quality * 29) / 100, 31));
  } else if (format == "tiff") {
    const QString comp = opts.value("tiffCompression", "deflate").toString();
    args << "-c:v" << "tiff" << "-compression_algo" << comp;
  } else if (format == "tga") {
    const bool rle = opts.value("tgaRle", true).toBool();
    args << "-c:v" << "targa" << "-rle" << (rle ? "1" : "0");
  } else if (format == "qoi") {
    args << "-c:v" << "qoi";
  } else if (format == "exr") {
    const QString comp = opts.value("exrCompression", "zip1").toString();
    args << "-c:v" << "exr" << "-compression" << comp;
  } else if (format == "hdr") {
    args << "-c:v" << "hdr";
  }
  args << outputPath;

  QProcess proc;
  proc.start(resolvedFFmpegPath(), args);
  const bool ok = proc.waitForFinished(25000) && proc.exitCode() == 0;
  m_lastSuccess = ok;
  m_lastMessage = ok ? QStringLiteral("图片导出成功")
                     : QString::fromUtf8(proc.readAllStandardError()).right(240).trimmed();
  emit statusChanged();
  return ok;
}

QImage ImagePreviewProvider::requestImage(const QString &id,
                                          QSize *size,
                                          const QSize &requestedSize) {
  if (!m_service) return {};
  const bool wantOriginal = id.startsWith(QStringLiteral("original"));
  QImage img = m_service->currentPreview(wantOriginal);
  if (img.isNull()) return {};
  if (requestedSize.isValid() && !requestedSize.isEmpty()) {
    img = img.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  if (size) *size = img.size();
  return img;
}

} // namespace FFChan
