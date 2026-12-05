#include "services/codeshot/CodeShotInternal.h"

namespace FFChan {
namespace codeshot {

PagePlan computePagePlan(const LayoutPlan &plan, const QSize &canvas, double contentScale) {
  PagePlan pages;
  pages.pageWidth = qMax(1, canvas.width());
  const int canvasHeight = qMax(1, canvas.height());
  const ParsedOptions &options = plan.options;

  // Geometry of the full document, evaluated with the same scaling used for
  // rendering. Every page reuses its content width and line-number gutter.
  const double pxScale = qMax(1e-6, contentScale);
  const ParsedOptions scaled = scaleOptions(options, pxScale);
  const NaturalLayout full = computeNaturalLayout(scaled, plan.text);
  const int logicalLines = qMax(1, full.rows.logicalLineCount);
  const int totalRows = qMax(1, full.rows.rows.size());
  pages.pageWidth = qMax(1, qRound(full.imageWidth * pxScale));
  pages.forcedContentWidth = full.maxLineWidth;
  pages.forcedLineNumberCount = logicalLines;
  pages.slices = {PageSlice{0, logicalLines}};
  pages.pageHeights = {canvasHeight};

  if (options.pageMode == QStringLiteral("off")) {
    pages.pageCount = 1;
    return pages;
  }

  QVector<int> lineStartRow(logicalLines + 1, totalRows);
  for (int i = 0; i < logicalLines; ++i)
    lineStartRow[i] = qBound(0, full.rows.firstRowByLine.value(i, totalRows - 1), totalRows - 1);
  lineStartRow[logicalLines] = totalRows;
  auto lineRows = [&](int line) { return qMax(1, lineStartRow[line + 1] - lineStartRow[line]); };
  auto pageHeightPx = [&](int firstLine, int lastLine, bool firstPage) {
    int rows = 0;
    for (int line = firstLine; line < lastLine; ++line)
      rows += lineRows(line);
    const double natural =
        2.0 * full.outer + 2.0 * full.padding + (firstPage ? full.titleHeight : 0.0) + rows * full.lineHeight;
    return qMax(1, qRound(natural * pxScale));
  };

  QVector<PageSlice> slices;
  if (options.pageMode == QStringLiteral("height")) {
    // Everything fits in one card: keep the exact previous single-page output.
    if (pageHeightPx(0, logicalLines, true) <= options.pageHeight) {
      pages.pageCount = 1;
      return pages;
    }
    const double maxNatural = options.pageHeight / pxScale;
    int line = 0;
    while (line < logicalLines) {
      const bool firstPage = slices.isEmpty();
      const double fixedHeight = 2.0 * full.outer + 2.0 * full.padding + (firstPage ? full.titleHeight : 0.0);
      int count = 0;
      double contentHeight = 0.0;
      while (line + count < logicalLines) {
        const double rowHeight = lineRows(line + count) * full.lineHeight;
        if (count > 0 && fixedHeight + contentHeight + rowHeight > maxNatural + 0.5)
          break;
        contentHeight += rowHeight;
        ++count;
        if (fixedHeight + contentHeight >= maxNatural)
          break;
      }
      if (count == 0)
        count = 1;
      slices.append(PageSlice{line, line + count});
      line += count;
    }
  } else {
    if (logicalLines <= options.pageLines) {
      pages.pageCount = 1;
      return pages;
    }
    int pageTotal = (logicalLines + options.pageLines - 1) / options.pageLines;
    int linesPerPage = options.pageLines;
    // An orphan last page (only a few lines) looks broken when shared; spread the
    // lines evenly over the same page count instead.
    const int lastPageLines = logicalLines - (pageTotal - 1) * linesPerPage;
    if (lastPageLines * 4 < linesPerPage && pageTotal > 1)
      linesPerPage = qMax(1, (logicalLines + pageTotal - 1) / pageTotal);
    for (int line = 0; line < logicalLines; line += linesPerPage)
      slices.append(PageSlice{line, qMin(logicalLines, line + linesPerPage)});
  }

  if (slices.size() <= 1) {
    pages.pageCount = 1;
    return pages;
  }
  pages.slices = slices;
  pages.pageCount = slices.size();
  pages.pageHeights.clear();
  for (int i = 0; i < slices.size(); ++i)
    pages.pageHeights.append(pageHeightPx(slices.at(i).firstLine, slices.at(i).lastLine, i == 0));
  return pages;
}

} // namespace codeshot
} // namespace FFChan
