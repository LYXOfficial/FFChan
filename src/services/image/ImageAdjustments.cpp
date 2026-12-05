#include "services/ImageService.h"

#include <QColor>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QVariantMap>


namespace FFChan {

namespace {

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

} // namespace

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

} // namespace FFChan
