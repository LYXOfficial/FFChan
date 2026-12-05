#include "core/Localization.h"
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

bool tryXpsToPdf(const QString &inPath, const QString &outPdfPath, QString &errorOut) {
  const QString xpstopdf = QStandardPaths::findExecutable(QStringLiteral("xpstopdf"));
  if (!xpstopdf.isEmpty()) {
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(xpstopdf, QStringList() << inPath << outPdfPath);
    if (p.waitForFinished(30000) && p.exitCode() == 0 && QFileInfo::exists(outPdfPath) &&
        QFileInfo(outPdfPath).size() > 0) {
      return true;
    }
    errorOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
  }
  const QString mutool = QStandardPaths::findExecutable(QStringLiteral("mutool"));
  if (!mutool.isEmpty()) {
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(mutool, QStringList() << QStringLiteral("convert") << QStringLiteral("-o") << outPdfPath << inPath);
    if (p.waitForFinished(30000) && p.exitCode() == 0 && QFileInfo::exists(outPdfPath) &&
        QFileInfo(outPdfPath).size() > 0) {
      return true;
    }
    errorOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
  }
  const QString gxps = QStandardPaths::findExecutable(QStringLiteral("gxps"));
  if (!gxps.isEmpty()) {
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(gxps, QStringList() << QStringLiteral("-sDEVICE=pdfwrite")
                                << QStringLiteral("-sOutputFile=%1").arg(outPdfPath) << QStringLiteral("-dNOPAUSE")
                                << inPath);
    if (p.waitForFinished(30000) && p.exitCode() == 0 && QFileInfo::exists(outPdfPath) &&
        QFileInfo(outPdfPath).size() > 0) {
      return true;
    }
    errorOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
  }
  return false;
}
bool writePdfToXps(const QString &pdfPath, const QString &outXpsPath, QString &errorOut) {
#ifdef FFCHAN_HAS_QT_PDF
  QPdfDocument pdf;
  if (pdf.load(pdfPath) != QPdfDocument::Error::None || pdf.pageCount() <= 0) {
    errorOut = localizeText(QStringLiteral("无法读取 PDF 以生成 XPS"));
    return false;
  }

  QMap<QString, QByteArray> files;
  files[QStringLiteral("[Content_Types].xml")] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
      "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
      "<Default Extension=\"fdseq\" ContentType=\"application/vnd.ms-package.xps-fixeddocumentsequence+xml\"/>"
      "<Default Extension=\"fdoc\" ContentType=\"application/vnd.ms-package.xps-fixeddocument+xml\"/>"
      "<Default Extension=\"fpage\" ContentType=\"application/vnd.ms-package.xps-fixedpage+xml\"/>"
      "<Default Extension=\"png\" ContentType=\"image/png\"/>"
      "</Types>";
  files[QStringLiteral("_rels/.rels")] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
      "<Relationship Type=\"http://schemas.microsoft.com/xps/2005/06/fixedrepresentation\" "
      "Target=\"/FixedDocumentSequence.fdseq\" Id=\"R1\"/>"
      "</Relationships>";
  files[QStringLiteral("FixedDocumentSequence.fdseq")] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<FixedDocumentSequence xmlns=\"http://schemas.microsoft.com/xps/2005/06\">"
      "<DocumentReference Source=\"/Documents/1/FixedDocument.fdoc\"/>"
      "</FixedDocumentSequence>";

  QString pageRefs;
  const int count = pdf.pageCount();
  for (int i = 0; i < count; ++i) {
    const QSizeF ptSize = pdf.pagePointSize(i);
    // XPS coordinate space is 96 DPI; render raster at 200 DPI for crisp text
    const double xpsW = qMax(1.0, ptSize.width() * 96.0 / 72.0);
    const double xpsH = qMax(1.0, ptSize.height() * 96.0 / 72.0);
    const QSize pxSize(qMax(1, qRound(ptSize.width() * 200.0 / 72.0)), qMax(1, qRound(ptSize.height() * 200.0 / 72.0)));
    QImage rendered = pdf.render(i, pxSize);
    if (rendered.isNull())
      continue;

    QImage pageImg(rendered.size(), QImage::Format_RGB32);
    pageImg.fill(Qt::white);
    QPainter painter(&pageImg);
    painter.drawImage(0, 0, rendered);
    painter.end();

    QByteArray pngBytes;
    QBuffer buf(&pngBytes);
    buf.open(QIODevice::WriteOnly);
    pageImg.save(&buf, "PNG");
    buf.close();

    const int pageNum = i + 1;
    files[QStringLiteral("Documents/1/Resources/Images/%1.png").arg(pageNum)] = pngBytes;

    const QString wStr = QString::number(xpsW, 'f', 2);
    const QString hStr = QString::number(xpsH, 'f', 2);
    const QString fpageXml = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                            "<FixedPage Width=\"%1\" Height=\"%2\" xml:lang=\"und\" "
                                            "xmlns=\"http://schemas.microsoft.com/xps/2005/06\">"
                                            "<Path Data=\"M 0,0 L %1,0 L %1,%2 L 0,%2 Z\">"
                                            "<Path.Fill>"
                                            "<ImageBrush ImageSource=\"/Documents/1/Resources/Images/%3.png\" "
                                            "Viewbox=\"0,0,%1,%2\" Viewport=\"0,0,%1,%2\" "
                                            "ViewboxUnits=\"Absolute\" ViewportUnits=\"Absolute\" TileMode=\"None\"/>"
                                            "</Path.Fill>"
                                            "</Path>"
                                            "</FixedPage>")
                                 .arg(wStr, hStr)
                                 .arg(pageNum);
    files[QStringLiteral("Documents/1/Pages/%1.fpage").arg(pageNum)] = fpageXml.toUtf8();
    pageRefs += QStringLiteral("<PageContent Source=\"Pages/%1.fpage\"/>").arg(pageNum);
  }

  if (pageRefs.isEmpty()) {
    errorOut = localizeText(QStringLiteral("PDF 页面渲染为空，无法生成 XPS"));
    return false;
  }

  files[QStringLiteral("Documents/1/FixedDocument.fdoc")] =
      QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                     "<FixedDocument xmlns=\"http://schemas.microsoft.com/xps/2005/06\">%1</FixedDocument>")
          .arg(pageRefs)
          .toUtf8();

  return ZipMini::writeAllEntries(outXpsPath, files);
#else
  Q_UNUSED(pdfPath);
  Q_UNUSED(outXpsPath);
  errorOut = localizeText(QStringLiteral("当前构建缺少 Qt6::Pdf，无法生成 XPS"));
  return false;
#endif
}
bool extractXpsToHtmlAndText(const QString &filePath, QString &htmlOut, QString &plainOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(filePath, entries))
    return false;

  QStringList fpages;
  for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
    if (it.key().endsWith(QStringLiteral(".fpage"), Qt::CaseInsensitive)) {
      fpages << it.key();
    }
  }
  if (fpages.isEmpty())
    return false;

  // Natural sort by trailing page number (e.g. 1.fpage, 2.fpage, ..., 10.fpage)
  auto pageNum = [](const QString &p) -> int {
    static const QRegularExpression re(QStringLiteral("(\\d+)\\.fpage$"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(p);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
  };
  std::sort(fpages.begin(), fpages.end(), [&](const QString &a, const QString &b) {
    const int na = pageNum(a), nb = pageNum(b);
    return na != nb ? (na < nb) : (a < b);
  });

  QStringList pageTexts;
  QString bodyHtml;
  for (int i = 0; i < fpages.size(); ++i) {
    QXmlStreamReader xml(entries.value(fpages[i]));
    QStringList runs;
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement() && xml.name().compare(QLatin1String("Glyphs"), Qt::CaseInsensitive) == 0) {
        const QString u = xml.attributes().value(QStringLiteral("UnicodeString")).toString();
        if (!u.isEmpty())
          runs << u;
      }
    }
    if (xml.hasError())
      return false;
    const QString pt = runs.join(QStringLiteral(" ")).trimmed();
    if (!pt.isEmpty()) {
      pageTexts << pt;
      bodyHtml += QStringLiteral("<p>%1</p>").arg(pt.toHtmlEscaped());
    }
  }
  if (pageTexts.isEmpty())
    return false;
  plainOut = pageTexts.join(QStringLiteral("\n\n")) + QLatin1Char('\n');
  htmlOut =
      QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head><body>%1</body></html>").arg(bodyHtml);
  return true;
}

} // namespace document

} // namespace FFChan
