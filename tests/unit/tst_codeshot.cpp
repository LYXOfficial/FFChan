// Unit coverage for the zero-dependency code screenshot renderer.
//
// The lexer and painter are pure model-side code (no QML), so every supported
// language can be exercised headlessly. Rendering is deterministic: explicit
// canvas sizes must be honoured exactly and auto sizing must react to the line
// number gutter.

#include "services/CodeShotService.h"

#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QImage>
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

} // namespace

class TestCodeShot : public QObject {
  Q_OBJECT

private slots:
  void metadataIsComplete();
  void rendersAutoSizedImage();
  void lineNumbersWidenCodeArea();
  void honoursExplicitCanvasSize();
  void scalesUpAndPreservesAspect();
  void capsExtremeParameters();
  void allLanguagesRender();
  void handlesUnicodeTabsAndBlankInput();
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
};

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

QTEST_MAIN(TestCodeShot)
#include "tst_codeshot.moc"
