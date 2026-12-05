#include "services/codeshot/CodeShotInternal.h"

#include <QSize>
#include <QVariantMap>
#include <QtMath>

#include <cmath>

namespace FFChan {
namespace codeshot {

ParsedOptions parseOptions(const QVariantMap &options) {
  ParsedOptions parsed;
  parsed.code = options.value(QStringLiteral("code")).toString();
  parsed.languageId = options.value(QStringLiteral("language"), QStringLiteral("cpp")).toString();
  parsed.themeId = options.value(QStringLiteral("theme"), QStringLiteral("one-dark")).toString();
  parsed.frameId = options.value(QStringLiteral("frame"), QStringLiteral("window")).toString();
  parsed.fontFamily = options.value(QStringLiteral("fontFamily")).toString().trimmed();
  parsed.fallbackFontFamily = options.value(QStringLiteral("fallbackFontFamily")).toString().trimmed();
  parsed.title = options.value(QStringLiteral("title")).toString();
  parsed.fontSize = qBound(8, options.value(QStringLiteral("fontSize"), 15).toInt(), 64);
  parsed.padding = qBound(8, options.value(QStringLiteral("padding"), 28).toInt(), 120);
  parsed.tabSize = qBound(1, options.value(QStringLiteral("tabSize"), 4).toInt(), 12);
  parsed.requestedWidth = qMax(0, options.value(QStringLiteral("width"), 0).toInt());
  parsed.requestedHeight = qMax(0, options.value(QStringLiteral("height"), 0).toInt());
  parsed.width = qMin(parsed.requestedWidth, kMaxCanvasDimension);
  parsed.height = qMin(parsed.requestedHeight, kMaxCanvasDimension);
  parsed.widthClamped = parsed.requestedWidth > kMaxCanvasDimension;
  parsed.heightClamped = parsed.requestedHeight > kMaxCanvasDimension;
  parsed.lineNumbers = options.value(QStringLiteral("lineNumbers"), true).toBool();
  parsed.highlight = options.value(QStringLiteral("highlight"), true).toBool();
  parsed.pageMode = options.value(QStringLiteral("pageMode"), QStringLiteral("off")).toString();
  if (parsed.pageMode != QStringLiteral("off") && parsed.pageMode != QStringLiteral("height") &&
      parsed.pageMode != QStringLiteral("lines")) {
    parsed.pageMode = QStringLiteral("off");
  }
  parsed.pageHeight =
      qBound(200, options.value(QStringLiteral("pageHeight"), kDefaultPageHeight).toInt(), kMaxCanvasDimension);
  parsed.pageLines = qBound(1, options.value(QStringLiteral("pageLines"), kDefaultPageLines).toInt(), 10000);
  parsed.wrapMode =
      options.value(QStringLiteral("wrapMode"), QStringLiteral("wrap")).toString() == QStringLiteral("nowrap")
          ? QStringLiteral("nowrap")
          : QStringLiteral("wrap");
  parsed.maxLineWidthPx =
      qBound(kMinMaxLineWidth, options.value(QStringLiteral("maxLineWidthPx"), kDefaultMaxLineWidth).toInt(),
             kMaxCanvasDimension);

  if (parsed.fontFamily.isEmpty())
    parsed.fontFamily = QString();
  if (parsed.frameId != QStringLiteral("plain") && parsed.frameId != QStringLiteral("rounded") &&
      parsed.frameId != QStringLiteral("window")) {
    parsed.frameId = QStringLiteral("window");
  }
  return parsed;
}

double measureLine(const QString &line, const QVector<Span> &spans, const FontSet &fonts) {
  double width = 0.0;
  for (const Span &span : spans) {
    width += advanceText(fonts, line.mid(span.start, span.length));
  }
  return width;
}

namespace {

QVector<Span> sliceSpans(const QVector<Span> &spans, int start, int end) {
  QVector<Span> out;
  if (start < 0)
    start = 0;
  for (const Span &span : spans) {
    const int spanStart = span.start;
    const int spanEnd = span.start + span.length;
    if (spanEnd <= start || spanStart >= end)
      continue;
    const int from = qMax(spanStart, start);
    const int to = qMin(spanEnd, end);
    appendSpan(out, from - start, to - from, span.role);
  }
  return out;
}

void appendRow(LayoutRows &layout, const QString &line, const QVector<Span> &spans, int start, int length,
               int lineNumber) {
  RowLayout row;
  row.text = line.mid(start, length);
  row.spans = sliceSpans(spans, start, start + length);
  row.lineNumber = lineNumber;
  layout.rows.append(row);
}

} // namespace

// Splits each logical line into visual rows for the current wrap/truncate mode.
LayoutRows layoutRows(const PreparedText &prepared, const ParsedOptions &options, const FontSet &fonts) {
  LayoutRows layout;
  const int logicalLines = qMax(1, prepared.lines.size());
  layout.logicalLineCount = logicalLines;
  layout.firstRowByLine.resize(logicalLines);
  const double limit = qMax(1.0, static_cast<double>(options.maxLineWidthPx));
  const QString ellipsis = QString(QChar(0x2026));
  const double ellipsisWidth = advanceText(fonts, ellipsis);

  for (int lineIndex = 0; lineIndex < prepared.lines.size(); ++lineIndex) {
    const QString &line = prepared.lines.at(lineIndex);
    const QVector<Span> &spans = prepared.spans.at(lineIndex);
    layout.firstRowByLine[lineIndex] = layout.rows.size();
    const int lineNumber = lineIndex + 1 + options.lineNumberOffset;
    const double width = measureLine(line, spans, fonts);

    if (options.wrapMode == QStringLiteral("nowrap") && width > limit) {
      int low = 0;
      int high = line.size();
      int keep = 0;
      while (low <= high) {
        const int mid = (low + high) / 2;
        if (advanceText(fonts, line.left(mid)) + ellipsisWidth <= limit) {
          keep = mid;
          low = mid + 1;
        } else {
          high = mid - 1;
        }
      }
      // Never split a surrogate pair.
      if (keep > 0 && keep < line.size() && line.at(keep - 1).isHighSurrogate() && line.at(keep).isLowSurrogate())
        --keep;
      if (keep < line.size()) {
        RowLayout row;
        row.text = line.left(keep) + ellipsis;
        row.spans = sliceSpans(spans, 0, keep);
        appendSpan(row.spans, keep, 1, Role::Text);
        row.lineNumber = lineNumber;
        layout.rows.append(row);
        ++layout.truncatedLines;
        continue;
      }
    }

    if (options.wrapMode != QStringLiteral("nowrap") && width > limit) {
      layout.wrapped = true;
      int start = 0;
      bool firstRow = true;
      while (start < line.size()) {
        if (advanceText(fonts, line.mid(start)) <= limit) {
          appendRow(layout, line, spans, start, line.size() - start, firstRow ? lineNumber : 0);
          break;
        }
        int low = 1;
        int high = line.size() - start;
        int best = 1;
        while (low <= high) {
          const int mid = (low + high) / 2;
          if (advanceText(fonts, line.mid(start, mid)) <= limit) {
            best = mid;
            low = mid + 1;
          } else {
            high = mid - 1;
          }
        }
        int end = start + best;
        if (end < line.size()) {
          int breakAt = -1;
          for (int k = end - 1; k > start; --k) {
            if (line.at(k).isSpace()) {
              breakAt = k;
              break;
            }
          }
          if (breakAt > start)
            end = breakAt + 1;
          if (end < line.size() && line.at(end - 1).isHighSurrogate() && line.at(end).isLowSurrogate())
            ++end;
        }
        appendRow(layout, line, spans, start, end - start, firstRow ? lineNumber : 0);
        start = end;
        firstRow = false;
      }
      continue;
    }

    appendRow(layout, line, spans, 0, line.size(), lineNumber);
  }
  return layout;
}

NaturalLayout computeNaturalLayout(const ParsedOptions &options, const PreparedText &prepared) {
  NaturalLayout layout;
  layout.fonts = makeFontSet(options, prepared.lines.join(QLatin1Char('\n')));
  const QFontMetricsF &metrics = layout.fonts.primaryMetrics;
  layout.padding = options.padding;
  layout.spaceWidth = qMax(1.0, advanceText(layout.fonts, QStringLiteral(" ")));
  // Reserve room for the fallback font only when the text actually uses it and
  // it is taller than the primary one, otherwise Chinese/Japanese lines can
  // clip their descenders while pure-ASCII shots keep their original height.
  bool usesFallbackGlyphs = false;
  if (layout.fonts.hasFallback) {
    for (const QString &line : prepared.lines) {
      if (textNeedsFallback(layout.fonts, line)) {
        usesFallbackGlyphs = true;
        break;
      }
    }
  }
  const double fontHeight =
      usesFallbackGlyphs ? qMax(metrics.height(), layout.fonts.fallbackMetrics.height()) : metrics.height();
  layout.lineHeight = qMax(1.0, fontHeight * 1.38);
  layout.rows = layoutRows(prepared, options, layout.fonts);
  for (const RowLayout &row : layout.rows.rows)
    layout.maxLineWidth = qMax(layout.maxLineWidth, measureLine(row.text, row.spans, layout.fonts));
  // Pagination renders every page with the full document's content width and
  // line-number gutter, otherwise each page card would be a different size.
  layout.maxLineWidth = qMax(layout.maxLineWidth, options.forcedContentWidth);

  const int logicalLines = qMax(1, layout.rows.logicalLineCount);
  const int visualRows = qMax(1, layout.rows.rows.size());
  const int numberCount = qMax(logicalLines + options.lineNumberOffset, options.forcedLineNumberCount);
  layout.maxNumberWidth = options.lineNumbers ? advanceText(layout.fonts, QString::number(numberCount)) : 0.0;
  layout.gutterWidth = options.lineNumbers ? layout.maxNumberWidth + 2.0 * layout.spaceWidth : 0.0;
  layout.titleHeight = (options.frameId == QStringLiteral("window") && options.showTitleBar)
                           ? qMax(32.0, static_cast<double>(options.fontSize) * 2.25)
                           : 0.0;
  layout.outer =
      options.frameId == QStringLiteral("plain") ? 0.0 : qMax(12.0, static_cast<double>(options.padding) * 0.5);
  layout.cardWidth = qMax(1, qCeil(2.0 * options.padding + layout.gutterWidth + layout.maxLineWidth));
  layout.cardHeight = qMax(1, qCeil(2.0 * options.padding + layout.titleHeight + layout.lineHeight * visualRows));
  layout.imageWidth = qMax(1, qCeil(layout.cardWidth + 2.0 * layout.outer));
  layout.imageHeight = qMax(1, qCeil(layout.cardHeight + 2.0 * layout.outer));
  return layout;
}

// Wraps/truncation depend only on the font size; scaling the font and the
// max-line-width by the same factor keeps preview and export rows identical.
ParsedOptions scaleOptions(const ParsedOptions &base, double scale) {
  ParsedOptions scaled = base;
  scaled.fontSize = qMax(1, qRound(static_cast<double>(base.fontSize) * scale));
  scaled.padding = qMax(2, qRound(static_cast<double>(base.padding) * scale));
  scaled.maxLineWidthPx = qMax(1, qRound(static_cast<double>(base.maxLineWidthPx) * scale));
  return scaled;
}

LayoutPlan buildPlan(const QVariantMap &rawOptions) {
  LayoutPlan plan;
  plan.options = parseOptions(rawOptions);
  plan.theme = themeById(plan.options.themeId);
  plan.language = languageById(plan.options.languageId);
  plan.text = prepareText(plan.options.code, plan.language, plan.options.tabSize);

  const NaturalLayout natural = computeNaturalLayout(plan.options, plan.text);
  plan.fonts = natural.fonts;
  plan.rows = natural.rows;
  plan.spaceWidth = natural.spaceWidth;
  plan.lineHeight = natural.lineHeight;
  plan.maxLineWidth = natural.maxLineWidth;
  plan.maxNumberWidth = natural.maxNumberWidth;
  plan.gutterWidth = natural.gutterWidth;
  plan.titleHeight = natural.titleHeight;
  plan.outer = natural.outer;
  plan.baseSize = QSize(natural.imageWidth, natural.imageHeight);
  return plan;
}

QSize logicalCanvasSize(const LayoutPlan &plan, double *contentScale, QString *warning, QStringList *warningCodes) {
  const double baseWidth = qMax(1.0, static_cast<double>(plan.baseSize.width()));
  const double baseHeight = qMax(1.0, static_cast<double>(plan.baseSize.height()));
  auto addWarning = [warning, warningCodes](const QString &code, const QString &message) {
    if (message.isEmpty())
      return;
    if (warning) {
      if (!warning->isEmpty())
        *warning += QLatin1Char(' ');
      *warning += message;
    }
    if (warningCodes && !warningCodes->contains(code))
      warningCodes->append(code);
  };

  // Paginated shots are exported page by page, so the full document height must
  // not shrink the font (that was what made long paginated shots tiny). Only the
  // requested width drives the content scale.
  if (plan.options.pageMode != QStringLiteral("off")) {
    double scale = 1.0;
    if (plan.options.width > 0)
      scale = static_cast<double>(plan.options.width) / baseWidth;
    scale = qMax(0.005, qMin(scale, static_cast<double>(kMaxCanvasDimension) / baseWidth));
    const int canvasWidth = qMax(1, qRound(baseWidth * scale));
    const int canvasHeight = qBound(1, qRound(baseHeight * scale), 1000000);
    if (contentScale)
      *contentScale = scale;
    return QSize(canvasWidth, canvasHeight);
  }

  const bool explicitWidth = plan.options.width > 0;
  const bool explicitHeight = plan.options.height > 0;
  const double maxScale = qMax(0.005, qMin(static_cast<double>(kMaxCanvasDimension) / baseWidth,
                                           static_cast<double>(kMaxCanvasDimension) / baseHeight));
  double scale = 1.0;
  int canvasWidth = 1;
  int canvasHeight = 1;

  if (!explicitWidth && !explicitHeight) {
    // Automatic canvas. Shrinking a long file until it fits 5120 px used to
    // collapse the code font to ~1 px (e.g. 3200 lines -> 23x5120). Keep the
    // content at a readable minimum instead and let the canvas grow, then clamp
    // the absolute long edge / pixel budget below.
    const double minReadableScale =
        qMin(1.0, static_cast<double>(kMinReadableFontPx) / qMax(1.0, static_cast<double>(plan.options.fontSize)));
    scale = qMin(1.0, qMax(maxScale, minReadableScale));
    if (scale > maxScale + 0.0001) {
      addWarning(QStringLiteral("autoCanvasExpanded"),
                 QStringLiteral("代码较长：自动画布已保持可读字号，画布超过 5120 px。"));
    }
    canvasWidth = qMax(1, qRound(baseWidth * scale));
    canvasHeight = qMax(1, qRound(baseHeight * scale));

    const int longest = qMax(canvasWidth, canvasHeight);
    if (longest > kMaxAutoCanvasLongEdge) {
      const double factor = static_cast<double>(kMaxAutoCanvasLongEdge) / longest;
      scale *= factor;
      canvasWidth = qMax(1, static_cast<int>(canvasWidth * factor));
      canvasHeight = qMax(1, static_cast<int>(canvasHeight * factor));
      addWarning(QStringLiteral("longEdgeClamped"),
                 QStringLiteral("内容过长：画布长边已限制为 %1 px，文字可能偏小。").arg(kMaxAutoCanvasLongEdge));
    }
  } else {
    // Explicit canvas dimensions stay authoritative (including the documented
    // 5120 px cap), so 6000 is clamped exactly like before; the warning simply
    // reports the clamp back to the UI.
    if (plan.options.width > 0) {
      scale = static_cast<double>(plan.options.width) / baseWidth;
    }
    if (plan.options.height > 0) {
      scale = qMin(scale, static_cast<double>(plan.options.height) / baseHeight);
    }
    scale = qMax(0.005, qMin(scale, maxScale));
    canvasWidth = explicitWidth ? plan.options.width : qMax(1, qRound(baseWidth * scale));
    canvasHeight = explicitHeight ? plan.options.height : qMax(1, qRound(baseHeight * scale));
    canvasWidth = qBound(1, canvasWidth, kMaxCanvasDimension);
    canvasHeight = qBound(1, canvasHeight, kMaxCanvasDimension);
    if (plan.options.widthClamped || plan.options.heightClamped) {
      addWarning(QStringLiteral("singleSideClamped"),
                 QStringLiteral("画布单边上限为 %1 px，已自动收紧。").arg(kMaxCanvasDimension));
    }
  }

  if (static_cast<double>(canvasWidth) * canvasHeight > kMaxCanvasPixels) {
    const double factor =
        std::sqrt(static_cast<double>(kMaxCanvasPixels) / (static_cast<double>(canvasWidth) * canvasHeight));
    canvasWidth = qMax(1, static_cast<int>(canvasWidth * factor));
    canvasHeight = qMax(1, static_cast<int>(canvasHeight * factor));
    scale *= factor;
    addWarning(QStringLiteral("pixelBudgetClamped"),
               QStringLiteral("内容过长：画布已缩小到 %1 万像素上限，文字可能偏小。").arg(kMaxCanvasPixels / 10000));
  }

  if (contentScale)
    *contentScale = scale;
  return QSize(canvasWidth, canvasHeight);
}

} // namespace codeshot
} // namespace FFChan
