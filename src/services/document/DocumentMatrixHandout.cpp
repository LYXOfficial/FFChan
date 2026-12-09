#include "core/Localization.h"
#include "services/DocumentService.h"
#include "services/document/DocumentCompose.h"
#include "services/document/DocumentInternals.h"

#include <QDir>
#include <QFileInfo>
#include <QPageLayout>
#include <QPainter>
#include <QPen>
#include <QStringList>
#include <QTemporaryDir>
#include <QtMath>

#include <memory>
#include <vector>

namespace FFChan {

using namespace document;

namespace {

struct StagingGuard {
  QString path;
  bool published = false;
  ~StagingGuard() {
    if (!published)
      QFile::remove(path);
  }
};

// One placed item of the handout: a decoded image or one page of a document.
struct HandoutCell {
  int sourceId = -1; // index into the PDF sources; -1 for images
  QString imagePath;
  int page = 0;
  int rotation = 0; // global + per-input manual rotation
  QString label;
};

} // namespace

// Matrix handout: every input (image, or document rendered page by page) is
// placed into a fixed rows x cols grid on standard paper, so a slide deck or a
// pile of scans prints as a compact lecture handout.
QVariantMap DocumentService::exportMatrixHandout(const QStringList &inputPaths, const QString &outputPath,
                                                const QVariantMap &opts) const {
  QVariantMap res;
  res["ok"] = false;

  if (inputPaths.isEmpty()) {
    res["message"] = localizeText(QStringLiteral("没有可用于生成讲义的文件"));
    return res;
  }
  if (inputPaths.size() > kComposeMaxInputs) {
    res["message"] = localizeText(QStringLiteral("文件数量过多（%1 个），单次最多 %2 个"))
                         .arg(inputPaths.size())
                         .arg(kComposeMaxInputs);
    return res;
  }
  if (outputPath.isEmpty()) {
    res["message"] = localizeText(QStringLiteral("输出路径不能为空"));
    return res;
  }
  // A grid can be written over any of its inputs (for example [a.pdf, b.pdf] ->
  // b.pdf). The publish step would replace that source with the handout, so
  // refuse before doing any work; the queue applies the same check.
  if (composeOutputCollidesWithInput(inputPaths, outputPath)) {
    res["message"] = localizeText(QStringLiteral("输出路径不能与输入文件相同，请选择其他文件名"));
    return res;
  }

  const ComposeOptions options = parseComposeOptions(opts);
  QString err;
  ComposeOptions paperOptions = options;
  if (paperOptions.paperId == QLatin1String("image")) {
    // A grid needs one fixed sheet; "page follows the image" has no meaning here.
    paperOptions.paperId = QStringLiteral("a4");
    paperOptions.customWidthMm = 210.0;
    paperOptions.customHeightMm = 297.0;
  }
  const QPageSize paper = composePageSize(paperOptions, err);
  if (!err.isEmpty()) {
    res["message"] = err;
    return res;
  }

  ScopedConversionAbort abortScope([this]() { return m_shuttingDown.load() || m_abortConversion.load(); });
  const auto cancelled = [&res]() {
    res["message"] = localizeText(QStringLiteral("已取消"));
    return res;
  };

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
    res["message"] = localizeText(QStringLiteral("页边距过大，页面内没有可用空间"));
    return res;
  }

  int rows = options.rows;
  if (rows <= 0) {
    // Rows left empty: keep the cells roughly square on this sheet.
    rows = qBound(1, qRound(cols * content.height() / content.width()), 12);
  }
  const double cellW = (content.width() - gapPt * (cols - 1)) / cols;
  const double cellH = (content.height() - gapPt * (rows - 1)) / rows;
  const double captionPt = options.labels == QLatin1String("none") ? 0.0 : 11.0;
  const QSizeF cellBox(cellW, cellH - captionPt);
  if (cellBox.width() < 12.0 || cellBox.height() < 12.0) {
    res["message"] = localizeText(QStringLiteral("每页格子过多，格子内没有可用空间"));
    return res;
  }

  QString pdftoppmPath;
  {
    QMutexLocker locker(&m_engineMutex);
    pdftoppmPath = m_pdftoppmPath;
  }

  // ---- build the cell list (documents become PDF page sources) -------------
  QTemporaryDir tmpDir;
  if (!tmpDir.isValid()) {
    res["message"] = localizeText(QStringLiteral("无法创建临时目录"));
    return res;
  }
  std::vector<std::unique_ptr<ComposePdfSource>> sources;
  QList<HandoutCell> cells;
  QStringList traceLog;

  for (int i = 0; i < inputPaths.size(); ++i) {
    if (isConversionAborted())
      return cancelled();
    const QString &path = inputPaths.at(i);
    const QFileInfo info(path);
    if (!info.isFile()) {
      res["message"] = localizeText(QStringLiteral("输入文件不存在: %1")).arg(path);
      return res;
    }
    const QString ext = info.suffix().toLower();
    const int rotation = composeRotationForInput(options, i);
    const QString stem = info.completeBaseName();

    bool treatAsImage = isComposeImageExt(ext);
    QString pdfPath = path;
    if (!treatAsImage && ext != QLatin1String("pdf")) {
      // Anything else goes through the normal conversion chain first; a file Qt
      // can decode as a bitmap (unknown extension) falls back to the image path.
      const QString tmpPdf = QDir(tmpDir.path()).filePath(QStringLiteral("src_%1.pdf").arg(i));
      const QVariantMap conv = convertDocument(path, tmpPdf, {});
      if (conv.value(QStringLiteral("ok")).toBool()) {
        pdfPath = tmpPdf;
        const QString engine = conv.value(QStringLiteral("engine")).toString();
        traceLog << QStringLiteral("[%1] %2 → PDF").arg(engine.isEmpty() ? QStringLiteral("Document") : engine, stem);
      } else {
        QImage probe;
        QString probeErr;
        if (decodeComposeImage(path, probe, probeErr)) {
          treatAsImage = true;
        } else {
          res["message"] = localizeText(QStringLiteral("%1: %2")).arg(info.fileName(),
                                                                     conv.value(QStringLiteral("message")).toString());
          return res;
        }
      }
    }

    if (treatAsImage) {
      HandoutCell cell;
      cell.imagePath = path;
      cell.rotation = rotation;
      cell.label = stem;
      cells.append(cell);
      continue;
    }

    auto source = std::make_unique<ComposePdfSource>();
    QString openErr;
    if (!source->open(pdfPath, pdftoppmPath, openErr)) {
      res["message"] = localizeText(QStringLiteral("%1: %2")).arg(info.fileName(), openErr);
      return res;
    }
    const int pageCount = source->pageCount();
    if (pageCount <= 0) {
      res["message"] = localizeText(QStringLiteral("%1: 没有可排版的页面")).arg(info.fileName());
      return res;
    }
    const int sourceId = static_cast<int>(sources.size());
    sources.push_back(std::move(source));
    for (int p = 0; p < pageCount; ++p) {
      HandoutCell cell;
      cell.sourceId = sourceId;
      cell.page = p;
      cell.rotation = rotation;
      cell.label = pageCount > 1 ? QStringLiteral("%1 · %2").arg(stem).arg(p + 1) : stem;
      cells.append(cell);
    }
    if (cells.size() > kComposeMaxCells) {
      res["message"] = localizeText(QStringLiteral("页面总数超出上限（%1 页），请拆分后导出")).arg(cells.size());
      return res;
    }
  }

  if (cells.isEmpty()) {
    res["message"] = localizeText(QStringLiteral("没有可排版的页面"));
    return res;
  }
  if (cells.size() > kComposeMaxCells) {
    res["message"] = localizeText(QStringLiteral("页面总数超出上限（%1 页），请拆分后导出")).arg(cells.size());
    return res;
  }

  // ---- render the sheets ---------------------------------------------------
  const int perSheet = cols * rows;
  const int sheetCount = (cells.size() + perSheet - 1) / perSheet;
  const QString workPath = stagingPathForOutput(outputPath);
  StagingGuard staging{workPath};
  ComposePdfWriter writer;
  writer.setPath(workPath);
  writer.setTitle(options.headerText.isEmpty() ? QFileInfo(outputPath).completeBaseName() : options.headerText);

  const double renderDpi = options.maxDpi > 0.0 ? qMin(options.dpi, options.maxDpi) : options.dpi;
  for (int sheet = 0; sheet < sheetCount; ++sheet) {
    if (isConversionAborted())
      return cancelled();
    if (!writer.startPage(paper, landscape, err)) {
      res["message"] = err;
      return res;
    }
    QPainter *painter = writer.painter();

    for (int k = 0; k < perSheet; ++k) {
      const int index = sheet * perSheet + k;
      if (index >= cells.size())
        break;
      // Cancelling a one-sheet handout used to wait for the whole sheet (up to
      // cols x rows full-size decodes). Check between cells so abort lands
      // within roughly one cell instead of after ~1.5 s of CPU burn.
      if (isConversionAborted())
        return cancelled();
      const HandoutCell &cell = cells.at(index);
      const int col = (options.order == QLatin1String("column")) ? (k / rows) : (k % cols);
      const int row = (options.order == QLatin1String("column")) ? (k % rows) : (k / cols);
      const QRectF cellRect(content.left() + col * (cellW + gapPt), content.top() + row * (cellH + gapPt), cellW,
                            cellH);
      const QRectF box(cellRect.left(), cellRect.top(), cellBox.width(), cellBox.height());

      QImage img;
      QSizeF naturalPt;
      if (cell.sourceId < 0) {
        QString decodeErr;
        if (!decodeComposeImage(cell.imagePath, img, decodeErr)) {
          res["message"] =
              localizeText(QStringLiteral("%1: %2")).arg(QFileInfo(cell.imagePath).fileName(), decodeErr);
          return res;
        }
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

      // Render / downscale to the pixels the cell can actually show, then apply
      // the rotation once (rotating first would need a second full-size copy).
      QSize placedPx = composePlacedPixels(target.size(), renderDpi);
      if (turn % 180 != 0)
        placedPx.transpose();
      if (cell.sourceId < 0) {
        img = composeDownscale(img, placedPx);
      } else {
        img = sources.at(static_cast<size_t>(cell.sourceId))->renderPage(cell.page, placedPx, err);
        if (img.isNull()) {
          res["message"] = err.isEmpty() ? localizeText(QStringLiteral("PDF 第 %1 页渲染失败，无法完整导出"))
                                               .arg(cell.page + 1)
                                         : err;
          return res;
        }
      }
      img = composeRotate(img, turn);

      painter->save();
      painter->setClipRect(box);
      painter->drawImage(target, img);
      painter->restore();

      if (options.cellBorder) {
        painter->save();
        painter->setPen(QPen(QColor(170, 170, 170), 0.4));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(cellRect);
        painter->restore();
      }
      if (captionPt > 0.0) {
        const QString caption =
            options.labels == QLatin1String("index") ? QString::number(index + 1) : cell.label;
        composeDrawBandText(painter, QRectF(cellRect.left(), box.bottom(), cellW, captionPt), caption, 7.0,
                            QColor(110, 110, 110));
      }
    }

    if (!options.headerText.isEmpty())
      composeDrawBandText(painter, QRectF(content.left(), marginPt, content.width(), headerPt), options.headerText,
                          10.0, QColor(60, 60, 60));
    if (options.pageNumbers)
      composeDrawBandText(painter, QRectF(content.left(), content.bottom(), content.width(), footerPt),
                          QStringLiteral("%1 / %2").arg(sheet + 1).arg(sheetCount), 8.0, QColor(110, 110, 110));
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
  res["engine"] = QStringLiteral("Matrix Handout");
  res["message"] = localizeText(QStringLiteral("已生成讲义 · 共 %1 页（每页 %2×%3）"))
                       .arg(sheetCount)
                       .arg(cols)
                       .arg(rows);
  traceLog << localizeText(QStringLiteral("[矩阵讲义] %1 个文件 → %2 格 → %3 页"))
                  .arg(inputPaths.size())
                  .arg(cells.size())
                  .arg(sheetCount);
  res["log"] = traceLog.join(QLatin1Char('\n'));
  return res;
}

} // namespace FFChan
