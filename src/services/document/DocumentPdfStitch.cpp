#include "core/Localization.h"
#include "services/document/DocumentInternals.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPageSize>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QtMath>

#include <utility>

namespace FFChan {
namespace document {

QString expandPageIndexToken(const QString &replacement, int index) {
  static const QRegularExpression tokenRe(QStringLiteral("\\{n(?::0([0-9]+)d)?\\}"));
  QString out;
  int last = 0;
  QRegularExpressionMatchIterator it = tokenRe.globalMatch(replacement);
  while (it.hasNext()) {
    const QRegularExpressionMatch m = it.next();
    out += replacement.mid(last, m.capturedStart() - last);
    if (m.captured(1).isEmpty()) {
      out += QString::number(index);
    } else {
      const int width = qBound(1, m.captured(1).toInt(), 12);
      out += QString::number(index).rightJustified(width, QLatin1Char('0'));
    }
    last = m.capturedEnd();
  }
  out += replacement.mid(last);
  return out;
}
QString indexedPageStem(const QString &baseStem, int index, const QString &pattern, const QString &replacement) {
  if (pattern.isEmpty() || replacement.isEmpty())
    return QString();
  const QRegularExpression re(pattern);
  if (!re.isValid())
    return QString();
  const int safeIndex = index > 0 ? index : 1;
  QString out = baseStem;
  out.replace(re, expandPageIndexToken(replacement, safeIndex));
  out.remove(QLatin1Char('/'));
  out.remove(QLatin1Char('\\'));
  out = out.trimmed();
  return out;
}
bool saveImageWithFormat(const QImage &img, const QString &outPath, const QString &fmt) {
  const QString low = fmt.toLower();
  if (low == "png" || low == "bmp") {
    return img.save(outPath, low.toUpper().toLatin1().constData());
  }
  if (low == "jpg" || low == "jpeg" || low == "jfif") {
    return img.save(outPath, "JPG", 92);
  }
  if (low == "webp") {
    if (img.save(outPath, "WEBP", 90))
      return true;
    // Fallback to FFmpeg libwebp if Qt WebP plugin isn't installed
    QTemporaryFile tmp(QDir::tempPath() + "/ffchan_docimg_XXXXXX.png");
    if (tmp.open()) {
      const QString tmpName = tmp.fileName();
      tmp.close();
      if (img.save(tmpName, "PNG")) {
        QProcess proc;
        proc.start(resolvedFFmpegPath(),
                   QStringList() << "-y" << "-i" << tmpName << "-c:v" << "libwebp" << "-quality" << "90" << outPath);
        if (proc.waitForStarted(10000) && proc.waitForFinished(15000) && proc.exitCode() == 0 &&
            QFileInfo(outPath).size() > 0) {
          return true;
        }
        QFile::remove(outPath); // never leave a truncated/partial image behind
      }
    }
  }
  return img.save(outPath);
}
namespace {

struct PaperEntry {
  const char *id;
  QPageSize::PageSizeId pageSizeId;
};

bool resolveStitchPaperPortraitPx(const QString &paperId, int dpi, QSize &portraitPxOut, QString &errorOut) {
  errorOut.clear();
  const QString id = paperId.trimmed().toLower();
  if (id.isEmpty() || id == QLatin1String("auto"))
    return false;

  static const PaperEntry kPapers[] = {
      {"a3", QPageSize::A3},     {"a4", QPageSize::A4},         {"a5", QPageSize::A5},
      {"b4", QPageSize::B4},     {"b5", QPageSize::B5},         {"letter", QPageSize::Letter},
      {"legal", QPageSize::Legal},
  };
  QPageSize::PageSizeId found = QPageSize::A4;
  bool matched = false;
  for (const PaperEntry &entry : kPapers) {
    if (id == QLatin1String(entry.id)) {
      found = entry.pageSizeId;
      matched = true;
      break;
    }
  }
  if (!matched) {
    errorOut = localizeText(QStringLiteral("不支持的纸张尺寸: %1")).arg(paperId);
    return false;
  }

  const int safeDpi = qBound(36, dpi, 1200);
  QSize px = QPageSize(found).sizePixels(safeDpi);
  if (px.width() > px.height())
    px.transpose();
  if (px.width() < 16 || px.height() < 16 ||
      static_cast<qint64>(px.width()) * px.height() > kMaxStitchPixels) {
    errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
    return false;
  }
  portraitPxOut = px;
  return true;
}

double evaluateFixedPaperFill(const QList<QImage> &slice, int cols, int rows, const QSize &sheetSize, int margin,
                              int gap) {
  const int contentW = sheetSize.width() - 2 * margin;
  const int contentH = sheetSize.height() - 2 * margin;
  const int availW = contentW - gap * (cols - 1);
  const int availH = contentH - gap * (rows - 1);
  if (availW < cols * 8 || availH < rows * 8)
    return -1.0;

  const int cellW = availW / cols;
  const int cellH = availH / rows;
  const int limit = qMin(slice.size(), cols * rows);
  double areaSum = 0.0;
  for (int i = 0; i < limit; ++i) {
    const QSize fitted = slice.at(i).size().scaled(cellW, cellH, Qt::KeepAspectRatio);
    areaSum += static_cast<double>(fitted.width()) * fitted.height();
  }
  return areaSum / (static_cast<double>(sheetSize.width()) * sheetSize.height());
}

QImage renderFixedPaperSheet(const QList<QImage> &slice, int cols, int rows, const QSize &sheetSize, int margin,
                             int gap) {
  const int contentW = sheetSize.width() - 2 * margin;
  const int contentH = sheetSize.height() - 2 * margin;
  const int cellW = (contentW - gap * (cols - 1)) / cols;
  const int cellH = (contentH - gap * (rows - 1)) / rows;
  const int gridW = cols * cellW + (cols - 1) * gap;
  const int gridH = rows * cellH + (rows - 1) * gap;
  const int startX = margin + (contentW - gridW) / 2;
  const int startY = margin + (contentH - gridH) / 2;

  QImage combined(sheetSize, QImage::Format_RGB32);
  if (combined.isNull())
    return {};
  combined.fill(Qt::white);

  QPainter painter(&combined);
  const int limit = qMin(slice.size(), cols * rows);
  for (int i = 0; i < limit; ++i) {
    const int r = i / cols;
    const int c = i % cols;
    const QImage &src = slice.at(i);
    const QSize targetSz = src.size().scaled(cellW, cellH, Qt::KeepAspectRatio);
    const QImage drawn =
        (src.size() == targetSz) ? src : src.scaled(targetSz, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const int x = startX + c * (cellW + gap) + (cellW - drawn.width()) / 2;
    const int y = startY + r * (cellH + gap) + (cellH - drawn.height()) / 2;
    painter.drawImage(x, y, drawn);
  }
  painter.end();
  return combined;
}

struct AutoRowPlan {
  int startIndex = 0;
  int count = 0;
  int rowHeight = 0;
};

struct AutoSheetPlan {
  QList<AutoRowPlan> rows;
  int totalHeight = 0;
};

double planAutoRowsPaper(const QList<QImage> &pages, int cols, const QSize &sheetSize, int margin, int gap,
                         QList<AutoSheetPlan> &plansOut, int &cellWOut) {
  plansOut.clear();
  const int contentW = sheetSize.width() - 2 * margin;
  const int contentH = sheetSize.height() - 2 * margin;
  const int availW = contentW - gap * (cols - 1);
  if (availW < cols * 8 || contentH < 8)
    return -1.0;

  cellWOut = availW / cols;
  double totalDrawnArea = 0.0;
  AutoSheetPlan currentSheet;

  for (int start = 0; start < pages.size(); start += cols) {
    const int count = qMin(cols, pages.size() - start);
    int rowHeight = 0;
    for (int c = 0; c < count; ++c) {
      const QSize scaled = pages.at(start + c).size().scaled(cellWOut, contentH, Qt::KeepAspectRatio);
      rowHeight = qMax(rowHeight, scaled.height());
      totalDrawnArea += static_cast<double>(scaled.width()) * scaled.height();
    }

    const int nextHeight = currentSheet.rows.isEmpty() ? rowHeight : (currentSheet.totalHeight + gap + rowHeight);
    if (!currentSheet.rows.isEmpty() && nextHeight > contentH) {
      plansOut << currentSheet;
      currentSheet = AutoSheetPlan{};
    }
    currentSheet.rows << AutoRowPlan{start, count, rowHeight};
    currentSheet.totalHeight = (currentSheet.rows.size() == 1) ? rowHeight : (currentSheet.totalHeight + gap + rowHeight);
  }
  if (!currentSheet.rows.isEmpty())
    plansOut << currentSheet;

  if (plansOut.isEmpty())
    return -1.0;
  return totalDrawnArea / (static_cast<double>(plansOut.size()) * sheetSize.width() * sheetSize.height());
}

QImage renderAutoRowsPaperSheet(const QList<QImage> &pages, const AutoSheetPlan &plan, int cols, int cellW,
                                const QSize &sheetSize, int margin, int gap) {
  const int contentW = sheetSize.width() - 2 * margin;
  const int contentH = sheetSize.height() - 2 * margin;
  const int gridW = cols * cellW + (cols - 1) * gap;
  const int startX = margin + (contentW - gridW) / 2;
  int y = margin + qMax(0, (contentH - plan.totalHeight) / 2);

  QImage combined(sheetSize, QImage::Format_RGB32);
  if (combined.isNull())
    return {};
  combined.fill(Qt::white);

  QPainter painter(&combined);
  for (const AutoRowPlan &row : plan.rows) {
    for (int c = 0; c < row.count; ++c) {
      const QImage &src = pages.at(row.startIndex + c);
      const QSize targetSz = src.size().scaled(cellW, contentH, Qt::KeepAspectRatio);
      const QImage drawn =
          (src.size() == targetSz) ? src : src.scaled(targetSz, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
      const int x = startX + c * (cellW + gap) + (cellW - drawn.width()) / 2;
      const int itemY = y + (row.rowHeight - drawn.height()) / 2;
      painter.drawImage(x, itemY, drawn);
    }
    y += row.rowHeight + gap;
  }
  painter.end();
  return combined;
}

QSize chooseFixedSheetSize(const QList<QImage> &slice, int cols, int rows, const QSize &portraitPx, int margin, int gap,
                           const QString &orientation, QString &errorOut) {
  const QSize landscapePx = portraitPx.transposed();
  const QString orient = orientation.trimmed().toLower();
  if (orient == QLatin1String("portrait")) {
    if (evaluateFixedPaperFill(slice, cols, rows, portraitPx, margin, gap) < 0.0) {
      errorOut = localizeText(QStringLiteral("外边距或内间距过大，纸张内没有可用排版空间"));
      return {};
    }
    return portraitPx;
  }
  if (orient == QLatin1String("landscape")) {
    if (evaluateFixedPaperFill(slice, cols, rows, landscapePx, margin, gap) < 0.0) {
      errorOut = localizeText(QStringLiteral("外边距或内间距过大，纸张内没有可用排版空间"));
      return {};
    }
    return landscapePx;
  }

  const double portScore = evaluateFixedPaperFill(slice, cols, rows, portraitPx, margin, gap);
  const double landScore = evaluateFixedPaperFill(slice, cols, rows, landscapePx, margin, gap);
  if (portScore < 0.0 && landScore < 0.0) {
    errorOut = localizeText(QStringLiteral("外边距或内间距过大，纸张内没有可用排版空间"));
    return {};
  }
  if (portScore < 0.0)
    return landscapePx;
  if (landScore < 0.0)
    return portraitPx;
  return (landScore > portScore) ? landscapePx : portraitPx;
}

} // namespace

QString formatIndexedPageOutputPath(const QString &outPath, const QString &imgFormat, int pageIndex,
                                    const QString &pattern, const QString &replacement) {
  const QFileInfo outInfo(outPath);
  const QDir dir = outInfo.dir();
  const QString base = outInfo.completeBaseName();
  const QString ext = imgFormat.toLower();
  QString stem = indexedPageStem(base, pageIndex, pattern, replacement);
  if (stem.isEmpty())
    stem = QStringLiteral("%1_p%2").arg(base).arg(pageIndex, 2, 10, QLatin1Char('0'));
  return dir.filePath(stem + QLatin1Char('.') + ext);
}

bool fitPageOnPaper(const QImage &page, int dpi, const QString &paperId, const QString &orientation, int margin,
                    QImage &outImg, QString &errorOut) {
  QSize portraitPx;
  if (!resolveStitchPaperPortraitPx(paperId, dpi, portraitPx, errorOut)) {
    if (!errorOut.isEmpty())
      return false;
    outImg = page;
    return !outImg.isNull();
  }

  const int safeMargin = qBound(0, margin, 400);
  const QList<QImage> single = {page};
  const QSize sheetSize = chooseFixedSheetSize(single, 1, 1, portraitPx, safeMargin, 0, orientation, errorOut);
  if (!sheetSize.isValid())
    return false;

  outImg = renderFixedPaperSheet(single, 1, 1, sheetSize, safeMargin, 0);
  if (outImg.isNull()) {
    errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
    return false;
  }
  return true;
}

QImage stitchPagesGrid(const QList<QImage> &pages, int cols, int outerMargin, int innerGap) {
  if (pages.isEmpty())
    return {};
  const int safeMargin = qBound(0, outerMargin, 400);
  const int safeGap = qBound(0, innerGap, 400);
  if (pages.size() == 1 && safeMargin == 0)
    return pages.first();

  const int safeCols = qBound(1, cols, pages.size());
  const int rows = (pages.size() + safeCols - 1) / safeCols;

  QList<int> colWidths(safeCols, 0);
  QList<int> rowHeights(rows, 0);
  for (int i = 0; i < pages.size(); ++i) {
    const int r = i / safeCols;
    const int c = i % safeCols;
    colWidths[c] = qMax(colWidths[c], pages[i].width());
    rowHeights[r] = qMax(rowHeights[r], pages[i].height());
  }

  qint64 totalW64 = static_cast<qint64>(safeMargin) * 2 + static_cast<qint64>(safeGap) * (safeCols - 1);
  for (int w : colWidths)
    totalW64 += w;
  qint64 totalH64 = static_cast<qint64>(safeMargin) * 2 + static_cast<qint64>(safeGap) * (rows - 1);
  for (int h : rowHeights)
    totalH64 += h;
  if (totalW64 <= 0 || totalH64 <= 0 || totalW64 > 32768 || totalH64 > 32768 ||
      totalW64 * totalH64 > kMaxStitchPixels) {
    return {};
  }

  const int totalW = static_cast<int>(totalW64);
  const int totalH = static_cast<int>(totalH64);
  QImage combined(totalW, totalH, QImage::Format_RGB32);
  if (combined.isNull())
    return {};
  combined.fill(QColor("#E8ECF4"));
  QPainter painter(&combined);
  int y = safeMargin;
  for (int r = 0; r < rows; ++r) {
    int x = safeMargin;
    for (int c = 0; c < safeCols; ++c) {
      const int idx = r * safeCols + c;
      if (idx < pages.size()) {
        const QImage &p = pages[idx];
        painter.drawImage(x + (colWidths[c] - p.width()) / 2, y + (rowHeights[r] - p.height()) / 2, p);
      }
      x += colWidths[c] + safeGap;
    }
    y += rowHeights[r] + safeGap;
  }
  painter.end();
  return combined;
}

bool exportStitchedImages(const QList<QImage> &pages, const QString &outPath, const QString &imgFormat,
                          const ImageStitchOptions &opts, const QString &pageIndexRegex,
                          const QString &pageIndexReplace, QString &errorOut) {
  if (pages.isEmpty()) {
    errorOut = localizeText(QStringLiteral("无法将 PDF 渲染为图片"));
    return false;
  }

  const int safeMargin = qBound(0, opts.margin, 400);
  const int safeGap = qBound(0, opts.gap, 400);
  const int safeCols = qBound(1, opts.cols, 10);
  const int safeRows = qBound(0, opts.rows, 50);

  QSize portraitPx;
  const bool usePaper = resolveStitchPaperPortraitPx(opts.paperId, opts.dpi, portraitPx, errorOut);
  if (!usePaper && !errorOut.isEmpty())
    return false;

  if (!usePaper) {
    if (pages.size() == 1 && safeMargin == 0) {
      if (!saveImageWithFormat(pages.first(), outPath, imgFormat)) {
        errorOut = localizeText(QStringLiteral("图片写入失败"));
        return false;
      }
      return true;
    }

    const int perSheet = (safeRows > 0) ? (safeCols * safeRows) : pages.size();
    if (pages.size() <= perSheet) {
      const QImage finalImg = stitchPagesGrid(pages, safeCols, safeMargin, safeGap);
      if (finalImg.isNull()) {
        errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
        return false;
      }
      if (!saveImageWithFormat(finalImg, outPath, imgFormat)) {
        errorOut = localizeText(QStringLiteral("图片写入失败"));
        return false;
      }
      return true;
    }

    bool firstSaved = false;
    int sheetIdx = 0;
    for (int start = 0; start < pages.size(); start += perSheet) {
      const QImage sheetImg = stitchPagesGrid(pages.mid(start, perSheet), safeCols, safeMargin, safeGap);
      if (sheetImg.isNull()) {
        errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
        return false;
      }
      const QString sheetPath =
          formatIndexedPageOutputPath(outPath, imgFormat, ++sheetIdx, pageIndexRegex, pageIndexReplace);
      if (saveImageWithFormat(sheetImg, sheetPath, imgFormat))
        firstSaved = true;
    }
    if (!firstSaved) {
      errorOut = localizeText(QStringLiteral("拼图分页保存失败"));
      return false;
    }
    return true;
  }

  // Standard paper alignment (fixed C×R sheets, or auto-row pagination when rows == 0).
  if (safeRows > 0) {
    const int perSheet = safeCols * safeRows;
    const int sheetCount = (pages.size() + perSheet - 1) / perSheet;
    bool firstSaved = false;
    for (int sheetIdx = 0; sheetIdx < sheetCount; ++sheetIdx) {
      const QList<QImage> slice = pages.mid(sheetIdx * perSheet, perSheet);
      const QSize sheetSize =
          chooseFixedSheetSize(slice, safeCols, safeRows, portraitPx, safeMargin, safeGap, opts.orientation, errorOut);
      if (!sheetSize.isValid())
        return false;
      const QImage sheetImg = renderFixedPaperSheet(slice, safeCols, safeRows, sheetSize, safeMargin, safeGap);
      if (sheetImg.isNull()) {
        errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
        return false;
      }
      const QString targetPath =
          (sheetCount == 1)
              ? outPath
              : formatIndexedPageOutputPath(outPath, imgFormat, sheetIdx + 1, pageIndexRegex, pageIndexReplace);
      if (saveImageWithFormat(sheetImg, targetPath, imgFormat))
        firstSaved = true;
    }
    if (!firstSaved) {
      errorOut = localizeText(sheetCount == 1 ? QStringLiteral("图片写入失败") : QStringLiteral("拼图分页保存失败"));
      return false;
    }
    return true;
  }

  const QString orient = opts.orientation.trimmed().toLower();
  const QSize landscapePx = portraitPx.transposed();
  QSize chosenSize;
  QList<AutoSheetPlan> chosenPlans;
  int chosenCellW = 0;

  if (orient == QLatin1String("portrait")) {
    if (planAutoRowsPaper(pages, safeCols, portraitPx, safeMargin, safeGap, chosenPlans, chosenCellW) < 0.0) {
      errorOut = localizeText(QStringLiteral("外边距或内间距过大，纸张内没有可用排版空间"));
      return false;
    }
    chosenSize = portraitPx;
  } else if (orient == QLatin1String("landscape")) {
    if (planAutoRowsPaper(pages, safeCols, landscapePx, safeMargin, safeGap, chosenPlans, chosenCellW) < 0.0) {
      errorOut = localizeText(QStringLiteral("外边距或内间距过大，纸张内没有可用排版空间"));
      return false;
    }
    chosenSize = landscapePx;
  } else {
    QList<AutoSheetPlan> portPlans;
    QList<AutoSheetPlan> landPlans;
    int portCellW = 0;
    int landCellW = 0;
    const double portScore = planAutoRowsPaper(pages, safeCols, portraitPx, safeMargin, safeGap, portPlans, portCellW);
    const double landScore = planAutoRowsPaper(pages, safeCols, landscapePx, safeMargin, safeGap, landPlans, landCellW);
    if (portScore < 0.0 && landScore < 0.0) {
      errorOut = localizeText(QStringLiteral("外边距或内间距过大，纸张内没有可用排版空间"));
      return false;
    }
    if (portScore < 0.0 || (landScore >= 0.0 && landScore > portScore)) {
      chosenSize = landscapePx;
      chosenPlans = std::move(landPlans);
      chosenCellW = landCellW;
    } else {
      chosenSize = portraitPx;
      chosenPlans = std::move(portPlans);
      chosenCellW = portCellW;
    }
  }

  bool firstSaved = false;
  for (int i = 0; i < chosenPlans.size(); ++i) {
    const QImage sheetImg =
        renderAutoRowsPaperSheet(pages, chosenPlans.at(i), safeCols, chosenCellW, chosenSize, safeMargin, safeGap);
    if (sheetImg.isNull()) {
      errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
      return false;
    }
    const QString targetPath =
        (chosenPlans.size() == 1)
            ? outPath
            : formatIndexedPageOutputPath(outPath, imgFormat, i + 1, pageIndexRegex, pageIndexReplace);
    if (saveImageWithFormat(sheetImg, targetPath, imgFormat))
      firstSaved = true;
  }
  if (!firstSaved) {
    errorOut =
        localizeText(chosenPlans.size() == 1 ? QStringLiteral("图片写入失败") : QStringLiteral("拼图分页保存失败"));
    return false;
  }
  return true;
}

} // namespace document
} // namespace FFChan
