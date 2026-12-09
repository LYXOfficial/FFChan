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

QString xmlColumnToIndexHelper(const QString &cellRef) {
  QString col;
  for (QChar c : cellRef) {
    if (!c.isLetter())
      break;
    if (col.size() >= 8)
      break; // 8 letters already exceed the xlsx column limit
    col += c.toUpper();
  }
  return col;
}
int colLettersToZeroBased(const QString &letters) {
  // Saturate at the xlsx limit instead of overflowing int (docs review D3/DOC3-09).
  qint64 idx = 0;
  for (QChar c : letters) {
    const int letter = c.toUpper().unicode() - 'A' + 1;
    if (letter < 1 || letter > 26)
      break;
    idx = idx * 26 + letter;
    if (idx > kMaxXlsxColumns)
      return kMaxXlsxColumns - 1;
  }
  return static_cast<int>(qBound<qint64>(qint64(0), idx - 1, qint64(kMaxXlsxColumns - 1)));
}
QString colZeroBasedToLetters(int idx) {
  QString out;
  int n = idx + 1;
  while (n > 0) {
    int rem = (n - 1) % 26;
    out.prepend(QChar('A' + rem));
    n = (n - 1) / 26;
  }
  return out;
}
bool extractDocxToHtmlAndText(const QString &docxPath, QString &htmlOut, QString &plainOut, bool includeImages) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(docxPath, entries) || !entries.contains("word/document.xml")) {
    return false;
  }

  // Map relationship IDs -> word/media/... for embedded images
  QMap<QString, QString> rels;
  if (includeImages && entries.contains("word/_rels/document.xml.rels")) {
    QXmlStreamReader rx(entries["word/_rels/document.xml.rels"]);
    while (!rx.atEnd()) {
      rx.readNext();
      if (rx.isStartElement() && rx.name() == QLatin1String("Relationship")) {
        const QString id = localAttribute(rx, "Id");
        QString target = localAttribute(rx, "Target");
        if (!id.isEmpty() && !target.isEmpty()) {
          if (!target.startsWith(QStringLiteral("word/")))
            target = QStringLiteral("word/") + target;
          target = QDir::cleanPath(target);
          rels.insert(id, target);
        }
      }
    }
    if (rx.hasError())
      return false;
  }

  QXmlStreamReader xml(entries["word/document.xml"]);
  htmlOut = QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                           "<style>body{font-family:sans-serif;line-height:1.65;padding:24px;}"
                           "h1,h2,h3,h4{margin:14px 0 8px;}p{margin:6px 0;}"
                           "table{border-collapse:collapse;width:100%;margin:10px 0;}"
                           "td,th{border:1px solid #d0d7de;padding:6px 8px;vertical-align:top;}"
                           "img{max-width:100%;height:auto;margin:6px 0;}</style></head><body>");

  QString currentParaHtml;
  QString currentParaPlain;
  QString paraAlign;
  int headingLevel = 0;
  bool inPara = false;
  bool inRun = false;
  bool inRPr = false;
  bool rBold = false;
  bool rItalic = false;
  bool rUnderline = false;
  bool rStrike = false;
  QString rColor;
  int rFontSizePt = 0;
  int embeddedImgCount = 0;

  int xmlSteps = 0;
  while (!xml.atEnd()) {
    if ((++xmlSteps & 0xFF) == 0 && isConversionAborted())
      return false;
    xml.readNext();
    if (xml.isStartElement()) {
      const QString name = xml.name().toString();
      if (name == "tbl") {
        htmlOut += QStringLiteral("<table>\n");
      } else if (name == "tr") {
        htmlOut += QStringLiteral("<tr>");
      } else if (name == "tc") {
        htmlOut += QStringLiteral("<td>");
      } else if (name == "p") {
        inPara = true;
        currentParaHtml.clear();
        currentParaPlain.clear();
        paraAlign.clear();
        headingLevel = 0;
      } else if (name == "pStyle" && inPara) {
        const QString val = localAttribute(xml, "val").toLower();
        if (val.startsWith(QStringLiteral("heading")) || val.startsWith(QStringLiteral("title"))) {
          if (val == "title")
            headingLevel = 1;
          else {
            bool ok = false;
            const int lvl = val.mid(7).toInt(&ok);
            if (ok && lvl >= 1 && lvl <= 6)
              headingLevel = lvl;
          }
        }
      } else if (name == "jc" && inPara) {
        const QString val = localAttribute(xml, "val").toLower();
        if (val == "center" || val == "right" || val == "left")
          paraAlign = val;
        else if (val == "both")
          paraAlign = QStringLiteral("justify");
      } else if (name == "r" && inPara) {
        inRun = true;
        rBold = false;
        rItalic = false;
        rUnderline = false;
        rStrike = false;
        rColor.clear();
        rFontSizePt = 0;
      } else if (name == "rPr" && inRun) {
        inRPr = true;
      } else if (inRPr) {
        const QString v = localAttribute(xml, "val").toLower();
        if (name == "b")
          rBold = (v != "0" && v != "false");
        else if (name == "i")
          rItalic = (v != "0" && v != "false");
        else if (name == "u")
          rUnderline = (v != "none" && v != "0" && v != "false");
        else if (name == "strike")
          rStrike = (v != "0" && v != "false");
        else if (name == "color" && v.size() == 6 && v != "auto")
          rColor = QLatin1Char('#') + v;
        else if (name == "sz") {
          const int halfPt = v.toInt();
          if (halfPt >= 12 && halfPt <= 144)
            rFontSizePt = halfPt / 2;
        }
      } else if (name == "t" && inPara) {
        const QString txt = xml.readElementText();
        currentParaPlain += txt;
        QString frag = txt.toHtmlEscaped();
        QStringList styles;
        if (!rColor.isEmpty())
          styles << QStringLiteral("color:%1").arg(rColor);
        if (rFontSizePt > 0 && headingLevel == 0)
          styles << QStringLiteral("font-size:%1pt").arg(rFontSizePt);
        if (!styles.isEmpty())
          frag = QStringLiteral("<span style=\"%1\">%2</span>").arg(styles.join(';'), frag);
        if (rUnderline)
          frag = QStringLiteral("<u>%1</u>").arg(frag);
        if (rStrike)
          frag = QStringLiteral("<s>%1</s>").arg(frag);
        if (rItalic)
          frag = QStringLiteral("<i>%1</i>").arg(frag);
        if (rBold)
          frag = QStringLiteral("<b>%1</b>").arg(frag);
        currentParaHtml += frag;
      } else if (name == "br" && inPara) {
        currentParaPlain += '\n';
        currentParaHtml += QStringLiteral("<br>");
      } else if (name == "tab" && inPara) {
        currentParaPlain += '\t';
        currentParaHtml += QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;");
      } else if (name == "blip" && inPara && includeImages && embeddedImgCount < 40) {
        const QString rid = localAttribute(xml, "embed");
        if (rels.contains(rid)) {
          const QString mediaKey = rels.value(rid);
          if (entries.contains(mediaKey) && entries[mediaKey].size() < 2 * 1024 * 1024) {
            const QString b64 = QString::fromLatin1(entries[mediaKey].toBase64());
            currentParaHtml += QStringLiteral("<img src=\"data:%1;base64,%2\"/>").arg(mimeForImagePath(mediaKey), b64);
            ++embeddedImgCount;
          }
        }
      }
    } else if (xml.isEndElement()) {
      const QString name = xml.name().toString();
      if (name == "rPr") {
        inRPr = false;
      } else if (name == "r") {
        inRun = false;
      } else if (name == "p" && inPara) {
        inPara = false;
        plainOut += currentParaPlain + '\n';
        const QString tag =
            (headingLevel >= 1 && headingLevel <= 6) ? QStringLiteral("h%1").arg(headingLevel) : QStringLiteral("p");
        const QString alignAttr =
            paraAlign.isEmpty() ? QString() : QStringLiteral(" style=\"text-align:%1\"").arg(paraAlign);
        htmlOut += QStringLiteral("<%1%2>%3</%1>\n").arg(tag, alignAttr, currentParaHtml);
      } else if (name == "tc") {
        htmlOut += QStringLiteral("</td>");
      } else if (name == "tr") {
        htmlOut += QStringLiteral("</tr>\n");
      } else if (name == "tbl") {
        htmlOut += QStringLiteral("</table>\n");
      }
    }
  }
  if (xml.hasError())
    return false;
  htmlOut += QStringLiteral("</body></html>");
  return true;
}
bool extractPptxToHtmlAndText(const QString &pptxPath, QString &htmlOut, QString &plainOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(pptxPath, entries))
    return false;

  QList<QPair<int, QString>> slides;
  QRegularExpression re(QStringLiteral("^ppt/slides/slide(\\d+)\\.xml$"));
  for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
    const auto m = re.match(it.key());
    if (m.hasMatch())
      slides.append({m.captured(1).toInt(), it.key()});
  }
  if (slides.isEmpty())
    return false;
  std::sort(slides.begin(), slides.end(), [](const auto &a, const auto &b) { return a.first < b.first; });

  htmlOut = QStringLiteral(
      "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
      "<style>body{font-family:sans-serif;padding:20px;}"
      ".slide{border:1px solid #d0d7de;border-radius:10px;padding:18px;margin-bottom:18px;page-break-after:always;}"
      "h2{margin-top:0;color:#2c3e50;border-bottom:1px solid #eee;padding-bottom:6px;}</style></head><body>");

  for (const auto &sp : slides) {
    QXmlStreamReader xml(entries[sp.second]);
    QStringList lines;
    QString para;
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement() && xml.name().toString() == "p") {
        para.clear();
      } else if (xml.isStartElement() && xml.name().toString() == "t") {
        para += xml.readElementText();
      } else if (xml.isEndElement() && xml.name().toString() == "p") {
        if (!para.trimmed().isEmpty())
          lines << para.trimmed();
      }
    }
    if (xml.hasError())
      return false;
    plainOut += QStringLiteral("--- Slide %1 ---\n%2\n\n").arg(sp.first).arg(lines.join('\n'));
    htmlOut += QStringLiteral("<div class=\"slide\"><h2>Slide %1</h2>").arg(sp.first);
    for (const QString &ln : lines) {
      htmlOut += QStringLiteral("<p>%1</p>").arg(ln.toHtmlEscaped());
    }
    htmlOut += QStringLiteral("</div>\n");
  }
  htmlOut += QStringLiteral("</body></html>");
  return true;
}
bool writeMinimalDocx(const QString &outPath, const QString &plainText) {
  QString bodyXml;
  const QStringList lines = plainText.split('\n');
  for (const QString &ln : lines) {
    bodyXml += QStringLiteral("<w:p><w:r><w:t xml:space=\"preserve\">%1</w:t></w:r></w:p>").arg(xmlEscapeText(ln));
  }
  QMap<QString, QByteArray> files;
  files["[Content_Types].xml"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
      "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
      "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
      "<Override PartName=\"/word/document.xml\" "
      "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
      "</Types>";
  files["_rels/.rels"] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                         "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                         "<Relationship Id=\"rId1\" "
                         "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
                         "Target=\"word/document.xml\"/>"
                         "</Relationships>";
  files["word/document.xml"] =
      QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                     "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                     "<w:body>%1</w:body></w:document>")
          .arg(bodyXml)
          .toUtf8();
  return ZipMini::writeAllEntries(outPath, files);
}
bool writeTableDocx(const QString &outPath, const QList<QStringList> &rows) {
  int maxCols = 0;
  for (const QStringList &r : rows)
    maxCols = qMax(maxCols, r.size());
  if (maxCols == 0)
    return writeMinimalDocx(outPath, QString());

  QString tblXml = QStringLiteral("<w:tbl><w:tblPr>"
                                  "<w:tblW w:w=\"0\" w:type=\"auto\"/>"
                                  "<w:tblBorders>"
                                  "<w:top w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"C8D0DA\"/>"
                                  "<w:left w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"C8D0DA\"/>"
                                  "<w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"C8D0DA\"/>"
                                  "<w:right w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"C8D0DA\"/>"
                                  "<w:insideH w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"D6DCE5\"/>"
                                  "<w:insideV w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"D6DCE5\"/>"
                                  "</w:tblBorders></w:tblPr>");
  for (int r = 0; r < rows.size(); ++r) {
    tblXml += QStringLiteral("<w:tr>");
    const bool isHeader = (r == 0);
    for (int c = 0; c < maxCols; ++c) {
      const QString cell = (c < rows[r].size()) ? rows[r][c] : QString();
      tblXml += QStringLiteral("<w:tc>");
      if (isHeader) {
        tblXml += QStringLiteral("<w:tcPr><w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"F3F6FA\"/></w:tcPr>");
      }
      tblXml += QStringLiteral("<w:p><w:r>%1<w:t xml:space=\"preserve\">%2</w:t></w:r></w:p></w:tc>")
                    .arg(isHeader ? QStringLiteral("<w:rPr><w:b/></w:rPr>") : QString(), xmlEscapeText(cell));
    }
    tblXml += QStringLiteral("</w:tr>");
  }
  tblXml += QStringLiteral("</w:tbl>");

  QMap<QString, QByteArray> files;
  files["[Content_Types].xml"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
      "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
      "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
      "<Override PartName=\"/word/document.xml\" "
      "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
      "</Types>";
  files["_rels/.rels"] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                         "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                         "<Relationship Id=\"rId1\" "
                         "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
                         "Target=\"word/document.xml\"/>"
                         "</Relationships>";
  files["word/document.xml"] =
      QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                     "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                     "<w:body>%1<w:p/></w:body></w:document>")
          .arg(tblXml)
          .toUtf8();
  return ZipMini::writeAllEntries(outPath, files);
}

} // namespace document

} // namespace FFChan
