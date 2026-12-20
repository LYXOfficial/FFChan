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

QString mimeForImagePath(const QString &path) {
  const QString e = QFileInfo(path).suffix().toLower();
  if (e == "png")
    return QStringLiteral("image/png");
  if (e == "jpg" || e == "jpeg" || e == "jfif")
    return QStringLiteral("image/jpeg");
  if (e == "gif")
    return QStringLiteral("image/gif");
  if (e == "webp")
    return QStringLiteral("image/webp");
  if (e == "svg")
    return QStringLiteral("image/svg+xml");
  if (e == "bmp")
    return QStringLiteral("image/bmp");
  return QStringLiteral("application/octet-stream");
}
QString resolveZipRelativePath(const QString &baseFile, const QString &rel) {
  QString clean = rel;
  const int hash = clean.indexOf(QLatin1Char('#'));
  if (hash >= 0)
    clean = clean.left(hash);
  const int qm = clean.indexOf(QLatin1Char('?'));
  if (qm >= 0)
    clean = clean.left(qm);
  clean = QUrl::fromPercentEncoding(clean.toUtf8());
  if (clean.startsWith(QLatin1Char('/')))
    clean = clean.mid(1);
  const int slash = baseFile.lastIndexOf(QLatin1Char('/'));
  const QString dir = (slash >= 0) ? baseFile.left(slash) : QString();
  const QString combined = dir.isEmpty() ? clean : (dir + QLatin1Char('/') + clean);
  return QDir::cleanPath(combined);
}
bool extractOdfToHtmlAndText(const QString &odfPath, QString &htmlOut, QString &plainOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(odfPath, entries) || !entries.contains("content.xml"))
    return false;
  QXmlStreamReader xml(entries["content.xml"]);
  htmlOut = QStringLiteral(
      "<!DOCTYPE html><html><head><meta "
      "charset=\"utf-8\"><style>body{font-family:sans-serif;line-height:1.6;padding:24px;}</style></head><body>");
  int xmlSteps = 0;
  while (!xml.atEnd()) {
    if ((++xmlSteps % 256) == 0 && isConversionAborted())
      return false;
    xml.readNext();
    if (xml.isStartElement() && (xml.name().toString() == "p" || xml.name().toString() == "h")) {
      const QString t = xml.readElementText(QXmlStreamReader::IncludeChildElements);
      plainOut += t + '\n';
      htmlOut += QStringLiteral("<p>%1</p>\n").arg(t.toHtmlEscaped());
    }
  }
  if (xml.hasError())
    return false;
  htmlOut += QStringLiteral("</body></html>");
  return true;
}
bool extractEpubToHtmlAndText(const QString &epubPath, QString &htmlOut, QString &plainOut, bool includeImages) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(epubPath, entries))
    return false;

  // 1. Locate OPF package document from META-INF/container.xml
  QString opfPath;
  if (entries.contains(QStringLiteral("META-INF/container.xml"))) {
    QXmlStreamReader xr(entries.value(QStringLiteral("META-INF/container.xml")));
    while (!xr.atEnd()) {
      xr.readNext();
      if (xr.isStartElement() && xr.name() == QLatin1String("rootfile")) {
        opfPath = xr.attributes().value(QStringLiteral("full-path")).toString();
        if (!opfPath.isEmpty())
          break;
      }
    }
    if (xr.hasError())
      return false;
  }
  if (opfPath.isEmpty()) {
    for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
      if (it.key().endsWith(QStringLiteral(".opf"), Qt::CaseInsensitive)) {
        opfPath = it.key();
        break;
      }
    }
  }

  // 2. Parse manifest + spine for chapter reading order
  QStringList chapterPaths;
  if (!opfPath.isEmpty() && entries.contains(opfPath)) {
    const int slash = opfPath.lastIndexOf(QLatin1Char('/'));
    const QString baseDir = (slash >= 0) ? opfPath.left(slash + 1) : QString();
    QMap<QString, QString> manifest;
    QStringList spineIds;
    QXmlStreamReader xr(entries.value(opfPath));
    while (!xr.atEnd()) {
      xr.readNext();
      if (xr.isStartElement()) {
        if (xr.name() == QLatin1String("item")) {
          const QString id = xr.attributes().value(QStringLiteral("id")).toString();
          const QString href = xr.attributes().value(QStringLiteral("href")).toString();
          if (!id.isEmpty() && !href.isEmpty()) {
            manifest.insert(id, QUrl::fromPercentEncoding(href.toUtf8()));
          }
        } else if (xr.name() == QLatin1String("itemref")) {
          const QString idref = xr.attributes().value(QStringLiteral("idref")).toString();
          if (!idref.isEmpty())
            spineIds << idref;
        }
      }
    }
    if (xr.hasError())
      return false;
    for (const QString &id : spineIds) {
      if (manifest.contains(id)) {
        const QString rel = baseDir + manifest.value(id);
        if (entries.contains(rel))
          chapterPaths << rel;
      }
    }
  }

  // Fallback: collect all XHTML/HTML entries sorted by path
  if (chapterPaths.isEmpty()) {
    for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
      const QString k = it.key().toLower();
      if (k.endsWith(QStringLiteral(".xhtml")) || k.endsWith(QStringLiteral(".html")) ||
          k.endsWith(QStringLiteral(".htm"))) {
        chapterPaths << it.key();
      }
    }
  }
  if (chapterPaths.isEmpty())
    return false;

  // Collect CSS stylesheets from the EPUB so formatting survives EPUB -> PDF/HTML!
  QString combinedCss = QStringLiteral("body{font-family:sans-serif;line-height:1.65;padding:20px;}"
                                       "img{max-width:100%;height:auto;}h1,h2,h3{margin:12px 0 6px;}p{margin:6px 0;}");
  for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
    if (it.key().endsWith(QStringLiteral(".css"), Qt::CaseInsensitive) && it.value().size() < 256 * 1024) {
      combinedCss += QLatin1Char('\n') + QString::fromUtf8(it.value());
    }
  }

  static const QRegularExpression bodyRe(QStringLiteral("<body[^>]*>([\\s\\S]*?)</body>"),
                                         QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression imgSrcRe(QStringLiteral("(<img\\b[^>]*\\bsrc\\s*=\\s*[\"'])([^\"']+)([\"'][^>]*>)"),
                                           QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression svgImageRe(QStringLiteral("<image\\b[^>]*\\bhref\\s*=\\s*[\"']([^\"']+)[\"'][^>]*>"),
                                             QRegularExpression::CaseInsensitiveOption);

  QString combinedBody;
  QStringList plainChapters;
  int embeddedImgCount = 0;
  for (const QString &cp : chapterPaths) {
    const QString ch = QString::fromUtf8(entries.value(cp));
    const QRegularExpressionMatch m = bodyRe.match(ch);
    QString body = m.hasMatch() ? m.captured(1) : ch;
    body = sanitizeHtmlFragment(body);

    // Inline relative images from the EPUB ZIP archive as data URIs
    if (includeImages) {
      QString rewritten;
      int lastPos = 0;
      auto it = imgSrcRe.globalMatch(body);
      while (it.hasNext()) {
        const auto match = it.next();
        rewritten += body.mid(lastPos, match.capturedStart() - lastPos);
        const QString src = match.captured(2);
        const QString zipKey = resolveZipRelativePath(cp, src);
        if (embeddedImgCount < 50 && entries.contains(zipKey) && entries[zipKey].size() < 2 * 1024 * 1024) {
          const QString b64 = QString::fromLatin1(entries[zipKey].toBase64());
          rewritten += match.captured(1) + QStringLiteral("data:%1;base64,%2").arg(mimeForImagePath(zipKey), b64) +
                       match.captured(3);
          ++embeddedImgCount;
        } else {
          rewritten += match.captured(0);
        }
        lastPos = match.capturedEnd();
      }
      rewritten += body.mid(lastPos);
      body = std::move(rewritten);

      // Convert cover SVG <image xlink:href="..."> into standard <img> so Qt renders cover art
      auto svgIt = svgImageRe.globalMatch(body);
      while (svgIt.hasNext() && embeddedImgCount < 50) {
        const auto sm = svgIt.next();
        const QString zipKey = resolveZipRelativePath(cp, sm.captured(1));
        if (entries.contains(zipKey) && entries[zipKey].size() < 2 * 1024 * 1024) {
          const QString b64 = QString::fromLatin1(entries[zipKey].toBase64());
          body.prepend(QStringLiteral("<p style=\"text-align:center\"><img src=\"data:%1;base64,%2\"/></p>")
                           .arg(mimeForImagePath(zipKey), b64));
          ++embeddedImgCount;
        }
      }
    }

    QTextDocument doc;
    doc.setHtml(body);
    QString pt = doc.toPlainText().trimmed();
    pt.remove(QChar(0xFFFC));
    if (!pt.isEmpty() || body.contains(QStringLiteral("<img"), Qt::CaseInsensitive)) {
      if (!pt.isEmpty())
        plainChapters << pt;
      combinedBody += body + QStringLiteral("<hr/>");
    }
  }

  if (combinedBody.isEmpty())
    return false;
  plainOut = plainChapters.join(QStringLiteral("\n\n")) + QLatin1Char('\n');
  htmlOut = QStringLiteral(
                "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>%1</style></head><body>%2</body></html>")
                .arg(combinedCss, combinedBody);
  return true;
}

} // namespace document

} // namespace FFChan
