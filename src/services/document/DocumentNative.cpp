// lint:allow-long-file: native OOXML/OFD reader+writer stay together until the converter split lands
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

bool DocumentService::tryNativeConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                       const QString &outExt, QString &errorOut) const {
  auto readAllText = [&](QString &text) {
    QFile f(inPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      errorOut = localizeText(QStringLiteral("无法读取源文件: %1")).arg(inPath);
      return false;
    }
    // Whole-file text handling is bounded: a 2 GB .txt/.csv must not try to become several
    // UTF-16 copies in memory (docs review D15).
    if (f.size() > kMaxTextInputBytes) {
      errorOut = localizeText(QStringLiteral("源文件过大（上限 %1 MB），请拆分后再转换"))
                     .arg(kMaxTextInputBytes / (1024 * 1024));
      return false;
    }
    text = QString::fromUtf8(f.readAll());
    return true;
  };
  auto writeAllText = [&](const QString &text) {
    const QByteArray bytes = text.toUtf8();
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      errorOut = localizeText(QStringLiteral("无法写入目标文件（目录不存在或没有权限）: %1")).arg(outPath);
      return false;
    }
    if (f.write(bytes) != bytes.size() || !f.flush()) {
      errorOut = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(outPath);
      f.close();
      QFile::remove(outPath);
      return false;
    }
    return true;
  };

  // A zip-based document whose main part exceeds the native reader budget cannot
  // be parsed here at all (ZipMini fails closed). Say why instead of the generic
  // "corrupt or encrypted" text: the file is fine, just far bigger than the
  // built-in readers accept (a 26 MB .docx can carry a 290 MB document.xml).
  if (isConversionAborted()) {
    errorOut = localizeText(QStringLiteral("转换已取消或超时"));
    return false;
  }

  const qint64 bodyBytes = documentBodyBytes(inPath);
  if (bodyBytes > kMaxTextInputBytes) {
    errorOut =
        localizeText(
            QStringLiteral("文档内容过大（解压后约 %1 MB，内置解析上限 %2 MB），请使用 LibreOffice 或 Office/WPS 引擎"))
            .arg(bodyBytes / (1024 * 1024))
            .arg(kMaxTextInputBytes / (1024 * 1024));
    return false;
  }

  if (inExt == "csv" || inExt == "tsv") {
    if (outExt == "csv" || outExt == "tsv" || outExt == "json" || outExt == "yaml" || outExt == "md" ||
        outExt == "html" || outExt == "pdf" || outExt == "ofd" || outExt == "txt" || outExt == "xlsx" ||
        outExt == "docx") {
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
      if (outExt == "ofd") {
        QTextDocument doc;
        doc.setHtml(rowsToHtmlTable(rows));
        return writeTextDocToOfd(doc, QFileInfo(inPath).completeBaseName(), outPath, errorOut);
      }
      if (outExt == "ofd") {
        QTextDocument doc;
        doc.setHtml(rowsToHtmlTable(rows));
        return writeTextDocToOfd(doc, QFileInfo(inPath).completeBaseName(), outPath, errorOut);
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
        outExt == "pdf" || outExt == "ofd" || outExt == "csv") {
      QString text;
      if (!readAllText(text))
        return false;

      QJsonValue parsed;
      if (inExt == "json") {
        const QJsonDocument jdoc = QJsonDocument::fromJson(text.toUtf8());
        if (jdoc.isNull()) {
          errorOut = localizeText(QStringLiteral("JSON 格式解析失败"));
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
      if (outExt == "ofd") {
        QTextDocument doc;
        doc.setPlainText(formatted);
        return writeTextDocToOfd(doc, QFileInfo(inPath).completeBaseName(), outPath, errorOut);
      }
    }
  }

  if (inExt == "md" || inExt == "markdown" || inExt == "html" || inExt == "htm" || inExt == "txt" || inExt == "xml" ||
      inExt == "rtf" || inExt == "tex" || inExt == "rst" || inExt == "org" || inExt == "adoc") {
    if (outExt == "md" || outExt == "markdown" || outExt == "html" || outExt == "htm" || outExt == "pdf" ||
        outExt == "ofd" || outExt == "txt" || outExt == "docx" || outExt == "doc" || outExt == "rtf") {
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
      // Relative <img src="..."/> (Markdown / HTML next to the source file) must resolve against
      // the document's own directory, otherwise the PDF gets broken-image placeholders.
      doc.setBaseUrl(QUrl::fromLocalFile(QFileInfo(inPath).absolutePath() + QLatin1Char('/')));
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
      if (outExt == "ofd")
        return writeTextDocToOfd(doc, QFileInfo(inPath).completeBaseName(), outPath, errorOut);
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
    if (outExt == QLatin1String("ofd")) {
      QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_xps2ofd_XXXXXX.pdf"));
      if (tmpPdf.open()) {
        const QString pdfPath = tmpPdf.fileName();
        tmpPdf.close();
        if (tryXpsToPdf(inPath, pdfPath, errorOut) && writePdfToOfd(pdfPath, outPath, errorOut))
          return true;
      }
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
      if (outExt == QLatin1String("ofd")) {
        QTextDocument doc;
        doc.setHtml(html);
        return writeTextDocToOfd(doc, QFileInfo(inPath).completeBaseName(), outPath, errorOut);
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

  // Native OFD (GB/T 33190) full layout PDF rendering + template-aware Unicode text extraction.
  if (inExt == QLatin1String("ofd")) {
    if (outExt == QLatin1String("pdf")) {
      return tryOfdToPdf(inPath, outPath, errorOut);
    }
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
      errorOut = localizeText(QStringLiteral("暂不支持从 .%1 直接转换到 .%2")).arg(inExt, outExt);
      return false;
    case OfdReadResult::Encrypted:
      errorOut = localizeText(
          QStringLiteral("该 OFD 已加密（口令/证书保护），无法读取内容；请先用 OFD 阅读器打开并另存为未加密文件"));
      return false;
    case OfdReadResult::GlyphOnly:
      errorOut = localizeText(QStringLiteral("该 OFD 的文字以字形索引存储（不含 Unicode 文本），暂无法提取文字"));
      return false;
    case OfdReadResult::NoText:
      errorOut = localizeText(QStringLiteral("该 OFD 不含可提取的文字（纯图片/矢量版式），暂无法转换为文本；"
                                             "可使用 WPS 等 OFD 阅读器导出 PDF 后再处理"));
      return false;
    case OfdReadResult::NotOfd:
      errorOut = localizeText(QStringLiteral("不是有效的 OFD 文件（ZIP 容器损坏、被截断或缺少 OFD.xml）"));
      return false;
    case OfdReadResult::Corrupt:
      errorOut = localizeText(QStringLiteral("无法解析 OFD 结构（Document.xml/页面部件缺失或 XML 损坏）"));
      return false;
    }
    return false;
  }

  // Legacy spreadsheets (.xls/.xlt/.et/.ett, binary OLE + BIFF): the Word-style
  // OLE extractor below would dump the property-set/stylesheet streams as
  // garbled text (UTF-16 read as bytes). There is no native BIFF reader, so go
  // through CSV first (xls2csv, else LibreOffice) and re-enter the CSV pipeline:
  // .xls -> .csv -> txt/csv/tsv/md/html/pdf/... instead of a garbage .txt.
  if (inExt == "xls" || inExt == "xlt" || inExt == "et" || inExt == "ett" || inExt == "xlsb") {
    QTemporaryFile tmpCsv(QDir::tempPath() + QStringLiteral("/ffchan_xls_XXXXXX.csv"));
    if (!tmpCsv.open()) {
      errorOut = localizeText(QStringLiteral("无法创建 .xls 转换的临时 CSV 文件"));
      return false;
    }
    const QString csvPath = tmpCsv.fileName();
    tmpCsv.close();
    struct CsvGuard {
      QString path;
      ~CsvGuard() { QFile::remove(path); }
    } guard{csvPath};

    bool ok = false;
    QString csvErr;
    const QString xls2csv = QStandardPaths::findExecutable(QStringLiteral("xls2csv"));
    if (!xls2csv.isEmpty()) {
      QProcess p;
      p.start(xls2csv, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << inPath);
      if (p.waitForFinished(30000) && p.exitCode() == 0) {
        const QByteArray out = p.readAllStandardOutput();
        if (!out.trimmed().isEmpty()) {
          QFile f(csvPath);
          if (f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(out) == out.size()) {
            f.close();
            ok = true;
          }
        }
      }
      if (!ok)
        csvErr = localizeText(QStringLiteral("xls2csv 未能解析该表格"));
    }
    if (!ok && hasLibreOffice()) {
      QString loErr;
      if (tryLibreOfficeConvert(inPath, inExt, csvPath, QStringLiteral("csv"), loErr) &&
          QFileInfo(csvPath).size() > 0) {
        ok = true;
      } else if (!loErr.isEmpty()) {
        csvErr = std::move(loErr);
      }
    }
    if (!ok) {
      errorOut = csvErr.isEmpty()
                     ? localizeText(QStringLiteral(
                           "转换 .xls 需要 xls2csv（catdoc）或 LibreOffice；也可先用 WPS/Excel 另存为 .xlsx 再转换"))
                     : csvErr;
      return false;
    }
    if (tryNativeConvert(csvPath, QStringLiteral("csv"), outPath, outExt, errorOut))
      return true;
    return false;
  }

  // Native pure-C++ OOXML (.docx/.docm/.dotx/.pptx/.pptm/.ppsx/.potx), ODF (.odt/.odp), EPUB,
  // Kindle containers (.mobi/.azw/.azw3) & Legacy 97-2003 fallback
  if (isWordOoxml(inExt) || isPptOoxml(inExt) || inExt == "odt" || inExt == "odp" || inExt == "epub" ||
      isMobiExt(inExt) || (isLegacyOffice(inExt) && !isSpreadsheetExt(inExt))) {
    QString html, plain;
    bool extracted = false;
    if (isWordOoxml(inExt))
      extracted = extractDocxToHtmlAndText(inPath, html, plain, true);
    else if (isPptOoxml(inExt))
      extracted = extractPptxToHtmlAndText(inPath, html, plain);
    else if (inExt == "epub")
      extracted = extractEpubToHtmlAndText(inPath, html, plain, true);
    else if (isMobiExt(inExt)) {
      // Encrypted / oversized / Print-Replica input has its own actionable message;
      // do not let the generic "corrupt or encrypted" text below replace it.
      QString mobiError;
      extracted = (extractMobiToHtmlAndText(inPath, html, plain, true, &mobiError) == MobiReadResult::Ok);
      if (!extracted && !mobiError.isEmpty())
        errorOut = mobiError;
    } else if (isLegacyOffice(inExt))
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
        const bool ok = !isConversionAborted() && renderTextDocToPdf(doc, outPath);
        if (!ok && isConversionAborted())
          errorOut = localizeText(QStringLiteral("转换已取消或超时"));
        return ok;
      }
      if (outExt == "ofd") {
        QTextDocument doc;
        doc.setHtml(html);
        const bool ok = !isConversionAborted() &&
                        writeTextDocToOfd(doc, QFileInfo(inPath).completeBaseName(), outPath, errorOut);
        if (!ok && isConversionAborted())
          errorOut = localizeText(QStringLiteral("转换已取消或超时"));
        return ok;
      }
    } else if (isConversionAborted()) {
      errorOut = localizeText(QStringLiteral("转换已取消或超时"));
    } else if (errorOut.isEmpty()) {
      errorOut = localizeText(QStringLiteral("无法解析文档内容（文件可能已损坏、被截断或已加密）"));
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
      if (outExt == "ofd") {
        QTextDocument doc;
        doc.setHtml(rowsToHtmlTable(rows));
        return writeTextDocToOfd(doc, QFileInfo(inPath).completeBaseName(), outPath, errorOut);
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
      errorOut = localizeText(QStringLiteral("无法解析表格内容（文件可能已损坏或已加密）"));
    }
  }

  if (inExt == "pdf" && outExt == "ofd") {
    return writePdfToOfd(inPath, outPath, errorOut);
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
      errorOut = localizeText(QStringLiteral("未能从 PDF 提取文本（可能为扫描件、空文档或已加密）"));
    }
  }
#endif

  return false;
}

} // namespace FFChan
