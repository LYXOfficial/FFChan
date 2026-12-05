#include "services/ImageService.h"

#include <QImage>
#include <QVariantMap>

namespace FFChan {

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

} // namespace FFChan
