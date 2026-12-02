// Unit / integration tests for FFChan::DocumentService.
//
// The native (LibreOffice-free / Pandoc-free) conversion paths are exercised
// end-to-end with real files, then every produced artefact is re-opened through
// the matching reader (QImageReader / QJsonDocument / zip magic / %PDF magic or
// a second DocumentService conversion) so an "ok: true but empty output" bug
// cannot slip through.
//
// PDF rendering is environment dependent and is skipped with an explicit note
// when neither Qt6::Pdf nor pdftoppm is available.  External engines are never
// required: if LibreOffice/Pandoc are absent only the native paths run.
#include "core/ZipMini.h"
#include "services/DocumentService.h"
#include "support/ffchan_test.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QSignalSpy>
#include <QSizeF>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

using namespace FFChan;

namespace {

QString fixture(const QString &name) { return FFChanTest::fixturePath(name); }

QByteArray readFileBytes(const QString &path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return f.readAll();
}

QString readFileText(const QString &path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
  return QString::fromUtf8(f.readAll());
}

bool writeFileBytes(const QString &path, const QByteArray &bytes) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly)) return false;
  return f.write(bytes) == bytes.size();
}

bool looksLikeZip(const QString &path) {
  const QByteArray d = readFileBytes(path);
  return d.size() > 4 && d.startsWith(QByteArrayLiteral("PK\x03\x04"));
}

bool looksLikePdf(const QString &path) {
  const QByteArray d = readFileBytes(path);
  return d.startsWith(QByteArrayLiteral("%PDF"));
}

QImage readImageFile(const QString &path) {
  QImageReader reader(path);
  reader.setAutoTransform(false);
  return reader.read();
}

QString withoutLineBreaks(QString text) {
  text.remove(QLatin1Char('\n'));
  text.remove(QLatin1Char('\r'));
  return text;
}

QStringList listFiles(const QString &dirPath, const QString &pattern) {
  return QDir(dirPath).entryList(QStringList{pattern}, QDir::Files, QDir::Name);
}

void recordFailure(const QString &message) {
  QTest::qFail(qPrintable(message), __FILE__, __LINE__);
}

int uniqueCount(const QStringList &list) {
  QSet<QString> unique;
  for (const QString &item : list) unique.insert(item);
  return unique.size();
}

} // namespace

class TestDocumentService : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();

  // Engine + format introspection
  void engines_consistency();
  void formatLists_valid();
  void isImageTarget();
  void compatibleTargets_matrix_data();
  void compatibleTargets_matrix();
  void compatibleTargets_advertisesNativeTargets_data();
  void compatibleTargets_advertisesNativeTargets();
  void compatibleTargets_invariants();

  // Paths + preview
  void suggestOutputPath();
  void readTextPreview();
  void previewDocument_supportsRichFormats();
  void txtConversion_stripsFormatSyntax();

  // Native conversions
  void native_markdown();
  void native_html();
  void native_txt();
  void native_csv();
  void native_csvQuoting();
  void native_jsonYaml();
  void native_docxRoundTrip();
  void native_xlsxRoundTrip();

  // PDF pipeline
  void pdf_pipeline();
  void pdf_textExtractionKeepsWordsTogether();
  void pdf_renderUnavailable();

  // Failures
  void failure_paths();
};

void TestDocumentService::initTestCase() {
  QVERIFY2(QDir(FFChanTest::fixturesDir()).exists(),
           qPrintable(QStringLiteral("fixtures dir missing: %1").arg(FFChanTest::fixturesDir())));
  for (const QString &name : {"sample.md", "sample.html", "sample.csv", "sample.txt"}) {
    if (!FFChanTest::requireFixture(name))
      QSKIP(qPrintable(QStringLiteral("缺少 fixture: %1").arg(name)));
  }

  DocumentService svc;
  qInfo().noquote() << "DocumentService engines:"
                    << "LibreOffice=" << (svc.hasLibreOffice() ? svc.libreOfficePath() : "<none>")
                    << "Pandoc=" << (svc.hasPandoc() ? svc.pandocPath() : "<none>")
                    << "PDF render=" << svc.hasPdfRender();
}

void TestDocumentService::engines_consistency() {
  DocumentService svc;
  svc.detectEngines();
  QCOMPARE(svc.hasLibreOffice(), !svc.libreOfficePath().isEmpty());
  QCOMPARE(svc.hasPandoc(), !svc.pandocPath().isEmpty());
#ifdef FFCHAN_HAS_QT_PDF
  QVERIFY2(svc.hasPdfRender(), "编译时链接了 Qt6::Pdf，hasPdfRender() 应为 true");
#else
  QCOMPARE(svc.hasPdfRender(), !QStandardPaths::findExecutable(QStringLiteral("pdftoppm")).isEmpty());
#endif

  QSignalSpy spy(&svc, &DocumentService::enginesChanged);
  svc.detectEngines(); // identical result -> must not emit a spurious change
  QCOMPARE(spy.count(), 0);
  QCOMPARE(svc.hasLibreOffice(), !svc.libreOfficePath().isEmpty());
}

void TestDocumentService::formatLists_valid() {
  DocumentService svc;
  const QStringList targets = svc.allTargetFormats();
  QVERIFY(!targets.isEmpty());
  for (const QString &expected :
       QStringList{"pdf", "docx", "odt", "rtf", "pptx", "odp", "xlsx", "ods", "md", "html",
                   "txt", "epub", "rst", "tex", "org", "adoc", "csv", "tsv", "json", "yaml",
                   "xml", "png", "jpg", "webp"}) {
    QVERIFY2(targets.contains(expected),
             qPrintable(QStringLiteral("allTargetFormats() 缺少 %1").arg(expected)));
  }
  QCOMPARE(uniqueCount(targets), targets.size());

  const QStringList inputs = svc.supportedInputExtensions();
  QVERIFY(!inputs.isEmpty());
  for (const QString &expected :
       QStringList{"docx", "doc", "odt", "rtf", "pptx", "ppt", "odp", "xlsx", "xls", "ods",
                   "csv", "tsv", "pdf", "md", "markdown", "txt", "html", "htm", "epub", "rst",
                   "tex", "org", "adoc", "json", "yaml", "yml", "xml"}) {
    QVERIFY2(inputs.contains(expected),
             qPrintable(QStringLiteral("supportedInputExtensions() 缺少 %1").arg(expected)));
  }
  QCOMPARE(uniqueCount(inputs), inputs.size());
}

void TestDocumentService::isImageTarget() {
  DocumentService svc;
  QVERIFY(svc.isImageTarget(QStringLiteral("png")));
  QVERIFY(svc.isImageTarget(QStringLiteral("PNG")));
  QVERIFY(svc.isImageTarget(QStringLiteral("jpg")));
  QVERIFY(svc.isImageTarget(QStringLiteral("jpeg")));
  QVERIFY(svc.isImageTarget(QStringLiteral("webp")));
  QVERIFY(!svc.isImageTarget(QStringLiteral("gif")));
  QVERIFY(!svc.isImageTarget(QStringLiteral("pdf")));
  QVERIFY(!svc.isImageTarget(QString()));
}

void TestDocumentService::compatibleTargets_matrix_data() {
  QTest::addColumn<QString>("input");
  QTest::addColumn<QStringList>("present");
  QTest::addColumn<QStringList>("absent");

  QTest::newRow("empty") << ""
                         << QStringList{"pdf", "csv", "png", "docx", "epub"} << QStringList{};
  QTest::newRow("pptx")
      << "pptx"
      << QStringList{"pdf", "png", "jpg", "webp", "pptx", "odp", "html", "txt"}
      << QStringList{"md", "csv", "json"};
  QTest::newRow("xlsx")
      << "xlsx"
      << QStringList{"pdf", "png", "jpg", "webp", "xlsx", "ods", "csv", "tsv", "html", "json"}
      << QStringList{"docx", "pptx"};
  QTest::newRow("docx")
      << "docx"
      << QStringList{"pdf", "png", "jpg", "webp", "docx", "odt", "rtf", "html", "md", "txt",
                     "epub", "rst", "tex"}
      << QStringList{"csv", "json", "xlsx", "pptx"};
  QTest::newRow("csv")
      << "csv"
      << QStringList{"csv", "tsv", "json", "yaml", "md", "html", "pdf", "png", "jpg", "webp",
                     "txt", "xlsx", "ods"}
      << QStringList{"epub", "pptx"};
  QTest::newRow("json")
      << "json"
      << QStringList{"json", "yaml", "csv", "md", "html", "pdf", "png", "jpg", "webp", "txt"}
      << QStringList{"docx", "pptx", "xlsx"};
  QTest::newRow("md")
      << "md"
      << QStringList{"pdf", "png", "jpg", "webp", "html", "md", "txt", "docx", "odt", "rtf",
                     "epub", "rst", "tex", "org", "adoc"}
      << QStringList{"csv", "json", "xlsx"};
  QTest::newRow("pdf")
      << "pdf"
      << QStringList{"png", "jpg", "webp", "docx", "odt", "html", "txt"}
      << QStringList{"csv", "json", "xlsx"};
  QTest::newRow("markdown-word")
      << "markdown" << QStringList{"html", "docx", "pdf"} << QStringList{"csv", "xlsx"};
  QTest::newRow("uppercase")
      << "MD" << QStringList{"html", "pdf"} << QStringList{"csv"};
  QTest::newRow("path-with-dots")
      << "/tmp/folder.with.dots/report.md" << QStringList{"html", "pdf"}
      << QStringList{"csv", "xlsx"};
  QTest::newRow("unknown") << "foo"
                           << QStringList{"pdf", "csv", "docx"} << QStringList{};
}

void TestDocumentService::compatibleTargets_matrix() {
  QFETCH(QString, input);
  QFETCH(QStringList, present);
  QFETCH(QStringList, absent);

  DocumentService svc;
  const QStringList targets = svc.compatibleTargets(input);
  QVERIFY2(!targets.isEmpty(), qPrintable(QStringLiteral("compatibleTargets(%1) 为空").arg(input)));
  for (const QString &ext : present) {
    QVERIFY2(targets.contains(ext),
             qPrintable(QStringLiteral("compatibleTargets(%1) 缺少 %2").arg(input, ext)));
  }
  for (const QString &ext : absent) {
    QVERIFY2(!targets.contains(ext),
             qPrintable(QStringLiteral("compatibleTargets(%1) 不应包含 %2").arg(input, ext)));
  }
}

void TestDocumentService::compatibleTargets_advertisesNativeTargets_data() {
  QTest::addColumn<QString>("inputExt");
  QTest::addColumn<QString>("targetExt");
  // Every pair below has a native (engine-free) implementation inside
  // tryNativeConvert(), so the UI target matrix must expose it.
  QTest::newRow("xlsx->md") << "xlsx" << "md";
  QTest::newRow("xlsx->txt") << "xlsx" << "txt";
  QTest::newRow("xlsx->yaml") << "xlsx" << "yaml";
  QTest::newRow("csv->docx") << "csv" << "docx";
  QTest::newRow("pdf->md") << "pdf" << "md";
}

void TestDocumentService::compatibleTargets_advertisesNativeTargets() {
  QFETCH(QString, inputExt);
  QFETCH(QString, targetExt);
  DocumentService svc;
  const QStringList targets = svc.compatibleTargets(inputExt);
  QVERIFY2(targets.contains(targetExt),
           qPrintable(QStringLiteral(".%1 -> .%2 有原生实现，但 compatibleTargets() 未列出 %2")
                          .arg(inputExt, targetExt)));
}

void TestDocumentService::compatibleTargets_invariants() {
  DocumentService svc;
  const QStringList all = svc.allTargetFormats();
  QStringList inputs = svc.supportedInputExtensions();
  inputs << QStringLiteral("pdf") << QStringLiteral("markdown") << QStringLiteral("unknown-ext");
  for (const QString &input : inputs) {
    const QStringList targets = svc.compatibleTargets(input);
    QVERIFY2(!targets.isEmpty(),
             qPrintable(QStringLiteral("compatibleTargets(%1) 为空").arg(input)));
    QCOMPARE(uniqueCount(targets), targets.size());
    for (const QString &target : targets) {
      QVERIFY2(all.contains(target),
               qPrintable(QStringLiteral("compatibleTargets(%1) 返回了未定义的 %2")
                              .arg(input, target)));
    }
  }
}

void TestDocumentService::suggestOutputPath() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  DocumentService svc;

  const QString md = dir.filePath(QStringLiteral("report.md"));
  QCOMPARE(svc.suggestOutputPath(md, QStringLiteral("png")),
           dir.filePath(QStringLiteral("report_out.png")));
  QCOMPARE(svc.suggestOutputPath(md, QStringLiteral(".JPG")),
           dir.filePath(QStringLiteral("report_out.JPG")));
  QCOMPARE(svc.suggestOutputPath(dir.filePath(QStringLiteral("archive.tar.gz")),
                                 QStringLiteral("md")),
           dir.filePath(QStringLiteral("archive.tar_out.md")));
  QCOMPARE(svc.suggestOutputPath(dir.filePath(QStringLiteral("noext")), QStringLiteral("pdf")),
           dir.filePath(QStringLiteral("noext_out.pdf")));
  QCOMPARE(svc.suggestOutputPath(QString(), QStringLiteral("png")), QString());
}

void TestDocumentService::readTextPreview() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString mdPath = fixture("sample.md");
  const QString preview = svc.readTextPreview(mdPath, 10000);
  QVERIFY(preview.contains(QStringLiteral("FFChan Test Document")));
  QVERIFY2(preview.contains(QStringLiteral("中文段落测试")), "UTF-8 中文预览乱码");
  QVERIFY(preview.contains(QStringLiteral("Hello")));

  const QString truncated = svc.readTextPreview(mdPath, 10);
  QVERIFY(truncated.size() > 10);
  QVERIFY2(truncated.endsWith(QStringLiteral("... (已截断预览)")), "截断提示缺失");
  QVERIFY(truncated.startsWith(QStringLiteral("# FFChan T")));

  const QString csvPreview = svc.readTextPreview(fixture("sample.csv"), 1000);
  QVERIFY(csvPreview.contains(QStringLiteral("name,value")));
  QVERIFY(csvPreview.contains(QStringLiteral("FFChan")));

  QVERIFY(svc.readTextPreview(fixture("sample_h264.mp4"), 1000).isEmpty());
  QVERIFY(svc.readTextPreview(dir.filePath(QStringLiteral("missing-preview.md")), 1000).isEmpty());
}

void TestDocumentService::native_markdown() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString md = fixture("sample.md");

  auto convert = [&](const QString &outName, const QVariantMap &opts = {}) -> QString {
    const QString out = dir.filePath(outName);
    const QVariantMap res = svc.convertDocument(md, out, opts);
    if (!res.value("ok").toBool()) {
      recordFailure(QStringLiteral("%1 转换失败: %2").arg(outName, res.value("message").toString()));
      return out;
    }
    if (res.value("engine").toString() != QStringLiteral("Native"))
      recordFailure(QStringLiteral("%1 未使用原生引擎: %2").arg(outName, res.value("engine").toString()));
    if (QFileInfo(out).size() <= 0)
      recordFailure(QStringLiteral("%1 输出为空文件").arg(outName));
    return out;
  };

  const QString html = convert(QStringLiteral("md.html"));
  const QString htmlText = readFileText(html);
  QVERIFY(htmlText.contains(QStringLiteral("FFChan Test Document")));
  QVERIFY2(htmlText.contains(QStringLiteral("<h1")), "Markdown 标题未生成 <h1>");
  QVERIFY(htmlText.contains(QStringLiteral("中文段落测试")));

  const QString txt = convert(QStringLiteral("md.txt"));
  const QString txtText = readFileText(txt);
  QVERIFY(txtText.contains(QStringLiteral("Hello world")));
  QVERIFY(txtText.contains(QStringLiteral("item one")));
  QVERIFY(!txtText.contains(QStringLiteral("# FFChan")));

  const QString mdOut = convert(QStringLiteral("md.md"));
  const QString mdText = readFileText(mdOut);
  QVERIFY(mdText.contains(QStringLiteral("FFChan Test Document")));
  QVERIFY(mdText.contains(QStringLiteral("world")));

  const QString docx = convert(QStringLiteral("md.docx"));
  QVERIFY2(looksLikeZip(docx), "md -> docx 输出不是有效 ZIP/OOXML");
  const QString backTxt = dir.filePath(QStringLiteral("md_docx_back.txt"));
  const QVariantMap back = svc.convertDocument(docx, backTxt);
  QVERIFY2(back.value("ok").toBool(), qPrintable(back.value("message").toString()));
  const QString backText = readFileText(backTxt);
  QVERIFY(backText.contains(QStringLiteral("item one")));
  QVERIFY(backText.contains(QStringLiteral("FFChan Test Document")));
}

void TestDocumentService::native_html() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString html = fixture("sample.html");

  auto convert = [&](const QString &outName) -> QString {
    const QString out = dir.filePath(outName);
    const QVariantMap res = svc.convertDocument(html, out);
    if (!res.value("ok").toBool()) {
      recordFailure(QStringLiteral("%1 转换失败: %2").arg(outName, res.value("message").toString()));
      return out;
    }
    if (QFileInfo(out).size() <= 0)
      recordFailure(QStringLiteral("%1 输出为空文件").arg(outName));
    return out;
  };

  const QString txt = readFileText(convert(QStringLiteral("html.txt")));
  QVERIFY(txt.contains(QStringLiteral("Hello world")));
  QVERIFY(txt.contains(QStringLiteral("FFChan")));

  const QString md = readFileText(convert(QStringLiteral("html.md")));
  QVERIFY(md.contains(QStringLiteral("FFChan")));

  const QString htmlOut = readFileText(convert(QStringLiteral("html.html")));
  QVERIFY(htmlOut.contains(QStringLiteral("FFChan")));

  const QString docx = convert(QStringLiteral("html.docx"));
  QVERIFY(looksLikeZip(docx));
  const QString backTxt = dir.filePath(QStringLiteral("html_docx_back.txt"));
  const QVariantMap back = svc.convertDocument(docx, backTxt);
  QVERIFY(back.value("ok").toBool());
  QVERIFY(readFileText(backTxt).contains(QStringLiteral("Hello world")));
}

void TestDocumentService::native_txt() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString txt = fixture("sample.txt");

  auto convert = [&](const QString &outName, const QVariantMap &opts = {}) -> QString {
    const QString out = dir.filePath(outName);
    const QVariantMap res = svc.convertDocument(txt, out, opts);
    if (!res.value("ok").toBool()) {
      recordFailure(QStringLiteral("%1 转换失败: %2").arg(outName, res.value("message").toString()));
      return out;
    }
    if (QFileInfo(out).size() <= 0)
      recordFailure(QStringLiteral("%1 输出为空文件").arg(outName));
    return out;
  };

  const QString html = readFileText(convert(QStringLiteral("txt.html")));
  QVERIFY(html.contains(QStringLiteral("FFChan plain text fixture")));
  QVERIFY(html.contains(QStringLiteral("<p")));

  const QString md = readFileText(convert(QStringLiteral("txt.md")));
  QVERIFY(md.contains(QStringLiteral("FFChan plain text fixture")));

  const QString txtOut = readFileText(convert(QStringLiteral("txt.txt")));
  QVERIFY(txtOut.contains(QStringLiteral("Second line")));

  const QString pdf = convert(QStringLiteral("txt.pdf"));
  QVERIFY2(looksLikePdf(pdf), "txt -> pdf 输出不是有效 PDF");

  const QString docx = convert(QStringLiteral("txt.docx"));
  QVERIFY(looksLikeZip(docx));
}

void TestDocumentService::native_csv() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString csv = fixture("sample.csv");
  const QByteArray csvBytes = readFileBytes(csv);
  QCOMPARE(csvBytes, QByteArrayLiteral("name,value\nFFChan,1\nMedia,2\n"));

  auto convert = [&](const QString &outName, const QVariantMap &opts = {}) -> QString {
    const QString out = dir.filePath(outName);
    const QVariantMap res = svc.convertDocument(csv, out, opts);
    if (!res.value("ok").toBool()) {
      recordFailure(QStringLiteral("%1 转换失败: %2").arg(outName, res.value("message").toString()));
      return out;
    }
    if (QFileInfo(out).size() <= 0)
      recordFailure(QStringLiteral("%1 输出为空文件").arg(outName));
    return out;
  };

  // csv -> csv is a normalisation round-trip.
  const QString csvOut = convert(QStringLiteral("csv.csv"));
  QCOMPARE(readFileBytes(csvOut), csvBytes);

  const QString tsv = readFileText(convert(QStringLiteral("csv.tsv")));
  QCOMPARE(tsv, QStringLiteral("name\tvalue\nFFChan\t1\nMedia\t2\n"));

  const QString txt = readFileText(convert(QStringLiteral("csv.txt")));
  QVERIFY(txt.contains(QStringLiteral("FFChan")));

  const QString md = readFileText(convert(QStringLiteral("csv.md")));
  QVERIFY(md.contains(QStringLiteral("| name | value |")));
  QVERIFY(md.contains(QStringLiteral("| --- | --- |")));
  QVERIFY(md.contains(QStringLiteral("| FFChan | 1 |")));

  const QString html = readFileText(convert(QStringLiteral("csv.html")));
  QVERIFY(html.contains(QStringLiteral("<table>")));
  QVERIFY(html.contains(QStringLiteral("<th>name</th>")));
  QVERIFY(html.contains(QStringLiteral("<td>FFChan</td>")));

  const QString jsonOut = convert(QStringLiteral("csv.json"));
  const QJsonDocument jsonDoc = QJsonDocument::fromJson(readFileBytes(jsonOut));
  QVERIFY2(jsonDoc.isArray(), "csv -> json 输出不是 JSON 数组");
  const QJsonArray arr = jsonDoc.array();
  QCOMPARE(arr.size(), 2);
  QCOMPARE(arr.at(0).toObject().value("name").toString(), QStringLiteral("FFChan"));
  QCOMPARE(arr.at(0).toObject().value("value").toString(), QStringLiteral("1"));

  // json -> csv back again.
  const QString roundCsv = dir.filePath(QStringLiteral("csv_round.csv"));
  const QVariantMap roundRes = svc.convertDocument(jsonOut, roundCsv);
  QVERIFY2(roundRes.value("ok").toBool(), qPrintable(roundRes.value("message").toString()));
  QCOMPARE(readFileBytes(roundCsv), csvBytes);

  const QString yaml = readFileText(convert(QStringLiteral("csv.yaml")));
  QVERIFY(yaml.contains(QStringLiteral("FFChan")));
  const QString yamlBackJson = dir.filePath(QStringLiteral("csv_yaml_back.json"));
  QVERIFY(svc.convertDocument(dir.filePath(QStringLiteral("csv.yaml")), yamlBackJson)
              .value("ok")
              .toBool());
  QVERIFY(QJsonDocument::fromJson(readFileBytes(yamlBackJson)).isArray());

  const QString xlsx = convert(QStringLiteral("csv.xlsx"));
  QVERIFY2(looksLikeZip(xlsx), "csv -> xlsx 输出不是有效 OOXML");
  const QString xlsxCsv = dir.filePath(QStringLiteral("xlsx_back.csv"));
  const QVariantMap xlsxCsvRes = svc.convertDocument(xlsx, xlsxCsv);
  QVERIFY2(xlsxCsvRes.value("ok").toBool(), qPrintable(xlsxCsvRes.value("message").toString()));
  QCOMPARE(readFileBytes(xlsxCsv), csvBytes);

  const QString xlsxJson = dir.filePath(QStringLiteral("xlsx_back.json"));
  QVERIFY(svc.convertDocument(xlsx, xlsxJson).value("ok").toBool());
  const QJsonDocument xlsxJsonDoc = QJsonDocument::fromJson(readFileBytes(xlsxJson));
  QVERIFY(xlsxJsonDoc.isArray());
  QCOMPARE(xlsxJsonDoc.array().size(), 2);

  const QString xlsxMd = dir.filePath(QStringLiteral("xlsx_back.md"));
  QVERIFY(svc.convertDocument(xlsx, xlsxMd).value("ok").toBool());
  QVERIFY(readFileText(xlsxMd).contains(QStringLiteral("| FFChan | 1 |")));

  const QString xlsxHtml = dir.filePath(QStringLiteral("xlsx_back.html"));
  QVERIFY(svc.convertDocument(xlsx, xlsxHtml).value("ok").toBool());
  QVERIFY(readFileText(xlsxHtml).contains(QStringLiteral("<table>")));

  const QString docx = convert(QStringLiteral("csv.docx"));
  QVERIFY(looksLikeZip(docx));
  const QString docxTxt = dir.filePath(QStringLiteral("csv_docx_back.txt"));
  QVERIFY(svc.convertDocument(docx, docxTxt).value("ok").toBool());
  const QString docxText = readFileText(docxTxt);
  QVERIFY(docxText.contains(QStringLiteral("FFChan")));
  QVERIFY(docxText.contains(QStringLiteral("| name | value |")));

  const QString pdf = convert(QStringLiteral("csv.pdf"));
  QVERIFY(looksLikePdf(pdf));
}

void TestDocumentService::native_csvQuoting() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString csv = dir.filePath(QStringLiteral("quoted.csv"));
  const QByteArray input = QByteArrayLiteral("name,note\n\"Smith, John\",\"line1\nline2\"\n");
  QVERIFY(writeFileBytes(csv, input));

  const QString jsonOut = dir.filePath(QStringLiteral("quoted.json"));
  const QVariantMap res = svc.convertDocument(csv, jsonOut);
  QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("message").toString()));
  const QJsonDocument doc = QJsonDocument::fromJson(readFileBytes(jsonOut));
  QVERIFY(doc.isArray());
  QCOMPARE(doc.array().size(), 1);
  const QJsonObject obj = doc.array().at(0).toObject();
  QCOMPARE(obj.value("name").toString(), QStringLiteral("Smith, John"));
  QCOMPARE(obj.value("note").toString(), QStringLiteral("line1\nline2"));

  const QString csvOut = dir.filePath(QStringLiteral("quoted_round.csv"));
  const QVariantMap res2 = svc.convertDocument(csv, csvOut);
  QVERIFY2(res2.value("ok").toBool(), qPrintable(res2.value("message").toString()));
  QCOMPARE(readFileBytes(csvOut), input);
}

void TestDocumentService::native_jsonYaml() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString json = dir.filePath(QStringLiteral("data.json"));
  const QByteArray jsonBytes = QByteArrayLiteral(
      "[{\"name\":\"alpha\",\"value\":\"1\"},{\"name\":\"beta\",\"value\":\"2\"}]");
  QVERIFY(writeFileBytes(json, jsonBytes));

  auto convert = [&](const QString &in, const QString &outName) -> QString {
    const QString out = dir.filePath(outName);
    const QVariantMap res = svc.convertDocument(in, out);
    if (!res.value("ok").toBool()) {
      recordFailure(QStringLiteral("%1 -> %2 失败: %3")
                        .arg(QFileInfo(in).fileName(), outName, res.value("message").toString()));
      return out;
    }
    if (QFileInfo(out).size() <= 0)
      recordFailure(QStringLiteral("%1 输出为空文件").arg(outName));
    return out;
  };

  const QString jsonMd = readFileText(convert(json, QStringLiteral("json.md")));
  QVERIFY2(jsonMd.startsWith(QStringLiteral("```json")), "json -> md 未使用代码块");
  QVERIFY(jsonMd.contains(QStringLiteral("alpha")));

  const QString jsonHtml = readFileText(convert(json, QStringLiteral("json.html")));
  QVERIFY(jsonHtml.contains(QStringLiteral("<pre>")));
  QVERIFY(jsonHtml.contains(QStringLiteral("alpha")));

  const QString jsonTxt = readFileText(convert(json, QStringLiteral("json.txt")));
  QVERIFY(jsonTxt.contains(QStringLiteral("alpha")));

  const QString jsonCsv = readFileText(convert(json, QStringLiteral("json.csv")));
  QCOMPARE(jsonCsv, QStringLiteral("name,value\nalpha,1\nbeta,2\n"));

  const QString jsonPdf = convert(json, QStringLiteral("json.pdf"));
  QVERIFY(looksLikePdf(jsonPdf));

  const QString yamlOut = convert(json, QStringLiteral("json.yaml"));
  const QString yamlText = readFileText(yamlOut);
  QVERIFY(yamlText.contains(QStringLiteral("alpha")));
  const QString yamlBack = convert(yamlOut, QStringLiteral("yaml_back.json"));
  const QJsonDocument yamlBackDoc = QJsonDocument::fromJson(readFileBytes(yamlBack));
  QVERIFY(yamlBackDoc.isArray());
  QCOMPARE(yamlBackDoc.array().size(), 2);

  // YAML (array of maps) -> CSV / JSON.
  const QString yaml = dir.filePath(QStringLiteral("data.yaml"));
  QVERIFY(writeFileBytes(yaml, QByteArrayLiteral("- name: gamma\n  value: 3\n"
                                                 "- name: delta\n  value: 4\n")));
  const QString yamlCsv = readFileText(convert(yaml, QStringLiteral("yaml.csv")));
  QCOMPARE(yamlCsv, QStringLiteral("name,value\ngamma,3\ndelta,4\n"));

  // YAML mapping -> JSON keeps types.
  const QString mapYaml = dir.filePath(QStringLiteral("map.yaml"));
  QVERIFY(writeFileBytes(mapYaml, QByteArrayLiteral("name: epsilon\nvalue: 7\nnested:\n  flag: true\n")));
  const QString mapJson = convert(mapYaml, QStringLiteral("map.json"));
  const QJsonDocument mapDoc = QJsonDocument::fromJson(readFileBytes(mapJson));
  QVERIFY(mapDoc.isObject());
  QCOMPARE(mapDoc.object().value("name").toString(), QStringLiteral("epsilon"));
  QCOMPARE(mapDoc.object().value("value").toInt(), 7);
  QVERIFY(mapDoc.object().value("nested").toObject().value("flag").toBool());

  // Malformed JSON must fail cleanly with a message (never crash).
  const QString badJson = dir.filePath(QStringLiteral("bad.json"));
  QVERIFY(writeFileBytes(badJson, QByteArrayLiteral("{ not valid json ")));
  const QVariantMap badRes =
      svc.convertDocument(badJson, dir.filePath(QStringLiteral("bad.yaml")));
  QVERIFY(!badRes.value("ok").toBool());
  QVERIFY(!badRes.value("message").toString().isEmpty());
  if (!svc.hasLibreOffice()) {
    QVERIFY2(badRes.value("message").toString().contains(QStringLiteral("JSON")),
             qPrintable(badRes.value("message").toString()));
  }
}

void TestDocumentService::native_docxRoundTrip() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Minimal OOXML package written directly with ZipMini (independent of the
  // service's own docx writer).
  const QString docx = dir.filePath(QStringLiteral("zipmini.docx"));
  QMap<QString, QByteArray> entries;
  entries["word/document.xml"] = QByteArrayLiteral(
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
      "<w:body>"
      "<w:p><w:r><w:t>Hello from ZipMini</w:t></w:r></w:p>"
      "<w:p><w:r><w:t>Second paragraph</w:t></w:r></w:p>"
      "</w:body></w:document>");
  QVERIFY2(ZipMini::writeAllEntries(docx, entries), "ZipMini 生成最小 docx 失败");

  const QString txt = dir.filePath(QStringLiteral("zipmini.txt"));
  const QVariantMap res = svc.convertDocument(docx, txt);
  QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("message").toString()));
  const QString text = readFileText(txt);
  QVERIFY(text.contains(QStringLiteral("Hello from ZipMini")));
  QVERIFY(text.contains(QStringLiteral("Second paragraph")));

  const QString html = dir.filePath(QStringLiteral("zipmini.html"));
  QVERIFY(svc.convertDocument(docx, html).value("ok").toBool());
  QVERIFY(readFileText(html).contains(QStringLiteral("<p>Hello from ZipMini</p>")));

  // Service-generated docx round-trips through the native reader.
  const QString generated = dir.filePath(QStringLiteral("generated.docx"));
  QVERIFY(svc.convertDocument(fixture("sample.md"), generated).value("ok").toBool());
  const QString back = dir.filePath(QStringLiteral("generated_back.txt"));
  QVERIFY(svc.convertDocument(generated, back).value("ok").toBool());
  QVERIFY(readFileText(back).contains(QStringLiteral("FFChan Test Document")));

  // Corrupt docx: must fail (only when no external engine can rescue it).
  const QString corrupt = dir.filePath(QStringLiteral("corrupt.docx"));
  QVERIFY(writeFileBytes(corrupt, QByteArrayLiteral("not a zip at all")));
  const QVariantMap corruptRes =
      svc.convertDocument(corrupt, dir.filePath(QStringLiteral("corrupt.html")));
  if (!svc.hasLibreOffice() && !svc.hasPandoc()) {
    QVERIFY(!corruptRes.value("ok").toBool());
    QVERIFY(!corruptRes.value("message").toString().isEmpty());
  }
}

void TestDocumentService::native_xlsxRoundTrip() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString csv = fixture("sample.csv");
  const QString xlsx = dir.filePath(QStringLiteral("data.xlsx"));
  QVERIFY(svc.convertDocument(csv, xlsx).value("ok").toBool());
  QVERIFY(looksLikeZip(xlsx));

  // xlsx -> xlsx must stay a valid package.
  const QString xlsxAgain = dir.filePath(QStringLiteral("data_again.xlsx"));
  QVERIFY(svc.convertDocument(xlsx, xlsxAgain).value("ok").toBool());
  QVERIFY(looksLikeZip(xlsxAgain));

  const QString back = dir.filePath(QStringLiteral("data_back.csv"));
  QVERIFY(svc.convertDocument(xlsxAgain, back).value("ok").toBool());
  QCOMPARE(readFileBytes(back), readFileBytes(csv));
}

void TestDocumentService::pdf_pipeline() {
  DocumentService svc;
  if (!svc.hasPdfRender())
    QSKIP("环境既无 Qt6::Pdf 也无 pdftoppm，PDF 渲染/导图路径不可测");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // A multi-page native PDF built from plain text.
  const QString txt = dir.filePath(QStringLiteral("long.txt"));
  QByteArray lines;
  for (int i = 0; i < 320; ++i)
    lines += QStringLiteral("Line %1 FFChan PDF regression text\n").arg(i).toUtf8();
  QVERIFY(writeFileBytes(txt, lines));
  const QString pdf = dir.filePath(QStringLiteral("long.pdf"));
  const QVariantMap pdfRes = svc.convertDocument(txt, pdf);
  QVERIFY2(pdfRes.value("ok").toBool(), qPrintable(pdfRes.value("message").toString()));
  QVERIFY(looksLikePdf(pdf));

#ifdef FFCHAN_HAS_QT_PDF
  QPdfDocument pdfDoc;
  QVERIFY(pdfDoc.load(pdf) == QPdfDocument::Error::None);
  const int pageCount = pdfDoc.pageCount();
  QVERIFY2(pageCount >= 2, "长文本生成的 PDF 应至少有 2 页");
  QList<QSize> expectedPages;
  int expectedLongWidth = 0;
  int expectedLongHeight = 0;
  for (int i = 0; i < pageCount; ++i) {
    const QSizeF pt = pdfDoc.pagePointSize(i);
    const QSize px(qMax(1, qRound(pt.width())), qMax(1, qRound(pt.height())));
    expectedPages << px;
    expectedLongWidth = qMax(expectedLongWidth, px.width());
    expectedLongHeight += px.height();
  }
  expectedLongHeight += 16 * (pageCount - 1);
#endif

  // --- PDF -> per-page images --------------------------------------------
  const QString pageOut = dir.filePath(QStringLiteral("pages.png"));
  const QVariantMap pageRes =
      svc.convertDocument(pdf, pageOut, QVariantMap{{"dpi", 72}, {"stitchLongImage", false}});
  QVERIFY2(pageRes.value("ok").toBool(), qPrintable(pageRes.value("message").toString()));
  QCOMPARE(pageRes.value("engine").toString(), QStringLiteral("PDF Render"));
  QCOMPARE(pageRes.value("message").toString(), QStringLiteral("已按页导出为图片"));
  const QStringList pageFiles = listFiles(dir.path(), QStringLiteral("pages_p*.png"));
  QVERIFY2(pageFiles.size() >= 2, "按页导出没有产生多个文件");
#ifdef FFCHAN_HAS_QT_PDF
  QCOMPARE(pageFiles.size(), pageCount);
  for (int i = 0; i < pageFiles.size(); ++i) {
    const QImage img = readImageFile(dir.filePath(pageFiles.at(i)));
    QVERIFY2(!img.isNull(), qPrintable(QStringLiteral("PDF 第 %1 页图片无法读取").arg(i + 1)));
    QCOMPARE(img.size(), expectedPages.at(i));
  }
#endif

  // --- PDF -> stitched long image ---------------------------------------
  const QString longOut = dir.filePath(QStringLiteral("long.png"));
  const QVariantMap longRes =
      svc.convertDocument(pdf, longOut, QVariantMap{{"dpi", 72}, {"stitchLongImage", true}});
  QVERIFY2(longRes.value("ok").toBool(), qPrintable(longRes.value("message").toString()));
  QCOMPARE(longRes.value("message").toString(), QStringLiteral("已导出为长图"));
  const QImage stitched = readImageFile(longOut);
  QVERIFY(!stitched.isNull());
#ifdef FFCHAN_HAS_QT_PDF
  QCOMPARE(stitched.size(), QSize(expectedLongWidth, expectedLongHeight));
#endif

  // --- PDF -> JPG stitched ----------------------------------------------
  const QString jpgOut = dir.filePath(QStringLiteral("long.jpg"));
  const QVariantMap jpgRes =
      svc.convertDocument(pdf, jpgOut, QVariantMap{{"dpi", 72}, {"stitchLongImage", true}});
  QVERIFY2(jpgRes.value("ok").toBool(), qPrintable(jpgRes.value("message").toString()));
  const QImage jpgImg = readImageFile(jpgOut);
  QVERIFY(!jpgImg.isNull());
#ifdef FFCHAN_HAS_QT_PDF
  QCOMPARE(jpgImg.size(), stitched.size());
#endif

  // --- Document -> image (non-PDF input goes through a temp PDF) ----------
  const QString mdPng = dir.filePath(QStringLiteral("from_md.png"));
  const QVariantMap mdRes =
      svc.convertDocument(fixture("sample.md"), mdPng, QVariantMap{{"dpi", 72}});
  QVERIFY2(mdRes.value("ok").toBool(), qPrintable(mdRes.value("message").toString()));
  QVERIFY2(mdRes.value("engine").toString().contains(QStringLiteral("Render")),
           qPrintable(mdRes.value("engine").toString()));
  QVERIFY(!readImageFile(mdPng).isNull());

#ifdef FFCHAN_HAS_QT_PDF
  // --- PDF text extraction (Qt6::Pdf native path) ------------------------
  const QString pdfTxt = dir.filePath(QStringLiteral("pdf.txt"));
  const QVariantMap pdfTxtRes = svc.convertDocument(pdf, pdfTxt);
  QVERIFY2(pdfTxtRes.value("ok").toBool(), qPrintable(pdfTxtRes.value("message").toString()));
  const QString pdfTxtRaw = readFileText(pdfTxt);
  QVERIFY(!pdfTxtRaw.isEmpty());
  // Word-content check is done on newline-stripped text: the dedicated test
  // below records the per-glyph line-break defect separately.
  QVERIFY2(withoutLineBreaks(pdfTxtRaw).contains(QStringLiteral("FFChan")),
           qPrintable(QStringLiteral("PDF 文本提取结果不含原文内容: %1")
                          .arg(pdfTxtRaw.left(160))));

  const QString pdfMd = dir.filePath(QStringLiteral("pdf.md"));
  QVERIFY(svc.convertDocument(pdf, pdfMd).value("ok").toBool());
  QVERIFY(withoutLineBreaks(readFileText(pdfMd)).contains(QStringLiteral("FFChan")));

  const QString pdfHtml = dir.filePath(QStringLiteral("pdf.html"));
  QVERIFY(svc.convertDocument(pdf, pdfHtml).value("ok").toBool());
  const QString pdfHtmlText = readFileText(pdfHtml);
  QVERIFY(pdfHtmlText.contains(QStringLiteral("<pre>")));
  QVERIFY(withoutLineBreaks(pdfHtmlText).contains(QStringLiteral("FFChan")));

  const QString pdfDocx = dir.filePath(QStringLiteral("pdf.docx"));
  QVERIFY(svc.convertDocument(pdf, pdfDocx).value("ok").toBool());
  QVERIFY(looksLikeZip(pdfDocx));
  const QString pdfDocxTxt = dir.filePath(QStringLiteral("pdf_docx_back.txt"));
  QVERIFY(svc.convertDocument(pdfDocx, pdfDocxTxt).value("ok").toBool());
  QVERIFY(withoutLineBreaks(readFileText(pdfDocxTxt)).contains(QStringLiteral("FFChan")));
#endif
}

void TestDocumentService::pdf_textExtractionKeepsWordsTogether() {
#ifdef FFCHAN_HAS_QT_PDF
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Multi-page is the interesting case: QPdfWriter's multi-page font subsetting
  // makes QPdfDocument::getAllText() emit one glyph per line.
  const QString txt = dir.filePath(QStringLiteral("extract.txt"));
  QByteArray textBytes;
  for (int i = 0; i < 120; ++i)
    textBytes += QStringLiteral("Line %1 FFChan extraction probe text\n").arg(i).toUtf8();
  QVERIFY(writeFileBytes(txt, textBytes));
  const QString pdf = dir.filePath(QStringLiteral("extract.pdf"));
  QVERIFY(svc.convertDocument(txt, pdf).value("ok").toBool());
  QPdfDocument sourcePdf;
  QVERIFY(sourcePdf.load(pdf) == QPdfDocument::Error::None);
  QVERIFY2(sourcePdf.pageCount() >= 2, "用于提取测试的 PDF 应为多页");

  const QString out = dir.filePath(QStringLiteral("extract_out.txt"));
  const QVariantMap res = svc.convertDocument(pdf, out);
  QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("message").toString()));
  const QString raw = readFileText(out);
  QVERIFY(!raw.isEmpty());

  const QStringList lines = raw.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  int singleCharLines = 0;
  for (const QString &line : lines) {
    if (line.trimmed().size() <= 1) ++singleCharLines;
  }
  QVERIFY2(singleCharLines * 2 < lines.size(),
           qPrintable(QStringLiteral("pdf -> txt 提取结果被拆成逐字符行：%1 行中有 %2 行只含单个字符"
                                     "（开头=%3）")
                          .arg(lines.size())
                          .arg(singleCharLines)
                          .arg(QString(raw.left(120)).replace(QLatin1Char('\n'),
                                                             QStringLiteral("\\n")))));
  QVERIFY2(raw.left(1000).contains(QStringLiteral("FFChan")),
           qPrintable(QStringLiteral("pdf -> txt 首页内容被拆散: %1")
                          .arg(QString(raw.left(160)).replace(QLatin1Char('\n'),
                                                             QStringLiteral("\\n")))));
#else
  QSKIP("未链接 Qt6::Pdf，PDF 文本提取不可测");
#endif
}

void TestDocumentService::pdf_renderUnavailable() {
  DocumentService svc;
  if (svc.hasPdfRender())
    QSKIP("环境支持 PDF 渲染，跳过“不可用”分支");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString txt = dir.filePath(QStringLiteral("plain.txt"));
  QVERIFY(writeFileBytes(txt, QByteArrayLiteral("hello pdf render fallback\n")));
  const QString pdf = dir.filePath(QStringLiteral("plain.pdf"));
  QVERIFY(svc.convertDocument(txt, pdf).value("ok").toBool());

  const QString png = dir.filePath(QStringLiteral("plain.png"));
  const QVariantMap res = svc.convertDocument(pdf, png);
  QVERIFY(!res.value("ok").toBool());
  QVERIFY(!res.value("message").toString().isEmpty());
  QVERIFY(!QFileInfo::exists(png));
}

void TestDocumentService::failure_paths() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Missing input.
  {
    const QVariantMap res = svc.convertDocument(
        dir.filePath(QStringLiteral("missing.md")), dir.filePath(QStringLiteral("out.html")));
    QVERIFY(!res.value("ok").toBool());
    QCOMPARE(res.value("message").toString(), QStringLiteral("输入文档不存在"));
  }

  // Empty input / output.
  {
    const QVariantMap res = svc.convertDocument(QString(), dir.filePath(QStringLiteral("out.html")));
    QVERIFY(!res.value("ok").toBool());
    QVERIFY(!res.value("message").toString().isEmpty());
  }
  {
    const QVariantMap res = svc.convertDocument(fixture("sample.md"), QString());
    QVERIFY(!res.value("ok").toBool());
    QCOMPARE(res.value("message").toString(), QStringLiteral("输出路径不能为空"));
  }

  // Unsupported target extension.
  {
    const QVariantMap res = svc.convertDocument(fixture("sample.md"),
                                                dir.filePath(QStringLiteral("out.xyz")));
    QVERIFY(!res.value("ok").toBool());
    QVERIFY(!res.value("message").toString().isEmpty());
  }

  // Unsupported input/target pair that no native path handles.
  {
    const QVariantMap res = svc.convertDocument(fixture("sample.md"),
                                                dir.filePath(QStringLiteral("out.csv")));
    if (!svc.hasLibreOffice() && !svc.hasPandoc()) {
      QVERIFY(!res.value("ok").toBool());
      QVERIFY(!res.value("message").toString().isEmpty());
    }
  }

  // Output directory does not exist -> the write must fail cleanly.
  // (txt/html would be rescued by Pandoc, which auto-creates directories, so
  // use a purely native pair here.)
  if (!svc.hasLibreOffice()) {
    const QString out = dir.filePath(QStringLiteral("missing-dir/out.md"));
    const QVariantMap res = svc.convertDocument(fixture("sample.csv"), out);
    QVERIFY(!res.value("ok").toBool());
    QVERIFY(!res.value("message").toString().isEmpty());
    QVERIFY(!QFileInfo::exists(out));
  }

  // Missing input for an image target also reports a clean failure.
  {
    const QVariantMap res = svc.convertDocument(
        dir.filePath(QStringLiteral("missing.csv")), dir.filePath(QStringLiteral("out.png")),
        QVariantMap{{"dpi", 72}});
    QVERIFY(!res.value("ok").toBool());
    QVERIFY(!res.value("message").toString().isEmpty());
  }

  // Existing output is replaced, not appended.
  {
    const QString out = dir.filePath(QStringLiteral("out.html"));
    QVERIFY(svc.convertDocument(fixture("sample.txt"), out).value("ok").toBool());
    const qint64 firstSize = QFileInfo(out).size();
    QVERIFY(firstSize > 0);
    QVERIFY(svc.convertDocument(fixture("sample.txt"), out).value("ok").toBool());
    QCOMPARE(QFileInfo(out).size(), firstSize);
  }
}

void TestDocumentService::txtConversion_stripsFormatSyntax() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto convertToTxt = [&](const QString &name, const QByteArray &content) -> QString {
    const QString inPath = dir.filePath(name);
    const QString outPath = dir.filePath(name + QStringLiteral(".txt"));
    if (!writeFileBytes(inPath, content)) {
      QTest::qFail(qPrintable(QStringLiteral("无法写入测试文件: ") + name), __FILE__, __LINE__);
      return {};
    }
    const QVariantMap res = svc.convertDocument(inPath, outPath);
    if (!res.value("ok").toBool()) {
      QTest::qFail(qPrintable(name + ": " + res.value("message").toString()), __FILE__, __LINE__);
      return {};
    }
    return readFileText(outPath);
  };

  // Markdown: frontmatter, headings, bold, links, inline HTML, and embedded LaTeX math
  const QString mdTxt = convertToTxt(
      QStringLiteral("doc.md"),
      QByteArrayLiteral("---\ntitle: Demo\n---\n# Heading\nHello **bold** and [link](https://example.com) <span>tag</span>\nFormula: $E = mc^2$ and $$\\frac{a}{b} + \\sqrt{x}$$ and \\(\\alpha \\to \\beta\\)\nPrice: \\$100\n"));
  QVERIFY(mdTxt.contains(QStringLiteral("Heading")));
  QVERIFY(mdTxt.contains(QStringLiteral("bold")));
  QVERIFY(mdTxt.contains(QStringLiteral("E = mc^2")));
  QVERIFY(mdTxt.contains(QStringLiteral("(a)/(b) + sqrt(x)")));
  QVERIFY(mdTxt.contains(QStringLiteral("$100")));
  QVERIFY(!mdTxt.contains(QStringLiteral("**")));
  QVERIFY(!mdTxt.contains(QStringLiteral("title: Demo")));
  QVERIFY(!mdTxt.contains(QStringLiteral("<span>")));
  QVERIFY(!mdTxt.contains(QStringLiteral("\\frac")));
  QVERIFY(!mdTxt.contains(QStringLiteral("$$")));

  // XML / JSON / YAML keep their structured format when exported to txt
  const QString xmlTxt = convertToTxt(
      QStringLiteral("doc.xml"),
      QByteArrayLiteral("<?xml version=\"1.0\"?><root><item id=\"1\">Alpha</item></root>"));
  QVERIFY(xmlTxt.contains(QStringLiteral("<item id=\"1\">Alpha</item>")));

  // RTF: control words & fonttbl stripped
  const QString rtfTxt = convertToTxt(
      QStringLiteral("doc.rtf"),
      QByteArrayLiteral("{\\rtf1\\ansi{\\fonttbl{\\f0 Arial;}}Hello \\b World\\b0\\par Second line}"));
  QVERIFY(rtfTxt.contains(QStringLiteral("Hello World")));
  QVERIFY(rtfTxt.contains(QStringLiteral("Second line")));
  QVERIFY(!rtfTxt.contains(QStringLiteral("\\rtf1")));
  QVERIFY(!rtfTxt.contains(QStringLiteral("Arial")));

  // LaTeX: commands and comments stripped
  const QString texTxt = convertToTxt(
      QStringLiteral("doc.tex"),
      QByteArrayLiteral("\\documentclass{article}\n\\begin{document}\n% hidden comment\n\\section{Intro}\nHello \\textbf{LaTeX}.\n\\end{document}\n"));
  QVERIFY(texTxt.contains(QStringLiteral("Intro")));
  QVERIFY(texTxt.contains(QStringLiteral("Hello LaTeX.")));
  QVERIFY(!texTxt.contains(QStringLiteral("\\textbf")));
  QVERIFY(!texTxt.contains(QStringLiteral("hidden comment")));

  // Org / AsciiDoc / reStructuredText
  const QString orgTxt = convertToTxt(
      QStringLiteral("doc.org"),
      QByteArrayLiteral("#+TITLE: OrgDoc\n* Section\nVisit [[https://example.com][FFChan]] *now*.\n"));
  QVERIFY(orgTxt.contains(QStringLiteral("Section")));
  QVERIFY(orgTxt.contains(QStringLiteral("FFChan")));
  QVERIFY(!orgTxt.contains(QStringLiteral("#+TITLE")));
  QVERIFY(!orgTxt.contains(QStringLiteral("[[")));

  const QString adocTxt = convertToTxt(
      QStringLiteral("doc.adoc"),
      QByteArrayLiteral("// comment\n:author: Demo\n== Title\nHello *AsciiDoc*.\n"));
  QVERIFY(adocTxt.contains(QStringLiteral("Title")));
  QVERIFY(adocTxt.contains(QStringLiteral("AsciiDoc")));
  QVERIFY(!adocTxt.contains(QStringLiteral("==")));
  QVERIFY(!adocTxt.contains(QStringLiteral(":author:")));

  const QString rstTxt = convertToTxt(
      QStringLiteral("doc.rst"),
      QByteArrayLiteral("Heading\n=======\nHello **reST** and ``code``.\n"));
  QVERIFY(rstTxt.contains(QStringLiteral("Heading")));
  QVERIFY(rstTxt.contains(QStringLiteral("reST")));
  QVERIFY(!rstTxt.contains(QStringLiteral("=======")));
  QVERIFY(!rstTxt.contains(QStringLiteral("``")));

  // JSON keeps structured formatting
  const QString jsonTxt = convertToTxt(
      QStringLiteral("doc.json"),
      QByteArrayLiteral("{\"name\":\"FFChan\",\"version\":2}"));
  QVERIFY(jsonTxt.contains(QStringLiteral("\"name\": \"FFChan\"")));
  QVERIFY(jsonTxt.contains(QLatin1Char('{')));

  // EPUB -> txt extracts clean plain text & previewDocument renders richtext
  const QString epubPath = dir.filePath(QStringLiteral("book.epub"));
  QMap<QString, QByteArray> epubFiles;
  epubFiles["mimetype"] = "application/epub+zip";
  epubFiles["META-INF/container.xml"] =
      "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
      "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>";
  epubFiles["OEBPS/content.opf"] =
      "<?xml version=\"1.0\"?><package><manifest><item id=\"ch1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
      "<spine><itemref idref=\"ch1\"/></spine></package>";
  epubFiles["OEBPS/ch1.xhtml"] =
      "<?xml version=\"1.0\"?><html><body><h1>Chapter One</h1><p>Hello <b>EPUB</b> world.</p></body></html>";
  QVERIFY(ZipMini::writeAllEntries(epubPath, epubFiles));

  const QString epubTxtPath = dir.filePath(QStringLiteral("book.txt"));
  QVERIFY(svc.convertDocument(epubPath, epubTxtPath).value("ok").toBool());
  const QString epubTxt = readFileText(epubTxtPath);
  QVERIFY(epubTxt.contains(QStringLiteral("Chapter One")));
  QVERIFY(epubTxt.contains(QStringLiteral("Hello EPUB world.")));
  QVERIFY(!epubTxt.contains(QStringLiteral("<h1>")));

  const QVariantMap epubPrev = svc.previewDocument(epubPath);
  QCOMPARE(epubPrev.value("mode").toString(), QStringLiteral("richtext"));
  QVERIFY(epubPrev.value("text").toString().contains(QStringLiteral("Chapter One")));
}

void TestDocumentService::previewDocument_supportsRichFormats() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Markdown
  const QVariantMap mdPrev = svc.previewDocument(fixture("sample.md"));
  QCOMPARE(mdPrev.value("mode").toString(), QStringLiteral("markdown"));
  QVERIFY(!mdPrev.value("text").toString().isEmpty());

  // HTML -> richtext
  const QVariantMap htmlPrev = svc.previewDocument(fixture("sample.html"));
  QCOMPARE(htmlPrev.value("mode").toString(), QStringLiteral("richtext"));
  QVERIFY(!htmlPrev.value("text").toString().isEmpty());

  // CSV -> markdown table
  const QVariantMap csvPrev = svc.previewDocument(fixture("sample.csv"));
  QCOMPARE(csvPrev.value("mode").toString(), QStringLiteral("markdown"));
  QVERIFY(csvPrev.value("text").toString().contains(QStringLiteral("| ---")));

  // DOCX -> richtext
  const QString docx = dir.filePath(QStringLiteral("prev.docx"));
  QVERIFY(svc.convertDocument(fixture("sample.md"), docx).value("ok").toBool());
  const QVariantMap docxPrev = svc.previewDocument(docx);
  QCOMPARE(docxPrev.value("mode").toString(), QStringLiteral("richtext"));
  QVERIFY(!docxPrev.value("text").toString().isEmpty());

  // XLSX -> markdown table
  const QString xlsx = dir.filePath(QStringLiteral("prev.xlsx"));
  QVERIFY(svc.convertDocument(fixture("sample.csv"), xlsx).value("ok").toBool());
  const QVariantMap xlsxPrev = svc.previewDocument(xlsx);
  QCOMPARE(xlsxPrev.value("mode").toString(), QStringLiteral("markdown"));
  QVERIFY(xlsxPrev.value("text").toString().contains(QStringLiteral("| ---")));

  // PDF -> rendered image (with Qt6::Pdf) or plain text
  const QString pdf = dir.filePath(QStringLiteral("prev.pdf"));
  QVERIFY(svc.convertDocument(fixture("sample.md"), pdf).value("ok").toBool());
  const QVariantMap pdfPrev = svc.previewDocument(pdf, 0);
#ifdef FFCHAN_HAS_QT_PDF
  QCOMPARE(pdfPrev.value("mode").toString(), QStringLiteral("image"));
  QVERIFY(pdfPrev.value("pageCount").toInt() >= 1);
  QVERIFY(pdfPrev.value("imageUrl").toString().startsWith(QStringLiteral("file://")));
#else
  QVERIFY(pdfPrev.value("mode").toString() != QStringLiteral("none"));
#endif
}

QTEST_MAIN(TestDocumentService)
#include "tst_document_service.moc"
