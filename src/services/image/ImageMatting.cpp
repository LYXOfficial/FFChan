#include "services/ImageService.h"
#include "services/image/ImageInternal.h"

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QQueue>
#include <QVector>
#include <QVariantMap>

namespace FFChan {

using namespace image_detail;

namespace {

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

  std::sort(clusters.begin(), clusters.end(), [](const BgCluster &a, const BgCluster &b) { return a.count > b.count; });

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

} // namespace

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
    const double effectiveOuter =
        isPpt ? (thresh + featherRange * 1.15 + (featherRange == 0.0 ? 8.0 : 0.0)) : outerThresh;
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

} // namespace FFChan
