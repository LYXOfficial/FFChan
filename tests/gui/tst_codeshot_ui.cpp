// Focused QML test for the Code Shot page controls.
//
// Boots the real qrc QML (including the shared AppSpinBox/FontPicker
// components) in an offscreen QQuickView and verifies that the pagination,
// wrap and font-picker controls drive the C++ CodeShotService. Kept separate
// from tst_qml_smoke.cpp so the two files can evolve independently.

#include "app/Settings.h"
#include "app/SettingsBridge.h"
#include "core/Sysfetch.h"
#include "core/ThemeManager.h"
#include "core/Translator.h"
#include "services/CodeShotService.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QVariantMap>
#include <QVector>
#include <QtTest>

using namespace FFChan;

namespace {

// Stand-in for the QtAwesome provider; the icons only need to exist, not be
// pixel-accurate, for these layout/controls assertions.
class TransparentImageProvider : public QQuickImageProvider {
public:
  TransparentImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

  QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override {
    Q_UNUSED(id);
    Q_UNUSED(requestedSize);
    QImage image(1, 1, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    if (size)
      *size = image.size();
    return image;
  }
};

QString codeWithLines(int lines) {
  QString code;
  for (int i = 0; i < lines; ++i)
    code += QStringLiteral("int value_%1 = %1;\n").arg(i);
  return code;
}

} // namespace

class TestCodeShotUi : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void pageLoadsWithPaginationControls();
  void pageModeDrivesPageCount();
  void wrapToggleChangesLayout();
  void fallbackFontOptionReachesService();
  void exportFlowWritesPages();
  void cleanupTestCase();

private:
  static void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message);
  void handleMessage(QtMsgType type, const QMessageLogContext &context, const QString &message);
  void verifyNoQmlIssues(const QString &label);

  QObject *childByName(const char *name) const;
  bool renderNow();

  static TestCodeShotUi *s_instance;

  // Declaration order matters: the QQuickView (and its QQmlEngine) must be
  // destroyed before the services its context properties point at.
  Translator m_translator;
  Sysfetch m_sysfetch;
  SettingsBridge m_settingsBridge;
  ThemeManager m_themeManager;
  CodeShotService m_codeShotService;
  QTemporaryDir m_workDir;
  QQuickView m_view;
  QObject *m_page = nullptr;

  struct CapturedIssue {
    QtMsgType type = QtInfoMsg;
    QString message;
  };
  QVector<CapturedIssue> m_issues;
};

TestCodeShotUi *TestCodeShotUi::s_instance = nullptr;

void TestCodeShotUi::messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message) {
  if (s_instance)
    s_instance->handleMessage(type, context, message);
}

void TestCodeShotUi::handleMessage(QtMsgType type, const QMessageLogContext &context, const QString &message) {
  if (type != QtWarningMsg && type != QtCriticalMsg && type != QtFatalMsg)
    return;
  const QString category = context.category ? QString::fromLatin1(context.category) : QString();
  const QString file = context.file ? QString::fromLatin1(context.file) : QString();
  const bool qmlRelated =
      category.startsWith(QStringLiteral("qml")) || category.startsWith(QStringLiteral("qt.qml")) ||
      category.startsWith(QStringLiteral("qt.quick")) || file.endsWith(QStringLiteral(".qml"), Qt::CaseInsensitive) ||
      message.contains(QRegularExpression(QStringLiteral(R"((?:qrc:/|file://|/)[^\s:]*\.qml:\d+)")));
  if (qmlRelated)
    m_issues.append(CapturedIssue{type, message});
}

void TestCodeShotUi::verifyNoQmlIssues(const QString &label) {
  if (m_issues.isEmpty())
    return;
  QStringList lines;
  for (const CapturedIssue &issue : m_issues)
    lines << issue.message;
  m_issues.clear();
  QFAIL(qPrintable(QStringLiteral("%1: QML warnings/errors:\n%2").arg(label, lines.join(QLatin1Char('\n')))));
}

QObject *TestCodeShotUi::childByName(const char *name) const {
  return m_page ? m_page->findChild<QObject *>(QString::fromLatin1(name)) : nullptr;
}

bool TestCodeShotUi::renderNow() {
  if (!m_page)
    return false;
  return QMetaObject::invokeMethod(m_page, "renderPreviewNow", Qt::DirectConnection);
}

void TestCodeShotUi::initTestCase() {
  s_instance = this;
  QVERIFY(m_workDir.isValid());
  QVERIFY(QDir::setCurrent(m_workDir.path()));

  initializeSettings(m_workDir.filePath(QStringLiteral("ffchan_config.yaml")));
  m_translator.setLocale(QStringLiteral("en"));
  m_themeManager.setColor(QColor(QStringLiteral("#39c5bb")));
  m_themeManager.setMode(QStringLiteral("dark"));
  m_themeManager.applyTheme();

  qInstallMessageHandler(&TestCodeShotUi::messageHandler);

  m_view.setResizeMode(QQuickView::SizeRootObjectToView);
  m_view.resize(1280, 800);
  QQmlContext *context = m_view.rootContext();
  context->setContextProperty(QStringLiteral("i18n"), &m_translator);
  context->setContextProperty(QStringLiteral("sysfetch"), &m_sysfetch);
  context->setContextProperty(QStringLiteral("settings"), &m_settingsBridge);
  context->setContextProperty(QStringLiteral("theme"), &m_themeManager);
  context->setContextProperty(QStringLiteral("codeShot"), &m_codeShotService);
  m_view.engine()->addImageProvider(QStringLiteral("codeshot"), new CodeShotPreviewProvider(&m_codeShotService));
  m_view.engine()->addImageProvider(QStringLiteral("fa"), new TransparentImageProvider());

  m_view.setSource(QUrl(QStringLiteral("qrc:/qml/pages/CodeShotPage.qml")));
  if (m_view.status() != QQuickView::Ready) {
    QStringList errors;
    for (const QQmlError &error : m_view.errors())
      errors << error.toString();
    QFAIL(qPrintable(QStringLiteral("CodeShotPage.qml failed to load:\n%1").arg(errors.join(QLatin1Char('\n')))));
  }
  m_page = m_view.rootObject();
  QVERIFY2(m_page, "CodeShotPage.qml produced no root object");
  m_view.show();
  QVERIFY(QTest::qWaitForWindowExposed(&m_view));
  QTRY_VERIFY_WITH_TIMEOUT(m_codeShotService.previewRevision() > 0, 8000);
  verifyNoQmlIssues(QStringLiteral("initial CodeShotPage load"));
}

void TestCodeShotUi::pageLoadsWithPaginationControls() {
  QVERIFY(childByName("codeEditor"));
  QVERIFY2(childByName("pageModeBox"), "pagination mode combo missing");
  QVERIFY2(childByName("pageHeightSpin"), "page height AppSpinBox missing");
  QVERIFY2(childByName("pageLinesSpin"), "page lines AppSpinBox missing");
  QVERIFY2(childByName("wrapSwitch"), "wrap toggle missing");
  QVERIFY2(childByName("maxLineWidthSpin"), "max line width AppSpinBox missing");
  QVERIFY2(childByName("pageBadge"), "page count badge missing");
  QVERIFY2(childByName("codeFontPicker"), "shared FontPicker missing");
  QVERIFY2(childByName("fallbackFontSwitch"), "fallback font toggle missing");
  QVERIFY2(childByName("codeFallbackFontPicker"), "fallback FontPicker missing");
  QCOMPARE(m_page->property("fallbackFontFamily").toString(), QString());

  QCOMPARE(m_page->property("pageMode").toString(), QStringLiteral("off"));
  QCOMPARE(m_page->property("wrapMode").toString(), QStringLiteral("wrap"));
  QCOMPARE(m_page->property("maxLineWidth").toInt(), 1600);
  QCOMPARE(m_page->property("pageHeight").toInt(), 5120);
  QCOMPARE(m_page->property("pageLines").toInt(), 100);
  QCOMPARE(m_codeShotService.pageCount(), 1);
  verifyNoQmlIssues(QStringLiteral("CodeShotPage controls"));
}

void TestCodeShotUi::pageModeDrivesPageCount() {
  QObject *editor = childByName("codeEditor");
  QVERIFY(editor);
  QVERIFY(editor->setProperty("text", codeWithLines(12)));
  QVERIFY(m_page->setProperty("pageMode", QStringLiteral("lines")));
  QVERIFY(m_page->setProperty("pageLines", 3));
  QVERIFY(renderNow());
  QTRY_COMPARE_WITH_TIMEOUT(m_codeShotService.pageCount(), 4, 5000);

  QObject *badge = childByName("pageBadge");
  QVERIFY(badge);
  QTRY_VERIFY_WITH_TIMEOUT(badge->property("visible").toBool(), 3000);

  QVERIFY(m_page->setProperty("pageMode", QStringLiteral("off")));
  QVERIFY(renderNow());
  QTRY_COMPARE_WITH_TIMEOUT(m_codeShotService.pageCount(), 1, 5000);
  QTRY_VERIFY_WITH_TIMEOUT(!badge->property("visible").toBool(), 3000);
  verifyNoQmlIssues(QStringLiteral("CodeShotPage pagination"));
}

void TestCodeShotUi::wrapToggleChangesLayout() {
  QObject *editor = childByName("codeEditor");
  QVERIFY(editor);
  QVERIFY(editor->setProperty("text", QStringLiteral("int veryLong = ") + QString(3000, QLatin1Char('a')) +
                                          QStringLiteral(";\n")));
  QVERIFY(m_page->setProperty("pageMode", QStringLiteral("off")));
  QVERIFY(m_page->setProperty("maxLineWidth", 400));

  QVERIFY(m_page->setProperty("wrapMode", QStringLiteral("wrap")));
  QVERIFY(renderNow());
  const int wrapHeight = m_codeShotService.naturalHeight();
  QVERIFY(wrapHeight > 0);

  QVERIFY(m_page->setProperty("wrapMode", QStringLiteral("nowrap")));
  QVERIFY(renderNow());
  const int nowrapHeight = m_codeShotService.naturalHeight();
  QVERIFY2(nowrapHeight > 0, "nowrap mode rendered nothing");
  QVERIFY2(wrapHeight > nowrapHeight,
           qPrintable(QStringLiteral("wrap height %1 is not taller than nowrap %2").arg(wrapHeight).arg(nowrapHeight)));

  QVERIFY(m_page->setProperty("wrapMode", QStringLiteral("wrap")));
  QVERIFY(renderNow());
  verifyNoQmlIssues(QStringLiteral("CodeShotPage wrap toggle"));
}

void TestCodeShotUi::exportFlowWritesPages() {
  QObject *editor = childByName("codeEditor");
  QVERIFY(editor);
  QVERIFY(editor->setProperty("text", codeWithLines(12)));
  QVERIFY(m_page->setProperty("pageMode", QStringLiteral("lines")));
  QVERIFY(m_page->setProperty("pageLines", 3));
  QVERIFY(m_page->setProperty("maxLineWidth", 400));
  QVERIFY(renderNow());

  QVariant options;
  QVERIFY2(QMetaObject::invokeMethod(m_page, "buildOptions", Qt::DirectConnection, Q_RETURN_ARG(QVariant, options)),
           "CodeShotPage.buildOptions is not invokable");
  const QVariantMap optionMap = options.toMap();
  QCOMPARE(optionMap.value(QStringLiteral("pageMode")).toString(), QStringLiteral("lines"));
  QCOMPARE(optionMap.value(QStringLiteral("pageLines")).toInt(), 3);
  QCOMPARE(optionMap.value(QStringLiteral("wrapMode")).toString(), QStringLiteral("wrap"));
  QCOMPARE(optionMap.value(QStringLiteral("maxLineWidthPx")).toInt(), 400);

  QTemporaryDir output;
  QVERIFY(output.isValid());
  const QVariantList paths = m_codeShotService.exportImages(optionMap, output.filePath(QStringLiteral("ui-shot.png")));
  QCOMPARE(paths.size(), 4);
  for (int page = 0; page < static_cast<int>(paths.size()); ++page) {
    const QString path = output.filePath(QStringLiteral("ui-shot_%1.png").arg(page + 1));
    QCOMPARE(paths.at(page).toString(), path);
    QVERIFY2(QFileInfo::exists(path), qPrintable(path));
    QVERIFY(QFileInfo(path).size() > 0);
  }
  verifyNoQmlIssues(QStringLiteral("CodeShotPage export flow"));
}

void TestCodeShotUi::cleanupTestCase() {
  verifyNoQmlIssues(QStringLiteral("CodeShotPage teardown"));
  qInstallMessageHandler(nullptr);
  s_instance = nullptr;
  m_page = nullptr;
}


void TestCodeShotUi::fallbackFontOptionReachesService() {
  QObject *editor = childByName("codeEditor");
  QVERIFY(editor);
  QVERIFY(editor->setProperty("text", QStringLiteral("// 中文注释\nint value = 42;\n")));

  QVERIFY(m_page->setProperty("fallbackFontFamily", QStringLiteral("none")));
  QVERIFY(renderNow());
  QCOMPARE(m_page->property("resolvedFallbackFont").toString(), QString());

  QVariant options;
  QVERIFY(QMetaObject::invokeMethod(m_page, "buildOptions", Qt::DirectConnection, Q_RETURN_ARG(QVariant, options)));
  QCOMPARE(options.toMap().value(QStringLiteral("fallbackFontFamily")).toString(), QStringLiteral("none"));

  const QString resolved = m_codeShotService.fallbackFontFor(m_codeShotService.defaultFontFamily());
  if (!resolved.isEmpty()) {
    QVERIFY(m_page->setProperty("fallbackFontFamily", QString()));
    QVERIFY(renderNow());
    QCOMPARE(m_page->property("resolvedFallbackFont").toString(), resolved);
    QVERIFY(QMetaObject::invokeMethod(m_page, "buildOptions", Qt::DirectConnection, Q_RETURN_ARG(QVariant, options)));
    QCOMPARE(options.toMap().value(QStringLiteral("fallbackFontFamily")).toString(), QString());
  }
  verifyNoQmlIssues(QStringLiteral("CodeShotPage fallback font option"));
}

QTEST_MAIN(TestCodeShotUi)
#include "tst_codeshot_ui.moc"
