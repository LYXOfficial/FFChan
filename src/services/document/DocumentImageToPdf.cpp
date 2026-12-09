#include "core/Localization.h"
#include "services/DocumentService.h"
#include "services/document/DocumentCompose.h"
#include "services/document/DocumentInternals.h"

#include <QFileInfo>
#include <QImageReader>
#include <QPageLayout>
#include <QPainter>
#include <QStringList>

namespace FFChan {

using namespace document;

namespace {

// Removes the staging file unless the finished PDF was published over the
// target (a failed run must never leave a half-written PDF behind).
struct StagingGuard {
  QString path;
  bool published = false;
  ~StagingGuard() {
    if (!published)
      QFile::remove(path);
  }
};

} // namespace

QStringList DocumentService::composeImageExtensions() const { return document::composeImageExtensions(); }

// One image per page. Rotation (EXIF + manual + "rotate to fill"), white-border
// trimming, page margins, paper size and the fit mode all live in the options;
// see DocumentCompose.h for the payload keys.
QVariantMap DocumentService::imagesToPdf(const QStringList &inputPaths, const QString &outputPath,
                                         const QVariantMap &opts) const {
  QVariantMap res;
  res["ok"] = false;

  if (inputPaths.isEmpty()) {
    res["message"] = localizeText(QStringLiteral("没有可转换的图片"));
    return res;
  }
  if (inputPaths.size() > kComposeMaxInputs) {
    res["message"] = localizeText(QStringLiteral("图片数量过多（%1 张），单次最多 %2 张"))
                         .arg(inputPaths.size())
                         .arg(kComposeMaxInputs);
    return res;
  }
  if (outputPath.isEmpty()) {
    res["message"] = localizeText(QStringLiteral("输出路径不能为空"));
    return res;
  }
  // The staging file is renamed over |outputPath|: if that names one of the
  // inputs, the publish step would destroy the user's source file. The queue
  // rejects this too, but the service must be safe when called directly.
  if (composeOutputCollidesWithInput(inputPaths, outputPath)) {
    res["message"] = localizeText(QStringLiteral("输出路径不能与输入文件相同，请选择其他文件名"));
    return res;
  }

  const ComposeOptions options = parseComposeOptions(opts);
  QString err;
  const bool pageFollowsImage = options.paperId == QLatin1String("image");
  QPageSize fixedPaper;
  if (!pageFollowsImage) {
    fixedPaper = composePageSize(options, err);
    if (!err.isEmpty()) {
      res["message"] = err;
      return res;
    }
  }

  ScopedConversionAbort abortScope([this]() { return m_shuttingDown.load() || m_abortConversion.load(); });
  const auto cancelled = [&res]() {
    res["message"] = localizeText(QStringLiteral("已取消"));
    return res;
  };

  const int total = inputPaths.size();
  const double marginPt = composeMmToPt(options.marginMm);
  const double headerPt = options.headerText.isEmpty() ? 0.0 : 18.0;
  const double footerPt = options.pageNumbers ? 14.0 : 0.0;

  // Uniform scale: one factor for every image so relative sizes survive a mixed
  // set. Sizes come from the headers only (no decode), and because trimming
  // only ever shrinks an image the factor can never overflow the page.
  double uniformFactor = 0.0;
  bool uniformLandscape = false;
  if (options.uniformScale && !pageFollowsImage) {
    QSizeF maxPt;
    for (int i = 0; i < total; ++i) {
      if (isConversionAborted())
        return cancelled();
      const QSize px = composeDeclaredImageSize(inputPaths.at(i));
      if (!px.isValid())
        continue;
      QSizeF pt(px.width() / options.dpi * 72.0, px.height() / options.dpi * 72.0);
      if (composeRotationForInput(options, i) % 180 != 0)
        pt.transpose();
      maxPt.setWidth(qMax(maxPt.width(), pt.width()));
      maxPt.setHeight(qMax(maxPt.height(), pt.height()));
    }
    if (maxPt.width() <= 0.0 || maxPt.height() <= 0.0) {
      res["message"] = localizeText(QStringLiteral("无法读取图片尺寸，无法按统一比例排版"));
      return res;
    }
    uniformLandscape = options.orientation == QLatin1String("landscape") ||
                      (options.orientation != QLatin1String("portrait") && maxPt.width() > maxPt.height());
    const QSizeF pagePt = composePagePt(fixedPaper, uniformLandscape);
    const double availW = pagePt.width() - 2.0 * marginPt;
    const double availH = pagePt.height() - 2.0 * marginPt - headerPt - footerPt;
    if (availW < 36.0 || availH < 36.0) {
      res["message"] = localizeText(QStringLiteral("页边距过大，页面内没有可用空间"));
      return res;
    }
    uniformFactor = qMin(availW / maxPt.width(), availH / maxPt.height());
    if (!options.upscale && uniformFactor > 1.0)
      uniformFactor = 1.0;
  }

  const QString workPath = stagingPathForOutput(outputPath);
  StagingGuard staging{workPath};
  ComposePdfWriter writer;
  writer.setPath(workPath);
  writer.setTitle(options.headerText.isEmpty() ? QFileInfo(outputPath).completeBaseName() : options.headerText);

  int written = 0;
  for (int i = 0; i < total; ++i) {
    if (isConversionAborted())
      return cancelled();

    const QString &path = inputPaths.at(i);
    QImage img;
    QString decodeErr;
    if (!decodeComposeImage(path, img, decodeErr)) {
      res["message"] = localizeText(QStringLiteral("%1: %2")).arg(QFileInfo(path).fileName(), decodeErr);
      return res;
    }
    img = composeRotate(img, composeRotationForInput(options, i));
    if (options.trimWhite) {
      const QRect keep = composeTrimRect(img, options.trimThreshold);
      if (keep.isValid() && keep != img.rect())
        img = img.copy(keep);
    }
    QSizeF naturalPt(img.width() / options.dpi * 72.0, img.height() / options.dpi * 72.0);

    QPageSize pageSize = fixedPaper;
    bool landscape = false;
    QRectF content;
    QRectF target;
    if (pageFollowsImage) {
      // The sheet is exactly the image plus the margin (and the header/footer
      // bands), so nothing is resampled: every page keeps its native pixels.
      // Only a degenerate page is guarded (PDF MediaBox cannot go below ~3 pt):
      // a real minimum such as 20 mm would letterbox small screenshots.
      const double widthMm = naturalPt.width() / 72.0 * 25.4 + 2.0 * options.marginMm;
      const double heightMm =
          (naturalPt.height() + headerPt + footerPt) / 72.0 * 25.4 + 2.0 * options.marginMm;
      pageSize = QPageSize(QSizeF(qMax(1.0, widthMm), qMax(1.0, heightMm)), QPageSize::Millimeter,
                           QStringLiteral("Image"), QPageSize::ExactMatch);
      const QSizeF pagePt = composePagePt(pageSize, false);
      content = QRectF(marginPt, marginPt + headerPt, pagePt.width() - 2.0 * marginPt,
                       pagePt.height() - 2.0 * marginPt - headerPt - footerPt);
      target = QRectF(content.center().x() - naturalPt.width() / 2.0, content.center().y() - naturalPt.height() / 2.0,
                      naturalPt.width(), naturalPt.height());
    } else {
      landscape = uniformFactor > 0.0
                      ? uniformLandscape
                      : (options.orientation == QLatin1String("landscape") ||
                         (options.orientation != QLatin1String("portrait") && naturalPt.width() > naturalPt.height()));
      const QSizeF pagePt = composePagePt(fixedPaper, landscape);
      content = QRectF(marginPt, marginPt + headerPt, pagePt.width() - 2.0 * marginPt,
                       pagePt.height() - 2.0 * marginPt - headerPt - footerPt);
      if (content.width() < 36.0 || content.height() < 36.0) {
        res["message"] = localizeText(QStringLiteral("页边距过大，页面内没有可用空间"));
        return res;
      }
      if (options.autoRotate && composeRotateFitsBetter(naturalPt, content.size())) {
        img = composeRotate(img, 90);
        naturalPt.transpose();
      }
      if (uniformFactor > 0.0) {
        const double w = naturalPt.width() * uniformFactor;
        const double h = naturalPt.height() * uniformFactor;
        target = QRectF(content.center().x() - w / 2.0, content.center().y() - h / 2.0, w, h);
      } else {
        target = composeFitRect(content, naturalPt, options.fit, options.upscale);
      }
    }

    // Never place more pixels than the paper can show at |maxDpi|; this is what
    // keeps a 50 MP photo from turning into a 100 MB page.
    const double placedDpi = options.maxDpi > 0.0 ? options.maxDpi : 1.0e6;
    img = composeDownscale(img, composePlacedPixels(target.size(), placedDpi));

    if (!writer.startPage(pageSize, landscape, err)) {
      res["message"] = err;
      return res;
    }
    QPainter *painter = writer.painter();
    painter->save();
    // "cover" and the uniform overflow are cropped at the printable area instead
    // of bleeding into the margin.
    painter->setClipRect(content);
    painter->drawImage(target, img);
    painter->restore();

    if (!options.headerText.isEmpty())
      composeDrawBandText(painter, QRectF(content.left(), marginPt, content.width(), headerPt), options.headerText,
                          10.0, QColor(60, 60, 60));
    if (options.pageNumbers)
      composeDrawBandText(painter, QRectF(content.left(), content.bottom(), content.width(), footerPt),
                          QStringLiteral("%1 / %2").arg(written + 1).arg(total), 8.0, QColor(110, 110, 110));
    ++written;
  }

  if (!writer.finish(err)) {
    res["message"] = err;
    return res;
  }
  if (!publishStagedOutput(workPath, outputPath, QStringLiteral("pdf"), err)) {
    err.replace(workPath, outputPath);
    res["message"] = err;
    return res;
  }
  staging.published = true;

  res["ok"] = true;
  res["engine"] = QStringLiteral("Image → PDF");
  res["message"] = localizeText(QStringLiteral("已生成 PDF · 共 %1 页")).arg(written);
  res["log"] = localizeText(QStringLiteral("[图片转 PDF] %1 张图片 → %2 页")).arg(total).arg(written);
  return res;
}

} // namespace FFChan
