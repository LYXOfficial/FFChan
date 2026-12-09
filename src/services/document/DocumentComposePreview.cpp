#include "core/Localization.h"
#include "services/DocumentService.h"
#include "services/document/DocumentCompose.h"
#include "services/document/DocumentInternals.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QUrl>
#include <QtMath>

#include <cmath>
#include <memory>
#include <vector>

namespace FFChan {

using namespace document;

namespace {

constexpr double kPreviewMaxSidePx = 4096.0;
constexpr double kPreviewDefaultViewportPx = 900.0;
constexpr double kPreviewMinTargetLongPx = 1600.0;

QString paperDisplayName(const ComposeOptions &opts, const QSizeF &pagePt) {
  const QString id = opts.paperId.trimmed().toLower();
  if (id == QLatin1String("image"))
    return localizeText(QStringLiteral("跟随图片"));
  if (id == QLatin1String("custom")) {
    return QStringLiteral("%1×%2 mm")
        .arg(qRound(pagePt.width() * 25.4 / 72.0))
        .arg(qRound(pagePt.height() * 25.4 / 72.0));
  }
  if (id == QLatin1String("letter"))
    return QStringLiteral("Letter");
  if (id == QLatin1String("legal"))
    return QStringLiteral("Legal");
  if (id == QLatin1String("tabloid"))
    return QStringLiteral("Tabloid");
  return id.toUpper();
}

QString saveComposePreviewImage(const QImage &img, const QString &previewDir, const QString &mode, quint64 reqId,
                                QString &errorOut) {
  const QDir dir(previewDir);
  const QString prefix = QStringLiteral("compose_prev_%1_").arg(mode);
  const QStringList oldFiles = dir.entryList(QStringList() << (prefix + QStringLiteral("*.png")), QDir::Files);
  for (const QString &old : oldFiles)
    QFile::remove(dir.filePath(old));

  const QString target = dir.filePath(QStringLiteral("%1%2.png").arg(prefix).arg(reqId));
  if (!img.save(target, "PNG")) {
    errorOut = localizeText(QStringLiteral("无法写入预览图片"));
    return {};
  }
  return QUrl::fromLocalFile(target).toString();
}

double computePreviewScale(const QSizeF &pagePt, double zoomHint, int viewportPx) {
  const double maxSide = qMax(pagePt.width(), pagePt.height());
  const double minSide = qMax(1.0, qMin(pagePt.width(), pagePt.height()));
  if (maxSide <= 1.0)
    return 1.0;

  const double safeZoom = std::isfinite(zoomHint) ? qBound(0.5, zoomHint, 10.0) : 1.0;
  const double baseViewport = (viewportPx > 64) ? static_cast<double>(viewportPx) : kPreviewDefaultViewportPx;
  const double desiredLongPx = qBound(kPreviewMinTargetLongPx, baseViewport * safeZoom, kPreviewMaxSidePx);

  // Never exceed either kPreviewMaxSidePx or kComposeMaxPlacedPixels for the
  // allocated sheet canvas (matters for panoramic / tall custom paper sheets).
  const double budgetMaxScale =
      std::sqrt(static_cast<double>(kComposeMaxPlacedPixels) / (maxSide * minSide));
  const double maxAllowedScale = qMin(kPreviewMaxSidePx / maxSide, budgetMaxScale);
  const double targetScale = desiredLongPx / maxSide;
  return qBound(0.1, qMin(targetScale, maxAllowedScale), 16.0);
}

QImage allocateSheetCanvas(const QSizeF &pagePt, double scale) {
  const QSize px(qMax(1, qRound(pagePt.width() * scale)), qMax(1, qRound(pagePt.height() * scale)));
  QImage sheet(px, QImage::Format_RGB32);
  if (!sheet.isNull())
    sheet.fill(Qt::white);
  return sheet;
}

struct PreviewCell {
  int sourceId = -1;
  QString imagePath;
  int page = 0;
  int rotation = 0;
  QString label;
};

} // namespace

void DocumentService::requestComposePreview(const QString &mode, const QStringList &inputPaths,
                                            const QVariantMap &opts, int sheetIndex, double zoomHint,
                                            int viewportPx) {
  const bool isMatrix = (mode == QLatin1String("matrix-handout"));
  std::atomic<quint64> *reqCounter = isMatrix ? &m_composeMatrixPreviewReqId : &m_composeImagePreviewReqId;
  const quint64 reqId = ++(*reqCounter);

  if (inputPaths.isEmpty()) {
    QVariantMap empty;
    empty[QStringLiteral("ok")] = false;
    empty[QStringLiteral("sheetIndex")] = 0;
    empty[QStringLiteral("sheetCount")] = 0;
    emit composePreviewReady(mode, empty);
    return;
  }

  const ComposeOptions options = parseComposeOptions(opts);
  const QString previewBaseDir =
      (m_previewTempDir && m_previewTempDir->isValid()) ? m_previewTempDir->path() : QDir::tempPath();
  QString pdftoppmPath;
  {
    QMutexLocker locker(&m_engineMutex);
    pdftoppmPath = m_pdftoppmPath;
  }
  const bool preferLibre = hasLibreOffice();

  QPointer<DocumentService> guard(this);
  QThreadPool *pool = m_previewPool ? m_previewPool : QThreadPool::globalInstance();
  pool->start([guard, reqCounter, reqId, mode, isMatrix, inputPaths, options, sheetIndex, zoomHint, viewportPx,
               previewBaseDir, pdftoppmPath, preferLibre]() {
    if (!guard || guard->m_shuttingDown.load() || reqCounter->load() != reqId)
      return;

    QVariantMap res;
    res[QStringLiteral("ok")] = false;
    res[QStringLiteral("sheetIndex")] = qMax(0, sheetIndex);
    res[QStringLiteral("sheetCount")] = 0;
    QStringList newCachedPdfs;

    auto finishWith = [&]() {
      if (!guard || guard->m_shuttingDown.load())
        return;
      QMetaObject::invokeMethod(
          guard.data(),
          [guard, reqCounter, reqId, mode, res, newCachedPdfs]() {
            if (!guard)
              return;
            for (const QString &p : newCachedPdfs) {
              if (!guard->m_previewTempPdfs.contains(p))
                guard->m_previewTempPdfs.append(p);
            }
            if (reqCounter->load() != reqId)
              return;
            emit guard->composePreviewReady(mode, res);
          },
          Qt::QueuedConnection);
    };

    QString err;
    if (!isMatrix) {
      // ---- Image -> PDF preview (renders the requested single sheet) ------
      const int total = inputPaths.size();
      const int safeSheet = qBound(0, sheetIndex, total - 1);
      res[QStringLiteral("sheetIndex")] = safeSheet;
      res[QStringLiteral("sheetCount")] = total;
      res[QStringLiteral("totalCells")] = total;

      const bool pageFollowsImage = options.paperId == QLatin1String("image");
      QPageSize fixedPaper;
      if (!pageFollowsImage) {
        fixedPaper = composePageSize(options, err);
        if (!err.isEmpty()) {
          res[QStringLiteral("error")] = err;
          finishWith();
          return;
        }
      }

      const double marginPt = composeMmToPt(options.marginMm);
      const double headerPt = options.headerText.isEmpty() ? 0.0 : 18.0;
      const double footerPt = options.pageNumbers ? 14.0 : 0.0;

      double uniformFactor = 0.0;
      bool uniformLandscape = false;
      if (options.uniformScale && !pageFollowsImage) {
        QSizeF maxPt;
        for (int i = 0; i < total; ++i) {
          if (guard->m_shuttingDown.load() || reqCounter->load() != reqId)
            return;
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
          res[QStringLiteral("error")] = localizeText(QStringLiteral("无法读取图片尺寸，无法按统一比例排版"));
          finishWith();
          return;
        }
        uniformLandscape = options.orientation == QLatin1String("landscape") ||
                           (options.orientation != QLatin1String("portrait") && maxPt.width() > maxPt.height());
        const QSizeF pagePt = composePagePt(fixedPaper, uniformLandscape);
        const double availW = pagePt.width() - 2.0 * marginPt;
        const double availH = pagePt.height() - 2.0 * marginPt - headerPt - footerPt;
        if (availW < 36.0 || availH < 36.0) {
          res[QStringLiteral("error")] = localizeText(QStringLiteral("页边距过大，页面内没有可用空间"));
          finishWith();
          return;
        }
        uniformFactor = qMin(availW / maxPt.width(), availH / maxPt.height());
        if (!options.upscale && uniformFactor > 1.0)
          uniformFactor = 1.0;
      }

      QImage img;
      QString decodeErr;
      if (!decodeComposeImage(inputPaths.at(safeSheet), img, decodeErr)) {
        res[QStringLiteral("error")] =
            localizeText(QStringLiteral("%1: %2")).arg(QFileInfo(inputPaths.at(safeSheet)).fileName(), decodeErr);
        finishWith();
        return;
      }
      img = composeRotate(img, composeRotationForInput(options, safeSheet));
      if (options.trimWhite) {
        const QRect keep = composeTrimRect(img, options.trimThreshold);
        if (keep.isValid() && keep != img.rect())
          img = img.copy(keep);
      }
      QSizeF naturalPt(img.width() / options.dpi * 72.0, img.height() / options.dpi * 72.0);

      bool landscape = false;
      QSizeF pagePt;
      QRectF content;
      QRectF target;
      if (pageFollowsImage) {
        const double widthMm = naturalPt.width() / 72.0 * 25.4 + 2.0 * options.marginMm;
        const double heightMm = (naturalPt.height() + headerPt + footerPt) / 72.0 * 25.4 + 2.0 * options.marginMm;
        // Same guard as the exporter: only a degenerate page is clamped, so a
        // small screenshot (e.g. 53x16 mm at 300 DPI) is not letterboxed.
        const QPageSize imgPaper(QSizeF(qMax(1.0, widthMm), qMax(1.0, heightMm)), QPageSize::Millimeter,
                                 QStringLiteral("Image"), QPageSize::ExactMatch);
        pagePt = composePagePt(imgPaper, false);
        landscape = pagePt.width() > pagePt.height();
        content = QRectF(marginPt, marginPt + headerPt, pagePt.width() - 2.0 * marginPt,
                         pagePt.height() - 2.0 * marginPt - headerPt - footerPt);
        target = QRectF(content.center().x() - naturalPt.width() / 2.0,
                        content.center().y() - naturalPt.height() / 2.0, naturalPt.width(), naturalPt.height());
      } else {
        landscape = uniformFactor > 0.0
                        ? uniformLandscape
                        : (options.orientation == QLatin1String("landscape") ||
                           (options.orientation != QLatin1String("portrait") && naturalPt.width() > naturalPt.height()));
        pagePt = composePagePt(fixedPaper, landscape);
        content = QRectF(marginPt, marginPt + headerPt, pagePt.width() - 2.0 * marginPt,
                         pagePt.height() - 2.0 * marginPt - headerPt - footerPt);
        if (content.width() < 36.0 || content.height() < 36.0) {
          res[QStringLiteral("error")] = localizeText(QStringLiteral("页边距过大，页面内没有可用空间"));
          finishWith();
          return;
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

      const double scale = computePreviewScale(pagePt, zoomHint, viewportPx);
      img = composeDownscale(img, QSize(qMax(1, qRound(target.width() * scale)), qMax(1, qRound(target.height() * scale))));
      QImage sheet = allocateSheetCanvas(pagePt, scale);
      if (sheet.isNull()) {
        res[QStringLiteral("error")] = localizeText(QStringLiteral("无法生成预览画布"));
        finishWith();
        return;
      }

      QPainter painter(&sheet);
      painter.setRenderHint(QPainter::Antialiasing, true);
      painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
      painter.scale(scale, scale);
      painter.save();
      painter.setClipRect(content);
      painter.drawImage(target, img);
      painter.restore();
      if (!options.headerText.isEmpty()) {
        composeDrawBandText(&painter, QRectF(content.left(), marginPt, content.width(), headerPt), options.headerText,
                            10.0, QColor(60, 60, 60));
      }
      if (options.pageNumbers) {
        composeDrawBandText(&painter, QRectF(content.left(), content.bottom(), content.width(), footerPt),
                            QStringLiteral("%1 / %2").arg(safeSheet + 1).arg(total), 8.0, QColor(110, 110, 110));
      }
      painter.end();

      const QString url = saveComposePreviewImage(sheet, previewBaseDir, mode, reqId, err);
      if (url.isEmpty()) {
        res[QStringLiteral("error")] = err;
        finishWith();
        return;
      }
      res[QStringLiteral("ok")] = true;
      res[QStringLiteral("imageUrl")] = url;
      res[QStringLiteral("paperLabel")] = paperDisplayName(options, pagePt);
      res[QStringLiteral("landscape")] = landscape;
      finishWith();
      return;
    }

    // ---- Matrix handout preview ------------------------------------------
    ComposeOptions paperOptions = options;
    if (paperOptions.paperId == QLatin1String("image")) {
      paperOptions.paperId = QStringLiteral("a4");
      paperOptions.customWidthMm = 210.0;
      paperOptions.customHeightMm = 297.0;
    }
    const QPageSize paper = composePageSize(paperOptions, err);
    if (!err.isEmpty()) {
      res[QStringLiteral("error")] = err;
      finishWith();
      return;
    }

    const int cols = qBound(1, options.cols, 12);
    const double marginPt = composeMmToPt(options.marginMm);
    const double gapPt = composeMmToPt(options.gapMm);
    const double headerPt = options.headerText.isEmpty() ? 0.0 : 18.0;
    const double footerPt = options.pageNumbers ? 14.0 : 0.0;
    const bool landscape = options.orientation == QLatin1String("landscape") ||
                           (options.orientation != QLatin1String("portrait") && cols > qMax(1, options.rows));
    const QSizeF pagePt = composePagePt(paper, landscape);
    const QRectF content(marginPt, marginPt + headerPt, pagePt.width() - 2.0 * marginPt,
                         pagePt.height() - 2.0 * marginPt - headerPt - footerPt);
    if (content.width() < 72.0 || content.height() < 72.0) {
      res[QStringLiteral("error")] = localizeText(QStringLiteral("页边距过大，页面内没有可用空间"));
      finishWith();
      return;
    }
    int rows = options.rows;
    if (rows <= 0)
      rows = qBound(1, qRound(cols * content.height() / content.width()), 12);

    const double cellW = (content.width() - gapPt * (cols - 1)) / cols;
    const double cellH = (content.height() - gapPt * (rows - 1)) / rows;
    const double captionPt = options.labels == QLatin1String("none") ? 0.0 : 11.0;
    const QSizeF cellBox(cellW, cellH - captionPt);
    if (cellBox.width() < 12.0 || cellBox.height() < 12.0) {
      res[QStringLiteral("error")] = localizeText(QStringLiteral("每页格子过多，格子内没有可用空间"));
      finishWith();
      return;
    }

    std::vector<std::unique_ptr<ComposePdfSource>> sources;
    QList<PreviewCell> cells;
    for (int i = 0; i < inputPaths.size(); ++i) {
      if (guard->m_shuttingDown.load() || reqCounter->load() != reqId)
        return;
      const QString &path = inputPaths.at(i);
      const QFileInfo fi(path);
      if (!fi.isFile())
        continue;
      const QString ext = fi.suffix().toLower();
      const int rotation = composeRotationForInput(options, i);
      const QString stem = fi.completeBaseName();

      bool treatAsImage = isComposeImageExt(ext);
      QString pdfPath = path;
      if (!treatAsImage && ext != QLatin1String("pdf")) {
        const QString cacheKey = QStringLiteral("%1_%2_%3")
                                     .arg(qHash(fi.absoluteFilePath()))
                                     .arg(fi.size())
                                     .arg(fi.lastModified().toMSecsSinceEpoch());
        const QString cachedPdf =
            QDir(previewBaseDir).filePath(QStringLiteral("office_prev_%1.pdf").arg(cacheKey));
        if (QFileInfo::exists(cachedPdf) && QFileInfo(cachedPdf).size() > 0) {
          pdfPath = cachedPdf;
        } else if (guard->isPreviewTooLarge(path)) {
          res[QStringLiteral("error")] = localizeText(QStringLiteral("文件较大，请直接加入队列生成"));
          finishWith();
          return;
        } else {
          const QString tmpPdf =
              QDir(previewBaseDir).filePath(QStringLiteral("office_prev_%1_c%2.tmp.pdf").arg(cacheKey).arg(reqId));
          bool ok = false;
          QString convErr;
          if (preferLibre)
            ok = guard->tryLibreOfficeConvert(path, ext, tmpPdf, QStringLiteral("pdf"), convErr);
          if (!ok && !guard->m_shuttingDown.load()) {
            const QVariantMap conv = guard->convertDocument(path, tmpPdf, {});
            ok = conv.value(QStringLiteral("ok")).toBool();
            convErr = conv.value(QStringLiteral("message")).toString();
          }
          if (ok && QFileInfo::exists(tmpPdf) && QFileInfo(tmpPdf).size() > 0) {
            QFile::remove(cachedPdf);
            if (QFile::rename(tmpPdf, cachedPdf)) {
              pdfPath = cachedPdf;
              newCachedPdfs << cachedPdf;
            } else {
              pdfPath = tmpPdf;
              newCachedPdfs << tmpPdf;
            }
          } else {
            QFile::remove(tmpPdf);
            QImage probe;
            QString probeErr;
            if (decodeComposeImage(path, probe, probeErr)) {
              treatAsImage = true;
            } else {
              res[QStringLiteral("error")] = convErr.isEmpty()
                                                 ? localizeText(QStringLiteral("无法生成讲义预览"))
                                                 : convErr;
              finishWith();
              return;
            }
          }
        }
        // Check staleness AFTER caching the converted PDF so the next queued preview reuses it.
        if (guard->m_shuttingDown.load() || reqCounter->load() != reqId) {
          finishWith();
          return;
        }
      }

      if (treatAsImage) {
        PreviewCell cell;
        cell.imagePath = path;
        cell.rotation = rotation;
        cell.label = stem;
        cells.append(cell);
        continue;
      }

      auto source = std::make_unique<ComposePdfSource>();
      QString openErr;
      if (!source->open(pdfPath, pdftoppmPath, openErr)) {
        res[QStringLiteral("error")] = openErr;
        finishWith();
        return;
      }
      const int pageCount = source->pageCount();
      if (pageCount <= 0)
        continue;
      const int sourceId = static_cast<int>(sources.size());
      sources.push_back(std::move(source));
      for (int p = 0; p < pageCount; ++p) {
        PreviewCell cell;
        cell.sourceId = sourceId;
        cell.page = p;
        cell.rotation = rotation;
        cell.label = pageCount > 1 ? QStringLiteral("%1 · %2").arg(stem).arg(p + 1) : stem;
        cells.append(cell);
      }
      if (cells.size() > kComposeMaxCells) {
        res[QStringLiteral("error")] =
            localizeText(QStringLiteral("页面总数超出上限（%1 页），请拆分后导出")).arg(cells.size());
        finishWith();
        return;
      }
    }

    if (cells.isEmpty()) {
      res[QStringLiteral("error")] = localizeText(QStringLiteral("没有可排版的页面"));
      finishWith();
      return;
    }

    const int perSheet = cols * rows;
    const int sheetCount = (cells.size() + perSheet - 1) / perSheet;
    const int safeSheet = qBound(0, sheetIndex, sheetCount - 1);
    res[QStringLiteral("sheetIndex")] = safeSheet;
    res[QStringLiteral("sheetCount")] = sheetCount;
    res[QStringLiteral("totalCells")] = cells.size();
    res[QStringLiteral("cols")] = cols;
    res[QStringLiteral("rows")] = rows;
    res[QStringLiteral("paperLabel")] = paperDisplayName(paperOptions, pagePt);
    res[QStringLiteral("landscape")] = landscape;

    const double scale = computePreviewScale(pagePt, zoomHint, viewportPx);
    QImage sheet = allocateSheetCanvas(pagePt, scale);
    if (sheet.isNull()) {
      res[QStringLiteral("error")] = localizeText(QStringLiteral("无法生成预览画布"));
      finishWith();
      return;
    }

    QPainter painter(&sheet);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.scale(scale, scale);

    for (int k = 0; k < perSheet; ++k) {
      if (guard->m_shuttingDown.load() || reqCounter->load() != reqId)
        return;
      const int index = safeSheet * perSheet + k;
      if (index >= cells.size())
        break;
      const PreviewCell &cell = cells.at(index);
      const int col = (options.order == QLatin1String("column")) ? (k / rows) : (k % cols);
      const int row = (options.order == QLatin1String("column")) ? (k % rows) : (k / cols);
      const QRectF cellRect(content.left() + col * (cellW + gapPt), content.top() + row * (cellH + gapPt), cellW,
                            cellH);
      const QRectF box(cellRect.left(), cellRect.top(), cellBox.width(), cellBox.height());

      QImage img;
      QSizeF naturalPt;
      if (cell.sourceId < 0) {
        QString decodeErr;
        if (!decodeComposeImage(cell.imagePath, img, decodeErr))
          continue;
        if (options.trimWhite) {
          const QRect keep = composeTrimRect(img, options.trimThreshold);
          if (keep.isValid() && keep != img.rect())
            img = img.copy(keep);
        }
        naturalPt = QSizeF(img.width() / options.dpi * 72.0, img.height() / options.dpi * 72.0);
      } else {
        naturalPt = sources.at(static_cast<size_t>(cell.sourceId))->pagePointSize(cell.page);
      }

      int turn = cell.rotation;
      if (turn % 180 != 0)
        naturalPt.transpose();
      if (options.autoRotate && composeRotateFitsBetter(naturalPt, cellBox)) {
        turn += 90;
        naturalPt.transpose();
      }
      const QRectF target = composeFitRect(box, naturalPt, options.fit, true);
      QSize placedPx(qMax(1, qRound(target.width() * scale)), qMax(1, qRound(target.height() * scale)));
      if (turn % 180 != 0)
        placedPx.transpose();

      if (cell.sourceId < 0) {
        img = composeDownscale(img, placedPx);
      } else {
        QString renderErr;
        img = sources.at(static_cast<size_t>(cell.sourceId))->renderPage(cell.page, placedPx, renderErr);
        if (img.isNull())
          continue;
      }
      img = composeRotate(img, turn);

      painter.save();
      painter.setClipRect(box);
      painter.drawImage(target, img);
      painter.restore();

      if (options.cellBorder) {
        painter.save();
        painter.setPen(QPen(QColor(170, 170, 170), 0.4));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(cellRect);
        painter.restore();
      }
      if (captionPt > 0.0) {
        const QString caption = options.labels == QLatin1String("index") ? QString::number(index + 1) : cell.label;
        composeDrawBandText(&painter, QRectF(cellRect.left(), box.bottom(), cellW, captionPt), caption, 7.0,
                            QColor(110, 110, 110));
      }
    }

    if (!options.headerText.isEmpty()) {
      composeDrawBandText(&painter, QRectF(content.left(), marginPt, content.width(), headerPt), options.headerText,
                          10.0, QColor(60, 60, 60));
    }
    if (options.pageNumbers) {
      composeDrawBandText(&painter, QRectF(content.left(), content.bottom(), content.width(), footerPt),
                          QStringLiteral("%1 / %2").arg(safeSheet + 1).arg(sheetCount), 8.0, QColor(110, 110, 110));
    }
    painter.end();

    const QString url = saveComposePreviewImage(sheet, previewBaseDir, mode, reqId, err);
    if (url.isEmpty()) {
      res[QStringLiteral("error")] = err;
      finishWith();
      return;
    }
    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("imageUrl")] = url;
    finishWith();
  });
}

} // namespace FFChan
