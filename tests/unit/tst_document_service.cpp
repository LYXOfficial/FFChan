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
#include "core/ToolOutputCleanup.h"
#include "core/ZipMini.h"
#include "services/DocumentService.h"
#include "support/ffchan_test.h"

#include <QDir>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QElapsedTimer>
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
#include <QUrl>
#include <QtTest>
#include <memory>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

using namespace FFChan;

namespace {

QString fixture(const QString &name) { return FFChanTest::fixturePath(name); }

QByteArray readFileBytes(const QString &path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly))
    return {};
  return f.readAll();
}

QString readFileText(const QString &path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
    return {};
  return QString::fromUtf8(f.readAll());
}

bool writeFileBytes(const QString &path, const QByteArray &bytes) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly))
    return false;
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

void recordFailure(const QString &message) { QTest::qFail(qPrintable(message), __FILE__, __LINE__); }

int uniqueCount(const QStringList &list) {
  QSet<QString> unique;
  for (const QString &item : list)
    unique.insert(item);
  return unique.size();
}

QString shellQuoteForTest(const QString &value) {
  QString out = value;
  out.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
  return QLatin1Char('\'') + out + QLatin1Char('\'');
}

// Minimal OOXML word-processing package (only the parts the native reader needs).
QMap<QString, QByteArray> minimalDocxPackage(const QByteArray &documentXml,
                                             const QMap<QString, QByteArray> &extra = {}) {
  QMap<QString, QByteArray> files;
  files.insert(
      QStringLiteral("[Content_Types].xml"),
      QByteArrayLiteral(
          "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
          "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
          "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
          "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
          "<Default Extension=\"png\" ContentType=\"image/png\"/>"
          "<Override PartName=\"/word/document.xml\" "
          "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
          "</Types>"));
  files.insert(
      QStringLiteral("_rels/.rels"),
      QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                        "<Relationship Id=\"rId1\" "
                        "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
                        "Target=\"word/document.xml\"/>"
                        "</Relationships>"));
  files.insert(QStringLiteral("word/document.xml"), documentXml);
  for (auto it = extra.cbegin(); it != extra.cend(); ++it)
    files.insert(it.key(), it.value());
  return files;
}

// Restores the persisted engine priority on scope exit so one test cannot leak into the next.
class EnginePriorityGuard {
public:
  EnginePriorityGuard(DocumentService &svc, const QString &priority) : m_svc(svc) { m_svc.setEnginePriority(priority); }
  ~EnginePriorityGuard() { m_svc.setEnginePriority(QStringLiteral("auto")); }
  EnginePriorityGuard(const EnginePriorityGuard &) = delete;
  EnginePriorityGuard &operator=(const EnginePriorityGuard &) = delete;

private:
  DocumentService &m_svc;
};

void collectFilesRecursive(const QString &dirPath, QStringList &out) {
  const QDir dir(dirPath);
  const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QFileInfo &fi : entries) {
    if (fi.isDir())
      collectFilesRecursive(fi.absoluteFilePath(), out);
    else
      out << fi.absoluteFilePath();
  }
}


// Minimal single-page OFD package (GB/T 33190): the Content.xml body is provided by the caller.
QMap<QString, QByteArray> minimalOfdPackage(const QString &contentBody,
                                            const QMap<QString, QByteArray> &extra = {}) {
  QMap<QString, QByteArray> files;
  files.insert(QStringLiteral("OFD.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:OFD xmlns:ofd=\"http://www.ofdspec.org/2016\" Version=\"1.0\" DocType=\"OFD\">"
                              "<ofd:DocBody><ofd:DocInfo><ofd:DocID>TEST0001</ofd:DocID>"
                              "<ofd:Creator>FFChan tests</ofd:Creator></ofd:DocInfo>"
                              "<ofd:DocRoot>Doc_0/Document.xml</ofd:DocRoot></ofd:DocBody></ofd:OFD>")
                   .toUtf8());
  files.insert(QStringLiteral("Doc_0/Document.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:Document xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                              "<ofd:CommonData><ofd:MaxUnitID>100</ofd:MaxUnitID>"
                              "<ofd:PageArea><ofd:PhysicalBox>0 0 210 297</ofd:PhysicalBox></ofd:PageArea>"
                              "</ofd:CommonData><ofd:Pages>"
                              "<ofd:Page ID=\"1\" BaseLoc=\"Pages/Page_0/Content.xml\"/>"
                              "</ofd:Pages></ofd:Document>")
                   .toUtf8());
  files.insert(QStringLiteral("Doc_0/Pages/Page_0/Content.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:Page xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                              "<ofd:Area><ofd:PhysicalBox>0 0 210 297</ofd:PhysicalBox></ofd:Area>"
                              "<ofd:Content><ofd:Layer>%1</ofd:Layer></ofd:Content></ofd:Page>")
                   .arg(contentBody)
                   .toUtf8());
  for (auto it = extra.cbegin(); it != extra.cend(); ++it)
    files.insert(it.key(), it.value());
  return files;
}

QString ofdTextObject(int id, double x, double y, const QString &text) {
  return QStringLiteral("<ofd:TextObject ID=\"%1\" Boundary=\"%2 %3 100 8\" Font=\"3\" Size=\"4\">"
                        "<ofd:TextCode X=\"%2\" Y=\"%3\">%4</ofd:TextCode></ofd:TextObject>")
      .arg(id)
      .arg(x)
      .arg(y)
      .arg(text);
}

// OFD files in the wild use both absolute TextCode coordinates and coordinates
// relative to the TextObject boundary; this helper builds the relative form.
QString ofdRelativeTextObject(int id, double x, double y, const QString &text) {
  return QStringLiteral("<ofd:TextObject ID=\"%1\" Boundary=\"%2 %3 100 8\" Font=\"3\" Size=\"4\">"
                        "<ofd:TextCode X=\"0\" Y=\"4\">%4</ofd:TextCode></ofd:TextObject>")
      .arg(id)
      .arg(x)
      .arg(y)
      .arg(text);
}

// Writes an A4 PDF that either contains a real text layer or a single full-page image.
void writePdfForProbe(const QString &path, bool withText) {
  QPdfWriter writer(path);
  writer.setPageSize(QPageSize(QPageSize::A4));
  writer.setResolution(72);
  QPainter painter(&writer);
  if (withText) {
    painter.drawText(120, 200, QStringLiteral("FFChan PDF 文本层 2026"));
  } else {
    QImage scan(writer.width(), writer.height(), QImage::Format_RGB32);
    scan.fill(QColor(230, 230, 230));
    painter.drawImage(0, 0, scan);
  }
  painter.end();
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
  void pdfInputDefaultsToPng();
  void missingEngineFor_contextual();
  void inspectInstallOptions_exposesOfficeFields();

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
  void pdf_scannedFailsFastBeforeOffice();
  void pdf_textLayerStillConverts();

  // OFD (GB/T 33190) native reader, renderer, writer + PowerShell CLIXML cleanup
  void ofd_nativeTextConversion();
  void ofd_previewReadsText();
  void ofd_rejectsImageOnlyAndEncrypted();
  void ofd_renderPdfAndImagesWithTemplatesAndSeals();
  void ofd_roundTripFromTextAndPdf();
  void toolOutput_cleansPowerShellClixml();

  // Failures
  void failure_paths();

  // Round-3 hardening regressions (docs review D3/D6/D10/D12/D13/D14/D5 etc.)
  void xlsx_columnBoundsAreSaturated();
  void xlsx_multiSheetPreserved();
  void docx_prefixedAttributes();
  void rtf_gbkCodepage();
  void markdownToText_keepsCodeVerbatim();
  void atomicOutput_preservesTargetAndReportsWriteFailure();
  void malformedDocxXmlRejected();
  void epubHtmlIsSanitized();
  void pandocLandsMedia();
  void libreOfficeUsesIsolatedProfile();
  void outputEqualsInputRejected();
  void missingEngineFor_pdfFidelityHint();
  void pdfPreviewUsesSessionTempDir();
  void pdfPageIndexNamingOptions();

private:
  std::unique_ptr<QTemporaryDir> m_configDir;
};

void TestDocumentService::initTestCase() {
  // Engine-priority/path tests persist YAML settings; never touch the developer's real config.
  m_configDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/ffchan_doc_test_cfg_XXXXXX"));
  QVERIFY(m_configDir->isValid());
  qputenv("FFCHAN_CONFIG_DIR", m_configDir->path().toUtf8());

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
       QStringList{"pdf", "docx", "odt", "rtf",  "pptx", "odp", "xlsx", "ods",  "md",  "html", "txt", "epub",
                   "rst", "tex",  "org", "adoc", "csv",  "tsv", "json", "yaml", "xml", "png",  "jpg", "webp"}) {
    QVERIFY2(targets.contains(expected), qPrintable(QStringLiteral("allTargetFormats() 缺少 %1").arg(expected)));
  }
  QCOMPARE(uniqueCount(targets), targets.size());

  const QStringList inputs = svc.supportedInputExtensions();
  QVERIFY(!inputs.isEmpty());
  for (const QString &expected : QStringList{"docx", "doc", "odt", "rtf", "pptx", "ppt",      "odp",  "xlsx", "xls",
                                             "ods",  "csv", "tsv", "pdf", "md",   "markdown", "txt",  "html", "htm",
                                             "epub", "rst", "tex", "org", "adoc", "json",     "yaml", "yml",  "xml"}) {
    QVERIFY2(inputs.contains(expected), qPrintable(QStringLiteral("supportedInputExtensions() 缺少 %1").arg(expected)));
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

  QTest::newRow("empty") << "" << QStringList{"pdf", "csv", "png", "docx", "epub"} << QStringList{};
  QTest::newRow("pptx") << "pptx" << QStringList{"pdf", "png", "jpg", "webp", "pptx", "odp", "html", "txt"}
                        << QStringList{"md", "csv", "json"};
  QTest::newRow("xlsx") << "xlsx" << QStringList{"pdf",  "png", "jpg", "webp", "docx", "doc",
                                                 "xlsx", "ods", "csv", "tsv",  "html", "json"}
                        << QStringList{"pptx"};
  QTest::newRow("docx") << "docx" << QStringList{"pdf",  "png", "jpg", "webp", "docx", "odt", "rtf",
                                                 "html", "md",  "txt", "epub", "rst",  "tex"}
                        << QStringList{"csv", "json", "xlsx", "pptx"};
  QTest::newRow("csv") << "csv" << QStringList{"csv", "tsv", "json", "yaml", "md",   "html", "pdf",
                                               "png", "jpg", "webp", "txt",  "xlsx", "ods"}
                       << QStringList{"epub", "pptx"};
  QTest::newRow("json") << "json"
                        << QStringList{"json", "yaml", "csv", "md", "html", "pdf", "png", "jpg", "webp", "txt"}
                        << QStringList{"docx", "pptx", "xlsx"};
  QTest::newRow("md") << "md" << QStringList{"pdf", "png", "jpg",  "webp", "html", "md",  "txt", "docx",
                                             "odt", "rtf", "epub", "rst",  "tex",  "org", "adoc"}
                      << QStringList{"csv", "json", "xlsx"};
  QTest::newRow("pdf") << "pdf" << QStringList{"png", "jpg", "webp", "docx", "odt", "html", "txt"}
                       << QStringList{"csv", "json", "xlsx"};
  QTest::newRow("markdown-word") << "markdown" << QStringList{"html", "docx", "pdf"} << QStringList{"csv", "xlsx"};
  QTest::newRow("uppercase") << "MD" << QStringList{"html", "pdf"} << QStringList{"csv"};
  QTest::newRow("path-with-dots") << "/tmp/folder.with.dots/report.md" << QStringList{"html", "pdf"}
                                  << QStringList{"csv", "xlsx"};
  QTest::newRow("unknown") << "foo" << QStringList{"pdf", "csv", "docx"} << QStringList{};
}

void TestDocumentService::compatibleTargets_matrix() {
  QFETCH(QString, input);
  QFETCH(QStringList, present);
  QFETCH(QStringList, absent);

  DocumentService svc;
  const QStringList targets = svc.compatibleTargets(input);
  QVERIFY2(!targets.isEmpty(), qPrintable(QStringLiteral("compatibleTargets(%1) 为空").arg(input)));
  for (const QString &ext : present) {
    QVERIFY2(targets.contains(ext), qPrintable(QStringLiteral("compatibleTargets(%1) 缺少 %2").arg(input, ext)));
  }
  for (const QString &ext : absent) {
    QVERIFY2(!targets.contains(ext), qPrintable(QStringLiteral("compatibleTargets(%1) 不应包含 %2").arg(input, ext)));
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
  QVERIFY2(
      targets.contains(targetExt),
      qPrintable(QStringLiteral(".%1 -> .%2 有原生实现，但 compatibleTargets() 未列出 %2").arg(inputExt, targetExt)));
}

void TestDocumentService::compatibleTargets_invariants() {
  DocumentService svc;
  const QStringList all = svc.allTargetFormats();
  QStringList inputs = svc.supportedInputExtensions();
  inputs << QStringLiteral("pdf") << QStringLiteral("markdown") << QStringLiteral("unknown-ext");
  for (const QString &input : inputs) {
    const QStringList targets = svc.compatibleTargets(input);
    QVERIFY2(!targets.isEmpty(), qPrintable(QStringLiteral("compatibleTargets(%1) 为空").arg(input)));
    QCOMPARE(uniqueCount(targets), targets.size());
    for (const QString &target : targets) {
      QVERIFY2(all.contains(target),
               qPrintable(QStringLiteral("compatibleTargets(%1) 返回了未定义的 %2").arg(input, target)));
    }
  }
}

void TestDocumentService::pdfInputDefaultsToPng() {
  // R6-22: PDF -> PDF is an identity conversion; images are the useful default.
  DocumentService svc;
  const QStringList targets = svc.compatibleTargets(QStringLiteral("scan.pdf"));
  QVERIFY2(!targets.isEmpty(), "PDF has no compatible targets");
  QCOMPARE(targets.first(), QStringLiteral("png"));
}

void TestDocumentService::suggestOutputPath() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  DocumentService svc;

  const QString md = dir.filePath(QStringLiteral("report.md"));
  QCOMPARE(svc.suggestOutputPath(md, QStringLiteral("png")), dir.filePath(QStringLiteral("report_out.png")));
  QCOMPARE(svc.suggestOutputPath(md, QStringLiteral(".JPG")), dir.filePath(QStringLiteral("report_out.JPG")));
  QCOMPARE(svc.suggestOutputPath(dir.filePath(QStringLiteral("archive.tar.gz")), QStringLiteral("md")),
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
    const QString eng = res.value("engine").toString();
    const bool allowPandoc = (outName.endsWith(QStringLiteral(".docx")) && svc.hasPandoc());
    if (eng != QStringLiteral("Native") && !(allowPandoc && eng == QStringLiteral("Pandoc")))
      recordFailure(QStringLiteral("%1 未使用预期引擎: %2").arg(outName, eng));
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
  QVERIFY(svc.convertDocument(dir.filePath(QStringLiteral("csv.yaml")), yamlBackJson).value("ok").toBool());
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
  QVERIFY(docxText.contains(QStringLiteral("name")) && docxText.contains(QStringLiteral("value")));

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
  const QByteArray jsonBytes =
      QByteArrayLiteral("[{\"name\":\"alpha\",\"value\":\"1\"},{\"name\":\"beta\",\"value\":\"2\"}]");
  QVERIFY(writeFileBytes(json, jsonBytes));

  auto convert = [&](const QString &in, const QString &outName) -> QString {
    const QString out = dir.filePath(outName);
    const QVariantMap res = svc.convertDocument(in, out);
    if (!res.value("ok").toBool()) {
      recordFailure(
          QStringLiteral("%1 -> %2 失败: %3").arg(QFileInfo(in).fileName(), outName, res.value("message").toString()));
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
  const QVariantMap badRes = svc.convertDocument(badJson, dir.filePath(QStringLiteral("bad.yaml")));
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
  entries["word/document.xml"] =
      QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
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
  const QVariantMap corruptRes = svc.convertDocument(corrupt, dir.filePath(QStringLiteral("corrupt.html")));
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
  const QVariantMap pageRes = svc.convertDocument(pdf, pageOut, QVariantMap{{"dpi", 72}, {"stitchLongImage", false}});
  QVERIFY2(pageRes.value("ok").toBool(), qPrintable(pageRes.value("message").toString()));
  QCOMPARE(pageRes.value("engine").toString(), QStringLiteral("PDF Render"));
  QVERIFY(pageRes.value("message").toString().startsWith(QStringLiteral("已按页导出为图片")));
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
  const QVariantMap longRes = svc.convertDocument(pdf, longOut, QVariantMap{{"dpi", 72}, {"stitchLongImage", true}});
  QVERIFY2(longRes.value("ok").toBool(), qPrintable(longRes.value("message").toString()));
  QVERIFY(longRes.value("message").toString().startsWith(QStringLiteral("已导出为长图")));
  const QImage stitched = readImageFile(longOut);
  QVERIFY(!stitched.isNull());
#ifdef FFCHAN_HAS_QT_PDF
  QCOMPARE(stitched.size(), QSize(expectedLongWidth, expectedLongHeight));
#endif

  // --- PDF -> JPG stitched ----------------------------------------------
  const QString jpgOut = dir.filePath(QStringLiteral("long.jpg"));
  const QVariantMap jpgRes = svc.convertDocument(pdf, jpgOut, QVariantMap{{"dpi", 72}, {"stitchLongImage", true}});
  QVERIFY2(jpgRes.value("ok").toBool(), qPrintable(jpgRes.value("message").toString()));
  const QImage jpgImg = readImageFile(jpgOut);
  QVERIFY(!jpgImg.isNull());
#ifdef FFCHAN_HAS_QT_PDF
  QCOMPARE(jpgImg.size(), stitched.size());
#endif

  // --- Document -> image (non-PDF input goes through a temp PDF) ----------
  const QString mdPng = dir.filePath(QStringLiteral("from_md.png"));
  const QVariantMap mdRes = svc.convertDocument(fixture("sample.md"), mdPng, QVariantMap{{"dpi", 72}});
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
           qPrintable(QStringLiteral("PDF 文本提取结果不含原文内容: %1").arg(pdfTxtRaw.left(160))));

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
    if (line.trimmed().size() <= 1)
      ++singleCharLines;
  }
  QVERIFY2(singleCharLines * 2 < lines.size(),
           qPrintable(QStringLiteral("pdf -> txt 提取结果被拆成逐字符行：%1 行中有 %2 行只含单个字符"
                                     "（开头=%3）")
                          .arg(lines.size())
                          .arg(singleCharLines)
                          .arg(QString(raw.left(120)).replace(QLatin1Char('\n'), QStringLiteral("\\n")))));
  QVERIFY2(raw.left(1000).contains(QStringLiteral("FFChan")),
           qPrintable(QStringLiteral("pdf -> txt 首页内容被拆散: %1")
                          .arg(QString(raw.left(160)).replace(QLatin1Char('\n'), QStringLiteral("\\n")))));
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
    const QVariantMap res =
        svc.convertDocument(dir.filePath(QStringLiteral("missing.md")), dir.filePath(QStringLiteral("out.html")));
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
    const QVariantMap res = svc.convertDocument(fixture("sample.md"), dir.filePath(QStringLiteral("out.xyz")));
    QVERIFY(!res.value("ok").toBool());
    QVERIFY(!res.value("message").toString().isEmpty());
  }

  // Unsupported input/target pair that no native path handles.
  {
    const QVariantMap res = svc.convertDocument(fixture("sample.md"), dir.filePath(QStringLiteral("out.csv")));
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
    const QVariantMap res = svc.convertDocument(dir.filePath(QStringLiteral("missing.csv")),
                                                dir.filePath(QStringLiteral("out.png")), QVariantMap{{"dpi", 72}});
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
      QByteArrayLiteral(
          "---\ntitle: Demo\n---\n# Heading\nHello **bold** and [link](https://example.com) <span>tag</span>\nFormula: "
          "$E = mc^2$ and $$\\frac{a}{b} + \\sqrt{x}$$ and \\(\\alpha \\to \\beta\\)\nPrice: \\$100\n"));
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
      QStringLiteral("doc.xml"), QByteArrayLiteral("<?xml version=\"1.0\"?><root><item id=\"1\">Alpha</item></root>"));
  QVERIFY(xmlTxt.contains(QStringLiteral("<item id=\"1\">Alpha</item>")));

  // RTF: control words & fonttbl stripped
  const QString rtfTxt =
      convertToTxt(QStringLiteral("doc.rtf"),
                   QByteArrayLiteral("{\\rtf1\\ansi{\\fonttbl{\\f0 Arial;}}Hello \\b World\\b0\\par Second line}"));
  QVERIFY(rtfTxt.contains(QStringLiteral("Hello World")));
  QVERIFY(rtfTxt.contains(QStringLiteral("Second line")));
  QVERIFY(!rtfTxt.contains(QStringLiteral("\\rtf1")));
  QVERIFY(!rtfTxt.contains(QStringLiteral("Arial")));

  // LaTeX: commands and comments stripped
  const QString texTxt =
      convertToTxt(QStringLiteral("doc.tex"),
                   QByteArrayLiteral("\\documentclass{article}\n\\begin{document}\n% hidden "
                                     "comment\n\\section{Intro}\nHello \\textbf{LaTeX}.\n\\end{document}\n"));
  QVERIFY(texTxt.contains(QStringLiteral("Intro")));
  QVERIFY(texTxt.contains(QStringLiteral("Hello LaTeX.")));
  QVERIFY(!texTxt.contains(QStringLiteral("\\textbf")));
  QVERIFY(!texTxt.contains(QStringLiteral("hidden comment")));

  // Org / AsciiDoc / reStructuredText
  const QString orgTxt =
      convertToTxt(QStringLiteral("doc.org"),
                   QByteArrayLiteral("#+TITLE: OrgDoc\n* Section\nVisit [[https://example.com][FFChan]] *now*.\n"));
  QVERIFY(orgTxt.contains(QStringLiteral("Section")));
  QVERIFY(orgTxt.contains(QStringLiteral("FFChan")));
  QVERIFY(!orgTxt.contains(QStringLiteral("#+TITLE")));
  QVERIFY(!orgTxt.contains(QStringLiteral("[[")));

  const QString adocTxt = convertToTxt(QStringLiteral("doc.adoc"),
                                       QByteArrayLiteral("// comment\n:author: Demo\n== Title\nHello *AsciiDoc*.\n"));
  QVERIFY(adocTxt.contains(QStringLiteral("Title")));
  QVERIFY(adocTxt.contains(QStringLiteral("AsciiDoc")));
  QVERIFY(!adocTxt.contains(QStringLiteral("==")));
  QVERIFY(!adocTxt.contains(QStringLiteral(":author:")));

  const QString rstTxt =
      convertToTxt(QStringLiteral("doc.rst"), QByteArrayLiteral("Heading\n=======\nHello **reST** and ``code``.\n"));
  QVERIFY(rstTxt.contains(QStringLiteral("Heading")));
  QVERIFY(rstTxt.contains(QStringLiteral("reST")));
  QVERIFY(!rstTxt.contains(QStringLiteral("=======")));
  QVERIFY(!rstTxt.contains(QStringLiteral("``")));

  // JSON keeps structured formatting
  const QString jsonTxt =
      convertToTxt(QStringLiteral("doc.json"), QByteArrayLiteral("{\"name\":\"FFChan\",\"version\":2}"));
  QVERIFY(jsonTxt.contains(QStringLiteral("\"name\": \"FFChan\"")));
  QVERIFY(jsonTxt.contains(QLatin1Char('{')));

  // EPUB -> txt extracts clean plain text & previewDocument renders richtext
  const QString epubPath = dir.filePath(QStringLiteral("book.epub"));
  QMap<QString, QByteArray> epubFiles;
  epubFiles["mimetype"] = "application/epub+zip";
  epubFiles["META-INF/container.xml"] =
      "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
      "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" "
      "media-type=\"application/oebps-package+xml\"/></rootfiles></container>";
  epubFiles["OEBPS/content.opf"] = "<?xml version=\"1.0\"?><package><manifest><item id=\"ch1\" href=\"ch1.xhtml\" "
                                   "media-type=\"application/xhtml+xml\"/></manifest>"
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

void TestDocumentService::missingEngineFor_contextual() {
  DocumentService svc;
  // Pure native pairs must never trigger a missing engine hint
  QCOMPARE(svc.missingEngineFor(QStringLiteral("sample.md"), QStringLiteral("html")), QString());
  QCOMPARE(svc.missingEngineFor(QStringLiteral("sample.md"), QStringLiteral("pdf")), QString());
  QCOMPARE(svc.missingEngineFor(QStringLiteral("sample.csv"), QStringLiteral("json")), QString());
  QCOMPARE(svc.missingEngineFor(QStringLiteral("sample.docx"), QStringLiteral("txt")), QString());

  // Pandoc-only target: empty if pandoc installed, "pandoc" if missing
  const QString epubHint = svc.missingEngineFor(QStringLiteral("sample.md"), QStringLiteral("epub"));
  QCOMPARE(epubHint, svc.hasPandoc() ? QString() : QStringLiteral("pandoc"));

  // Office-only target: empty if any office engine installed, "office" if missing
  const QString pptHint = svc.missingEngineFor(QStringLiteral("deck.pptx"), QStringLiteral("ppt"));
  QCOMPARE(pptHint, svc.hasAnyOfficeEngine() ? QString() : QStringLiteral("office"));
}

void TestDocumentService::inspectInstallOptions_exposesOfficeFields() {
  DocumentService svc;
  const QVariantMap opts = svc.inspectInstallOptions();
  QVERIFY(!opts.value(QStringLiteral("platform")).toString().isEmpty());
  QVERIFY(opts.contains(QStringLiteral("hasOfficeCom")));
  QVERIFY(opts.contains(QStringLiteral("hasWineOffice")));
  QVERIFY(opts.contains(QStringLiteral("winePrefix")));
  QVERIFY(opts.contains(QStringLiteral("hasLinuxWps")));
  QVERIFY(opts.contains(QStringLiteral("hasLinuxWpsBinary")));
  QVERIFY(opts.contains(QStringLiteral("pywpsrpcCmd")));
}

void TestDocumentService::xlsx_columnBoundsAreSaturated() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QMap<QString, QByteArray> files;
  files.insert(QStringLiteral("xl/worksheets/sheet1.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                                 "<sheetData><row r=\"1\">"
                                 "<c r=\"A1\" t=\"inlineStr\"><is><t>正常列</t></is></c>"
                                 "<c r=\"XFD1\" t=\"inlineStr\"><is><t>边界列</t></is></c>"
                                 "</row><row r=\"2\">"
                                 "<c r=\"A2\" t=\"inlineStr\"><is><t>第二行</t></is></c>"
                                 "<c r=\"ZZZZZZZZZZ2\" t=\"inlineStr\"><is><t>溢出值</t></is></c>"
                                 "</row></sheetData></worksheet>"));
  const QString xlsx = dir.filePath(QStringLiteral("badcol.xlsx"));
  QVERIFY(ZipMini::writeAllEntries(xlsx, files));

  QElapsedTimer timer;
  timer.start();
  const QVariantMap preview = svc.previewDocument(xlsx);
  QVERIFY2(timer.elapsed() < 5000, "非法列号不应导致长时间循环");
  QCOMPARE(preview.value("mode").toString(), QStringLiteral("markdown"));
  const QVariantList tableRows = preview.value("tableRows").toList();
  QVERIFY(!tableRows.isEmpty());
  const QStringList firstRow = tableRows.first().toStringList();
  QCOMPARE(firstRow.value(0), QStringLiteral("正常列")); // must not be overwritten

  const QString csv = dir.filePath(QStringLiteral("badcol.csv"));
  const QVariantMap res = svc.convertDocument(xlsx, csv);
  QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("message").toString()));
  const QString csvText = readFileText(csv);
  QVERIFY2(csvText.startsWith(QStringLiteral("正常列,")), qPrintable(csvText.left(80)));
  QVERIFY(csvText.contains(QStringLiteral("边界列")));
  QVERIFY(csvText.contains(QStringLiteral("溢出值")));
  QVERIFY(csvText.contains(QStringLiteral("第二行")));
}

void TestDocumentService::xlsx_multiSheetPreserved() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QMap<QString, QByteArray> files;
  files.insert(QStringLiteral("xl/workbook.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
                                 "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
                                 "<sheets>"
                                 "<sheet name=\"销售数据\" sheetId=\"1\" r:id=\"rId1\"/>"
                                 "<sheet name=\"库存清单\" sheetId=\"2\" r:id=\"rId2\"/>"
                                 "</sheets></workbook>"));
  files.insert(
      QStringLiteral("xl/_rels/workbook.xml.rels"),
      QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                        "<Relationship Id=\"rId1\" "
                        "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" "
                        "Target=\"worksheets/sheet1.xml\"/>"
                        "<Relationship Id=\"rId2\" "
                        "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" "
                        "Target=\"worksheets/sheet2.xml\"/>"
                        "</Relationships>"));
  files.insert(QStringLiteral("xl/worksheets/sheet1.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                                 "<sheetData>"
                                 "<row r=\"1\"><c r=\"A1\" t=\"inlineStr\"><is><t>产品</t></is></c>"
                                 "<c r=\"B1\" t=\"inlineStr\"><is><t>数量</t></is></c></row>"
                                 "<row r=\"2\"><c r=\"A2\" t=\"inlineStr\"><is><t>苹果</t></is></c>"
                                 "<c r=\"B2\" t=\"inlineStr\"><is><t>10</t></is></c></row>"
                                 "</sheetData></worksheet>"));
  files.insert(QStringLiteral("xl/worksheets/sheet2.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                                 "<sheetData>"
                                 "<row r=\"1\"><c r=\"A1\" t=\"inlineStr\"><is><t>仓库</t></is></c>"
                                 "<c r=\"B1\" t=\"inlineStr\"><is><t>SKU</t></is></c></row>"
                                 "<row r=\"2\"><c r=\"A2\" t=\"inlineStr\"><is><t>北京</t></is></c>"
                                 "<c r=\"B2\" t=\"inlineStr\"><is><t>A-1</t></is></c></row>"
                                 "</sheetData></worksheet>"));
  const QString xlsx = dir.filePath(QStringLiteral("multi.xlsx"));
  QVERIFY(ZipMini::writeAllEntries(xlsx, files));

  // Interactive preview still shows the first worksheet only (QML has no sheet switcher).
  const QVariantMap preview = svc.previewDocument(xlsx);
  QCOMPARE(preview.value("mode").toString(), QStringLiteral("markdown"));
  QVERIFY(preview.value("text").toString().contains(QStringLiteral("苹果")));

  EnginePriorityGuard guard(svc, QStringLiteral("native"));

  const QString csv = dir.filePath(QStringLiteral("multi.csv"));
  const QVariantMap csvRes = svc.convertDocument(xlsx, csv);
  QVERIFY2(csvRes.value("ok").toBool(), qPrintable(csvRes.value("message").toString()));
  const QString csvText = readFileText(csv);
  QVERIFY2(csvText.contains(QStringLiteral("苹果")), qPrintable(csvText));
  QVERIFY2(csvText.contains(QStringLiteral("北京")), qPrintable(csvText));
  QVERIFY2(csvText.contains(QStringLiteral("SKU")), qPrintable(csvText));

  const QString json = dir.filePath(QStringLiteral("multi.json"));
  const QVariantMap jsonRes = svc.convertDocument(xlsx, json);
  QVERIFY2(jsonRes.value("ok").toBool(), qPrintable(jsonRes.value("message").toString()));
  const QJsonDocument jsonDoc = QJsonDocument::fromJson(readFileBytes(json));
  QVERIFY(jsonDoc.isArray());
  const QJsonArray arr = jsonDoc.array();
  QCOMPARE(arr.size(), 2);
  QVERIFY(arr.at(0).toObject().contains(QStringLiteral("产品")));
  QVERIFY(arr.at(1).toObject().contains(QStringLiteral("仓库")));
  QCOMPARE(arr.at(1).toObject().value(QStringLiteral("SKU")).toString(), QStringLiteral("A-1"));

  const QString md = dir.filePath(QStringLiteral("multi.md"));
  QVERIFY(svc.convertDocument(xlsx, md).value("ok").toBool());
  const QString mdText = readFileText(md);
  QVERIFY(mdText.contains(QStringLiteral("销售数据")));
  QVERIFY(mdText.contains(QStringLiteral("库存清单")));
  QVERIFY(mdText.contains(QStringLiteral("苹果")));
  QVERIFY(mdText.contains(QStringLiteral("北京")));

  // A body ending with a table must still be followed by a <w:p/> paragraph, otherwise
  // LibreOffice's txt export hangs on it (docs review R3-P1-05 / Lead L-01).
  const QString docx = dir.filePath(QStringLiteral("multi.docx"));
  QVERIFY(svc.convertDocument(xlsx, docx).value("ok").toBool());
  QMap<QString, QByteArray> docxEntries;
  QVERIFY(ZipMini::readAllEntries(docx, docxEntries));
  const QByteArray documentXml = docxEntries.value(QStringLiteral("word/document.xml"));
  QVERIFY(documentXml.contains("</w:tbl><w:p/>"));
  QVERIFY(documentXml.contains("北京"));
}

void TestDocumentService::docx_prefixedAttributes() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QByteArray image = readFileBytes(fixture("sample_image.png"));
  QVERIFY(!image.isEmpty());

  const QByteArray relsXml =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
      "<Relationship Id=\"rId5\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" "
      "Target=\"media/image1.png\"/>"
      "</Relationships>";

  auto makeDocument = [](bool prefixed) -> QByteArray {
    const QByteArray valAttr = prefixed ? "w:val" : "val";
    const QByteArray embedAttr = prefixed ? "r:embed" : "embed";
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                             "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                             "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
                             "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\"><w:body>"
                             "<w:p><w:pPr><w:pStyle ") +
           valAttr + QByteArrayLiteral("=\"Heading1\"/><w:jc ") + valAttr +
           QByteArrayLiteral("=\"center\"/></w:pPr><w:r><w:rPr><w:color ") + valAttr +
           QByteArrayLiteral("=\"C00000\"/><w:b/></w:rPr><w:t>中文标题</w:t></w:r></w:p>"
                             "<w:p><w:r><w:drawing><a:blip ") +
           embedAttr +
           QByteArrayLiteral("=\"rId5\"/></w:drawing></w:r></w:p>"
                             "</w:body></w:document>");
  };

  EnginePriorityGuard guard(svc, QStringLiteral("native"));
  for (const bool prefixed : {true, false}) {
    const QString name = prefixed ? QStringLiteral("prefixed") : QStringLiteral("plain");
    const QString docx = dir.filePath(name + QStringLiteral(".docx"));
    QMap<QString, QByteArray> extra;
    extra.insert(QStringLiteral("word/_rels/document.xml.rels"), relsXml);
    extra.insert(QStringLiteral("word/media/image1.png"), image);
    QVERIFY(ZipMini::writeAllEntries(docx, minimalDocxPackage(makeDocument(prefixed), extra)));

    const QString html = dir.filePath(name + QStringLiteral(".html"));
    const QVariantMap res = svc.convertDocument(docx, html);
    QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("message").toString()));
    const QString out = readFileText(html);
    QVERIFY2(out.contains(QStringLiteral("<h1")), qPrintable(out.left(500)));
    QVERIFY2(out.contains(QStringLiteral("color:#c00000")), qPrintable(out.left(500)));
    QVERIFY2(out.contains(QStringLiteral("text-align:center")), qPrintable(out.left(500)));
    QVERIFY2(out.contains(QStringLiteral("<img")), qPrintable(out.left(800)));
    QVERIFY(out.contains(QStringLiteral("data:image/png;base64,")));
  }
}

void TestDocumentService::rtf_gbkCodepage() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // \ansicpg936 + GBK bytes: "你好，世界" = C4E3 BAC3 A3AC CAC0 BDE7
  const QByteArray gbkRtf = QByteArrayLiteral("{\\rtf1\\ansi\\ansicpg936\\deff0{\\fonttbl{\\f0 SimSun;}}"
                                              "\\viewkind4\\pard\\f0\\fs22 \\'c4\\'e3\\'ba\\'c3\\'a3\\'ac"
                                              "\\'ca\\'c0\\'bd\\'e7}");
  const QString rtf = dir.filePath(QStringLiteral("gbk.rtf"));
  QVERIFY(writeFileBytes(rtf, gbkRtf));

  const QVariantMap preview = svc.previewDocument(rtf);
  QCOMPARE(preview.value("mode").toString(), QStringLiteral("plain"));
  QVERIFY2(preview.value("text").toString().contains(QStringLiteral("你好，世界")),
           qPrintable(preview.value("text").toString()));

  EnginePriorityGuard guard(svc, QStringLiteral("native"));
  const QString txt = dir.filePath(QStringLiteral("gbk.txt"));
  const QVariantMap txtRes = svc.convertDocument(rtf, txt);
  QVERIFY2(txtRes.value("ok").toBool(), qPrintable(txtRes.value("message").toString()));
  QVERIFY2(readFileText(txt).contains(QStringLiteral("你好，世界")), qPrintable(readFileText(txt)));

  const QString html = dir.filePath(QStringLiteral("gbk.html"));
  QVERIFY(svc.convertDocument(rtf, html).value("ok").toBool());
  QVERIFY(readFileText(html).contains(QStringLiteral("你好，世界")));

  const QString docx = dir.filePath(QStringLiteral("gbk.docx"));
  QVERIFY(svc.convertDocument(rtf, docx).value("ok").toBool());
  const QString back = dir.filePath(QStringLiteral("gbk_back.txt"));
  QVERIFY(svc.convertDocument(docx, back).value("ok").toBool());
  QVERIFY2(readFileText(back).contains(QStringLiteral("你好，世界")), qPrintable(readFileText(back)));
}

void TestDocumentService::markdownToText_keepsCodeVerbatim() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QByteArray md = QByteArrayLiteral("# 标题\n\n"
                                          "```cpp\n"
                                          "for (int i = 0; i < 10; ++i) { std::cout << i; }\n"
                                          "auto s = \"<span>keep</span>\";\n"
                                          "```\n\n"
                                          "Inline `a < b` 代码，普通 <span>tag</span> 应被移除。\n\n"
                                          "## 结尾\n\n"
                                          "最后一段文字，不能因为代码里的尖括号而丢失。\n");
  const QString in = dir.filePath(QStringLiteral("code.md"));
  QVERIFY(writeFileBytes(in, md));

  EnginePriorityGuard guard(svc, QStringLiteral("native"));
  const QString out = dir.filePath(QStringLiteral("code.txt"));
  const QVariantMap res = svc.convertDocument(in, out);
  QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("message").toString()));
  const QString text = readFileText(out);
  QVERIFY2(text.contains(QStringLiteral("for (int i = 0; i < 10; ++i) { std::cout << i; }")), qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("auto s = \"<span>keep</span>\";")), qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("a < b")), qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("最后一段文字")), qPrintable(text));
  QVERIFY2(!text.contains(QStringLiteral("<span>tag</span>")), qPrintable(text));
}

void TestDocumentService::atomicOutput_preservesTargetAndReportsWriteFailure() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  EnginePriorityGuard guard(svc, QStringLiteral("native"));

  // Failed conversion must never destroy/truncate an existing target.
  const QString target = dir.filePath(QStringLiteral("keep.xyz"));
  QVERIFY(writeFileBytes(target, QByteArrayLiteral("SENTINEL-OLD-CONTENT")));
  const QVariantMap failRes = svc.convertDocument(fixture("sample.md"), target);
  QVERIFY(!failRes.value("ok").toBool());
  QCOMPARE(readFileText(target), QStringLiteral("SENTINEL-OLD-CONTENT"));

  // A successful conversion still replaces the old target content.
  const QString html = dir.filePath(QStringLiteral("replace.html"));
  QVERIFY(writeFileBytes(html, QByteArrayLiteral("OLD")));
  const QVariantMap okRes = svc.convertDocument(fixture("sample.txt"), html);
  QVERIFY2(okRes.value("ok").toBool(), qPrintable(okRes.value("message").toString()));
  QVERIFY(readFileText(html).contains(QStringLiteral("FFChan plain text fixture")));

  // Unwritable output directory must report a write error, not "unsupported format".
  const QString blocker = dir.filePath(QStringLiteral("blocked"));
  QVERIFY(writeFileBytes(blocker, QByteArrayLiteral("x")));
  const QVariantMap writeFail = svc.convertDocument(fixture("sample.txt"), blocker + QStringLiteral("/out.html"));
  QVERIFY(!writeFail.value("ok").toBool());
  QVERIFY(!writeFail.value("message").toString().isEmpty());
  QVERIFY2(!writeFail.value("message").toString().contains(QStringLiteral("暂不支持")),
           qPrintable(writeFail.value("message").toString()));

  // No staging leftovers in the destination directory.
  const QStringList leftovers =
      QDir(dir.path()).entryList(QStringList{QStringLiteral("*")}, QDir::Files | QDir::Hidden);
  for (const QString &name : leftovers) {
    QVERIFY2(!name.contains(QStringLiteral(".ffchan-")), qPrintable(name));
  }
}

void TestDocumentService::malformedDocxXmlRejected() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Valid ZIP, truncated document.xml: the native reader used to "succeed" with partial text.
  const QByteArray truncatedXml =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
      "<w:body><w:p><w:r><w:t>Hello";
  const QString docx = dir.filePath(QStringLiteral("truncated.docx"));
  QVERIFY(ZipMini::writeAllEntries(docx, minimalDocxPackage(truncatedXml)));

  const QVariantMap preview = svc.previewDocument(docx);
  QCOMPARE(preview.value("mode").toString(), QStringLiteral("none"));

  EnginePriorityGuard guard(svc, QStringLiteral("native"));
  const QString txt = dir.filePath(QStringLiteral("truncated.txt"));
  const QVariantMap res = svc.convertDocument(docx, txt);
  QVERIFY(!res.value("ok").toBool());
  QVERIFY(!res.value("message").toString().isEmpty());
}

void TestDocumentService::epubHtmlIsSanitized() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QMap<QString, QByteArray> files;
  files.insert(QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"));
  files.insert(QStringLiteral("META-INF/container.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\"?><container version=\"1.0\" "
                                 "xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                                 "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" "
                                 "media-type=\"application/oebps-package+xml\"/></rootfiles></container>"));
  files.insert(QStringLiteral("OEBPS/content.opf"),
               QByteArrayLiteral("<?xml version=\"1.0\"?><package><manifest>"
                                 "<item id=\"ch1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
                                 "</manifest><spine><itemref idref=\"ch1\"/></spine></package>"));
  files.insert(QStringLiteral("OEBPS/ch1.xhtml"), QByteArrayLiteral("<?xml version=\"1.0\"?><html><body>"
                                                                    "<script>alert('x')</script>"
                                                                    "<p>Chapter One</p>"
                                                                    "<img src=\"x\" onerror=\"alert('y')\"/>"
                                                                    "<iframe src=\"https://example.com\"></iframe>"
                                                                    "<a href=\"javascript:alert('z')\">link</a>"
                                                                    "<svg onload=\"alert('w')\"></svg>"
                                                                    "</body></html>"));
  const QString epub = dir.filePath(QStringLiteral("evil.epub"));
  QVERIFY(ZipMini::writeAllEntries(epub, files));

  EnginePriorityGuard guard(svc, QStringLiteral("native"));
  const QString html = dir.filePath(QStringLiteral("evil.html"));
  const QVariantMap res = svc.convertDocument(epub, html);
  QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("message").toString()));
  const QString out = readFileText(html);
  QVERIFY(out.contains(QStringLiteral("Chapter One")));
  QVERIFY2(!out.contains(QStringLiteral("<script"), Qt::CaseInsensitive), qPrintable(out));
  QVERIFY2(!out.contains(QStringLiteral("onerror"), Qt::CaseInsensitive), qPrintable(out));
  QVERIFY2(!out.contains(QStringLiteral("onload"), Qt::CaseInsensitive), qPrintable(out));
  QVERIFY2(!out.contains(QStringLiteral("<iframe"), Qt::CaseInsensitive), qPrintable(out));
  QVERIFY2(!out.contains(QStringLiteral("javascript:"), Qt::CaseInsensitive), qPrintable(out));
}

void TestDocumentService::pandocLandsMedia() {
  DocumentService svc;
  if (!svc.hasPandoc())
    QSKIP("Pandoc 未安装，跳过外部资源落地测试");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QByteArray image = readFileBytes(fixture("sample_image.png"));
  QVERIFY(!image.isEmpty());
  QVERIFY(writeFileBytes(dir.filePath(QStringLiteral("img.png")), image));
  const QString md = dir.filePath(QStringLiteral("doc.md"));
  QVERIFY(writeFileBytes(md, QByteArrayLiteral("![logo](img.png)\n\n# Title\n\nBody text.\n")));

  EnginePriorityGuard guard(svc, QStringLiteral("pandoc"));

  const QString docx = dir.filePath(QStringLiteral("doc.docx"));
  const QVariantMap docxRes = svc.convertDocument(md, docx);
  QVERIFY2(docxRes.value("ok").toBool(), qPrintable(docxRes.value("message").toString()));
  QCOMPARE(docxRes.value("engine").toString(), QStringLiteral("Pandoc"));
  QMap<QString, QByteArray> entries;
  QVERIFY(ZipMini::readAllEntries(docx, entries));
  bool hasMedia = false;
  for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
    if (it.key().startsWith(QStringLiteral("word/media/")))
      hasMedia = true;
  }
  QVERIFY2(hasMedia, "md -> docx 的图片没有落入 word/media");

  const QString html = dir.filePath(QStringLiteral("doc.html"));
  const QVariantMap htmlRes = svc.convertDocument(md, html);
  QVERIFY2(htmlRes.value("ok").toBool(), qPrintable(htmlRes.value("message").toString()));
  const QString mediaDir = dir.filePath(QStringLiteral("doc_files"));
  QVERIFY2(QDir(mediaDir).exists(), "Pandoc --extract-media 目录未创建");
  QStringList mediaFiles;
  collectFilesRecursive(mediaDir, mediaFiles);
  QVERIFY2(!mediaFiles.isEmpty(), "Pandoc --extract-media 未落地图片");
}

void TestDocumentService::libreOfficeUsesIsolatedProfile() {
  DocumentService svc;
  if (!svc.hasLibreOffice())
    QSKIP("LibreOffice 未安装，跳过隔离 profile 测试");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // A valid PDF that the fake engine will "produce".
  const QString validPdf = dir.filePath(QStringLiteral("valid.pdf"));
  QVERIFY(svc.convertDocument(fixture("sample.txt"), validPdf).value("ok").toBool());
  QVERIFY(readFileBytes(validPdf).startsWith(QByteArrayLiteral("%PDF")));

  const QString argsLog = dir.filePath(QStringLiteral("lo_args.log"));
  const QString fakeLo = dir.filePath(QStringLiteral("fake-soffice"));
  const QString script = QStringLiteral("#!/bin/sh\n"
                                        "for a in \"$@\"; do printf '%s\\n' \"$a\"; done >> %1\n"
                                        "printf '%s\\n' '---' >> %1\n"
                                        "outdir=\"\"; fmt=\"\"; input=\"\"\n"
                                        "while [ $# -gt 0 ]; do\n"
                                        "  case \"$1\" in\n"
                                        "    --outdir) outdir=\"$2\"; shift 2;;\n"
                                        "    --convert-to) fmt=\"$2\"; shift 2;;\n"
                                        "    --headless|--norestore|--nolockcheck|--nofirststartwizard) shift;;\n"
                                        "    -env:*|--infilter=*) shift;;\n"
                                        "    *) input=\"$1\"; shift;;\n"
                                        "  esac\n"
                                        "done\n"
                                        "base=$(basename \"$input\"); base=${base%.*}\n"
                                        "cp -f %2 \"$outdir/$base.$fmt\"\n")
                             .arg(shellQuoteForTest(argsLog), shellQuoteForTest(validPdf));
  QVERIFY(writeFileBytes(fakeLo, script.toUtf8()));
  QVERIFY(QFile::setPermissions(fakeLo, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup |
                                            QFile::ReadOther | QFile::ExeGroup | QFile::ExeOther));

  const QString docx = dir.filePath(QStringLiteral("input.docx"));
  QVERIFY(svc.convertDocument(fixture("sample.md"), docx).value("ok").toBool());

  svc.setManualEnginePath(QStringLiteral("libreoffice"), fakeLo);
  QVERIFY(svc.hasLibreOffice());
  QCOMPARE(svc.libreOfficePath(), fakeLo);

  const QString pdf1 = dir.filePath(QStringLiteral("out1.pdf"));
  const QVariantMap res1 = svc.convertDocument(docx, pdf1);
  QVERIFY2(res1.value("ok").toBool(), qPrintable(res1.value("message").toString()));
  QCOMPARE(res1.value("engine").toString(), QStringLiteral("LibreOffice"));
  QVERIFY(readFileBytes(pdf1).startsWith(QByteArrayLiteral("%PDF")));

  const QString pdf2 = dir.filePath(QStringLiteral("out2.pdf"));
  QVERIFY(svc.convertDocument(docx, pdf2).value("ok").toBool());

  svc.setManualEnginePath(QStringLiteral("libreoffice"), QString()); // restore system engine

  const QString log = readFileText(argsLog);
  QVERIFY2(log.contains(QStringLiteral("-env:UserInstallation=file://")), qPrintable(log));
  QVERIFY2(log.contains(QStringLiteral("--norestore")), qPrintable(log));
  QVERIFY2(log.contains(QStringLiteral("--nolockcheck")), qPrintable(log));
  QVERIFY2(log.contains(QStringLiteral("--nofirststartwizard")), qPrintable(log));

  // Each call must get a distinct profile directory (concurrent-safe).
  const QStringList lines = log.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  QStringList profiles;
  for (const QString &line : lines) {
    if (line.contains(QStringLiteral("-env:UserInstallation=file://")))
      profiles << line;
  }
  QCOMPARE(profiles.size(), 2);
  QVERIFY2(profiles.at(0) != profiles.at(1), "LibreOffice 两次调用复用了同一个 profile");
}

void TestDocumentService::outputEqualsInputRejected() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString same = dir.filePath(QStringLiteral("same.md"));
  const QByteArray original = readFileBytes(fixture("sample.md"));
  QVERIFY(writeFileBytes(same, original));

  const QVariantMap res = svc.convertDocument(same, same);
  QVERIFY(!res.value("ok").toBool());
  QVERIFY2(res.value("message").toString().contains(QStringLiteral("相同")),
           qPrintable(res.value("message").toString()));
  QCOMPARE(readFileBytes(same), original);
}

void TestDocumentService::missingEngineFor_pdfFidelityHint() {
  DocumentService svc;
  // docx/pptx/xlsx -> pdf silently loses layout in the native engine, so an Office engine is
  // requested (empty when one is available).
  const QString hint = svc.missingEngineFor(QStringLiteral("report.docx"), QStringLiteral("pdf"));
  QCOMPARE(hint, svc.hasAnyOfficeEngine() ? QString() : QStringLiteral("office"));
  const QString pptHint = svc.missingEngineFor(QStringLiteral("deck.pptx"), QStringLiteral("pdf"));
  QCOMPARE(pptHint, svc.hasAnyOfficeEngine() ? QString() : QStringLiteral("office"));
  // Plain markup -> pdf keeps its native path without nagging.
  QCOMPARE(svc.missingEngineFor(QStringLiteral("notes.md"), QStringLiteral("pdf")), QString());
}

void TestDocumentService::pdfPreviewUsesSessionTempDir() {
  DocumentService svc;
  if (!svc.hasPdfRender())
    QSKIP("环境不支持 PDF 渲染");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString pdf = dir.filePath(QStringLiteral("preview.pdf"));
  QVERIFY(svc.convertDocument(fixture("sample.md"), pdf).value("ok").toBool());

  const QStringList staleBefore =
      QDir(QDir::tempPath()).entryList(QStringList{QStringLiteral("ffchan_pdf_preview_*.png")}, QDir::Files);
  const QVariantMap preview = svc.previewDocument(pdf, 0);
  QCOMPARE(preview.value("mode").toString(), QStringLiteral("image"));
  const QString url = preview.value("imageUrl").toString();
  const QString path = QUrl(url).toLocalFile();
  QVERIFY(!path.isEmpty());
  QVERIFY(QFileInfo::exists(path));
  QVERIFY2(path.contains(QStringLiteral("ffchan_docprev_")),
           qPrintable(QStringLiteral("预览位图应写入会话临时目录: %1").arg(path)));
  // The legacy /tmp/ffchan_pdf_preview_*.png litter must no longer be created.
  const QStringList staleAfter =
      QDir(QDir::tempPath()).entryList(QStringList{QStringLiteral("ffchan_pdf_preview_*.png")}, QDir::Files);
  QCOMPARE(staleAfter.size(), staleBefore.size());
}

void TestDocumentService::pdfPageIndexNamingOptions() {
  DocumentService svc;
  if (!svc.hasPdfRender())
    QSKIP("环境既无 Qt6::Pdf 也无 pdftoppm，多页图片命名不可测");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Deterministic multi-page PDF produced by the native engine.
  const QString txt = dir.filePath(QStringLiteral("names.txt"));
  QByteArray lines;
  for (int i = 0; i < 320; ++i)
    lines += QStringLiteral("Line %1 page naming probe text\n").arg(i).toUtf8();
  QVERIFY(writeFileBytes(txt, lines));
  const QString pdf = dir.filePath(QStringLiteral("names.pdf"));
  QVERIFY(svc.convertDocument(txt, pdf).value("ok").toBool());

  int pageCount = 1;
#ifdef FFCHAN_HAS_QT_PDF
  QPdfDocument pdfDoc;
  QVERIFY(pdfDoc.load(pdf) == QPdfDocument::Error::None);
  pageCount = pdfDoc.pageCount();
#endif
  QVERIFY2(pageCount >= 2, "命名测试需要至少两页的 PDF");

  auto render = [&](const QString &outName, const QVariantMap &naming) -> QVariantMap {
    QVariantMap opts{{QStringLiteral("dpi"), 72}, {QStringLiteral("stitchLongImage"), false}};
    for (auto it = naming.cbegin(); it != naming.cend(); ++it)
      opts.insert(it.key(), it.value());
    return svc.convertDocument(pdf, dir.filePath(outName), opts);
  };
  auto exists = [&](const QString &name) -> bool { return QFileInfo::exists(dir.filePath(name)); };

  // (1) Default naming stays <base>_pNN (1-based, zero padded to 2 digits).
  const QVariantMap defaultRes = render(QStringLiteral("default.png"), {});
  QVERIFY2(defaultRes.value("ok").toBool(), qPrintable(defaultRes.value("message").toString()));
  QVERIFY(exists(QStringLiteral("default_p01.png")));
  QVERIFY(exists(QStringLiteral("default_p02.png")));
  QVERIFY(!exists(QStringLiteral("default_1.png")));

  // (2) Regex pair applied: (.+) -> \1_{n}.
  const QVariantMap regexRes =
      render(QStringLiteral("regex.png"), {{QStringLiteral("pageIndexRegex"), QStringLiteral("(.+)")},
                                           {QStringLiteral("pageIndexReplace"), QStringLiteral("\\1_{n}")}});
  QVERIFY2(regexRes.value("ok").toBool(), qPrintable(regexRes.value("message").toString()));
  QVERIFY(exists(QStringLiteral("regex_1.png")));
  QVERIFY(exists(QStringLiteral("regex_2.png")));
  QVERIFY(!exists(QStringLiteral("regex_p01.png")));

  // (3) Padded {n:02d} token.
  const QVariantMap paddedRes =
      render(QStringLiteral("pad.png"), {{QStringLiteral("pageIndexRegex"), QStringLiteral("(.+)")},
                                         {QStringLiteral("pageIndexReplace"), QStringLiteral("\\1_{n:02d}")}});
  QVERIFY2(paddedRes.value("ok").toBool(), qPrintable(paddedRes.value("message").toString()));
  QVERIFY(exists(QStringLiteral("pad_01.png")));
  QVERIFY(exists(QStringLiteral("pad_02.png")));
  QVERIFY(!exists(QStringLiteral("pad_1.png")));

  // (4) Invalid regex falls back to the legacy default naming.
  const QVariantMap invalidRes =
      render(QStringLiteral("bad.png"), {{QStringLiteral("pageIndexRegex"), QStringLiteral("([")},
                                         {QStringLiteral("pageIndexReplace"), QStringLiteral("\\1_{n}")}});
  QVERIFY2(invalidRes.value("ok").toBool(), qPrintable(invalidRes.value("message").toString()));
  QVERIFY(exists(QStringLiteral("bad_p01.png")));
  QVERIFY(exists(QStringLiteral("bad_p02.png")));
  QVERIFY(!exists(QStringLiteral("bad_1.png")));

  // (5) Path separators never leak out of the target directory.
  const QVariantMap escapeRes =
      render(QStringLiteral("safe.png"), {{QStringLiteral("pageIndexRegex"), QStringLiteral("(.+)")},
                                          {QStringLiteral("pageIndexReplace"), QStringLiteral("../escape_{n}")}});
  QVERIFY2(escapeRes.value("ok").toBool(), qPrintable(escapeRes.value("message").toString()));
  QVERIFY2(exists(QStringLiteral("..escape_1.png")), "替换中的路径分隔符应被剥离");
  QVERIFY2(!QFileInfo::exists(dir.filePath(QStringLiteral("../escape_1.png"))), "替换不能把文件写出目标目录");

  // (6) Multi-sheet stitched export uses the same rule with the 1-based sheet index.
  const QVariantMap sheetsRes =
      svc.convertDocument(pdf, dir.filePath(QStringLiteral("sheets.png")),
                          QVariantMap{{QStringLiteral("dpi"), 72},
                                      {QStringLiteral("stitchLongImage"), true},
                                      {QStringLiteral("stitchCols"), 1},
                                      {QStringLiteral("stitchRows"), 1},
                                      {QStringLiteral("pageIndexRegex"), QStringLiteral("(.+)")},
                                      {QStringLiteral("pageIndexReplace"), QStringLiteral("\\1_{n}")}});
  QVERIFY2(sheetsRes.value("ok").toBool(), qPrintable(sheetsRes.value("message").toString()));
  QVERIFY(exists(QStringLiteral("sheets_1.png")));
  QVERIFY(exists(QStringLiteral("sheets_2.png")));

  // (7) Options are forwarded for non-PDF documents too (doc -> temp PDF -> per-page render).
  // Use the multi-page txt so the per-page branch (not the single-output shortcut) runs.
  const QVariantMap docRes =
      svc.convertDocument(txt, dir.filePath(QStringLiteral("docpage.png")),
                          QVariantMap{{QStringLiteral("dpi"), 72},
                                      {QStringLiteral("stitchLongImage"), false},
                                      {QStringLiteral("pageIndexRegex"), QStringLiteral("(.+)")},
                                      {QStringLiteral("pageIndexReplace"), QStringLiteral("\\1_{n}")}});
  QVERIFY2(docRes.value("ok").toBool(), qPrintable(docRes.value("message").toString()));
  QVERIFY(exists(QStringLiteral("docpage_1.png")));
  QVERIFY(exists(QStringLiteral("docpage_2.png")));
}


void TestDocumentService::ofd_nativeTextConversion() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString ofd = dir.filePath(QStringLiteral("invoice.ofd"));
  const QString body = ofdTextObject(10, 20.0, 30.0, QStringLiteral("发票号码：12345678")) +
                       ofdTextObject(11, 20.0, 45.0, QStringLiteral("测试内容 ABC 2026")) +
                       // Two objects on the same baseline must become one visual line.
                       ofdTextObject(12, 20.0, 60.0, QStringLiteral("同一行")) +
                       ofdTextObject(13, 70.0, 60.0, QStringLiteral("ABC")) +
                       // Boundary-relative TextCode coordinates (X=0, Y=4): must
                       // still produce two separate lines, not one merged run.
                       ofdRelativeTextObject(14, 20.0, 80.0, QStringLiteral("相对坐标行A")) +
                       ofdRelativeTextObject(15, 20.0, 104.0, QStringLiteral("相对坐标行B"));
  QVERIFY2(ZipMini::writeAllEntries(ofd, minimalOfdPackage(body)), "生成 OFD 测试包失败");

  DocumentService svc;
  const QVariantMap txt = svc.convertDocument(ofd, dir.filePath(QStringLiteral("invoice.txt")), {});
  QVERIFY2(txt.value("ok").toBool(), qPrintable(txt.value("message").toString()));
  const QString text = readFileText(dir.filePath(QStringLiteral("invoice.txt")));
  QVERIFY2(text.contains(QStringLiteral("发票号码：12345678")), qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("测试内容 ABC 2026")), qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("同一行ABC")), qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("相对坐标行A")) && text.contains(QStringLiteral("相对坐标行B")),
           qPrintable(text));
  QVERIFY2(!text.contains(QStringLiteral("相对坐标行A相对坐标行B")), "relative TextCode Y collapsed two lines");

  const QVariantMap md = svc.convertDocument(ofd, dir.filePath(QStringLiteral("invoice.md")), {});
  QVERIFY2(md.value("ok").toBool(), qPrintable(md.value("message").toString()));
  QVERIFY(readFileText(dir.filePath(QStringLiteral("invoice.md"))).contains(QStringLiteral("测试内容")));

  const QVariantMap html = svc.convertDocument(ofd, dir.filePath(QStringLiteral("invoice.html")), {});
  QVERIFY2(html.value("ok").toBool(), qPrintable(html.value("message").toString()));
  QVERIFY(readFileText(dir.filePath(QStringLiteral("invoice.html"))).contains(QStringLiteral("发票号码")));

  const QString docxPath = dir.filePath(QStringLiteral("invoice.docx"));
  const QVariantMap docx = svc.convertDocument(ofd, docxPath, {});
  QVERIFY2(docx.value("ok").toBool(), qPrintable(docx.value("message").toString()));
  QMap<QString, QByteArray> docxEntries;
  QVERIFY(ZipMini::readAllEntries(docxPath, docxEntries));
  QVERIFY(docxEntries.value(QStringLiteral("word/document.xml")).contains(QStringLiteral("发票号码：12345678").toUtf8()));
}

void TestDocumentService::ofd_previewReadsText() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString ofd = dir.filePath(QStringLiteral("preview.ofd"));
  QMap<QString, QByteArray> files = minimalOfdPackage(ofdTextObject(10, 20.0, 30.0, QStringLiteral("OFD 预览文本")));
  files.insert(QStringLiteral("Doc_0/Document.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<ofd:Document xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                                 "<ofd:CommonData><ofd:MaxUnitID>100</ofd:MaxUnitID>"
                                 "<ofd:PageArea><ofd:PhysicalBox>0 0 210 297</ofd:PhysicalBox></ofd:PageArea>"
                                 "</ofd:CommonData><ofd:Pages>"
                                 "<ofd:Page ID=\"1\" BaseLoc=\"Pages/Page_0/Content.xml\"/>"
                                 "<ofd:Page ID=\"2\" BaseLoc=\"Pages/Page_1/Content.xml\"/>"
                                 "</ofd:Pages></ofd:Document>"));
  files.insert(QStringLiteral("Doc_0/Pages/Page_1/Content.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:Page xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                              "<ofd:Content><ofd:Layer>%1</ofd:Layer></ofd:Content></ofd:Page>")
                   .arg(ofdTextObject(11, 20.0, 30.0, QStringLiteral("第二页内容")))
                   .toUtf8());
  QVERIFY(ZipMini::writeAllEntries(ofd, files));

  DocumentService svc;
  const QVariantMap preview0 = svc.previewDocument(ofd, 0, 2000);
  QCOMPARE(preview0.value("mode").toString(), QStringLiteral("image"));
  QCOMPARE(preview0.value("pageCount").toInt(), 2);
  QCOMPARE(preview0.value("pageIndex").toInt(), 0);
  const QString png0 = QUrl(preview0.value("imageUrl").toString()).toLocalFile();
  QVERIFY2(QFileInfo::exists(png0) && QFileInfo(png0).size() > 0, qPrintable(png0));
  QVERIFY(preview0.value("pageText").toString().contains(QStringLiteral("OFD 预览文本")));
  QVERIFY(preview0.value("text").toString().contains(QStringLiteral("OFD 预览文本")));

  const QVariantMap preview1 = svc.previewDocument(ofd, 1, 2000);
  QCOMPARE(preview1.value("mode").toString(), QStringLiteral("image"));
  QCOMPARE(preview1.value("pageIndex").toInt(), 1);
  QVERIFY(preview1.value("pageText").toString().contains(QStringLiteral("第二页内容")));
}

void TestDocumentService::ofd_rejectsImageOnlyAndEncrypted() {
  DocumentService svc;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Image-only layout page (no TextCode): must not pretend to have extracted text.
  const QString imageOnly = dir.filePath(QStringLiteral("scan.ofd"));
  QVERIFY(ZipMini::writeAllEntries(
      imageOnly,
      minimalOfdPackage(QStringLiteral("<ofd:ImageObject ID=\"20\" Boundary=\"0 0 210 297\" "
                                       "ResourceID=\"30\"/>"))));
  const QVariantMap imageRes = svc.convertDocument(imageOnly, dir.filePath(QStringLiteral("scan.txt")), {});
  QVERIFY(!imageRes.value("ok").toBool());
  QVERIFY2(imageRes.value("message").toString().contains(QStringLiteral("不含可提取的文字")),
           qPrintable(imageRes.value("message").toString()));

  // Glyph-index only text object: reported separately from "image-only".
  const QString glyphOnly = dir.filePath(QStringLiteral("glyph.ofd"));
  QVERIFY(ZipMini::writeAllEntries(
      glyphOnly,
      minimalOfdPackage(QStringLiteral("<ofd:TextObject ID=\"21\" Boundary=\"20 30 50 8\" "
                                       "Font=\"3\" Size=\"4\"/>"))));
  const QVariantMap glyphRes = svc.convertDocument(glyphOnly, dir.filePath(QStringLiteral("glyph.txt")), {});
  QVERIFY(!glyphRes.value("ok").toBool());
  QVERIFY2(glyphRes.value("message").toString().contains(QStringLiteral("字形索引")),
           qPrintable(glyphRes.value("message").toString()));

  // Encrypted packages: GM/T 0099 markers must be rejected before XML parsing (text & render targets).
  const QString encrypted = dir.filePath(QStringLiteral("encrypted.ofd"));
  QMap<QString, QByteArray> extra;
  extra.insert(QStringLiteral("decryptseed.dat"), QByteArrayLiteral("\x00\x01"));
  QVERIFY(ZipMini::writeAllEntries(encrypted,
                                   minimalOfdPackage(ofdTextObject(10, 20.0, 30.0, QStringLiteral("secret")), extra)));
  const QVariantMap encRes = svc.convertDocument(encrypted, dir.filePath(QStringLiteral("enc.txt")), {});
  QVERIFY(!encRes.value("ok").toBool());
  QVERIFY2(encRes.value("message").toString().contains(QStringLiteral("加密")),
           qPrintable(encRes.value("message").toString()));
  const QVariantMap encPdf = svc.convertDocument(encrypted, dir.filePath(QStringLiteral("enc.pdf")), {});
  QVERIFY(!encPdf.value("ok").toBool());
  QVERIFY2(encPdf.value("message").toString().contains(QStringLiteral("加密")),
           qPrintable(encPdf.value("message").toString()));

  // A ZIP without OFD.xml is not an OFD at all (previously it fell through to Office COM).
  const QString notOfd = dir.filePath(QStringLiteral("notofd.ofd"));
  QMap<QString, QByteArray> junk;
  junk.insert(QStringLiteral("readme.txt"), QByteArrayLiteral("not an ofd"));
  QVERIFY(ZipMini::writeAllEntries(notOfd, junk));
  const QVariantMap junkRes = svc.convertDocument(notOfd, dir.filePath(QStringLiteral("junk.txt")), {});
  QVERIFY(!junkRes.value("ok").toBool());
  QVERIFY2(junkRes.value("message").toString().contains(QStringLiteral("不是有效的 OFD")),
           qPrintable(junkRes.value("message").toString()));

  // Valid OFD now renders natively to PDF without Office/WPS.
  const QString ofd = dir.filePath(QStringLiteral("render.ofd"));
  QVERIFY(ZipMini::writeAllEntries(ofd, minimalOfdPackage(ofdTextObject(10, 20.0, 30.0, QStringLiteral("OFD PDF 渲染")))));
  const QString pdfPath = dir.filePath(QStringLiteral("render.pdf"));
  const QVariantMap pdfRes = svc.convertDocument(ofd, pdfPath, {});
  QVERIFY2(pdfRes.value("ok").toBool(), qPrintable(pdfRes.value("message").toString()));
  QVERIFY(QFileInfo(pdfPath).size() > 0);
}

void TestDocumentService::ofd_renderPdfAndImagesWithTemplatesAndSeals() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString ofd = dir.filePath(QStringLiteral("rich_invoice.ofd"));

  // Build an embedded blue PNG for ImageObject and a red PNG wrapped in DER for StampAnnot seal.
  QImage blueImg(32, 32, QImage::Format_RGB32);
  blueImg.fill(QColor(20, 90, 220));
  QByteArray bluePng;
  {
    QBuffer b(&bluePng);
    b.open(QIODevice::WriteOnly);
    QVERIFY(blueImg.save(&b, "PNG"));
  }

  QImage sealImg(40, 40, QImage::Format_ARGB32);
  sealImg.fill(QColor(215, 25, 25, 220));
  QByteArray sealPng;
  {
    QBuffer b(&sealPng);
    b.open(QIODevice::WriteOnly);
    QVERIFY(sealImg.save(&b, "PNG"));
  }
  // Wrap sealPng in a valid ASN.1 DER SEQUENCE -> OCTET STRING (like GM/T 0031 SignedValue).
  auto derLen = [](int len) {
    QByteArray out;
    if (len < 128) {
      out.append(static_cast<char>(len));
    } else if (len < 256) {
      out.append(static_cast<char>(0x81));
      out.append(static_cast<char>(len));
    } else {
      out.append(static_cast<char>(0x82));
      out.append(static_cast<char>((len >> 8) & 0xFF));
      out.append(static_cast<char>(len & 0xFF));
    }
    return out;
  };
  QByteArray octet;
  octet.append(static_cast<char>(0x04));
  octet.append(derLen(sealPng.size()));
  octet.append(sealPng);
  QByteArray derSeal;
  derSeal.append(static_cast<char>(0x30));
  derSeal.append(derLen(octet.size()));
  derSeal.append(octet);

  QMap<QString, QByteArray> files;
  files.insert(QStringLiteral("OFD.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<ofd:OFD xmlns:ofd=\"http://www.ofdspec.org/2016\" Version=\"1.0\" DocType=\"OFD\">"
                                 "<ofd:DocBody><ofd:DocInfo><ofd:DocID>INV2026</ofd:DocID>"
                                 "<ofd:Title>电子发票样例</ofd:Title></ofd:DocInfo>"
                                 "<ofd:DocRoot>Doc_0/Document.xml</ofd:DocRoot>"
                                 "<ofd:Signatures>Doc_0/Signs/Signatures.xml</ofd:Signatures>"
                                 "</ofd:DocBody></ofd:OFD>"));
  files.insert(QStringLiteral("Doc_0/Document.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<ofd:Document xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                                 "<ofd:CommonData><ofd:MaxUnitID>500</ofd:MaxUnitID>"
                                 "<ofd:PageArea><ofd:PhysicalBox>0 0 210 140</ofd:PhysicalBox></ofd:PageArea>"
                                 "<ofd:PublicRes>PublicRes.xml</ofd:PublicRes>"
                                 "<ofd:DocumentRes>DocumentRes.xml</ofd:DocumentRes>"
                                 "<ofd:TemplatePage ID=\"50\" BaseLoc=\"Templates/Tpl_0/Content.xml\"/>"
                                 "</ofd:CommonData><ofd:Pages>"
                                 "<ofd:Page ID=\"1\" BaseLoc=\"Pages/Page_0/Content.xml\"/>"
                                 "<ofd:Page ID=\"2\" BaseLoc=\"Pages/Page_1/Content.xml\"/>"
                                 "</ofd:Pages></ofd:Document>"));
  files.insert(QStringLiteral("Doc_0/PublicRes.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<ofd:Res xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                                 "<ofd:ColorSpaces><ofd:ColorSpace ID=\"1\" Type=\"RGB\"/></ofd:ColorSpaces>"
                                 "<ofd:DrawParams>"
                                 "<ofd:DrawParam ID=\"10\" LineWidth=\"0.8\"><ofd:StrokeColor Value=\"180 40 20\"/></ofd:DrawParam>"
                                 "<ofd:DrawParam ID=\"11\" Relative=\"10\"><ofd:FillColor Value=\"245 245 245\"/></ofd:DrawParam>"
                                 "</ofd:DrawParams>"
                                 "<ofd:Fonts><ofd:Font ID=\"3\" FontName=\"Noto Sans CJK SC\"/></ofd:Fonts>"
                                 "</ofd:Res>"));
  files.insert(QStringLiteral("Doc_0/DocumentRes.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<ofd:Res xmlns:ofd=\"http://www.ofdspec.org/2016\" BaseLoc=\"Res\">"
                                 "<ofd:MultiMedias><ofd:MultiMedia ID=\"30\" Type=\"Image\" Format=\"PNG\">"
                                 "<ofd:MediaFile>logo.png</ofd:MediaFile></ofd:MultiMedia></ofd:MultiMedias>"
                                 "</ofd:Res>"));
  files.insert(QStringLiteral("Doc_0/Res/logo.png"), bluePng);
  files.insert(QStringLiteral("Doc_0/Templates/Tpl_0/Content.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:Page xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                              "<ofd:Content><ofd:Layer ID=\"51\">"
                              "<ofd:PathObject ID=\"52\" Boundary=\"10 10 190 120\" DrawParam=\"11\" Fill=\"true\" Stroke=\"true\">"
                              "<ofd:AbbreviatedData>M 0 0 L 190 0 L 190 120 L 0 120 C</ofd:AbbreviatedData></ofd:PathObject>"
                              "<ofd:TextObject ID=\"53\" Boundary=\"50 15 110 10\" Font=\"3\" Size=\"6\">"
                              "<ofd:TextCode X=\"0\" Y=\"6\">增值税电子普通发票</ofd:TextCode></ofd:TextObject>"
                              "</ofd:Layer></ofd:Content></ofd:Page>")
                   .toUtf8());
  files.insert(QStringLiteral("Doc_0/Pages/Page_0/Content.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:Page xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                              "<ofd:Template TemplateID=\"50\" ZOrder=\"Background\"/>"
                              "<ofd:Content><ofd:Layer ID=\"100\">"
                              "<ofd:ImageObject ID=\"101\" Boundary=\"15 15 20 20\" CTM=\"20 0 0 20 0 0\" ResourceID=\"30\"/>"
                              "<ofd:PageBlock ID=\"102\" CTM=\"1 0 0 1 15 45\">"
                              "<ofd:TextObject ID=\"103\" Boundary=\"0 0 120 8\" Font=\"3\" Size=\"4.5\">"
                              "<ofd:TextCode X=\"0\" Y=\"4.5\" DeltaX=\"g 3 4.5\">金额合计</ofd:TextCode>"
                              "</ofd:TextObject></ofd:PageBlock>"
                              "</ofd:Layer></ofd:Content></ofd:Page>")
                   .toUtf8());
  files.insert(QStringLiteral("Doc_0/Pages/Page_1/Content.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:Page xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                              "<ofd:Content><ofd:Layer ID=\"200\">"
                              "<ofd:TextObject ID=\"201\" Boundary=\"20 20 100 8\" Font=\"3\" Size=\"5\">"
                              "<ofd:TextCode X=\"0\" Y=\"5\">附件明细页</ofd:TextCode></ofd:TextObject>"
                              "<ofd:TextObject ID=\"202\" Boundary=\"20 50 6 30\" Font=\"3\" Size=\"4\">"
                              "<ofd:TextCode X=\"0\" Y=\"4\" DeltaY=\"8 8\">购买方</ofd:TextCode></ofd:TextObject>"
                              "</ofd:Layer></ofd:Content></ofd:Page>")
                   .toUtf8());
  files.insert(QStringLiteral("Doc_0/Signs/Signatures.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<ofd:Signatures xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                                 "<ofd:Signature ID=\"1\" Type=\"Seal\" BaseLoc=\"Sign_0/Signature.xml\"/>"
                                 "</ofd:Signatures>"));
  files.insert(QStringLiteral("Doc_0/Signs/Sign_0/Signature.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<ofd:Signature xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                                 "<ofd:SignedInfo>"
                                 "<ofd:StampAnnot ID=\"1\" PageRef=\"1\" Boundary=\"140 80 35 35\"/>"
                                 "</ofd:SignedInfo>"
                                 "<ofd:SignedValue>SignedValue.dat</ofd:SignedValue>"
                                 "</ofd:Signature>"));
  files.insert(QStringLiteral("Doc_0/Signs/Sign_0/SignedValue.dat"), derSeal);
  QVERIFY(ZipMini::writeAllEntries(ofd, files));

  DocumentService svc;
  // Text extraction must include template text as well as PageBlock text.
  const QString txtPath = dir.filePath(QStringLiteral("rich.txt"));
  QVERIFY2(svc.convertDocument(ofd, txtPath, {}).value("ok").toBool(), "OFD 模板文本提取失败");
  const QString extracted = readFileText(txtPath);
  QVERIFY2(extracted.contains(QStringLiteral("增值税电子普通发票")), qPrintable(extracted));
  QVERIFY2(extracted.contains(QStringLiteral("金额合计")), qPrintable(extracted));
  QVERIFY2(extracted.contains(QStringLiteral("附件明细页")), qPrintable(extracted));

  // Export OFD -> PDF (multi-page vector+text+image+seal PDF)
  const QString pdfPath = dir.filePath(QStringLiteral("rich.pdf"));
  const QVariantMap pdfRes = svc.convertDocument(ofd, pdfPath, {});
  QVERIFY2(pdfRes.value("ok").toBool(), qPrintable(pdfRes.value("message").toString()));
  QVERIFY(QFileInfo(pdfPath).size() > 0);
#ifdef FFCHAN_HAS_QT_PDF
  {
    QPdfDocument pdf;
    QCOMPARE(pdf.load(pdfPath), QPdfDocument::Error::None);
    QCOMPARE(pdf.pageCount(), 2);
  }
#endif

  // Export OFD -> per-page PNG with custom indexed naming
  const QVariantMap imgRes = svc.convertDocument(
      ofd, dir.filePath(QStringLiteral("page.png")),
      {{QStringLiteral("dpi"), 150},
       {QStringLiteral("stitchLongImage"), false},
       {QStringLiteral("pageIndexRegex"), QStringLiteral("$")},
       {QStringLiteral("pageIndexReplace"), QStringLiteral("_{n:02d}")}});
  QVERIFY2(imgRes.value("ok").toBool(), qPrintable(imgRes.value("message").toString()));
  const QImage p1(dir.filePath(QStringLiteral("page_01.png")));
  const QImage p2(dir.filePath(QStringLiteral("page_02.png")));
  QVERIFY(!p1.isNull() && p1.width() > 200);
  QVERIFY(!p2.isNull() && p2.width() > 200);
  // Check that the blue logo ImageObject (around x=15..35mm, y=15..35mm) and red seal (x=140..175mm, y=80..115mm) rendered.
  const QRgb logoPx = p1.pixel(qRound(25.0 * 150.0 / 25.4), qRound(25.0 * 150.0 / 25.4));
  QVERIFY2(qBlue(logoPx) > qRed(logoPx) + 50, "ImageObject CTM 区域未渲染出蓝色图标");
  const QRgb sealPx = p1.pixel(qRound(157.0 * 150.0 / 25.4), qRound(97.0 * 150.0 / 25.4));
  QVERIFY2(qRed(sealPx) > qBlue(sealPx) + 50, "StampAnnot 电子印章未渲染出红色印章");

  // Vertical DeltaY-only text ("购买方" at x=20..25, y=50..72) must stack vertically without horizontal drift.
  auto hasDarkInk = [&](const QImage &img, double x0Mm, double x1Mm, double y0Mm, double y1Mm) {
    const int x0 = qMax(0, qRound(x0Mm * 150.0 / 25.4));
    const int x1 = qMin(img.width() - 1, qRound(x1Mm * 150.0 / 25.4));
    const int y0 = qMax(0, qRound(y0Mm * 150.0 / 25.4));
    const int y1 = qMin(img.height() - 1, qRound(y1Mm * 150.0 / 25.4));
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        const QRgb c = img.pixel(x, y);
        if (qRed(c) < 200 || qGreen(c) < 200 || qBlue(c) < 200)
          return true;
      }
    }
    return false;
  };
  QVERIFY2(hasDarkInk(p2, 20.0, 25.5, 65.0, 72.0), "垂直 DeltaY 文字第三字未在正下方渲染");
  QVERIFY2(!hasDarkInk(p2, 27.5, 36.0, 65.0, 72.0), "垂直 DeltaY 文字发生水平漂移");
}

void TestDocumentService::ofd_roundTripFromTextAndPdf() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  DocumentService svc;

  // Markdown -> OFD -> Preview + TXT + PDF
  const QString mdOfd = dir.filePath(QStringLiteral("from_md.ofd"));
  const QVariantMap mdRes = svc.convertDocument(fixture("sample.md"), mdOfd, {});
  QVERIFY2(mdRes.value("ok").toBool(), qPrintable(mdRes.value("message").toString()));
  QVERIFY(looksLikeZip(mdOfd));
  const QVariantMap prev = svc.previewDocument(mdOfd, 0, 2000);
  QCOMPARE(prev.value("mode").toString(), QStringLiteral("image"));
  QVERIFY(prev.value("pageText").toString().contains(QStringLiteral("FFChan")));

  const QString backTxt = dir.filePath(QStringLiteral("from_md_back.txt"));
  QVERIFY(svc.convertDocument(mdOfd, backTxt, {}).value("ok").toBool());
  QVERIFY(readFileText(backTxt).contains(QStringLiteral("中文段落测试")));

  // PDF -> OFD -> PNG
  const QString srcPdf = dir.filePath(QStringLiteral("src.pdf"));
  writePdfForProbe(srcPdf, true);
  const QString pdfOfd = dir.filePath(QStringLiteral("from_pdf.ofd"));
  const QVariantMap pdf2ofd = svc.convertDocument(srcPdf, pdfOfd, {});
  QVERIFY2(pdf2ofd.value("ok").toBool(), qPrintable(pdf2ofd.value("message").toString()));
  QVERIFY(looksLikeZip(pdfOfd));
  const QString ofdPng = dir.filePath(QStringLiteral("from_pdf_ofd.png"));
  QVERIFY(svc.convertDocument(pdfOfd, ofdPng, {{QStringLiteral("dpi"), 120}}).value("ok").toBool());
  QVERIFY(!QImage(ofdPng).isNull());
}

void TestDocumentService::pdf_scannedFailsFastBeforeOffice() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString scanned = dir.filePath(QStringLiteral("scanned.pdf"));
  writePdfForProbe(scanned, false);
  DocumentService svc;
  QElapsedTimer timer;
  timer.start();
  const QVariantMap res = svc.convertDocument(scanned, dir.filePath(QStringLiteral("scanned.txt")), {});
  QVERIFY2(!res.value("ok").toBool(), "扫描件 PDF 不应被当作可提取文本");
  QVERIFY2(res.value("message").toString().contains(QStringLiteral("文本层")),
           qPrintable(res.value("message").toString()));
  QVERIFY2(timer.elapsed() < 15000, "扫描件 PDF 必须在启动 Office/LibreOffice 前快速失败");
}

void TestDocumentService::pdf_textLayerStillConverts() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString pdf = dir.filePath(QStringLiteral("text.pdf"));
  writePdfForProbe(pdf, true);
  DocumentService svc;
  const QVariantMap res = svc.convertDocument(pdf, dir.filePath(QStringLiteral("text.txt")), {});
  QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("message").toString()));
  QVERIFY(readFileText(dir.filePath(QStringLiteral("text.txt"))).contains(QStringLiteral("FFChan")));
}

void TestDocumentService::toolOutput_cleansPowerShellClixml() {
  const QString raw = QStringLiteral(
      "#< CLIXML\n"
      "<Objs Version=\"1.1.0.1\" xmlns=\"http://schemas.microsoft.com/powershell/2004/04\">"
      "<Obj S=\"progress\" RefId=\"0\"><TN RefId=\"0\"><T>System.Object</T></TN></Obj>"
      "<Obj S=\"error\" RefId=\"0\"><S S=\"Error\">Documents.Open 失败_x000D__x000A_文件已损坏</S></Obj>"
      "</Objs>");
  const QString cleaned = FFChan::cleanEngineOutput(raw);
  QCOMPARE(cleaned, QStringLiteral("Documents.Open 失败\n文件已损坏"));

  // Plain stderr must pass through (trimmed) and long output must be capped.
  QCOMPARE(FFChan::cleanEngineOutput(QStringLiteral("  libreoffice: error  \n")),
           QStringLiteral("libreoffice: error"));
  const QString capped = FFChan::cleanEngineOutput(QStringLiteral("abc").repeated(100), 10);
  QCOMPARE(capped, QStringLiteral("abcabcabca…"));
}

QTEST_MAIN(TestDocumentService)
#include "tst_document_service.moc"
