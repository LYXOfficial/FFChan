#include "services/CodeShotService.h"
#include "services/codeshot/CodeShotInternal.h"

#include "core/Sysfetch.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QStringList>

#include <utility>

namespace FFChan {

using namespace codeshot;

CodeShotService::CodeShotService(QObject *parent) : QObject(parent) {}

QVariantList CodeShotService::languages() const {
  QVariantList list;
  for (const LangDef &lang : allLanguages()) {
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), lang.id);
    entry.insert(QStringLiteral("name"), lang.name);
    list.append(entry);
  }
  return list;
}

QVariantList CodeShotService::themes() const {
  QVariantList list;
  for (const Theme &theme : allThemes()) {
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), theme.id);
    entry.insert(QStringLiteral("name"), theme.name);
    entry.insert(QStringLiteral("dark"), theme.dark);
    entry.insert(QStringLiteral("background"), theme.background);
    entry.insert(QStringLiteral("foreground"), theme.foreground);
    entry.insert(QStringLiteral("comment"), theme.comment);
    entry.insert(QStringLiteral("keyword"), theme.keyword);
    entry.insert(QStringLiteral("string"), theme.string);
    entry.insert(QStringLiteral("number"), theme.number);
    entry.insert(QStringLiteral("function"), theme.function);
    entry.insert(QStringLiteral("type"), theme.type);
    entry.insert(QStringLiteral("accent"), theme.accent);
    list.append(entry);
  }
  return list;
}

QVariantList CodeShotService::frames() const {
  QVariantList list;
  const QVector<QPair<QString, QString>> frames = {
      {QStringLiteral("plain"), QStringLiteral("Plain")},
      {QStringLiteral("rounded"), QStringLiteral("Rounded")},
      {QStringLiteral("window"), QStringLiteral("Window")},
  };
  for (const auto &frame : frames) {
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), frame.first);
    entry.insert(QStringLiteral("name"), frame.second);
    list.append(entry);
  }
  return list;
}

QStringList CodeShotService::fontFamilies() const {
  QStringList families = QFontDatabase::families();
  const QString preferred = pickDefaultFontFamily();
  if (!preferred.isEmpty() && !families.contains(preferred)) {
    families.prepend(preferred);
  }
  return families;
}

QStringList CodeShotService::recommendedFonts(const QString &category) const {
  return codeshot::recommendedFonts(category);
}

QString CodeShotService::defaultFontFamily() const { return pickDefaultFontFamily(); }

QString CodeShotService::fallbackFontFor(const QString &fontFamily, const QString &sampleText) const {
  const QString family = fontFamily.trimmed().isEmpty() ? pickDefaultFontFamily() : fontFamily.trimmed();
  return pickFallbackFontFamily(family, sampleText);
}

QString CodeShotService::resolvedFallbackFont(const QString &fontFamily, const QString &setting,
                                              const QString &sampleText) const {
  QString mode = setting.trimmed();
  if (mode == QLatin1String("none"))
    return QString();
  if (!mode.isEmpty())
    return mode;
  return fallbackFontFor(fontFamily, sampleText);
}

void CodeShotService::updatePreview(const QVariantMap &options) {
  QSize logical;
  QSize natural;
  QString warning;
  QStringList warningCodes;
  int pageCount = 1;
  const QImage preview =
      renderWithPreviewLimit(options, kMaxPreviewDimension, &logical, &natural, &warning, &warningCodes, &pageCount);
  if (preview.isNull())
    return;

  m_outputWidth = logical.width();
  m_outputHeight = logical.height();
  m_naturalWidth = natural.width();
  m_naturalHeight = natural.height();
  m_pageCount = qMax(1, pageCount);
  m_preview = preview;
  m_previewWarning = std::move(warning);
  m_previewWarningCodes = std::move(warningCodes);
  ++m_previewRevision;
  emit previewChanged();
}

QVariantList CodeShotService::exportImages(const QVariantMap &options, const QString &path) {
  QVariantList written;
  QString target = path.trimmed();
  if (target.isEmpty()) {
    setStatus(QStringLiteral("No output path was selected."));
    return written;
  }
  if (QFileInfo(target).suffix().isEmpty())
    target += QStringLiteral(".png");

  const LayoutPlan plan = buildPlan(options);
  double contentScale = 1.0;
  const QSize canvas = logicalCanvasSize(plan, &contentScale, nullptr, nullptr);
  const PagePlan pages = computePagePlan(plan, canvas, contentScale);

  const QFileInfo info(target);
  const QString suffix = info.suffix().isEmpty() ? QStringLiteral("png") : info.suffix();
  if (pages.pageCount <= 1) {
    const QImage image = paintPlan(plan, canvas, contentScale);
    if (image.isNull()) {
      setStatus(QStringLiteral("The code screenshot could not be rendered."));
      return written;
    }
    if (!image.save(target)) {
      setStatus(QStringLiteral("Cannot write %1").arg(QDir::toNativeSeparators(target)));
      return written;
    }
    written.append(target);
    setStatus(QString());
    return written;
  }

  // Multi-page export: every page is rendered as its own card (frame, padding,
  // rounded corners); only the first one carries the window title bar. Page stems
  // come from the shared output/index-regex rule, e.g. "name_1.png".
  const Sysfetch sysfetch;
  for (int page = 0; page < pages.pageCount; ++page) {
    const QString stem = sysfetch.formatIndexedStem(info.completeBaseName(), page + 1);
    const QString pagePath = QDir(info.absolutePath()).filePath(stem + QLatin1Char('.') + suffix);
    const QImage pageImage = renderCodePage(plan, pages.slices.value(page), pages, contentScale, page == 0);
    if (pageImage.isNull() || !pageImage.save(pagePath)) {
      setStatus(QStringLiteral("Cannot write %1").arg(QDir::toNativeSeparators(pagePath)));
      return QVariantList();
    }
    written.append(pagePath);
  }
  setStatus(QString());
  return written;
}

bool CodeShotService::exportImage(const QVariantMap &options, const QString &path) {
  return !exportImages(options, path).isEmpty();
}

QVariantMap CodeShotService::layoutMetrics(const QVariantMap &options) const {
  const LayoutPlan plan = buildPlan(options);
  double contentScale = 1.0;
  const QSize canvas = logicalCanvasSize(plan, &contentScale, nullptr, nullptr);
  const PagePlan pages = computePagePlan(plan, canvas, contentScale);

  QVariantMap metrics;
  metrics.insert(QStringLiteral("logicalLines"), plan.rows.logicalLineCount);
  metrics.insert(QStringLiteral("rows"), plan.rows.rows.size());
  int numberedRows = 0;
  for (const RowLayout &row : plan.rows.rows) {
    if (row.lineNumber > 0)
      ++numberedRows;
  }
  metrics.insert(QStringLiteral("numberedRows"), numberedRows);
  metrics.insert(QStringLiteral("wrapped"), plan.rows.wrapped);
  metrics.insert(QStringLiteral("truncatedLines"), plan.rows.truncatedLines);
  metrics.insert(QStringLiteral("naturalWidth"), plan.baseSize.width());
  metrics.insert(QStringLiteral("naturalHeight"), plan.baseSize.height());
  metrics.insert(QStringLiteral("canvasWidth"), canvas.width());
  metrics.insert(QStringLiteral("canvasHeight"), canvas.height());
  metrics.insert(QStringLiteral("pageCount"), pages.pageCount);
  metrics.insert(QStringLiteral("pageWidth"), pages.pageWidth);
  metrics.insert(QStringLiteral("pageHeight"), pages.pageHeights.value(0, canvas.height()));
  return metrics;
}

bool CodeShotService::copyToClipboard(const QVariantMap &options) {
  const QImage image = renderImage(options);
  if (image.isNull()) {
    setStatus(QStringLiteral("The code screenshot could not be rendered."));
    return false;
  }
  QClipboard *clipboard = QGuiApplication::clipboard();
  if (!clipboard) {
    setStatus(QStringLiteral("The system clipboard is unavailable."));
    return false;
  }
  clipboard->setImage(image);
  setStatus(QString());
  return true;
}

QString CodeShotService::highlightHtml(const QString &code, const QString &languageId, const QString &themeId,
                                       bool highlight, int tabSize) const {
  // The editor overlay is a convenience, not a document viewer. Skip very large
  // files so typing stays responsive; the plain TextArea remains usable.
  if (code.size() > 300000)
    return QString();

  const Theme &theme = themeById(themeId);
  const LangDef &language = languageById(languageId);
  const PreparedText text = prepareText(code, language, qBound(1, tabSize, 12));

  QStringList lines;
  lines.reserve(text.lines.size());
  for (int i = 0; i < text.lines.size(); ++i) {
    const QString &line = text.lines.at(i);
    const QVector<Span> &spans = text.spans.at(i);
    QString html;
    for (const Span &span : spans) {
      const QColor color = highlight ? roleColor(span.role, theme) : theme.foreground;
      html += QStringLiteral("<span style=\"color:%1\">%2</span>")
                  .arg(color.name(), escapeHtml(line.mid(span.start, span.length)));
    }
    lines.append(html);
  }
  return lines.join(QStringLiteral("<br/>"));
}

void CodeShotService::clearStatus() { setStatus(QString()); }

QImage CodeShotService::renderImage(const QVariantMap &options) const {
  return renderWithPreviewLimit(options, 0, nullptr, nullptr);
}

QImage CodeShotPreviewProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
  Q_UNUSED(id);
  if (!m_service)
    return QImage();
  QImage image = m_service->previewImage();
  if (image.isNull())
    return QImage();
  if (requestedSize.isValid() && !requestedSize.isEmpty()) {
    image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  if (size)
    *size = image.size();
  return image;
}

void CodeShotService::setStatus(const QString &message) {
  if (m_lastMessage == message)
    return;
  m_lastMessage = message;
  emit statusChanged();
}

} // namespace FFChan
