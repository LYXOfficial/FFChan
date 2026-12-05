#include "services/ImageService.h"
#include "services/image/ImageInternal.h"

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QQueue>
#include <QVector>


namespace FFChan {
namespace image_detail {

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

} // namespace image_detail
} // namespace FFChan
