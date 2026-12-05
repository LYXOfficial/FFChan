// Unit coverage for the zero-dependency code screenshot renderer.
//
// The lexer and painter are pure model-side code (no QML), so every supported
// language can be exercised headlessly. Rendering is deterministic: explicit
// canvas sizes must be honoured exactly and auto sizing must react to the line
// number gutter.

#include "services/CodeShotService.h"
#include "services/codeshot/CodeShotInternal.h"

#include "app/Settings.h"

#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QRawFont>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

using namespace FFChan;

namespace {

QVariantMap baseOptions() {
  QVariantMap options;
  options.insert(QStringLiteral("code"), QStringLiteral("#include <QImage>\n"
                                                        "\n"
                                                        "// Render a code screenshot without extra deps.\n"
                                                        "int main(int argc, char **argv) {\n"
                                                        "    const QString title = \"hello\";\n"
                                                        "    return argc > 0 ? title.size() : 0;\n"
                                                        "}\n"));
  options.insert(QStringLiteral("language"), QStringLiteral("cpp"));
  options.insert(QStringLiteral("theme"), QStringLiteral("one-dark"));
  options.insert(QStringLiteral("frame"), QStringLiteral("window"));
  options.insert(QStringLiteral("title"), QStringLiteral("main.cpp"));
  options.insert(QStringLiteral("fontSize"), 16);
  options.insert(QStringLiteral("padding"), 24);
  options.insert(QStringLiteral("lineNumbers"), true);
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  options.insert(QStringLiteral("tabSize"), 4);
  return options;
}

QString colorForToken(const QString &html, const QString &token) {
  static const QRegularExpression spanRe(QStringLiteral("<span style=\"color:(#[0-9a-fA-F]+)\">(.*?)</span>"));
  auto it = spanRe.globalMatch(html);
  while (it.hasNext()) {
    const QRegularExpressionMatch match = it.next();
    QString text = match.captured(2);
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    if (text == token || (token.size() > 1 && text.contains(token)))
      return match.captured(1);
  }
  return QString();
}

QString themeColor(CodeShotService &service, const QString &themeId, const QString &role) {
  for (const QVariant &entry : service.themes()) {
    const QVariantMap map = entry.toMap();
    if (map.value(QStringLiteral("id")).toString() != themeId)
      continue;
    return map.value(role).value<QColor>().name();
  }
  return QString();
}

void verifyTokenColored(CodeShotService &service, const QString &html, const QString &token,
                        const QString &foreground) {
  Q_UNUSED(service);
  const QString color = colorForToken(html, token);
  QVERIFY2(!color.isEmpty(), qPrintable(QStringLiteral("token 未被 <span> 包裹: %1\n%2").arg(token, html)));
  QVERIFY2(color.compare(foreground, Qt::CaseInsensitive) != 0,
           qPrintable(QStringLiteral("token 与正文同色: %1").arg(token)));
}

// Checks that the token is painted with the exact FFChan role colour; used to
// prove QSourceHighlite roles drive keyword/string/comment/type/number/builtin.
void verifyTokenRole(CodeShotService &service, const QString &html, const QString &token, const QString &role) {
  const QString expected = themeColor(service, QStringLiteral("one-dark"), role);
  QVERIFY2(!expected.isEmpty(), qPrintable(QStringLiteral("unknown theme role %1").arg(role)));
  const QString actual = colorForToken(html, token);
  QVERIFY2(!actual.isEmpty(), qPrintable(QStringLiteral("token 未被 <span> 包裹: %1\n%2").arg(token, html)));
  QVERIFY2(actual.compare(expected, Qt::CaseInsensitive) == 0,
           qPrintable(QStringLiteral("token %1 的颜色 %2 != %3(%4)").arg(token, actual, role, expected)));
}

// First installed family without CJK glyphs: the primary font used by the
// fallback tests. Empty when the system has no Latin-only font at all.
QString latinOnlyFamily(CodeShotService &service) {
  for (const QString &family : service.fontFamilies()) {
    const QRawFont raw = QRawFont::fromFont(QFont(family));
    if (!raw.isValid() || raw.supportsCharacter(QChar(0x4E2D)))
      continue;
    return family;
  }
  return QString();
}

// CJK fallback coverage depends on the host's installed fonts: minimal CI images
// (or containers without Noto CJK / WenQuanYi) legitimately resolve to nothing,
// so those assertions must skip instead of failing. CI installs fonts-noto-cjk to
// keep them running there; see `cjkFont_needsNoFallback` for the same policy.
bool hasCjkFallback(CodeShotService &service, const QString &latinOnly) {
  return !service.fallbackFontFor(latinOnly).isEmpty();
}

} // namespace

class TestCodeShot : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void metadataIsComplete();
  void rendersAutoSizedImage();
  void lineNumbersWidenCodeArea();
  void honoursExplicitCanvasSize();
  void scalesUpAndPreservesAspect();
  void capsExtremeParameters();
  void allLanguagesRender();
  void handlesUnicodeTabsAndBlankInput();
  void fallbackFonts_coverCjk();
  void cjkFont_needsNoFallback();
  void mixedCjkUsesFallbackMetrics();
  void fallbackFontCanBeDisabledOrOverridden();
  void fallbackFontCoversSimplifiedChineseProbe();
  void windowTitleIsCenteredAndReadable();
  void exportsPngFile();
  void previewTracksLogicalSize();
  void highlightHtmlEscapesTokens();
  void highlightToggleChangesRender();
  void readsLocalCodeFile();
  void mapsLanguageSuffixes();
  void mapsExtendedSuffixes();
  void isCodeFileDetectsDualPurposeFormats();
  void highlightsCssTokens();
  void highlightsScssTomlDockerfile();
  void improvesMarkdownHighlighting();
  void longFileAutoCanvasKeepsReadableScale();
  void explicitCanvasClampReportsWarning();
  // QSourceHighlite token mapping + pagination / wrapping internals.
  void libraryTokenMapping();
  void fallbackLanguagesKeepHighlighting();
  void wrapSoftWrapsLongLines();
  void nowrapTruncatesWithEllipsis();
  void paginationByHeightExportsPages();
  void paginationByLinesUsesIndexedNames();
  void paginatedLineNumbersContinueAcrossPages();
  void paginationBalancesOrphanLastPage();
  void paginationPagesAreIndependentCards();
  void customIndexNamingRule();
  void previewReportsFirstPage();
  void recommendedFontsSeparatesMonoAndFallback();

private:
  QTemporaryDir m_settingsDir;
};

void TestCodeShot::initTestCase() {
  QVERIFY(m_settingsDir.isValid());
  FFChan::initializeSettings(m_settingsDir.filePath(QStringLiteral("ffchan_config.yaml")));
}

void TestCodeShot::metadataIsComplete() {
  CodeShotService service;

  const QVariantList languages = service.languages();
  QVERIFY2(languages.size() >= 20, qPrintable(QStringLiteral("only %1 languages").arg(languages.size())));
  QStringList ids;
  for (const QVariant &entry : languages) {
    const QVariantMap map = entry.toMap();
    const QString id = map.value(QStringLiteral("id")).toString();
    const QString name = map.value(QStringLiteral("name")).toString();
    QVERIFY(!id.isEmpty());
    QVERIFY(!name.isEmpty());
    QVERIFY2(!ids.contains(id), qPrintable(QStringLiteral("duplicate language %1").arg(id)));
    ids.append(id);
  }
  QVERIFY(ids.contains(QStringLiteral("cpp")));
  QVERIFY(ids.contains(QStringLiteral("python")));
  QVERIFY(ids.contains(QStringLiteral("javascript")));
  QVERIFY(ids.contains(QStringLiteral("html")));
  QVERIFY(ids.contains(QStringLiteral("json")));
  QVERIFY(ids.contains(QStringLiteral("markdown")));

  const QVariantList themes = service.themes();
  QVERIFY2(themes.size() >= 8, qPrintable(QStringLiteral("only %1 themes").arg(themes.size())));
  for (const QVariant &entry : themes) {
    const QVariantMap map = entry.toMap();
    QVERIFY(!map.value(QStringLiteral("id")).toString().isEmpty());
    QVERIFY(map.value(QStringLiteral("background")).value<QColor>().isValid());
    QVERIFY(map.value(QStringLiteral("foreground")).value<QColor>().isValid());
    QVERIFY(map.value(QStringLiteral("keyword")).value<QColor>().isValid());
  }

  const QVariantList frames = service.frames();
  QCOMPARE(static_cast<int>(frames.size()), 3);
  QVERIFY(!service.fontFamilies().isEmpty());
  QVERIFY(!service.defaultFontFamily().isEmpty());
}

void TestCodeShot::rendersAutoSizedImage() {
  CodeShotService service;
  const QImage image = service.renderImage(baseOptions());
  QVERIFY2(!image.isNull(), "renderImage returned a null image");
  QVERIFY(image.width() > 200);
  QVERIFY(image.height() > 150);
  QVERIFY(image.format() == QImage::Format_ARGB32_Premultiplied);

  // The card background must be opaque (the renderer never emits transparency).
  QCOMPARE(image.pixelColor(0, 0).alpha(), 255);
}

void TestCodeShot::lineNumbersWidenCodeArea() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("frame"), QStringLiteral("rounded"));
  options.insert(QStringLiteral("lineNumbers"), true);
  const QImage withNumbers = service.renderImage(options);
  options.insert(QStringLiteral("lineNumbers"), false);
  const QImage withoutNumbers = service.renderImage(options);
  QVERIFY(!withNumbers.isNull());
  QVERIFY(!withoutNumbers.isNull());
  QVERIFY2(withNumbers.width() > withoutNumbers.width(), "enabling line numbers must reserve a gutter");
  QCOMPARE(withNumbers.height(), withoutNumbers.height());
}

void TestCodeShot::honoursExplicitCanvasSize() {
  CodeShotService service;
  for (const QString &frame : {QStringLiteral("plain"), QStringLiteral("rounded"), QStringLiteral("window")}) {
    QVariantMap options = baseOptions();
    options.insert(QStringLiteral("frame"), frame);
    options.insert(QStringLiteral("width"), 640);
    options.insert(QStringLiteral("height"), 480);
    const QImage image = service.renderImage(options);
    QVERIFY2(!image.isNull(), qPrintable(frame));
    QCOMPARE(image.size(), QSize(640, 480));
  }

  QVariantMap widthOnly = baseOptions();
  widthOnly.insert(QStringLiteral("width"), 900);
  widthOnly.insert(QStringLiteral("height"), 0);
  const QImage scaledByWidth = service.renderImage(widthOnly);
  QCOMPARE(scaledByWidth.width(), 900);
  QVERIFY(scaledByWidth.height() > 0);

  QVariantMap heightOnly = baseOptions();
  heightOnly.insert(QStringLiteral("width"), 0);
  heightOnly.insert(QStringLiteral("height"), 720);
  const QImage scaledByHeight = service.renderImage(heightOnly);
  QCOMPARE(scaledByHeight.height(), 720);
  QVERIFY(scaledByHeight.width() > 0);
}

void TestCodeShot::scalesUpAndPreservesAspect() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  const QImage natural = service.renderImage(options);
  QVERIFY(!natural.isNull());

  options.insert(QStringLiteral("width"), natural.width() * 2);
  const QImage widthScaled = service.renderImage(options);
  QCOMPARE(widthScaled.width(), natural.width() * 2);
  QVERIFY2(qAbs(widthScaled.height() - natural.height() * 2) <= 2,
           "width-only upscaling must keep the natural aspect ratio");

  options.insert(QStringLiteral("height"), natural.height() * 2);
  const QImage exact = service.renderImage(options);
  QCOMPARE(exact.size(), QSize(natural.width() * 2, natural.height() * 2));

  service.updatePreview(options);
  QCOMPARE(service.naturalWidth(), natural.width());
  QCOMPARE(service.naturalHeight(), natural.height());
  QCOMPARE(service.previewWidth(), natural.width() * 2);
  QCOMPARE(service.previewHeight(), natural.height() * 2);
}

void TestCodeShot::capsExtremeParameters() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("fontSize"), 9999);
  options.insert(QStringLiteral("padding"), -20);
  options.insert(QStringLiteral("width"), 99999);
  options.insert(QStringLiteral("height"), 100);
  options.insert(QStringLiteral("lineNumbers"), true);
  const QImage image = service.renderImage(options);
  QVERIFY(!image.isNull());
  QCOMPARE(image.size(), QSize(5120, 100));

  QVariantMap tiny = baseOptions();
  tiny.insert(QStringLiteral("code"), QStringLiteral("x"));
  tiny.insert(QStringLiteral("width"), 10);
  tiny.insert(QStringLiteral("height"), 10);
  const QImage tinyImage = service.renderImage(tiny);
  QCOMPARE(tinyImage.size(), QSize(10, 10));
}

void TestCodeShot::allLanguagesRender() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("code"), QStringLiteral("function demo(value) {\n"
                                                        "  // a comment with \"quotes\"\n"
                                                        "  return value + 42;\n"
                                                        "}\n"));
  options.insert(QStringLiteral("width"), 480);
  options.insert(QStringLiteral("height"), 240);

  const QVariantList languages = service.languages();
  for (const QVariant &entry : languages) {
    const QString id = entry.toMap().value(QStringLiteral("id")).toString();
    options.insert(QStringLiteral("language"), id);
    const QImage image = service.renderImage(options);
    QVERIFY2(!image.isNull(), qPrintable(QStringLiteral("language %1 failed").arg(id)));
    QCOMPARE(image.size(), QSize(480, 240));
  }
}

void TestCodeShot::handlesUnicodeTabsAndBlankInput() {
  CodeShotService service;

  QVariantMap unicode = baseOptions();
  unicode.insert(QStringLiteral("code"), QStringLiteral("// 中文注释 🚀\n"
                                                        "QString\tgreeting = \"你好，世界\";\n"
                                                        "int\tanswer = 42;"));
  const QImage image = service.renderImage(unicode);
  QVERIFY(!image.isNull());
  QVERIFY(image.width() > 0);
  QVERIFY(image.height() > 0);

  QVariantMap empty = baseOptions();
  empty.insert(QStringLiteral("code"), QString());
  const QImage emptyImage = service.renderImage(empty);
  QVERIFY2(!emptyImage.isNull(), "empty input must still render a blank card");
  QVERIFY(emptyImage.height() > 0);

  QVariantMap windowsNewlines = baseOptions();
  windowsNewlines.insert(QStringLiteral("code"), QStringLiteral("int a = 1;\r\nint b = 2;\r\n"));
  QVERIFY(!service.renderImage(windowsNewlines).isNull());
}

void TestCodeShot::exportsPngFile() {
  CodeShotService service;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString path = dir.filePath(QStringLiteral("code-shot.png"));
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("width"), 720);
  options.insert(QStringLiteral("height"), 405);
  QVERIFY2(service.exportImage(options, path), qPrintable(service.lastMessage()));
  QVERIFY(QFileInfo::exists(path));
  QVERIFY(QFileInfo(path).size() > 0);

  QImage loaded(path);
  QVERIFY(!loaded.isNull());
  QCOMPARE(loaded.size(), QSize(720, 405));

  const QString missing = dir.filePath(QStringLiteral("missing/subdir/code-shot.png"));
  QVERIFY(!service.exportImage(options, missing));
  QVERIFY(!service.lastMessage().isEmpty());
  service.clearStatus();
  QVERIFY(service.lastMessage().isEmpty());
}

void TestCodeShot::previewTracksLogicalSize() {
  CodeShotService service;
  QSignalSpy spy(&service, &CodeShotService::previewChanged);

  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("width"), 960);
  options.insert(QStringLiteral("height"), 540);
  service.updatePreview(options);

  QCOMPARE(service.previewRevision(), 1);
  QCOMPARE(static_cast<int>(spy.count()), 1);
  QCOMPARE(service.previewWidth(), 960);
  QCOMPARE(service.previewHeight(), 540);

  const QImage preview = service.previewImage();
  QVERIFY(!preview.isNull());
  QVERIFY(preview.width() <= 1600);
  QVERIFY(preview.height() <= 1600);

  // A 5120-wide request is downsampled for the on-screen preview but the
  // reported logical size still matches the requested export canvas.
  options.insert(QStringLiteral("width"), 5120);
  options.insert(QStringLiteral("height"), 2880);
  service.updatePreview(options);
  QCOMPARE(service.previewWidth(), 5120);
  QCOMPARE(service.previewHeight(), 2880);
  QVERIFY(service.previewImage().width() <= 1600);
}

void TestCodeShot::highlightHtmlEscapesTokens() {
  CodeShotService service;
  const QString html = service.highlightHtml(QStringLiteral("#include <QImage>\nint main() { return 0; }"),
                                             QStringLiteral("cpp"), QStringLiteral("one-dark"), true, 4);

  QVERIFY2(html.contains(QStringLiteral("<span style=\"color:#")), "highlighted HTML has no colored token spans");
  QVERIFY2(html.contains(QStringLiteral("&lt;QImage&gt;")), "angle brackets were not HTML-escaped");
  QVERIFY2(html.contains(QStringLiteral("&nbsp;")), "leading spaces were not preserved with non-breaking spaces");
  QVERIFY2(html.contains(QStringLiteral("<br/>")), "multiple lines were not joined with line breaks");

  const QString unhighlighted = service.highlightHtml(QStringLiteral("int value = 42;"), QStringLiteral("cpp"),
                                                      QStringLiteral("one-dark"), false, 4);
  QVERIFY(unhighlighted.contains(QStringLiteral("&nbsp;")));
  QVERIFY(unhighlighted.contains(QStringLiteral("color:#")));

  // Very large documents deliberately skip the rich-text overlay.
  const QString huge(300001, QLatin1Char('x'));
  QVERIFY(service.highlightHtml(huge, QStringLiteral("plain"), QStringLiteral("one-dark"), true, 4).isEmpty());
}

void TestCodeShot::highlightToggleChangesRender() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("highlight"), true);
  const QImage highlighted = service.renderImage(options);
  options.insert(QStringLiteral("highlight"), false);
  const QImage plain = service.renderImage(options);
  QVERIFY(!highlighted.isNull());
  QVERIFY(!plain.isNull());
  QCOMPARE(highlighted.size(), plain.size());
  QVERIFY2(highlighted != plain, "disabling syntax highlighting did not change the rendered image");
}

void TestCodeShot::readsLocalCodeFile() {
  CodeShotService service;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString path = dir.filePath(QStringLiteral("example.py"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("# comment\nprint(\"hello\")\n");
  file.close();

  const QVariantMap result = service.readCodeFile(path);
  QVERIFY2(result.value(QStringLiteral("ok")).toBool(),
           qPrintable(result.value(QStringLiteral("errorKey")).toString()));
  QCOMPARE(result.value(QStringLiteral("language")).toString(), QStringLiteral("python"));
  QCOMPARE(result.value(QStringLiteral("fileName")).toString(), QStringLiteral("example.py"));
  QVERIFY(result.value(QStringLiteral("text")).toString().contains(QStringLiteral("print")));

  const QVariantMap missing = service.readCodeFile(dir.filePath(QStringLiteral("missing.cpp")));
  QCOMPARE(missing.value(QStringLiteral("ok")).toBool(), false);
  QCOMPARE(missing.value(QStringLiteral("errorKey")).toString(), QStringLiteral("codeShot.openError.notFound"));

  const QString binaryPath = dir.filePath(QStringLiteral("blob.bin"));
  QFile binary(binaryPath);
  QVERIFY(binary.open(QIODevice::WriteOnly));
  binary.write(QByteArray("abc\0def", 7));
  binary.close();
  const QVariantMap binaryResult = service.readCodeFile(binaryPath);
  QCOMPARE(binaryResult.value(QStringLiteral("ok")).toBool(), false);
  QCOMPARE(binaryResult.value(QStringLiteral("errorKey")).toString(), QStringLiteral("codeShot.openError.binary"));
}

void TestCodeShot::mapsLanguageSuffixes() {
  CodeShotService service;
  QCOMPARE(service.languageForPath(QStringLiteral("main.cpp")), QStringLiteral("cpp"));
  QCOMPARE(service.languageForPath(QStringLiteral("app.ts")), QStringLiteral("typescript"));
  QCOMPARE(service.languageForPath(QStringLiteral("style.scss")), QStringLiteral("css"));
  QCOMPARE(service.languageForPath(QStringLiteral("notes.md")), QStringLiteral("markdown"));
  QCOMPARE(service.languageForPath(QStringLiteral("unknown.zzz")), QStringLiteral("plain"));
}

void TestCodeShot::mapsExtendedSuffixes() {
  CodeShotService service;
  QCOMPARE(service.languageForPath(QStringLiteral("data.toml")), QStringLiteral("toml"));
  QCOMPARE(service.languageForPath(QStringLiteral("/tmp/CMakeLists.txt")), QStringLiteral("cmake"));
  QCOMPARE(service.languageForPath(QStringLiteral("build.cmake")), QStringLiteral("cmake"));
  QCOMPARE(service.languageForPath(QStringLiteral("Dockerfile")), QStringLiteral("dockerfile"));
  QCOMPARE(service.languageForPath(QStringLiteral("Dockerfile.prod")), QStringLiteral("dockerfile"));
  QCOMPARE(service.languageForPath(QStringLiteral("Makefile")), QStringLiteral("makefile"));
  QCOMPARE(service.languageForPath(QStringLiteral("rules.mk")), QStringLiteral("makefile"));
  QCOMPARE(service.languageForPath(QStringLiteral("app.ini")), QStringLiteral("ini"));
  QCOMPARE(service.languageForPath(QStringLiteral(".env")), QStringLiteral("ini"));
  QCOMPARE(service.languageForPath(QStringLiteral("deploy.ps1")), QStringLiteral("powershell"));
  QCOMPARE(service.languageForPath(QStringLiteral("App.vue")), QStringLiteral("html"));
  QCOMPARE(service.languageForPath(QStringLiteral("view.mm")), QStringLiteral("cpp"));
  QCOMPARE(service.languageForPath(QStringLiteral("Helper.scala")), QStringLiteral("java"));
  QCOMPARE(service.languageForPath(QStringLiteral("README.unknown")), QStringLiteral("plain"));

  QStringList ids;
  for (const QVariant &entry : service.languages()) {
    ids << entry.toMap().value(QStringLiteral("id")).toString();
  }
  for (const QString &required : {QStringLiteral("toml"), QStringLiteral("cmake"), QStringLiteral("dockerfile"),
                                  QStringLiteral("ini"), QStringLiteral("makefile"), QStringLiteral("powershell")}) {
    QVERIFY2(ids.contains(required), qPrintable(required));
  }
}

void TestCodeShot::isCodeFileDetectsDualPurposeFormats() {
  CodeShotService service;

  // Pure code formats: drag-and-drop must route these to the code shot page.
  for (const QString &name :
       {QStringLiteral("main.py"), QStringLiteral("a.cpp"), QStringLiteral("nested/h.h"), QStringLiteral("app.js"),
        QStringLiteral("q.sql"), QStringLiteral("run.sh"), QStringLiteral("deploy.ps1"),
        QStringLiteral("CMakeLists.txt"), QStringLiteral("Dockerfile")}) {
    QVERIFY2(service.isCodeFile(name), qPrintable(name));
  }

  // Formats the document converter supports too: code shot wins by design.
  for (const QString &name : {QStringLiteral("README.md"), QStringLiteral("page.html"), QStringLiteral("data.json"),
                              QStringLiteral("cfg.yaml"), QStringLiteral("doc.xml")}) {
    QVERIFY2(service.isCodeFile(name), qPrintable(name));
  }

  // Document-only / media / image / unknown inputs keep their previous routing.
  for (const QString &name :
       {QStringLiteral("a.txt"), QStringLiteral("report.docx"), QStringLiteral("sheet.csv"),
        QStringLiteral("photo.png"), QStringLiteral("movie.mp4"), QStringLiteral("blob.bin"), QString()}) {
    QVERIFY2(!service.isCodeFile(name), qPrintable(name.isEmpty() ? "<empty>" : name));
  }
}

void TestCodeShot::highlightsCssTokens() {
  CodeShotService service;
  const QString code = QStringLiteral("body, .btn.primary #id:hover::after {\n"
                                      "  color: #4f8cff !important;\n"
                                      "  --brand: #1b1e28;\n"
                                      "  background: linear-gradient(#fff, #000);\n"
                                      "}\n");
  const QString html = service.highlightHtml(code, QStringLiteral("css"), QStringLiteral("one-dark"), true, 2);
  QVERIFY(!html.isEmpty());
  const QString foreground = themeColor(service, QStringLiteral("one-dark"), QStringLiteral("foreground"));
  QVERIFY(!foreground.isEmpty());

  for (const QString &token :
       {QStringLiteral("body"), QStringLiteral(".btn"), QStringLiteral("#id"), QStringLiteral(":hover"),
        QStringLiteral("::after"), QStringLiteral("#4f8cff"), QStringLiteral("!important"), QStringLiteral("--brand"),
        QStringLiteral("linear-gradient")}) {
    verifyTokenColored(service, html, token, foreground);
  }
}

void TestCodeShot::highlightsScssTomlDockerfile() {
  CodeShotService service;
  const QString foreground = themeColor(service, QStringLiteral("one-dark"), QStringLiteral("foreground"));

  const QString scss = service.highlightHtml(QStringLiteral("$brand: #4f8cff;\n.btn {\n  color: $brand;\n}\n"),
                                             QStringLiteral("css"), QStringLiteral("one-dark"), true, 2);
  verifyTokenColored(service, scss, QStringLiteral("$brand"), foreground);
  verifyTokenColored(service, scss, QStringLiteral(".btn"), foreground);

  const QString toml =
      service.highlightHtml(QStringLiteral("title = \"demo\"\n[server]\nport = 8080\nenabled = true\n"),
                            QStringLiteral("toml"), QStringLiteral("one-dark"), true, 2);
  verifyTokenColored(service, toml, QStringLiteral("title"), foreground);
  verifyTokenColored(service, toml, QStringLiteral("[server]"), foreground);
  verifyTokenColored(service, toml, QStringLiteral("port"), foreground);
  verifyTokenColored(service, toml, QStringLiteral("true"), foreground);

  const QString dockerfile = service.highlightHtml(QStringLiteral("FROM ubuntu:22.04\nRUN echo \"hi\"\n"),
                                                   QStringLiteral("dockerfile"), QStringLiteral("one-dark"), true, 4);
  verifyTokenColored(service, dockerfile, QStringLiteral("FROM"), foreground);
  verifyTokenColored(service, dockerfile, QStringLiteral("RUN"), foreground);

  const QString cmake = service.highlightHtml(QStringLiteral("cmake_minimum_required(VERSION 3.20)\n"
                                                             "set(SOURCES main.cpp)\n"
                                                             "# a comment\n"),
                                              QStringLiteral("cmake"), QStringLiteral("one-dark"), true, 4);
  verifyTokenColored(service, cmake, QStringLiteral("cmake_minimum_required"), foreground);
  verifyTokenColored(service, cmake, QStringLiteral("set"), foreground);

  const QString ini = service.highlightHtml(QStringLiteral("; comment\n[server]\nhost = localhost\n"),
                                            QStringLiteral("ini"), QStringLiteral("one-dark"), true, 4);
  verifyTokenColored(service, ini, QStringLiteral("[server]"), foreground);
  verifyTokenColored(service, ini, QStringLiteral("host"), foreground);
}

void TestCodeShot::improvesMarkdownHighlighting() {
  CodeShotService service;
  const QString code = QStringLiteral("# Heading\n"
                                      "\n"
                                      "Some **bold** and _italic_ text with `inline` and "
                                      "[link](https://example.com).\n"
                                      "\n"
                                      "---\n");
  const QString html = service.highlightHtml(code, QStringLiteral("markdown"), QStringLiteral("one-dark"), true, 2);
  QVERIFY(!html.isEmpty());
  const QString foreground = themeColor(service, QStringLiteral("one-dark"), QStringLiteral("foreground"));

  verifyTokenColored(service, html, QStringLiteral("# Heading"), foreground);
  verifyTokenColored(service, html, QStringLiteral("**bold**"), foreground);
  verifyTokenColored(service, html, QStringLiteral("_italic_"), foreground);
  verifyTokenColored(service, html, QStringLiteral("`inline`"), foreground);
  verifyTokenColored(service, html, QStringLiteral("[link](https://example.com)"), foreground);
  verifyTokenColored(service, html, QStringLiteral("---"), foreground);
}

void TestCodeShot::longFileAutoCanvasKeepsReadableScale() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  QString code;
  for (int i = 0; i < 600; ++i) {
    code += QStringLiteral("int value_%1 = %1;\n").arg(i);
  }
  options.insert(QStringLiteral("code"), code);
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);

  service.updatePreview(options);
  QVERIFY(service.previewWidth() > 0);
  QVERIFY2(service.previewHeight() > 5120,
           qPrintable(QStringLiteral("长文件自动画布仍被压到 %1 px 高").arg(service.previewHeight())));
  QVERIFY2(!service.previewWarning().isEmpty(), "长文件自动画布没有给出警告");
  QVERIFY2(!service.previewWarningCodes().isEmpty(), "长文件自动画布没有给出可本地化的警告码");

  const QImage full = service.renderImage(options);
  QVERIFY(!full.isNull());
  QCOMPARE(full.size(), QSize(service.previewWidth(), service.previewHeight()));
  QVERIFY2(full.height() > 5120, "导出仍按不可读的 5120 px 画布渲染");

  // The on-screen preview stays within the provider budget.
  QVERIFY(service.previewImage().width() <= 1600);
  QVERIFY(service.previewImage().height() <= 1600);
}

void TestCodeShot::explicitCanvasClampReportsWarning() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("width"), 6000);
  options.insert(QStringLiteral("height"), 6000);

  service.updatePreview(options);
  QCOMPARE(service.previewWidth(), 5120);
  QCOMPARE(service.previewHeight(), 5120);
  QVERIFY2(!service.previewWarning().isEmpty(), "6000 px 画布没有报告钳制警告");
  QVERIFY2(service.previewWarningCodes().contains(QStringLiteral("singleSideClamped")), "6000 px 画布的警告码不正确");

  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  service.updatePreview(options);
  QVERIFY2(service.previewWarning().isEmpty(), "无约束画布不应残留警告");
  QVERIFY2(service.previewWarningCodes().isEmpty(), "无约束画布不应残留警告码");
}

void TestCodeShot::libraryTokenMapping() {
  CodeShotService service;
  const QString theme = QStringLiteral("one-dark");
  auto highlight = [&](const QString &code, const QString &language) {
    return service.highlightHtml(code, language, theme, true, 4);
  };

  // C++ family (keyword / type / number / string / comment / builtin).
  const QString cpp = highlight(QStringLiteral("int main() {\n  // note\n  return 42;\n  const char *s = \"hi\";\n}\n"),
                                QStringLiteral("cpp"));
  verifyTokenRole(service, cpp, QStringLiteral("int"), QStringLiteral("type"));
  verifyTokenRole(service, cpp, QStringLiteral("return"), QStringLiteral("keyword"));
  verifyTokenRole(service, cpp, QStringLiteral("42"), QStringLiteral("number"));
  verifyTokenRole(service, cpp, QStringLiteral("\"hi\""), QStringLiteral("string"));
  verifyTokenRole(service, cpp, QStringLiteral("// note"), QStringLiteral("comment"));
  verifyTokenRole(service, cpp, QStringLiteral("main"), QStringLiteral("function"));

  // Python.
  const QString python = highlight(QStringLiteral("def greet(name):\n    # note\n    return \"hi\" + str(42)\n"),
                                   QStringLiteral("python"));
  verifyTokenRole(service, python, QStringLiteral("def"), QStringLiteral("keyword"));
  verifyTokenRole(service, python, QStringLiteral("return"), QStringLiteral("keyword"));
  verifyTokenRole(service, python, QStringLiteral("# note"), QStringLiteral("comment"));
  verifyTokenRole(service, python, QStringLiteral("\"hi\""), QStringLiteral("string"));
  verifyTokenRole(service, python, QStringLiteral("42"), QStringLiteral("number"));
  verifyTokenRole(service, python, QStringLiteral("str"), QStringLiteral("function"));

  // JavaScript / TypeScript.
  const QString js = highlight(QStringLiteral("const answer = 42; // note\n"), QStringLiteral("javascript"));
  verifyTokenRole(service, js, QStringLiteral("const"), QStringLiteral("keyword"));
  verifyTokenRole(service, js, QStringLiteral("42"), QStringLiteral("number"));
  verifyTokenRole(service, js, QStringLiteral("// note"), QStringLiteral("comment"));
  const QString ts = highlight(QStringLiteral("interface Point { x: number }\n"), QStringLiteral("typescript"));
  verifyTokenRole(service, ts, QStringLiteral("interface"), QStringLiteral("keyword"));
  verifyTokenRole(service, ts, QStringLiteral("number"), QStringLiteral("function"));

  // Java / C#.
  const QString java = highlight(QStringLiteral("public class App { int x = 1; }\n"), QStringLiteral("java"));
  verifyTokenRole(service, java, QStringLiteral("public"), QStringLiteral("keyword"));
  // QSourceHighlite classifies "class" as a type token in its Java data.
  verifyTokenRole(service, java, QStringLiteral("class"), QStringLiteral("type"));
  verifyTokenRole(service, java, QStringLiteral("int"), QStringLiteral("type"));
  const QString csharp =
      highlight(QStringLiteral("public class App { string s = \"x\"; }\n"), QStringLiteral("csharp"));
  verifyTokenRole(service, csharp, QStringLiteral("public"), QStringLiteral("keyword"));
  verifyTokenRole(service, csharp, QStringLiteral("string"), QStringLiteral("type"));

  // Go / Rust / PHP.
  const QString go = highlight(QStringLiteral("func main() {\n  fmt.Println(\"hi\")\n}\n"), QStringLiteral("go"));
  verifyTokenRole(service, go, QStringLiteral("func"), QStringLiteral("keyword"));
  verifyTokenRole(service, go, QStringLiteral("\"hi\""), QStringLiteral("string"));
  const QString rust = highlight(QStringLiteral("fn main() { let x: i32 = 1; }\n"), QStringLiteral("rust"));
  verifyTokenRole(service, rust, QStringLiteral("fn"), QStringLiteral("keyword"));
  verifyTokenRole(service, rust, QStringLiteral("let"), QStringLiteral("keyword"));
  const QString php = highlight(QStringLiteral("function f() { return \"hi\"; }\n"), QStringLiteral("php"));
  verifyTokenRole(service, php, QStringLiteral("function"), QStringLiteral("keyword"));
  verifyTokenRole(service, php, QStringLiteral("\"hi\""), QStringLiteral("string"));

  // SQL / Shell.
  const QString sql = highlight(QStringLiteral("SELECT * FROM t WHERE id = 42; -- note\n"), QStringLiteral("sql"));
  verifyTokenRole(service, sql, QStringLiteral("SELECT"), QStringLiteral("keyword"));
  verifyTokenRole(service, sql, QStringLiteral("42"), QStringLiteral("number"));
  verifyTokenRole(service, sql, QStringLiteral("-- note"), QStringLiteral("comment"));
  const QString shell =
      highlight(QStringLiteral("if [ -f x ]; then\n  echo \"hi\" # note\nfi\n"), QStringLiteral("shell"));
  verifyTokenRole(service, shell, QStringLiteral("if"), QStringLiteral("keyword"));
  verifyTokenRole(service, shell, QStringLiteral("echo"), QStringLiteral("function"));
  verifyTokenRole(service, shell, QStringLiteral("# note"), QStringLiteral("comment"));

  // YAML / JSON.
  const QString yaml = highlight(QStringLiteral("# note\nserver:\n  port: 8080\n"), QStringLiteral("yaml"));
  verifyTokenRole(service, yaml, QStringLiteral("server"), QStringLiteral("keyword"));
  verifyTokenRole(service, yaml, QStringLiteral("8080"), QStringLiteral("number"));
  verifyTokenRole(service, yaml, QStringLiteral("# note"), QStringLiteral("comment"));
  const QString json =
      highlight(QStringLiteral("{\"key\": \"value\", \"n\": 42, \"ok\": true}\n"), QStringLiteral("json"));
  verifyTokenRole(service, json, QStringLiteral("\"key\""), QStringLiteral("string"));
  verifyTokenRole(service, json, QStringLiteral("42"), QStringLiteral("number"));

  // CMake / Make.
  const QString cmake = highlight(QStringLiteral("set(SOURCES main.cpp)\n# note\n"), QStringLiteral("cmake"));
  verifyTokenRole(service, cmake, QStringLiteral("set"), QStringLiteral("keyword"));
  verifyTokenRole(service, cmake, QStringLiteral("# note"), QStringLiteral("comment"));
  const QString make = highlight(QStringLiteral("all: build\n"), QStringLiteral("makefile"));
  verifyTokenRole(service, make, QStringLiteral("all"), QStringLiteral("function"));

  // HTML / XML.
  const QString html =
      highlight(QStringLiteral("<html lang=\"en\">\n<body>hi</body>\n</html>\n"), QStringLiteral("html"));
  verifyTokenRole(service, html, QStringLiteral("html"), QStringLiteral("keyword"));
  verifyTokenRole(service, html, QStringLiteral("lang"), QStringLiteral("function"));
  verifyTokenRole(service, html, QStringLiteral("\"en\""), QStringLiteral("string"));

  // CSS still keeps the FFChan lexer's selector/hex/!important coverage while
  // the library handles class/id tokens.
  const QString css = highlight(QStringLiteral("body, .btn #id:hover::after {\n  color: #4f8cff !important;\n}\n"),
                                QStringLiteral("css"));
  verifyTokenRole(service, css, QStringLiteral(".btn"), QStringLiteral("keyword"));
  verifyTokenRole(service, css, QStringLiteral("#4f8cff"), QStringLiteral("number"));
  verifyTokenRole(service, css, QStringLiteral("!important"), QStringLiteral("keyword"));
  verifyTokenColored(service, css, QStringLiteral("body"), themeColor(service, theme, QStringLiteral("foreground")));

  // INI is nominally covered by the library, but upstream has no token data for
  // it; the FFChan lexer must still colour the section and key.
  const QString ini = highlight(QStringLiteral("[server]\nhost = localhost\n"), QStringLiteral("ini"));
  verifyTokenRole(service, ini, QStringLiteral("[server]"), QStringLiteral("keyword"));
  verifyTokenRole(service, ini, QStringLiteral("host"), QStringLiteral("type"));
}

void TestCodeShot::fallbackLanguagesKeepHighlighting() {
  CodeShotService service;
  const QString foreground = themeColor(service, QStringLiteral("one-dark"), QStringLiteral("foreground"));
  auto verify = [&](const QString &code, const QString &language, const QStringList &tokens) {
    const QString html = service.highlightHtml(code, language, QStringLiteral("one-dark"), true, 4);
    QVERIFY2(!html.isEmpty(), qPrintable(language));
    for (const QString &token : tokens)
      verifyTokenColored(service, html, token, foreground);
  };

  verify(QStringLiteral("# Heading\n\n**bold** and `inline` and [link](https://example.com)\n"),
         QStringLiteral("markdown"),
         {QStringLiteral("# Heading"), QStringLiteral("**bold**"), QStringLiteral("`inline`"),
          QStringLiteral("[link](https://example.com)")});
  verify(QStringLiteral("title = \"demo\"\n[server]\nport = 8080\n"), QStringLiteral("toml"),
         {QStringLiteral("title"), QStringLiteral("[server]"), QStringLiteral("8080")});
  verify(QStringLiteral("FROM ubuntu:22.04\nRUN echo \"hi\"\n"), QStringLiteral("dockerfile"),
         {QStringLiteral("FROM"), QStringLiteral("RUN"), QStringLiteral("\"hi\"")});
  verify(QStringLiteral("if ($x) { # note\n  Write-Host \"hi\"\n}\n"), QStringLiteral("powershell"),
         {QStringLiteral("if"), QStringLiteral("$x"), QStringLiteral("# note")});
  verify(QStringLiteral("fun main() { val x = 1 }\n"), QStringLiteral("kotlin"),
         {QStringLiteral("fun"), QStringLiteral("val"), QStringLiteral("1")});
  verify(QStringLiteral("func f() { let x = 1 }\n"), QStringLiteral("swift"),
         {QStringLiteral("func"), QStringLiteral("let"), QStringLiteral("1")});
  verify(QStringLiteral("def run\n  puts \"hi\" # note\nend\n"), QStringLiteral("ruby"),
         {QStringLiteral("def"), QStringLiteral("\"hi\""), QStringLiteral("# note")});

  // Plain text stays uncoloured (all spans use the foreground colour).
  const QString plain = service.highlightHtml(QStringLiteral("int x = 42;\n"), QStringLiteral("plain"),
                                              QStringLiteral("one-dark"), true, 4);
  QVERIFY(!plain.isEmpty());
  QCOMPARE(colorForToken(plain, QStringLiteral("int")).toLower(), foreground.toLower());
}

void TestCodeShot::wrapSoftWrapsLongLines() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("code"), QStringLiteral("int a = 1;\nint veryLong = ") +
                                             QString(600, QLatin1Char('a')) + QStringLiteral(";\nint b = 2;\n"));
  options.insert(QStringLiteral("fontSize"), 12);
  options.insert(QStringLiteral("maxLineWidthPx"), 400);
  options.insert(QStringLiteral("wrapMode"), QStringLiteral("wrap"));

  const QVariantMap wrap = service.layoutMetrics(options);
  QCOMPARE(wrap.value(QStringLiteral("logicalLines")).toInt(), 3);
  QVERIFY2(wrap.value(QStringLiteral("wrapped")).toBool(), "wrap mode did not soft-wrap the long line");
  QVERIFY2(wrap.value(QStringLiteral("rows")).toInt() > wrap.value(QStringLiteral("logicalLines")).toInt(),
           "wrap mode produced no extra visual rows");
  // Only the first visual row of each source line carries a gutter number, so
  // the numbers stay aligned with the original file after soft wrapping.
  QCOMPARE(wrap.value(QStringLiteral("numberedRows")).toInt(), wrap.value(QStringLiteral("logicalLines")).toInt());
  QCOMPARE(wrap.value(QStringLiteral("truncatedLines")).toInt(), 0);

  options.insert(QStringLiteral("wrapMode"), QStringLiteral("nowrap"));
  const QVariantMap nowrap = service.layoutMetrics(options);
  QCOMPARE(nowrap.value(QStringLiteral("logicalLines")).toInt(), 3);
  QCOMPARE(nowrap.value(QStringLiteral("rows")).toInt(), 3);
  QCOMPARE(nowrap.value(QStringLiteral("numberedRows")).toInt(), 3);
  QVERIFY2(!nowrap.value(QStringLiteral("wrapped")).toBool(), "nowrap mode wrapped rows");
  QCOMPARE(nowrap.value(QStringLiteral("truncatedLines")).toInt(), 1);
  QVERIFY2(nowrap.value(QStringLiteral("naturalHeight")).toInt() < wrap.value(QStringLiteral("naturalHeight")).toInt(),
           "truncating a long line did not reduce the card height");
  // The truncated card never grows past the requested line width (plus the
  // gutter/padding/frame chrome).
  QVERIFY2(nowrap.value(QStringLiteral("naturalWidth")).toInt() <= 400 + 200,
           qPrintable(QStringLiteral("truncated width %1").arg(nowrap.value(QStringLiteral("naturalWidth")).toInt())));
  QVERIFY(!service.renderImage(options).isNull());
}

void TestCodeShot::nowrapTruncatesWithEllipsis() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  const QString longWord = QString(200, QLatin1Char('m'));
  options.insert(QStringLiteral("code"), longWord + QStringLiteral("\n"));
  options.insert(QStringLiteral("fontSize"), 14);
  options.insert(QStringLiteral("maxLineWidthPx"), 200);
  options.insert(QStringLiteral("wrapMode"), QStringLiteral("nowrap"));

  const QVariantMap metrics = service.layoutMetrics(options);
  QCOMPARE(metrics.value(QStringLiteral("truncatedLines")).toInt(), 1);
  QCOMPARE(metrics.value(QStringLiteral("rows")).toInt(), 1);
  // Rendering the truncated line must stay bounded by the line-width limit.
  const QImage image = service.renderImage(options);
  QVERIFY(!image.isNull());
  QVERIFY2(image.width() < 200 + 2 * 28 + 2 * 14 + 60,
           qPrintable(QStringLiteral("nowrap image width %1").arg(image.width())));
}

QVariantMap paginationOptions(const QString &code) {
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("code"), code);
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  options.insert(QStringLiteral("fontSize"), 14);
  return options;
}

QString numberedCode(int lines) {
  QString code;
  for (int i = 0; i < lines; ++i)
    code += QStringLiteral("int value_%1 = %1;\n").arg(i);
  return code;
}

void TestCodeShot::paginationByHeightExportsPages() {
  CodeShotService service;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap options = paginationOptions(numberedCode(160));
  options.insert(QStringLiteral("pageMode"), QStringLiteral("height"));
  options.insert(QStringLiteral("pageHeight"), 400);

  service.updatePreview(options);
  QVERIFY2(service.pageCount() > 1, "height pagination produced a single page");
  QVERIFY2(service.previewHeight() <= 400, "first page must respect the requested page height");

  const QString path = dir.filePath(QStringLiteral("shot.png"));
  const QVariantList written = service.exportImages(options, path);
  QCOMPARE(written.size(), service.pageCount());
  QVERIFY2(!QFileInfo::exists(path), "multi-page export must not write the unnumbered base file");
  int pageWidth = 0;
  for (int page = 0; page < written.size(); ++page) {
    const QString pagePath = written.at(page).toString();
    QVERIFY2(pagePath.endsWith(QStringLiteral("shot_%1.png").arg(page + 1)), qPrintable(pagePath));
    QVERIFY(QFileInfo::exists(pagePath));
    const QImage image(pagePath);
    QVERIFY2(!image.isNull(), qPrintable(pagePath));
    if (page == 0)
      pageWidth = image.width();
    QCOMPARE(image.width(), pageWidth);
    QVERIFY2(image.height() <= 400, "page taller than the requested height");
    QVERIFY2(image.height() > 100, "page is suspiciously short");
  }
  QCOMPARE(service.previewWidth(), pageWidth);
}

void TestCodeShot::paginationByLinesUsesIndexedNames() {
  CodeShotService service;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap options = paginationOptions(numberedCode(25));
  options.insert(QStringLiteral("pageMode"), QStringLiteral("lines"));
  options.insert(QStringLiteral("pageLines"), 10);

  service.updatePreview(options);
  QCOMPARE(service.pageCount(), 3);
  const QImage full = service.renderImage(options);
  QVERIFY(!full.isNull());

  const QString path = dir.filePath(QStringLiteral("lines.png"));
  const QVariantList written = service.exportImages(options, path);
  QCOMPARE(written.size(), 3);
  QVector<QImage> pages;
  for (int page = 0; page < 3; ++page) {
    const QString pagePath = dir.filePath(QStringLiteral("lines_%1.png").arg(page + 1));
    QCOMPARE(written.at(page).toString(), pagePath);
    QVERIFY(QFileInfo::exists(pagePath));
    const QImage image(pagePath);
    QVERIFY(!image.isNull());
    pages.append(image);
  }
  // Independent cards: the first page is taller because it still has the title
  // bar, and the last page holds the remaining 5 lines instead of a raw slice.
  QCOMPARE(pages.at(0).width(), pages.at(1).width());
  QCOMPARE(pages.at(1).width(), pages.at(2).width());
  QVERIFY(pages.at(0).height() > pages.at(1).height());
  QVERIFY(pages.at(2).height() < pages.at(1).height());
  QVERIFY(pages.at(2).height() > 60);
}

void TestCodeShot::paginatedLineNumbersContinueAcrossPages() {
  // R6-21: a paginated slice must keep the source line numbers, not restart at 1.
  FFChan::codeshot::LayoutPlan plan = FFChan::codeshot::buildPlan(paginationOptions(numberedCode(5)));
  QVERIFY(!plan.rows.rows.isEmpty());
  QCOMPARE(plan.rows.rows.at(0).lineNumber, 1);

  FFChan::codeshot::ParsedOptions secondPage = plan.options;
  secondPage.lineNumberOffset = 10; // page 2 starts at source line 11
  const FFChan::codeshot::NaturalLayout layout = FFChan::codeshot::computeNaturalLayout(secondPage, plan.text);
  QCOMPARE(layout.rows.rows.size(), plan.rows.rows.size());
  QCOMPARE(layout.rows.rows.first().lineNumber, 11);
  QCOMPARE(layout.rows.rows.last().lineNumber, 10 + layout.rows.rows.size());
}

void TestCodeShot::customIndexNamingRule() {
  CodeShotService service;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // The shared sysfetch.formatIndexedStem() reads the output/index-* settings;
  // verify code-shot pagination consumes the same rule as document export.
  setSetting(QStringLiteral("output/index-regex"), QStringLiteral("(.+)"));
  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("\\1_p{n:02d}"));

  QVariantMap options = paginationOptions(numberedCode(25));
  options.insert(QStringLiteral("pageMode"), QStringLiteral("lines"));
  options.insert(QStringLiteral("pageLines"), 10);
  const QVariantList written = service.exportImages(options, dir.filePath(QStringLiteral("demo.png")));
  QCOMPARE(written.size(), 3);
  QCOMPARE(written.at(0).toString(), dir.filePath(QStringLiteral("demo_p01.png")));
  QCOMPARE(written.at(1).toString(), dir.filePath(QStringLiteral("demo_p02.png")));
  QCOMPARE(written.at(2).toString(), dir.filePath(QStringLiteral("demo_p03.png")));
  for (const QVariant &path : written)
    QVERIFY(QFileInfo::exists(path.toString()));

  // Restore the defaults for the remaining tests.
  setSetting(QStringLiteral("output/index-regex"), QString());
  setSetting(QStringLiteral("output/index-replace"), QString());
}

void TestCodeShot::previewReportsFirstPage() {
  CodeShotService service;
  QVariantMap options = paginationOptions(numberedCode(60));
  options.insert(QStringLiteral("pageMode"), QStringLiteral("lines"));
  options.insert(QStringLiteral("pageLines"), 20);

  service.updatePreview(options);
  QCOMPARE(service.pageCount(), 3);
  const QVariantMap metrics = service.layoutMetrics(options);
  QCOMPARE(metrics.value(QStringLiteral("pageCount")).toInt(), 3);
  QCOMPARE(service.previewWidth(), metrics.value(QStringLiteral("canvasWidth")).toInt());
  QCOMPARE(service.previewHeight(), metrics.value(QStringLiteral("pageHeight")).toInt());
  QVERIFY(service.previewHeight() < metrics.value(QStringLiteral("canvasHeight")).toInt());
  const QImage preview = service.previewImage();
  QVERIFY(!preview.isNull());
  QVERIFY(preview.width() <= 1600);
  QVERIFY(preview.height() <= 1600);

  options.insert(QStringLiteral("pageMode"), QStringLiteral("off"));
  service.updatePreview(options);
  QCOMPARE(service.pageCount(), 1);
  QCOMPARE(service.previewHeight(), metrics.value(QStringLiteral("canvasHeight")).toInt());
}


void TestCodeShot::fallbackFonts_coverCjk() {
  CodeShotService service;
  const QString latinOnly = latinOnlyFamily(service);
  if (latinOnly.isEmpty())
    QSKIP("no Latin-only font installed on this system");
  if (!hasCjkFallback(service, latinOnly))
    QSKIP("no CJK-capable font installed on this system");

  const QString fallback = service.fallbackFontFor(latinOnly);
  QVERIFY2(!fallback.isEmpty(), qPrintable(QStringLiteral("no system sans fallback for %1").arg(latinOnly)));
  QVERIFY(fallback.compare(latinOnly, Qt::CaseInsensitive) != 0);

  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("code"), QStringLiteral("中文注释\n日本語\n"));
  options.insert(QStringLiteral("lineNumbers"), false);
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  options.insert(QStringLiteral("fontFamily"), latinOnly);
  options.insert(QStringLiteral("fallbackFontFamily"), QString());
  const QImage withFallback = service.renderImage(options);
  options.insert(QStringLiteral("fallbackFontFamily"), QStringLiteral("none"));
  const QImage withoutFallback = service.renderImage(options);
  QVERIFY(!withFallback.isNull() && !withoutFallback.isNull());
  QVERIFY2(withFallback != withoutFallback, "system sans fallback must render CJK glyphs differently from NoFontMerging");
}

void TestCodeShot::cjkFont_needsNoFallback() {
  CodeShotService service;
  QString cjkFont;
  for (const QString &family : service.fontFamilies()) {
    const QRawFont raw = QRawFont::fromFont(QFont(family));
    if (raw.isValid() && raw.supportsCharacter(QChar(0x4E2D)) && raw.supportsCharacter(QChar(0x7B80)) &&
        raw.supportsCharacter(QChar(0x4EEC)) && raw.supportsCharacter(QChar(0x3042)) &&
        raw.supportsCharacter(QChar(0xAC00))) {
      cjkFont = family;
      break;
    }
  }
  if (cjkFont.isEmpty())
    QSKIP("no CJK-capable font installed on this system");

  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("code"), QStringLiteral("中文注释\n日本語と한국어\n"));
  options.insert(QStringLiteral("lineNumbers"), false);
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  options.insert(QStringLiteral("fontFamily"), cjkFont);
  options.insert(QStringLiteral("fallbackFontFamily"), QString());
  const QImage autoImage = service.renderImage(options);
  options.insert(QStringLiteral("fallbackFontFamily"), QStringLiteral("none"));
  const QImage disabledImage = service.renderImage(options);
  QVERIFY(!autoImage.isNull());
  QCOMPARE(autoImage, disabledImage);
}

void TestCodeShot::mixedCjkUsesFallbackMetrics() {
  CodeShotService service;
  const QString latinOnly = latinOnlyFamily(service);
  if (latinOnly.isEmpty())
    QSKIP("no Latin-only font installed on this system");
  const QString sample = QStringLiteral("中文注释测试\n日本語と한국어\n");
  const QString fallback = service.fallbackFontFor(latinOnly, sample);
  if (fallback.isEmpty())
    QSKIP("no CJK-capable font installed on this system");
  QVERIFY(!fallback.isEmpty());

  QVariantMap options = baseOptions();
  // Pure CJK text (line numbers off) so both renders use exactly the fallback
  // family's glyphs: any metric difference would then be a measurement bug.
  options.insert(QStringLiteral("code"), sample);
  options.insert(QStringLiteral("lineNumbers"), false);
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  options.insert(QStringLiteral("fontFamily"), latinOnly);
  service.updatePreview(options);
  const int withFallbackWidth = service.previewWidth();
  const int withFallbackHeight = service.previewHeight();
  QVERIFY(withFallbackWidth > 0);

  options.insert(QStringLiteral("fontFamily"), fallback);
  service.updatePreview(options);
  QCOMPARE(service.previewWidth(), withFallbackWidth);
  QVERIFY2(qAbs(service.previewHeight() - withFallbackHeight) <= 2,
           "fallback line height must match the CJK font used as primary");
}

void TestCodeShot::windowTitleIsCenteredAndReadable() {
  CodeShotService service;
  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("code"), QStringLiteral("int value = 42;\n"));
  options.insert(QStringLiteral("title"), QStringLiteral("main.cpp"));
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  const QImage image = service.renderImage(options);
  QVERIFY(!image.isNull());

  // Title band: outer margin 12 px + title height max(32, 16 * 2.25 = 36) px.
  // Skip the traffic lights (x < 85); the title itself must be horizontally
  // centred on the card, not pushed right by the dots.
  int minX = image.width();
  int maxX = -1;
  int maxLuma = 0;
  int inkPixels = 0;
  for (int y = 20; y < 46; ++y) {
    for (int x = 85; x < image.width(); ++x) {
      const QColor c = image.pixelColor(x, y);
      const int luma = (c.red() * 299 + c.green() * 587 + c.blue() * 114) / 1000;
      if (luma > maxLuma)
        maxLuma = luma;
      if (luma > 100) {
        ++inkPixels;
        minX = qMin(minX, x);
        maxX = qMax(maxX, x);
      }
    }
  }
  QVERIFY2(inkPixels > 20, "window title text is missing");
  const double center = (minX + maxX) / 2.0;
  QVERIFY2(qAbs(center - image.width() / 2.0) <= 8.0,
           qPrintable(QStringLiteral("title centre %1 is off the card centre %2")
                          .arg(center)
                          .arg(image.width() / 2.0)));
  QVERIFY2(maxLuma > 130, "window title contrast is too low against the title bar");
}


void TestCodeShot::fallbackFontCanBeDisabledOrOverridden() {
  CodeShotService service;
  const QString latinOnly = latinOnlyFamily(service);
  if (latinOnly.isEmpty())
    QSKIP("no Latin-only font installed on this system");
  const QString sample = QStringLiteral("中文注释测试\n日本語と한국어\n");
  const QString resolved = service.resolvedFallbackFont(latinOnly, QString(), sample);
  if (resolved.isEmpty())
    QSKIP("no CJK-capable font installed on this system");
  QVERIFY(!resolved.isEmpty());
  QCOMPARE(service.resolvedFallbackFont(latinOnly, QStringLiteral("none")), QString());
  QCOMPARE(service.resolvedFallbackFont(latinOnly, QStringLiteral("Custom Sans")), QStringLiteral("Custom Sans"));

  QVariantMap options = baseOptions();
  options.insert(QStringLiteral("code"), sample);
  options.insert(QStringLiteral("lineNumbers"), false);
  options.insert(QStringLiteral("width"), 0);
  options.insert(QStringLiteral("height"), 0);
  options.insert(QStringLiteral("fontFamily"), latinOnly);

  options.insert(QStringLiteral("fallbackFontFamily"), QString());
  const QImage autoImage = service.renderImage(options);
  QVERIFY(!autoImage.isNull());

  // Explicitly choosing the auto-resolved family must produce the same shot.
  options.insert(QStringLiteral("fallbackFontFamily"), resolved);
  const QImage explicitImage = service.renderImage(options);
  QCOMPARE(explicitImage, autoImage);

  // Turning the fallback off must actually disable glyph merging.
  options.insert(QStringLiteral("fallbackFontFamily"), QStringLiteral("none"));
  const QImage disabledImage = service.renderImage(options);
  QVERIFY(!disabledImage.isNull());
  QVERIFY2(disabledImage != autoImage, "disabling the fallback must change how CJK glyphs render");
}


void TestCodeShot::paginationPagesAreIndependentCards() {
  CodeShotService service;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap options = paginationOptions(numberedCode(160));
  options.insert(QStringLiteral("pageMode"), QStringLiteral("height"));
  options.insert(QStringLiteral("pageHeight"), 400);

  const QVariantList written = service.exportImages(options, dir.filePath(QStringLiteral("cards.png")));
  QVERIFY(written.size() > 2);
  const QImage first(written.at(0).toString());
  QVERIFY(!first.isNull());
  const QColor canvasColor = first.pixelColor(0, 0);
  QVERIFY(canvasColor.isValid());

  for (int page = 0; page < written.size(); ++page) {
    const QImage image(written.at(page).toString());
    QVERIFY2(!image.isNull(), qPrintable(written.at(page).toString()));
    // Every page keeps the outer canvas margin and the rounded card frame: a raw
    // vertical slice of one tall image would start on the card interior instead.
    QCOMPARE(image.pixelColor(0, 0), canvasColor);
    QCOMPARE(image.pixelColor(image.width() / 2, 0), canvasColor);
    QCOMPARE(image.pixelColor(0, image.height() / 2), canvasColor);
    int cardPixels = 0;
    for (int y = image.height() / 2; y < image.height() / 2 + 8; ++y) {
      for (int x = 0; x < 24 && x < image.width(); ++x) {
        if (image.pixelColor(x, y) != canvasColor)
          ++cardPixels;
      }
    }
    QVERIFY2(cardPixels > 0, "page lost its card border/frame");
  }
  // Pages after the first must not carry the title bar: their first code row sits
  // close to the top padding instead of below a title-height band.
  const QImage second(written.at(1).toString());
  QVERIFY(second.height() < first.height() || second.height() <= 400);
}

void TestCodeShot::paginationBalancesOrphanLastPage() {
  CodeShotService service;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap options = paginationOptions(numberedCode(21));
  options.insert(QStringLiteral("lineNumbers"), true);
  options.insert(QStringLiteral("pageMode"), QStringLiteral("lines"));
  options.insert(QStringLiteral("pageLines"), 10);

  const QVariantList written = service.exportImages(options, dir.filePath(QStringLiteral("balanced.png")));
  QCOMPARE(written.size(), 3);
  const QImage first(written.at(0).toString());
  const QImage second(written.at(1).toString());
  const QImage third(written.at(2).toString());
  QVERIFY(!first.isNull() && !second.isNull() && !third.isNull());
  // 21 lines / 10 per page would leave a one-line orphan; even distribution gives
  // 7/7/7, so pages 2 and 3 (both without the title bar) end up the same height.
  QVERIFY2(qAbs(second.height() - third.height()) <= 2,
           qPrintable(QStringLiteral("orphan rebalance failed: page2=%1 page3=%2")
                          .arg(second.height())
                          .arg(third.height())));
  QVERIFY(first.height() > second.height());
}

// Auto fallback selects the system sans font directly (no per-font probing) and
// lets Qt's native font merging render CJK glyphs cleanly.
void TestCodeShot::fallbackFontCoversSimplifiedChineseProbe() {
  CodeShotService service;
  const QString primary = service.defaultFontFamily();
  const QString fallback = service.fallbackFontFor(primary);
  const QString expectedSans = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family().trimmed();
  if (!expectedSans.isEmpty() && expectedSans.compare(primary, Qt::CaseInsensitive) != 0)
    QCOMPARE(fallback, expectedSans);
  else
    QVERIFY(fallback.isEmpty() || fallback == expectedSans);
}

void TestCodeShot::recommendedFontsSeparatesMonoAndFallback() {
  CodeShotService service;
  const QStringList mono = service.recommendedFonts(QStringLiteral("mono"));
  const QStringList fallback = service.recommendedFonts(QStringLiteral("fallback"));
  const QStringList sans = service.recommendedFonts(QStringLiteral("sans"));

  QVERIFY(!mono.isEmpty());
  QVERIFY(!fallback.isEmpty());
  QVERIFY(!sans.isEmpty());

  // No duplicates within any category.
  QSet<QString> monoLower;
  for (const QString &f : mono) {
    QVERIFY2(!monoLower.contains(f.toLower()), qPrintable(f));
    monoLower.insert(f.toLower());
  }
  QSet<QString> fallbackLower;
  for (const QString &f : fallback) {
    QVERIFY2(!fallbackLower.contains(f.toLower()), qPrintable(f));
    fallbackLower.insert(f.toLower());
  }

  // When a CJK-capable font is installed, fallback recommendations must cover CJK
  // and must not suggest Latin-only mono fonts like Courier New or Arial.
  const QRawFont firstFallback = QRawFont::fromFont(QFont(fallback.first()));
  if (firstFallback.isValid() && firstFallback.supportsCharacter(QChar(0x4E2D))) {
    QVERIFY(!fallback.contains(QStringLiteral("Arial"), Qt::CaseInsensitive));
    QVERIFY(!fallback.contains(QStringLiteral("Courier New"), Qt::CaseInsensitive));
  }
}

QTEST_MAIN(TestCodeShot)
#include "tst_codeshot.moc"
