#include "services/codeshot/CodeShotInternal.h"

#include <QFontMetricsF>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRectF>
#include <QSize>
#include <QVariantMap>

#include <utility>

namespace FFChan {
namespace codeshot {

QImage paintNatural(const ParsedOptions &options, const Theme &theme, const PreparedText &text) {
  const NaturalLayout layout = computeNaturalLayout(options, text);
  const FontSet &fonts = layout.fonts;
  const QFontMetricsF &metrics = fonts.primaryMetrics;
  const double padding = layout.padding;
  const double titleHeight = layout.titleHeight;
  const double outer = layout.outer;
  const double gutterWidth = layout.gutterWidth;
  const double maxNumberWidth = layout.maxNumberWidth;
  const double spaceWidth = layout.spaceWidth;
  const double lineHeight = layout.lineHeight;
  const int cardWidth = layout.cardWidth;
  const int cardHeight = layout.cardHeight;
  const int imageWidth = layout.imageWidth;
  const int imageHeight = layout.imageHeight;

  QImage image(imageWidth, imageHeight, QImage::Format_ARGB32_Premultiplied);
  image.fill(options.frameId == QStringLiteral("plain") ? theme.background : theme.canvas);

  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const QRectF card(outer, outer, cardWidth, cardHeight);
  const double radius =
      options.frameId == QStringLiteral("plain") ? 0.0 : qMax(6.0, static_cast<double>(options.fontSize) * 0.9);
  QPainterPath cardPath;
  if (radius > 0.0) {
    cardPath.addRoundedRect(card, radius, radius);
  } else {
    cardPath.addRect(card);
  }

  QLinearGradient backgroundGradient(card.topLeft(), card.bottomRight());
  backgroundGradient.setColorAt(0.0, theme.background);
  backgroundGradient.setColorAt(1.0, theme.background2);
  painter.fillPath(cardPath, backgroundGradient);

  if (options.frameId != QStringLiteral("plain")) {
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(theme.border, 1.0));
    painter.drawPath(cardPath);
  }

  if (options.frameId == QStringLiteral("rounded")) {
    painter.save();
    painter.setClipPath(cardPath);
    QLinearGradient accentGradient(card.topLeft(), card.topRight());
    QColor accent = theme.accent;
    accent.setAlpha(theme.dark ? 170 : 140);
    accentGradient.setColorAt(0.0, accent);
    accent.setAlpha(0);
    accentGradient.setColorAt(1.0, accent);
    painter.fillRect(QRectF(card.x(), card.y(), card.width(), qMax(1.5, static_cast<double>(options.fontSize) * 0.10)),
                     accentGradient);
    painter.restore();
  }

  if (options.frameId == QStringLiteral("window") && options.showTitleBar) {
    painter.save();
    painter.setClipPath(cardPath);
    painter.fillRect(QRectF(card.x(), card.y(), card.width(), titleHeight),
                     theme.dark ? QColor(255, 255, 255, 20) : QColor(0, 0, 0, 12));

    const double dotRadius = qMax(3.0, titleHeight * 0.17);
    const double dotY = card.y() + titleHeight / 2.0;
    double dotX = card.x() + qMax(static_cast<double>(options.padding) * 0.8, dotRadius * 2.0);
    const QColor dots[3] = {QColor(QStringLiteral("#ff5f56")), QColor(QStringLiteral("#ffbd2e")),
                            QColor(QStringLiteral("#27c93f"))};
    painter.setPen(Qt::NoPen);
    for (int i = 0; i < 3; ++i) {
      painter.setBrush(dots[i]);
      painter.drawEllipse(QPointF(dotX, dotY), dotRadius, dotRadius);
      dotX += dotRadius * 2.7;
    }

    // Title bar text: horizontally centred on the card (the old code centred it
    // inside the asymmetric area right of the traffic lights, which read as
    // "off-centre") and drawn in the foreground colour blended 15% towards the
    // bar instead of the low-contrast comment colour.
    FontSet titleFonts = fonts;
    const int titlePx = qMax(8, qRound(static_cast<double>(options.fontSize) * 0.78));
    titleFonts.primary.setPixelSize(titlePx);
    titleFonts.primary.setWeight(QFont::DemiBold);
    titleFonts.primaryMetrics = QFontMetricsF(titleFonts.primary);
    if (titleFonts.hasFallback) {
      titleFonts.fallback.setPixelSize(titlePx);
      titleFonts.fallback.setWeight(QFont::DemiBold);
      titleFonts.fallbackMetrics = QFontMetricsF(titleFonts.fallback);
    }
    const double titleLeft = dotX + dotRadius * 1.6;
    const double titleRight = card.right() - qMax(static_cast<double>(options.padding) * 0.6, dotRadius * 2.0);
    const double available = qMax(10.0, titleRight - titleLeft);
    const QString title =
        elideTextWithFallback(titleFonts, options.title.isEmpty() ? QStringLiteral("code") : options.title, available);
    // Centre the title on the card (the old code centred it inside the
    // asymmetric area right of the traffic lights, which pushed it visually to
    // the right). Long titles clamp at the traffic lights and are elided.
    const double titleWidth = advanceText(titleFonts, title);
    const double titleX =
        qBound(titleLeft, card.center().x() - titleWidth / 2.0, qMax(titleLeft, titleRight - titleWidth));
    // Vertical centre using the tight glyph box instead of the full font box,
    // which otherwise leaves the text a couple of pixels below the dots. CJK
    // titles are measured with the fallback metrics they are painted with.
    const QFontMetricsF &titleVMetrics =
        textNeedsFallback(titleFonts, title) ? titleFonts.fallbackMetrics : titleFonts.primaryMetrics;
    const QRectF titleBounds = titleVMetrics.boundingRect(title);
    const double titleBaseline = card.y() + titleHeight / 2.0 - (titleBounds.top() + titleBounds.bottom()) / 2.0;
    painter.setPen(blendColor(theme.foreground, theme.background, 0.15));
    drawTextRuns(painter, titleFonts, QPointF(titleX, titleBaseline), title);

    painter.setPen(QPen(theme.border, 1.0));
    painter.drawLine(QPointF(card.x(), card.y() + titleHeight), QPointF(card.right(), card.y() + titleHeight));
    painter.restore();
  }

  const double contentX = card.x() + padding;
  const double contentY = card.y() + titleHeight + padding;
  const double codeX = contentX + gutterWidth;
  const int rowCount = qMax(1, layout.rows.rows.size());
  const double codeHeight = lineHeight * rowCount;

  painter.save();
  painter.setClipPath(cardPath);
  painter.setFont(fonts.primary);

  for (int i = 0; i < layout.rows.rows.size(); ++i) {
    const RowLayout &row = layout.rows.rows.at(i);
    const double baseline = contentY + i * lineHeight + (lineHeight - metrics.height()) / 2.0 + metrics.ascent();

    // Wrapped continuation rows keep the gutter blank so the numbers still
    // match the original source lines.
    if (options.lineNumbers && row.lineNumber > 0) {
      const QString number = QString::number(row.lineNumber);
      const double numberX = contentX + maxNumberWidth - advanceText(fonts, number);
      painter.setPen(theme.lineNumber);
      drawTextRuns(painter, fonts, QPointF(numberX, baseline), number);
    }

    double x = codeX;
    for (const Span &span : row.spans) {
      painter.setPen(options.highlight ? roleColor(span.role, theme) : theme.foreground);
      const QString part = row.text.mid(span.start, span.length);
      drawTextRuns(painter, fonts, QPointF(x, baseline), part);
      x += advanceText(fonts, part);
    }
  }

  if (options.lineNumbers) {
    painter.setPen(QPen(theme.border, 1.0));
    const double separatorX = contentX + maxNumberWidth + spaceWidth * 0.9;
    painter.drawLine(QPointF(separatorX, contentY), QPointF(separatorX, contentY + codeHeight));
  }

  painter.restore();
  painter.end();
  return image;
}

// Renders one paginated page as an independent card. The first page keeps the
// window title bar; later pages keep the frame, background, rounded corners,
// padding and line-number gutter, but start directly with the code.
QImage renderCodePage(const LayoutPlan &plan, const PageSlice &slice, const PagePlan &pages, double contentScale,
                      bool firstPage) {
  ParsedOptions scaled = scaleOptions(plan.options, contentScale);
  scaled.showTitleBar = firstPage;
  scaled.forcedContentWidth = pages.forcedContentWidth;
  scaled.forcedLineNumberCount = pages.forcedLineNumberCount;
  scaled.lineNumberOffset = slice.firstLine;

  PreparedText pageText;
  const int count = qMax(0, slice.lastLine - slice.firstLine);
  pageText.lines = plan.text.lines.mid(slice.firstLine, count);
  pageText.spans = plan.text.spans.mid(slice.firstLine, count);
  if (pageText.lines.isEmpty()) {
    pageText.lines.append(QString());
    pageText.spans.append(QVector<Span>());
  }

  QImage image = paintNatural(scaled, plan.theme, pageText);
  if (image.isNull())
    return QImage();
  if (pages.pageWidth > 0 && image.width() != pages.pageWidth) {
    const int height = qMax(1, qRound(static_cast<double>(image.height()) * pages.pageWidth / image.width()));
    image = image.scaled(pages.pageWidth, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  }
  return image;
}

QImage paintPlan(const LayoutPlan &plan, const QSize &canvasSize, double contentScale) {
  const ParsedOptions scaled = scaleOptions(plan.options, contentScale);

  const QImage content = paintNatural(scaled, plan.theme, plan.text);
  if (content.isNull())
    return QImage();

  QImage output(canvasSize, QImage::Format_ARGB32_Premultiplied);
  output.fill(plan.options.frameId == QStringLiteral("plain") ? plan.theme.background : plan.theme.canvas);

  QPainter painter(&output);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const double fit = qMin(1.0, qMin(static_cast<double>(canvasSize.width()) / qMax(1, content.width()),
                                    static_cast<double>(canvasSize.height()) / qMax(1, content.height())));
  const double targetWidth = content.width() * fit;
  const double targetHeight = content.height() * fit;
  const QRectF target((canvasSize.width() - targetWidth) / 2.0, (canvasSize.height() - targetHeight) / 2.0, targetWidth,
                      targetHeight);
  painter.drawImage(target, content);
  painter.end();
  return output;
}

QImage renderWithPreviewLimit(const QVariantMap &options, int maxDimension, QSize *logicalOut, QSize *naturalOut,
                              QString *warningOut, QStringList *warningCodesOut, int *pageCountOut) {
  const LayoutPlan plan = buildPlan(options);
  if (naturalOut)
    *naturalOut = plan.baseSize;
  double contentScale = 1.0;
  QString warning;
  QStringList warningCodes;
  const QSize canvas = logicalCanvasSize(plan, &contentScale, &warning, &warningCodes);
  const PagePlan pages = computePagePlan(plan, canvas, contentScale);

  // A paginated shot previews its first page (the UI shows the page count).
  if (logicalOut) {
    *logicalOut = pages.pageCount > 1 ? QSize(pages.pageWidth, pages.pageHeights.value(0, canvas.height())) : canvas;
  }
  if (pageCountOut)
    *pageCountOut = pages.pageCount;
  if (warningOut)
    *warningOut = std::move(warning);
  if (warningCodesOut)
    *warningCodesOut = std::move(warningCodes);

  // Copy / full-resolution render keeps the whole long image; only the preview
  // (maxDimension > 0) is reduced to the first page and reports the page count.
  if (maxDimension <= 0)
    return paintPlan(plan, canvas, contentScale);

  if (pages.pageCount > 1) {
    QImage pageImage = renderCodePage(plan, pages.slices.first(), pages, contentScale, true);
    if (pageImage.isNull())
      return QImage();
    const int longest = qMax(pageImage.width(), pageImage.height());
    if (longest > maxDimension)
      pageImage = pageImage.scaled(maxDimension, maxDimension, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return pageImage;
  }

  const int longest = qMax(canvas.width(), canvas.height());
  double previewScale = 1.0;
  QSize previewCanvas = canvas;
  if (longest > maxDimension) {
    previewScale = static_cast<double>(maxDimension) / longest;
    previewCanvas =
        QSize(qMax(1, qRound(canvas.width() * previewScale)), qMax(1, qRound(canvas.height() * previewScale)));
  }
  return paintPlan(plan, previewCanvas, contentScale * previewScale);
}

} // namespace codeshot
} // namespace FFChan
