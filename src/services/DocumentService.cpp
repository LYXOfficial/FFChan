#include "services/DocumentService.h"
#include "app/Settings.h"
#include "core/ZipMini.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTextStream>
#include <QXmlStreamReader>
#include <QtMath>
#include <algorithm>
#include <yaml-cpp/yaml.h>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

namespace FFChan {

namespace {

QString resolvedFFmpegPath() {
  const QString p = getSetting("ffmpeg-path");
  return p.isEmpty() ? QStringLiteral("ffmpeg") : p;
}

QList<QStringList> parseDelimited(const QString &text, QChar delim) {
  QList<QStringList> rows;
  QStringList currentRow;
  QString field;
  bool inQuotes = false;

  for (int i = 0; i < text.size(); ++i) {
    const QChar c = text[i];
    if (inQuotes) {
      if (c == '"') {
        if (i + 1 < text.size() && text[i + 1] == '"') {
          field += '"';
          ++i;
        } else {
          inQuotes = false;
        }
      } else {
        field += c;
      }
    } else {
      if (c == '"') {
        inQuotes = true;
      } else if (c == delim) {
        currentRow << field;
        field.clear();
      } else if (c == '\r') {
        continue;
      } else if (c == '\n') {
        currentRow << field;
        field.clear();
        if (!(currentRow.size() == 1 && currentRow.first().isEmpty())) {
          rows << currentRow;
        }
        currentRow.clear();
      } else {
        field += c;
      }
    }
  }
  if (!field.isEmpty() || !currentRow.isEmpty()) {
    currentRow << field;
    rows << currentRow;
  }
  return rows;
}

QString serializeDelimited(const QList<QStringList> &rows, QChar delim) {
  QString out;
  for (const QStringList &row : rows) {
    QStringList escaped;
    for (QString cell : row) {
      if (cell.contains(delim) || cell.contains('"') || cell.contains('\n')) {
        cell.replace('"', QStringLiteral("\"\""));
        escaped << QStringLiteral("\"%1\"").arg(cell);
      } else {
        escaped << cell;
      }
    }
    out += escaped.join(delim) + '\n';
  }
  return out;
}

QString rowsToHtmlTable(const QList<QStringList> &rows) {
  QString html = QStringLiteral(
      "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
      "<style>body{font-family:sans-serif;padding:24px;}table{border-collapse:collapse;width:100%;}"
      "th,td{border:1px solid #d0d7de;padding:8px 10px;text-align:left;}"
      "th{background:#f3f4f6;font-weight:600;}</style></head><body><table>\n");
  for (int r = 0; r < rows.size(); ++r) {
    html += QStringLiteral("<tr>");
    const QString tag = (r == 0) ? QStringLiteral("th") : QStringLiteral("td");
    for (const QString &cell : rows[r]) {
      html += QStringLiteral("<%1>%2</%1>").arg(tag, cell.toHtmlEscaped());
    }
    html += QStringLiteral("</tr>\n");
  }
  html += QStringLiteral("</table></body></html>\n");
  return html;
}

QString rowsToMarkdownTable(const QList<QStringList> &rows) {
  if (rows.isEmpty()) return QString();
  QString out;
  const int cols = rows.first().size();
  auto fmtRow = [&](const QStringList &r) {
    QStringList cells;
    for (int i = 0; i < cols; ++i) {
      QString c = (i < r.size()) ? r[i] : QString();
      c.replace('|', QStringLiteral("\\|"));
      cells << c;
    }
    return QStringLiteral("| %1 |\n").arg(cells.join(QStringLiteral(" | ")));
  };
  out += fmtRow(rows.first());
  QStringList sep;
  for (int i = 0; i < cols; ++i) sep << QStringLiteral("---");
  out += QStringLiteral("| %1 |\n").arg(sep.join(QStringLiteral(" | ")));
  for (int r = 1; r < rows.size(); ++r) {
    out += fmtRow(rows[r]);
  }
  return out;
}

QJsonValue yamlToJson(const YAML::Node &node) {
  if (node.IsNull() || !node.IsDefined()) return QJsonValue::Null;
  if (node.IsScalar()) {
    const std::string &s = node.Scalar();
    if (s == "true") return true;
    if (s == "false") return false;
    bool okInt = false;
    const qlonglong iv = QString::fromStdString(s).toLongLong(&okInt);
    if (okInt) return iv;
    bool okDbl = false;
    const double dv = QString::fromStdString(s).toDouble(&okDbl);
    if (okDbl) return dv;
    return QString::fromStdString(s);
  }
  if (node.IsSequence()) {
    QJsonArray arr;
    for (const auto &it : node) arr.append(yamlToJson(it));
    return arr;
  }
  if (node.IsMap()) {
    QJsonObject obj;
    for (const auto &kv : node) {
      obj.insert(QString::fromStdString(kv.first.as<std::string>()), yamlToJson(kv.second));
    }
    return obj;
  }
  return QJsonValue::Null;
}

YAML::Node jsonToYaml(const QJsonValue &val) {
  if (val.isBool()) return YAML::Node(val.toBool());
  if (val.isDouble()) return YAML::Node(val.toDouble());
  if (val.isString()) return YAML::Node(val.toString().toStdString());
  if (val.isArray()) {
    YAML::Node seq(YAML::NodeType::Sequence);
    for (const auto &item : val.toArray()) seq.push_back(jsonToYaml(item));
    return seq;
  }
  if (val.isObject()) {
    YAML::Node map(YAML::NodeType::Map);
    const QJsonObject obj = val.toObject();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
      map[it.key().toStdString()] = jsonToYaml(it.value());
    }
    return map;
  }
  return YAML::Node();
}

bool renderTextDocToPdf(const QTextDocument &doc, const QString &outputPath) {
  QPdfWriter writer(outputPath);
  writer.setPageSize(QPageSize(QPageSize::A4));
  writer.setPageMargins(QMarginsF(16, 16, 16, 16), QPageLayout::Millimeter);
  writer.setResolution(150);
  doc.print(&writer);
  return QFileInfo::exists(outputPath) && QFileInfo(outputPath).size() > 0;
}

bool saveImageWithFormat(const QImage &img, const QString &outPath, const QString &fmt) {
  const QString low = fmt.toLower();
  if (low == "png" || low == "bmp") {
    return img.save(outPath, low.toUpper().toLatin1().constData());
  }
  if (low == "jpg" || low == "jpeg") {
    return img.save(outPath, "JPG", 92);
  }
  if (low == "webp") {
    if (img.save(outPath, "WEBP", 90)) return true;
    // Fallback to FFmpeg libwebp if Qt WebP plugin isn't installed
    QTemporaryFile tmp(QDir::tempPath() + "/ffchan_docimg_XXXXXX.png");
    if (tmp.open()) {
      const QString tmpName = tmp.fileName();
      tmp.close();
      if (img.save(tmpName, "PNG")) {
        QProcess proc;
        proc.start(resolvedFFmpegPath(),
                   QStringList() << "-y" << "-i" << tmpName << "-c:v" << "libwebp" << "-quality" << "90" << outPath);
        return proc.waitForFinished(15000) && proc.exitCode() == 0;
      }
    }
  }
  return img.save(outPath);
}

QImage stitchPagesVertically(const QList<QImage> &pages) {
  if (pages.isEmpty()) return {};
  if (pages.size() == 1) return pages.first();

  int maxW = 0;
  int totalH = 0;
  const int gap = 16;
  for (const QImage &p : pages) {
    maxW = qMax(maxW, p.width());
    totalH += p.height();
  }
  totalH += gap * (pages.size() - 1);

  QImage combined(maxW, totalH, QImage::Format_RGB32);
  combined.fill(QColor("#E8ECF4"));
  QPainter painter(&combined);
  int y = 0;
  for (const QImage &p : pages) {
    painter.drawImage((maxW - p.width()) / 2, y, p);
    y += p.height() + gap;
  }
  painter.end();
  return combined;
}

// ===== Pure C++ Native OOXML / ODF / PDF Parsers & Writers (Zero LibreOffice Required!) =====

QString xmlColumnToIndexHelper(const QString &cellRef) {
  QString col;
  for (QChar c : cellRef) {
    if (c.isLetter()) col += c.toUpper();
    else break;
  }
  return col;
}

int colLettersToZeroBased(const QString &letters) {
  int idx = 0;
  for (QChar c : letters) {
    idx = idx * 26 + (c.unicode() - 'A' + 1);
  }
  return qMax(0, idx - 1);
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

bool extractDocxToHtmlAndText(const QString &docxPath, QString &htmlOut, QString &plainOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(docxPath, entries) || !entries.contains("word/document.xml")) {
    return false;
  }
  QXmlStreamReader xml(entries["word/document.xml"]);
  htmlOut = QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                           "<style>body{font-family:sans-serif;line-height:1.6;padding:24px;}p{margin:6px 0;}table{border-collapse:collapse;width:100%;margin:10px 0;}td,th{border:1px solid #d0d7de;padding:6px 8px;}</style></head><body>");
  QString currentPara;
  bool inPara = false;
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const QString name = xml.name().toString();
      if (name == "p") {
        inPara = true;
        currentPara.clear();
      } else if (name == "t" && inPara) {
        currentPara += xml.readElementText();
      } else if (name == "br" && inPara) {
        currentPara += '\n';
      } else if (name == "tab" && inPara) {
        currentPara += '\t';
      }
    } else if (xml.isEndElement() && xml.name().toString() == "p") {
      inPara = false;
      plainOut += currentPara + '\n';
      htmlOut += QStringLiteral("<p>%1</p>\n").arg(currentPara.toHtmlEscaped().replace('\n', QStringLiteral("<br>")));
    }
  }
  htmlOut += QStringLiteral("</body></html>");
  return true;
}

bool extractPptxToHtmlAndText(const QString &pptxPath, QString &htmlOut, QString &plainOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(pptxPath, entries)) return false;

  QList<QPair<int, QString>> slides;
  QRegularExpression re(QStringLiteral("^ppt/slides/slide(\\d+)\\.xml$"));
  for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
    const auto m = re.match(it.key());
    if (m.hasMatch()) slides.append({m.captured(1).toInt(), it.key()});
  }
  if (slides.isEmpty()) return false;
  std::sort(slides.begin(), slides.end(), [](const auto &a, const auto &b) { return a.first < b.first; });

  htmlOut = QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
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
        if (!para.trimmed().isEmpty()) lines << para.trimmed();
      }
    }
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

bool extractXlsxToRows(const QString &xlsxPath, QList<QStringList> &rowsOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(xlsxPath, entries)) return false;

  QStringList sharedStrings;
  if (entries.contains("xl/sharedStrings.xml")) {
    QXmlStreamReader ss(entries["xl/sharedStrings.xml"]);
    QString current;
    bool inSi = false;
    while (!ss.atEnd()) {
      ss.readNext();
      if (ss.isStartElement() && ss.name().toString() == "si") {
        inSi = true;
        current.clear();
      } else if (ss.isStartElement() && ss.name().toString() == "t" && inSi) {
        current += ss.readElementText();
      } else if (ss.isEndElement() && ss.name().toString() == "si") {
        inSi = false;
        sharedStrings << current;
      }
    }
  }

  QString sheetKey;
  if (entries.contains("xl/worksheets/sheet1.xml")) {
    sheetKey = QStringLiteral("xl/worksheets/sheet1.xml");
  } else {
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
      if (it.key().startsWith("xl/worksheets/sheet") && it.key().endsWith(".xml")) {
        sheetKey = it.key();
        break;
      }
    }
  }
  if (sheetKey.isEmpty()) return false;

  QXmlStreamReader sx(entries[sheetKey]);
  QStringList curRow;
  QString cellType;
  int cellCol = 0;
  while (!sx.atEnd()) {
    sx.readNext();
    if (sx.isStartElement()) {
      const QString name = sx.name().toString();
      if (name == "row") {
        curRow.clear();
      } else if (name == "c") {
        const QString ref = sx.attributes().value("r").toString();
        cellType = sx.attributes().value("t").toString();
        cellCol = ref.isEmpty() ? curRow.size() : colLettersToZeroBased(xmlColumnToIndexHelper(ref));
      } else if (name == "v" || name == "t") {
        QString val = sx.readElementText();
        if (cellType == "s") {
          bool ok = false;
          const int idx = val.toInt(&ok);
          if (ok && idx >= 0 && idx < sharedStrings.size()) val = sharedStrings[idx];
        }
        while (curRow.size() <= cellCol) curRow << QString();
        curRow[cellCol] = val;
      }
    } else if (sx.isEndElement() && sx.name().toString() == "row") {
      if (!curRow.isEmpty()) rowsOut << curRow;
    }
  }
  return !rowsOut.isEmpty();
}

bool extractOdfToHtmlAndText(const QString &odfPath, QString &htmlOut, QString &plainOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(odfPath, entries) || !entries.contains("content.xml")) return false;
  QXmlStreamReader xml(entries["content.xml"]);
  htmlOut = QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>body{font-family:sans-serif;line-height:1.6;padding:24px;}</style></head><body>");
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement() && (xml.name().toString() == "p" || xml.name().toString() == "h")) {
      const QString t = xml.readElementText(QXmlStreamReader::IncludeChildElements);
      plainOut += t + '\n';
      htmlOut += QStringLiteral("<p>%1</p>\n").arg(t.toHtmlEscaped());
    }
  }
  htmlOut += QStringLiteral("</body></html>");
  return true;
}

bool writeMinimalDocx(const QString &outPath, const QString &plainText) {
  QString bodyXml;
  const QStringList lines = plainText.split('\n');
  for (const QString &ln : lines) {
    bodyXml += QStringLiteral("<w:p><w:r><w:t xml:space=\"preserve\">%1</w:t></w:r></w:p>").arg(ln.toHtmlEscaped());
  }
  QMap<QString, QByteArray> files;
  files["[Content_Types].xml"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
      "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
      "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
      "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
      "</Types>";
  files["_rels/.rels"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
      "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
      "</Relationships>";
  files["word/document.xml"] =
      QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                     "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                     "<w:body>%1</w:body></w:document>")
          .arg(bodyXml)
          .toUtf8();
  return ZipMini::writeAllEntries(outPath, files);
}

bool writeMinimalXlsx(const QString &outPath, const QList<QStringList> &rows) {
  QString sheetRows;
  for (int r = 0; r < rows.size(); ++r) {
    sheetRows += QStringLiteral("<row r=\"%1\">").arg(r + 1);
    for (int c = 0; c < rows[r].size(); ++c) {
      const QString ref = QStringLiteral("%1%2").arg(colZeroBasedToLetters(c)).arg(r + 1);
      sheetRows += QStringLiteral("<c r=\"%1\" t=\"inlineStr\"><is><t>%2</t></is></c>")
                       .arg(ref, rows[r][c].toHtmlEscaped());
    }
    sheetRows += QStringLiteral("</row>");
  }
  QMap<QString, QByteArray> files;
  files["[Content_Types].xml"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
      "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
      "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
      "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
      "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
      "</Types>";
  files["_rels/.rels"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
      "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
      "</Relationships>";
  files["xl/workbook.xml"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
      "<sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
  files["xl/_rels/workbook.xml.rels"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
      "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
      "</Relationships>";
  files["xl/worksheets/sheet1.xml"] =
      QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                     "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                     "<sheetData>%1</sheetData></worksheet>")
          .arg(sheetRows)
          .toUtf8();
  return ZipMini::writeAllEntries(outPath, files);
}

} // namespace

DocumentService::DocumentService(QObject *parent) : QObject(parent) {
  detectEngines();
}

bool DocumentService::hasPdfRender() const {
#ifdef FFCHAN_HAS_QT_PDF
  return true;
#else
  return !m_pdftoppmPath.isEmpty();
#endif
}

void DocumentService::detectEngines() {
  QString lo = QStandardPaths::findExecutable(QStringLiteral("soffice"));
  if (lo.isEmpty()) lo = QStandardPaths::findExecutable(QStringLiteral("libreoffice"));
#if defined(Q_OS_WIN)
  if (lo.isEmpty()) {
    const QStringList winCandidates = {
        QStringLiteral("C:/Program Files/LibreOffice/program/soffice.exe"),
        QStringLiteral("C:/Program Files (x86)/LibreOffice/program/soffice.exe")};
    for (const QString &c : winCandidates) {
      if (QFileInfo::exists(c)) { lo = c; break; }
    }
  }
#elif defined(Q_OS_MAC)
  if (lo.isEmpty() && QFileInfo::exists(QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice"))) {
    lo = QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice");
  }
#endif

  QString pd = QStandardPaths::findExecutable(QStringLiteral("pandoc"));
#if defined(Q_OS_WIN)
  if (pd.isEmpty()) {
    const QString localApp = qEnvironmentVariable("LOCALAPPDATA");
    const QStringList winPandoc = {
        localApp + QStringLiteral("/Pandoc/pandoc.exe"),
        QStringLiteral("C:/Program Files/Pandoc/pandoc.exe")};
    for (const QString &c : winPandoc) {
      if (QFileInfo::exists(c)) { pd = c; break; }
    }
  }
#endif

  QString ppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));

  if (lo != m_libreOfficePath || pd != m_pandocPath || ppm != m_pdftoppmPath) {
    m_libreOfficePath = std::move(lo);
    m_pandocPath = std::move(pd);
    m_pdftoppmPath = std::move(ppm);
    emit enginesChanged();
  }
}

QStringList DocumentService::allTargetFormats() const {
  return {
      // Documents & Office
      "pdf", "docx", "odt", "rtf", "pptx", "odp", "xlsx", "ods",
      // Markup & Ebook
      "md", "html", "txt", "epub", "rst", "tex", "org", "adoc",
      // Tabular & Structured Data
      "csv", "tsv", "json", "yaml", "xml",
      // Export Pages as Images
      "png", "jpg", "webp"};
}

QStringList DocumentService::supportedInputExtensions() const {
  return {"docx", "doc", "odt", "rtf", "pptx", "ppt", "odp",
          "xlsx", "xls", "ods", "csv", "tsv", "pdf",
          "md", "markdown", "txt", "html", "htm", "epub",
          "rst", "tex", "org", "adoc", "json", "yaml", "yml", "xml"};
}

bool DocumentService::isImageTarget(const QString &targetExt) const {
  const QString e = targetExt.toLower();
  return e == "png" || e == "jpg" || e == "jpeg" || e == "webp";
}

QStringList DocumentService::compatibleTargets(const QString &inputPathOrExt) const {
  if (inputPathOrExt.trimmed().isEmpty()) {
    return allTargetFormats();
  }

  QString ext = inputPathOrExt.contains('.')
                    ? QFileInfo(inputPathOrExt).suffix().toLower()
                    : inputPathOrExt.toLower();

  if (ext == "pptx" || ext == "ppt" || ext == "odp") {
    return {"pdf", "png", "jpg", "webp", "pptx", "odp", "html", "txt"};
  }
  if (ext == "xlsx" || ext == "xls" || ext == "ods") {
    return {"pdf", "png", "jpg", "webp", "xlsx", "ods", "csv", "tsv", "html", "md", "txt", "json", "yaml"};
  }
  if (ext == "docx" || ext == "doc" || ext == "odt" || ext == "rtf") {
    return {"pdf", "png", "jpg", "webp", "docx", "odt", "rtf", "html", "md", "txt", "epub", "rst", "tex"};
  }
  if (ext == "csv" || ext == "tsv") {
    return {"csv", "tsv", "json", "yaml", "md", "html", "docx", "pdf", "png", "jpg", "webp", "txt", "xlsx", "ods"};
  }
  if (ext == "json" || ext == "yaml" || ext == "yml") {
    return {"json", "yaml", "csv", "md", "html", "pdf", "png", "jpg", "webp", "txt"};
  }
  if (ext == "md" || ext == "markdown" || ext == "html" || ext == "htm" ||
      ext == "txt" || ext == "rst" || ext == "tex" || ext == "org" || ext == "adoc" || ext == "epub" || ext == "xml") {
    return {"pdf", "png", "jpg", "webp", "html", "md", "txt", "docx", "odt", "rtf", "epub", "rst", "tex", "org", "adoc"};
  }
  if (ext == "pdf") {
    return {"png", "jpg", "webp", "docx", "odt", "html", "md", "txt"};
  }
  return allTargetFormats();
}

QString DocumentService::readTextPreview(const QString &filePath, int maxChars) const {
  static const QStringList textLike = {
      "txt", "md", "markdown", "csv", "tsv", "json", "yaml", "yml",
      "html", "htm", "xml", "rst", "tex", "org", "adoc", "rtf"};
  const QString ext = QFileInfo(filePath).suffix().toLower();
  if (!textLike.contains(ext)) return QString();

  QFile f(filePath);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
  QTextStream ts(&f);
  QString content = ts.read(maxChars);
  if (!ts.atEnd()) content += QStringLiteral("\n\n... (已截断预览)");
  return content;
}

QString DocumentService::suggestOutputPath(const QString &inputPath, const QString &targetExt) const {
  if (inputPath.isEmpty()) return QString();
  QFileInfo info(inputPath);
  QString clean = targetExt.startsWith('.') ? targetExt.mid(1) : targetExt;
  return QDir::fromNativeSeparators(
      info.dir().filePath(QStringLiteral("%1_out.%2").arg(info.completeBaseName(), clean)));
}

bool DocumentService::tryRenderPdfToImages(const QString &pdfPath,
                                           const QString &outPath,
                                           const QString &imgFormat,
                                           int dpi,
                                           bool stitchLongImage,
                                           QString &errorOut) const {
  const int safeDpi = qBound(72, dpi, 400);
  QList<QImage> pages;

#ifdef FFCHAN_HAS_QT_PDF
  QPdfDocument pdf;
  if (pdf.load(pdfPath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
    const int count = pdf.pageCount();
    const double scale = safeDpi / 72.0;
    for (int i = 0; i < count; ++i) {
      const QSizeF ptSize = pdf.pagePointSize(i);
      const QSize pxSize(qMax(1, qRound(ptSize.width() * scale)),
                         qMax(1, qRound(ptSize.height() * scale)));
      QImage rendered = pdf.render(i, pxSize);
      if (!rendered.isNull()) {
        // Ensure white paper background
        QImage pageImg(rendered.size(), QImage::Format_RGB32);
        pageImg.fill(Qt::white);
        QPainter p(&pageImg);
        p.drawImage(0, 0, rendered);
        p.end();
        pages << pageImg;
      }
    }
  }
#endif

  if (pages.isEmpty() && !m_pdftoppmPath.isEmpty()) {
    QTemporaryDir tmpDir;
    if (tmpDir.isValid()) {
      const QString prefix = QDir(tmpDir.path()).filePath(QStringLiteral("page"));
      QProcess proc;
      proc.start(m_pdftoppmPath,
                 QStringList() << QStringLiteral("-png")
                               << QStringLiteral("-r") << QString::number(safeDpi)
                               << pdfPath << prefix);
      if (proc.waitForFinished(45000) && proc.exitCode() == 0) {
        QStringList files = QDir(tmpDir.path()).entryList(QStringList() << "page-*.png", QDir::Files, QDir::Name);
        for (const QString &fn : files) {
          QImage img(QDir(tmpDir.path()).filePath(fn));
          if (!img.isNull()) pages << img;
        }
      }
    }
  }

  if (pages.isEmpty()) {
    errorOut = QStringLiteral("无法将 PDF 渲染为图片");
    return false;
  }

  if (stitchLongImage || pages.size() == 1) {
    QImage finalImg = stitchPagesVertically(pages);
    if (!saveImageWithFormat(finalImg, outPath, imgFormat)) {
      errorOut = QStringLiteral("图片写入失败");
      return false;
    }
    return true;
  }

  // Multi-page export: save each page as <base>_page01.<ext>, <base>_page02.<ext> ...
  QFileInfo outInfo(outPath);
  const QDir dir = outInfo.dir();
  const QString base = outInfo.completeBaseName();
  const QString ext = imgFormat.toLower();
  bool firstSaved = false;
  for (int i = 0; i < pages.size(); ++i) {
    const QString pagePath = dir.filePath(QStringLiteral("%1_p%2.%3")
                                              .arg(base)
                                              .arg(i + 1, 2, 10, QLatin1Char('0'))
                                              .arg(ext));
    if (saveImageWithFormat(pages[i], pagePath, ext)) {
      firstSaved = true;
    }
  }
  if (!firstSaved) {
    errorOut = QStringLiteral("分页图片保存失败");
    return false;
  }
  return true;
}

bool DocumentService::tryNativeConvert(const QString &inPath,
                                       const QString &inExt,
                                       const QString &outPath,
                                       const QString &outExt,
                                       QString &errorOut) const {
  auto readAllText = [&](QString &text) {
    QFile f(inPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      errorOut = QStringLiteral("无法读取源文件");
      return false;
    }
    text = QString::fromUtf8(f.readAll());
    return true;
  };
  auto writeAllText = [&](const QString &text) {
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
      errorOut = QStringLiteral("无法写入目标文件");
      return false;
    }
    f.write(text.toUtf8());
    return true;
  };

  if (inExt == "csv" || inExt == "tsv") {
    if (outExt == "csv" || outExt == "tsv" || outExt == "json" || outExt == "yaml" ||
        outExt == "md" || outExt == "html" || outExt == "pdf" || outExt == "txt" ||
        outExt == "xlsx" || outExt == "docx") {
      QString text;
      if (!readAllText(text)) return false;
      const auto rows = parseDelimited(text, inExt == "tsv" ? '\t' : ',');

      if (outExt == "csv") return writeAllText(serializeDelimited(rows, ','));
      if (outExt == "tsv" || outExt == "txt") return writeAllText(serializeDelimited(rows, '\t'));
      if (outExt == "md") return writeAllText(rowsToMarkdownTable(rows));
      if (outExt == "html") return writeAllText(rowsToHtmlTable(rows));
      if (outExt == "xlsx") return writeMinimalXlsx(outPath, rows);
      if (outExt == "docx") return writeMinimalDocx(outPath, rowsToMarkdownTable(rows));
      if (outExt == "pdf") {
        QTextDocument doc;
        doc.setHtml(rowsToHtmlTable(rows));
        return renderTextDocToPdf(doc, outPath);
      }
      if (outExt == "json" || outExt == "yaml") {
        QJsonArray arr;
        if (rows.size() >= 2) {
          const QStringList &headers = rows.first();
          for (int r = 1; r < rows.size(); ++r) {
            QJsonObject obj;
            for (int c = 0; c < headers.size(); ++c) {
              obj.insert(headers[c], c < rows[r].size() ? rows[r][c] : QString());
            }
            arr.append(obj);
          }
        }
        if (outExt == "json") {
          return writeAllText(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)));
        }
        YAML::Emitter em;
        em << jsonToYaml(arr);
        return writeAllText(QString::fromStdString(em.c_str()) + '\n');
      }
    }
  }

  if (inExt == "json" || inExt == "yaml" || inExt == "yml") {
    if (outExt == "json" || outExt == "yaml" || outExt == "txt" || outExt == "md" ||
        outExt == "html" || outExt == "pdf" || outExt == "csv") {
      QString text;
      if (!readAllText(text)) return false;

      QJsonValue parsed;
      if (inExt == "json") {
        const QJsonDocument jdoc = QJsonDocument::fromJson(text.toUtf8());
        if (jdoc.isNull()) { errorOut = QStringLiteral("JSON 格式解析失败"); return false; }
        parsed = jdoc.isArray() ? QJsonValue(jdoc.array()) : QJsonValue(jdoc.object());
      } else {
        try {
          parsed = yamlToJson(YAML::Load(text.toStdString()));
        } catch (const std::exception &e) {
          errorOut = QString::fromUtf8(e.what());
          return false;
        }
      }

      if (outExt == "json") {
        QJsonDocument outDoc = parsed.isArray() ? QJsonDocument(parsed.toArray()) : QJsonDocument(parsed.toObject());
        return writeAllText(QString::fromUtf8(outDoc.toJson(QJsonDocument::Indented)));
      }
      if (outExt == "yaml") {
        YAML::Emitter em;
        em << jsonToYaml(parsed);
        return writeAllText(QString::fromStdString(em.c_str()) + '\n');
      }
      if (outExt == "csv" && parsed.isArray()) {
        const QJsonArray arr = parsed.toArray();
        QStringList headers;
        for (const auto &v : arr) {
          if (v.isObject()) {
            for (const QString &k : v.toObject().keys()) {
              if (!headers.contains(k)) headers << k;
            }
          }
        }
        QList<QStringList> rows;
        rows << headers;
        for (const auto &v : arr) {
          QStringList row;
          const QJsonObject obj = v.toObject();
          for (const QString &h : headers) row << obj.value(h).toVariant().toString();
          rows << row;
        }
        return writeAllText(serializeDelimited(rows, ','));
      }
      QString formatted = (inExt == "json")
                              ? QString::fromUtf8((parsed.isArray() ? QJsonDocument(parsed.toArray())
                                                                    : QJsonDocument(parsed.toObject()))
                                                      .toJson(QJsonDocument::Indented))
                              : text;
      if (outExt == "txt") return writeAllText(formatted);
      if (outExt == "md") return writeAllText(QStringLiteral("```%1\n%2\n```\n").arg(inExt, formatted));
      if (outExt == "html") {
        return writeAllText(QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                                .arg(formatted.toHtmlEscaped()));
      }
      if (outExt == "pdf") {
        QTextDocument doc;
        doc.setPlainText(formatted);
        return renderTextDocToPdf(doc, outPath);
      }
    }
  }

  if (inExt == "md" || inExt == "markdown" || inExt == "html" || inExt == "htm" || inExt == "txt" || inExt == "xml") {
    if (outExt == "html" || outExt == "pdf" || outExt == "txt" || outExt == "md" || outExt == "docx") {
      QString text;
      if (!readAllText(text)) return false;

      QTextDocument doc;
      if (inExt == "md" || inExt == "markdown") doc.setMarkdown(text);
      else if (inExt == "html" || inExt == "htm") doc.setHtml(text);
      else doc.setPlainText(text);

      if (outExt == "pdf") return renderTextDocToPdf(doc, outPath);
      if (outExt == "html") return writeAllText(doc.toHtml());
      if (outExt == "txt") return writeAllText(doc.toPlainText());
      if (outExt == "md") return writeAllText(doc.toMarkdown());
      if (outExt == "docx") return writeMinimalDocx(outPath, doc.toPlainText());
    }
  }

  // Native pure-C++ OOXML (.docx / .pptx / .xlsx) & ODF (.odt / .ods / .odp) parsing (zero LibreOffice!)
  if (inExt == "docx" || inExt == "pptx" || inExt == "odt" || inExt == "odp") {
    QString html, plain;
    bool extracted = false;
    if (inExt == "docx") extracted = extractDocxToHtmlAndText(inPath, html, plain);
    else if (inExt == "pptx") extracted = extractPptxToHtmlAndText(inPath, html, plain);
    else extracted = extractOdfToHtmlAndText(inPath, html, plain);

    if (extracted) {
      if (outExt == "html") return writeAllText(html);
      if (outExt == "txt" || outExt == "md") return writeAllText(plain);
      if (outExt == "docx") return writeMinimalDocx(outPath, plain);
      if (outExt == "pdf") {
        QTextDocument doc;
        doc.setHtml(html);
        return renderTextDocToPdf(doc, outPath);
      }
    }
  }

  if (inExt == "xlsx") {
    QList<QStringList> rows;
    if (extractXlsxToRows(inPath, rows)) {
      if (outExt == "csv") return writeAllText(serializeDelimited(rows, ','));
      if (outExt == "tsv" || outExt == "txt") return writeAllText(serializeDelimited(rows, '\t'));
      if (outExt == "md") return writeAllText(rowsToMarkdownTable(rows));
      if (outExt == "html") return writeAllText(rowsToHtmlTable(rows));
      if (outExt == "xlsx") return writeMinimalXlsx(outPath, rows);
      if (outExt == "pdf") {
        QTextDocument doc;
        doc.setHtml(rowsToHtmlTable(rows));
        return renderTextDocToPdf(doc, outPath);
      }
      if (outExt == "json" || outExt == "yaml") {
        QJsonArray arr;
        if (rows.size() >= 2) {
          const QStringList &headers = rows.first();
          for (int r = 1; r < rows.size(); ++r) {
            QJsonObject obj;
            for (int c = 0; c < headers.size(); ++c) {
              obj.insert(headers[c], c < rows[r].size() ? rows[r][c] : QString());
            }
            arr.append(obj);
          }
        }
        if (outExt == "json") return writeAllText(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)));
        YAML::Emitter em;
        em << jsonToYaml(arr);
        return writeAllText(QString::fromStdString(em.c_str()) + '\n');
      }
    }
  }

#ifdef FFCHAN_HAS_QT_PDF
  // Native PDF text extraction via Qt6::Pdf (zero LibreOffice!)
  if (inExt == "pdf" && (outExt == "txt" || outExt == "md" || outExt == "html" || outExt == "docx")) {
    QString allText;
    // Prefer pdftotext when available (avoids PDFium per-glyph line breaks on QPdfWriter PDFs)
    const QString pdftotextBin = QStandardPaths::findExecutable(QStringLiteral("pdftotext"));
    if (!pdftotextBin.isEmpty()) {
      QProcess proc;
      proc.start(pdftotextBin, QStringList() << QStringLiteral("-enc") << QStringLiteral("UTF-8")
                                             << inPath << QStringLiteral("-"));
      if (proc.waitForFinished(15000) && proc.exitCode() == 0) {
        allText = QString::fromUtf8(proc.readAllStandardOutput());
      }
    }
    if (allText.trimmed().isEmpty()) {
      QPdfDocument pdf;
      if (pdf.load(inPath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
        for (int i = 0; i < pdf.pageCount(); ++i) {
          QString pageText = pdf.getAllText(i).text();
          pageText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
          pageText.replace(QLatin1Char('\r'), QLatin1Char('\n'));
          const QStringList rawLines = pageText.split(QLatin1Char('\n'));
          int nonEmpty = 0;
          int singleChar = 0;
          for (const QString &ln : rawLines) {
            const QString t = ln.trimmed();
            if (!t.isEmpty()) {
              ++nonEmpty;
              if (t.size() == 1) ++singleChar;
            }
          }
          if (nonEmpty >= 8 && singleChar * 5 >= nonEmpty * 3) {
            QString joined;
            for (const QString &ln : rawLines) {
              if (ln.isEmpty()) {
                if (!joined.endsWith(QLatin1Char('\n'))) joined += QLatin1Char('\n');
              } else {
                joined += ln;
              }
            }
            pageText = joined;
          }
          allText += pageText + QStringLiteral("\n\n");
        }
      }
    }
    if (!allText.trimmed().isEmpty()) {
      if (outExt == "txt" || outExt == "md") return writeAllText(allText);
      if (outExt == "docx") return writeMinimalDocx(outPath, allText);
      if (outExt == "html") {
        return writeAllText(QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                                .arg(allText.toHtmlEscaped()));
      }
    }
  }
#endif

  return false;
}

bool DocumentService::tryPandocConvert(const QString &inPath,
                                       const QString &outPath,
                                       QString &errorOut) const {
  if (m_pandocPath.isEmpty()) return false;
  QProcess proc;
  proc.start(m_pandocPath, QStringList() << inPath << QStringLiteral("-o") << outPath);
  if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
    errorOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    return false;
  }
  return QFileInfo::exists(outPath);
}

bool DocumentService::tryLibreOfficeConvert(const QString &inPath,
                                            const QString &outPath,
                                            const QString &outExt,
                                            QString &errorOut) const {
  if (m_libreOfficePath.isEmpty()) return false;

  QTemporaryDir tmpDir;
  if (!tmpDir.isValid()) return false;

  QProcess proc;
  proc.start(m_libreOfficePath,
             QStringList() << QStringLiteral("--headless")
                           << QStringLiteral("--convert-to") << outExt
                           << QStringLiteral("--outdir") << tmpDir.path()
                           << inPath);
  if (!proc.waitForFinished(60000) || proc.exitCode() != 0) {
    errorOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    return false;
  }

  const QString expected =
      QDir(tmpDir.path()).filePath(QFileInfo(inPath).completeBaseName() + "." + outExt);
  if (!QFileInfo::exists(expected)) {
    errorOut = QStringLiteral("LibreOffice 未生成预期输出文件");
    return false;
  }

  QFile::remove(outPath);
  if (!QFile::copy(expected, outPath)) {
    errorOut = QStringLiteral("无法移动到目标输出路径");
    return false;
  }
  return true;
}

QVariantMap DocumentService::convertDocument(const QString &inputPath,
                                             const QString &outputPath,
                                             const QVariantMap &opts) const {
  QVariantMap res;
  res["ok"] = false;

  if (inputPath.isEmpty() || !QFileInfo::exists(inputPath)) {
    res["message"] = QStringLiteral("输入文档不存在");
    return res;
  }
  if (outputPath.isEmpty()) {
    res["message"] = QStringLiteral("输出路径不能为空");
    return res;
  }

  const QString inExt = QFileInfo(inputPath).suffix().toLower();
  const QString outExt = QFileInfo(outputPath).suffix().toLower();
  QString err;

  // Special pipeline: Export ANY Document / PDF -> Image (PNG / JPG / WebP)
  if (isImageTarget(outExt)) {
    const int dpi = opts.value("dpi", 150).toInt();
    const bool stitch = opts.value("stitchLongImage", true).toBool();

    if (inExt == "pdf") {
      if (tryRenderPdfToImages(inputPath, outputPath, outExt, dpi, stitch, err)) {
        res["ok"] = true;
        res["engine"] = QStringLiteral("PDF Render");
        res["message"] = stitch ? QStringLiteral("已导出为长图") : QStringLiteral("已按页导出为图片");
        return res;
      }
      res["message"] = err;
      return res;
    }

    // For non-PDF docs: convert to intermediate temp PDF first, then render to images!
    QTemporaryFile tmpPdf(QDir::tempPath() + "/ffchan_doc2img_XXXXXX.pdf");
    if (tmpPdf.open()) {
      const QString pdfPath = tmpPdf.fileName();
      tmpPdf.close();

      QVariantMap pdfRes = convertDocument(inputPath, pdfPath, {});
      if (pdfRes.value("ok").toBool()) {
        if (tryRenderPdfToImages(pdfPath, outputPath, outExt, dpi, stitch, err)) {
          res["ok"] = true;
          res["engine"] = pdfRes.value("engine").toString() + QStringLiteral(" + Render");
          res["message"] = stitch ? QStringLiteral("已导出为长图") : QStringLiteral("已按页导出为图片");
          return res;
        }
      } else {
        err = pdfRes.value("message").toString();
      }
    }
    res["message"] = err.isEmpty() ? QStringLiteral("文档导出图片失败") : err;
    return res;
  }

  // 1. Native fast path
  if (tryNativeConvert(inputPath, inExt, outputPath, outExt, err)) {
    res["ok"] = true;
    res["engine"] = QStringLiteral("Native");
    res["message"] = QStringLiteral("转换完成 · 内置引擎");
    return res;
  }

  // 2. Pandoc for markup / ebook / docx / odt / rtf / rst / tex / org / adoc
  static const QStringList pandocFriendly = {
      "md", "markdown", "html", "htm", "docx", "odt", "epub", "rst", "tex", "org", "adoc", "rtf", "txt"};
  if (hasPandoc() && pandocFriendly.contains(inExt) && pandocFriendly.contains(outExt)) {
    if (tryPandocConvert(inputPath, outputPath, err)) {
      res["ok"] = true;
      res["engine"] = QStringLiteral("Pandoc");
      res["message"] = QStringLiteral("转换完成 · Pandoc");
      return res;
    }
  }

  // 3. Pandoc -> HTML -> Native PDF (so docx/epub/rst/org/tex can export PDF even without LibreOffice!)
  if (outExt == "pdf" && hasPandoc() && pandocFriendly.contains(inExt)) {
    QTemporaryFile tmpHtml(QDir::tempPath() + "/ffchan_pd_XXXXXX.html");
    if (tmpHtml.open()) {
      const QString htmlPath = tmpHtml.fileName();
      tmpHtml.close();
      if (tryPandocConvert(inputPath, htmlPath, err)) {
        QFile hf(htmlPath);
        if (hf.open(QIODevice::ReadOnly | QIODevice::Text)) {
          QTextDocument doc;
          doc.setHtml(QString::fromUtf8(hf.readAll()));
          if (renderTextDocToPdf(doc, outputPath)) {
            res["ok"] = true;
            res["engine"] = QStringLiteral("Pandoc + PDF");
            res["message"] = QStringLiteral("转换完成 · Pandoc + PDF");
            return res;
          }
        }
      }
    }
  }

  // 4. LibreOffice headless for Office binary formats (PPT/Word/Excel/PDF)
  if (hasLibreOffice()) {
    if (tryLibreOfficeConvert(inputPath, outputPath, outExt, err)) {
      res["ok"] = true;
      res["engine"] = QStringLiteral("LibreOffice");
      res["message"] = QStringLiteral("转换完成 · LibreOffice");
      return res;
    }
  }

  if (!err.isEmpty()) {
    res["message"] = err;
  } else if (inExt == "ppt" || inExt == "pptx" || inExt == "odp" ||
             inExt == "xls" || inExt == "xlsx" || inExt == "ods" ||
             inExt == "doc" || inExt == "pdf" || outExt == "pptx" || outExt == "xlsx") {
    res["message"] = QStringLiteral("该办公二进制格式需要系统安装 LibreOffice 支持");
  } else {
    res["message"] = QStringLiteral("暂不支持从 .%1 直接转换到 .%2").arg(inExt, outExt);
  }
  return res;
}

} // namespace FFChan
