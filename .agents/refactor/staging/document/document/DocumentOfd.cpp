#include "services/DocumentService.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include "core/ToolOutputCleanup.h"
#include "core/ZipMini.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPointer>
#include <QStringConverter>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTextStream>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtMath>
#include <algorithm>
#include <atomic>
#include <utility>
#include <yaml-cpp/yaml.h>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif
#include "services/document/DocumentInternals.h"

namespace FFChan {

using namespace document;

namespace document {

// ---------------------------------------------------------------------------
// Native OFD (GB/T 33190-2016) text extraction.
//
// An OFD file is a ZIP package whose layout is described by XML parts:
//   OFD.xml                         -> <DocRoot>Doc_0/Document.xml</DocRoot> (one per DocBody)
//   Doc_0/Document.xml              -> <Pages><Page BaseLoc="Pages/Page_0/Content.xml"/></Pages>
//   Doc_0/Pages/Page_0/Content.xml  -> <TextObject><TextCode X Y>文字</TextCode>...
// The TextCode element bodies are real Unicode strings (Chinese e-invoices/government
// documents), so TXT/Markdown/HTML/DOCX can be produced without Office, WPS or a renderer.
// ---------------------------------------------------------------------------
enum class OfdReadResult { Ok, NotOfd, Encrypted, GlyphOnly, NoText, Corrupt };

QString findOfdEntry(const QMap<QString, QByteArray> &entries, const QString &name) {
  if (entries.contains(name))
    return name;
  const QString lower = name.toLower();
  for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
    if (it.key().toLower() == lower)
      return it.key();
  }
  return QString();
}

QString resolveOfdPart(const QString &basePart, const QString &loc) {
  if (loc.trimmed().isEmpty())
    return QString();
  QString clean = loc.trimmed();
  clean.replace(QLatin1Char('\\'), QLatin1Char('/'));
  if (clean.startsWith(QLatin1Char('/'))) {
    clean = clean.mid(1);
  } else {
    const int slash = basePart.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0)
      clean = basePart.left(slash + 1) + clean;
  }
  return QDir::cleanPath(clean);
}

bool isOfdEncryptionMarker(const QString &entryName) {
  const int slash = entryName.lastIndexOf(QLatin1Char('/'));
  const QString base = (slash >= 0 ? entryName.mid(slash + 1) : entryName).toLower();
  return base == QLatin1String("encryptions.xml") || base == QLatin1String("decryptseed.dat") ||
         base == QLatin1String("entriesmap.dat");
}

struct OfdTextRun {
  double x = 0.0;
  double y = 0.0;
  QString text;
};

// Text objects on the same baseline are one visual line; joining them keeps words from
// separate objects readable instead of one run per fragment.
QString ofdLineText(QList<OfdTextRun> line) {
  std::sort(line.begin(), line.end(), [](const OfdTextRun &a, const OfdTextRun &b) { return a.x < b.x; });
  QString text;
  for (const OfdTextRun &item : std::as_const(line)) {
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

QString ofdRunsToText(QList<OfdTextRun> runs) {
  std::sort(runs.begin(), runs.end(), [](const OfdTextRun &a, const OfdTextRun &b) {
    if (a.y != b.y)
      return a.y < b.y;
    return a.x < b.x;
  });
  QStringList lines;
  QList<OfdTextRun> line;
  for (const OfdTextRun &run : std::as_const(runs)) {
    if (!line.isEmpty() && qAbs(run.y - line.first().y) > 2.0) {
      const QString text = ofdLineText(line);
      if (!text.isEmpty())
        lines << text;
      line.clear();
    }
    line << run;
  }
  if (!line.isEmpty()) {
    const QString text = ofdLineText(line);
    if (!text.isEmpty())
      lines << text;
  }
  return lines.join(QLatin1Char('\n'));
}

bool parseOfdPageRuns(const QByteArray &contentXml, QList<OfdTextRun> &runs, bool &sawTextObject, bool &sawTextCode) {
  QXmlStreamReader xml(contentXml);
  double objectX = 0.0;
  double objectY = 0.0;
  bool hasBoundary = false;
  bool inTextObject = false;
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const QString name = xml.name().toString();
      if (name == QLatin1String("TextObject")) {
        inTextObject = true;
        sawTextObject = true;
        const QString boundary = localAttribute(xml, "Boundary");
        const QStringList parts = boundary.split(QRegularExpression(QStringLiteral("[ ,;\\s]+")), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
          objectX = parts.at(0).toDouble();
          objectY = parts.at(1).toDouble();
          hasBoundary = true;
        }
      } else if (name == QLatin1String("TextCode") && inTextObject) {
        const QString xAttr = localAttribute(xml, "X");
        const QString yAttr = localAttribute(xml, "Y");
        const QStringList value = xml.readElementText(QXmlStreamReader::IncludeChildElements).split(QLatin1Char('\n'));
        double codeX = xAttr.isEmpty() ? objectX : xAttr.toDouble();
        double codeY = yAttr.isEmpty() ? objectY : yAttr.toDouble();
        // The standard is ambiguous about whether TextCode X/Y are page-absolute or
        // relative to the TextObject boundary (both styles exist in the wild). A
        // coordinate above/left of the boundary origin can only be relative.
        if (hasBoundary && (codeX < objectX - 0.01 || codeY < objectY - 0.01)) {
          codeX += objectX;
          codeY += objectY;
        }
        for (const QString &chunk : value) {
          const QString text = chunk.trimmed();
          if (text.isEmpty())
            continue;
          sawTextCode = true;
          OfdTextRun run;
          run.x = codeX;
          run.y = codeY;
          run.text = text;
          runs << run;
        }
      }
    } else if (xml.isEndElement() && xml.name() == QLatin1String("TextObject")) {
      inTextObject = false;
    }
  }
  return !xml.hasError();
}

OfdReadResult extractOfdToHtmlAndText(const QString &ofdPath, QString &htmlOut, QString &plainOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(ofdPath, entries))
    return OfdReadResult::NotOfd;
  for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
    if (isOfdEncryptionMarker(it.key()))
      return OfdReadResult::Encrypted;
  }

  const QString ofdXmlName = findOfdEntry(entries, QStringLiteral("OFD.xml"));
  if (ofdXmlName.isEmpty())
    return OfdReadResult::NotOfd;

  QStringList docRoots;
  {
    QXmlStreamReader xml(entries.value(ofdXmlName));
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement() && xml.name() == QLatin1String("DocRoot")) {
        const QString root = xml.readElementText().trimmed();
        if (!root.isEmpty())
          docRoots << resolveOfdPart(ofdXmlName, root);
      }
    }
    if (xml.hasError())
      return OfdReadResult::Corrupt;
  }
  if (docRoots.isEmpty())
    return OfdReadResult::Corrupt;

  QString allPlain;
  QStringList pageHtml;
  bool sawTextObject = false;
  bool sawTextCode = false;
  bool sawPage = false;
  for (const QString &docRoot : std::as_const(docRoots)) {
    const QString documentName = findOfdEntry(entries, docRoot);
    if (documentName.isEmpty())
      continue;
    QStringList pageParts;
    {
      QXmlStreamReader xml(entries.value(documentName));
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QLatin1String("Page")) {
          const QString baseLoc = localAttribute(xml, "BaseLoc");
          const QString part = resolveOfdPart(documentName, baseLoc);
          if (!part.isEmpty())
            pageParts << part;
        }
      }
      if (xml.hasError())
        return OfdReadResult::Corrupt;
    }
    for (const QString &pagePart : std::as_const(pageParts)) {
      const QString pageName = findOfdEntry(entries, pagePart);
      if (pageName.isEmpty())
        continue;
      QList<OfdTextRun> runs;
      if (!parseOfdPageRuns(entries.value(pageName), runs, sawTextObject, sawTextCode))
        return OfdReadResult::Corrupt;
      sawPage = true;
      const QString pageText = ofdRunsToText(runs);
      if (!pageText.trimmed().isEmpty()) {
        allPlain += pageText;
        allPlain += QStringLiteral("\n\n");
        QString escaped = pageText.toHtmlEscaped();
        escaped.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        pageHtml << QStringLiteral("<p>%1</p>").arg(escaped);
      }
    }
  }
  if (!sawPage)
    return OfdReadResult::Corrupt;
  if (allPlain.trimmed().isEmpty())
    return sawTextObject && !sawTextCode ? OfdReadResult::GlyphOnly : OfdReadResult::NoText;

  plainOut = allPlain.trimmed() + QLatin1Char('\n');
  htmlOut = QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                           "<style>body{font-family:sans-serif;line-height:1.7;padding:24px;}"
                           "p{margin:8px 0;}</style></head><body>%1</body></html>")
                .arg(pageHtml.join(QLatin1Char('\n')));
  return OfdReadResult::Ok;
}

} // namespace document

} // namespace FFChan
