#include "services/ImageService.h"
#include "services/image/ImageInternal.h"

#include <QDir>
#include <QImage>
#include <QProcess>
#include <QStringList>
#include <QTemporaryFile>

#include <cmath>

namespace FFChan {

using namespace image_detail;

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

} // namespace FFChan
