#include "services/document/ofd/OfdTextExtractor.h"

#include <QSet>
#include <QtMath>
#include <algorithm>

namespace FFChan {
namespace document {
namespace ofd {

namespace {

struct TextRun {
  double x = 0.0;
  double y = 0.0;
  double fontSize = 3.5;
  QString text;
};

QString joinLineRuns(QList<TextRun> line) {
  std::sort(line.begin(), line.end(), [](const TextRun &a, const TextRun &b) { return a.x < b.x; });
  QString text;
  for (const TextRun &item : std::as_const(line)) {
    if (text.isEmpty()) {
      text = item.text;
      continue;
    }
    const QChar prev = text.back();
    const QChar next = item.text.front();
    const bool latinGap =
        prev.unicode() < 128 && next.unicode() < 128 && prev.isLetterOrNumber() && next.isLetterOrNumber();
    if (latinGap)
      text += QLatin1Char(' ');
    text += item.text;
  }
  return text.trimmed();
}

QString runsToPlainText(QList<TextRun> runs) {
  if (runs.isEmpty())
    return QString();
  std::sort(runs.begin(), runs.end(), [](const TextRun &a, const TextRun &b) {
    if (!qFuzzyCompare(a.y, b.y))
      return a.y < b.y;
    return a.x < b.x;
  });

  QStringList lines;
  QList<TextRun> line;
  for (const TextRun &run : std::as_const(runs)) {
    const double tol = line.isEmpty() ? 2.0 : qBound(1.2, line.first().fontSize * 0.55, 3.0);
    if (!line.isEmpty() && qAbs(run.y - line.first().y) > tol) {
      const QString joined = joinLineRuns(line);
      if (!joined.isEmpty())
        lines << joined;
      line.clear();
    }
    line << run;
  }
  if (!line.isEmpty()) {
    const QString joined = joinLineRuns(line);
    if (!joined.isEmpty())
      lines << joined;
  }
  return lines.join(QLatin1Char('\n'));
}

void collectFromObjectList(const OfdDoc &doc, const QList<OfdObject> &objects, const QTransform &curTransform,
                           QList<TextRun> &runs, bool &sawTextObject, bool &sawTextCode, int depth,
                           QSet<int> &activeComposites) {
  if (depth > 16)
    return;
  for (const OfdObject &obj : objects) {
    if (!obj.visible)
      continue;
    if (obj.kind == OfdObject::Kind::PageBlock) {
      const QTransform next = obj.hasCtm ? (obj.ctm * curTransform) : curTransform;
      collectFromObjectList(doc, obj.children, next, runs, sawTextObject, sawTextCode, depth + 1, activeComposites);
      continue;
    }
    if (obj.kind == OfdObject::Kind::Composite) {
      if (activeComposites.contains(obj.resourceId) || !doc.compositeUnits.contains(obj.resourceId))
        continue;
      QTransform next = curTransform;
      if (obj.boundary.valid)
        next = QTransform::fromTranslate(obj.boundary.x, obj.boundary.y) * next;
      if (obj.hasCtm)
        next = obj.ctm * next;
      activeComposites.insert(obj.resourceId);
      collectFromObjectList(doc, doc.compositeUnits.value(obj.resourceId).objects, next, runs, sawTextObject,
                            sawTextCode, depth + 1, activeComposites);
      activeComposites.remove(obj.resourceId);
      continue;
    }
    if (obj.kind == OfdObject::Kind::Text) {
      sawTextObject = true;
      for (const OfdTextCode &code : obj.textCodes) {
        const QPointF origin = resolveOfdTextCodeOrigin(obj, code, curTransform);
        const QStringList chunks = code.text.split(QLatin1Char('\n'));
        double lineY = origin.y();
        for (const QString &chunk : chunks) {
          const QString trimmed = chunk.trimmed();
          if (!trimmed.isEmpty()) {
            sawTextCode = true;
            TextRun run;
            run.x = origin.x();
            run.y = lineY;
            run.fontSize = obj.fontSize;
            run.text = trimmed;
            runs << run;
          }
          lineY += qMax(1.0, obj.fontSize * 1.2);
        }
      }
    }
  }
}

void collectPageContent(const OfdDoc &doc, const OfdPageContent &page, QList<TextRun> &runs, bool &sawTextObject,
                        bool &sawTextCode) {
  QSet<int> activeComposites;
  auto emitTemplates = [&](OfdZOrder order) {
    for (const OfdTemplateRef &ref : page.templates) {
      if (ref.zOrder != order || !doc.templatePages.contains(ref.templateId))
        continue;
      const OfdPageContent &tpl = doc.templatePages.value(ref.templateId);
      for (const OfdLayer &layer : tpl.layers) {
        collectFromObjectList(doc, layer.objects, QTransform(), runs, sawTextObject, sawTextCode, 0, activeComposites);
      }
    }
  };
  auto emitLayers = [&](const QList<OfdLayer> &layers, OfdZOrder order) {
    for (const OfdLayer &layer : layers) {
      if (layer.zOrder != order)
        continue;
      collectFromObjectList(doc, layer.objects, QTransform(), runs, sawTextObject, sawTextCode, 0, activeComposites);
    }
  };

  emitTemplates(OfdZOrder::Background);
  emitLayers(page.layers, OfdZOrder::Background);
  emitTemplates(OfdZOrder::Body);
  emitLayers(page.layers, OfdZOrder::Body);
  emitTemplates(OfdZOrder::Foreground);
  emitLayers(page.layers, OfdZOrder::Foreground);
  for (const OfdLayer &annot : page.annotLayers) {
    collectFromObjectList(doc, annot.objects, QTransform(), runs, sawTextObject, sawTextCode, 0, activeComposites);
  }
}

} // namespace

QPointF resolveOfdTextCodeOrigin(const OfdObject &obj, const OfdTextCode &code, const QTransform &parentTransform) {
  const double bx = obj.boundary.valid ? obj.boundary.x : 0.0;
  const double by = obj.boundary.valid ? obj.boundary.y : 0.0;
  const double codeX = code.hasX ? code.x : 0.0;
  const double codeY = code.hasY ? code.y : 0.0;

  if (obj.hasCtm) {
    QTransform tr = obj.ctm;
    if (obj.boundary.valid)
      tr = tr * QTransform::fromTranslate(bx, by);
    tr = tr * parentTransform;
    return tr.map(QPointF(codeX, codeY));
  }

  if (obj.boundary.valid) {
    const bool alreadyAbsolute = codeX >= bx - 0.01 && codeY >= by - 0.01 &&
                                 (codeY > obj.boundary.h + obj.fontSize * 0.75 ||
                                  (qFuzzyCompare(codeX, bx) && qFuzzyCompare(codeY, by) && (bx > 0.5 || by > 0.5)));
    const QPointF pt = alreadyAbsolute ? QPointF(codeX, codeY) : QPointF(bx + codeX, by + codeY);
    return parentTransform.map(pt);
  }

  return parentTransform.map(QPointF(codeX, codeY));
}

OfdReadResult extractTextFromPackage(const OfdPackageData &pkg, QStringList &pageTextsOut, QString &htmlOut,
                                     QString &plainOut) {
  pageTextsOut.clear();
  htmlOut.clear();
  plainOut.clear();
  if (pkg.status != OfdReadResult::Ok)
    return pkg.status;

  bool sawTextObject = false;
  bool sawTextCode = false;
  QStringList nonEmptyPages;
  QStringList pageHtml;
  QString docTitle;

  for (const OfdDoc &doc : pkg.docs) {
    if (docTitle.isEmpty() && !doc.info.title.isEmpty())
      docTitle = doc.info.title;
    for (const OfdPageContent &page : doc.pages) {
      QList<TextRun> runs;
      collectPageContent(doc, page, runs, sawTextObject, sawTextCode);
      const QString pageText = runsToPlainText(runs);
      pageTextsOut << pageText;
      if (!pageText.trimmed().isEmpty()) {
        nonEmptyPages << pageText;
        QString escaped = pageText.toHtmlEscaped();
        escaped.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        pageHtml << QStringLiteral("<section class=\"ofd-page\"><p>%1</p></section>").arg(escaped);
      }
    }
  }

  if (nonEmptyPages.isEmpty())
    return sawTextObject && !sawTextCode ? OfdReadResult::GlyphOnly : OfdReadResult::NoText;

  plainOut = nonEmptyPages.join(QStringLiteral("\n\n")) + QLatin1Char('\n');
  const QString titleTag =
      docTitle.isEmpty() ? QString() : QStringLiteral("<title>%1</title>").arg(docTitle.toHtmlEscaped());
  htmlOut = QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\">%1"
                           "<style>body{font-family:sans-serif;line-height:1.7;padding:24px;}"
                           "p{margin:8px 0;}</style></head><body>%2</body></html>")
                .arg(titleTag, pageHtml.join(QLatin1Char('\n')));
  return OfdReadResult::Ok;
}

} // namespace ofd
} // namespace document
} // namespace FFChan
