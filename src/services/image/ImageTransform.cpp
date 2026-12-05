#include "services/ImageService.h"
#include "services/image/ImageInternal.h"

#include <QImage>
#include <QTransform>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace FFChan {

using namespace image_detail;

namespace {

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

} // namespace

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

} // namespace FFChan
