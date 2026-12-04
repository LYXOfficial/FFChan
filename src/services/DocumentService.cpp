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

namespace FFChan {

namespace {

bool isExcelOoxml(const QString &ext);
bool isOdfExcel(const QString &ext);

constexpr qint64 kMaxTextInputBytes = 64LL * 1024 * 1024;
constexpr qint64 kMaxXlsxCollectedRows = 200000;
constexpr int kMaxXlsxColumns = 16384;           // XFD is the last usable xlsx column
constexpr qint64 kMaxXlsxDeclaredRows = 1048576; // xlsx row limit
constexpr qint64 kMaxStitchPixels = 200LL * 1000 * 1000;

// Quotes one argument for POSIX sh so paths containing quotes/backslashes cannot break out of
// `sh -c` scripts (docs review D19).
QString shellSingleQuote(const QString &value) {
  QString out = value;
  out.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
  return QLatin1Char('\'') + out + QLatin1Char('\'');
}

// XML 1.0 forbids most C0 control characters; strip them before escaping so a TXT/CSV payload
// can never produce an unreadable OOXML part (docs review D24).
QString xmlSafeText(const QString &text) {
  QString out;
  out.reserve(text.size());
  for (const QChar ch : text) {
    const ushort u = ch.unicode();
    if ((u < 0x20 && u != 0x09 && u != 0x0A && u != 0x0D) || u == 0xFFFE || u == 0xFFFF)
      continue;
    out += ch;
  }
  return out;
}

QString xmlEscapeText(const QString &text) { return xmlSafeText(text).toHtmlEscaped(); }

// Whitelist-ish HTML sanitizer for untrusted EPUB/XHTML bodies that are written straight to a
// user-visible .html file: drop active content (scripts, event handlers, javascript: URLs,
// iframes/objects/embeds/meta refresh). Plain tags/styles are kept so formatting survives
// (docs review D13).
QString sanitizeHtmlFragment(const QString &html) {
  QString out = html;
  static const QRegularExpression scriptRe(QStringLiteral("<script\\b[^>]*>[\\s\\S]*?</script\\s*>"),
                                           QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression iframeRe(QStringLiteral("<iframe\\b[^>]*>[\\s\\S]*?</iframe\\s*>"),
                                           QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression objectRe(QStringLiteral("<object\\b[^>]*>[\\s\\S]*?</object\\s*>"),
                                           QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression noscriptRe(QStringLiteral("<noscript\\b[^>]*>[\\s\\S]*?</noscript\\s*>"),
                                             QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression templateRe(QStringLiteral("<template\\b[^>]*>[\\s\\S]*?</template\\s*>"),
                                             QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression voidActiveRe(QStringLiteral("<(?:embed|meta|link|base|param|source|track)\\b[^>]*>"),
                                               QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression formTagRe(QStringLiteral("</?form\\b[^>]*>"),
                                            QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression eventAttrRe(QStringLiteral("\\son[a-zA-Z]+\\s*=\\s*(?:\"[^\"]*\"|'[^']*'|[^\\s>]+)"),
                                              QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression jsUrlRe(
      QStringLiteral(
          "(?:href|src|action)\\s*=\\s*(?:\"\\s*javascript:[^\"]*\"|'\\s*javascript:[^']*'|javascript:[^\\s>]+)"),
      QRegularExpression::CaseInsensitiveOption);
  out.remove(scriptRe);
  out.remove(iframeRe);
  out.remove(objectRe);
  out.remove(noscriptRe);
  out.remove(templateRe);
  out.remove(voidActiveRe);
  out.remove(formTagRe);
  out.remove(eventAttrRe);
  out.remove(jsUrlRe);
  out.replace(QStringLiteral("javascript:"), QString(), Qt::CaseInsensitive);
  return out;
}

// Namespace/local-name aware attribute lookup. QXmlStreamAttributes::value("val") matches the
// *qualified* name only, so <w:val> would never be found (docs review R3-P1-02/DOCE3-18).
QString localAttribute(const QXmlStreamReader &xml, const char *localName) {
  const QLatin1String wanted(localName);
  for (const QXmlStreamAttribute &attr : xml.attributes()) {
    if (attr.name() == wanted)
      return attr.value().toString();
  }
  return QString();
}

bool isExecutableFile(const QString &path) {
  const QFileInfo fi(path);
  if (!fi.exists() || !fi.isFile())
    return false;
#if defined(Q_OS_WIN)
  return true;
#else
  return fi.isExecutable();
#endif
}

// Expands {n} / {n:0Nd} tokens in a page-index replacement template (same syntax as
// Sysfetch::formatIndexedStem) with the given 1-based page index.
QString expandPageIndexToken(const QString &replacement, int index) {
  static const QRegularExpression tokenRe(QStringLiteral("\\{n(?::0([0-9]+)d)?\\}"));
  QString out;
  int last = 0;
  QRegularExpressionMatchIterator it = tokenRe.globalMatch(replacement);
  while (it.hasNext()) {
    const QRegularExpressionMatch m = it.next();
    out += replacement.mid(last, m.capturedStart() - last);
    if (m.captured(1).isEmpty()) {
      out += QString::number(index);
    } else {
      const int width = qBound(1, m.captured(1).toInt(), 12);
      out += QString::number(index).rightJustified(width, QLatin1Char('0'));
    }
    last = m.capturedEnd();
  }
  out += replacement.mid(last);
  return out;
}

// Builds the per-page stem from the user's indexed-naming rule. Returns an empty string when the
// rule is empty/invalid (or collapses to nothing), so the caller keeps the legacy "<base>_pNN"
// naming. Path separators are stripped so a replacement can never escape the target directory.
QString indexedPageStem(const QString &baseStem, int index, const QString &pattern, const QString &replacement) {
  if (pattern.isEmpty() || replacement.isEmpty())
    return QString();
  const QRegularExpression re(pattern);
  if (!re.isValid())
    return QString();
  const int safeIndex = index > 0 ? index : 1;
  QString out = baseStem;
  out.replace(re, expandPageIndexToken(replacement, safeIndex));
  out.remove(QLatin1Char('/'));
  out.remove(QLatin1Char('\\'));
  out = out.trimmed();
  return out;
}

QString stagingPathForOutput(const QString &finalPath) {
  static std::atomic<quint64> sequence{0};
  const QFileInfo fi(finalPath);
  const QString base = fi.completeBaseName().isEmpty() ? QStringLiteral("output") : fi.completeBaseName();
  const QString suffix = fi.suffix().isEmpty() ? QString() : QLatin1Char('.') + fi.suffix();
  const QString tmpName = QStringLiteral(".%1.ffchan-%2-%3%4")
                              .arg(base)
                              .arg(QCoreApplication::applicationPid())
                              .arg(++sequence)
                              .arg(suffix);
  return fi.dir().filePath(tmpName);
}

QByteArray readFilePrefix(const QString &path, qint64 maxBytes) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly))
    return {};
  return f.read(maxBytes);
}

QByteArray readFileSuffix(const QString &path, qint64 maxBytes) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly))
    return {};
  const qint64 size = f.size();
  if (size <= 0)
    return {};
  const qint64 want = qMin(size, maxBytes);
  if (!f.seek(size - want))
    return {};
  return f.read(want);
}

bool looksLikeZipArchive(const QByteArray &head, const QByteArray &tail) {
  if (!head.startsWith(QByteArrayLiteral("PK\x03\x04")) && !head.startsWith(QByteArrayLiteral("PK\x05\x06")))
    return false;
  return tail.contains(QByteArrayLiteral("PK\x05\x06"));
}

bool looksLikePdfDocument(const QByteArray &head, const QByteArray &tail) {
  if (!head.startsWith(QByteArrayLiteral("%PDF-")))
    return false;
  // A truncated/partial PDF (e.g. 16 bytes of "%PDF-1.4\npartial") has no EOF marker.
  return tail.contains(QByteArrayLiteral("%%EOF"));
}

bool looksLikeRtfDocument(const QByteArray &head) {
  return head.startsWith(QByteArrayLiteral("{\\rtf")) ||
         head.startsWith(QByteArray("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8));
}

// Validates a staged engine output before it is allowed to replace the user's target file.
// This is the "exists() means success" fix: stale/empty/garbage/truncated outputs are rejected
// (docs review R3-P1-04, D16, DOCE3-01).
bool validateConvertedOutput(const QString &path, const QString &outExt, QString &errorOut) {
  const QFileInfo fi(path);
  if (!fi.exists() || !fi.isFile()) {
    errorOut = QStringLiteral("转换引擎未生成输出文件");
    return false;
  }
  if (fi.size() <= 0) {
    errorOut = QStringLiteral("转换引擎生成的输出文件为空");
    return false;
  }
  const QString ext = outExt.toLower();
  static const QStringList zipTargets = {"docx", "docm", "dotx", "dotm", "xlsx", "xlsm", "xltx", "xltm",
                                         "xlam", "xlsb", "pptx", "pptm", "ppsx", "ppsm", "potx", "potm",
                                         "ppam", "sldx", "sldm", "odt",  "ott",  "fodt", "ods",  "ots",
                                         "fods", "odp",  "otp",  "fodp", "epub", "xps",  "oxps"};
  if (ext == QLatin1String("pdf")) {
    if (!looksLikePdfDocument(readFilePrefix(path, 16), readFileSuffix(path, 2048))) {
      errorOut = QStringLiteral("输出不是有效的 PDF 文件（可能被截断或引擎未真正写入）");
      return false;
    }
    return true;
  }
  if (zipTargets.contains(ext)) {
    if (!looksLikeZipArchive(readFilePrefix(path, 16), readFileSuffix(path, 65557))) {
      errorOut = QStringLiteral("输出不是有效的 OOXML/ODF/EPUB 压缩包（可能被截断）");
      return false;
    }
    return true;
  }
  if (ext == QLatin1String("doc") || ext == QLatin1String("rtf") || ext == QLatin1String("wps") ||
      ext == QLatin1String("ofd")) {
    if (!looksLikeRtfDocument(readFilePrefix(path, 16))) {
      errorOut = QStringLiteral("输出不是有效的 RTF/OLE 文档");
      return false;
    }
    return true;
  }
  if (ext == QLatin1String("html") || ext == QLatin1String("htm")) {
    if (!readFilePrefix(path, 1024).contains('<')) {
      errorOut = QStringLiteral("输出不是有效的 HTML 文件");
      return false;
    }
    return true;
  }
  return true;
}

// Publishes a fully written/validated staging file over the final target. The previous target is
// only touched after the new content passed validation, so a failed conversion can never leave
// the user's existing file truncated or deleted (docs review D6/D16).
bool publishStagedOutput(const QString &stagingPath, const QString &finalPath, const QString &outExt,
                         QString &errorOut) {
  if (!validateConvertedOutput(stagingPath, outExt, errorOut)) {
    QFile::remove(stagingPath);
    return false;
  }
  if (QFileInfo::exists(finalPath))
    QFile::remove(finalPath);
  if (!QFile::rename(stagingPath, finalPath)) {
    QFile::remove(stagingPath);
    errorOut = QStringLiteral("无法写入目标文件: %1").arg(finalPath);
    return false;
  }
  return true;
}

QString decodeRtfByteRun(const QByteArray &bytes, int codepage) {
  if (bytes.isEmpty())
    return QString();
  // Map the RTF ANSI codepage onto a Qt6 text decoder; GB18030 is a superset of GBK/CP936.
  const char *encoding = nullptr;
  switch (codepage) {
  case 936:
  case 54936:
    encoding = "GB18030";
    break;
  case 950:
    encoding = "Big5";
    break;
  case 932:
    encoding = "Shift_JIS";
    break;
  case 949:
    encoding = "EUC-KR";
    break;
  default:
    break;
  }
  if (encoding) {
    QStringDecoder dec(encoding);
    if (dec.isValid())
      return dec.decode(bytes);
  }
  // windows-1252 / unlabeled ANSI: Latin-1 never fails and preserves byte values.
  return QString::fromLatin1(bytes);
}

bool isSpreadsheetExt(const QString &ext) {
  return isExcelOoxml(ext) || ext == QLatin1String("xls") || ext == QLatin1String("xlsb") ||
         ext == QLatin1String("xlt") || isOdfExcel(ext) || ext == QLatin1String("et") || ext == QLatin1String("ett");
}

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

QString rowsToHtmlTableFragment(const QList<QStringList> &rows) {
  QString html = QStringLiteral("<table>\n");
  for (int r = 0; r < rows.size(); ++r) {
    html += QStringLiteral("<tr>");
    const QString tag = (r == 0) ? QStringLiteral("th") : QStringLiteral("td");
    for (const QString &cell : rows[r]) {
      html += QStringLiteral("<%1>%2</%1>").arg(tag, cell.toHtmlEscaped());
    }
    html += QStringLiteral("</tr>\n");
  }
  html += QStringLiteral("</table>\n");
  return html;
}

QString rowsToHtmlTable(const QList<QStringList> &rows) {
  return QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                        "<style>body{font-family:sans-serif;padding:24px;}table{border-collapse:collapse;width:100%;}"
                        "th,td{border:1px solid #d0d7de;padding:8px 10px;text-align:left;}"
                        "th{background:#f3f4f6;font-weight:600;}</style></head><body>%1</body></html>\n")
      .arg(rowsToHtmlTableFragment(rows));
}

QString rowsToMarkdownTable(const QList<QStringList> &rows) {
  if (rows.isEmpty())
    return QString();
  QString out;
  int cols = 0;
  for (const QStringList &r : rows)
    cols = qMax(cols, r.size());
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
  for (int i = 0; i < cols; ++i)
    sep << QStringLiteral("---");
  out += QStringLiteral("| %1 |\n").arg(sep.join(QStringLiteral(" | ")));
  for (int r = 1; r < rows.size(); ++r) {
    out += fmtRow(rows[r]);
  }
  return out;
}

QJsonValue yamlToJson(const YAML::Node &node) {
  if (node.IsNull() || !node.IsDefined())
    return QJsonValue::Null;
  if (node.IsScalar()) {
    const std::string &s = node.Scalar();
    if (s == "true")
      return true;
    if (s == "false")
      return false;
    bool okInt = false;
    const qlonglong iv = QString::fromStdString(s).toLongLong(&okInt);
    if (okInt)
      return iv;
    bool okDbl = false;
    const double dv = QString::fromStdString(s).toDouble(&okDbl);
    if (okDbl)
      return dv;
    return QString::fromStdString(s);
  }
  if (node.IsSequence()) {
    QJsonArray arr;
    for (const auto &it : node)
      arr.append(yamlToJson(it));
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
  if (val.isBool())
    return YAML::Node(val.toBool());
  if (val.isDouble())
    return YAML::Node(val.toDouble());
  if (val.isString())
    return YAML::Node(val.toString().toStdString());
  if (val.isArray()) {
    YAML::Node seq(YAML::NodeType::Sequence);
    for (const auto &item : val.toArray())
      seq.push_back(jsonToYaml(item));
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
    if (img.save(outPath, "WEBP", 90))
      return true;
    // Fallback to FFmpeg libwebp if Qt WebP plugin isn't installed
    QTemporaryFile tmp(QDir::tempPath() + "/ffchan_docimg_XXXXXX.png");
    if (tmp.open()) {
      const QString tmpName = tmp.fileName();
      tmp.close();
      if (img.save(tmpName, "PNG")) {
        QProcess proc;
        proc.start(resolvedFFmpegPath(),
                   QStringList() << "-y" << "-i" << tmpName << "-c:v" << "libwebp" << "-quality" << "90" << outPath);
        if (proc.waitForStarted(10000) && proc.waitForFinished(15000) && proc.exitCode() == 0 &&
            QFileInfo(outPath).size() > 0) {
          return true;
        }
        QFile::remove(outPath); // never leave a truncated/partial image behind
      }
    }
  }
  return img.save(outPath);
}

QImage stitchPagesGrid(const QList<QImage> &pages, int cols) {
  if (pages.isEmpty())
    return {};
  if (pages.size() == 1)
    return pages.first();

  const int safeCols = qBound(1, cols, pages.size());
  const int rows = (pages.size() + safeCols - 1) / safeCols;
  const int gap = 16;

  QList<int> colWidths(safeCols, 0);
  QList<int> rowHeights(rows, 0);
  for (int i = 0; i < pages.size(); ++i) {
    const int r = i / safeCols;
    const int c = i % safeCols;
    colWidths[c] = qMax(colWidths[c], pages[i].width());
    rowHeights[r] = qMax(rowHeights[r], pages[i].height());
  }

  qint64 totalW64 = static_cast<qint64>(gap) * (safeCols - 1);
  for (int w : colWidths)
    totalW64 += w;
  qint64 totalH64 = static_cast<qint64>(gap) * (rows - 1);
  for (int h : rowHeights)
    totalH64 += h;
  if (totalW64 <= 0 || totalH64 <= 0 || totalW64 > 32768 || totalH64 > 32768 ||
      totalW64 * totalH64 > kMaxStitchPixels) {
    return {};
  }

  const int totalW = static_cast<int>(totalW64);
  const int totalH = static_cast<int>(totalH64);
  QImage combined(totalW, totalH, QImage::Format_RGB32);
  if (combined.isNull())
    return {};
  combined.fill(QColor("#E8ECF4"));
  QPainter painter(&combined);
  int y = 0;
  for (int r = 0; r < rows; ++r) {
    int x = 0;
    for (int c = 0; c < safeCols; ++c) {
      const int idx = r * safeCols + c;
      if (idx < pages.size()) {
        const QImage &p = pages[idx];
        painter.drawImage(x + (colWidths[c] - p.width()) / 2, y + (rowHeights[r] - p.height()) / 2, p);
      }
      x += colWidths[c] + gap;
    }
    y += rowHeights[r] + gap;
  }
  painter.end();
  return combined;
}

// ===== Pure C++ Native OOXML / ODF / PDF Parsers & Writers (Zero LibreOffice Required!) =====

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

bool isWordOoxml(const QString &ext) { return ext == "docx" || ext == "docm" || ext == "dotx" || ext == "dotm"; }

bool isPptOoxml(const QString &ext) {
  return ext == "pptx" || ext == "pptm" || ext == "ppsx" || ext == "ppsm" || ext == "potx" || ext == "potm" ||
         ext == "ppam" || ext == "sldx" || ext == "sldm";
}

bool isExcelOoxml(const QString &ext) {
  return ext == "xlsx" || ext == "xlsm" || ext == "xltx" || ext == "xltm" || ext == "xlam";
}

bool isOdfWord(const QString &ext) { return ext == "odt" || ext == "ott" || ext == "fodt"; }

bool isOdfPpt(const QString &ext) { return ext == "odp" || ext == "otp" || ext == "fodp"; }

bool isOdfExcel(const QString &ext) { return ext == "ods" || ext == "ots" || ext == "fods"; }

int wordComFormatId(const QString &outExt) {
  if (outExt == QLatin1String("pdf"))
    return 17;
  if (outExt == QLatin1String("xps"))
    return 18;
  if (outExt == QLatin1String("docx"))
    return 12;
  if (outExt == QLatin1String("docm"))
    return 13;
  if (outExt == QLatin1String("dotx"))
    return 14;
  if (outExt == QLatin1String("dotm"))
    return 15;
  if (outExt == QLatin1String("doc"))
    return 0;
  if (outExt == QLatin1String("dot"))
    return 1;
  if (outExt == QLatin1String("rtf"))
    return 6;
  if (outExt == QLatin1String("html"))
    return 8;
  if (outExt == QLatin1String("txt"))
    return 7;
  if (outExt == QLatin1String("odt"))
    return 23;
  return -1;
}

int excelComFormatId(const QString &outExt) {
  if (outExt == QLatin1String("xlsx"))
    return 51;
  if (outExt == QLatin1String("xlsm"))
    return 52;
  if (outExt == QLatin1String("xltx"))
    return 54;
  if (outExt == QLatin1String("xltm"))
    return 53;
  if (outExt == QLatin1String("xlsb"))
    return 50;
  if (outExt == QLatin1String("xlam"))
    return 55;
  if (outExt == QLatin1String("xls"))
    return 56;
  if (outExt == QLatin1String("xlt"))
    return 17;
  if (outExt == QLatin1String("csv"))
    return 6;
  if (outExt == QLatin1String("html"))
    return 44;
  if (outExt == QLatin1String("ods"))
    return 60;
  return -1;
}

int pptComFormatId(const QString &outExt) {
  if (outExt == QLatin1String("pdf"))
    return 32;
  if (outExt == QLatin1String("xps"))
    return 33;
  if (outExt == QLatin1String("pptx"))
    return 24;
  if (outExt == QLatin1String("pptm"))
    return 25;
  if (outExt == QLatin1String("ppsx"))
    return 28;
  if (outExt == QLatin1String("ppsm"))
    return 29;
  if (outExt == QLatin1String("potx"))
    return 26;
  if (outExt == QLatin1String("potm"))
    return 27;
  if (outExt == QLatin1String("ppam"))
    return 30;
  if (outExt == QLatin1String("ppt"))
    return 1;
  if (outExt == QLatin1String("pps"))
    return 7;
  if (outExt == QLatin1String("pot"))
    return 5;
  if (outExt == QLatin1String("odp"))
    return 35;
  return -1;
}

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
    errorOut = QStringLiteral("无法读取 PDF 以生成 XPS");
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
    errorOut = QStringLiteral("PDF 页面渲染为空，无法生成 XPS");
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
  errorOut = QStringLiteral("当前构建缺少 Qt6::Pdf，无法生成 XPS");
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

bool isLegacyOffice(const QString &ext) {
  return ext == "doc" || ext == "dot" || ext == "xls" || ext == "xlt" || ext == "ppt" || ext == "pps" || ext == "pot" ||
         ext == "wps" || ext == "wpt" || ext == "et" || ext == "ett" || ext == "dps" || ext == "dpt";
}

QString mimeForImagePath(const QString &path) {
  const QString e = QFileInfo(path).suffix().toLower();
  if (e == "png")
    return QStringLiteral("image/png");
  if (e == "jpg" || e == "jpeg")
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

bool writeMinimalRtfDoc(const QString &outPath, const QString &plainText) {
  QString rtf = QStringLiteral(
      "{\\rtf1\\ansi\\ansicpg936\\deff0{\\fonttbl{\\f0\\fnil\\fcharset134 SimSun;}{\\f1\\fswiss Sans Serif;}}"
      "\\viewkind4\\uc1\\pard\\f0\\fs22 ");
  for (const QChar ch : plainText) {
    const ushort u = ch.unicode();
    if (ch == QLatin1Char('\\'))
      rtf += QStringLiteral("\\\\");
    else if (ch == QLatin1Char('{'))
      rtf += QStringLiteral("\\{");
    else if (ch == QLatin1Char('}'))
      rtf += QStringLiteral("\\}");
    else if (ch == QLatin1Char('\n'))
      rtf += QStringLiteral("\\par\n");
    else if (ch == QLatin1Char('\r'))
      continue;
    else if (ch == QLatin1Char('\t'))
      rtf += QStringLiteral("\\tab ");
    else if (u < 128)
      rtf += ch;
    else
      rtf += QStringLiteral("\\u%1?").arg(static_cast<short>(u));
  }
  rtf += QStringLiteral("}\n");
  QFile f(outPath);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
    return false;
  f.write(rtf.toUtf8());
  return true;
}

QString stripRtfToPlainText(const QString &rtf);

bool extractLegacyOfficeText(const QString &filePath, const QString &ext, QString &htmlOut, QString &plainOut) {
  // 1. Check RTF / HTML disguised as .doc/.xls first (clean Unicode decoding via stripRtfToPlainText)
  QFile f(filePath);
  QByteArray raw;
  if (f.open(QIODevice::ReadOnly)) {
    raw = f.read(8 * 1024 * 1024);
    f.close();
  }
  if (raw.startsWith("{\\rtf")) {
    plainOut = stripRtfToPlainText(QString::fromUtf8(raw)).trimmed();
    if (!plainOut.isEmpty()) {
      htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><p>%1</p></body></html>")
                    .arg(plainOut.toHtmlEscaped().replace('\n', QStringLiteral("<br>")));
      return true;
    }
  }
  const QByteArray headLower = raw.left(512).toLower();
  if (headLower.contains("<html") || headLower.contains("<!doctype html")) {
    htmlOut = QString::fromUtf8(raw);
    QTextDocument doc;
    doc.setHtml(htmlOut);
    plainOut = doc.toPlainText().trimmed();
    return !plainOut.isEmpty();
  }

  // 2. Lightweight CLI helpers if available on system for binary OLE2 files
  if (ext == "doc" || ext == "dot" || ext == "wps") {
    const QString antiword = QStandardPaths::findExecutable(QStringLiteral("antiword"));
    if (!antiword.isEmpty()) {
      QProcess p;
      p.start(antiword, QStringList() << filePath);
      if (p.waitForFinished(10000) && p.exitCode() == 0) {
        plainOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!plainOut.isEmpty()) {
          htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                        .arg(plainOut.toHtmlEscaped());
          return true;
        }
      }
    }
    const QString catdoc = QStandardPaths::findExecutable(QStringLiteral("catdoc"));
    if (!catdoc.isEmpty()) {
      QProcess p;
      p.start(catdoc, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << filePath);
      if (p.waitForFinished(10000) && p.exitCode() == 0) {
        plainOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!plainOut.isEmpty()) {
          htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                        .arg(plainOut.toHtmlEscaped());
          return true;
        }
      }
    }
  } else if (ext == "xls" || ext == "xlt" || ext == "et") {
    const QString xls2csv = QStandardPaths::findExecutable(QStringLiteral("xls2csv"));
    if (!xls2csv.isEmpty()) {
      QProcess p;
      p.start(xls2csv, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << filePath);
      if (p.waitForFinished(10000) && p.exitCode() == 0) {
        plainOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!plainOut.isEmpty()) {
          htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                        .arg(plainOut.toHtmlEscaped());
          return true;
        }
      }
    }
  } else if (ext == "ppt" || ext == "pps" || ext == "pot" || ext == "dps") {
    const QString catppt = QStandardPaths::findExecutable(QStringLiteral("catppt"));
    if (!catppt.isEmpty()) {
      QProcess p;
      p.start(catppt, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << filePath);
      if (p.waitForFinished(10000) && p.exitCode() == 0) {
        plainOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!plainOut.isEmpty()) {
          htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                        .arg(plainOut.toHtmlEscaped());
          return true;
        }
      }
    }
  }

  // 3. Built-in zero-dependency OLE2 UTF-16LE text run scan
  if (raw.isEmpty())
    return false;

  // OLE2 CFBF signature: D0 CF 11 E0 A1 B1 1A E1 -> scan readable UTF-16LE text runs
  static const QByteArray oleSig = QByteArray::fromHex("d0cf11e0a1b11ae1");
  if (raw.startsWith(oleSig)) {
    QStringList runs;
    QString cur;
    const int n = raw.size();
    for (int i = 512; i + 1 < n; i += 2) {
      const unsigned int loByte = static_cast<unsigned char>(raw[i]);
      const unsigned int hiByte = static_cast<unsigned char>(raw[i + 1]);
      const ushort u = static_cast<ushort>(loByte | (hiByte << 8U));
      const bool okChar = (u >= 0x20 && u <= 0x7E) || (u >= 0x4E00 && u <= 0x9FFF) || (u >= 0x3000 && u <= 0x303F) ||
                          (u >= 0xFF00 && u <= 0xFFEF) || u == '\n' || u == '\r' || u == '\t';
      if (okChar) {
        cur += (u == '\r') ? QLatin1Char('\n') : QChar(u);
      } else {
        const QString trimmed = cur.trimmed();
        if (trimmed.size() >= 6 && !trimmed.contains(QStringLiteral("Root Entry")) &&
            !trimmed.contains(QStringLiteral("WordDocument")) && !trimmed.contains(QStringLiteral("Microsoft"))) {
          runs << trimmed;
        }
        cur.clear();
      }
    }
    if (!runs.isEmpty()) {
      plainOut = runs.join(QStringLiteral("\n\n"));
      htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><p>%1</p></body></html>")
                    .arg(plainOut.toHtmlEscaped().replace('\n', QStringLiteral("<br>")));
      return true;
    }
  }
  return false;
}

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

// Distinguishes a real text layer from an image-only (scanned) PDF before the expensive
// Office/LibreOffice engines are launched. Returns Unknown when no probe is available so
// callers keep the previous behaviour instead of blocking a convertible file.
enum class PdfTextLayerState { HasText, NoText, Encrypted, Unknown };

PdfTextLayerState probePdfTextLayer(const QString &filePath) {
  bool qtLoadedWithoutText = false;
#ifdef FFCHAN_HAS_QT_PDF
  {
    QPdfDocument pdf;
    const QPdfDocument::Error loadError = pdf.load(filePath);
    if (loadError == QPdfDocument::Error::IncorrectPassword ||
        loadError == QPdfDocument::Error::UnsupportedSecurityScheme) {
      return PdfTextLayerState::Encrypted;
    }
    if (loadError == QPdfDocument::Error::None && pdf.pageCount() > 0) {
      const int samplePages = qMin(3, pdf.pageCount());
      QString text;
      for (int i = 0; i < samplePages; ++i) {
        text += pdf.getAllText(i).text();
        if (text.trimmed().size() >= 24)
          break;
      }
      if (!text.trimmed().isEmpty())
        return PdfTextLayerState::HasText;
      qtLoadedWithoutText = true;
    }
  }
#endif

  const QString pdftotext = QStandardPaths::findExecutable(QStringLiteral("pdftotext"));
  if (!pdftotext.isEmpty()) {
    QProcess proc;
    proc.start(pdftotext, QStringList() << QStringLiteral("-f") << QStringLiteral("1") << QStringLiteral("-l")
                                        << QStringLiteral("3") << QStringLiteral("-enc") << QStringLiteral("UTF-8")
                                        << filePath << QStringLiteral("-"));
    if (proc.waitForFinished(10000) && proc.exitCode() == 0) {
      const QString text = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
      return text.isEmpty() ? PdfTextLayerState::NoText : PdfTextLayerState::HasText;
    }
  }
  // PDFium opened the file and found no text at all on the sampled pages: treat that as a
  // scanned document even when pdftotext is not installed (the Windows builds have none).
  if (qtLoadedWithoutText)
    return PdfTextLayerState::NoText;
  return PdfTextLayerState::Unknown;
}

bool extractDocxToHtmlAndText(const QString &docxPath, QString &htmlOut, QString &plainOut, bool includeImages = true) {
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

  while (!xml.atEnd()) {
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

// Resolves xl/workbook.xml + xl/_rels/workbook.xml.rels into sheet names/paths in workbook
// order; falls back to the sheetN.xml naming convention when the workbook part is missing.
QList<QPair<QString, QString>> xlsxSheetOrder(const QMap<QString, QByteArray> &entries) {
  QList<QPair<QString, QString>> sheets; // name, zip path
  QMap<QString, QString> relTargets;
  if (entries.contains(QStringLiteral("xl/_rels/workbook.xml.rels"))) {
    QXmlStreamReader rx(entries.value(QStringLiteral("xl/_rels/workbook.xml.rels")));
    while (!rx.atEnd()) {
      rx.readNext();
      if (rx.isStartElement() && rx.name() == QLatin1String("Relationship")) {
        const QString id = localAttribute(rx, "Id");
        QString target = localAttribute(rx, "Target");
        if (id.isEmpty() || target.isEmpty())
          continue;
        if (target.startsWith(QLatin1Char('/'))) {
          target = target.mid(1);
        } else if (!target.startsWith(QStringLiteral("xl/"))) {
          target = QStringLiteral("xl/") + target;
        }
        relTargets.insert(id, QDir::cleanPath(target));
      }
    }
  }
  if (entries.contains(QStringLiteral("xl/workbook.xml"))) {
    QXmlStreamReader wb(entries.value(QStringLiteral("xl/workbook.xml")));
    while (!wb.atEnd()) {
      wb.readNext();
      if (wb.isStartElement() && wb.name() == QLatin1String("sheet")) {
        const QString name = localAttribute(wb, "name");
        const QString rid = localAttribute(wb, "id"); // r:id -> local name "id"
        const QString path = relTargets.value(rid);
        if (!path.isEmpty() && entries.contains(path))
          sheets.append({name, path});
      }
    }
  }
  if (sheets.isEmpty()) {
    QStringList keys;
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
      if (it.key().startsWith(QStringLiteral("xl/worksheets/sheet")) && it.key().endsWith(QStringLiteral(".xml"))) {
        keys << it.key();
      }
    }
    static const QRegularExpression numRe(QStringLiteral("sheet(\\d+)\\.xml$"));
    std::sort(keys.begin(), keys.end(), [&](const QString &a, const QString &b) {
      const auto ma = numRe.match(a);
      const auto mb = numRe.match(b);
      return (ma.hasMatch() ? ma.captured(1).toInt() : 0) < (mb.hasMatch() ? mb.captured(1).toInt() : 0);
    });
    for (const QString &k : keys)
      sheets.append({QString(), k});
  }
  return sheets;
}

bool extractXlsxSheetRows(const QByteArray &sheetXml, const QStringList &sharedStrings, QList<QStringList> &rowsOut,
                          qint64 maxRows) {
  QXmlStreamReader sx(sheetXml);
  QStringList curRow;
  QString cellType;
  int cellCol = 0;
  while (!sx.atEnd()) {
    sx.readNext();
    if (sx.isStartElement()) {
      const QString name = sx.name().toString();
      if (name == QLatin1String("row")) {
        curRow.clear();
        const QString rowRef = sx.attributes().value(QLatin1String("r")).toString();
        if (!rowRef.isEmpty()) {
          bool ok = false;
          const qint64 rowNumber = rowRef.toLongLong(&ok);
          if (ok && rowNumber > kMaxXlsxDeclaredRows)
            break; // corrupt/absurd row index
        }
      } else if (name == QLatin1String("c")) {
        const QString ref = sx.attributes().value(QLatin1String("r")).toString();
        cellType = sx.attributes().value(QLatin1String("t")).toString();
        // Clamp to the xlsx column limit instead of letting int overflow / huge loops happen
        // (docs review D3/DOC3-09).
        cellCol = ref.isEmpty() ? qMin(curRow.size(), kMaxXlsxColumns - 1)
                                : colLettersToZeroBased(xmlColumnToIndexHelper(ref));
        cellCol = qBound(0, cellCol, kMaxXlsxColumns - 1);
      } else if (name == QLatin1String("v") || name == QLatin1String("t")) {
        QString val = sx.readElementText();
        if (cellType == QLatin1String("s")) {
          bool ok = false;
          const int idx = val.toInt(&ok);
          if (ok && idx >= 0 && idx < sharedStrings.size())
            val = sharedStrings[idx];
        }
        while (curRow.size() <= cellCol && curRow.size() < kMaxXlsxColumns)
          curRow << QString();
        if (cellCol < curRow.size())
          curRow[cellCol] = val;
      }
    } else if (sx.isEndElement() && sx.name().toString() == QLatin1String("row")) {
      if (!curRow.isEmpty() && rowsOut.size() < maxRows)
        rowsOut << curRow;
    }
  }
  return !sx.hasError();
}

bool readXlsxSharedStrings(const QMap<QString, QByteArray> &entries, QStringList &out) {
  out.clear();
  if (!entries.contains(QStringLiteral("xl/sharedStrings.xml")))
    return true;
  QXmlStreamReader ss(entries.value(QStringLiteral("xl/sharedStrings.xml")));
  QString current;
  bool inSi = false;
  while (!ss.atEnd()) {
    ss.readNext();
    if (ss.isStartElement() && ss.name().toString() == QLatin1String("si")) {
      inSi = true;
      current.clear();
    } else if (ss.isStartElement() && ss.name().toString() == QLatin1String("t") && inSi) {
      current += ss.readElementText();
    } else if (ss.isEndElement() && ss.name().toString() == QLatin1String("si")) {
      inSi = false;
      out << current;
    }
  }
  return !ss.hasError();
}

// Reads every worksheet in workbook order (docs review D11/DOC3-04): multi-sheet xlsx exports
// used to silently keep the first sheet only.
bool extractXlsxSheets(const QString &xlsxPath, QList<QPair<QString, QList<QStringList>>> &sheetsOut) {
  sheetsOut.clear();
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(xlsxPath, entries))
    return false;

  QStringList sharedStrings;
  if (!readXlsxSharedStrings(entries, sharedStrings))
    return false;

  const QList<QPair<QString, QString>> order = xlsxSheetOrder(entries);
  if (order.isEmpty())
    return false;

  qint64 remaining = kMaxXlsxCollectedRows;
  int index = 0;
  for (const auto &sheetRef : order) {
    QList<QStringList> rows;
    if (!extractXlsxSheetRows(entries.value(sheetRef.second), sharedStrings, rows, remaining)) {
      return false;
    }
    remaining -= rows.size();
    if (!rows.isEmpty()) {
      const QString name = sheetRef.first.isEmpty() ? QStringLiteral("Sheet%1").arg(index + 1) : sheetRef.first;
      sheetsOut.append({name, rows});
    }
    ++index;
    if (remaining <= 0)
      break;
  }
  return !sheetsOut.isEmpty();
}

bool extractXlsxToRows(const QString &xlsxPath, QList<QStringList> &rowsOut) {
  // Interactive preview keeps the first worksheet only (the QML preview has no sheet switcher).
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(xlsxPath, entries))
    return false;

  QStringList sharedStrings;
  if (!readXlsxSharedStrings(entries, sharedStrings))
    return false;

  const QList<QPair<QString, QString>> sheets = xlsxSheetOrder(entries);
  if (sheets.isEmpty())
    return false;
  return extractXlsxSheetRows(entries.value(sheets.first().second), sharedStrings, rowsOut, kMaxXlsxCollectedRows) &&
         !rowsOut.isEmpty();
}

bool extractOdfToHtmlAndText(const QString &odfPath, QString &htmlOut, QString &plainOut) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(odfPath, entries) || !entries.contains("content.xml"))
    return false;
  QXmlStreamReader xml(entries["content.xml"]);
  htmlOut = QStringLiteral(
      "<!DOCTYPE html><html><head><meta "
      "charset=\"utf-8\"><style>body{font-family:sans-serif;line-height:1.6;padding:24px;}</style></head><body>");
  while (!xml.atEnd()) {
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

bool writeTableRtfDoc(const QString &outPath, const QList<QStringList> &rows) {
  int maxCols = 0;
  for (const QStringList &r : rows)
    maxCols = qMax(maxCols, r.size());
  if (maxCols == 0)
    return writeMinimalRtfDoc(outPath, QString());

  auto rtfEscape = [](const QString &s) -> QString {
    QString out;
    for (const QChar ch : s) {
      const ushort u = ch.unicode();
      if (ch == QLatin1Char('\\'))
        out += QStringLiteral("\\\\");
      else if (ch == QLatin1Char('{'))
        out += QStringLiteral("\\{");
      else if (ch == QLatin1Char('}'))
        out += QStringLiteral("\\}");
      else if (ch == QLatin1Char('\n'))
        out += QStringLiteral("\\line ");
      else if (ch == QLatin1Char('\r'))
        continue;
      else if (u < 128)
        out += ch;
      else
        out += QStringLiteral("\\u%1?").arg(static_cast<short>(u));
    }
    return out;
  };

  const int cellW = qMax(900, 9000 / maxCols);
  QString rtf = QStringLiteral(
      "{\\rtf1\\ansi\\ansicpg936\\deff0{\\fonttbl{\\f0\\fnil\\fcharset134 SimSun;}{\\f1\\fswiss Sans Serif;}}"
      "\\viewkind4\\uc1\\f0\\fs20\n");
  for (int r = 0; r < rows.size(); ++r) {
    rtf += QStringLiteral("\\trowd\\trgaph108");
    for (int c = 0; c < maxCols; ++c) {
      rtf += QStringLiteral("\\clbrdrt\\brdrs\\brdrw10\\clbrdrl\\brdrs\\brdrw10\\clbrdrb\\brdrs\\brdrw10\\clbrdrr\\brdr"
                            "s\\brdrw10\\cellx%1")
                 .arg((c + 1) * cellW);
    }
    rtf += QLatin1Char('\n');
    for (int c = 0; c < maxCols; ++c) {
      const QString cell = (c < rows[r].size()) ? rows[r][c] : QString();
      rtf += QStringLiteral("\\pard\\intbl %1%2%3\\cell ")
                 .arg(r == 0 ? QStringLiteral("\\b ") : QString(), rtfEscape(cell),
                      r == 0 ? QStringLiteral("\\b0 ") : QString());
    }
    rtf += QStringLiteral("\\row\n");
  }
  rtf += QStringLiteral("}\n");

  QFile f(outPath);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
    return false;
  f.write(rtf.toUtf8());
  return true;
}

bool writeMinimalXlsx(const QString &outPath, const QList<QStringList> &rows) {
  QString sheetRows;
  for (int r = 0; r < rows.size(); ++r) {
    sheetRows += QStringLiteral("<row r=\"%1\">").arg(r + 1);
    for (int c = 0; c < rows[r].size(); ++c) {
      const QString ref = QStringLiteral("%1%2").arg(colZeroBasedToLetters(c)).arg(r + 1);
      sheetRows +=
          QStringLiteral("<c r=\"%1\" t=\"inlineStr\"><is><t>%2</t></is></c>").arg(ref, xmlEscapeText(rows[r][c]));
    }
    sheetRows += QStringLiteral("</row>");
  }
  QMap<QString, QByteArray> files;
  files["[Content_Types].xml"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
      "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
      "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
      "<Override PartName=\"/xl/workbook.xml\" "
      "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
      "<Override PartName=\"/xl/worksheets/sheet1.xml\" "
      "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
      "</Types>";
  files["_rels/.rels"] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                         "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                         "<Relationship Id=\"rId1\" "
                         "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
                         "Target=\"xl/workbook.xml\"/>"
                         "</Relationships>";
  files["xl/workbook.xml"] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
                             "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
                             "<sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
  files["xl/_rels/workbook.xml.rels"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
      "<Relationship Id=\"rId1\" "
      "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" "
      "Target=\"worksheets/sheet1.xml\"/>"
      "</Relationships>";
  files["xl/worksheets/sheet1.xml"] =
      QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                     "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                     "<sheetData>%1</sheetData></worksheet>")
          .arg(sheetRows)
          .toUtf8();
  return ZipMini::writeAllEntries(outPath, files);
}

QString stripLatexMathExpr(const QString &expr) {
  QString s = expr;
  static const QRegularExpression fracRe(QStringLiteral("\\\\d?frac\\{([^{}]*)\\}\\{([^{}]*)\\}"));
  for (int pass = 0; pass < 3; ++pass) {
    const QString prev = s;
    s.replace(fracRe, QStringLiteral("(\\1)/(\\2)"));
    if (s == prev)
      break;
  }
  static const QRegularExpression sqrtRe(QStringLiteral("\\\\sqrt(?:\\[[^\\]]*\\])?\\{([^{}]*)\\}"));
  s.replace(sqrtRe, QStringLiteral("sqrt(\\1)"));

  // Common math operators/symbols to readable Unicode
  s.replace(QStringLiteral("\\times"), QStringLiteral("×"));
  s.replace(QStringLiteral("\\cdot"), QStringLiteral("·"));
  s.replace(QStringLiteral("\\pm"), QStringLiteral("±"));
  s.replace(QStringLiteral("\\leq"), QStringLiteral("≤"));
  s.replace(QStringLiteral("\\le "), QStringLiteral("≤ "));
  s.replace(QStringLiteral("\\geq"), QStringLiteral("≥"));
  s.replace(QStringLiteral("\\ge "), QStringLiteral("≥ "));
  s.replace(QStringLiteral("\\neq"), QStringLiteral("≠"));
  s.replace(QStringLiteral("\\approx"), QStringLiteral("≈"));
  s.replace(QStringLiteral("\\infty"), QStringLiteral("∞"));
  s.replace(QStringLiteral("\\rightarrow"), QStringLiteral("→"));
  s.replace(QStringLiteral("\\to "), QStringLiteral("→ "));

  // Strip sizing/spacing commands
  static const QRegularExpression spacingRe(
      QStringLiteral("\\\\(?:left|right|bigl?|bigr?|Bigl?|Bigr?|qquad|quad|displaystyle|textstyle)\\b"));
  s.remove(spacingRe);
  s.replace(QStringLiteral("\\,"), QStringLiteral(" "));
  s.replace(QStringLiteral("\\;"), QStringLiteral(" "));
  s.replace(QStringLiteral("\\!"), QString());

  // Unwrap \text{...}, \mathrm{...}, \mathbf{...}, etc.
  static const QRegularExpression cmdArgRe(QStringLiteral("\\\\[a-zA-Z]+\\{([^{}]*)\\}"));
  for (int pass = 0; pass < 4; ++pass) {
    const QString prev = s;
    s.replace(cmdArgRe, QStringLiteral("\\1"));
    if (s == prev)
      break;
  }
  // Drop remaining leading backslashes on Greek letters / commands (\alpha -> alpha)
  static const QRegularExpression bareCmdRe(QStringLiteral("\\\\([a-zA-Z]+)"));
  s.replace(bareCmdRe, QStringLiteral("\\1"));
  s.remove(QLatin1Char('{'));
  s.remove(QLatin1Char('}'));
  return s.simplified();
}

QString stripMarkdownToPlainText(const QString &md) {
  QString src = md;
  src.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  // Strip YAML frontmatter (--- ... ---) at top of file
  static const QRegularExpression frontmatterRe(QStringLiteral("\\A---\\n[\\s\\S]*?\\n---\\n?"));
  src.remove(frontmatterRe);

  // Protect fenced code blocks and inline `code` spans before any markup stripping: operators
  // such as `<`, `<<` or `<span>` inside code are literal text, not HTML tags
  // (docs review R3-P1-01 / DOC3-01).
  QStringList protectedChunks;
  auto tokenFor = [&protectedChunks](const QString &body) {
    const int idx = protectedChunks.size();
    protectedChunks.append(body);
    return QString(QChar(0xE000)) + QString::number(idx) + QChar(0xE001);
  };
  auto protectInlineCode = [&](const QString &line) -> QString {
    QString outLine;
    int i = 0;
    while (i < line.size()) {
      if (line.at(i) != QLatin1Char('`')) {
        outLine += line.at(i);
        ++i;
        continue;
      }
      int run = 1;
      while (i + run < line.size() && line.at(i + run) == QLatin1Char('`'))
        ++run;
      int close = -1;
      for (int j = i + run; j < line.size(); ++j) {
        if (line.at(j) != QLatin1Char('`'))
          continue;
        int r = 1;
        while (j + r < line.size() && line.at(j + r) == QLatin1Char('`'))
          ++r;
        if (r == run) {
          close = j;
          break;
        }
        j += r - 1;
      }
      if (close < 0) {
        outLine += line.mid(i);
        break;
      }
      outLine += tokenFor(line.mid(i + run, close - i - run));
      i = close + run;
    }
    return outLine;
  };

  QStringList lines = src.split(QLatin1Char('\n'));
  QStringList processed;
  bool inFence = false;
  QString fenceMarker;
  QString codeBuffer;
  for (const QString &line : lines) {
    const QString trimmed = line.trimmed();
    if (!inFence && (trimmed.startsWith(QStringLiteral("```")) || trimmed.startsWith(QStringLiteral("~~~")))) {
      inFence = true;
      fenceMarker = trimmed.left(3);
      codeBuffer.clear();
      continue;
    }
    if (inFence) {
      if (trimmed.startsWith(fenceMarker)) {
        inFence = false;
        processed << tokenFor(codeBuffer);
        codeBuffer.clear();
      } else {
        codeBuffer += line + QLatin1Char('\n');
      }
      continue;
    }
    processed << protectInlineCode(line);
  }
  if (inFence)
    processed << tokenFor(codeBuffer);
  src = processed.join(QLatin1Char('\n'));

  // Strip embedded LaTeX math ($$...$$, \[...\], \(...\), $...$) before Markdown parsing
  auto replaceMath = [](QString &text, const QRegularExpression &re) {
    QString result;
    int lastPos = 0;
    QRegularExpressionMatchIterator it = re.globalMatch(text);
    while (it.hasNext()) {
      const QRegularExpressionMatch m = it.next();
      result += text.mid(lastPos, m.capturedStart() - lastPos);
      result += stripLatexMathExpr(m.captured(1));
      lastPos = m.capturedEnd();
    }
    result += text.mid(lastPos);
    text = std::move(result);
  };
  static const QRegularExpression displayDollarRe(QStringLiteral("\\$\\$([\\s\\S]+?)\\$\\$"));
  static const QRegularExpression displayBracketRe(QStringLiteral("\\\\\\[([\\s\\S]+?)\\\\\\]"));
  static const QRegularExpression inlineParenRe(QStringLiteral("\\\\\\((.+?)\\\\\\)"));
  static const QRegularExpression inlineDollarRe(QStringLiteral("(?<!\\\\)\\$([^\\$\\n]+?)(?<!\\\\)\\$"));
  replaceMath(src, displayDollarRe);
  replaceMath(src, displayBracketRe);
  replaceMath(src, inlineParenRe);
  replaceMath(src, inlineDollarRe);
  src.replace(QStringLiteral("\\$"), QStringLiteral("$"));

  QTextDocument doc;
  doc.setMarkdown(src);
  QString out = doc.toPlainText();
  // Remove Qt object replacement chars (images/rules). Only strip *known* HTML tags; a bare
  // `<[^>]+>` regex used to eat everything after an `i < 10` comparison.
  out.remove(QChar(0xFFFC));
  static const QRegularExpression htmlTagRe(
      QStringLiteral("</?(?:a|b|i|u|s|em|strong|p|div|span|br|hr|h[1-6]|ul|ol|li|table|thead|tbody"
                     "|tr|td|th|blockquote|pre|code|img|sup|sub|del|ins|font|center|small|big"
                     "|figure|figcaption|details|summary|mark|kbd|var|samp)\\b[^>]*>"),
      QRegularExpression::CaseInsensitiveOption);
  out.remove(htmlTagRe);

  // Restore the protected code chunks verbatim.
  QString restored;
  for (int i = 0; i < out.size();) {
    if (out.at(i) == QChar(0xE000)) {
      const int close = out.indexOf(QChar(0xE001), i + 1);
      if (close > i) {
        bool ok = false;
        const int idx = out.mid(i + 1, close - i - 1).toInt(&ok);
        if (ok && idx >= 0 && idx < protectedChunks.size()) {
          restored += protectedChunks.at(idx);
          i = close + 1;
          continue;
        }
      }
    }
    restored += out.at(i);
    ++i;
  }
  out = std::move(restored);

  static const QRegularExpression multiBlankRe(QStringLiteral("\\n{3,}"));
  out.replace(multiBlankRe, QStringLiteral("\n\n"));
  return out.trimmed() + QLatin1Char('\n');
}

bool extractEpubToHtmlAndText(const QString &epubPath, QString &htmlOut, QString &plainOut, bool includeImages = true) {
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

QString stripRtfToPlainText(const QString &rtf) {
  QString out;
  out.reserve(rtf.size());
  int skipDepth = 0;
  int depth = 0;
  int codepage = 1252; // RTF default ANSI codepage when \ansicpg is absent
  int ucSkip = 1;
  const int n = rtf.size();

  for (int i = 0; i < n; ++i) {
    const QChar ch = rtf.at(i);
    if (ch == QLatin1Char('{')) {
      ++depth;
      // Check if this group is a non-text destination (fonttbl, colortbl, stylesheet, \*)
      const QString peek = rtf.mid(i + 1, 20);
      if (skipDepth == 0 &&
          (peek.startsWith(QStringLiteral("\\*")) || peek.startsWith(QStringLiteral("\\fonttbl")) ||
           peek.startsWith(QStringLiteral("\\colortbl")) || peek.startsWith(QStringLiteral("\\stylesheet")) ||
           peek.startsWith(QStringLiteral("\\info")) || peek.startsWith(QStringLiteral("\\pict")))) {
        skipDepth = depth;
      }
      continue;
    }
    if (ch == QLatin1Char('}')) {
      if (skipDepth == depth)
        skipDepth = 0;
      if (depth > 0)
        --depth;
      continue;
    }
    if (skipDepth > 0)
      continue;

    if (ch == QLatin1Char('\r') || ch == QLatin1Char('\n'))
      continue;

    if (ch == QLatin1Char('\\') && i + 1 < n) {
      const QChar next = rtf.at(i + 1);
      if (next == QLatin1Char('\\') || next == QLatin1Char('{') || next == QLatin1Char('}')) {
        out += next;
        ++i;
        continue;
      }
      if (next == QLatin1Char('\'')) {
        // '\hh bytes belong to the current ANSI codepage (e.g. GBK for \ansicpg936); collect
        // the whole run so multi-byte characters decode correctly (docs review D10/DOCE3-02).
        QByteArray bytes;
        int j = i;
        while (j + 3 < n && rtf.at(j) == QLatin1Char('\\') && rtf.at(j + 1) == QLatin1Char('\'')) {
          bool ok = false;
          const int byteVal = rtf.mid(j + 2, 2).toInt(&ok, 16);
          if (!ok)
            break;
          bytes.append(static_cast<char>(byteVal));
          j += 4;
        }
        if (!bytes.isEmpty()) {
          out += decodeRtfByteRun(bytes, codepage);
          i = j - 1;
          continue;
        }
      }
      if (next == QLatin1Char('~')) {
        out += QLatin1Char(' ');
        ++i;
        continue;
      }
      // Parse control word
      int j = i + 1;
      while (j < n && rtf.at(j).isLetter())
        ++j;
      const QString word = rtf.mid(i + 1, j - i - 1);
      // Optional numeric parameter (may be negative)
      int k = j;
      if (k < n && rtf.at(k) == QLatin1Char('-'))
        ++k;
      while (k < n && rtf.at(k).isDigit())
        ++k;
      const QString param = rtf.mid(j, k - j);
      // Skip optional single trailing space delimiter
      if (k < n && rtf.at(k) == QLatin1Char(' '))
        ++k;
      i = k - 1;

      if (word == QStringLiteral("ansicpg") && !param.isEmpty()) {
        codepage = param.toInt();
      } else if (word == QStringLiteral("uc") && !param.isEmpty()) {
        ucSkip = qBound(0, param.toInt(), 4);
      } else if (word == QStringLiteral("par") || word == QStringLiteral("line")) {
        out += QLatin1Char('\n');
      } else if (word == QStringLiteral("tab")) {
        out += QLatin1Char('\t');
      } else if (word == QStringLiteral("u") && !param.isEmpty()) {
        int code = param.toInt();
        if (code < 0)
          code += 65536;
        out += QChar(code);
        // Skip the fallback replacement chars that follow \uN (e.g. '?').
        for (int s = 0; s < ucSkip && i + 1 < n; ++s) {
          const QChar fx = rtf.at(i + 1);
          if (fx == QLatin1Char('\\') || fx == QLatin1Char('{') || fx == QLatin1Char('}'))
            break;
          ++i;
        }
      } else if (word == QStringLiteral("bin") && !param.isEmpty()) {
        i = qMin(n - 1, i + param.toInt());
      }
      continue;
    }
    out += ch;
  }

  static const QRegularExpression multiBlankRe(QStringLiteral("\\n{3,}"));
  out.replace(multiBlankRe, QStringLiteral("\n\n"));
  return out.trimmed() + QLatin1Char('\n');
}

QString stripLatexToPlainText(const QString &tex) {
  QString s = tex;
  s.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  const int beginIdx = s.indexOf(QStringLiteral("\\begin{document}"));
  if (beginIdx >= 0)
    s = s.mid(beginIdx + 16);
  const int endIdx = s.indexOf(QStringLiteral("\\end{document}"));
  if (endIdx >= 0)
    s = s.left(endIdx);

  // Strip unescaped % comments
  static const QRegularExpression commentRe(QStringLiteral("(?<!\\\\)%[^\\n]*"));
  s.remove(commentRe);
  // Line breaks
  s.replace(QStringLiteral("\\\\"), QStringLiteral("\n"));
  // Remove \begin{...} / \end{...}
  static const QRegularExpression envRe(QStringLiteral("\\\\(?:begin|end)\\{[^}]*\\}(?:\\[[^\\]]*\\])?"));
  s.remove(envRe);
  // Unwrap formatting/heading commands: \cmd[opt]{content} -> content
  static const QRegularExpression cmdArgRe(QStringLiteral("\\\\[a-zA-Z]+\\*?(?:\\[[^\\]]*\\])?\\{([^{}]*)\\}"));
  for (int pass = 0; pass < 4; ++pass) {
    const QString prev = s;
    s.replace(cmdArgRe, QStringLiteral("\\1"));
    if (s == prev)
      break;
  }
  // Remove remaining standalone commands (\item, \par, \noindent, etc.)
  static const QRegularExpression itemRe(QStringLiteral("\\\\item\\b\\s*"));
  s.replace(itemRe, QStringLiteral("- "));
  static const QRegularExpression cmdRe(QStringLiteral("\\\\[a-zA-Z]+\\*?"));
  s.remove(cmdRe);
  s.remove(QLatin1Char('{'));
  s.remove(QLatin1Char('}'));
  static const QRegularExpression multiBlankRe(QStringLiteral("\\n{3,}"));
  s.replace(multiBlankRe, QStringLiteral("\n\n"));
  return s.trimmed() + QLatin1Char('\n');
}

QString stripMarkupToPlainText(const QString &text, const QString &ext) {
  QString s = text;
  s.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));

  if (ext == QStringLiteral("org")) {
    static const QRegularExpression directiveRe(QStringLiteral("(?m)^#\\+[^\\n]*\\n?"));
    static const QRegularExpression headingRe(QStringLiteral("(?m)^\\*+\\s+"));
    static const QRegularExpression linkLabelRe(QStringLiteral("\\[\\[[^\\]]+\\]\\[([^\\]]+)\\]\\]"));
    static const QRegularExpression linkBareRe(QStringLiteral("\\[\\[([^\\]]+)\\]\\]"));
    static const QRegularExpression inlineRe(QStringLiteral("(?<!\\w)[*/=_~+]([^\\n*/=_~+]+)[*/=_~+](?!\\w)"));
    s.remove(directiveRe);
    s.remove(headingRe);
    s.replace(linkLabelRe, QStringLiteral("\\1"));
    s.replace(linkBareRe, QStringLiteral("\\1"));
    s.replace(inlineRe, QStringLiteral("\\1"));
  } else if (ext == QStringLiteral("adoc")) {
    static const QRegularExpression commentRe(QStringLiteral("(?m)^//[^\\n]*\\n?"));
    static const QRegularExpression attrRe(QStringLiteral("(?m)^:[a-zA-Z0-9_-]+:[^\\n]*\\n?"));
    static const QRegularExpression headingRe(QStringLiteral("(?m)^=+\\s+"));
    static const QRegularExpression linkRe(QStringLiteral("(?:https?://[^\\s\\[]+|link:[^\\[]+)\\[([^\\]]*)\\]"));
    static const QRegularExpression inlineRe(QStringLiteral("(?<!\\w)[*_`#]+([^\\n*_`#]+)[*_`#]+(?!\\w)"));
    s.remove(commentRe);
    s.remove(attrRe);
    s.remove(headingRe);
    s.replace(linkRe, QStringLiteral("\\1"));
    s.replace(inlineRe, QStringLiteral("\\1"));
  } else {
    // reStructuredText (.rst)
    static const QRegularExpression directiveRe(QStringLiteral("(?m)^\\.\\.\\s+[^\\n]*\\n?"));
    static const QRegularExpression underlineRe(QStringLiteral("(?m)^[=\\-~^\"`#*+]{3,}\\s*$\\n?"));
    static const QRegularExpression linkRe(QStringLiteral("`([^`<]+?)\\s*<[^>]+>`_"));
    static const QRegularExpression codeRe(QStringLiteral("``([^`]+)``"));
    static const QRegularExpression boldRe(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
    static const QRegularExpression italicRe(QStringLiteral("\\*([^*\\n]+)\\*"));
    s.remove(directiveRe);
    s.remove(underlineRe);
    s.replace(linkRe, QStringLiteral("\\1"));
    s.replace(codeRe, QStringLiteral("\\1"));
    s.replace(boldRe, QStringLiteral("\\1"));
    s.replace(italicRe, QStringLiteral("\\1"));
  }

  static const QRegularExpression multiBlankRe(QStringLiteral("\\n{3,}"));
  s.replace(multiBlankRe, QStringLiteral("\n\n"));
  return s.trimmed() + QLatin1Char('\n');
}

} // namespace

DocumentService::DocumentService(QObject *parent) : QObject(parent) {
  const QString savedPrio = getSetting("doc/engine-priority");
  if (!savedPrio.isEmpty())
    m_enginePriority = savedPrio;
  // Session-scoped preview scratch dir: every PDF preview page bitmap and cached office PDF is
  // released when the service goes away (docs review D14).
  m_previewTempDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/ffchan_docprev_XXXXXX"));
  m_previewPool = new QThreadPool(this);
  m_previewPool->setMaxThreadCount(1);
  m_previewPool->setObjectName(QStringLiteral("ffchan-doc-preview"));
  // Keep startup light: only LibreOffice/Pandoc are probed synchronously; the expensive Wine
  // prefix / pywpsrpc scans run on the next event-loop turn (docs review D18).
  detectEnginesInternal(false);
  QTimer::singleShot(0, this, [this]() {
    if (!m_shuttingDown.load())
      detectEnginesInternal(true);
  });
}

void DocumentService::setEnginePriority(const QString &priority) {
  const QString p = priority.isEmpty() ? QStringLiteral("auto") : priority;
  if (p == m_enginePriority)
    return;
  m_enginePriority = p;
  setSetting("doc/engine-priority", m_enginePriority);
  emit enginePriorityChanged();
}

void DocumentService::setManualEnginePath(const QString &engineId, const QString &path) {
  const QString trimmed = path.trimmed();
  if (engineId == QLatin1String("libreoffice")) {
    setSetting("doc/libreoffice-path", trimmed);
  } else if (engineId == QLatin1String("pandoc")) {
    setSetting("doc/pandoc-path", trimmed);
  } else if (engineId == QLatin1String("wine-prefix")) {
    setSetting("doc/wine-prefix", trimmed);
  } else if (engineId == QLatin1String("wine-bin")) {
    setSetting("doc/wine-bin", trimmed);
  } else if (engineId == QLatin1String("linux-wps")) {
    setSetting("doc/linux-wps-path", trimmed);
  } else {
    return;
  }
  detectEngines();
}

DocumentService::~DocumentService() {
  m_shuttingDown.store(true);
  ++m_previewReqId; // invalidate any in-flight rich preview request
  // Wait for the dedicated rich-preview pool: its tasks call back into this object, so tearing
  // the object down while one is running was a use-after-free (docs review D5/R3-P1-09).
  if (m_previewPool) {
    m_previewPool->waitForDone(120000);
    m_previewPool->clear();
  }
  for (const QString &p : m_previewTempPdfs) {
    QFile::remove(p);
  }
  m_previewTempPdfs.clear();
  if (m_installProc) {
    m_installProc->disconnect(this);
    if (m_installProc->state() != QProcess::NotRunning) {
      m_installProc->kill();
      m_installProc->waitForFinished(500);
    }
    m_installProc->deleteLater();
    m_installProc = nullptr;
  }
}

bool DocumentService::hasPdfRender() const {
#ifdef FFCHAN_HAS_QT_PDF
  return true;
#else
  QMutexLocker locker(&m_engineMutex);
  return !m_pdftoppmPath.isEmpty();
#endif
}

void DocumentService::detectEngines() { detectEnginesInternal(true); }

QString DocumentService::pandocPathSnapshot() const {
  QMutexLocker locker(&m_engineMutex);
  return m_pandocPath;
}

QString DocumentService::libreOfficePathSnapshot() const {
  QMutexLocker locker(&m_engineMutex);
  return m_libreOfficePath;
}

void DocumentService::detectEnginesInternal(bool heavyProbe) {
  const QString portableRoot = AppPaths::dataDirectory();
  const QString appDir = QCoreApplication::applicationDirPath();
  const QStringList searchRoots = {portableRoot, appDir};

  auto findFirstExisting = [](const QStringList &candidates) -> QString {
    for (const QString &c : candidates) {
      // A directory or non-executable file must never be reported as a ready engine
      // (docs review D29/DOCE3-15).
      if (!c.isEmpty() && isExecutableFile(c))
        return c;
    }
    return QString();
  };

  // 1. LibreOffice: manual path -> portable bundle -> PATH / system locations
  QString lo;
  const QString manualLo = getSetting("doc/libreoffice-path").trimmed();
  if (!manualLo.isEmpty() && isExecutableFile(manualLo)) {
    lo = manualLo;
  }
  if (lo.isEmpty()) {
    QStringList portableLo;
    for (const QString &root : searchRoots) {
      if (root.isEmpty())
        continue;
      const QDir d(root);
#if defined(Q_OS_WIN)
      portableLo << d.filePath(QStringLiteral("libreoffice/program/soffice.exe"))
                 << d.filePath(QStringLiteral("libreoffice/App/libreoffice/program/soffice.exe"));
#else
      portableLo << d.filePath(QStringLiteral("libreoffice/libreoffice.AppImage"))
                 << d.filePath(QStringLiteral("libreoffice/program/soffice"))
                 << d.filePath(QStringLiteral("libreoffice/soffice"));
#endif
    }
    lo = findFirstExisting(portableLo);
  }
  if (lo.isEmpty())
    lo = QStandardPaths::findExecutable(QStringLiteral("soffice"));
  if (lo.isEmpty())
    lo = QStandardPaths::findExecutable(QStringLiteral("libreoffice"));
#if defined(Q_OS_WIN)
  if (lo.isEmpty()) {
    const QStringList winCandidates = {QStringLiteral("C:/Program Files/LibreOffice/program/soffice.exe"),
                                       QStringLiteral("C:/Program Files (x86)/LibreOffice/program/soffice.exe")};
    lo = findFirstExisting(winCandidates);
  }
#elif defined(Q_OS_MAC)
  if (lo.isEmpty() && QFileInfo::exists(QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice"))) {
    lo = QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice");
  }
#endif

  // 2. Pandoc: manual path -> portable bundle -> PATH / system locations
  QString pd;
  const QString manualPd = getSetting("doc/pandoc-path").trimmed();
  if (!manualPd.isEmpty() && isExecutableFile(manualPd)) {
    pd = manualPd;
  }
  if (pd.isEmpty()) {
    QStringList portablePd;
    for (const QString &root : searchRoots) {
      if (root.isEmpty())
        continue;
      const QDir d(root);
#if defined(Q_OS_WIN)
      portablePd << d.filePath(QStringLiteral("pandoc/pandoc.exe"))
                 << d.filePath(QStringLiteral("pandoc/bin/pandoc.exe"));
#else
      portablePd << d.filePath(QStringLiteral("pandoc/bin/pandoc")) << d.filePath(QStringLiteral("pandoc/pandoc"));
#endif
    }
    pd = findFirstExisting(portablePd);
  }
  if (pd.isEmpty())
    pd = QStandardPaths::findExecutable(QStringLiteral("pandoc"));
#if defined(Q_OS_WIN)
  if (pd.isEmpty()) {
    const QString localApp = qEnvironmentVariable("LOCALAPPDATA");
    const QStringList winPandoc = {localApp + QStringLiteral("/Pandoc/pandoc.exe"),
                                   QStringLiteral("C:/Program Files/Pandoc/pandoc.exe")};
    pd = findFirstExisting(winPandoc);
  }
#endif

  QString ppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));

  QString officeName;
  bool hasWord = false;
  bool hasExcel = false;
  bool hasPpt = false;
#if defined(Q_OS_WIN)
  auto progIdExists = [](const QString &progId) {
    QSettings reg(QStringLiteral("HKEY_CLASSES_ROOT\\%1\\CLSID").arg(progId), QSettings::NativeFormat);
    return !reg.value(QStringLiteral(".")).toString().isEmpty();
  };
  const bool msWord = progIdExists(QStringLiteral("Word.Application"));
  const bool msExcel = progIdExists(QStringLiteral("Excel.Application"));
  const bool msPpt = progIdExists(QStringLiteral("PowerPoint.Application"));
  const bool wpsWord = progIdExists(QStringLiteral("KWPS.Application"));
  const bool wpsExcel = progIdExists(QStringLiteral("KET.Application"));
  const bool wpsPpt = progIdExists(QStringLiteral("KWPP.Application"));
  hasWord = msWord || wpsWord;
  hasExcel = msExcel || wpsExcel;
  hasPpt = msPpt || wpsPpt;
  if (msWord || msExcel || msPpt)
    officeName = QStringLiteral("Microsoft Office");
  else if (wpsWord || wpsExcel || wpsPpt)
    officeName = QStringLiteral("WPS Office");
#endif

  // 3. Wine Office / WPS & Linux native WPS (Linux only)
  QString wineBin;
  QString winePrefix;
  QString wineOfficeName;
  bool hasWineWord = false;
  bool hasWineExcel = false;
  bool hasWinePpt = false;
  QString linuxWpsPath;
  QString linuxWpsPython;
  bool hasLinuxWpsPyRpc = false;

#if defined(Q_OS_LINUX)
  // 3a. Wine binary
  const QString manualWineBin = getSetting("doc/wine-bin").trimmed();
  if (!manualWineBin.isEmpty() && isExecutableFile(manualWineBin)) {
    wineBin = manualWineBin;
  }
  if (wineBin.isEmpty())
    wineBin = QStandardPaths::findExecutable(QStringLiteral("wine"));
  if (wineBin.isEmpty())
    wineBin = QStandardPaths::findExecutable(QStringLiteral("wine64"));

  if (!wineBin.isEmpty()) {
    QStringList candidatePrefixes;
    const QString manualPrefix = getSetting("doc/wine-prefix").trimmed();
    if (!manualPrefix.isEmpty()) {
      candidatePrefixes << manualPrefix;
    } else {
      const QString envPrefix = qEnvironmentVariable("WINEPREFIX").trimmed();
      if (!envPrefix.isEmpty())
        candidatePrefixes << envPrefix;
      const QString home = QDir::homePath();
      candidatePrefixes << (home + QStringLiteral("/.wine"));
      const QStringList prefixContainers = {
          home + QStringLiteral("/.local/share/wineprefixes"),
          home + QStringLiteral("/.var/app/com.usebottles.bottles/data/bottles/bottles"),
          home + QStringLiteral("/.PlayOnLinux/wineprefix"),
      };
      for (const QString &container : prefixContainers) {
        const QDir cd(container);
        if (!cd.exists())
          continue;
        const QStringList subdirs = cd.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &sub : subdirs) {
          candidatePrefixes << cd.filePath(sub);
        }
      }
    }

    auto inspectWinePrefix = [](const QString &prefixDir, QString &outName, bool &outWord, bool &outExcel,
                                bool &outPpt) -> bool {
      const QDir pd(prefixDir);
      if (!pd.exists() || !pd.exists(QStringLiteral("drive_c")))
        return false;

      bool msW = false, msE = false, msP = false;
      bool wpsW = false, wpsE = false, wpsP = false;

      // Fast check via system.reg + user.reg COM ProgIDs (covers 64-bit, Wow6432Node, and HKCU WPS)
      const QStringList regFiles = {
          pd.filePath(QStringLiteral("system.reg")),
          pd.filePath(QStringLiteral("user.reg")),
      };
      for (const QString &rf : regFiles) {
        QFile regFile(rf);
        if (!regFile.open(QIODevice::ReadOnly))
          continue;
        const QByteArray regLower = regFile.read(24 * 1024 * 1024).toLower();
        if (regLower.contains("word.application"))
          msW = true;
        if (regLower.contains("excel.application"))
          msE = true;
        if (regLower.contains("powerpoint.application"))
          msP = true;
        if (regLower.contains("kwps.application"))
          wpsW = true;
        if (regLower.contains("ket.application"))
          wpsE = true;
        if (regLower.contains("kwpp.application"))
          wpsP = true;
      }

      // Fallback executable check in common Program Files & AppData folders
      if (!(msW || msE || msP || wpsW || wpsE || wpsP)) {
        const QStringList pfRoots = {
            pd.filePath(QStringLiteral("drive_c/Program Files")),
            pd.filePath(QStringLiteral("drive_c/Program Files (x86)")),
        };
        const QStringList msSubDirs = {
            QStringLiteral("Microsoft Office/root/Office16"), QStringLiteral("Microsoft Office/Office16"),
            QStringLiteral("Microsoft Office/Office15"),      QStringLiteral("Microsoft Office/Office14"),
            QStringLiteral("Microsoft Office/Office12"),
        };
        auto checkKingsoftRoot = [&](const QDir &ks) {
          if (!ks.exists())
            return;
          const QStringList subs = ks.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
          for (const QString &s : subs) {
            const QDir off6(ks.filePath(s + QStringLiteral("/office6")));
            if (!off6.exists())
              continue;
            if (off6.exists(QStringLiteral("wps.exe")))
              wpsW = true;
            if (off6.exists(QStringLiteral("et.exe")))
              wpsE = true;
            if (off6.exists(QStringLiteral("wpp.exe")))
              wpsP = true;
          }
        };
        for (const QString &pf : pfRoots) {
          for (const QString &sub : msSubDirs) {
            const QDir od(pf + QLatin1Char('/') + sub);
            if (!od.exists())
              continue;
            if (od.exists(QStringLiteral("WINWORD.EXE")))
              msW = true;
            if (od.exists(QStringLiteral("EXCEL.EXE")))
              msE = true;
            if (od.exists(QStringLiteral("POWERPNT.EXE")))
              msP = true;
          }
          checkKingsoftRoot(QDir(pf + QStringLiteral("/Kingsoft/WPS Office")));
        }
        const QDir usersDir(pd.filePath(QStringLiteral("drive_c/users")));
        if (usersDir.exists()) {
          const QStringList users = usersDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
          for (const QString &u : users) {
            checkKingsoftRoot(QDir(usersDir.filePath(u + QStringLiteral("/AppData/Local/Kingsoft/WPS Office"))));
          }
        }
      }

      outWord = msW || wpsW;
      outExcel = msE || wpsE;
      outPpt = msP || wpsP;
      if (msW || msE || msP) {
        outName = QStringLiteral("Wine Microsoft Office");
        return true;
      }
      if (wpsW || wpsE || wpsP) {
        outName = QStringLiteral("Wine WPS Office");
        return true;
      }
      return false;
    };

    if (heavyProbe) { // reading system.reg/user.reg is expensive; defer it (D18)
      for (const QString &pref : candidatePrefixes) {
        QString name;
        bool w = false, e = false, p = false;
        if (inspectWinePrefix(pref, name, w, e, p)) {
          winePrefix = pref;
          wineOfficeName = std::move(name);
          hasWineWord = w;
          hasWineExcel = e;
          hasWinePpt = p;
          break;
        }
      }
    }
    if (winePrefix.isEmpty() && !manualPrefix.isEmpty() && QDir(manualPrefix).exists()) {
      winePrefix = manualPrefix;
    }
  }

  // 3b. Linux native WPS Office
  const QString manualLinuxWps = getSetting("doc/linux-wps-path").trimmed();
  if (!manualLinuxWps.isEmpty() && isExecutableFile(manualLinuxWps)) {
    linuxWpsPath = manualLinuxWps;
  }
  if (linuxWpsPath.isEmpty()) {
    linuxWpsPath = QStandardPaths::findExecutable(QStringLiteral("wps"));
  }
  if (linuxWpsPath.isEmpty()) {
    const QString home = QDir::homePath();
    const QStringList linuxWpsCandidates = {
        QStringLiteral("/opt/kingsoft/wps-office/office6/wps"),
        QStringLiteral("/usr/bin/wps"),
        QStringLiteral("/var/lib/flatpak/exports/bin/com.wps.Office"),
        home + QStringLiteral("/.local/share/flatpak/exports/bin/com.wps.Office"),
    };
    linuxWpsPath = findFirstExisting(linuxWpsCandidates);
  }
  if (!linuxWpsPath.isEmpty()) {
    QStringList pyCandidates;
    const QString venvPy = QDir(portableRoot).filePath(QStringLiteral("pywpsrpc-venv/bin/python"));
    if (QFileInfo::exists(venvPy))
      pyCandidates << venvPy;
    const QString sysPy3 = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (!sysPy3.isEmpty())
      pyCandidates << sysPy3;
    for (const QString &extra : {QStringLiteral("/usr/bin/python3"), QStringLiteral("/usr/local/bin/python3")}) {
      if (QFileInfo::exists(extra))
        pyCandidates << extra;
    }
    pyCandidates.removeDuplicates();
    if (heavyProbe) { // 3 s QProcess probe; skip during the startup fast path (D18)
      for (const QString &py : pyCandidates) {
        QProcess pyCheck;
        pyCheck.start(
            py, QStringList()
                    << QStringLiteral("-c")
                    << QStringLiteral(
                           "import importlib.util, sys; sys.exit(0 if importlib.util.find_spec('pywpsrpc') else 1)"));
        if (pyCheck.waitForFinished(3000) && pyCheck.exitStatus() == QProcess::NormalExit && pyCheck.exitCode() == 0) {
          hasLinuxWpsPyRpc = true;
          linuxWpsPython = py;
          break;
        }
      }
    }
  }
#endif

  // Commit the snapshot under the engine mutex; readers on worker threads copy it atomically
  // (review P1-2/R3-P1-21). Emit only after unlocking.
  bool changed = false;
  {
    QMutexLocker locker(&m_engineMutex);
    changed =
        (lo != m_libreOfficePath || pd != m_pandocPath || ppm != m_pdftoppmPath || officeName != m_officeComName ||
         hasWord != m_hasWordCom || hasExcel != m_hasExcelCom || hasPpt != m_hasPptCom || wineBin != m_wineBin ||
         winePrefix != m_winePrefix || wineOfficeName != m_wineOfficeName || hasWineWord != m_hasWineWord ||
         hasWineExcel != m_hasWineExcel || hasWinePpt != m_hasWinePpt || linuxWpsPath != m_linuxWpsPath ||
         linuxWpsPython != m_linuxWpsPython || hasLinuxWpsPyRpc != m_hasLinuxWpsPyRpc);
    if (changed) {
      m_libreOfficePath = std::move(lo);
      m_pandocPath = std::move(pd);
      m_pdftoppmPath = std::move(ppm);
      m_officeComName = std::move(officeName);
      m_hasWordCom = hasWord;
      m_hasExcelCom = hasExcel;
      m_hasPptCom = hasPpt;
      m_wineBin = std::move(wineBin);
      m_winePrefix = std::move(winePrefix);
      m_wineOfficeName = std::move(wineOfficeName);
      m_hasWineWord = hasWineWord;
      m_hasWineExcel = hasWineExcel;
      m_hasWinePpt = hasWinePpt;
      m_linuxWpsPath = std::move(linuxWpsPath);
      m_linuxWpsPython = std::move(linuxWpsPython);
      m_hasLinuxWpsPyRpc = hasLinuxWpsPyRpc;
    }
  }
  if (changed)
    emit enginesChanged();
}

QVariantMap DocumentService::inspectInstallOptions() const {
  const QString rawArch = QSysInfo::currentCpuArchitecture().toLower();
  const bool isArm64 = rawArch.contains(QStringLiteral("arm64")) || rawArch.contains(QStringLiteral("aarch64"));
  const QString archLabel = isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64");

  QVariantMap info;
#if defined(Q_OS_WIN)
  info[QStringLiteral("platform")] = QStringLiteral("windows");
#elif defined(Q_OS_MAC)
  info[QStringLiteral("platform")] = QStringLiteral("macos");
#else
  info[QStringLiteral("platform")] = QStringLiteral("linux");
#endif
  info[QStringLiteral("hasLibreOffice")] = hasLibreOffice();
  info[QStringLiteral("hasPandoc")] = hasPandoc();
  info[QStringLiteral("hasOfficeCom")] = hasOfficeCom();
  info[QStringLiteral("officeComName")] = m_officeComName;
  info[QStringLiteral("hasWordCom")] = m_hasWordCom;
  info[QStringLiteral("hasExcelCom")] = m_hasExcelCom;
  info[QStringLiteral("hasPptCom")] = m_hasPptCom;
  info[QStringLiteral("hasWineOffice")] = hasWineOffice();
  info[QStringLiteral("wineOfficeName")] = m_wineOfficeName;
  info[QStringLiteral("wineBin")] = m_wineBin;
  info[QStringLiteral("winePrefix")] = m_winePrefix;
  info[QStringLiteral("winePrefixManual")] = getSetting("doc/wine-prefix");
  info[QStringLiteral("wineBinManual")] = getSetting("doc/wine-bin");
  info[QStringLiteral("hasWineWord")] = m_hasWineWord;
  info[QStringLiteral("hasWineExcel")] = m_hasWineExcel;
  info[QStringLiteral("hasWinePpt")] = m_hasWinePpt;
  info[QStringLiteral("hasLinuxWps")] = hasLinuxWps();
  info[QStringLiteral("hasLinuxWpsBinary")] = hasLinuxWpsBinary();
  info[QStringLiteral("linuxWpsPath")] = m_linuxWpsPath;
  info[QStringLiteral("linuxWpsManualPath")] = getSetting("doc/linux-wps-path");
  info[QStringLiteral("hasLinuxWpsPyRpc")] = m_hasLinuxWpsPyRpc;
  const QString pyVenvDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("pywpsrpc-venv"));
  info[QStringLiteral("pywpsrpcCmd")] =
      QStringLiteral("python3 -m venv '%1' && '%1/bin/pip' install pywpsrpc").arg(pyVenvDir);
  info[QStringLiteral("pywpsrpcCmdMirror")] =
      QStringLiteral(
          "python3 -m venv '%1' && '%1/bin/pip' install -i https://pypi.tuna.tsinghua.edu.cn/simple pywpsrpc")
          .arg(pyVenvDir);
  info[QStringLiteral("wpsLinuxWebsite")] = QStringLiteral("https://linux.wps.cn/");
  info[QStringLiteral("wpsWinWebsite")] = QStringLiteral("https://www.wps.cn/");
  info[QStringLiteral("msOfficeWebsite")] = QStringLiteral("https://www.microsoft.com/microsoft-365");
  info[QStringLiteral("arch")] = archLabel;
  info[QStringLiteral("portableDir")] = AppPaths::dataDirectory();
  info[QStringLiteral("libreOfficePath")] = m_libreOfficePath;
  info[QStringLiteral("pandocPath")] = m_pandocPath;
  info[QStringLiteral("libreOfficeManualPath")] = getSetting("doc/libreoffice-path");
  info[QStringLiteral("pandocManualPath")] = getSetting("doc/pandoc-path");
  info[QStringLiteral("libreOfficeDiskEst")] = QStringLiteral("~600–800 MB");
  info[QStringLiteral("pandocDiskEst")] = QStringLiteral("~100–150 MB");
  // Direct users to the China mirrors instead of the upstream project pages;
  // these are the same downloads, just cached locally.
  info[QStringLiteral("libreOfficeWebsite")] = QStringLiteral("https://mirrors.tuna.tsinghua.edu.cn/libreoffice/");
  info[QStringLiteral("pandocWebsite")] = QStringLiteral("https://mirrors.lzu.edu.cn/github-release/jgm/pandoc/");
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
  info[QStringLiteral("canBinaryInstallPandoc")] = true;
#else
  info[QStringLiteral("canBinaryInstallPandoc")] = false;
#endif
  // LibreOffice is package-manager only now (deb/rpm/winget); no portable
  // AppImage download button.
  info[QStringLiteral("canBinaryInstallLibreOffice")] = false;

  QString pmName;
  QString loCmd;
  QString pdCmd;
  bool canAutoInstall = false;

#if defined(Q_OS_WIN)
  if (!QStandardPaths::findExecutable(QStringLiteral("winget")).isEmpty()) {
    pmName = QStringLiteral("winget");
    loCmd = QStringLiteral("winget install -e --id TheDocumentFoundation.LibreOffice");
    pdCmd = QStringLiteral("winget install -e --id JohnMacFarlane.Pandoc");
    canAutoInstall = true;
  }
#elif defined(Q_OS_LINUX)
  const bool hasPkexec = !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty();
  if (!QStandardPaths::findExecutable(QStringLiteral("pacman")).isEmpty()) {
    pmName = QStringLiteral("pacman");
    loCmd = QStringLiteral("sudo pacman -S --needed --noconfirm libreoffice-fresh");
    pdCmd = QStringLiteral("sudo pacman -S --needed --noconfirm pandoc");
    canAutoInstall = hasPkexec;
  } else if (!QStandardPaths::findExecutable(QStringLiteral("apt-get")).isEmpty()) {
    pmName = QStringLiteral("apt");
    loCmd = QStringLiteral("sudo apt-get update && sudo apt-get install -y libreoffice");
    pdCmd = QStringLiteral("sudo apt-get update && sudo apt-get install -y pandoc");
    canAutoInstall = hasPkexec;
  } else if (!QStandardPaths::findExecutable(QStringLiteral("dnf")).isEmpty()) {
    pmName = QStringLiteral("dnf");
    loCmd = QStringLiteral("sudo dnf install -y libreoffice");
    pdCmd = QStringLiteral("sudo dnf install -y pandoc");
    canAutoInstall = hasPkexec;
  } else if (!QStandardPaths::findExecutable(QStringLiteral("zypper")).isEmpty()) {
    pmName = QStringLiteral("zypper");
    loCmd = QStringLiteral("sudo zypper --non-interactive install libreoffice");
    pdCmd = QStringLiteral("sudo zypper --non-interactive install pandoc");
    canAutoInstall = hasPkexec;
  } else if (!QStandardPaths::findExecutable(QStringLiteral("flatpak")).isEmpty()) {
    pmName = QStringLiteral("flatpak");
    loCmd = QStringLiteral("flatpak install -y flathub org.libreoffice.LibreOffice");
    pdCmd = QString();
    canAutoInstall = true;
  }
#endif

  info[QStringLiteral("packageManager")] = pmName;
  info[QStringLiteral("libreOfficeCmd")] = loCmd;
  info[QStringLiteral("pandocCmd")] = pdCmd;
  info[QStringLiteral("canAutoInstall")] = canAutoInstall;
  return info;
}

void DocumentService::clearInstallLog() {
  if (!m_installLog.isEmpty()) {
    m_installLog.clear();
    emit installLogChanged();
  }
}

void DocumentService::copyToClipboard(const QString &text) const {
  if (QClipboard *cb = QGuiApplication::clipboard()) {
    cb->setText(text);
  }
}

void DocumentService::openUrl(const QString &url) const {
  if (!url.isEmpty()) {
    QDesktopServices::openUrl(QUrl(url));
  }
}

void DocumentService::installEngine(const QString &engineId, bool useChinaMirror) {
  if (m_installProc)
    return;
  const QVariantMap opts = inspectInstallOptions();
  const QString pm = opts.value(QStringLiteral("packageManager")).toString();
  const bool isLo = (engineId == QLatin1String("libreoffice"));
  const bool isPd = (engineId == QLatin1String("pandoc"));
  const bool isPyWpsRpc = (engineId == QLatin1String("pywpsrpc"));
  if (!isLo && !isPd && !isPyWpsRpc)
    return;

  QString program;
  QStringList args;
#if defined(Q_OS_WIN)
  Q_UNUSED(useChinaMirror);
  if (pm == QLatin1String("winget") && (isLo || isPd)) {
    program = QStringLiteral("winget");
    args << QStringLiteral("install") << QStringLiteral("-e") << QStringLiteral("--id")
         << (isLo ? QStringLiteral("TheDocumentFoundation.LibreOffice") : QStringLiteral("JohnMacFarlane.Pandoc"))
         << QStringLiteral("--accept-package-agreements") << QStringLiteral("--accept-source-agreements");
  }
#elif defined(Q_OS_LINUX)
  if (isPyWpsRpc) {
    // Pick a Python interpreter that actually has the ssl module. Distro or
    // PATH python3 builds without _ssl cannot talk to PyPI over HTTPS (the
    // old script died with "The 'ssl' module is unavailable"), while the
    // system /usr/bin/python3 usually can.
    QStringList pyCandidates;
    const QString pathPy = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (!pathPy.isEmpty())
      pyCandidates << pathPy;
    for (const QString &candidate : {QStringLiteral("/usr/bin/python3"), QStringLiteral("/usr/local/bin/python3"),
                                     QStringLiteral("/usr/bin/python3.12"), QStringLiteral("/usr/bin/python3.11"),
                                     QStringLiteral("/usr/bin/python3.13")}) {
      if (QFileInfo::exists(candidate))
        pyCandidates << candidate;
    }
    pyCandidates.removeDuplicates();

    QString py3;
    bool pyHasSsl = false;
    for (const QString &candidate : pyCandidates) {
      QProcess probe;
      probe.start(candidate, QStringList() << QStringLiteral("-c") << QStringLiteral("import ssl"));
      if (probe.waitForFinished(2500) && probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0) {
        py3 = candidate;
        pyHasSsl = true;
        break;
      }
    }
    if (py3.isEmpty() && !pyCandidates.isEmpty())
      py3 = pyCandidates.first();

    if (!py3.isEmpty()) {
      const QString venvDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("pywpsrpc-venv"));
      const QString mirrorFlag =
          useChinaMirror ? QStringLiteral(" -i https://pypi.tuna.tsinghua.edu.cn/simple") : QString();
      const QString sslNote =
          pyHasSsl ? QStringLiteral("echo 'Python has ssl: %1'\n").arg(py3)
                   : QStringLiteral("echo 'Warning: %1 has no ssl module; will try the HTTP mirror.'\n").arg(py3);
      const QString cmd =
          QStringLiteral("set -e\n"
                         "VENV=%1\n"
                         "PY=%2\n"
                         "%3"
                         "echo 'Creating isolated venv:' \"$VENV\"\n"
                         "if [ -x \"$VENV/bin/python\" ] && ! \"$VENV/bin/python\" -c 'import ssl' 2>/dev/null; then\n"
                         "  echo 'Existing venv has no ssl; recreating it...'\n"
                         "  rm -rf \"$VENV\"\n"
                         "fi\n"
                         "if [ ! -x \"$VENV/bin/python\" ]; then \"$PY\" -m venv \"$VENV\"; fi\n"
                         "if [ ! -x \"$VENV/bin/pip\" ]; then \"$VENV/bin/python\" -m ensurepip --upgrade; fi\n"
                         "echo 'Installing pywpsrpc...'\n"
                         "if \"$VENV/bin/python\" -c 'import ssl' 2>/dev/null; then\n"
                         "  \"$VENV/bin/pip\" install%4 --upgrade pip pywpsrpc\n"
                         "else\n"
                         "  echo 'SSL module missing; retrying over HTTP mirror...'\n"
                         "  \"$VENV/bin/pip\" install --index-url http://pypi.tuna.tsinghua.edu.cn/simple "
                         "--trusted-host pypi.tuna.tsinghua.edu.cn --upgrade pip pywpsrpc\n"
                         "fi\n"
                         "echo 'pywpsrpc ready.'\n")
              .arg(shellSingleQuote(venvDir), shellSingleQuote(py3), sslNote, mirrorFlag);
      program = QStringLiteral("/bin/sh");
      args << QStringLiteral("-c") << cmd;
    } else {
      program = QStringLiteral("/bin/sh");
      args << QStringLiteral("-c")
           << QStringLiteral("echo 'No python3 found. Install python3 and python3-venv first.'; exit 1");
    }
  } else if (pm == QLatin1String("pacman")) {
    program = QStringLiteral("pkexec");
    args << QStringLiteral("pacman") << QStringLiteral("-S") << QStringLiteral("--needed")
         << QStringLiteral("--noconfirm") << (isLo ? QStringLiteral("libreoffice-fresh") : QStringLiteral("pandoc"));
  } else if (pm == QLatin1String("apt")) {
    program = QStringLiteral("pkexec");
    args << QStringLiteral("sh") << QStringLiteral("-c")
         << (isLo ? QStringLiteral("apt-get update && apt-get install -y libreoffice")
                  : QStringLiteral("apt-get update && apt-get install -y pandoc"));
  } else if (pm == QLatin1String("dnf")) {
    program = QStringLiteral("pkexec");
    args << QStringLiteral("dnf") << QStringLiteral("install") << QStringLiteral("-y")
         << (isLo ? QStringLiteral("libreoffice") : QStringLiteral("pandoc"));
  } else if (pm == QLatin1String("zypper")) {
    program = QStringLiteral("pkexec");
    args << QStringLiteral("zypper") << QStringLiteral("--non-interactive") << QStringLiteral("install")
         << (isLo ? QStringLiteral("libreoffice") : QStringLiteral("pandoc"));
  } else if (pm == QLatin1String("flatpak") && isLo) {
    program = QStringLiteral("flatpak");
    args << QStringLiteral("install") << QStringLiteral("-y") << QStringLiteral("flathub")
         << QStringLiteral("org.libreoffice.LibreOffice");
  }
#endif

  if (program.isEmpty()) {
    emit installFinished(false, QStringLiteral("当前环境未检测到可用包管理器，请复制命令或从官网安装"));
    return;
  }

  m_installLog = QStringLiteral("> %1 %2\n").arg(program, args.join(QLatin1Char(' ')));
  emit installLogChanged();

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (!m_installProc)
      return;
    m_installLog += QString::fromUtf8(m_installProc->readAllStandardOutput());
    if (m_installLog.size() > 32768)
      m_installLog = m_installLog.right(32768);
    emit installLogChanged();
  });
  // A failed start (pkexec/winget removed, policy denied, ...) never emits finished(), which
  // used to leave installing() stuck true forever (docs review D7/R3-P1-08).
  connect(m_installProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (!m_installProc)
      return;
    if (error == QProcess::FailedToStart) {
      const QString message = QStringLiteral("无法启动安装进程: %1").arg(m_installProc->errorString());
      m_installLog += message + QLatin1Char('\n');
      m_installProc->deleteLater();
      m_installProc = nullptr;
      emit installLogChanged();
      emit installingChanged();
      emit installFinished(false, message);
    } else if (error != QProcess::UnknownError) {
      m_installLog += QStringLiteral("安装进程错误: %1\n").arg(m_installProc->errorString());
      emit installLogChanged();
    }
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int code, QProcess::ExitStatus st) {
            if (m_installProc) {
              m_installLog += QString::fromUtf8(m_installProc->readAllStandardOutput());
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            emit installLogChanged();
            emit installingChanged();
            const bool ok = (st == QProcess::NormalExit && code == 0);
            if (ok)
              detectEngines();
            emit installFinished(ok, ok ? QStringLiteral("安装完成") : QStringLiteral("安装未完成或已取消"));
          });
  emit installingChanged();
  m_installProc->start(program, args);
}

void DocumentService::installBinaryEngine(const QString &engineId, bool useChinaMirror) {
  if (m_installProc)
    return;
  if (engineId == QLatin1String("libreoffice")) {
    // LibreOffice is maintained by the distro/winget package manager now; the
    // portable AppImage zipped inside the app is not a supported install path.
    emit installFinished(false, QStringLiteral("LibreOffice 请使用包管理器安装"));
    return;
  }
  if (engineId != QLatin1String("pandoc"))
    return;
  Q_UNUSED(useChinaMirror);

  const QString rawArch = QSysInfo::currentCpuArchitecture().toLower();
  const bool isArm64 = rawArch.contains(QStringLiteral("arm64")) || rawArch.contains(QStringLiteral("aarch64"));
  const QString targetDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("pandoc"));
  QString program;
  QStringList args;
  QString stdinScript;
  QString logHeader;

#if defined(Q_OS_WIN)
  const QString url = QStringLiteral("https://mirrors.lzu.edu.cn/github-release/jgm/pandoc/pandoc%203.14/"
                                     "pandoc-3.14-windows-x86_64.zip");
  const auto psQuote = [](QString value) {
    value.replace(QLatin1Char('\''), QStringLiteral("''"));
    return value;
  };
  stdinScript = QStringLiteral(R"PS1($ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$url = '__URL__'
$zip = Join-Path $env:TEMP 'ffchan-pandoc.zip'
$extract = Join-Path $env:TEMP 'ffchan-pandoc-extract'
$target = '__TARGET__'
Remove-Item -Force -Recurse -ErrorAction SilentlyContinue $extract
New-Item -ItemType Directory -Force -Path $target, $extract | Out-Null
Write-Output "Downloading pandoc ..."
if (Get-Command curl.exe -ErrorAction SilentlyContinue) {
  & curl.exe -fL --retry 2 --progress-bar -o $zip $url
  if ($LASTEXITCODE -ne 0) { throw "curl.exe failed with exit code $LASTEXITCODE" }
} else {
  Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $zip
}
Write-Output "Extracting pandoc to $target ..."
if (Get-Command tar.exe -ErrorAction SilentlyContinue) {
  & tar.exe -xf $zip -C $extract
  if ($LASTEXITCODE -ne 0) { throw "tar.exe failed with exit code $LASTEXITCODE" }
} else {
  Expand-Archive -LiteralPath $zip -DestinationPath $extract -Force
}
$src = Get-ChildItem -Path $extract -Recurse -Filter 'pandoc.exe' | Select-Object -First 1
if (-not $src) { throw 'pandoc.exe was not found inside the downloaded archive' }
Copy-Item -Force $src.FullName (Join-Path $target 'pandoc.exe')
foreach ($name in @('pandoc-server.exe', 'pandoc-lua.exe')) {
  $extra = Get-ChildItem -Path $extract -Recurse -Filter $name | Select-Object -First 1
  if ($extra) { Copy-Item -Force $extra.FullName (Join-Path $target $name) }
}
Remove-Item -Force -Recurse -ErrorAction SilentlyContinue $extract
Remove-Item -Force -ErrorAction SilentlyContinue $zip
& (Join-Path $target 'pandoc.exe') --version | Select-Object -First 1 | Write-Output
)PS1");
  stdinScript.replace(QStringLiteral("__URL__"), psQuote(url));
  stdinScript.replace(QStringLiteral("__TARGET__"), psQuote(targetDir));
  program = QStandardPaths::findExecutable(QStringLiteral("powershell"));
  if (program.isEmpty())
    program = QStringLiteral("powershell.exe");
  args << QStringLiteral("-NoProfile") << QStringLiteral("-NonInteractive") << QStringLiteral("-ExecutionPolicy")
       << QStringLiteral("Bypass") << QStringLiteral("-Command") << QStringLiteral("-");
  logHeader = QStringLiteral("Windows · portable Pandoc 3.14 (%1, LZU mirror)")
                  .arg(isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64"));
#elif defined(Q_OS_LINUX)
  const QString archSuffix = isArm64 ? QStringLiteral("arm64") : QStringLiteral("amd64");
  const QString ver = QStringLiteral("3.14");
  // LZU mirrors GitHub releases; the version directory contains a space, which
  // must stay percent-encoded when passed to curl/wget.
  const QString url =
      QStringLiteral("https://mirrors.lzu.edu.cn/github-release/jgm/pandoc/pandoc%203.14/pandoc-%1-linux-%2.tar.gz")
          .arg(ver, archSuffix);
  QString script =
      QStringLiteral("set -e\n"
                     "TARGET_DIR=%1\n"
                     "mkdir -p \"$TARGET_DIR\"\n"
                     "TMP_TGZ=\"$TARGET_DIR/pandoc.tar.gz\"\n"
                     "echo 'Downloading pandoc ...'\n"
                     "if command -v curl >/dev/null 2>&1; then curl -fL --progress-bar %2 -o \"$TMP_TGZ\"; "
                     "else wget -O \"$TMP_TGZ\" %2; fi\n"
                     "echo 'Extracting pandoc ...'\n"
                     "tar -xzf \"$TMP_TGZ\" -C \"$TARGET_DIR\" --strip-components=1\n"
                     "rm -f \"$TMP_TGZ\"\n"
                     "chmod +x \"$TARGET_DIR/bin/pandoc\" 2>/dev/null || true\n"
                     "echo 'Done.'\n")
          .arg(shellSingleQuote(targetDir), shellSingleQuote(url));
  program = QStringLiteral("/bin/sh");
  args << QStringLiteral("-c") << script;
  logHeader = QStringLiteral("Linux · portable Pandoc 3.14 (LZU mirror, %1)")
                  .arg(isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64"));
#else
  Q_UNUSED(useChinaMirror);
  emit installFinished(false, QStringLiteral("当前系统不支持便携安装，请使用包管理器"));
  return;
#endif

  m_installLog = QStringLiteral("> Portable binary install: %1\n").arg(logHeader);
  emit installLogChanged();

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (!m_installProc)
      return;
    m_installLog += QString::fromUtf8(m_installProc->readAllStandardOutput());
    if (m_installLog.size() > 32768)
      m_installLog = m_installLog.right(32768);
    emit installLogChanged();
  });
  // A failed start (pkexec/winget removed, policy denied, ...) never emits finished(), which
  // used to leave installing() stuck true forever (docs review D7/R3-P1-08).
  connect(m_installProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (!m_installProc)
      return;
    if (error == QProcess::FailedToStart) {
      const QString message = QStringLiteral("无法启动安装进程: %1").arg(m_installProc->errorString());
      m_installLog += message + QLatin1Char('\n');
      m_installProc->deleteLater();
      m_installProc = nullptr;
      emit installLogChanged();
      emit installingChanged();
      emit installFinished(false, message);
    } else if (error != QProcess::UnknownError) {
      m_installLog += QStringLiteral("安装进程错误: %1\n").arg(m_installProc->errorString());
      emit installLogChanged();
    }
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int code, QProcess::ExitStatus st) {
            if (m_installProc) {
              m_installLog += QString::fromUtf8(m_installProc->readAllStandardOutput());
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            emit installLogChanged();
            emit installingChanged();
            const bool ok = (st == QProcess::NormalExit && code == 0);
            if (ok)
              detectEngines();
            emit installFinished(ok, ok ? QStringLiteral("便携包解压安装完成") : QStringLiteral("下载或解压失败"));
          });
  if (!stdinScript.isEmpty()) {
    connect(m_installProc, &QProcess::started, this, [this, stdinScript]() {
      if (!m_installProc)
        return;
      m_installProc->write(stdinScript.toUtf8());
      m_installProc->closeWriteChannel();
    });
  }
  emit installingChanged();
  m_installProc->start(program, args);
}

QStringList DocumentService::allTargetFormats() const {
  return {// Documents & Office (OOXML + 97-2003 + ODF + WPS + XPS)
          "pdf", "xps", "docx", "docm", "dotx", "dotm", "doc", "dot", "odt", "ott", "fodt", "rtf", "wps", "wpt", "ofd",
          "pptx", "pptm", "ppsx", "ppsm", "potx", "potm", "ppt", "pps", "pot", "odp", "otp", "fodp", "dps", "dpt",
          "xlsx", "xlsm", "xltx", "xltm", "xlsb", "xls", "xlt", "ods", "ots", "fods", "et", "ett",
          // Markup & Ebook
          "md", "html", "txt", "epub", "rst", "tex", "org", "adoc",
          // Tabular & Structured Data
          "csv", "tsv", "json", "yaml", "xml",
          // Export Pages as Images
          "png", "jpg", "webp"};
}

QStringList DocumentService::supportedInputExtensions() const {
  return {"docx", "docm", "dotx", "dotm", "doc",  "dot",  "odt",  "ott",  "fodt", "rtf",  "wps",      "wpt",  "ofd",
          "xps",  "oxps", "pptx", "pptm", "ppsx", "ppsm", "potx", "potm", "ppam", "sldx", "sldm",     "ppt",  "pps",
          "pot",  "odp",  "otp",  "fodp", "dps",  "dpt",  "xlsx", "xlsm", "xltx", "xltm", "xlam",     "xlsb", "xls",
          "xlt",  "ods",  "ots",  "fods", "et",   "ett",  "csv",  "tsv",  "pdf",  "md",   "markdown", "txt",  "html",
          "htm",  "epub", "rst",  "tex",  "org",  "adoc", "json", "yaml", "yml",  "xml"};
}

bool DocumentService::isImageTarget(const QString &targetExt) const {
  const QString e = targetExt.toLower();
  return e == "png" || e == "jpg" || e == "jpeg" || e == "webp";
}

QStringList DocumentService::compatibleTargets(const QString &inputPathOrExt) const {
  if (inputPathOrExt.trimmed().isEmpty()) {
    return allTargetFormats();
  }

  QString ext = inputPathOrExt.contains('.') ? QFileInfo(inputPathOrExt).suffix().toLower() : inputPathOrExt.toLower();

  if (isPptOoxml(ext) || ext == "ppt" || ext == "pps" || ext == "pot" || isOdfPpt(ext) || ext == "dps" ||
      ext == "dpt") {
    return {"pdf", "xps", "png", "jpg", "webp", "pptx", "pptm", "ppsx", "ppsm", "potx", "potm",
            "ppt", "pps", "pot", "odp", "otp",  "fodp", "dps",  "dpt",  "html", "txt"};
  }
  if (isExcelOoxml(ext) || ext == "xls" || ext == "xlsb" || ext == "xlt" || isOdfExcel(ext) || ext == "et" ||
      ext == "ett") {
    return {"pdf", "xps", "png", "jpg",  "webp", "docx", "doc", "xlsx", "xlsm", "xltx", "xltm", "xlsb", "xls",
            "xlt", "ods", "ots", "fods", "et",   "ett",  "csv", "tsv",  "html", "md",   "txt",  "json", "yaml"};
  }
  if (ext == QLatin1String("ofd")) {
    // Fixed-layout OFD packages: the native reader extracts Real Unicode text, but it cannot
    // render the layout, so only editable/text targets are useful. PDF/PNG still need an OFD
    // reader (WPS etc.) and are listed last so the default target stays DOCX.
    return {"docx", "doc", "rtf", "txt", "md", "html", "pdf"};
  }
  if (isWordOoxml(ext) || ext == "doc" || ext == "dot" || isOdfWord(ext) || ext == "rtf" || ext == "wps" ||
      ext == "wpt") {
    return {"pdf", "xps",  "png", "jpg", "webp", "docx", "docm", "dotx", "dotm", "doc",  "dot", "odt",
            "ott", "fodt", "wps", "wpt", "ofd",  "rtf",  "html", "md",   "txt",  "epub", "rst", "tex"};
  }
  if (ext == "csv" || ext == "tsv") {
    return {"csv", "tsv",  "json", "yaml", "md",   "html", "docx", "doc", "pdf", "png",
            "jpg", "webp", "txt",  "xlsx", "xlsm", "xltx", "xlsb", "xls", "ods"};
  }
  if (ext == "json" || ext == "yaml" || ext == "yml") {
    return {"json", "yaml", "csv", "md", "html", "pdf", "png", "jpg", "webp", "txt"};
  }
  if (ext == "md" || ext == "markdown" || ext == "html" || ext == "htm" || ext == "txt" || ext == "rst" ||
      ext == "tex" || ext == "org" || ext == "adoc" || ext == "epub" || ext == "xml") {
    return {"pdf",  "png", "jpg", "webp", "html", "md",  "txt", "docx", "docm",
            "dotx", "doc", "odt", "rtf",  "epub", "rst", "tex", "org",  "adoc"};
  }
  if (ext == "pdf") {
    return {"xps", "png", "jpg", "webp", "docx", "docm", "dotx", "doc", "odt", "rtf", "html", "md", "txt"};
  }
  if (ext == "xps" || ext == "oxps") {
    return {"pdf", "png", "jpg", "webp", "docx", "doc", "odt", "rtf", "html", "md", "txt"};
  }
  return allTargetFormats();
}

QString DocumentService::missingEngineFor(const QString &inputPathOrExt, const QString &targetExt) const {
  if (inputPathOrExt.trimmed().isEmpty() || targetExt.trimmed().isEmpty()) {
    return QString();
  }
  const QString inExt =
      inputPathOrExt.contains('.') ? QFileInfo(inputPathOrExt).suffix().toLower() : inputPathOrExt.toLower();
  const QString outExt = targetExt.trimmed().toLower();
  if (inExt.isEmpty() || outExt.isEmpty())
    return QString();

  if (isImageTarget(outExt) && !hasPdfRender()) {
    return QStringLiteral("pdfrender");
  }

  // Pandoc-only targets or markup-to-rich pairs that native cannot faithfully write
  const bool pandocOutOnly =
      (outExt == QLatin1String("epub") || outExt == QLatin1String("rst") || outExt == QLatin1String("tex") ||
       outExt == QLatin1String("org") || outExt == QLatin1String("adoc"));
  const bool markupIn = (inExt == QLatin1String("rst") || inExt == QLatin1String("tex") ||
                         inExt == QLatin1String("org") || inExt == QLatin1String("adoc"));
  if (!hasPandoc() &&
      (pandocOutOnly || (markupIn && outExt != QLatin1String("txt") && outExt != QLatin1String("html") &&
                         outExt != QLatin1String("pdf") && !isImageTarget(outExt)))) {
    return QStringLiteral("pandoc");
  }

  // Determine whether an Office-class engine (LibreOffice / Windows Office / Wine Office / Linux WPS) is available
  const bool wordFamily = isWordOoxml(inExt) || inExt == QLatin1String("doc") || inExt == QLatin1String("dot") ||
                          inExt == QLatin1String("rtf") || inExt == QLatin1String("odt") ||
                          inExt == QLatin1String("wps") || inExt == QLatin1String("pdf");
  const bool excelFamily = isExcelOoxml(inExt) || inExt == QLatin1String("xls") || inExt == QLatin1String("xlsb") ||
                           inExt == QLatin1String("xlt") || inExt == QLatin1String("ods") ||
                           inExt == QLatin1String("et") || inExt == QLatin1String("csv") ||
                           inExt == QLatin1String("tsv");
  const bool pptFamily = isPptOoxml(inExt) || inExt == QLatin1String("ppt") || inExt == QLatin1String("pps") ||
                         inExt == QLatin1String("pot") || inExt == QLatin1String("odp") ||
                         inExt == QLatin1String("dps");

  const bool hasCapableOffice = hasLibreOffice() || hasLinuxWps() || (wordFamily && (m_hasWordCom || m_hasWineWord)) ||
                                (excelFamily && (m_hasExcelCom || m_hasWineExcel)) ||
                                (pptFamily && (m_hasPptCom || m_hasWinePpt)) ||
                                (!wordFamily && !excelFamily && !pptFamily && (hasOfficeCom() || hasWineOffice()));

  const bool legacyIn = isLegacyOffice(inExt) || inExt == QLatin1String("xlsb");
  const bool officeOutOnly =
      (outExt == QLatin1String("xls") || outExt == QLatin1String("xlt") || outExt == QLatin1String("xlsb") ||
       outExt == QLatin1String("xlsm") || outExt == QLatin1String("xltx") || outExt == QLatin1String("xltm") ||
       outExt == QLatin1String("xlam") || outExt == QLatin1String("et") || outExt == QLatin1String("ett") ||
       outExt == QLatin1String("ppt") || outExt == QLatin1String("pps") || outExt == QLatin1String("pot") ||
       outExt == QLatin1String("dps") || outExt == QLatin1String("dpt") || isPptOoxml(outExt) ||
       outExt == QLatin1String("docm") || outExt == QLatin1String("dotx") || outExt == QLatin1String("dotm") ||
       outExt == QLatin1String("dot") || outExt == QLatin1String("wps") || outExt == QLatin1String("wpt") ||
       outExt == QLatin1String("ofd") || isOdfWord(outExt) || isOdfExcel(outExt) || isOdfPpt(outExt));
  const bool pdfToEditableOffice =
      (inExt == QLatin1String("pdf") &&
       (isWordOoxml(outExt) || outExt == QLatin1String("doc") || isOdfWord(outExt) || outExt == QLatin1String("rtf")));
  const bool legacyNeedsOffice = legacyIn && outExt != QLatin1String("txt");

  // docx/pptx/xlsx -> pdf is the most common conversion, and the native fallback silently
  // drops layout/images/page numbers. Prompt for an Office engine instead of degrading quietly
  // (docs review R3-P1-07/DOCE3-05).
  const bool pdfTargetNeedsOffice =
      outExt == QLatin1String("pdf") && inExt != QLatin1String("pdf") &&
      (isWordOoxml(inExt) || isPptOoxml(inExt) || isExcelOoxml(inExt) || isOdfWord(inExt) || isOdfExcel(inExt) ||
       isOdfPpt(inExt) || inExt == QLatin1String("rtf") || isLegacyOffice(inExt));

  if (!hasCapableOffice && (officeOutOnly || pdfToEditableOffice || legacyNeedsOffice || pdfTargetNeedsOffice)) {
    return QStringLiteral("office");
  }

  return QString();
}

QString DocumentService::readTextPreview(const QString &filePath, int maxChars) const {
  static const QStringList textLike = {"txt",  "md",  "markdown", "csv", "tsv", "json", "yaml", "yml",
                                       "html", "htm", "xml",      "rst", "tex", "org",  "adoc", "rtf"};
  const QString ext = QFileInfo(filePath).suffix().toLower();
  if (!textLike.contains(ext))
    return QString();

  QFile f(filePath);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
    return QString();
  QTextStream ts(&f);
  QString content = ts.read(maxChars);
  if (!ts.atEnd())
    content += QStringLiteral("\n\n... (已截断预览)");
  return content;
}

QVariantMap DocumentService::previewDocument(const QString &filePath, int pageIndex, int maxChars) const {
  QVariantMap res;
  res["mode"] = QStringLiteral("none");
  res["text"] = QString();
  res["imageUrl"] = QString();
  res["pageCount"] = 0;
  res["pageIndex"] = 0;

  if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    return res;
  const QString ext = QFileInfo(filePath).suffix().toLower();

  auto truncateText = [maxChars](QString t) {
    if (t.size() > maxChars) {
      t = t.left(maxChars) + QStringLiteral("\n\n... (已截断预览)");
    }
    return t;
  };

  if (ext == QStringLiteral("pdf")) {
#ifdef FFCHAN_HAS_QT_PDF
    QPdfDocument pdf;
    if (pdf.load(filePath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
      const int count = pdf.pageCount();
      const int idx = qBound(0, pageIndex, count - 1);
      const QSizeF ptSize = pdf.pagePointSize(idx);
      const double maxSide = qMax(ptSize.width(), ptSize.height());
      const double scale = (maxSide > 0.0) ? qBound(1.0, 1800.0 / maxSide, 3.0) : 2.0;
      const QSize pxSize(qMax(1, qRound(ptSize.width() * scale)), qMax(1, qRound(ptSize.height() * scale)));
      QImage rendered = pdf.render(idx, pxSize);
      if (!rendered.isNull()) {
        QImage pageImg(rendered.size(), QImage::Format_RGB32);
        pageImg.fill(Qt::white);
        QPainter p(&pageImg);
        p.drawImage(0, 0, rendered);
        p.end();
        const QString previewDir =
            (m_previewTempDir && m_previewTempDir->isValid()) ? m_previewTempDir->path() : QDir::tempPath();
        const QString previewPath = QDir(previewDir)
                                        .filePath(QStringLiteral("pdf_preview_%1_%2.png")
                                                      .arg(QString::number(static_cast<qulonglong>(qHash(filePath))))
                                                      .arg(idx));
        if (pageImg.save(previewPath, "PNG")) {
          res["mode"] = QStringLiteral("image");
          res["imageUrl"] = QUrl::fromLocalFile(previewPath).toString();
          res["pageCount"] = count;
          res["pageIndex"] = idx;
          res["pageText"] = pdf.getAllText(idx).text().trimmed();
          return res;
        }
      }
    }
#endif
    const QString pdftotextBin = QStandardPaths::findExecutable(QStringLiteral("pdftotext"));
    if (!pdftotextBin.isEmpty()) {
      QProcess proc;
      proc.start(pdftotextBin,
                 QStringList() << QStringLiteral("-enc") << QStringLiteral("UTF-8") << filePath << QStringLiteral("-"));
      if (proc.waitForFinished(8000) && proc.exitCode() == 0) {
        const QString txt = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        if (!txt.isEmpty()) {
          res["mode"] = QStringLiteral("plain");
          res["text"] = truncateText(txt);
          return res;
        }
      }
    }
    return res;
  }

  if (isWordOoxml(ext) || isPptOoxml(ext) || ext == QStringLiteral("odt") || ext == QStringLiteral("odp") ||
      ext == QStringLiteral("epub")) {
    QString html, plain;
    bool ok = false;
    // Preview caps inline images off for huge docs so QML Text renders instantaneously
    if (isWordOoxml(ext))
      ok = extractDocxToHtmlAndText(filePath, html, plain, false);
    else if (isPptOoxml(ext))
      ok = extractPptxToHtmlAndText(filePath, html, plain);
    else if (ext == QStringLiteral("epub"))
      ok = extractEpubToHtmlAndText(filePath, html, plain, false);
    else
      ok = extractOdfToHtmlAndText(filePath, html, plain);
    if (ok && !plain.trimmed().isEmpty()) {
      const int richLimit = qMin(maxChars, 12000);
      if (html.size() <= richLimit) {
        res["mode"] = QStringLiteral("richtext");
        res["text"] = html;
        res["plainText"] = truncateText(plain);
      } else {
        res["mode"] = QStringLiteral("plain");
        res["text"] = truncateText(plain);
      }
      return res;
    }
    return res;
  }

  if (ext == QLatin1String("ofd")) {
    QString html, plain;
    if (extractOfdToHtmlAndText(filePath, html, plain) == OfdReadResult::Ok && !plain.trimmed().isEmpty()) {
      res["mode"] = QStringLiteral("plain");
      res["text"] = truncateText(plain);
    }
    return res;
  }

  if (ext == QLatin1String("xps") || ext == QLatin1String("oxps")) {
    QString html, plain;
    if (extractXpsToHtmlAndText(filePath, html, plain) && !plain.trimmed().isEmpty()) {
      res["mode"] = QStringLiteral("plain");
      res["text"] = truncateText(plain);
      return res;
    }
    return res;
  }

  if (isLegacyOffice(ext) && ext != QLatin1String("xls") && ext != QLatin1String("xlt") && ext != QLatin1String("et") &&
      ext != QLatin1String("ett")) {
    QString html, plain;
    if (extractLegacyOfficeText(filePath, ext, html, plain) && !plain.trimmed().isEmpty()) {
      res["mode"] = QStringLiteral("plain");
      res["text"] = truncateText(plain);
      return res;
    }
    return res;
  }

  auto attachTablePreview = [&](const QList<QStringList> &rows, bool clipped) {
    QVariantList tableRows;
    int maxCols = 0;
    const int rowCap = qMin(rows.size(), 150);
    for (int r = 0; r < rowCap; ++r) {
      const int colCap = qMin(rows[r].size(), 32);
      maxCols = qMax(maxCols, colCap);
      tableRows.append(QVariant::fromValue(rows[r].mid(0, colCap)));
    }
    QString md = rowsToMarkdownTable(rows.mid(0, qMin(rows.size(), 100)));
    if (clipped)
      md += QStringLiteral("\n... (仅预览前 100 行)\n");
    res["mode"] = QStringLiteral("markdown");
    res["text"] = truncateText(md);
    res["plainText"] = serializeDelimited(rows.mid(0, rowCap), '\t');
    res["tableRows"] = tableRows;
    res["tableCols"] = maxCols;
  };

  if (isExcelOoxml(ext)) {
    QList<QStringList> rows;
    if (extractXlsxToRows(filePath, rows) && !rows.isEmpty()) {
      attachTablePreview(rows, rows.size() > 100);
      return res;
    }
    return res;
  }

  if (ext == QLatin1String("xls") || ext == QLatin1String("xlt") || ext == QLatin1String("xlsb") || isOdfExcel(ext) ||
      ext == QLatin1String("et") || ext == QLatin1String("ett")) {
    QString csvRaw;
    if (ext == QLatin1String("xls") || ext == QLatin1String("xlt") || ext == QLatin1String("et")) {
      const QString xls2csv = QStandardPaths::findExecutable(QStringLiteral("xls2csv"));
      if (!xls2csv.isEmpty()) {
        QProcess p;
        p.start(xls2csv, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << filePath);
        if (p.waitForFinished(8000) && p.exitCode() == 0) {
          csvRaw = QString::fromUtf8(p.readAllStandardOutput());
        }
      }
    }
    if (csvRaw.trimmed().isEmpty() && hasLibreOffice()) {
      QTemporaryFile tmpCsv(QDir::tempPath() + QStringLiteral("/ffchan_xlsprev_XXXXXX.csv"));
      if (tmpCsv.open()) {
        const QString csvPath = tmpCsv.fileName();
        tmpCsv.close();
        QString loErr;
        if (tryLibreOfficeConvert(filePath, ext, csvPath, QStringLiteral("csv"), loErr)) {
          QFile cf(csvPath);
          if (cf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            csvRaw = QString::fromUtf8(cf.read(static_cast<qint64>(maxChars) * 4));
          }
        }
      }
    }
    if (!csvRaw.trimmed().isEmpty()) {
      const QList<QStringList> rows = parseDelimited(csvRaw, ',');
      if (!rows.isEmpty()) {
        attachTablePreview(rows, rows.size() > 100);
        return res;
      }
    }
    return res;
  }

  if (ext == QStringLiteral("csv") || ext == QStringLiteral("tsv")) {
    QFile f(filePath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      QTextStream ts(&f);
      const QString raw = ts.read(maxChars * 2);
      QList<QStringList> rows = parseDelimited(raw, ext == QStringLiteral("tsv") ? '\t' : ',');
      if (!rows.isEmpty()) {
        attachTablePreview(rows, rows.size() > 100 || !ts.atEnd());
        return res;
      }
    }
    return res;
  }

  if (ext == QStringLiteral("md") || ext == QStringLiteral("markdown")) {
    const QString content = readTextPreview(filePath, maxChars);
    if (!content.isEmpty()) {
      res["mode"] = QStringLiteral("markdown");
      res["text"] = content;
    }
    return res;
  }

  if (ext == QStringLiteral("html") || ext == QStringLiteral("htm")) {
    QFile f(filePath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      QTextStream ts(&f);
      const QString content = ts.read(maxChars * 2);
      if (!content.isEmpty()) {
        res["mode"] = QStringLiteral("richtext");
        res["text"] = content;
      }
    }
    return res;
  }

  if (ext == QStringLiteral("rtf")) {
    QFile f(filePath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      const QString raw = QString::fromUtf8(f.read(static_cast<qint64>(maxChars) * 4));
      const QString plain = stripRtfToPlainText(raw);
      if (!plain.trimmed().isEmpty()) {
        res["mode"] = QStringLiteral("plain");
        res["text"] = truncateText(plain);
      }
    }
    return res;
  }

  const QString content = readTextPreview(filePath, maxChars);
  if (!content.isEmpty()) {
    res["mode"] = QStringLiteral("code");
    res["text"] = content;
  }
  return res;
}

void DocumentService::requestRichPreview(const QString &filePath, int pageIndex) {
  if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    return;
  if (!hasPdfRender())
    return;

  const QFileInfo fi(filePath);
  const QString ext = fi.suffix().toLower();
  const bool isXps = (ext == QLatin1String("xps") || ext == QLatin1String("oxps"));
  // Excel OOXML (.xlsx/.xlsm/.xltx) renders natively in our white Excel-style grid (no slow PDF round-trip needed)
  const bool isOfficeDoc = isWordOoxml(ext) || isPptOoxml(ext) || isLegacyOffice(ext) || isOdfWord(ext) ||
                           isOdfPpt(ext) || isOdfExcel(ext) || ext == QLatin1String("rtf") ||
                           ext == QLatin1String("xlsb");
  if (!isXps && (!isOfficeDoc || !hasAnyOfficeEngine()))
    return;

  const QString cacheKey = QStringLiteral("%1_%2_%3")
                               .arg(qHash(fi.absoluteFilePath()))
                               .arg(fi.size())
                               .arg(fi.lastModified().toMSecsSinceEpoch());
  const QString previewBaseDir =
      (m_previewTempDir && m_previewTempDir->isValid()) ? m_previewTempDir->path() : QDir::tempPath();
  const QString cachedPdf = QDir(previewBaseDir).filePath(QStringLiteral("office_prev_%1.pdf").arg(cacheKey));

  const quint64 reqId = ++m_previewReqId;

  // Instant path: cached PDF already exists -> render requested page immediately!
  if (QFileInfo::exists(cachedPdf) && QFileInfo(cachedPdf).size() > 0) {
    if (m_previewLoading) {
      m_previewLoading = false;
      emit previewLoadingChanged();
    }
    const QVariantMap rendered = previewDocument(cachedPdf, pageIndex);
    if (rendered.value(QStringLiteral("mode")).toString() == QLatin1String("image")) {
      emit richPreviewReady(filePath, rendered);
    }
    return;
  }

  if (!m_previewLoading) {
    m_previewLoading = true;
    emit previewLoadingChanged();
  }

  const QString tmpPdf =
      QDir(previewBaseDir).filePath(QStringLiteral("office_prev_%1_%2.tmp.pdf").arg(cacheKey).arg(reqId));
  const bool preferLibre = hasLibreOffice();

  // Dedicated single-thread pool + QPointer guard: the destructor waits for this pool, so a
  // rich preview that is still running LibreOffice/Pandoc can never touch a destroyed object
  // (docs review D5/R3-P1-09).
  QPointer<DocumentService> guard(this);
  QThreadPool *pool = m_previewPool ? m_previewPool : QThreadPool::globalInstance();
  pool->start([guard, reqId, filePath, ext, pageIndex, cachedPdf, tmpPdf, preferLibre, isXps]() {
    if (!guard)
      return;
    if (guard->m_shuttingDown.load() || guard->m_previewReqId.load() != reqId)
      return;

    bool ok = false;
    QString err;
    if (isXps) {
      ok = tryXpsToPdf(filePath, tmpPdf, err);
    } else if (preferLibre) {
      ok = guard->tryLibreOfficeConvert(filePath, ext, tmpPdf, QStringLiteral("pdf"), err);
    }
    if (!ok && guard && !guard->m_shuttingDown.load() && guard->m_previewReqId.load() == reqId) {
      const QVariantMap conv = guard->convertDocument(filePath, tmpPdf, {});
      ok = conv.value(QStringLiteral("ok")).toBool();
    }

    QVariantMap rendered;
    if (ok && QFileInfo::exists(tmpPdf) && QFileInfo(tmpPdf).size() > 0) {
      QFile::remove(cachedPdf);
      if (QFile::rename(tmpPdf, cachedPdf)) {
        rendered = guard->previewDocument(cachedPdf, pageIndex);
      } else {
        rendered = guard->previewDocument(tmpPdf, pageIndex);
        QFile::remove(tmpPdf);
      }
    } else {
      QFile::remove(tmpPdf);
    }

    if (!guard || guard->m_shuttingDown.load())
      return;
    QMetaObject::invokeMethod(
        guard.data(),
        [guard, reqId, filePath, cachedPdf, rendered]() {
          if (!guard)
            return;
          if (QFileInfo::exists(cachedPdf) && !guard->m_previewTempPdfs.contains(cachedPdf)) {
            guard->m_previewTempPdfs.append(cachedPdf);
          }
          if (guard->m_previewReqId.load() != reqId)
            return;
          if (guard->m_previewLoading) {
            guard->m_previewLoading = false;
            emit guard->previewLoadingChanged();
          }
          if (rendered.value(QStringLiteral("mode")).toString() == QLatin1String("image")) {
            emit guard->richPreviewReady(filePath, rendered);
          }
        },
        Qt::QueuedConnection);
  });
}

QString DocumentService::suggestOutputPath(const QString &inputPath, const QString &targetExt) const {
  if (inputPath.isEmpty())
    return QString();
  QFileInfo info(inputPath);
  QString clean = targetExt.startsWith('.') ? targetExt.mid(1) : targetExt;
  return QDir::fromNativeSeparators(
      info.dir().filePath(QStringLiteral("%1_out.%2").arg(info.completeBaseName(), clean)));
}

bool DocumentService::tryRenderPdfToImages(const QString &pdfPath, const QString &outPath, const QString &imgFormat,
                                           int dpi, bool stitchLongImage, QString &errorOut, int stitchCols,
                                           int stitchRows, const QString &pageIndexRegex,
                                           const QString &pageIndexReplace) const {
  const int safeDpi = qBound(72, dpi, 1200);
  QString pdftoppmPath;
  {
    QMutexLocker locker(&m_engineMutex);
    pdftoppmPath = m_pdftoppmPath;
  }
  QList<QImage> pages;

#ifdef FFCHAN_HAS_QT_PDF
  QPdfDocument pdf;
  if (pdf.load(pdfPath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
    const int count = pdf.pageCount();
    const double scale = safeDpi / 72.0;
    // Pre-compute the memory the export would need; a 300-page 300 DPI PDF used to allocate
    // ~10 GB of page bitmaps before failing (docs review D9/R3-P1-10).
    qint64 estimatedPixels = 0;
    for (int i = 0; i < count; ++i) {
      const QSizeF ptSize = pdf.pagePointSize(i);
      const qint64 w = qMax<qint64>(1, qRound(ptSize.width() * scale));
      const qint64 h = qMax<qint64>(1, qRound(ptSize.height() * scale));
      estimatedPixels += w * h;
    }
    if (estimatedPixels > kMaxStitchPixels) {
      errorOut = QStringLiteral("PDF 页面总像素超出导出上限（约 1 亿像素），请降低 DPI、减少页数或分批导出");
      return false;
    }
    for (int i = 0; i < count; ++i) {
      const QSizeF ptSize = pdf.pagePointSize(i);
      const QSize pxSize(qMax(1, qRound(ptSize.width() * scale)), qMax(1, qRound(ptSize.height() * scale)));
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

  if (pages.isEmpty() && !pdftoppmPath.isEmpty()) {
    QTemporaryDir tmpDir;
    if (tmpDir.isValid()) {
      const QString prefix = QDir(tmpDir.path()).filePath(QStringLiteral("page"));
      QProcess proc;
      proc.start(pdftoppmPath, QStringList() << QStringLiteral("-png") << QStringLiteral("-r")
                                             << QString::number(safeDpi) << pdfPath << prefix);
      if (proc.waitForStarted(10000) && proc.waitForFinished(45000) && proc.exitCode() == 0) {
        QStringList files = QDir(tmpDir.path()).entryList(QStringList() << "page-*.png", QDir::Files, QDir::Name);
        qint64 totalPixels = 0;
        for (const QString &fn : files) {
          QImage img(QDir(tmpDir.path()).filePath(fn));
          if (img.isNull())
            continue;
          totalPixels += static_cast<qint64>(img.width()) * img.height();
          if (totalPixels > kMaxStitchPixels) {
            errorOut = QStringLiteral("PDF 页面总像素超出导出上限（约 1 亿像素），请降低 DPI、减少页数或分批导出");
            return false;
          }
          pages << img;
        }
      }
    }
  }

  if (pages.isEmpty()) {
    errorOut = QStringLiteral("无法将 PDF 渲染为图片");
    return false;
  }

  const QFileInfo outInfo(outPath);
  const QDir dir = outInfo.dir();
  const QString base = outInfo.completeBaseName();
  const QString ext = imgFormat.toLower();
  // 1-based indexed page/sheet naming shared by both multi-file branches. Defaults to the legacy
  // zero-padded "<base>_pNN" when no (or an invalid) user rule was supplied.
  auto pageStem = [&](int pageIndex) -> QString {
    QString custom = indexedPageStem(base, pageIndex, pageIndexRegex, pageIndexReplace);
    if (!custom.isEmpty())
      return custom;
    return QStringLiteral("%1_p%2").arg(base).arg(pageIndex, 2, 10, QLatin1Char('0'));
  };
  auto pageOutputPath = [&](int pageIndex) -> QString {
    return dir.filePath(pageStem(pageIndex) + QLatin1Char('.') + ext);
  };

  if (stitchLongImage || pages.size() == 1) {
    const int cols = qBound(1, stitchCols, 10);
    const int rows = qBound(0, stitchRows, 50);
    const int perSheet = (rows > 0) ? (cols * rows) : pages.size();
    if (pages.size() <= perSheet) {
      QImage finalImg = stitchPagesGrid(pages, cols);
      if (finalImg.isNull()) {
        errorOut = QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限");
        return false;
      }
      if (!saveImageWithFormat(finalImg, outPath, imgFormat)) {
        errorOut = QStringLiteral("图片写入失败");
        return false;
      }
      return true;
    }
    // Fixed C x R grid across multiple sheets -> <base>_p01.<ext>, <base>_p02.<ext> ...
    // (or the user's indexed rule, applied to the 1-based sheet index).
    bool firstSaved = false;
    int sheetIdx = 0;
    for (int start = 0; start < pages.size(); start += perSheet) {
      const QList<QImage> slice = pages.mid(start, perSheet);
      const QImage sheetImg = stitchPagesGrid(slice, cols);
      if (sheetImg.isNull()) {
        errorOut = QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限");
        return false;
      }
      const QString sheetPath = pageOutputPath(++sheetIdx);
      if (saveImageWithFormat(sheetImg, sheetPath, ext)) {
        firstSaved = true;
      }
    }
    if (!firstSaved) {
      errorOut = QStringLiteral("拼图分页保存失败");
      return false;
    }
    return true;
  }

  // Multi-page export: save each page as <base>_p01.<ext>, <base>_p02.<ext> ... (default), or
  // with the user's indexed rule (pageIndexRegex/pageIndexReplace).
  bool firstSaved = false;
  for (int i = 0; i < pages.size(); ++i) {
    const QString pagePath = pageOutputPath(i + 1);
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

bool DocumentService::tryNativeConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                       const QString &outExt, QString &errorOut) const {
  auto readAllText = [&](QString &text) {
    QFile f(inPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      errorOut = QStringLiteral("无法读取源文件: %1").arg(inPath);
      return false;
    }
    // Whole-file text handling is bounded: a 2 GB .txt/.csv must not try to become several
    // UTF-16 copies in memory (docs review D15).
    if (f.size() > kMaxTextInputBytes) {
      errorOut = QStringLiteral("源文件过大（上限 64 MB），请拆分后再转换");
      return false;
    }
    text = QString::fromUtf8(f.readAll());
    return true;
  };
  auto writeAllText = [&](const QString &text) {
    const QByteArray bytes = text.toUtf8();
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      errorOut = QStringLiteral("无法写入目标文件（目录不存在或没有权限）: %1").arg(outPath);
      return false;
    }
    if (f.write(bytes) != bytes.size() || !f.flush()) {
      errorOut = QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1").arg(outPath);
      f.close();
      QFile::remove(outPath);
      return false;
    }
    return true;
  };

  if (inExt == "csv" || inExt == "tsv") {
    if (outExt == "csv" || outExt == "tsv" || outExt == "json" || outExt == "yaml" || outExt == "md" ||
        outExt == "html" || outExt == "pdf" || outExt == "txt" || outExt == "xlsx" || outExt == "docx") {
      QString text;
      if (!readAllText(text))
        return false;
      const auto rows = parseDelimited(text, inExt == "tsv" ? '\t' : ',');

      if (outExt == "csv")
        return writeAllText(serializeDelimited(rows, ','));
      if (outExt == "tsv" || outExt == "txt")
        return writeAllText(serializeDelimited(rows, '\t'));
      if (outExt == "md")
        return writeAllText(rowsToMarkdownTable(rows));
      if (outExt == "html")
        return writeAllText(rowsToHtmlTable(rows));
      if (outExt == "xlsx")
        return writeMinimalXlsx(outPath, rows);
      if (outExt == "docx")
        return writeTableDocx(outPath, rows);
      if (outExt == "doc" || outExt == "rtf")
        return writeTableRtfDoc(outPath, rows);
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
    if (outExt == "json" || outExt == "yaml" || outExt == "txt" || outExt == "md" || outExt == "html" ||
        outExt == "pdf" || outExt == "csv") {
      QString text;
      if (!readAllText(text))
        return false;

      QJsonValue parsed;
      if (inExt == "json") {
        const QJsonDocument jdoc = QJsonDocument::fromJson(text.toUtf8());
        if (jdoc.isNull()) {
          errorOut = QStringLiteral("JSON 格式解析失败");
          return false;
        }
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
              if (!headers.contains(k))
                headers << k;
            }
          }
        }
        QList<QStringList> rows;
        rows << headers;
        for (const auto &v : arr) {
          QStringList row;
          const QJsonObject obj = v.toObject();
          for (const QString &h : headers)
            row << obj.value(h).toVariant().toString();
          rows << row;
        }
        return writeAllText(serializeDelimited(rows, ','));
      }
      QString formatted = (inExt == "json") ? QString::fromUtf8((parsed.isArray() ? QJsonDocument(parsed.toArray())
                                                                                  : QJsonDocument(parsed.toObject()))
                                                                    .toJson(QJsonDocument::Indented))
                                            : text;
      if (outExt == "txt")
        return writeAllText(formatted);
      if (outExt == "md")
        return writeAllText(QStringLiteral("```%1\n%2\n```\n").arg(inExt, formatted));
      if (outExt == "html") {
        return writeAllText(
            QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                .arg(formatted.toHtmlEscaped()));
      }
      if (outExt == "pdf") {
        QTextDocument doc;
        doc.setPlainText(formatted);
        return renderTextDocToPdf(doc, outPath);
      }
    }
  }

  if (inExt == "md" || inExt == "markdown" || inExt == "html" || inExt == "htm" || inExt == "txt" || inExt == "xml" ||
      inExt == "rtf" || inExt == "tex" || inExt == "rst" || inExt == "org" || inExt == "adoc") {
    if (outExt == "md" || outExt == "markdown" || outExt == "html" || outExt == "htm" || outExt == "pdf" ||
        outExt == "txt" || outExt == "docx" || outExt == "doc" || outExt == "rtf") {
      QString text;
      if (!readAllText(text))
        return false;

      if (outExt == "txt") {
        if (inExt == "md" || inExt == "markdown")
          return writeAllText(stripMarkdownToPlainText(text));
        if (inExt == "html" || inExt == "htm") {
          QTextDocument doc;
          doc.setHtml(text);
          QString plain = doc.toPlainText();
          plain.remove(QChar(0xFFFC));
          return writeAllText(plain.trimmed() + QLatin1Char('\n'));
        }
        if (inExt == "xml")
          return writeAllText(text);
        if (inExt == "rtf")
          return writeAllText(stripRtfToPlainText(text));
        if (inExt == "tex")
          return writeAllText(stripLatexToPlainText(text));
        if (inExt == "rst" || inExt == "org" || inExt == "adoc") {
          return writeAllText(stripMarkupToPlainText(text, inExt));
        }
        return writeAllText(text);
      }

      QTextDocument doc;
      if (inExt == "md" || inExt == "markdown")
        doc.setMarkdown(text);
      else if (inExt == "html" || inExt == "htm")
        doc.setHtml(text);
      else if (inExt == "rtf")
        doc.setPlainText(stripRtfToPlainText(text));
      else if (inExt == "tex")
        doc.setPlainText(stripLatexToPlainText(text));
      else if (inExt == "rst" || inExt == "org" || inExt == "adoc")
        doc.setPlainText(stripMarkupToPlainText(text, inExt));
      else
        doc.setPlainText(text);

      if (outExt == "pdf")
        return renderTextDocToPdf(doc, outPath);
      if (outExt == "html")
        return writeAllText(doc.toHtml());
      if (outExt == "md")
        return writeAllText(doc.toMarkdown());
      if (outExt == "docx")
        return writeMinimalDocx(outPath, doc.toPlainText());
      if (outExt == "doc" || outExt == "rtf")
        return writeMinimalRtfDoc(outPath, doc.toPlainText());
    }
  }

  // XPS / OXPS conversion: high-fidelity xpstopdf/mutool/gxps -> PDF, or pure C++ .fpage text extraction
  if (inExt == QLatin1String("xps") || inExt == QLatin1String("oxps")) {
    if (outExt == QLatin1String("pdf")) {
      if (tryXpsToPdf(inPath, outPath, errorOut))
        return true;
    }
    QString html, plain;
    if (extractXpsToHtmlAndText(inPath, html, plain)) {
      if (outExt == QLatin1String("txt") || outExt == QLatin1String("md"))
        return writeAllText(plain);
      if (outExt == QLatin1String("html"))
        return writeAllText(html);
      if (outExt == QLatin1String("docx"))
        return writeMinimalDocx(outPath, plain);
      if (outExt == QLatin1String("doc") || outExt == QLatin1String("rtf"))
        return writeMinimalRtfDoc(outPath, plain);
      if (outExt == QLatin1String("pdf")) {
        QTextDocument doc;
        doc.setHtml(html);
        return renderTextDocToPdf(doc, outPath);
      }
    }
    // If converting XPS to docx/odt/etc. and xpstopdf + LibreOffice are available, bridge via temp PDF
    if (hasLibreOffice()) {
      QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_xps_XXXXXX.pdf"));
      if (tmpPdf.open()) {
        const QString pdfPath = tmpPdf.fileName();
        tmpPdf.close();
        if (tryXpsToPdf(inPath, pdfPath, errorOut)) {
          return tryLibreOfficeConvert(pdfPath, QStringLiteral("pdf"), outPath, outExt, errorOut);
        }
      }
    }
  }

  // Native OFD text extraction (GB/T 33190 fixed-layout packages). Layout rendering needs a
  // dedicated OFD engine, but invoices/government letters keep real Unicode in TextCode, so
  // TXT/Markdown/HTML/DOCX/DOC/RTF work fully offline.
  if (inExt == QLatin1String("ofd")) {
    QString html, plain;
    switch (extractOfdToHtmlAndText(inPath, html, plain)) {
    case OfdReadResult::Ok:
      if (outExt == "html")
        return writeAllText(html);
      if (outExt == "txt" || outExt == "md")
        return writeAllText(plain);
      if (outExt == "docx")
        return writeMinimalDocx(outPath, plain);
      if (outExt == "doc" || outExt == "rtf")
        return writeMinimalRtfDoc(outPath, plain);
      errorOut = QStringLiteral("OFD 暂不支持转换为 .%1（版式渲染需要专用 OFD 引擎）；可先转为 DOCX/TXT/"
                                "Markdown/HTML，或使用 WPS 等 OFD 阅读器导出 PDF/图片")
                     .arg(outExt);
      return false;
    case OfdReadResult::Encrypted:
      errorOut =
          QStringLiteral("该 OFD 已加密（口令/证书保护），无法读取内容；请先用 OFD 阅读器打开并另存为未加密文件");
      return false;
    case OfdReadResult::GlyphOnly:
      errorOut = QStringLiteral("该 OFD 的文字以字形索引存储（不含 Unicode 文本），暂无法提取文字");
      return false;
    case OfdReadResult::NoText:
      errorOut = QStringLiteral("该 OFD 不含可提取的文字（纯图片/矢量版式），暂无法转换为文本；"
                                "可使用 WPS 等 OFD 阅读器导出 PDF 后再处理");
      return false;
    case OfdReadResult::NotOfd:
      errorOut = QStringLiteral("不是有效的 OFD 文件（ZIP 容器损坏、被截断或缺少 OFD.xml）");
      return false;
    case OfdReadResult::Corrupt:
      errorOut = QStringLiteral("无法解析 OFD 结构（Document.xml/页面部件缺失或 XML 损坏）");
      return false;
    }
    return false;
  }

  // Native pure-C++ OOXML (.docx/.docm/.dotx/.pptx/.pptm/.ppsx/.potx), ODF (.odt/.odp), EPUB & Legacy 97-2003 fallback
  if (isWordOoxml(inExt) || isPptOoxml(inExt) || inExt == "odt" || inExt == "odp" || inExt == "epub" ||
      isLegacyOffice(inExt)) {
    QString html, plain;
    bool extracted = false;
    if (isWordOoxml(inExt))
      extracted = extractDocxToHtmlAndText(inPath, html, plain, true);
    else if (isPptOoxml(inExt))
      extracted = extractPptxToHtmlAndText(inPath, html, plain);
    else if (inExt == "epub")
      extracted = extractEpubToHtmlAndText(inPath, html, plain, true);
    else if (isLegacyOffice(inExt))
      extracted = extractLegacyOfficeText(inPath, inExt, html, plain);
    else
      extracted = extractOdfToHtmlAndText(inPath, html, plain);

    if (extracted) {
      if (outExt == "html")
        return writeAllText(html);
      if (outExt == "txt" || outExt == "md")
        return writeAllText(plain);
      if (outExt == "docx")
        return writeMinimalDocx(outPath, plain);
      if (outExt == "doc" || outExt == "rtf")
        return writeMinimalRtfDoc(outPath, plain);
      if (outExt == "pdf") {
        QTextDocument doc;
        doc.setHtml(html);
        return renderTextDocToPdf(doc, outPath);
      }
    } else {
      errorOut = QStringLiteral("无法解析文档内容（文件可能已损坏、被截断或已加密）");
    }
  }

  if (isExcelOoxml(inExt)) {
    QList<QPair<QString, QList<QStringList>>> sheets;
    if (extractXlsxSheets(inPath, sheets)) {
      // Merge every worksheet so multi-sheet workbooks never silently lose data (D11).
      QList<QStringList> rows;
      for (const auto &sheet : sheets)
        rows += sheet.second;
      const bool multiSheet = sheets.size() > 1;
      if (outExt == "csv") {
        if (!multiSheet)
          return writeAllText(serializeDelimited(rows, ','));
        QString csv;
        for (const auto &sheet : sheets) {
          if (!csv.isEmpty())
            csv += QLatin1Char('\n');
          csv += serializeDelimited(sheet.second, ',');
        }
        return writeAllText(csv);
      }
      if (outExt == "tsv" || outExt == "txt") {
        if (!multiSheet)
          return writeAllText(serializeDelimited(rows, '\t'));
        QString text;
        for (const auto &sheet : sheets) {
          text += QStringLiteral("== %1 ==\n").arg(sheet.first);
          text += serializeDelimited(sheet.second, '\t');
          text += QLatin1Char('\n');
        }
        return writeAllText(text);
      }
      if (outExt == "md") {
        if (!multiSheet)
          return writeAllText(rowsToMarkdownTable(rows));
        QString md;
        for (const auto &sheet : sheets) {
          md += QStringLiteral("## %1\n\n%2\n").arg(sheet.first, rowsToMarkdownTable(sheet.second));
        }
        return writeAllText(md);
      }
      if (outExt == "html") {
        if (!multiSheet)
          return writeAllText(rowsToHtmlTable(rows));
        QString body;
        for (const auto &sheet : sheets) {
          body += QStringLiteral("<h2>%1</h2>\n").arg(sheet.first.toHtmlEscaped());
          body += rowsToHtmlTableFragment(sheet.second);
          body += QLatin1Char('\n');
        }
        return writeAllText(QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head><body>%1"
                                           "</body></html>\n")
                                .arg(body));
      }
      if (outExt == "xlsx")
        return writeMinimalXlsx(outPath, rows);
      if (outExt == "docx")
        return writeTableDocx(outPath, rows);
      if (outExt == "doc" || outExt == "rtf")
        return writeTableRtfDoc(outPath, rows);
      if (outExt == "pdf") {
        QTextDocument doc;
        doc.setHtml(rowsToHtmlTable(rows));
        return renderTextDocToPdf(doc, outPath);
      }
      if (outExt == "json" || outExt == "yaml") {
        QJsonArray arr;
        for (const auto &sheet : sheets) {
          const QList<QStringList> &sheetRows = sheet.second;
          if (sheetRows.size() < 2)
            continue;
          const QStringList &headers = sheetRows.first();
          bool firstDataRow = true;
          for (int r = 1; r < sheetRows.size(); ++r) {
            if (sheetRows[r].isEmpty() && firstDataRow)
              continue;
            firstDataRow = false;
            QJsonObject obj;
            for (int c = 0; c < headers.size(); ++c) {
              obj.insert(headers[c], c < sheetRows[r].size() ? sheetRows[r][c] : QString());
            }
            arr.append(obj);
          }
        }
        if (outExt == "json")
          return writeAllText(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)));
        YAML::Emitter em;
        em << jsonToYaml(arr);
        return writeAllText(QString::fromStdString(em.c_str()) + '\n');
      }
    } else {
      errorOut = QStringLiteral("无法解析表格内容（文件可能已损坏或已加密）");
    }
  }

#ifdef FFCHAN_HAS_QT_PDF
  // Native PDF text extraction via Qt6::Pdf (zero LibreOffice!)
  if (inExt == "pdf" && (outExt == "txt" || outExt == "md" || outExt == "html" || outExt == "docx" || outExt == "doc" ||
                         outExt == "rtf")) {
    QString allText;
    // Prefer pdftotext when available (avoids PDFium per-glyph line breaks on QPdfWriter PDFs)
    const QString pdftotextBin = QStandardPaths::findExecutable(QStringLiteral("pdftotext"));
    if (!pdftotextBin.isEmpty()) {
      QProcess proc;
      proc.start(pdftotextBin,
                 QStringList() << QStringLiteral("-enc") << QStringLiteral("UTF-8") << inPath << QStringLiteral("-"));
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
              if (t.size() == 1)
                ++singleChar;
            }
          }
          if (nonEmpty >= 8 && singleChar * 5 >= nonEmpty * 3) {
            QString joined;
            for (const QString &ln : rawLines) {
              if (ln.isEmpty()) {
                if (!joined.endsWith(QLatin1Char('\n')))
                  joined += QLatin1Char('\n');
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
      if (outExt == "txt" || outExt == "md")
        return writeAllText(allText);
      if (outExt == "docx")
        return writeMinimalDocx(outPath, allText);
      if (outExt == "doc" || outExt == "rtf")
        return writeMinimalRtfDoc(outPath, allText);
      if (outExt == "html") {
        return writeAllText(
            QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                .arg(allText.toHtmlEscaped()));
      }
    } else {
      errorOut = QStringLiteral("未能从 PDF 提取文本（可能为扫描件、空文档或已加密）");
    }
  }
#endif

  return false;
}

bool DocumentService::tryPandocConvert(const QString &inPath, const QString &outPath, QString &errorOut) const {
  const QString pandoc = pandocPathSnapshot();
  if (pandoc.isEmpty())
    return false;

  const QFileInfo outInfo(outPath);
  const QString outExt = outInfo.suffix().toLower();
  const QString inDir = QFileInfo(inPath).absolutePath();

  QStringList args;
  args << inPath << QStringLiteral("-o") << outPath;
  // Make Pandoc actually land external resources instead of referencing files it never wrote
  // (docs review R3-P1-06/DOCE3-03).
  // The conversion writes to a hidden staging file; derive the media directory from the
  // *final* output base name so the published HTML keeps working after the atomic rename.
  QString outputBaseName = outInfo.completeBaseName();
  if (outputBaseName.startsWith(QLatin1Char('.')) && outputBaseName.contains(QStringLiteral(".ffchan-"))) {
    QString stripped = outputBaseName.mid(1);
    const int marker = stripped.indexOf(QStringLiteral(".ffchan-"));
    if (marker > 0)
      stripped = stripped.left(marker);
    if (!stripped.isEmpty())
      outputBaseName = std::move(stripped);
  }
  const bool mediaExtractTarget = outExt == QLatin1String("html") || outExt == QLatin1String("htm") ||
                                  outExt == QLatin1String("epub") || outExt == QLatin1String("odt") ||
                                  outExt == QLatin1String("md") || outExt == QLatin1String("markdown");
  if (mediaExtractTarget) {
    const QString mediaDir = outInfo.dir().filePath(outputBaseName + QStringLiteral("_files"));
    args << QStringLiteral("--extract-media") << mediaDir;
  }
  if (outExt == QLatin1String("docx") || outExt == QLatin1String("odt") || outExt == QLatin1String("pptx") ||
      outExt == QLatin1String("epub") || outExt == QLatin1String("html") || outExt == QLatin1String("htm")) {
    args << QStringLiteral("--resource-path") << inDir;
  }

  QProcess proc;
  proc.setProcessChannelMode(QProcess::SeparateChannels);
  proc.start(pandoc, args);
  if (!proc.waitForStarted(10000)) {
    errorOut = QStringLiteral("无法启动 Pandoc（%1）: %2").arg(pandoc, proc.errorString());
    return false;
  }
  if (!proc.waitForFinished(60000)) {
    // A hung Pandoc used to block the caller for 30 s and leave the child running
    // (docs review DOCE3-09/R3-P1-08).
    proc.kill();
    proc.waitForFinished(2000);
    errorOut = QStringLiteral("Pandoc 转换超时（60 秒），已终止进程");
    return false;
  }
  const QString stderrText = QString::fromUtf8(proc.readAllStandardError()).trimmed();
  if (proc.exitStatus() == QProcess::CrashExit) {
    errorOut = stderrText.isEmpty() ? QStringLiteral("Pandoc 进程崩溃")
                                    : QStringLiteral("Pandoc 进程崩溃: %1").arg(stderrText);
    return false;
  }
  if (proc.exitCode() != 0) {
    errorOut = stderrText.isEmpty()
                   ? QStringLiteral("Pandoc 转换失败 (exit=%1)").arg(proc.exitCode())
                   : QStringLiteral("Pandoc 转换失败 (exit=%1): %2").arg(proc.exitCode()).arg(stderrText);
    return false;
  }
  if (!QFileInfo::exists(outPath) || QFileInfo(outPath).size() <= 0) {
    errorOut = QStringLiteral("Pandoc 未生成输出文件");
    return false;
  }
  return true;
}

bool DocumentService::tryLibreOfficeConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                            const QString &outExt, QString &errorOut) const {
  const QString lo = libreOfficePathSnapshot();
  if (lo.isEmpty())
    return false;

  QTemporaryDir tmpDir;
  if (!tmpDir.isValid()) {
    errorOut = QStringLiteral("无法创建 LibreOffice 转换临时目录");
    return false;
  }

  // Isolated per-call user profile: converts no longer fight the user's running LibreOffice or
  // a concurrent FFChan conversion for the same profile lock. --norestore/--nolockcheck keep a
  // stale lock from the last crash out of the way (docs review D4/R3-P1-05/DOCE3-04).
  const QString profileUrl = QUrl::fromLocalFile(QDir(tmpDir.path()).filePath(QStringLiteral("lo_profile"))).toString();

  QStringList args;
  args << QStringLiteral("--headless") << QStringLiteral("--norestore") << QStringLiteral("--nolockcheck")
       << QStringLiteral("--nofirststartwizard");
  // PDF -> Word/Writer formats require writer_pdf_import so LibreOffice opens PDF in Writer instead of Draw
  if (inExt == QLatin1String("pdf") &&
      (isWordOoxml(outExt) || outExt == QLatin1String("doc") || outExt == QLatin1String("dot") || isOdfWord(outExt) ||
       outExt == QLatin1String("rtf"))) {
    args << QStringLiteral("--infilter=writer_pdf_import");
  }
  args << QStringLiteral("-env:UserInstallation=%1").arg(profileUrl);
  args << QStringLiteral("--convert-to") << outExt << QStringLiteral("--outdir") << tmpDir.path() << inPath;

  QProcess proc;
  proc.start(lo, args);
  if (!proc.waitForStarted(15000)) {
    errorOut = QStringLiteral("无法启动 LibreOffice（%1）: %2").arg(lo, proc.errorString());
    return false;
  }
  if (!proc.waitForFinished(60000)) {
    // Never leave an orphan soffice.bin behind: a timed-out conversion used to return while the
    // process kept running for hours (docs review R3-P1-05).
    proc.kill();
    proc.waitForFinished(2000);
    errorOut = QStringLiteral("LibreOffice 转换超时（60 秒），已终止进程");
    return false;
  }
  const QString stderrText = QString::fromUtf8(proc.readAllStandardError()).trimmed();
  if (proc.exitStatus() == QProcess::CrashExit) {
    errorOut = stderrText.isEmpty() ? QStringLiteral("LibreOffice 进程崩溃")
                                    : QStringLiteral("LibreOffice 进程崩溃: %1").arg(stderrText);
    return false;
  }
  if (proc.exitCode() != 0) {
    errorOut = stderrText.isEmpty()
                   ? QStringLiteral("LibreOffice 转换失败 (exit=%1)").arg(proc.exitCode())
                   : QStringLiteral("LibreOffice 转换失败 (exit=%1): %2").arg(proc.exitCode()).arg(stderrText);
    return false;
  }

  const QString expected = QDir(tmpDir.path()).filePath(QFileInfo(inPath).completeBaseName() + "." + outExt);
  if (!QFileInfo::exists(expected) || QFileInfo(expected).size() <= 0) {
    // Exit code 0 without output is what a locked/duplicate profile looks like.
    errorOut = QStringLiteral("LibreOffice 未生成预期输出文件（可能被已运行的 LibreOffice 实例占用），请关闭 "
                              "LibreOffice 后重试");
    return false;
  }

  QFile::remove(outPath);
  if (!QFile::copy(expected, outPath)) {
    errorOut = QStringLiteral("无法写入目标输出路径: %1").arg(outPath);
    return false;
  }
  return true;
}

bool DocumentService::tryWindowsOfficeComConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                                 const QString &outExt, QString &errorOut) const {
#if defined(Q_OS_WIN)
  bool hasWordCom = false;
  bool hasExcelCom = false;
  bool hasPptCom = false;
  {
    QMutexLocker locker(&m_engineMutex);
    hasWordCom = m_hasWordCom;
    hasExcelCom = m_hasExcelCom;
    hasPptCom = m_hasPptCom;
  }
  if (!hasWordCom && !hasExcelCom && !hasPptCom)
    return false;
  const QString winIn =
      QDir::toNativeSeparators(QFileInfo(inPath).absoluteFilePath()).replace('\'', QStringLiteral("''"));
  const QString winOut =
      QDir::toNativeSeparators(QFileInfo(outPath).absoluteFilePath()).replace('\'', QStringLiteral("''"));

  const bool preferWps = inExt == QLatin1String("wps") || inExt == QLatin1String("wpt") ||
                         inExt == QLatin1String("et") || inExt == QLatin1String("ett") ||
                         inExt == QLatin1String("dps") || inExt == QLatin1String("dpt");

  const bool wordFamily = isWordOoxml(inExt) || inExt == "doc" || inExt == "dot" || inExt == "rtf" ||
                          isOdfWord(inExt) || inExt == "wps" || inExt == "wpt" ||
                          (inExt == "pdf" && (isWordOoxml(outExt) || outExt == "doc" || outExt == "rtf"));
  const bool excelFamily = isExcelOoxml(inExt) || inExt == "xls" || inExt == "xlsb" || inExt == "xlt" ||
                           isOdfExcel(inExt) || inExt == "et" || inExt == "ett";
  const bool pptFamily = isPptOoxml(inExt) || inExt == "ppt" || inExt == "pps" || inExt == "pot" || isOdfPpt(inExt) ||
                         inExt == "dps" || inExt == "dpt";

  QString script;
  if (wordFamily && hasWordCom) {
    const int fmt = wordComFormatId(outExt);
    if (fmt < 0)
      return false;
    const QString progA = preferWps ? QStringLiteral("KWPS.Application") : QStringLiteral("Word.Application");
    const QString progB = preferWps ? QStringLiteral("Word.Application") : QStringLiteral("KWPS.Application");
    const QString saveStep =
        (outExt == QLatin1String("pdf") || outExt == QLatin1String("xps"))
            ? QStringLiteral("try { $doc.ExportAsFixedFormat('%1',%2) } catch { "
                             "try { $doc.SaveAs2('%1',%2) } catch { $doc.SaveAs('%1',%2) } }")
                  .arg(winOut)
                  .arg(fmt)
            : QStringLiteral("try { $doc.SaveAs2('%1',%2) } catch { $doc.SaveAs('%1',%2) }").arg(winOut).arg(fmt);
    script = QStringLiteral("$ErrorActionPreference='Stop'; $app=$null; $doc=$null; "
                            "try { "
                            "  try { $app=New-Object -ComObject %1 } catch { $app=New-Object -ComObject %2 }; "
                            "  $app.Visible=$false; try { $app.DisplayAlerts=0 } catch {}; "
                            "  $doc=$app.Documents.Open('%3',$false,$true); "
                            "  %4 "
                            "} finally { "
                            "  if ($doc) { try { $doc.Close($false) } catch {} }; "
                            "  if ($app) { try { $app.Quit() } catch {} } "
                            "}")
                 .arg(progA, progB, winIn, saveStep);
  } else if (excelFamily && hasExcelCom) {
    const QString progA = preferWps ? QStringLiteral("KET.Application") : QStringLiteral("Excel.Application");
    const QString progB = preferWps ? QStringLiteral("Excel.Application") : QStringLiteral("KET.Application");
    QString saveStep;
    if (outExt == QLatin1String("pdf") || outExt == QLatin1String("xps")) {
      const int fixedType = (outExt == QLatin1String("xps")) ? 1 : 0;
      saveStep = QStringLiteral("$wb.ExportAsFixedFormat(%1,'%2')").arg(fixedType).arg(winOut);
    } else {
      const int fmt = excelComFormatId(outExt);
      if (fmt < 0)
        return false;
      saveStep = QStringLiteral("$wb.SaveAs('%1',%2)").arg(winOut).arg(fmt);
    }
    script = QStringLiteral("$ErrorActionPreference='Stop'; $app=$null; $wb=$null; "
                            "try { "
                            "  try { $app=New-Object -ComObject %1 } catch { $app=New-Object -ComObject %2 }; "
                            "  $app.Visible=$false; try { $app.DisplayAlerts=$false } catch {}; "
                            "  $wb=$app.Workbooks.Open('%3',$null,$true); "
                            "  %4 "
                            "} finally { "
                            "  if ($wb) { try { $wb.Close($false) } catch {} }; "
                            "  if ($app) { try { $app.Quit() } catch {} } "
                            "}")
                 .arg(progA, progB, winIn, saveStep);
  } else if (pptFamily && hasPptCom) {
    const int fmt = pptComFormatId(outExt);
    if (fmt < 0)
      return false;
    const QString progA = preferWps ? QStringLiteral("KWPP.Application") : QStringLiteral("PowerPoint.Application");
    const QString progB = preferWps ? QStringLiteral("PowerPoint.Application") : QStringLiteral("KWPP.Application");
    script = QStringLiteral("$ErrorActionPreference='Stop'; $app=$null; $p=$null; "
                            "try { "
                            "  try { $app=New-Object -ComObject %1 } catch { $app=New-Object -ComObject %2 }; "
                            "  try { $app.DisplayAlerts=1 } catch {}; "
                            "  $p=$app.Presentations.Open('%3',$true,$false,$false); "
                            "  $p.SaveAs('%4',%5) "
                            "} finally { "
                            "  if ($p) { try { $p.Close() } catch {} }; "
                            "  if ($app) { try { $app.Quit() } catch {} } "
                            "}")
                 .arg(progA, progB, winIn, winOut)
                 .arg(fmt);
  } else {
    return false;
  }

  // Encode as UTF-16LE Base64 for PowerShell -EncodedCommand (100% immune to Unicode/symbol escaping)
  const QByteArray utf16Bytes(reinterpret_cast<const char *>(script.utf16()),
                              script.size() * static_cast<qsizetype>(sizeof(char16_t)));
  const QString encodedCmd = QString::fromLatin1(utf16Bytes.toBase64());

  QProcess proc;
  proc.setProcessChannelMode(QProcess::MergedChannels);
  proc.start(QStringLiteral("powershell.exe"), QStringList()
                                                   << QStringLiteral("-NoProfile") << QStringLiteral("-NonInteractive")
                                                   << QStringLiteral("-ExecutionPolicy") << QStringLiteral("Bypass")
                                                   << QStringLiteral("-EncodedCommand") << encodedCmd);
  if (!proc.waitForStarted(15000)) {
    errorOut = QStringLiteral("无法启动 PowerShell: %1").arg(proc.errorString());
    return false;
  }
  // PDF Reflow and long Word documents legitimately need more than one minute; keep the
  // generic Office budget at 60 s but give PDF import 3 minutes before killing it.
  const int comTimeoutMs = (inExt == QLatin1String("pdf")) ? 180000 : 60000;
  if (!proc.waitForFinished(comTimeoutMs)) {
    proc.kill();
    proc.waitForFinished(2000);
    errorOut = QStringLiteral("Office COM 转换超时（%1 秒），已终止进程").arg(comTimeoutMs / 1000);
    return false;
  }
  if (proc.exitCode() != 0 || !QFileInfo::exists(outPath) || QFileInfo(outPath).size() == 0) {
    // PowerShell writes a CLIXML document to redirected stderr; decode it into a readable
    // message instead of dumping the XML into the task details pane.
    const QString output = cleanEngineOutput(QString::fromUtf8(proc.readAllStandardOutput()));
    errorOut = output.isEmpty() ? QStringLiteral("Office COM 转换失败 (exit=%1)").arg(proc.exitCode()) : output;
    return false;
  }
  return true;
#else
  Q_UNUSED(inPath);
  Q_UNUSED(inExt);
  Q_UNUSED(outPath);
  Q_UNUSED(outExt);
  Q_UNUSED(errorOut);
  return false;
#endif
}

bool DocumentService::tryWineOfficeConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                           const QString &outExt, QString &errorOut) const {
#if defined(Q_OS_LINUX)
  QString wineBin;
  QString winePrefix;
  QString wineOfficeName;
  {
    QMutexLocker locker(&m_engineMutex);
    wineBin = m_wineBin;
    winePrefix = m_winePrefix;
    wineOfficeName = m_wineOfficeName;
  }
  if (wineBin.isEmpty() || winePrefix.isEmpty() || wineOfficeName.isEmpty())
    return false;

  const bool isKingsoftFormat = inExt == QLatin1String("wps") || inExt == QLatin1String("wpt") ||
                                inExt == QLatin1String("et") || inExt == QLatin1String("ett") ||
                                inExt == QLatin1String("dps") || inExt == QLatin1String("dpt");
  if (isKingsoftFormat && !wineOfficeName.contains(QStringLiteral("WPS"), Qt::CaseInsensitive)) {
    return false;
  }

  // Do not feed PDF into Wine Word COM: Word PDF Reflow is unreliable under Wine and may open raw %PDF bytes as garbled
  // text.
  const bool wordFamily = isWordOoxml(inExt) || inExt == QLatin1String("doc") || inExt == QLatin1String("dot") ||
                          inExt == QLatin1String("rtf") || isOdfWord(inExt) || inExt == QLatin1String("wps") ||
                          inExt == QLatin1String("wpt");
  const bool excelFamily = isExcelOoxml(inExt) || inExt == QLatin1String("xls") || inExt == QLatin1String("xlsb") ||
                           inExt == QLatin1String("xlt") || isOdfExcel(inExt) || inExt == QLatin1String("et") ||
                           inExt == QLatin1String("ett");
  const bool pptFamily = isPptOoxml(inExt) || inExt == QLatin1String("ppt") || inExt == QLatin1String("pps") ||
                         inExt == QLatin1String("pot") || isOdfPpt(inExt) || inExt == QLatin1String("dps") ||
                         inExt == QLatin1String("dpt");

  auto toWinePath = [&](const QString &posixPath) -> QString {
    const QString abs = QFileInfo(posixPath).absoluteFilePath();
    const QString wp = QStandardPaths::findExecutable(QStringLiteral("winepath"));
    if (!wp.isEmpty()) {
      QProcess p;
      QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
      env.insert(QStringLiteral("WINEPREFIX"), winePrefix);
      env.insert(QStringLiteral("WINEDEBUG"), QStringLiteral("-all"));
      p.setProcessEnvironment(env);
      p.start(wp, QStringList() << QStringLiteral("-w") << abs);
      if (p.waitForFinished(5000) && p.exitCode() == 0) {
        const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!out.isEmpty())
          return out;
      }
    }
    QString fallback = QStringLiteral("Z:") + abs;
    fallback.replace(QLatin1Char('/'), QLatin1Char('\\'));
    return fallback;
  };

  // Stage input & output in C:\users\Public\Documents\ with pure-ASCII names to avoid
  // Wine Z:\ Protected View, C:\windows\temp restrictions, and Unicode/long-path COM issues.
  const QString wineTempDir = QDir(winePrefix).filePath(QStringLiteral("drive_c/users/Public/Documents"));
  QDir().mkpath(wineTempDir);
  static std::atomic<quint64> wineSeq{0};
  const QString tag = QStringLiteral("ffchan_%1_%2").arg(QCoreApplication::applicationPid()).arg(++wineSeq);
  const QString stageInPosix = QDir(wineTempDir).filePath(tag + QStringLiteral("_in.") + inExt);
  const QString stageOutPosix = QDir(wineTempDir).filePath(tag + QStringLiteral("_out.") + outExt);
  QFile::remove(stageInPosix);
  QFile::remove(stageOutPosix);
  if (!QFile::copy(inPath, stageInPosix)) {
    errorOut = QStringLiteral("无法复制输入文件到 Wine 临时目录: %1").arg(stageInPosix);
    return false;
  }
  struct StageCleanup {
    QString a, b;
    ~StageCleanup() {
      QFile::remove(a);
      QFile::remove(b);
    }
  } cleanup{stageInPosix, stageOutPosix};

  const QString winIn = QStringLiteral("C:\\users\\Public\\Documents\\%1_in.%2").arg(tag, inExt);
  const QString winOut = QStringLiteral("C:\\users\\Public\\Documents\\%1_out.%2").arg(tag, outExt);
  const QString visVal = QStringLiteral("False");
  QString vbs;

  if (wordFamily && m_hasWineWord) {
    const int fmt = wordComFormatId(outExt);
    if (fmt < 0)
      return false;
    const QString saveStep = (outExt == QLatin1String("pdf")) ? QStringLiteral("Err.Clear\r\n"
                                                                               "doc.ExportAsFixedFormat \"%1\", 17\r\n"
                                                                               "If Err.Number <> 0 Then\r\n"
                                                                               "  Err.Clear\r\n"
                                                                               "  doc.SaveAs2 \"%1\", 17\r\n"
                                                                               "  If Err.Number <> 0 Then\r\n"
                                                                               "    Err.Clear\r\n"
                                                                               "    doc.SaveAs \"%1\", 17\r\n"
                                                                               "  End If\r\n"
                                                                               "End If\r\n")
                                                                    .arg(winOut)
                                                              : QStringLiteral("Err.Clear\r\n"
                                                                               "doc.SaveAs2 \"%1\", %2\r\n"
                                                                               "If Err.Number <> 0 Then\r\n"
                                                                               "  Err.Clear\r\n"
                                                                               "  doc.SaveAs \"%1\", %2\r\n"
                                                                               "End If\r\n")
                                                                    .arg(winOut)
                                                                    .arg(fmt);
    vbs = QStringLiteral(
              "On Error Resume Next\r\n"
              "Dim app, docs, doc, code, i\r\n"
              "Set app = CreateObject(\"Word.Application\")\r\n"
              "If app Is Nothing Then Err.Clear : Set app = CreateObject(\"KWPS.Application\")\r\n"
              "If app Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: CreateObject Word/KWPS failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  WScript.Quit 2\r\n"
              "End If\r\n"
              "app.Visible = %3\r\n"
              "app.DisplayAlerts = 0\r\n"
              "app.AutomationSecurity = 3\r\n"
              "For i = 1 To 15\r\n"
              "  Err.Clear\r\n"
              "  Set docs = app.Documents\r\n"
              "  If Not (docs Is Nothing) Then Exit For\r\n"
              "  WScript.Sleep 200\r\n"
              "Next\r\n"
              "Err.Clear\r\n"
              "Set doc = docs.Open(\"%1\", False, True, False)\r\n"
              "If doc Is Nothing Then\r\n"
              "  Err.Clear\r\n"
              "  docs.Open \"%1\"\r\n"
              "  If docs.Count > 0 Then Set doc = docs.Item(1)\r\n"
              "  If doc Is Nothing Then Set doc = app.ActiveDocument\r\n"
              "End If\r\n"
              "If doc Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: Documents.Open failed: \" & Err.Number & \" \" & Err.Description & \" (count=\" & "
              "docs.Count & \")\"\r\n"
              "  app.Quit : WScript.Quit 3\r\n"
              "End If\r\n"
              "%2"
              "code = Err.Number\r\n"
              "If code <> 0 Then WScript.Echo \"ERR: Save/Export failed: \" & code & \" \" & Err.Description\r\n"
              "doc.Close False\r\n"
              "app.Quit\r\n"
              "If code <> 0 Then WScript.Quit 4\r\n")
              .arg(winIn, saveStep, visVal);
  } else if (excelFamily && m_hasWineExcel) {
    QString saveStep;
    if (outExt == QLatin1String("pdf")) {
      saveStep = QStringLiteral("Err.Clear\r\nwb.ExportAsFixedFormat 0, \"%1\"\r\n").arg(winOut);
    } else {
      const int fmt = excelComFormatId(outExt);
      if (fmt < 0)
        return false;
      saveStep = QStringLiteral("Err.Clear\r\nwb.SaveAs \"%1\", %2\r\n").arg(winOut).arg(fmt);
    }
    vbs = QStringLiteral(
              "On Error Resume Next\r\n"
              "Dim app, wbs, wb, code, i\r\n"
              "Set app = CreateObject(\"Excel.Application\")\r\n"
              "If app Is Nothing Then Err.Clear : Set app = CreateObject(\"KET.Application\")\r\n"
              "If app Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: CreateObject Excel/KET failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  WScript.Quit 2\r\n"
              "End If\r\n"
              "app.Visible = False\r\n"
              "app.DisplayAlerts = False\r\n"
              "For i = 1 To 15\r\n"
              "  Err.Clear\r\n"
              "  Set wbs = app.Workbooks\r\n"
              "  If Not (wbs Is Nothing) Then Exit For\r\n"
              "  WScript.Sleep 200\r\n"
              "Next\r\n"
              "Err.Clear\r\n"
              "Set wb = wbs.Open(\"%1\", 0, True)\r\n"
              "If wb Is Nothing Then Err.Clear : Set wb = wbs.Open(\"%1\")\r\n"
              "If wb Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: Workbooks.Open failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  app.Quit : WScript.Quit 3\r\n"
              "End If\r\n"
              "%2"
              "code = Err.Number\r\n"
              "If code <> 0 Then WScript.Echo \"ERR: Save/Export failed: \" & code & \" \" & Err.Description\r\n"
              "wb.Close False\r\n"
              "app.Quit\r\n"
              "If code <> 0 Then WScript.Quit 4\r\n")
              .arg(winIn, saveStep);
  } else if (pptFamily && m_hasWinePpt) {
    const int fmt = pptComFormatId(outExt);
    if (fmt < 0)
      return false;
    vbs = QStringLiteral(
              "On Error Resume Next\r\n"
              "Dim app, pres, p, code, i\r\n"
              "Set app = CreateObject(\"PowerPoint.Application\")\r\n"
              "If app Is Nothing Then Err.Clear : Set app = CreateObject(\"KWPP.Application\")\r\n"
              "If app Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: CreateObject PowerPoint/KWPP failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  WScript.Quit 2\r\n"
              "End If\r\n"
              "For i = 1 To 15\r\n"
              "  Err.Clear\r\n"
              "  Set pres = app.Presentations\r\n"
              "  If Not (pres Is Nothing) Then Exit For\r\n"
              "  WScript.Sleep 200\r\n"
              "Next\r\n"
              "Err.Clear\r\n"
              "Set p = pres.Open(\"%1\", -1, 0, 0)\r\n"
              "If p Is Nothing Then Err.Clear : Set p = pres.Open(\"%1\")\r\n"
              "If p Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: Presentations.Open failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  app.Quit : WScript.Quit 3\r\n"
              "End If\r\n"
              "Err.Clear\r\n"
              "p.SaveAs \"%2\", %3\r\n"
              "code = Err.Number\r\n"
              "If code <> 0 Then WScript.Echo \"ERR: SaveAs failed: \" & code & \" \" & Err.Description\r\n"
              "p.Close\r\n"
              "app.Quit\r\n"
              "If code <> 0 Then WScript.Quit 4\r\n")
              .arg(winIn, winOut)
              .arg(fmt);
  } else {
    return false;
  }

  QTemporaryDir tmpDir;
  if (!tmpDir.isValid())
    return false;
  const QString vbsPath = QDir(tmpDir.path()).filePath(QStringLiteral("convert.vbs"));
  QFile f(vbsPath);
  if (!f.open(QIODevice::WriteOnly))
    return false;
  // Write UTF-16LE with BOM so Wine cscript handles Unicode/Chinese paths accurately
  const unsigned char bom[2] = {0xFF, 0xFE};
  f.write(reinterpret_cast<const char *>(bom), 2);
  f.write(reinterpret_cast<const char *>(vbs.utf16()), vbs.size() * static_cast<qint64>(sizeof(char16_t)));
  f.close();

  const QString vbsWinPath = toWinePath(vbsPath);
  auto runCscript = [&](const QString &cscriptCmd, int &exitCodeOut, QString &outputOut) -> bool {
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("WINEPREFIX"), winePrefix);
    env.insert(QStringLiteral("WINEDEBUG"), QStringLiteral("-all"));
    env.insert(QStringLiteral("DXVK_LOG_LEVEL"), QStringLiteral("none"));
    proc.setProcessEnvironment(env);
    proc.start(wineBin, QStringList() << cscriptCmd << QStringLiteral("//Nologo") << vbsWinPath);
    if (!proc.waitForStarted(15000)) {
      exitCodeOut = -1;
      outputOut = QStringLiteral("无法启动 Wine: %1").arg(proc.errorString());
      return false;
    }
    if (!proc.waitForFinished(90000)) {
      proc.kill();
      proc.waitForFinished(2000);
      exitCodeOut = -1;
      outputOut = QStringLiteral("Wine cscript 超时 (90s)");
      return false;
    }
    exitCodeOut = proc.exitCode();
    outputOut = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    return exitCodeOut == 0 && QFileInfo::exists(stageOutPosix) && QFileInfo(stageOutPosix).size() > 0;
  };

  int exitCode = 0;
  QString outText;
  bool converted = runCscript(QStringLiteral("cscript"), exitCode, outText);

  // On 64-bit prefixes running 32-bit Office/WPS, retry via 32-bit syswow64\cscript.exe
  if (!converted) {
    const QString wow64Cscript = QDir(winePrefix).filePath(QStringLiteral("drive_c/windows/syswow64/cscript.exe"));
    if (exitCode == 2 && QFileInfo::exists(wow64Cscript)) {
      int wowCode = 0;
      QString wowOut;
      if (runCscript(QStringLiteral("C:\\windows\\syswow64\\cscript.exe"), wowCode, wowOut)) {
        converted = true;
      } else {
        if (!wowOut.isEmpty())
          outText = std::move(wowOut);
        exitCode = wowCode;
      }
    }
  }

  if (converted) {
    QFile::remove(outPath);
    if (QFile::copy(stageOutPosix, outPath) && QFileInfo::exists(outPath) && QFileInfo(outPath).size() > 0) {
      return true;
    }
    errorOut = QStringLiteral("无法将 Wine 转换结果写入目标路径: %1").arg(outPath);
    return false;
  }

  errorOut = outText.isEmpty()
                 ? QStringLiteral("Wine Office 转换失败 (exit=%1, prefix=%2)").arg(exitCode).arg(winePrefix)
                 : QStringLiteral("Wine Office 转换失败 (exit=%1): %2").arg(exitCode).arg(outText);
  return false;
#else
  Q_UNUSED(inPath);
  Q_UNUSED(inExt);
  Q_UNUSED(outPath);
  Q_UNUSED(outExt);
  Q_UNUSED(errorOut);
  return false;
#endif
}

bool DocumentService::tryLinuxWpsConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                         const QString &outExt, QString &errorOut) const {
#if defined(Q_OS_LINUX)
  QString wpsPython;
  bool hasPyRpc = false;
  {
    QMutexLocker locker(&m_engineMutex);
    wpsPython = m_linuxWpsPython;
    hasPyRpc = !m_linuxWpsPath.isEmpty() && m_hasLinuxWpsPyRpc;
  }
  if (!hasPyRpc)
    return false;
  const QString py3 = wpsPython.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("python3")) : wpsPython;
  if (py3.isEmpty())
    return false;

  const bool wordFamily = isWordOoxml(inExt) || inExt == QLatin1String("doc") || inExt == QLatin1String("dot") ||
                          inExt == QLatin1String("rtf") || isOdfWord(inExt) || inExt == QLatin1String("wps") ||
                          inExt == QLatin1String("wpt");
  const bool excelFamily = isExcelOoxml(inExt) || inExt == QLatin1String("xls") || inExt == QLatin1String("xlsb") ||
                           inExt == QLatin1String("xlt") || isOdfExcel(inExt) || inExt == QLatin1String("et") ||
                           inExt == QLatin1String("ett");
  const bool pptFamily = isPptOoxml(inExt) || inExt == QLatin1String("ppt") || inExt == QLatin1String("pps") ||
                         inExt == QLatin1String("pot") || isOdfPpt(inExt) || inExt == QLatin1String("dps") ||
                         inExt == QLatin1String("dpt");

  QString kind;
  int fmt = -1;
  if (wordFamily) {
    kind = QStringLiteral("wps");
    fmt = wordComFormatId(outExt);
  } else if (excelFamily) {
    kind = QStringLiteral("et");
    fmt = (outExt == QLatin1String("pdf")) ? 0 : excelComFormatId(outExt);
  } else if (pptFamily) {
    kind = QStringLiteral("wpp");
    fmt = pptComFormatId(outExt);
  }
  if (kind.isEmpty() || fmt < 0)
    return false;

  static const QString pyScript = QStringLiteral(
      "import os, sys\n"
      "kind, src, dst, out_ext, fmt = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5])\n"
      "def ok_file(p):\n"
      "    return os.path.exists(p) and os.path.getsize(p) > 0\n"
      "try:\n"
      "    if kind == 'wps':\n"
      "        from pywpsrpc.rpcwpsapi import createWpsRpcInstance\n"
      "        hr, rpc = createWpsRpcInstance()\n"
      "        if hr != 0 or rpc is None: print(f'createWpsRpcInstance failed: {hr}'); os._exit(2)\n"
      "        hr, app = rpc.getWpsApplication()\n"
      "        if hr != 0 or app is None: print(f'getWpsApplication failed: {hr}'); os._exit(2)\n"
      "        try: app.Visible = False\n"
      "        except Exception: pass\n"
      "        try: app.DisplayAlerts = 0\n"
      "        except Exception: pass\n"
      "        hr, doc = app.Documents.Open(src, ReadOnly=True)\n"
      "        if hr != 0 or doc is None: app.Quit(); print(f'Documents.Open failed: {hr}'); os._exit(3)\n"
      "        if out_ext == 'pdf': hr = doc.ExportAsFixedFormat(dst, 17)\n"
      "        else: hr = doc.SaveAs2(dst, FileFormat=fmt)\n"
      "        try: doc.Close(0)\n"
      "        except Exception: pass\n"
      "        try: app.Quit()\n"
      "        except Exception: pass\n"
      "        if not ok_file(dst): print(f'WPS save/export failed: {hr}'); os._exit(4)\n"
      "    elif kind == 'et':\n"
      "        from pywpsrpc.rpcetapi import createEtRpcInstance\n"
      "        hr, rpc = createEtRpcInstance()\n"
      "        if hr != 0 or rpc is None: print(f'createEtRpcInstance failed: {hr}'); os._exit(2)\n"
      "        hr, app = rpc.getEtApplication()\n"
      "        if hr != 0 or app is None: print(f'getEtApplication failed: {hr}'); os._exit(2)\n"
      "        try: app.Visible = False\n"
      "        except Exception: pass\n"
      "        try: app.DisplayAlerts = False\n"
      "        except Exception: pass\n"
      "        hr, wb = app.Workbooks.Open(src, ReadOnly=True)\n"
      "        if hr != 0 or wb is None: app.Quit(); print(f'Workbooks.Open failed: {hr}'); os._exit(3)\n"
      "        if out_ext == 'pdf': hr = wb.ExportAsFixedFormat(0, dst)\n"
      "        else: hr = wb.SaveAs(dst, FileFormat=fmt)\n"
      "        try: wb.Close(False)\n"
      "        except Exception: pass\n"
      "        try: app.Quit()\n"
      "        except Exception: pass\n"
      "        if not ok_file(dst): print(f'ET save/export failed: {hr}'); os._exit(4)\n"
      "    elif kind == 'wpp':\n"
      "        from pywpsrpc.rpcwppapi import createWppRpcInstance\n"
      "        hr, rpc = createWppRpcInstance()\n"
      "        if hr != 0 or rpc is None: print(f'createWppRpcInstance failed: {hr}'); os._exit(2)\n"
      "        hr, app = rpc.getWppApplication()\n"
      "        if hr != 0 or app is None: print(f'getWppApplication failed: {hr}'); os._exit(2)\n"
      "        try: app.Visible = 0\n"
      "        except Exception: pass\n"
      "        try: app.DisplayAlerts = 0\n"
      "        except Exception: pass\n"
      "        hr, p = app.Presentations.Open(src, ReadOnly=1, Untitled=0, WithWindow=0)\n"
      "        if hr != 0 or p is None: app.Quit(); print(f'Presentations.Open failed: {hr}'); os._exit(3)\n"
      "        hr = p.SaveAs(dst, fmt)\n"
      "        try: p.Close()\n"
      "        except Exception: pass\n"
      "        try: app.Quit()\n"
      "        except Exception: pass\n"
      "        if not ok_file(dst): print(f'WPP save failed: {hr}'); os._exit(4)\n"
      "    os._exit(0)\n"
      "except Exception as exc:\n"
      "    print(f'pywpsrpc error: {exc}')\n"
      "    os._exit(5)\n");

  QProcess proc;
  proc.setProcessChannelMode(QProcess::MergedChannels);
  const QStringList pyArgs = {QStringLiteral("-c"),
                              pyScript,
                              kind,
                              QFileInfo(inPath).absoluteFilePath(),
                              QFileInfo(outPath).absoluteFilePath(),
                              outExt,
                              QString::number(fmt)};
  proc.start(py3, pyArgs);
  if (!proc.waitForStarted(15000)) {
    errorOut = QStringLiteral("无法启动 Linux WPS 转换进程: %1").arg(proc.errorString());
    return false;
  }
  if (!proc.waitForFinished(60000)) {
    proc.kill();
    proc.waitForFinished(2000);
    errorOut = QStringLiteral("Linux WPS 转换超时（60 秒），已终止进程");
    return false;
  }
  if (proc.exitStatus() == QProcess::CrashExit || proc.exitCode() != 0 || !QFileInfo::exists(outPath) ||
      QFileInfo(outPath).size() == 0) {
    const QString out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    if (!out.isEmpty()) {
      errorOut = out;
    } else if (proc.exitStatus() == QProcess::CrashExit) {
      errorOut = QStringLiteral("Linux WPS 转换进程崩溃");
    } else {
      errorOut = QStringLiteral("Linux WPS 转换失败 (exit=%1)").arg(proc.exitCode());
    }
    return false;
  }
  return true;
#else
  Q_UNUSED(inPath);
  Q_UNUSED(inExt);
  Q_UNUSED(outPath);
  Q_UNUSED(outExt);
  Q_UNUSED(errorOut);
  return false;
#endif
}

QVariantMap DocumentService::convertDocument(const QString &inputPath, const QString &outputPath,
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

  // Snapshot all engine state under the mutex once; conversion runs on worker threads while
  // detectEngines() may commit on the GUI thread (review P1-2/R3-P1-21).
  const QString enginePriority = this->enginePriority();
  const QString officeComName = this->officeComName();
  const QString wineOfficeName = this->wineOfficeName();

  // Never convert a file onto itself: engines (and the atomic writer) would replace the source
  // (DOCE3-16).
  const QString canonicalIn = QFileInfo(inputPath).canonicalFilePath();
  const QString canonicalOut = QFileInfo(outputPath).canonicalFilePath();
  if (!canonicalIn.isEmpty() && canonicalIn == canonicalOut) {
    res["message"] = QStringLiteral("输出路径不能与输入文件相同，请选择其他文件名");
    return res;
  }

  // Special pipeline: Export ANY Document / PDF -> Image (PNG / JPG / WebP)
  if (isImageTarget(outExt)) {
    const int dpi = opts.value("dpi", 150).toInt();
    const bool stitch = opts.value("stitchLongImage", true).toBool();
    const int stitchCols = opts.value("stitchCols", 1).toInt();
    const int stitchRows = opts.value("stitchRows", 0).toInt();
    // Optional indexed page naming shared with batch/code-shot: "output/index-regex" +
    // "output/index-replace" semantics. Empty options keep the legacy "<base>_pNN" names.
    const QString pageIndexRegex = opts.value(QStringLiteral("pageIndexRegex")).toString();
    const QString pageIndexReplace = opts.value(QStringLiteral("pageIndexReplace")).toString();

    if (inExt == "pdf") {
      if (tryRenderPdfToImages(inputPath, outputPath, outExt, dpi, stitch, err, stitchCols, stitchRows, pageIndexRegex,
                               pageIndexReplace)) {
        res["ok"] = true;
        res["engine"] = QStringLiteral("PDF Render");
        res["message"] =
            stitch ? QStringLiteral("已导出为长图 · PDF Render") : QStringLiteral("已按页导出为图片 · PDF Render");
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
      const QString pdfLog = pdfRes.value(QStringLiteral("log")).toString();
      if (!pdfLog.isEmpty())
        res["log"] = pdfLog;
      if (pdfRes.value("ok").toBool()) {
        if (tryRenderPdfToImages(pdfPath, outputPath, outExt, dpi, stitch, err, stitchCols, stitchRows, pageIndexRegex,
                                 pageIndexReplace)) {
          const QString eng = pdfRes.value("engine").toString() + QStringLiteral(" + Render");
          res["ok"] = true;
          res["engine"] = eng;
          res["message"] = QStringLiteral("%1 · %2").arg(
              stitch ? QStringLiteral("已导出为长图") : QStringLiteral("已按页导出为图片"), eng);
          return res;
        }
      } else {
        err = pdfRes.value("message").toString();
      }
    }
    res["message"] = err.isEmpty() ? QStringLiteral("文档导出图片失败") : err;
    return res;
  }

  // Scanned / image-only PDFs contain no text layer: Word/WPS "PDF Reflow" then stalls until the
  // 60 s COM timeout and LibreOffice imports hundreds of page images for nothing. Probe once and
  // fail fast with an actionable message instead of burning minutes in the queue.
  const bool pdfTextTarget = inExt == QLatin1String("pdf") && (outExt == "txt" || outExt == "md" || outExt == "html" ||
                                                               outExt == "docx" || outExt == "doc" || outExt == "rtf");
  if (pdfTextTarget) {
    const PdfTextLayerState textLayer = probePdfTextLayer(inputPath);
    if (textLayer == PdfTextLayerState::Encrypted) {
      res["message"] = QStringLiteral(
          "该 PDF 已加密或受权限保护，无法读取内容；请先用 PDF 阅读器解除保护并「另存为」无密码文件后重试");
      return res;
    }
    if (textLayer == PdfTextLayerState::NoText) {
      res["message"] = QStringLiteral(
          "该 PDF 没有文本层（扫描件或纯图片），Word/WPS 也提取不到文字。可先把目标格式改为图片（PNG/JPG）导出"
          "页面，再用 OCR 工具识别；或使用带 OCR 的 PDF 软件处理后重试");
      return res;
    }
  }

  // Every document engine writes to a staging file next to the target; it is validated (magic /
  // minimum structure) and only then atomically renamed over the target. A failed or garbage
  // conversion therefore never truncates an existing user file (docs review D6/D16/R3-P1-04).
  const QString workPath = stagingPathForOutput(outputPath);
  struct StagingGuard {
    QString path;
    bool published = false;
    ~StagingGuard() {
      if (!published)
        QFile::remove(path);
    }
  } staging{workPath};
  auto publish = [&]() -> bool {
    QString publishError;
    if (!publishStagedOutput(workPath, outputPath, outExt, publishError)) {
      err = publishError;
      res["message"] = publishError;
      return false;
    }
    staging.published = true;
    return true;
  };

  static const QStringList dataFormats = {"csv", "tsv", "json", "yaml", "yml"};
  const bool pureDataPair = dataFormats.contains(inExt) && dataFormats.contains(outExt);
  static const QStringList pandocFriendly = {"md",  "markdown", "html", "htm",  "docx", "odt", "epub",
                                             "rst", "tex",      "org",  "adoc", "rtf",  "txt"};
  const bool pandocRichPair =
      hasPandoc() && inExt != outExt && pandocFriendly.contains(inExt) && pandocFriendly.contains(outExt) &&
      outExt != QLatin1String("txt") &&
      !((inExt == QLatin1String("md") || inExt == QLatin1String("markdown")) && outExt == QLatin1String("html"));
  static const QStringList loFriendlyIn = {"docx", "docm", "dotx", "dotm", "doc",  "dot",  "odt",  "ott",  "fodt",
                                           "rtf",  "wps",  "wpt",  "pptx", "pptm", "ppsx", "ppsm", "potx", "potm",
                                           "ppam", "sldx", "sldm", "ppt",  "pps",  "pot",  "odp",  "otp",  "fodp",
                                           "dps",  "dpt",  "xlsx", "xlsm", "xltx", "xltm", "xlam", "xlsb", "xls",
                                           "xlt",  "ods",  "ots",  "fods", "et",   "ett",  "pdf",  "html", "htm"};
  const bool loPreferredPair = hasLibreOffice() && loFriendlyIn.contains(inExt) && outExt != QLatin1String("md") &&
                               outExt != QLatin1String("json") && outExt != QLatin1String("yaml");

  QStringList traceLog;
  QString preferredFailNote;

  auto finalizeSuccess = [&](const QString &engineLabel, const QString &msgBase) -> bool {
    if (!publish()) {
      traceLog << QStringLiteral("[%1] %2").arg(engineLabel, err);
      return false;
    }
    res["ok"] = true;
    res["engine"] = engineLabel;
    res["message"] = preferredFailNote.isEmpty() ? msgBase : QStringLiteral("%1（%2）").arg(msgBase, preferredFailNote);
    if (!traceLog.isEmpty())
      res["log"] = traceLog.join(QLatin1Char('\n'));
    return true;
  };

  auto runNative = [&]() -> bool {
    QFile::remove(workPath); // never let a previous engine's leftovers count as success
    QString e;
    if (tryNativeConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(QStringLiteral("Native"), QStringLiteral("转换完成 · 内置引擎"));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[Native] %1").arg(e);
    }
    return false;
  };
  auto runWinOffice = [&]() -> bool {
    if (!hasOfficeCom())
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryWindowsOfficeComConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(officeComName, QStringLiteral("转换完成 · %1").arg(officeComName));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[%1] %2").arg(officeComName, e);
      if (enginePriority == QLatin1String("office"))
        preferredFailNote = QStringLiteral("本机 Office 回退，详见日志");
    }
    return false;
  };
  auto runLinuxWps = [&]() -> bool {
    if (!hasLinuxWps())
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryLinuxWpsConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(QStringLiteral("Linux WPS"), QStringLiteral("转换完成 · Linux WPS"));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[Linux WPS] %1").arg(e);
      if (enginePriority == QLatin1String("linux-wps"))
        preferredFailNote = QStringLiteral("Linux WPS 失败已回退，详见日志");
    }
    return false;
  };
  auto runWineOffice = [&]() -> bool {
    if (!hasWineOffice())
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryWineOfficeConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(wineOfficeName, QStringLiteral("转换完成 · %1").arg(wineOfficeName));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[%1] %2").arg(wineOfficeName, e);
      if (enginePriority == QLatin1String("wine-office") || enginePriority == QLatin1String("office")) {
        preferredFailNote = QStringLiteral("Wine Office 失败已回退，详见日志");
      }
    }
    return false;
  };
  auto runAllOffice = [&]() -> bool {
    if (runWinOffice())
      return true;
    if (runLinuxWps())
      return true;
    if (runWineOffice())
      return true;
    return false;
  };
  auto runPandoc = [&](bool forceAllFriendly) -> bool {
    const bool allow = forceAllFriendly
                           ? (hasPandoc() && pandocFriendly.contains(inExt) && pandocFriendly.contains(outExt))
                           : pandocRichPair;
    if (!allow)
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryPandocConvert(inputPath, workPath, e)) {
      return finalizeSuccess(QStringLiteral("Pandoc"), QStringLiteral("转换完成 · Pandoc"));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[Pandoc] %1").arg(e);
    }
    return false;
  };
  auto runLibre = [&](bool forceAny) -> bool {
    if (!(forceAny ? hasLibreOffice() : loPreferredPair))
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryLibreOfficeConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(QStringLiteral("LibreOffice"), QStringLiteral("转换完成 · LibreOffice"));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[LibreOffice] %1").arg(e);
    }
    return false;
  };

  // OFD is a fixed-layout package that only the native reader understands: Word/WPS COM
  // cannot open it and LibreOffice cannot read it, so skip those engines entirely (they used
  // to fail with a 60 s COM timeout and a wall of CLIXML).
  if (inExt == QLatin1String("ofd")) {
    if (runNative()) {
      res["message"] = QStringLiteral("转换完成 · 内置引擎（仅提取文字，版式不保留）");
      return res;
    }
    if (!traceLog.isEmpty())
      res["log"] = traceLog.join(QLatin1Char('\n'));
    res["message"] = err.isEmpty() ? QStringLiteral("OFD 转换失败") : err;
    return res;
  }

  // Honor user-selected engine priority when not in pure structured-data fast path
  if (pureDataPair && runNative())
    return res;

  if (enginePriority == QLatin1String("native")) {
    if (runNative())
      return res;
    if (runAllOffice())
      return res;
    if (runPandoc(false))
      return res;
    if (runLibre(false))
      return res;
  } else if (enginePriority == QLatin1String("libreoffice")) {
    if (runLibre(false))
      return res;
    if (runAllOffice())
      return res;
    if (runPandoc(false))
      return res;
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("pandoc")) {
    if (runPandoc(true))
      return res;
    if (runAllOffice())
      return res;
    if (runLibre(false))
      return res;
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("linux-wps")) {
    if (runLinuxWps())
      return res;
    if (runWineOffice())
      return res;
    if (runLibre(false))
      return res;
    if (runPandoc(false))
      return res;
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("wine-office")) {
    if (runWineOffice())
      return res;
    if (runLinuxWps())
      return res;
    if (runLibre(false))
      return res;
    if (runPandoc(false))
      return res;
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("office")) {
    if (runAllOffice())
      return res;
    if (runLibre(false))
      return res;
    if (runPandoc(false))
      return res;
    if (runNative())
      return res;
  } else {
    // Default "auto": Office/WPS -> Pandoc rich pairs -> LibreOffice -> Enhanced Native.
    // Plain text/table extraction is more faithful (and far faster) in the native readers:
    // LibreOffice's CSV export only keeps the first worksheet and docx/pdf->txt can wait 60 s
    // (docs review R3-P1-05, D11, DOCE3-07).
    const bool spreadsheetInput = isSpreadsheetExt(inExt);
    const bool plainDataTarget = outExt == QLatin1String("csv") || outExt == QLatin1String("tsv") ||
                                 outExt == QLatin1String("txt") || outExt == QLatin1String("md") ||
                                 outExt == QLatin1String("html") || outExt == QLatin1String("json") ||
                                 outExt == QLatin1String("yaml");
    const bool officeTextTarget =
        (outExt == QLatin1String("txt") || outExt == QLatin1String("md") || outExt == QLatin1String("html")) &&
        (isWordOoxml(inExt) || isPptOoxml(inExt) || isExcelOoxml(inExt) || isOdfWord(inExt) || isOdfExcel(inExt) ||
         isOdfPpt(inExt) || inExt == QLatin1String("pdf"));
    const bool preferNativeFirst =
        (spreadsheetInput && plainDataTarget) || officeTextTarget || outExt == QLatin1String("txt");
    if (runAllOffice())
      return res;
    if (runPandoc(false))
      return res;
    if (preferNativeFirst && runNative())
      return res;
    if (runLibre(false))
      return res;
    if (runNative())
      return res;
  }

  // Pandoc -> HTML -> Native PDF fallback (for rst/org/tex/adoc -> pdf without LibreOffice)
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
          if (renderTextDocToPdf(doc, workPath) && publish()) {
            res["ok"] = true;
            res["engine"] = QStringLiteral("Pandoc + PDF");
            res["message"] = QStringLiteral("转换完成 · Pandoc + PDF");
            return res;
          }
        }
      }
    }
  }

  // Final LibreOffice catch-all
  if (runLibre(true))
    return res;

  // Native PDF -> XPS or Any Document -> temp PDF -> XPS pipeline (works on Linux & Windows without Office!)
  if (outExt == QLatin1String("xps")) {
    if (inExt == QLatin1String("pdf")) {
      if (writePdfToXps(inputPath, workPath, err) && publish()) {
        res["ok"] = true;
        res["engine"] = QStringLiteral("Native XPS");
        res["message"] = QStringLiteral("转换完成 · Native XPS");
        return res;
      }
    } else {
      QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_doc2xps_XXXXXX.pdf"));
      if (tmpPdf.open()) {
        const QString pdfPath = tmpPdf.fileName();
        tmpPdf.close();
        const QVariantMap pdfRes = convertDocument(inputPath, pdfPath, {});
        if (pdfRes.value(QStringLiteral("ok")).toBool() && writePdfToXps(pdfPath, workPath, err) && publish()) {
          const QString eng = pdfRes.value(QStringLiteral("engine")).toString() + QStringLiteral(" + XPS");
          res["ok"] = true;
          res["engine"] = eng;
          res["message"] = QStringLiteral("转换完成 · %1").arg(eng);
          return res;
        }
      }
    }
  }

  if (!traceLog.isEmpty())
    res["log"] = traceLog.join(QLatin1Char('\n'));
  if (!err.isEmpty()) {
    res["message"] = err;
  } else if (inExt == "ppt" || inExt == "pptx" || inExt == "odp" || inExt == "xls" || inExt == "xlsx" ||
             inExt == "ods" || inExt == "doc" || inExt == "pdf" || outExt == "pptx" || outExt == "xlsx") {
    res["message"] = QStringLiteral("该办公二进制格式需要 LibreOffice 或 Office/WPS 支持");
  } else {
    res["message"] = QStringLiteral("暂不支持从 .%1 直接转换到 .%2").arg(inExt, outExt);
  }
  return res;
}

} // namespace FFChan
