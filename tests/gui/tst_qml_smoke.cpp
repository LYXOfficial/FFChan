// QML engine smoke test.
//
// Boots the real QQmlApplicationEngine with the same context properties the
// shipped application registers (see src/app/Loader.cpp), loads
// qrc:/qml/MainWindow.qml, navigates all six tabs and drives the media /
// image / document workbenches with the generated fixtures.
//
// Every Qt warning whose context points at a .qml file (or whose category is
// a QML logging category) is treated as a defect: QML binding errors are
// reported as QtWarningMsg and must not be silently tolerated.
//
// Screenshots are grabbed through QQuickWindow::grabWindow(); when the
// offscreen/software platform cannot produce a frame the test records the
// failure and tests/e2e/gui_screenshots.sh covers the visual capture through
// a private Xvfb + xcb session instead.

#include "support/ffchan_test.h"

#include "app/AppShell.h"
#include "app/Settings.h"
#include "app/SettingsBridge.h"
#include "core/Sysfetch.h"
#include "core/TaskQueueManager.h"
#include "core/ThemeManager.h"
#include "core/Translator.h"
#include "services/CodeShotService.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"
#include "services/LinuxFFmpegSetup.h"

#include "QtAwesome.h"
#include "QtAwesomeQuickImageProvider.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QQuickItem>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

#include <memory>

using namespace FFChan;

namespace {

struct CapturedMessage {
  QtMsgType type = QtInfoMsg;
  QString category;
  QString file;
  int line = 0;
  QString function;
  QString message;
  bool qmlRelated = false;
};

QString msgTypeName(QtMsgType type) {
  switch (type) {
  case QtDebugMsg:
    return QStringLiteral("debug");
  case QtInfoMsg:
    return QStringLiteral("info");
  case QtWarningMsg:
    return QStringLiteral("warning");
  case QtCriticalMsg:
    return QStringLiteral("critical");
  case QtFatalMsg:
    return QStringLiteral("fatal");
  }
  return QStringLiteral("unknown");
}

// A message counts as QML-related when the log context points into a .qml
// file or the logging category is one of the QML/Quick categories. Qt's QML
// runtime reports binding/type errors as QtWarningMsg from category "qml"
// with the offending qml file/line in the context.
bool looksQmlRelated(const QMessageLogContext &ctx, const QString &message) {
  const QString category = ctx.category ? QString::fromLatin1(ctx.category) : QString();
  const QString file = ctx.file ? QString::fromLatin1(ctx.file) : QString();

  if (category.startsWith(QStringLiteral("qml")) || category.startsWith(QStringLiteral("qt.qml")) ||
      category.startsWith(QStringLiteral("qt.quick"))) {
    return true;
  }
  if (file.endsWith(QStringLiteral(".qml"), Qt::CaseInsensitive))
    return true;

  static const QRegularExpression qmlFileRef(QStringLiteral(R"((?:qrc:/|file://|/)[^\s:]*\.qml:\d+)"));
  return message.contains(qmlFileRef);
}

} // namespace

class TestQmlSmoke : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void mainWindow_loadsWithoutQmlErrors();
  void appTextField_cursorResetsOnProgrammaticText();
  void tabs_allSixNavigate();
  void codeShotPage_rendersPreview();
  void codeShotPage_narrowLayout();
  void codeShotPage_canvasClampWriteBack();
  void convertPage_loadsMediaFixture();
  void convertPage_audioOnlyContainerGatesVideoFx();
  void convertPage_audioOnlySourceSynthesizesVideo();
  void convertPage_retroCodecsDriveCapabilityUi();
  void convertPage_mp2OutputAndCapabilities();
  void picturesPage_loadsImageFixture();
  void picturesPage_largeImageConversionOnly();
  void picturesPage_mattingOffIgnoresRegionBox();
  void picturesPage_cropAndRotateTab();
  void documentsPage_loadsMarkdownFixture();
  void routeDroppedCodeFile_opensCodeShotPage();
  void routeDroppedUnknownFile_isIgnored();
  void themeAndLanguage_switchWithoutQmlErrors();
  void settingsPage_showsQueueConcurrency();
  void queueFlyout_opens();
  void documentsPage_rightPanelClicksAndHitTest();
  void extremeParameters_doNotCrash();
  void convertPage_singleSpaceShortcut();
  void convertPage_trimValidationClampsRanges();
  void convertPage_batchRemovePreservesParams();
  void convertPage_bitrateDefaultsFollowSource();
  void convertPage_subtitleTrackEditor();
  void convertPage_subtitleModeSurvivesLanguageSwitch();
  void convertPage_subtitleBilingualPreview();
  void convertPage_subtitleBatchPayload();
  void convertPage_subtitleDropAppendsTrack();
  void convertPage_codecConstraintsAndCombination();
  void convertPage_speedControlsAndCoordination();
  void convertPage_speedCardKeepsStableGeometry();
  // Must run before wizard_fiveStepFlow(): the wizard creates a second
  // MainWindow that re-attaches itself to the shared AppShell.
  void shell_routesFilesAndAttachesWindow();
  void floatingWidget_loadsWithoutQmlErrors();
  void wizard_fiveStepFlow();
  void cleanupTestCase();

private:
  static void messageHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &message);
  void handleMessage(QtMsgType type, const QMessageLogContext &ctx, const QString &message);

  QVector<CapturedMessage> takeQmlIssues();
  bool checkpoint(const QString &label);
  QString describe(const QVector<CapturedMessage> &messages) const;

  QObject *findPage(const QString &classNameFragment, const QString &requiredProperty) const;
  QObject *findChildWithProperty(QObject *root, const QString &classNameFragment, const char *property,
                                 const QVariant &value) const;
  QQuickItem *findItemWithProperty(QObject *root, const QString &classNameFragment, const char *property,
                                   const QVariant &value) const;
  QQuickItem *bottomMostTextField(QObject *root) const;
  QObject *findComboByLabel(QObject *root, const QString &label) const;
  QPointF itemCenterInWindow(const QQuickItem *item) const;
  QStringList hitChainAt(const QPointF &windowPoint) const;
  bool invokeQmlFunction(QObject *object, const char *function, const QVariant &argument = QVariant());
  QVariant readProperty(QObject *object, const char *name) const;
  QString saveWindowScreenshot(QQuickWindow *window, const QString &name);
  QString grabScreenshot(const QString &name);
  void registerContextProperties(QQmlApplicationEngine &engine);

  static TestQmlSmoke *s_instance;

  // Declaration order matters: the engine is declared last so it is destroyed
  // first, before the services its context properties point at.
  Translator m_translator;
  Sysfetch m_sysfetch;
  SettingsBridge m_settingsBridge;
  ThemeManager m_themeManager;
  FFmpegService m_ffmpegService;
  ImageService m_imageService;
  CodeShotService m_codeShotService;
  DocumentService m_docService;
  LinuxFFmpegSetup m_linuxFFmpegSetup;
  TaskQueueManager m_taskQueue{&m_ffmpegService, &m_imageService, &m_docService};
  QTemporaryDir m_workDir;
  fa::QtAwesome *m_awesome = nullptr;
  QQmlApplicationEngine m_engine;
  // Declared after the engine so the shell (and the floating widget window it
  // owns) is destroyed before the QML engine that created it.
  AppShell m_appShell{&m_translator};

  QQuickWindow *m_window = nullptr;
  QObject *m_convertPage = nullptr;
  QObject *m_picturesPage = nullptr;
  QObject *m_codeShotPage = nullptr;
  QObject *m_documentsPage = nullptr;
  QObject *m_queueFlyout = nullptr;

  QVector<CapturedMessage> m_messages;
  int m_checkedUpTo = 0;
  int m_screenshots = 0;
  QStringList m_screenshotPaths;
  QStringList m_screenshotFailures;
};

TestQmlSmoke *TestQmlSmoke::s_instance = nullptr;
static QtMessageHandler s_previousHandler = nullptr;

void TestQmlSmoke::messageHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &message) {
  if (s_instance) {
    s_instance->handleMessage(type, ctx, message);
  }
  if (s_previousHandler) {
    s_previousHandler(type, ctx, message);
  }
}

void TestQmlSmoke::handleMessage(QtMsgType type, const QMessageLogContext &ctx, const QString &message) {
  if (type == QtDebugMsg || type == QtInfoMsg)
    return;
  CapturedMessage captured;
  captured.type = type;
  captured.category = ctx.category ? QString::fromLatin1(ctx.category) : QString();
  captured.file = ctx.file ? QString::fromLatin1(ctx.file) : QString();
  captured.line = ctx.line;
  captured.function = ctx.function ? QString::fromLatin1(ctx.function) : QString();
  captured.message = message;
  captured.qmlRelated = looksQmlRelated(ctx, message);
  m_messages.append(captured);
}

QVector<CapturedMessage> TestQmlSmoke::takeQmlIssues() {
  QVector<CapturedMessage> issues;
  for (int i = m_checkedUpTo; i < m_messages.size(); ++i) {
    if (m_messages.at(i).qmlRelated)
      issues.append(m_messages.at(i));
  }
  return issues;
}

QString TestQmlSmoke::describe(const QVector<CapturedMessage> &messages) const {
  QStringList lines;
  for (const CapturedMessage &m : messages) {
    QString location = m.file;
    if (m.line > 0)
      location += QStringLiteral(":%1").arg(m.line);
    if (location.isEmpty())
      location = QStringLiteral("<no file>");
    lines << QStringLiteral("[%1] %2:%3 %4").arg(msgTypeName(m.type), location, m.function, m.message);
  }
  return lines.join(QLatin1Char('\n'));
}

bool TestQmlSmoke::checkpoint(const QString &label) {
  const QVector<CapturedMessage> issues = takeQmlIssues();
  m_checkedUpTo = m_messages.size();
  if (issues.isEmpty())
    return true;
  qInfo().noquote() << "QML defects after" << label << ":\n" << describe(issues);
  return false;
}

QObject *TestQmlSmoke::findPage(const QString &classNameFragment, const QString &requiredProperty) const {
  const auto roots = m_engine.rootObjects();
  if (roots.isEmpty())
    return nullptr;
  const QList<QObject *> all = roots.first()->findChildren<QObject *>();
  for (QObject *candidate : all) {
    const QString className = QString::fromLatin1(candidate->metaObject()->className());
    if (!className.contains(classNameFragment, Qt::CaseInsensitive))
      continue;
    if (candidate->metaObject()->indexOfProperty(requiredProperty.toLatin1()) < 0)
      continue;
    return candidate;
  }
  return nullptr;
}

QObject *TestQmlSmoke::findChildWithProperty(QObject *root, const QString &classNameFragment, const char *property,
                                             const QVariant &value) const {
  if (!root)
    return nullptr;
  const QList<QObject *> all = root->findChildren<QObject *>();
  for (QObject *candidate : all) {
    const QString className = QString::fromLatin1(candidate->metaObject()->className());
    if (!className.contains(classNameFragment, Qt::CaseInsensitive))
      continue;
    if (candidate->property(property) == value)
      return candidate;
  }
  return nullptr;
}

namespace {
void collectVisualItems(QQuickItem *item, QList<QQuickItem *> *out) {
  if (!item)
    return;
  out->append(item);
  const QList<QQuickItem *> children = item->childItems();
  for (QQuickItem *child : children)
    collectVisualItems(child, out);
}
} // namespace

QQuickItem *TestQmlSmoke::findItemWithProperty(QObject *root, const QString &classNameFragment, const char *property,
                                               const QVariant &value) const {
  auto *rootItem = qobject_cast<QQuickItem *>(root);
  if (!rootItem)
    return nullptr;
  QList<QQuickItem *> items;
  collectVisualItems(rootItem, &items);
  for (QQuickItem *item : items) {
    const QString className = QString::fromLatin1(item->metaObject()->className());
    if (!className.contains(classNameFragment, Qt::CaseInsensitive))
      continue;
    if (item->property(property) == value)
      return item;
  }
  return nullptr;
}

QQuickItem *TestQmlSmoke::bottomMostTextField(QObject *root) const {
  auto *rootItem = qobject_cast<QQuickItem *>(root);
  if (!rootItem)
    return nullptr;
  QList<QQuickItem *> items;
  collectVisualItems(rootItem, &items);
  QQuickItem *best = nullptr;
  qreal bestY = -1.0;
  for (QQuickItem *item : items) {
    const QString className = QString::fromLatin1(item->metaObject()->className());
    if (!className.contains(QStringLiteral("AppTextField"), Qt::CaseInsensitive))
      continue;
    if (!item->isVisible())
      continue;
    const QPointF center = itemCenterInWindow(item);
    if (center.y() > bestY) {
      bestY = center.y();
      best = item;
    }
  }
  return best;
}

QPointF TestQmlSmoke::itemCenterInWindow(const QQuickItem *item) const {
  if (!item)
    return QPointF();
  const QPointF scene = item->mapToScene(QPointF(item->width() / 2.0, item->height() / 2.0));
  return scene + m_window->contentItem()->position();
}

QStringList TestQmlSmoke::hitChainAt(const QPointF &windowPoint) const {
  QStringList chain;
  QQuickItem *item = m_window->contentItem();
  while (item) {
    const QString className = QString::fromLatin1(item->metaObject()->className());
    const QPointF centerScene = item->mapToScene(QPointF(item->width() / 2.0, item->height() / 2.0));
    chain << QStringLiteral("%1 center=(%2,%3) %4x%5 vis=%6 en=%7 buttons=0x%8")
                 .arg(className)
                 .arg(int(centerScene.x()))
                 .arg(int(centerScene.y()))
                 .arg(int(item->width()))
                 .arg(int(item->height()))
                 .arg(item->isVisible() ? 1 : 0)
                 .arg(item->isEnabled() ? 1 : 0)
                 .arg(int(item->acceptedMouseButtons()));
    const QPointF local = item->mapFromScene(windowPoint);
    QQuickItem *child = item->childAt(local.x(), local.y());
    if (!child)
      break;
    item = child;
  }
  return chain;
}

QObject *TestQmlSmoke::findComboByLabel(QObject *root, const QString &label) const {
  if (!root)
    return nullptr;
  const QList<QObject *> all = root->findChildren<QObject *>();
  for (QObject *candidate : all) {
    const QString className = QString::fromLatin1(candidate->metaObject()->className());
    if (!className.contains(QStringLiteral("AppComboBox"), Qt::CaseInsensitive))
      continue;
    const QVariantList model = candidate->property("model").toList();
    for (const QVariant &entry : model) {
      const QVariantMap map = entry.toMap();
      if (map.value(QStringLiteral("label")).toString() == label) {
        return candidate;
      }
    }
  }
  return nullptr;
}

bool TestQmlSmoke::invokeQmlFunction(QObject *object, const char *function, const QVariant &argument) {
  if (!object)
    return false;

  // QML functions with default parameters are still exposed through the meta
  // object with their full signature, so call them with the exact arity rather
  // than relying on a single QVariant overload.
  const QByteArray name(function);
  const QMetaObject *meta = object->metaObject();
  for (int i = 0; i < meta->methodCount(); ++i) {
    const QMetaMethod method = meta->method(i);
    if (method.name() != name)
      continue;
    const int count = method.parameterCount();
    if (count == 0 && !argument.isValid()) {
      return method.invoke(object, Qt::DirectConnection);
    }
    if (count == 1) {
      return method.invoke(object, Qt::DirectConnection, Q_ARG(QVariant, argument));
    }
    if (count == 2) {
      return method.invoke(object, Qt::DirectConnection, Q_ARG(QVariant, argument), Q_ARG(QVariant, QVariant()));
    }
    if (count == 3) {
      return method.invoke(object, Qt::DirectConnection, Q_ARG(QVariant, argument), Q_ARG(QVariant, QVariant()),
                           Q_ARG(QVariant, QVariant()));
    }
  }
  if (!argument.isValid()) {
    return QMetaObject::invokeMethod(object, function, Qt::DirectConnection);
  }
  return QMetaObject::invokeMethod(object, function, Qt::DirectConnection, Q_ARG(QVariant, argument));
}

QVariant TestQmlSmoke::readProperty(QObject *object, const char *name) const {
  if (!object)
    return QVariant();
  return object->property(name);
}

QString TestQmlSmoke::saveWindowScreenshot(QQuickWindow *window, const QString &name) {
  if (!window)
    return QString();
  QTest::qWait(60);
  window->requestUpdate();
  QTest::qWait(220);

  const QImage image = window->grabWindow();
  if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
    m_screenshotFailures << name;
    return QString();
  }

  const QString dir = QDir(FFChanTest::sourceDir()).filePath(QStringLiteral(".agents/screenshots"));
  if (!QDir().mkpath(dir)) {
    m_screenshotFailures << name + QStringLiteral(" (mkdir failed)");
    return QString();
  }
  const QString path = QDir(dir).filePath(name + QStringLiteral(".png"));
  if (!image.save(path, "PNG")) {
    m_screenshotFailures << name + QStringLiteral(" (save failed)");
    return QString();
  }
  ++m_screenshots;
  m_screenshotPaths << path;
  return path;
}

QString TestQmlSmoke::grabScreenshot(const QString &name) { return saveWindowScreenshot(m_window, name); }

void TestQmlSmoke::initTestCase() {
  s_instance = this;

  QVERIFY2(QDir::setCurrent(FFChanTest::sourceDir()), "cannot enter repository root");
  QVERIFY(m_workDir.isValid());
  // Keep ffchan_config.yaml side effects out of the repository.
  QVERIFY2(QDir::setCurrent(m_workDir.path()), "cannot enter temp dir");

  const QString configPath = m_workDir.filePath(QStringLiteral("ffchan_config.yaml"));
  FFChan::initializeSettings(configPath);

  m_translator.setLocale(FFChan::getSetting(QStringLiteral("language"), QStringLiteral("en")));
  m_themeManager.setColor(QColor(FFChan::getSetting(QStringLiteral("theme/color"), QStringLiteral("#39c5bb"))));
  m_themeManager.setMode(FFChan::getSetting(QStringLiteral("theme/mode"), QStringLiteral("auto")));
  m_themeManager.applyTheme();

  s_previousHandler = qInstallMessageHandler(&TestQmlSmoke::messageHandler);

  m_ffmpegService.refreshVersion();
  if (!m_awesome) {
    m_awesome = new fa::QtAwesome(qApp);
    m_awesome->initFontAwesome();
  }
  registerContextProperties(m_engine);

  m_engine.load(QUrl(QStringLiteral("qrc:/qml/MainWindow.qml")));
  if (m_engine.rootObjects().isEmpty()) {
    qWarning().noquote() << "QML load failed:\n" << describe(m_messages);
    QFAIL("qrc:/qml/MainWindow.qml produced no root object");
  }

  m_window = qobject_cast<QQuickWindow *>(m_engine.rootObjects().first());
  QVERIFY2(m_window, "MainWindow root object is not a QQuickWindow");
  QVERIFY(QTest::qWaitForWindowExposed(m_window));
  QTest::qWait(500);

  m_convertPage = findPage(QStringLiteral("ConvertPage"), QStringLiteral("mediaInfo"));
  m_picturesPage = findPage(QStringLiteral("PicturesPage"), QStringLiteral("formatModel"));
  m_codeShotPage = findPage(QStringLiteral("CodeShotPage"), QStringLiteral("currentThemeId"));
  m_documentsPage = findPage(QStringLiteral("DocumentsPage"), QStringLiteral("previewText"));
  m_queueFlyout = findPage(QStringLiteral("QueueFlyout"), QStringLiteral("expandedLogIds"));

  QVERIFY2(m_convertPage, "ConvertPage root object not found in QML tree");
  QVERIFY2(m_picturesPage, "PicturesPage root object not found in QML tree");
  QVERIFY2(m_codeShotPage, "CodeShotPage root object not found in QML tree");
  QVERIFY2(m_documentsPage, "DocumentsPage root object not found in QML tree");

  qInfo().noquote() << "QML smoke context ready; pages:" << m_convertPage->metaObject()->className()
                    << m_picturesPage->metaObject()->className() << m_codeShotPage->metaObject()->className()
                    << m_documentsPage->metaObject()->className()
                    << (m_queueFlyout ? m_queueFlyout->metaObject()->className() : "<QueueFlyout missing>");
}

void TestQmlSmoke::registerContextProperties(QQmlApplicationEngine &engine) {
  QQmlContext *context = engine.rootContext();
  context->setContextProperty("appVersion", QStringLiteral(FFCHAN_VERSION_STRING));
  context->setContextProperty("i18n", &m_translator);
  context->setContextProperty("sysfetch", &m_sysfetch);
  context->setContextProperty("settings", &m_settingsBridge);
  context->setContextProperty("theme", &m_themeManager);
  context->setContextProperty("ffmpeg", &m_ffmpegService);
  context->setContextProperty("imageService", &m_imageService);
  context->setContextProperty("codeShot", &m_codeShotService);
  context->setContextProperty("docService", &m_docService);
  context->setContextProperty("linuxFFmpegSetup", &m_linuxFFmpegSetup);
  context->setContextProperty("taskQueue", &m_taskQueue);
  context->setContextProperty("appShell", &m_appShell);

  engine.addImageProvider("imgpreview", new ImagePreviewProvider(&m_imageService));
  engine.addImageProvider("codeshot", new CodeShotPreviewProvider(&m_codeShotService));
  engine.addImageProvider("fa", new QtAwesomeQuickImageProvider(m_awesome));

  QObject::connect(&m_settingsBridge, &SettingsBridge::settingChanged, &engine,
                   [this](const QString &key, const QVariant &value) {
                     if (key == QStringLiteral("language")) {
                       m_translator.setLocale(value.toString());
                     } else if (key == QStringLiteral("theme/color")) {
                       m_themeManager.setColor(QColor(value.toString()));
                     } else if (key == QStringLiteral("theme/mode")) {
                       m_themeManager.setMode(value.toString());
                     } else if (key == QStringLiteral("ffmpeg-path")) {
                       m_ffmpegService.refreshVersion();
                     }
                   });
}

void TestQmlSmoke::mainWindow_loadsWithoutQmlErrors() {
  QCOMPARE(m_window->property("currentTab").toInt(), 0);
  QCOMPARE(m_window->property("width").toInt(), 1180);
  QCOMPARE(m_window->property("height").toInt(), 730);
  QVERIFY(m_window->isVisible());
  QVERIFY2(checkpoint(QStringLiteral("MainWindow initial load")),
           "QML warnings/errors were emitted while loading the main window");
  QVERIFY2(!grabScreenshot(QStringLiteral("smoke-00-home-initial")).isEmpty(),
           "QQuickWindow::grabWindow() failed for the initial home screenshot");
}

void TestQmlSmoke::tabs_allSixNavigate() {
  static const QStringList names{QStringLiteral("home"),     QStringLiteral("convert"),   QStringLiteral("pictures"),
                                 QStringLiteral("codeshot"), QStringLiteral("documents"), QStringLiteral("settings")};
  for (int tab = 0; tab < names.size(); ++tab) {
    QVERIFY2(m_window->setProperty("currentTab", tab), "cannot set currentTab");
    QTest::qWait(650); // entrance animation is 460 ms
    QCOMPARE(m_window->property("currentTab").toInt(), tab);
    grabScreenshot(QStringLiteral("smoke-01-tab%1-%2").arg(tab).arg(names.at(tab)));
    QVERIFY2(checkpoint(QStringLiteral("navigating to tab %1 (%2)").arg(tab).arg(names.at(tab))),
             qPrintable(QStringLiteral("QML defects while showing tab %1").arg(tab)));
  }
}

void TestQmlSmoke::codeShotPage_rendersPreview() {
  QVERIFY(m_window->setProperty("currentTab", 3));
  QTest::qWait(700);

  QTRY_VERIFY_WITH_TIMEOUT(readProperty(&m_codeShotService, "previewRevision").toInt() > 0, 6000);
  QVERIFY(readProperty(&m_codeShotService, "previewWidth").toInt() > 0);
  QVERIFY(readProperty(&m_codeShotService, "previewHeight").toInt() > 0);
  QVERIFY2(!m_codeShotService.previewImage().isNull(), "CodeShotService produced no preview bitmap");

  const int previousRevision = readProperty(&m_codeShotService, "previewRevision").toInt();
  QVERIFY(m_codeShotPage->setProperty("lineNumbers", false));
  QVERIFY2(invokeQmlFunction(m_codeShotPage, "renderPreviewNow"), "CodeShotPage.renderPreviewNow is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(&m_codeShotService, "previewRevision").toInt() > previousRevision, 4000);
  // Locked aspect ratio: setting a width must scale the code and derive the
  // matching height from the natural card size.
  QVERIFY2(invokeQmlFunction(m_codeShotPage, "setCanvasWidth", QVariant(800)),
           "CodeShotPage.setCanvasWidth is not invokable");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(&m_codeShotService, "previewWidth").toInt(), 800, 4000);
  const int naturalWidth = readProperty(&m_codeShotService, "naturalWidth").toInt();
  const int naturalHeight = readProperty(&m_codeShotService, "naturalHeight").toInt();
  QVERIFY(naturalWidth > 0);
  QVERIFY(naturalHeight > 0);
  const int expectedHeight = qRound(800.0 * naturalHeight / naturalWidth);
  QVERIFY2(qAbs(readProperty(&m_codeShotService, "previewHeight").toInt() - expectedHeight) <= 1,
           "locked ratio did not preserve the natural canvas aspect");
  QVERIFY(!readProperty(m_codeShotPage, "heightText").toString().isEmpty());
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("smoke-01d-codeshot-scaled"));

  // Unlocked mode still allows an exact custom canvas for social presets.
  QVERIFY(m_codeShotPage->setProperty("aspectLocked", false));
  QVERIFY(m_codeShotPage->setProperty("widthText", QStringLiteral("800")));
  QVERIFY(m_codeShotPage->setProperty("heightText", QStringLiteral("600")));
  QVERIFY2(invokeQmlFunction(m_codeShotPage, "renderPreviewNow"), "CodeShotPage.renderPreviewNow is not invokable");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(&m_codeShotService, "previewWidth").toInt(), 800, 4000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(&m_codeShotService, "previewHeight").toInt(), 600, 4000);
  QVERIFY(m_codeShotPage->setProperty("aspectLocked", true));

  // Syntax highlighting toggle must refresh both the editor overlay and the
  // exported/preview bitmap.
  const int beforeHighlight = readProperty(&m_codeShotService, "previewRevision").toInt();
  QVERIFY(m_codeShotPage->setProperty("highlight", false));
  QVERIFY(invokeQmlFunction(m_codeShotPage, "refreshHighlight"));
  QVERIFY2(invokeQmlFunction(m_codeShotPage, "renderPreviewNow"), "CodeShotPage.renderPreviewNow is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(&m_codeShotService, "previewRevision").toInt() > beforeHighlight, 4000);
  QVERIFY(readProperty(m_codeShotPage, "highlightedHtml").toString().contains(QStringLiteral("<span")));
  m_codeShotPage->setProperty("highlight", true);
  QVERIFY(invokeQmlFunction(m_codeShotPage, "refreshHighlight"));

  // The lightbox is a modal full-window preview.
  QVERIFY(invokeQmlFunction(m_codeShotPage, "openPreviewLightbox"));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_codeShotPage, "lightboxOpen").toBool(), 3000);
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("smoke-01b-codeshot-lightbox"));
  QVERIFY2(checkpoint(QStringLiteral("CodeShotPage lightbox")),
           "QML warnings/errors while opening the preview lightbox");
  QVERIFY(invokeQmlFunction(m_codeShotPage, "closePreviewLightbox"));
  QTRY_VERIFY_WITH_TIMEOUT(!readProperty(m_codeShotPage, "lightboxOpen").toBool(), 3000);

  QVERIFY(invokeQmlFunction(m_codeShotPage, "resetCanvasSize"));
  QVERIFY2(checkpoint(QStringLiteral("CodeShotPage preview render")),
           "QML warnings/errors while rendering the code screenshot page");
}

void TestQmlSmoke::codeShotPage_narrowLayout() {
  QVERIFY(m_window->setProperty("width", 960));
  QVERIFY(m_window->setProperty("height", 620));
  QVERIFY(m_window->setProperty("currentTab", 3));
  QTest::qWait(700);

  grabScreenshot(QStringLiteral("smoke-01c-codeshot-narrow"));
  QVERIFY2(checkpoint(QStringLiteral("CodeShotPage narrow layout")), "QML warnings/errors at the minimum window size");

  QVERIFY(m_window->setProperty("width", 1180));
  QVERIFY(m_window->setProperty("height", 730));
  QTest::qWait(400);
}

// FEAT3-05: a canvas side that exceeds the 5120 px cap must be written back
// into the field (and the locked partner recomputed) instead of staying 6000.
void TestQmlSmoke::codeShotPage_canvasClampWriteBack() {
  QVERIFY(m_codeShotPage);
  QVERIFY(m_window->setProperty("currentTab", 3));
  QTest::qWait(400);

  QVERIFY2(invokeQmlFunction(m_codeShotPage, "setCanvasWidth", QVariant(6000)),
           "CodeShotPage.setCanvasWidth is not invokable");
  const QString widthText = readProperty(m_codeShotPage, "widthText").toString();
  // The clamped value (possibly further reduced to keep the locked partner
  // within 5120 px) must be written back instead of staying 6000.
  const int width = widthText.toInt();
  QVERIFY2(width >= 1 && width <= 5120,
           qPrintable(QStringLiteral("canvas width not clamped to 5120: %1").arg(widthText)));
  QVERIFY2(width != 6000, "canvas width still reports the unclamped 6000");
  const QString heightText = readProperty(m_codeShotPage, "heightText").toString();
  if (!heightText.isEmpty()) {
    const int height = heightText.toInt();
    QVERIFY2(height >= 1 && height <= 5120,
             qPrintable(QStringLiteral("locked canvas height out of range: %1").arg(height)));
  }

  QVERIFY(invokeQmlFunction(m_codeShotPage, "resetCanvasSize"));
  QCOMPARE(readProperty(m_codeShotPage, "widthText").toString(), QString());
  QCOMPARE(readProperty(m_codeShotPage, "heightText").toString(), QString());
  QVERIFY2(checkpoint(QStringLiteral("CodeShotPage canvas clamp")),
           "QML warnings/errors while clamping the canvas size");
}

void TestQmlSmoke::convertPage_loadsMediaFixture() {
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));

  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(500);

  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile", fixture),
           "ConvertPage.requestLoadInputFile is not invokable");

  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);

  const QVariantMap mediaInfo = readProperty(m_convertPage, "mediaInfo").toMap();
  QCOMPARE(mediaInfo.value("valid").toBool(), true);
  QCOMPARE(mediaInfo.value("hasVideo").toBool(), true);
  QCOMPARE(mediaInfo.value("hasAudio").toBool(), true);
  QCOMPARE(mediaInfo.value("videoCodec").toString(), QStringLiteral("h264"));
  QCOMPARE(mediaInfo.value("audioCodec").toString(), QStringLiteral("aac"));
  QCOMPARE(mediaInfo.value("width").toInt(), 640);
  QCOMPARE(mediaInfo.value("height").toInt(), 360);
  QCOMPARE(mediaInfo.value("displayWidth").toInt(), 640);
  QCOMPARE(mediaInfo.value("displayHeight").toInt(), 360);
  QVERIFY2(mediaInfo.value("duration").toDouble() > 3.0 && mediaInfo.value("duration").toDouble() < 5.0,
           qPrintable(QStringLiteral("unexpected duration %1").arg(mediaInfo.value("duration").toDouble())));

  QCOMPARE(readProperty(m_convertPage, "inputPath").toString(), fixture);
  QCOMPARE(readProperty(m_convertPage, "validationError").toString(), QString());

  // Output suggestion: "<stem>_out.mp4" next to the input file.
  const QString outputPath = readProperty(m_convertPage, "outputPath").toString();
  QVERIFY2(!outputPath.isEmpty(), "ConvertPage did not suggest an output path");
  QVERIFY2(outputPath.endsWith(QStringLiteral(".mp4")), qPrintable("unexpected output suggestion: " + outputPath));
  QVERIFY2(outputPath.contains(QStringLiteral("_out")), qPrintable("missing _out suffix: " + outputPath));

  // Codec list must have been synchronized for the mp4 container.
  QVariant currentContainer;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "currentContainer", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, currentContainer)));
  QCOMPARE(currentContainer.toString(), QStringLiteral("mp4"));
  QVariant selectedVideoCodec;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "selectedVideoCodecId", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, selectedVideoCodec)));
  const QVariantList codecOptions = readProperty(m_convertPage, "videoCodecOptions").toList();
  QVERIFY2(!codecOptions.isEmpty(), "video codec option list is empty");
  // A fresh load must reset the encoder to the page's own default choice
  // (hardware encoder when the probe actually resolved one, otherwise the
  // software encoder) instead of inheriting whatever was selected before.
  QVariant defaultCodecIndex;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "defaultVideoCodecIndex", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, defaultCodecIndex),
                                    Q_ARG(QVariant, QVariant(codecOptions))));
  QVERIFY(defaultCodecIndex.toInt() >= 0 && defaultCodecIndex.toInt() < codecOptions.size());
  const QString expectedDefaultVCodec =
      codecOptions.at(defaultCodecIndex.toInt()).toMap().value(QStringLiteral("id")).toString();
  QVERIFY2(expectedDefaultVCodec.compare(QStringLiteral("none"), Qt::CaseInsensitive) != 0,
           "fresh load chose 'none' as the default video encoder");
  QCOMPARE(selectedVideoCodec.toString(), expectedDefaultVCodec);
  QVariant selectedAudioCodec;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "selectedAudioCodecId", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, selectedAudioCodec)));
  QCOMPARE(selectedAudioCodec.toString(), QStringLiteral("aac"));
  QVERIFY2(readProperty(m_convertPage, "audioCodecOptions").toList().size() > 0, "audio codec option list is empty");

  // Building arguments must not enqueue/run an actual transcode.
  QVariant currentArgs;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "currentArgs", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, currentArgs)));
  const QVariantList args = currentArgs.toList();
  QVERIFY2(args.size() > 4, "currentArgs() returned too few arguments");
  QVERIFY(args.contains(QVariant(fixture)));
  QCOMPARE(readProperty(&m_taskQueue, "activeCount").toInt(), 0);
  QCOMPARE(readProperty(&m_taskQueue, "running").toBool(), false);

  // Give MediaPlayer a moment to try to decode a frame; multimedia warnings
  // are environment issues and are not counted as QML defects.
  QTest::qWait(1200);
  grabScreenshot(QStringLiteral("smoke-02-convert-media-loaded"));
  QVERIFY2(checkpoint(QStringLiteral("ConvertPage media probe")),
           "QML warnings/errors after loading the media fixture");
}

void TestQmlSmoke::convertPage_audioOnlyContainerGatesVideoFx() {
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));

  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(500);
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile", fixture),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);

  const auto selectContainer = [this](const QString &container) {
    // selectContainer(container, syncNow) takes two QML parameters; pass
    // syncNow=true so the codec lists are synchronized immediately.
    return QMetaObject::invokeMethod(m_convertPage, "selectContainer", Qt::DirectConnection,
                                     Q_ARG(QVariant, QVariant(container)), Q_ARG(QVariant, QVariant(true)));
  };

  // A video container keeps the whole picture pipeline alive.
  QVERIFY2(selectContainer(QStringLiteral("mp4")), "ConvertPage.selectContainer is not invokable");
  QCOMPARE(readProperty(m_convertPage, "audioOnlyOutput").toBool(), false);
  QCOMPARE(readProperty(m_convertPage, "allowVideoFx").toBool(), true);

  // Park the inspector on the Video FX tab, then pull the picture out from
  // under it by switching to an audio-only container.
  m_convertPage->setProperty("inspectorTab", 3);
  QCOMPARE(readProperty(m_convertPage, "inspectorTab").toInt(), 3);

  QVERIFY(selectContainer(QStringLiteral("mp3")));
  QCOMPARE(readProperty(m_convertPage, "audioOnlyOutput").toBool(), true);
  QCOMPARE(readProperty(m_convertPage, "allowVideoFx").toBool(), false);
  // The inspector must never linger on the tab that just greyed out.
  QCOMPARE(readProperty(m_convertPage, "inspectorTab").toInt(), 1);

  // The Video FX pill itself is disabled (greyed out), not silently clickable.
  const QString fxLabel = m_translator.tr(QStringLiteral("convert.tab.fx"));
  QQuickItem *fxPill = findItemWithProperty(m_convertPage, QStringLiteral("PillButton"), "text", QVariant(fxLabel));
  QVERIFY2(fxPill, "ConvertPage Video FX pill not found");
  QCOMPARE(fxPill->isEnabled(), false);

  // Visual evidence: audio tab keeps the (audio) container picker while the
  // Video FX pill is greyed out.
  QTest::qWait(350);
  grabScreenshot(QStringLiteral("smoke-02b-convert-audio-only-container"));

  // The output container picker belongs to the Video/Audio tabs only.
  for (int tab = 0; tab <= 1; ++tab) {
    m_convertPage->setProperty("inspectorTab", tab);
    QVERIFY2(readProperty(m_convertPage, "containerPickerVisible").toBool(),
             qPrintable(QStringLiteral("container picker hidden on media tab %1").arg(tab)));
  }
  for (int tab = 2; tab <= 4; ++tab) {
    m_convertPage->setProperty("inspectorTab", tab);
    QVERIFY2(!readProperty(m_convertPage, "containerPickerVisible").toBool(),
             qPrintable(QStringLiteral("container picker still shown on tab %1").arg(tab)));
  }

  // Visual evidence: a non-media tab starts straight with its own controls.
  m_convertPage->setProperty("inspectorTab", 2);
  QTest::qWait(350);
  grabScreenshot(QStringLiteral("smoke-02c-convert-mixing-no-container"));

  // Going back to a video container restores the picture pipeline and the pill.
  QVERIFY(selectContainer(QStringLiteral("mp4")));
  QCOMPARE(readProperty(m_convertPage, "audioOnlyOutput").toBool(), false);
  QCOMPARE(readProperty(m_convertPage, "allowVideoFx").toBool(), true);
  QCOMPARE(fxPill->isEnabled(), true);

  m_convertPage->setProperty("inspectorTab", 0);
  QVERIFY2(checkpoint(QStringLiteral("audio-only container gating")),
           "QML warnings/errors after audio-only container gating");
}

void TestQmlSmoke::convertPage_audioOnlySourceSynthesizesVideo() {
  const QString audio = FFChanTest::fixturePath(QStringLiteral("sample_audio.mp3"));
  QVERIFY2(QFileInfo::exists(audio), qPrintable("missing fixture " + audio));

  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(500);
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile", audio),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);
  QCOMPARE(readProperty(m_convertPage, "mediaInfo").toMap().value("hasVideo").toBool(), false);

  const auto selectContainer = [this](const QString &container) {
    return QMetaObject::invokeMethod(m_convertPage, "selectContainer", Qt::DirectConnection,
                                     Q_ARG(QVariant, QVariant(container)), Q_ARG(QVariant, QVariant(true)));
  };
  const auto invokeVariant = [this](const QString &function) -> QVariant {
    QVariant value;
    if (!QMetaObject::invokeMethod(m_convertPage, function.toLatin1().constData(), Qt::DirectConnection,
                                   Q_RETURN_ARG(QVariant, value))) {
      return QVariant();
    }
    return value;
  };
  const auto argValue = [](const QVariantList &args, const QString &key) -> QString {
    const int i = args.indexOf(key);
    return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1).toString() : QString();
  };
  const auto argValues = [](const QVariantList &args, const QString &key) -> QStringList {
    QStringList values;
    for (int i = 0; i + 1 < args.size(); ++i) {
      if (args.at(i).toString() == key)
        values << args.at(i + 1).toString();
    }
    return values;
  };
  const auto findComboContainingOption = [this](const QString &id) -> QObject * {
    for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
      if (!QString::fromLatin1(candidate->metaObject()->className())
               .contains(QStringLiteral("AppComboBox"), Qt::CaseInsensitive))
        continue;
      const QVariantList model = candidate->property("model").toList();
      for (const QVariant &entry : model) {
        if (entry.toMap().value(QStringLiteral("id")).toString() == id)
          return candidate;
      }
    }
    return nullptr;
  };

  // Audio-only source defaults to an audio container.
  QCOMPARE(readProperty(m_convertPage, "audioOnlyOutput").toBool(), true);

  // Wrap it into MP4: the picture stream stays disabled until an encoder is chosen.
  QVERIFY(selectContainer(QStringLiteral("mp4")));
  QCOMPARE(readProperty(m_convertPage, "audioOnlyOutput").toBool(), false);
  QCOMPARE(readProperty(m_convertPage, "syntheticVideoActive").toBool(), false);
  // "Keep original" still resolves to nothing because there is no source picture.
  const QVariantMap untouched = invokeVariant(QStringLiteral("resolvedTargetSize")).toMap();
  QCOMPARE(untouched.value(QStringLiteral("w")).toInt(), 0);
  QCOMPARE(invokeVariant(QStringLiteral("resolvedFps")).toDouble(), 0.0);

  // Picking a real video encoder must seed 720p60 instead of "keep original".
  QObject *codecCombo = findComboContainingOption(QStringLiteral("libx264"));
  QVERIFY2(codecCombo, "video codec combo offering libx264 not found");
  const QVariantList codecModel = codecCombo->property("model").toList();
  int x264Index = -1;
  for (int i = 0; i < codecModel.size(); ++i) {
    if (codecModel.at(i).toMap().value(QStringLiteral("id")).toString() == QStringLiteral("libx264")) {
      x264Index = i;
      break;
    }
  }
  QVERIFY(x264Index >= 0);
  QVERIFY(codecCombo->setProperty("currentIndex", x264Index));
  QTest::qWait(120);

  QCOMPARE(readProperty(m_convertPage, "syntheticVideoActive").toBool(), true);
  const QVariantMap size = invokeVariant(QStringLiteral("resolvedTargetSize")).toMap();
  QCOMPARE(size.value(QStringLiteral("w")).toInt(), 1280);
  QCOMPARE(size.value(QStringLiteral("h")).toInt(), 720);
  QCOMPARE(invokeVariant(QStringLiteral("resolvedFps")).toDouble(), 60.0);

  const QVariantList args = invokeVariant(QStringLiteral("currentArgs")).toList();
  QCOMPARE(argValues(args, QStringLiteral("-i")).size(), 2);
  QCOMPARE(argValue(args, QStringLiteral("-f")), QStringLiteral("lavfi"));
  QCOMPARE(argValues(args, QStringLiteral("-map")), QStringList({QStringLiteral("1:v:0"), QStringLiteral("0:a:0?")}));
  QVERIFY(args.contains(QStringLiteral("-shortest")));
  QCOMPARE(argValue(args, QStringLiteral("-r")), QStringLiteral("60"));
  QVERIFY2(!args.contains(QStringLiteral("-hwaccel")), "hardware decoding must be disabled for audio-only sources");

  // No stream copy for a source without a picture.
  QStringList videoIds;
  for (const QVariant &entry : readProperty(m_convertPage, "videoCodecOptions").toList()) {
    videoIds << entry.toMap().value(QStringLiteral("id")).toString();
  }
  QVERIFY2(videoIds.contains(QStringLiteral("libx264")), "real video encoders stay available");
  QVERIFY2(!videoIds.contains(QStringLiteral("copy")), "copy must not be offered for a source without a video stream");

  // Hardware decode and the target-size estimator have nothing to operate on.
  auto *hwDecodeCard = m_convertPage->findChild<QObject *>(QStringLiteral("hwDecodeCard"));
  auto *estimator = m_convertPage->findChild<QObject *>(QStringLiteral("targetSizeEstimator"));
  QVERIFY2(hwDecodeCard, "hardware decode card not found");
  QVERIFY2(estimator, "target size estimator card not found");
  QVERIFY2(!hwDecodeCard->property("visible").toBool(), "hardware decode block must be hidden for audio-only sources");
  QVERIFY2(!estimator->property("visible").toBool(), "target size estimator must be hidden for synthetic video");

  // The mixer's bottom stop is a true mute, not a faint -20 dB residue.
  QObject *masterVolume = nullptr;
  for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
    if (!QString::fromLatin1(candidate->metaObject()->className())
             .contains(QStringLiteral("AppSlider"), Qt::CaseInsensitive))
      continue;
    if (candidate->property("from").toDouble() == -60.0 && candidate->property("to").toDouble() == 20.0) {
      masterVolume = candidate;
      break;
    }
  }
  QVERIFY2(masterVolume, "master volume slider (-60..+20 dB) not found");
  QCOMPARE(readProperty(m_convertPage, "masterVolumeMuted").toBool(), false);
  QVERIFY(masterVolume->setProperty("value", -60.0));
  QCOMPARE(readProperty(m_convertPage, "masterVolumeMuted").toBool(), true);
  QCOMPARE(readProperty(m_convertPage, "masterVolumeDb").toDouble(), -60.0);
  QCOMPARE(argValue(invokeVariant(QStringLiteral("currentArgs")).toList(), QStringLiteral("-af")),
           QStringLiteral("volume=0"));

  // Visual evidence: the mixer's bottom stop reads −∞ dB.
  m_convertPage->setProperty("inspectorTab", 2);
  QTest::qWait(300);
  grabScreenshot(QStringLiteral("smoke-02e-convert-master-volume-mute"));

  QVERIFY(masterVolume->setProperty("value", -3.0));
  QCOMPARE(argValue(invokeVariant(QStringLiteral("currentArgs")).toList(), QStringLiteral("-af")),
           QStringLiteral("volume=-3.0dB"));
  QVERIFY(masterVolume->setProperty("value", 0.0));

  // Visual evidence: black-frame generation is announced in the video tab.
  m_convertPage->setProperty("inspectorTab", 0);
  QTest::qWait(350);
  grabScreenshot(QStringLiteral("smoke-02d-convert-audio-only-synthetic-video"));

  // A real video source restores copy, the hardware-decode block and the estimator.
  const QString video = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile", video),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("hasVideo").toBool(), 15000);
  QCOMPARE(readProperty(m_convertPage, "syntheticVideoActive").toBool(), false);
  videoIds.clear();
  for (const QVariant &entry : readProperty(m_convertPage, "videoCodecOptions").toList()) {
    videoIds << entry.toMap().value(QStringLiteral("id")).toString();
  }
  QVERIFY2(videoIds.contains(QStringLiteral("copy")), "copy must come back for a real video source");
  QVERIFY2(hwDecodeCard->property("visible").toBool(), "hardware decode block must return for a real video source");
  QVERIFY2(estimator->property("visible").toBool(), "target size estimator must return for a real video source");
  QVERIFY2(checkpoint(QStringLiteral("audio-only synthetic video")),
           "QML warnings/errors after enabling synthetic video");
}

void TestQmlSmoke::convertPage_retroCodecsDriveCapabilityUi() {
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(500);
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile", fixture),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);

  const auto stringList = [this](const char *name) {
    QStringList out;
    for (const QVariant &value : readProperty(m_convertPage, name).toList()) {
      out << value.toString();
    }
    return out;
  };
  const auto selectContainer = [this](const QString &container) {
    return QMetaObject::invokeMethod(m_convertPage, "selectContainer", Qt::DirectConnection,
                                     Q_ARG(QVariant, QVariant(container)), Q_ARG(QVariant, QVariant(true)));
  };
  const auto findComboContaining = [this](const QString &id) -> QObject * {
    for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
      if (!QString::fromLatin1(candidate->metaObject()->className())
               .contains(QStringLiteral("AppComboBox"), Qt::CaseInsensitive))
        continue;
      const QVariantList model = candidate->property("model").toList();
      for (const QVariant &entry : model) {
        if (entry.toMap().value(QStringLiteral("id")).toString() == id)
          return candidate;
      }
    }
    return nullptr;
  };
  const auto selectCodec = [&](const QString &id) {
    QObject *combo = findComboContaining(id);
    if (!combo)
      return false;
    const QVariantList model = combo->property("model").toList();
    int index = -1;
    for (int i = 0; i < model.size(); ++i) {
      if (model.at(i).toMap().value(QStringLiteral("id")).toString() == id) {
        index = i;
        break;
      }
    }
    if (index < 0)
      return false;
    const bool ok = combo->setProperty("currentIndex", index);
    QTest::qWait(180);
    return ok;
  };
  const auto findComboWithLabel = [this](const QString &label) -> QQuickItem * {
    auto *rootItem = qobject_cast<QQuickItem *>(m_convertPage);
    QList<QQuickItem *> items;
    collectVisualItems(rootItem, &items);
    for (QQuickItem *item : items) {
      if (!QString::fromLatin1(item->metaObject()->className())
               .contains(QStringLiteral("AppComboBox"), Qt::CaseInsensitive))
        continue;
      for (const QVariant &entry : item->property("model").toList()) {
        if (entry.toMap().value(QStringLiteral("label")).toString() == label || entry.toString() == label) {
          return item;
        }
      }
    }
    return nullptr;
  };
  const auto findSliderByRange = [this](double from, double to) -> QQuickItem * {
    auto *rootItem = qobject_cast<QQuickItem *>(m_convertPage);
    QList<QQuickItem *> items;
    collectVisualItems(rootItem, &items);
    for (QQuickItem *item : items) {
      if (!QString::fromLatin1(item->metaObject()->className())
               .contains(QStringLiteral("AppSlider"), Qt::CaseInsensitive))
        continue;
      if (qFuzzyCompare(item->property("from").toDouble(), from) &&
          qFuzzyCompare(item->property("to").toDouble(), to)) {
        return item;
      }
    }
    return nullptr;
  };
  const auto bitrateFieldItem = [this]() -> QQuickItem * {
    return qobject_cast<QQuickItem *>(m_convertPage->findChild<QObject *>(QStringLiteral("videoBitrateField")));
  };
  const auto findTextFieldWithText = [this](const QString &text) -> QQuickItem * {
    auto *rootItem = qobject_cast<QQuickItem *>(m_convertPage);
    QList<QQuickItem *> items;
    collectVisualItems(rootItem, &items);
    for (QQuickItem *item : items) {
      if (!QString::fromLatin1(item->metaObject()->className())
               .contains(QStringLiteral("AppTextField"), Qt::CaseInsensitive))
        continue;
      if (item->property("text").toString() == text)
        return item;
    }
    return nullptr;
  };
  const auto findVisibleText = [this](const QString &needle) -> QQuickItem * {
    auto *rootItem = qobject_cast<QQuickItem *>(m_convertPage);
    QList<QQuickItem *> items;
    collectVisualItems(rootItem, &items);
    for (QQuickItem *item : items) {
      if (!item->isVisible())
        continue;
      const QString text = item->property("text").toString();
      if (!text.isEmpty() && text.contains(needle))
        return item;
    }
    return nullptr;
  };
  const auto pixelIds = [this]() {
    QStringList ids;
    for (const QVariant &value : readProperty(m_convertPage, "pixFmtOptions").toList()) {
      ids << value.toMap().value(QStringLiteral("id")).toString();
    }
    return ids;
  };
  const auto codecIds = [this](const char *name) {
    QStringList ids;
    for (const QVariant &value : readProperty(m_convertPage, name).toList()) {
      ids << value.toMap().value(QStringLiteral("id")).toString();
    }
    return ids;
  };
  const auto argValue = [](const QVariantList &args, const QString &key) {
    const int index = args.indexOf(QVariant(key));
    return (index >= 0 && index + 1 < args.size()) ? args.at(index + 1).toString() : QString();
  };
  const auto currentArgs = [this]() {
    QVariant value;
    if (!QMetaObject::invokeMethod(m_convertPage, "currentArgs", Qt::DirectConnection, Q_RETURN_ARG(QVariant, value))) {
      return QVariantList();
    }
    return value.toList();
  };

  // 1) The container picker is split into video and audio columns and keeps
  //    the documented popularity ordering.
  const QStringList videoContainers = stringList("videoContainers");
  const QStringList audioContainers = stringList("audioContainers");
  QVERIFY2(videoContainers.size() >= 10, "video container column is unexpectedly small");
  QVERIFY2(audioContainers.size() >= 8, "audio container column is unexpectedly small");
  QCOMPARE(videoContainers.value(0), QStringLiteral("mp4"));
  QCOMPARE(audioContainers.value(0), QStringLiteral("mp3"));
  for (const QString &container :
       {QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov"), QStringLiteral("avi"),
        QStringLiteral("flv"), QStringLiteral("wmv"), QStringLiteral("rm"), QStringLiteral("amv")}) {
    QVERIFY2(videoContainers.contains(container), qPrintable(container));
  }
  for (const QString &container : {QStringLiteral("mp3"), QStringLiteral("m4a"), QStringLiteral("flac"),
                                   QStringLiteral("wav"), QStringLiteral("wma")}) {
    QVERIFY2(audioContainers.contains(container), qPrintable(container));
  }
  for (const QString &container : {QStringLiteral("mp3"), QStringLiteral("wav")}) {
    QVERIFY2(!videoContainers.contains(container),
             qPrintable(QStringLiteral("%1 must stay in the audio column").arg(container)));
  }
  for (const QString &container : {QStringLiteral("mp4"), QStringLiteral("mkv")}) {
    QVERIFY2(!audioContainers.contains(container),
             qPrintable(QStringLiteral("%1 must stay in the video column").arg(container)));
  }
  QVERIFY2(checkpoint(QStringLiteral("retro container columns")), "QML warnings after opening the container picker");

  // 2) AVI + msvideo1: fixed-rate RGB codec.  CRF and bitrate controls must
  //    both disappear, and only the legal RGB555 pixel format is listed.
  QVERIFY2(selectContainer(QStringLiteral("avi")), "selectContainer(avi) failed");
  QTest::qWait(180);
  QVERIFY2(codecIds("videoCodecOptions").contains(QStringLiteral("msvideo1")),
           "AVI video codec list is missing msvideo1");
  QVERIFY2(codecIds("audioCodecOptions").contains(QStringLiteral("adpcm_ms")),
           "AVI audio codec list is missing adpcm_ms");
  QVERIFY2(selectCodec(QStringLiteral("msvideo1")), "msvideo1 combo selection failed");
  {
    const QVariantMap cap = readProperty(m_convertPage, "videoCap").toMap();
    QCOMPARE(cap.value(QStringLiteral("supportsRateControl")).toBool(), false);
    QCOMPARE(cap.value(QStringLiteral("supportsCrf")).toBool(), false);
    QVERIFY2(pixelIds().contains(QStringLiteral("rgb555le")), "msvideo1 does not advertise rgb555le");
    QQuickItem *pixCombo = findComboWithLabel(QStringLiteral("rgb555le"));
    QVERIFY2(pixCombo && pixCombo->isVisible(), "pixel format combo is not visible for msvideo1");
    QQuickItem *rateMode = findComboWithLabel(m_translator.tr(QStringLiteral("convert.rateMode.bitrate")));
    QVERIFY2(!rateMode || !rateMode->isVisible(), "rate-control selector must be hidden for a fixed-rate encoder");
    QQuickItem *crfSlider = findSliderByRange(14.0, 35.0);
    QVERIFY2(!crfSlider || !crfSlider->isVisible(), "CRF slider must be hidden for a fixed-rate encoder");
    QQuickItem *bitrateField = bitrateFieldItem();
    QVERIFY2(!bitrateField || !bitrateField->isVisible(),
             "video bitrate field must be hidden for a fixed-rate encoder");
    QVERIFY2(findVisibleText(QStringLiteral("4 对齐")) != nullptr ||
                 findVisibleText(QStringLiteral("align to 4")) != nullptr,
             "msvideo1 must explain its 4x4 block alignment");
  }
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("retro-ui-01-msvideo1-fixed-rate"));
  QVERIFY2(checkpoint(QStringLiteral("retro msvideo1 capability UI")), "QML warnings for the msvideo1 capability UI");

  // 3) msmpeg4v2: bitrate-only.  The CRF/rate-mode selector is hidden (there
  //    is no CRF to choose) while the bitrate field appears.
  QVERIFY2(selectCodec(QStringLiteral("h261")), "h261 combo selection failed");
  QVERIFY2(findVisibleText(QStringLiteral("352×288")) != nullptr, "h261 must explain its fixed CIF geometry");
  QVERIFY2(selectCodec(QStringLiteral("dvvideo")), "dvvideo combo selection failed");
  QVERIFY2(findVisibleText(QStringLiteral("720×480")) != nullptr, "dvvideo must explain its fixed NTSC/PAL geometry");
  QVERIFY2(selectCodec(QStringLiteral("msmpeg4v2")), "msmpeg4v2 combo selection failed");
  {
    const QVariantMap cap = readProperty(m_convertPage, "videoCap").toMap();
    QCOMPARE(cap.value(QStringLiteral("supportsRateControl")).toBool(), true);
    QCOMPARE(cap.value(QStringLiteral("supportsCrf")).toBool(), false);
    QQuickItem *rateMode = findComboWithLabel(m_translator.tr(QStringLiteral("convert.rateMode.bitrate")));
    QVERIFY2(!rateMode || !rateMode->isVisible(), "bitrate-only encoder must hide the CRF/rate-mode selector");
    QQuickItem *bitrateField = bitrateFieldItem();
    QVERIFY2(bitrateField && bitrateField->isVisible(), "bitrate-only encoder must show the video bitrate field");
    QQuickItem *crfSlider = findSliderByRange(14.0, 35.0);
    QVERIFY2(!crfSlider || !crfSlider->isVisible(), "bitrate-only encoder must not show the CRF slider");
  }
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("retro-ui-02-msmpeg4v2-bitrate-only"));
  QVERIFY2(checkpoint(QStringLiteral("retro msmpeg4v2 capability UI")), "QML warnings for the msmpeg4v2 capability UI");

  // 4) zmbv is lossless: no rate-control selector, no bitrate field.
  QVERIFY2(selectCodec(QStringLiteral("zmbv")), "zmbv combo selection failed");
  {
    const QVariantMap cap = readProperty(m_convertPage, "videoCap").toMap();
    QCOMPARE(cap.value(QStringLiteral("supportsRateControl")).toBool(), false);
    QCOMPARE(cap.value(QStringLiteral("supportsCrf")).toBool(), false);
    QQuickItem *rateMode = findComboWithLabel(m_translator.tr(QStringLiteral("convert.rateMode.bitrate")));
    QVERIFY2(!rateMode || !rateMode->isVisible(), "lossless encoder must hide the rate-control selector");
    QQuickItem *bitrateField = bitrateFieldItem();
    QVERIFY2(!bitrateField || !bitrateField->isVisible(), "lossless encoder must hide the bitrate field");
  }

  // 5) MOV + qtrle exposes the alpha-capable argb pixel format.
  QVERIFY2(selectContainer(QStringLiteral("mov")), "selectContainer(mov) failed");
  QTest::qWait(180);
  QVERIFY2(selectCodec(QStringLiteral("qtrle")), "qtrle combo selection failed");
  QVERIFY2(pixelIds().contains(QStringLiteral("argb")), "qtrle does not advertise argb");
  QVERIFY2(findComboWithLabel(QStringLiteral("argb")) != nullptr, "qtrle pixel format combo is missing argb");

  // 6) RM + rv20: RealVideo is bitrate-only and exposes the RM container.
  QVERIFY2(selectContainer(QStringLiteral("rm")), "selectContainer(rm) failed");
  QTest::qWait(180);
  QVERIFY2(codecIds("videoCodecOptions").contains(QStringLiteral("rv10")), "RM video codec list is missing rv10");
  QVERIFY2(codecIds("videoCodecOptions").contains(QStringLiteral("rv20")), "RM video codec list is missing rv20");
  QVERIFY2(codecIds("audioCodecOptions").contains(QStringLiteral("real_144")),
           "RM audio codec list is missing real_144");
  QVERIFY2(selectCodec(QStringLiteral("rv20")), "rv20 combo selection failed");
  QVERIFY2(selectCodec(QStringLiteral("ac3")), "ac3 combo selection failed");
  QVERIFY(invokeQmlFunction(m_convertPage, "updateOutputSuggestion"));
  {
    const QVariantList args = currentArgs();
    QVariant selectedVideo;
    QMetaObject::invokeMethod(m_convertPage, "selectedVideoCodecId", Qt::DirectConnection,
                              Q_RETURN_ARG(QVariant, selectedVideo));

    QVERIFY2(argValue(args, QStringLiteral("-c:v")) == QStringLiteral("rv20"),
             qPrintable(QStringLiteral("selected=%1 args=%2")
                            .arg(selectedVideo.toString(), QStringList([&args] {
                                                             QStringList out;
                                                             for (const QVariant &v : args)
                                                               out << v.toString();
                                                             return out;
                                                           }())
                                                               .join(QLatin1Char(' ')))));
    QVERIFY2(!argValue(args, QStringLiteral("-b:v")).isEmpty(), "rv20 must lock a target bitrate");
    QVERIFY2(findVisibleText(QStringLiteral("1280×720")) != nullptr, "RealVideo must explain its 1280x720 cap");
  }
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("retro-ui-03-rm-realvideo"));
  QVERIFY2(checkpoint(QStringLiteral("retro RM capability UI")), "QML warnings for the RM capability UI");

  // 7) AMV: single audio stream, 25 fps, 22050 Hz mono and block_size 882.
  QVERIFY2(selectContainer(QStringLiteral("amv")), "selectContainer(amv) failed");
  QTest::qWait(180);
  QVERIFY2(codecIds("videoCodecOptions").contains(QStringLiteral("amv")), "AMV video codec list is missing amv");
  QVERIFY2(!codecIds("videoCodecOptions").contains(QStringLiteral("none")), "AMV cannot encode without a video stream");
  QVERIFY2(codecIds("audioCodecOptions").contains(QStringLiteral("adpcm_ima_amv")),
           "AMV audio codec list is missing adpcm_ima_amv");
  QVERIFY2(selectCodec(QStringLiteral("amv")), "amv combo selection failed");
  QVERIFY(invokeQmlFunction(m_convertPage, "updateOutputSuggestion"));
  {
    const QVariantList args = currentArgs();
    QCOMPARE(argValue(args, QStringLiteral("-c:a")), QStringLiteral("adpcm_ima_amv"));
    QCOMPARE(argValue(args, QStringLiteral("-ar")), QStringLiteral("22050"));
    QCOMPARE(argValue(args, QStringLiteral("-ac")), QStringLiteral("1"));
    QCOMPARE(argValue(args, QStringLiteral("-block_size")), QStringLiteral("882"));
    QCOMPARE(argValue(args, QStringLiteral("-r")), QStringLiteral("25"));
    QVERIFY2(findVisibleText(QStringLiteral("25 fps")) != nullptr,
             "AMV must explain the fixed 25 fps / 22050 Hz mono format");
  }
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("retro-ui-04-amv"));
  QVERIFY2(checkpoint(QStringLiteral("retro AMV capability UI")), "QML warnings for the AMV capability UI");

  // 8) WAV + libgsm hides the audio bitrate controls and keeps GSM 6.10.
  QVERIFY2(selectContainer(QStringLiteral("wav")), "selectContainer(wav) failed");
  QTest::qWait(180);
  QVERIFY2(codecIds("audioCodecOptions").contains(QStringLiteral("libgsm")), "WAV audio codec list is missing libgsm");
  QVERIFY2(selectCodec(QStringLiteral("libgsm")), "libgsm combo selection failed");
  {
    const QVariantMap cap = readProperty(m_convertPage, "audioCap").toMap();
    QCOMPARE(cap.value(QStringLiteral("supportsBitrate")).toBool(), false);
    const QVariantList bitrateModel = readProperty(m_convertPage, "audioBitrateOptions").toList();
    QQuickItem *audioBitrate = nullptr;
    auto *rootItem = qobject_cast<QQuickItem *>(m_convertPage);
    QList<QQuickItem *> items;
    collectVisualItems(rootItem, &items);
    for (QQuickItem *item : items) {
      if (!QString::fromLatin1(item->metaObject()->className())
               .contains(QStringLiteral("AppComboBox"), Qt::CaseInsensitive))
        continue;
      if (item->property("model").toList() == bitrateModel) {
        audioBitrate = item;
        break;
      }
    }
    QVERIFY2(!audioBitrate || !audioBitrate->isVisible(), "audio bitrate selector must be hidden for libgsm");
    QVERIFY(invokeQmlFunction(m_convertPage, "updateOutputSuggestion"));
    const QVariantList args = currentArgs();
    QCOMPARE(argValue(args, QStringLiteral("-c:a")), QStringLiteral("libgsm_ms"));
    QCOMPARE(argValue(args, QStringLiteral("-ar")), QStringLiteral("8000"));
    QCOMPARE(argValue(args, QStringLiteral("-ac")), QStringLiteral("1"));
  }
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("retro-ui-05-libgsm"));
  QVERIFY2(checkpoint(QStringLiteral("retro libgsm capability UI")), "QML warnings for the libgsm capability UI");
}

void TestQmlSmoke::convertPage_mp2OutputAndCapabilities() {
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(400);
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile", fixture),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);

  const auto selectContainer = [this](const QString &container) {
    return QMetaObject::invokeMethod(m_convertPage, "selectContainer", Qt::DirectConnection,
                                     Q_ARG(QVariant, QVariant(container)), Q_ARG(QVariant, QVariant(true)));
  };
  const auto codecIds = [this](const char *name) {
    QStringList ids;
    for (const QVariant &value : readProperty(m_convertPage, name).toList()) {
      ids << value.toMap().value(QStringLiteral("id")).toString();
    }
    return ids;
  };
  const auto currentArgs = [this]() {
    QVariant value;
    if (!QMetaObject::invokeMethod(m_convertPage, "currentArgs", Qt::DirectConnection, Q_RETURN_ARG(QVariant, value))) {
      return QVariantList();
    }
    return value.toList();
  };
  const auto argValue = [](const QVariantList &args, const QString &key) {
    const int index = args.indexOf(QVariant(key));
    return (index >= 0 && index + 1 < args.size()) ? args.at(index + 1).toString() : QString();
  };

  QVERIFY2(selectContainer(QStringLiteral("mp2")), "selectContainer(mp2) failed");
  QTest::qWait(180);
  QCOMPARE(readProperty(m_convertPage, "audioOnlyOutput").toBool(), true);
  QCOMPARE(codecIds("videoCodecOptions"), QStringList{QStringLiteral("none")});
  {
    QStringList audioContainers;
    for (const QVariant &value : readProperty(m_convertPage, "audioContainers").toList()) {
      audioContainers << value.toString();
    }
    QVERIFY2(audioContainers.indexOf(QStringLiteral("mp2")) > audioContainers.indexOf(QStringLiteral("wav")),
             "MP2 container must be sorted below the common audio containers");
    QVERIFY2(audioContainers.indexOf(QStringLiteral("mp2")) < audioContainers.indexOf(QStringLiteral("spx")),
             "MP2 container must stay above the raw Speex/DTS containers");
  }
  const QStringList audioIds = codecIds("audioCodecOptions");
  QVERIFY2(audioIds.contains(QStringLiteral("mp2")), "MP2 audio codec is missing");
  QVERIFY2(audioIds.contains(QStringLiteral("copy")), "MP2 copy option is missing");
  QVERIFY2(readProperty(m_convertPage, "pixFmtOptions").toList().isEmpty(),
           "audio-only MP2 must not offer video pixel formats");

  const QVariantMap audioCap = readProperty(m_convertPage, "audioCap").toMap();
  QCOMPARE(audioCap.value(QStringLiteral("supportsBitrate")).toBool(), true);
  QCOMPARE(audioCap.value(QStringLiteral("maxBitrate")).toInt(), 384);
  {
    const QVariantList args = currentArgs();
    QCOMPARE(argValue(args, QStringLiteral("-c:a")), QStringLiteral("mp2"));
    QVERIFY(args.contains(QStringLiteral("-vn")));
    QCOMPARE(argValue(args, QStringLiteral("-b:a")), QStringLiteral("192k"));
  }

  // The custom bitrate editor must clamp itself to 384 kbps for MP2, and the
  // service must clamp even when a caller bypasses the validator.
  const QVariantList bitrateOptions = readProperty(m_convertPage, "audioBitrateOptions").toList();
  QObject *bitrateCombo = nullptr;
  for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
    if (!QString::fromLatin1(candidate->metaObject()->className())
             .contains(QStringLiteral("AppComboBox"), Qt::CaseInsensitive))
      continue;
    if (candidate->property("model").toList() == bitrateOptions) {
      bitrateCombo = candidate;
      break;
    }
  }
  QVERIFY2(bitrateCombo, "audio bitrate selector not found");
  QVERIFY(bitrateCombo->setProperty("currentIndex", bitrateOptions.size() - 1));
  QTest::qWait(150);

  QQuickItem *customBitrate = nullptr;
  {
    auto *rootItem = qobject_cast<QQuickItem *>(m_convertPage);
    QList<QQuickItem *> items;
    collectVisualItems(rootItem, &items);
    for (QQuickItem *item : items) {
      if (!QString::fromLatin1(item->metaObject()->className())
               .contains(QStringLiteral("AppTextField"), Qt::CaseInsensitive))
        continue;
      if (item->property("placeholderText").toString().contains(QStringLiteral("384"))) {
        customBitrate = item;
        break;
      }
    }
  }
  QVERIFY2(customBitrate, "MP2 custom bitrate field does not advertise the 384 kbps cap");
  customBitrate->setProperty("text", QStringLiteral("1536"));
  QVERIFY(invokeQmlFunction(m_convertPage, "updateOutputSuggestion"));
  {
    const QVariantList args = currentArgs();
    QCOMPARE(argValue(args, QStringLiteral("-b:a")), QStringLiteral("384k"));
  }
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("mp2-ui-01-output"));
  QVERIFY2(checkpoint(QStringLiteral("MP2 output UI")), "QML warnings for the MP2 output UI");

  // HLS defaults are wired through the new segment controls.
  QVERIFY2(selectContainer(QStringLiteral("m3u8")), "selectContainer(m3u8) failed");
  QTest::qWait(200);
  QVERIFY(invokeQmlFunction(m_convertPage, "updateOutputSuggestion"));
  {
    const QVariantList args = currentArgs();
    QCOMPARE(argValue(args, QStringLiteral("-f")), QStringLiteral("hls"));
    QCOMPARE(argValue(args, QStringLiteral("-hls_time")), QStringLiteral("2"));
    QCOMPARE(argValue(args, QStringLiteral("-hls_list_size")), QStringLiteral("0"));
    QVERIFY(argValue(args, QStringLiteral("-hls_segment_filename")).endsWith(QStringLiteral("_%03d.ts")));
    QVERIFY(args.contains(QStringLiteral("-force_key_frames")));
    QVERIFY(!args.contains(QStringLiteral("-hls_segment_type")));
  }
  QVERIFY2(checkpoint(QStringLiteral("HLS defaults UI")), "QML warnings for the HLS segment controls");

  // Do not strand later ConvertPage tests in the audio-only container.
  QVERIFY(selectContainer(QStringLiteral("mp4")));
  QTest::qWait(150);
  QVERIFY(invokeQmlFunction(m_convertPage, "updateOutputSuggestion"));
  {
    const QVariantList args = currentArgs();
    QVERIFY2(args.contains(QStringLiteral("-b:v")), "default rate mode must use a target bitrate");
    QVERIFY2(!args.contains(QStringLiteral("-crf")), "default rate mode must not use CRF");
  }
}

void TestQmlSmoke::picturesPage_loadsImageFixture() {
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_image.png"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));

  QVERIFY(m_window->setProperty("currentTab", 2));
  QTest::qWait(500);
  QVERIFY2(invokeQmlFunction(m_picturesPage, "requestLoadInputFile", fixture),
           "PicturesPage.requestLoadInputFile is not invokable");

  QTRY_VERIFY_WITH_TIMEOUT(readProperty(&m_imageService, "sourceWidth").toInt() > 0, 15000);
  QCOMPARE(readProperty(m_picturesPage, "inputPath").toString(), fixture);
  QVERIFY2(readProperty(&m_imageService, "lastSuccess").toBool(),
           qPrintable("ImageService reported failure: " + readProperty(&m_imageService, "lastMessage").toString()));
  QVERIFY2(readProperty(m_picturesPage, "outputPath").toString().size() > 0,
           "PicturesPage did not suggest an output path");
  QCOMPARE(readProperty(&m_imageService, "isAnimated").toBool(), false);

  QTest::qWait(700);
  grabScreenshot(QStringLiteral("smoke-03-pictures-image-loaded"));
  QVERIFY2(checkpoint(QStringLiteral("PicturesPage image load")),
           "QML warnings/errors after loading the image fixture");
}

// >144 MP sources switch to conversion-only mode: edit tabs are disabled,
// stale edit values are scrubbed from buildOptions(), and the page returns to
// the format/size tab. The editable budget is overridden so the normal fixture
// triggers the mode without allocating a real 144 MP bitmap.
void TestQmlSmoke::picturesPage_largeImageConversionOnly() {
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_image.png"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));

  qputenv("FFCHAN_MAX_EDITABLE_PIXELS", "1000");
  auto envGuard = qScopeGuard([] { qunsetenv("FFCHAN_MAX_EDITABLE_PIXELS"); });

  QVERIFY(m_window->setProperty("currentTab", 2));
  QTest::qWait(300);
  QVERIFY2(invokeQmlFunction(m_picturesPage, "requestLoadInputFile", fixture),
           "PicturesPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(&m_imageService, "largeSource").toBool(), 15000);
  QCOMPARE(readProperty(m_picturesPage, "largeImageMode").toBool(), true);
  QCOMPARE(readProperty(m_picturesPage, "inspectorTab").toInt(), 0);
  QVERIFY(!readProperty(&m_imageService, "loadWarning").toString().isEmpty());

  // Unsupported edits (crop/matting/filters/color/free-angle) stay stripped,
  // while ±90°/180° rotation and flip are preserved and swap output dimensions.
  QVERIFY(m_picturesPage->setProperty("cropEnabled", true));
  QVERIFY(m_picturesPage->setProperty("rotateDeg", 45.0));
  QVERIFY(m_picturesPage->setProperty("mattingMode", "ppt"));
  QVERIFY(m_picturesPage->setProperty("filterPreset", "invert"));
  QVERIFY(m_picturesPage->setProperty("brightness", 50));
  QVariant opts;
  QVERIFY2(QMetaObject::invokeMethod(m_picturesPage, "buildOptions", Q_RETURN_ARG(QVariant, opts)),
           "PicturesPage.buildOptions is not invokable");
  const QVariantMap freeCleared = opts.toMap();
  QCOMPARE(freeCleared.value(QStringLiteral("cropEnabled")).toBool(), false);
  QCOMPARE(freeCleared.value(QStringLiteral("rotateDeg")).toDouble(), 0.0);
  QCOMPARE(freeCleared.value(QStringLiteral("mattingMode")).toString(), QStringLiteral("none"));
  QCOMPARE(freeCleared.value(QStringLiteral("filterPreset")).toString(), QStringLiteral("none"));
  QCOMPARE(freeCleared.value(QStringLiteral("brightness")).toInt(), 0);
  QCOMPARE(freeCleared.value(QStringLiteral("exportAnimated")).toBool(), false);

  QVERIFY(m_picturesPage->setProperty("userScaleX", 0.5));
  QVERIFY(m_picturesPage->setProperty("userScaleY", 0.5));
  QVERIFY(m_picturesPage->setProperty("userEditedExportSize", true));
  QVERIFY(m_picturesPage->setProperty("rotateDeg", 90.0));
  QVERIFY(m_picturesPage->setProperty("flipH", true));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_picturesPage, "stageImgW").toInt() == 480
                               && readProperty(m_picturesPage, "stageImgH").toInt() == 640,
                           3000);
  QVERIFY2(QMetaObject::invokeMethod(m_picturesPage, "buildOptions", Q_RETURN_ARG(QVariant, opts)),
           "PicturesPage.buildOptions is not invokable");
  const QVariantMap options = opts.toMap();
  QCOMPARE(options.value(QStringLiteral("rotateDeg")).toDouble(), 90.0);
  QCOMPARE(options.value(QStringLiteral("flipH")).toBool(), true);
  QCOMPARE(options.value(QStringLiteral("width")).toInt(), 240);
  QCOMPARE(options.value(QStringLiteral("height")).toInt(), 320);

  QTest::qWait(400);
  grabScreenshot(QStringLiteral("smoke-04-pictures-large-mode"));
  QVERIFY2(checkpoint(QStringLiteral("PicturesPage large conversion-only mode")),
           "QML warnings/errors in large conversion-only mode");

  QVERIFY(m_picturesPage->setProperty("rotateDeg", 0.0));
  QVERIFY(m_picturesPage->setProperty("flipH", false));
  QVERIFY(m_picturesPage->setProperty("userEditedExportSize", false));
  QVERIFY(m_picturesPage->setProperty("userScaleX", 1.0));
  QVERIFY(m_picturesPage->setProperty("userScaleY", 1.0));

  // Restore normal editing for the following tests.
  qunsetenv("FFCHAN_MAX_EDITABLE_PIXELS");
  envGuard.dismiss();
  QVERIFY2(invokeQmlFunction(m_picturesPage, "loadInputFile", fixture),
           "PicturesPage.loadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(!readProperty(&m_imageService, "largeSource").toBool(), 15000);
  QCOMPARE(readProperty(m_picturesPage, "largeImageMode").toBool(), false);
}

// "Off" must really mean off: with no matting mode selected the region box and
// its overlay stay out of the preview, and selecting a mode brings them back.
void TestQmlSmoke::picturesPage_mattingOffIgnoresRegionBox() {
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_image.png"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));
  QVERIFY(m_window->setProperty("currentTab", 2));
  QTest::qWait(350);
  QVERIFY2(invokeQmlFunction(m_picturesPage, "requestLoadInputFile", fixture),
           "PicturesPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(&m_imageService, "sourceWidth").toInt() > 0, 15000);

  QVERIFY(m_picturesPage->setProperty("hasUnsavedChanges", false));
  QVERIFY(m_picturesPage->setProperty("inspectorTab", 2));
  QVERIFY(m_picturesPage->setProperty("mattingMode", "none"));
  QVERIFY(m_picturesPage->setProperty("useRegionBox", true));
  QTest::qWait(400);

  QObject *overlay = m_picturesPage->findChild<QObject *>(QStringLiteral("mattingRegionOverlay"));
  QVERIFY2(overlay, "mattingRegionOverlay objectName not found");
  QCOMPARE(overlay->property("visible").toBool(), false);

  // Every control below the mode row is greyed out while matting is off.
  QObject *controls = m_picturesPage->findChild<QObject *>(QStringLiteral("mattingControls"));
  QVERIFY2(controls, "mattingControls objectName not found");
  QCOMPARE(controls->property("enabled").toBool(), false);

  // Turning matting off must also put the brush away immediately (no stale ring).
  QVERIFY(m_picturesPage->setProperty("mattingMode", "ppt"));
  QTRY_COMPARE_WITH_TIMEOUT(controls->property("enabled").toBool(), true, 3000);
  QVERIFY(m_picturesPage->setProperty("canvasTool", "keepBrush"));
  QVERIFY(m_picturesPage->setProperty("strokeDrawing", true));
  QVERIFY(m_picturesPage->setProperty("activeStrokePoints", QVariantList{QVariantMap{{"x", 0.5}, {"y", 0.5}}}));
  QVERIFY(m_picturesPage->setProperty("mattingMode", "none"));
  QCOMPARE(readProperty(m_picturesPage, "canvasTool").toString(), QStringLiteral("none"));
  QCOMPARE(readProperty(m_picturesPage, "strokeDrawing").toBool(), false);
  QCOMPARE(readProperty(m_picturesPage, "activeStrokePoints").toList().size(), 0);
  QVERIFY(m_picturesPage->setProperty("mattingMode", "ppt"));
  QTRY_COMPARE_WITH_TIMEOUT(controls->property("enabled").toBool(), true, 3000);

  QTest::qWait(250);
  grabScreenshot(QStringLiteral("smoke-05-pictures-matting-off"));

  // Choosing a matting mode makes the box overlay appear again.
  QVERIFY(m_picturesPage->setProperty("mattingMode", "ppt"));
  QTRY_COMPARE_WITH_TIMEOUT(overlay->property("visible").toBool(), true, 3000);
  QTRY_COMPARE_WITH_TIMEOUT(controls->property("enabled").toBool(), true, 3000);
  QTest::qWait(250);
  grabScreenshot(QStringLiteral("smoke-05-pictures-matting-on"));

  // Restore the off state so later tests see a clean page.
  QVERIFY(m_picturesPage->setProperty("mattingMode", "none"));
  QCOMPARE(overlay->property("visible").toBool(), false);
  QCOMPARE(controls->property("enabled").toBool(), false);
  QVERIFY(m_picturesPage->setProperty("useRegionBox", false));
  QVERIFY(checkpoint("PicturesPage matting off"));
}

// Merged "Crop & Rotate" tab: crop frame editing keeps the source picture upright
// while the crop rectangle itself rotates by cropAngle, and switching to the
// result preview renders the tilted crop upright alongside whole-image rotation.
void TestQmlSmoke::picturesPage_cropAndRotateTab() {
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_image.png"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));
  QVERIFY(m_window->setProperty("currentTab", 2));
  QTest::qWait(350);
  QVERIFY2(invokeQmlFunction(m_picturesPage, "requestLoadInputFile", fixture),
           "PicturesPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(&m_imageService, "sourceWidth").toInt() > 0, 15000);

  QVERIFY(m_picturesPage->setProperty("inspectorTab", 1));
  QVERIFY(m_picturesPage->setProperty("cropEnabled", true));
  QVERIFY(m_picturesPage->setProperty("showCropFrame", true));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_picturesPage, "cropFrameEditing").toBool(), 3000);
  QTest::qWait(400);
  grabScreenshot(QStringLiteral("smoke-06-pictures-crop-rotate-frame"));

  // Rotating the crop angle tilts the crop selection box itself over the upright image.
  QVERIFY(m_picturesPage->setProperty("cropAngle", 15.0));
  QTest::qWait(400);
  QVERIFY(readProperty(m_picturesPage, "cropFrameEditing").toBool());
  QObject *cropBox = m_picturesPage->findChild<QObject *>(QStringLiteral("cropFrameBox"));
  QVERIFY2(cropBox, "cropFrameBox objectName not found");
  QCOMPARE(cropBox->property("rotation").toReal(), 15.0);
  grabScreenshot(QStringLiteral("smoke-06-pictures-crop-rotate-angle"));

  // "Preview result" leaves the editing view and renders the actual rotated cut.
  QVERIFY(m_picturesPage->setProperty("showCropFrame", false));
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_picturesPage, "cropFrameEditing").toBool(), false, 3000);
  QTRY_VERIFY_WITH_TIMEOUT(qAlpha(m_imageService.currentPreview(false).pixel(0, 0)) == 0, 3000);
  QTest::qWait(400);
  grabScreenshot(QStringLiteral("smoke-06-pictures-crop-rotate-result"));

  // Whole-image rotation:
  // 1) rotateScale=false + rotateCropOverflow=true (default) keeps 640x480
  // 2) rotateScale=false + rotateCropOverflow=false expands stageImgW/H
  // 3) rotateScale=true keeps 640x480
  QVERIFY(m_picturesPage->setProperty("cropEnabled", false));
  QVERIFY(m_picturesPage->setProperty("rotateScale", false));
  QVERIFY(m_picturesPage->setProperty("rotateCropOverflow", true));
  QVERIFY(m_picturesPage->setProperty("rotateDeg", 45.0));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_picturesPage, "stageImgW").toInt() == 640
                               && readProperty(m_picturesPage, "stageImgH").toInt() == 480,
                           3000);
  QVERIFY(m_picturesPage->setProperty("rotateCropOverflow", false));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_picturesPage, "stageImgW").toInt() > 640
                               && readProperty(m_picturesPage, "stageImgH").toInt() > 480,
                           3000);
  QVERIFY(m_picturesPage->setProperty("rotateScale", true));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_picturesPage, "stageImgW").toInt() == 640
                               && readProperty(m_picturesPage, "stageImgH").toInt() == 480,
                           3000);

  // Proportional output size: user's entered scale ratio stays intact across crop toggle and rotation.
  QVERIFY(m_picturesPage->setProperty("rotateDeg", 90.0));
  QVERIFY(m_picturesPage->setProperty("userScaleX", 0.5));
  QVERIFY(m_picturesPage->setProperty("userScaleY", 0.5));
  QVERIFY(m_picturesPage->setProperty("userEditedExportSize", true));
  QVERIFY(m_picturesPage->setProperty("cropW", 0.5));
  QVERIFY(m_picturesPage->setProperty("cropH", 0.5));
  QVERIFY(m_picturesPage->setProperty("cropEnabled", true));
  QTRY_VERIFY_WITH_TIMEOUT(qAbs(readProperty(m_picturesPage, "userScaleX").toReal() - 0.5) < 0.001, 3000);
  QVariant retOpts;
  QVERIFY(QMetaObject::invokeMethod(m_picturesPage, "buildOptions", Q_RETURN_ARG(QVariant, retOpts)));
  QCOMPARE(retOpts.toMap().value(QStringLiteral("width")).toInt(), 120);
  QCOMPARE(retOpts.toMap().value(QStringLiteral("height")).toInt(), 160);
  // Turning crop off preserves the user's 0.5x scale against the rotated 480x640 base -> 240x320.
  QVERIFY(m_picturesPage->setProperty("cropEnabled", false));
  QTRY_VERIFY_WITH_TIMEOUT(qAbs(readProperty(m_picturesPage, "userScaleX").toReal() - 0.5) < 0.001, 3000);
  QVERIFY(QMetaObject::invokeMethod(m_picturesPage, "buildOptions", Q_RETURN_ARG(QVariant, retOpts)));
  QCOMPARE(retOpts.toMap().value(QStringLiteral("width")).toInt(), 240);
  QCOMPARE(retOpts.toMap().value(QStringLiteral("height")).toInt(), 320);

  // Restore a clean state for the remaining tests.
  QVERIFY(m_picturesPage->setProperty("cropEnabled", false));
  QVERIFY(m_picturesPage->setProperty("cropW", 1.0));
  QVERIFY(m_picturesPage->setProperty("cropH", 1.0));
  QVERIFY(m_picturesPage->setProperty("showCropFrame", true));
  QVERIFY(m_picturesPage->setProperty("cropAngle", 0.0));
  QVERIFY(m_picturesPage->setProperty("rotateDeg", 0.0));
  QVERIFY(m_picturesPage->setProperty("rotateScale", false));
  QVERIFY(m_picturesPage->setProperty("rotateCropOverflow", true));
  QVERIFY(m_picturesPage->setProperty("rotateAlgo", QStringLiteral("supersample")));
  QVERIFY(m_picturesPage->setProperty("userEditedExportSize", false));
  QVERIFY(m_picturesPage->setProperty("userScaleX", 1.0));
  QVERIFY(m_picturesPage->setProperty("userScaleY", 1.0));
  QVERIFY(checkpoint("PicturesPage crop & rotate tab"));
}

void TestQmlSmoke::documentsPage_loadsMarkdownFixture() {

  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample.md"));
  QVERIFY2(QFileInfo::exists(fixture), qPrintable("missing fixture " + fixture));

  QVERIFY(m_window->setProperty("currentTab", 4));
  QTest::qWait(500);
  QVERIFY2(invokeQmlFunction(m_documentsPage, "loadInputFile", fixture),
           "DocumentsPage.loadInputFile is not invokable");

  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_documentsPage, "inputPath").toString() == fixture, 10000);
  QCOMPARE(readProperty(m_documentsPage, "inputPath").toString(), fixture);
  QVERIFY2(readProperty(m_documentsPage, "outputPath").toString().size() > 0,
           "DocumentsPage did not suggest an output path");
  QVERIFY2(readProperty(m_documentsPage, "targetFormats").toList().size() > 0, "DocumentsPage targetFormats is empty");
  QTRY_VERIFY_WITH_TIMEOUT(
      readProperty(m_documentsPage, "previewText").toString().contains(QStringLiteral("FFChan Test Document")), 10000);

  QTest::qWait(400);
  grabScreenshot(QStringLiteral("smoke-04-documents-loaded"));
  QVERIFY2(checkpoint(QStringLiteral("DocumentsPage markdown load")),
           "QML warnings/errors after loading the markdown fixture");
}

void TestQmlSmoke::routeDroppedCodeFile_opensCodeShotPage() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const auto writeFile = [&dir](const QString &name, const QByteArray &contents) {
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
      return QString();
    file.write(contents);
    file.close();
    return path;
  };

  // A plain code file used to fall through to the media page and fail to load.
  const QString pyPath = writeFile(QStringLiteral("hello.py"), "def hello():\n    return 42\n");
  QVERIFY(!pyPath.isEmpty());
  m_codeShotPage->setProperty("openedFileName", QString());
  QVERIFY(m_window->setProperty("currentTab", 0));
  QVERIFY2(invokeQmlFunction(m_window, "routeDroppedFile", pyPath), "MainWindow.routeDroppedFile is not invokable");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_window, "currentTab").toInt(), 3, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_codeShotPage, "openedFileName").toString(), QStringLiteral("hello.py"),
                            5000);

  // Markdown is both an office document and a code file: the code shot page wins.
  const QString mdPath = writeFile(QStringLiteral("notes.md"), "# Title\n\nbody\n");
  QVERIFY(!mdPath.isEmpty());
  m_codeShotPage->setProperty("openedFileName", QString());
  QVERIFY(m_window->setProperty("currentTab", 0));
  QVERIFY2(invokeQmlFunction(m_window, "routeDroppedFile", mdPath), "routeDroppedFile failed for .md");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_window, "currentTab").toInt(), 3, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_codeShotPage, "openedFileName").toString(), QStringLiteral("notes.md"),
                            5000);

  // On the documents page the same dual-purpose file must stay a document.
  const QString mdDocPath = writeFile(QStringLiteral("notes-doc.md"), "# Doc\n\nbody\n");
  QVERIFY(!mdDocPath.isEmpty());
  m_codeShotPage->setProperty("openedFileName", QString());
  m_documentsPage->setProperty("inputPath", QString());
  QVERIFY(m_window->setProperty("currentTab", 4));
  QVERIFY2(invokeQmlFunction(m_window, "routeDroppedFile", mdDocPath),
           "routeDroppedFile failed for .md on the documents page");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_window, "currentTab").toInt(), 4, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_documentsPage, "inputPath").toString(), mdDocPath, 5000);

  // A document-only file still routes to the documents page.
  const QString csvPath = writeFile(QStringLiteral("table.csv"), "a,b\n1,2\n");
  QVERIFY(!csvPath.isEmpty());
  m_documentsPage->setProperty("inputPath", QString());
  QVERIFY(m_window->setProperty("currentTab", 0));
  QVERIFY2(invokeQmlFunction(m_window, "routeDroppedFile", csvPath), "routeDroppedFile failed for .csv");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_window, "currentTab").toInt(), 4, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_documentsPage, "inputPath").toString(), csvPath, 5000);

  QVERIFY2(checkpoint(QStringLiteral("drag-and-drop code/file routing")),
           "QML warnings/errors after dropping code and document files");
}

// An unrecognized extension must not be routed to the media page: that path used
// to ask to clear media parameters (even from the pictures page) and jump pages.
// It now stays put and shows a transient "unsupported file type" hint.
void TestQmlSmoke::routeDroppedUnknownFile_isIgnored() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString junkPath = dir.filePath(QStringLiteral("junk.xyz"));
  {
    QFile file(junkPath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("not a media, image, code or document file\n");
  }

  const QString mediaPath = readProperty(m_convertPage, "inputPath").toString();
  const QString picturesPath = readProperty(m_picturesPage, "inputPath").toString();
  QVERIFY(m_window->setProperty("currentTab", 2));
  QTest::qWait(150);
  QVERIFY2(invokeQmlFunction(m_window, "routeDroppedFile", junkPath),
           "routeDroppedFile is not invokable");
  QTest::qWait(250);

  QCOMPARE(readProperty(m_window, "currentTab").toInt(), 2);
  QCOMPARE(readProperty(m_convertPage, "inputPath").toString(), mediaPath);
  QCOMPARE(readProperty(m_picturesPage, "inputPath").toString(), picturesPath);

  QObject *toast = m_window->findChild<QObject *>(QStringLiteral("dropRejectToast"));
  QVERIFY2(toast, "MainWindow has no dropRejectToast");
  QTRY_VERIFY_WITH_TIMEOUT(!toast->property("message").toString().isEmpty(), 2000);
  QVERIFY2(checkpoint(QStringLiteral("drag-and-drop unknown file")),
           "QML warnings/errors after dropping an unknown extension");
}

void TestQmlSmoke::themeAndLanguage_switchWithoutQmlErrors() {
  QVERIFY(m_window->setProperty("currentTab", 5));
  QTest::qWait(500);

  for (const QString &mode : {QStringLiteral("dark"), QStringLiteral("light"), QStringLiteral("auto")}) {
    m_settingsBridge.set(QStringLiteral("theme/mode"), mode);
    QTRY_COMPARE_WITH_TIMEOUT(readProperty(&m_themeManager, "mode").toString(), mode, 3000);
    QTest::qWait(350);
    QVERIFY2(checkpoint(QStringLiteral("theme mode %1").arg(mode)),
             qPrintable(QStringLiteral("QML defects after switching theme to %1").arg(mode)));
    if (mode == QStringLiteral("dark")) {
      grabScreenshot(QStringLiteral("smoke-05-settings-dark"));
    }
  }

  m_settingsBridge.set(QStringLiteral("theme/color"), QStringLiteral("#5c6bc0"));
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(&m_themeManager, "color").toString(), QStringLiteral("#5c6bc0"), 3000);

  for (const QString &locale : {QStringLiteral("zh_CN"), QStringLiteral("en")}) {
    m_settingsBridge.set(QStringLiteral("language"), locale);
    QTRY_COMPARE_WITH_TIMEOUT(readProperty(&m_translator, "locale").toString(), locale, 3000);
    QTest::qWait(350);
    // Option labels captured at creation time must follow the language switch.
    QObject *subtitleMode =
        m_convertPage ? m_convertPage->findChild<QObject *>(QStringLiteral("subtitleModeBox")) : nullptr;
    QVERIFY2(subtitleMode, "subtitleModeBox objectName not found");
    QStringList modeLabels;
    for (const QVariant &entry : subtitleMode->property("model").toList())
      modeLabels << entry.toMap().value(QStringLiteral("label")).toString();
    // Codec option labels are C++ data rebuilt on locale changes; the "stream
    // copy" entry is the one with translated words.
    QString copyLabel;
    for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
      if (!QString::fromLatin1(candidate->metaObject()->className())
               .contains(QStringLiteral("AppComboBox"), Qt::CaseInsensitive))
        continue;
      for (const QVariant &entry : candidate->property("model").toList()) {
        const QVariantMap option = entry.toMap();
        if (option.value(QStringLiteral("id")).toString() == QStringLiteral("copy")) {
          copyLabel = option.value(QStringLiteral("label")).toString();
          break;
        }
      }
      if (!copyLabel.isEmpty())
        break;
    }
    QVERIFY2(copyLabel.startsWith(m_translator.tr(QStringLiteral("convert.codec.copy"))),
             qPrintable(QStringLiteral("codec copy label did not follow locale %1: %2").arg(locale, copyLabel)));

    const QString expectedBurn = locale == QStringLiteral("en") ? QStringLiteral("Burn-in") : QStringLiteral("烧录");
    bool burnLabelFound = false;
    for (const QString &label : modeLabels) {
      if (label.contains(expectedBurn)) {
        burnLabelFound = true;
        break;
      }
    }
    QVERIFY2(burnLabelFound, qPrintable(QStringLiteral("subtitle mode labels did not refresh for %1: %2")
                                            .arg(locale, modeLabels.join(QStringLiteral(", ")))));
    QVERIFY2(checkpoint(QStringLiteral("locale %1").arg(locale)),
             qPrintable(QStringLiteral("QML defects after switching language to %1").arg(locale)));
  }
  QVERIFY2(!grabScreenshot(QStringLiteral("smoke-06-settings-after-switch")).isEmpty(),
           "settings screenshot could not be captured");
}

void TestQmlSmoke::settingsPage_showsQueueConcurrency() {
  QVERIFY(m_window->setProperty("currentTab", 5));
  QTest::qWait(500);

  // Default concurrency is 2 and it is the value the queue manager uses.
  QCOMPARE(readProperty(&m_taskQueue, "maxConcurrency").toInt(), 2);
  QCOMPARE(m_settingsBridge.get(QStringLiteral("queue/concurrency"), QStringLiteral("2")), QStringLiteral("2"));

  QObject *settingsPage = findPage(QStringLiteral("SettingsPage"), QStringLiteral("currentFFmpegPath"));
  QVERIFY2(settingsPage, "SettingsPage root object not found in QML tree");

  // Locate the 1..8 concurrency selector and confirm it reflects the saved value.
  QObject *concurrencyCombo = nullptr;
  for (QObject *candidate : settingsPage->findChildren<QObject *>()) {
    if (!QString::fromLatin1(candidate->metaObject()->className())
             .contains(QStringLiteral("AppComboBox"), Qt::CaseInsensitive))
      continue;
    const QVariantList model = candidate->property("model").toList();
    if (model.size() != 8)
      continue;
    bool numeric = true;
    for (int i = 0; i < model.size(); ++i) {
      if (model.at(i).toString() != QString::number(i + 1)) {
        numeric = false;
        break;
      }
    }
    if (numeric) {
      concurrencyCombo = candidate;
      break;
    }
  }
  QVERIFY2(concurrencyCombo, "queue concurrency selector not found in settings page");
  QCOMPARE(concurrencyCombo->property("currentIndex").toInt(), 1); // "2"

  // Scroll the queue section into view for the screenshot.
  QQuickItem *flickable = nullptr;
  for (QObject *child : settingsPage->findChildren<QObject *>()) {
    auto *item = qobject_cast<QQuickItem *>(child);
    if (item && QString::fromLatin1(item->metaObject()->className()).contains(QStringLiteral("Flickable"))) {
      flickable = item;
      break;
    }
  }
  QVERIFY2(flickable, "settings page flickable not found");
  const double contentHeight = flickable->property("contentHeight").toDouble();
  const double viewHeight = flickable->height();
  flickable->setProperty("contentY", qMax(0.0, contentHeight - viewHeight));
  QTest::qWait(350);
  grabScreenshot(QStringLiteral("smoke-11-settings-queue-concurrency"));
  QVERIFY2(checkpoint(QStringLiteral("settings queue concurrency")),
           "QML warnings/errors on the settings queue section");
  flickable->setProperty("contentY", 0.0);
}

void TestQmlSmoke::queueFlyout_opens() {
  QVERIFY2(m_queueFlyout, "QueueFlyout object not found");

  // Long file names must keep the full extension visible when the stem is
  // middle-elided (".wav", not "...av").
  const auto titleParts = [this](const QString &title) -> QVariantMap {
    QVariant parts;
    if (!QMetaObject::invokeMethod(m_queueFlyout, "titleParts", Qt::DirectConnection, Q_RETURN_ARG(QVariant, parts),
                                   Q_ARG(QVariant, QVariant(title)))) {
      return {};
    }
    return parts.toMap();
  };
  const QVariantMap wave = titleParts(QStringLiteral("oj都干了哪些坏东西.wav → MP4"));
  QCOMPARE(wave.value(QStringLiteral("stem")).toString(), QStringLiteral("oj都干了哪些坏东西"));
  QCOMPARE(wave.value(QStringLiteral("ext")).toString(), QStringLiteral(".wav"));
  QCOMPARE(wave.value(QStringLiteral("tail")).toString(), QStringLiteral(" → MP4"));
  const QVariantMap frames = titleParts(QStringLiteral("clip · 提取帧"));
  QCOMPARE(frames.value(QStringLiteral("stem")).toString(), QStringLiteral("clip"));
  QCOMPARE(frames.value(QStringLiteral("ext")).toString(), QString());
  QCOMPARE(frames.value(QStringLiteral("tail")).toString(), QStringLiteral(" · 提取帧"));

  // Queue one real (fast) job with a long .wav name as visual evidence.
  const QString longWav = m_workDir.filePath(QStringLiteral("oj都干了哪些坏东西啊这到底是怎么回事呢我的天哪.wav"));
  QVERIFY(QFile::copy(FFChanTest::fixturePath(QStringLiteral("sample_audio.wav")), longWav));
  QVariantMap opts;
  opts["inputPath"] = longWav;
  opts["outputPath"] = m_workDir.filePath(QStringLiteral("oj-queue-demo.mp3"));
  opts["container"] = QStringLiteral("mp3");
  opts["videoCodec"] = QStringLiteral("none");
  opts["audioCodec"] = QStringLiteral("libmp3lame");
  opts["audioBitrateKbps"] = 128;
  const QStringList queueArgs = m_ffmpegService.buildTranscodeArgs(opts);
  QVERIFY(!queueArgs.isEmpty());
  QVERIFY(QMetaObject::invokeMethod(
      &m_taskQueue, "enqueueFFmpegTask", Qt::DirectConnection,
      Q_ARG(QString, QFileInfo(longWav).fileName() + QStringLiteral(" → MP3")), Q_ARG(QString, longWav),
      Q_ARG(QString, opts.value(QStringLiteral("outputPath")).toString()), Q_ARG(QStringList, queueArgs),
      Q_ARG(double, 3.0), Q_ARG(QString, QStringLiteral("normal"))));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(&m_taskQueue, "activeCount").toInt() == 0, 30000);

  QVERIFY2(invokeQmlFunction(m_queueFlyout, "open"), "QueueFlyout.open() is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_queueFlyout, "opened").toBool(), 3000);
  QTest::qWait(400);
  grabScreenshot(QStringLiteral("smoke-07-queue-flyout-open"));
  QVERIFY2(checkpoint(QStringLiteral("opening the queue flyout")),
           "QML warnings/errors while opening the queue flyout");
  QVERIFY(invokeQmlFunction(m_queueFlyout, "close"));
  QTRY_VERIFY_WITH_TIMEOUT(!readProperty(m_queueFlyout, "opened").toBool(), 3000);
  QVERIFY2(checkpoint(QStringLiteral("closing the queue flyout")),
           "QML warnings/errors while closing the queue flyout");
}

void TestQmlSmoke::documentsPage_rightPanelClicksAndHitTest() {
  QVERIFY(m_window->setProperty("currentTab", 4));
  QTest::qWait(900);

  const QVariantList formats = readProperty(m_documentsPage, "targetFormats").toList();
  QVERIFY2(formats.size() >= 3, "DocumentsPage targetFormats is empty");

  int pngIndex = -1;
  for (int i = 0; i < formats.size(); ++i) {
    if (formats.at(i).toString().compare(QStringLiteral("png"), Qt::CaseInsensitive) == 0) {
      pngIndex = i;
      break;
    }
  }
  QVERIFY2(pngIndex >= 0, "PNG target format is not offered");

  QQuickItem *pngButton =
      findItemWithProperty(m_documentsPage, QStringLiteral("PillButton"), "text", QStringLiteral("PNG"));
  if (!pngButton) {
    QStringList candidates;
    for (QObject *candidate : m_documentsPage->findChildren<QObject *>()) {
      const QString className = QString::fromLatin1(candidate->metaObject()->className());
      if (className.contains(QStringLiteral("PillButton"), Qt::CaseInsensitive)) {
        candidates << QStringLiteral("%1 text=%2 visible=%3")
                          .arg(className, candidate->property("text").toString(),
                               candidate->property("visible").toBool() ? QStringLiteral("1") : QStringLiteral("0"));
      }
    }
    qInfo().noquote() << "DocumentsPage PillButtons:" << candidates.join(QStringLiteral(" | "));
  }
  QVERIFY2(pngButton, "could not locate the PNG PillButton");
  const QPointF pngPoint = itemCenterInWindow(pngButton);
  const QStringList buttonChain = hitChainAt(pngPoint);
  qInfo().noquote() << "DocumentsPage target-format hit chain at" << pngPoint << ":"
                    << buttonChain.join(QStringLiteral(" > "));

  // childAt() reports the topmost *visual* item, which is the full-window
  // DropArea. Only a real press tells us which item grabs the mouse and can
  // therefore reveal an input-blocking overlay.
  QTest::mousePress(m_window, Qt::LeftButton, Qt::NoModifier, pngPoint.toPoint());
  QQuickItem *grabber = m_window->mouseGrabberItem();
  const QString grabberClass =
      grabber ? QString::fromLatin1(grabber->metaObject()->className()) : QStringLiteral("<none>");
  qInfo().noquote() << "DocumentsPage target-format press grabber:" << grabberClass;
  QTest::mouseRelease(m_window, Qt::LeftButton, Qt::NoModifier, pngPoint.toPoint());
  QTest::qWait(500);
  QVERIFY2(grabber, qPrintable(QStringLiteral("no mouse grabber for the target-format "
                                              "button; hit chain: ") +
                               buttonChain.join(QStringLiteral(" > "))));
  QVERIFY2(!grabberClass.contains(QStringLiteral("DropArea")),
           qPrintable(QStringLiteral("global DropArea grabbed the click instead "
                                     "of the target-format button; hit chain: ") +
                      buttonChain.join(QStringLiteral(" > "))));
  QVERIFY2(grabberClass.contains(QStringLiteral("MouseArea")),
           qPrintable(QStringLiteral("unexpected mouse grabber for the "
                                     "target-format button: ") +
                      grabberClass));

  const int previousIndex = readProperty(m_documentsPage, "targetIndex").toInt();
  QCOMPARE(readProperty(m_documentsPage, "targetIndex").toInt(), pngIndex);
  QVERIFY2(readProperty(m_documentsPage, "outputPath").toString().endsWith(QStringLiteral(".png"), Qt::CaseInsensitive),
           qPrintable(QStringLiteral("output suggestion did not follow the PNG "
                                     "target: ") +
                      readProperty(m_documentsPage, "outputPath").toString()));

  QQuickItem *outputField = bottomMostTextField(m_documentsPage);
  QVERIFY2(outputField, "could not locate the DocumentsPage output path field");
  const QPointF fieldPoint = itemCenterInWindow(outputField);
  const QStringList fieldChain = hitChainAt(fieldPoint);
  qInfo().noquote() << "DocumentsPage output-field hit chain at" << fieldPoint << ":"
                    << fieldChain.join(QStringLiteral(" > "));

  QTest::mousePress(m_window, Qt::LeftButton, Qt::NoModifier, fieldPoint.toPoint());
  QQuickItem *fieldGrabber = m_window->mouseGrabberItem();
  const QString fieldGrabberClass =
      fieldGrabber ? QString::fromLatin1(fieldGrabber->metaObject()->className()) : QStringLiteral("<none>");
  qInfo().noquote() << "DocumentsPage output-field press grabber:" << fieldGrabberClass;
  QTest::mouseRelease(m_window, Qt::LeftButton, Qt::NoModifier, fieldPoint.toPoint());
  QTest::qWait(250);
  QVERIFY2(fieldGrabber, qPrintable(QStringLiteral("no mouse grabber for the output path "
                                                   "field; hit chain: ") +
                                    fieldChain.join(QStringLiteral(" > "))));
  QVERIFY2(fieldGrabberClass.contains(QStringLiteral("TextInput")) ||
               fieldGrabberClass.contains(QStringLiteral("TextField")) ||
               fieldGrabberClass.contains(QStringLiteral("TextEdit")),
           qPrintable(QStringLiteral("unexpected mouse grabber for the output "
                                     "path field: ") +
                      fieldGrabberClass));
  QTest::keyClick(m_window, Qt::Key_A, Qt::ControlModifier);
  for (const QChar ch : QStringLiteral("_ui_probe")) {
    QTest::keyClick(m_window, ch.toLatin1());
  }
  QTest::qWait(400);
  QVariant extRet;
  QVERIFY(QMetaObject::invokeMethod(m_documentsPage, "currentTargetExt", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, extRet)));
  QCOMPARE(readProperty(m_documentsPage, "outputPath").toString(), QStringLiteral("_ui_probe.") + extRet.toString());

  grabScreenshot(QStringLiteral("smoke-08-documents-right-panel-clicks"));
  QVERIFY2(checkpoint(QStringLiteral("DocumentsPage right-panel mouse hits")),
           "QML warnings/errors while clicking the DocumentsPage right panel");

  m_documentsPage->setProperty("targetIndex", previousIndex);
  QVERIFY(invokeQmlFunction(m_documentsPage, "updateOutputSuggestion"));
}

void TestQmlSmoke::extremeParameters_doNotCrash() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(800);

  // Empty output path: argument construction must bail out without producing
  // a bogus command line.
  m_convertPage->setProperty("outputPath", QString());
  QVariant args;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "currentArgs", Qt::DirectConnection, Q_RETURN_ARG(QVariant, args)));
  QVERIFY2(args.toList().isEmpty(), "empty outputPath should not produce ffmpeg arguments");

  // Extreme trim range.
  m_convertPage->setProperty("startSec", -3600.0);
  m_convertPage->setProperty("endSec", 1.0e12);
  QVariant duration;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "effectiveDuration", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, duration)));
  QVERIFY(duration.toDouble() > 0.0);
  m_convertPage->setProperty("startSec", 0.0);
  m_convertPage->setProperty("endSec", 0.0);

  // Custom resolution extremes (0 / negative / absurdly large).
  if (QObject *resCombo = findComboByLabel(m_convertPage, m_translator.tr(QStringLiteral("convert.res.custom")))) {
    const int last = resCombo->property("model").toList().size() - 1;
    QVERIFY(last >= 0);
    resCombo->setProperty("currentIndex", last);
    const QString widthLabel = m_translator.tr(QStringLiteral("convert.placeholderWidth"));
    const QString heightLabel = m_translator.tr(QStringLiteral("convert.placeholderHeight"));
    const auto fields = m_convertPage->findChildren<QObject *>();
    for (QObject *candidate : fields) {
      if (!QString::fromLatin1(candidate->metaObject()->className()).contains(QStringLiteral("AppTextField")))
        continue;
      const QString placeholder = candidate->property("placeholderText").toString();
      if (placeholder == widthLabel)
        candidate->setProperty("text", QStringLiteral("-999"));
      else if (placeholder == heightLabel)
        candidate->setProperty("text", QStringLiteral("999999"));
    }
    QVariant size;
    QVERIFY(QMetaObject::invokeMethod(m_convertPage, "resolvedTargetSize", Qt::DirectConnection,
                                      Q_RETURN_ARG(QVariant, size)));
    QVERIFY(size.toMap().contains(QStringLiteral("w")));
    QVERIFY(QMetaObject::invokeMethod(m_convertPage, "updateOutputSuggestion", Qt::DirectConnection));
    QVERIFY(
        QMetaObject::invokeMethod(m_convertPage, "currentArgs", Qt::DirectConnection, Q_RETURN_ARG(QVariant, args)));
    QVERIFY2(!args.toList().isEmpty(), "custom extreme size should still build arguments without crashing");
    resCombo->setProperty("currentIndex", 0);
  }

  // Invalid / absurd custom frame rate.
  const QString cropWLabel = m_translator.tr(QStringLiteral("convert.cropWidthPlaceholder"));
  const QString cropHLabel = m_translator.tr(QStringLiteral("convert.cropHeightPlaceholder"));
  if (QObject *fpsCombo = findComboByLabel(m_convertPage, m_translator.tr(QStringLiteral("convert.fps.custom")))) {
    const int last = fpsCombo->property("model").toList().size() - 1;
    QVERIFY(last >= 0);
    fpsCombo->setProperty("currentIndex", last);
    for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
      if (!QString::fromLatin1(candidate->metaObject()->className()).contains(QStringLiteral("AppTextField")))
        continue;
      if (candidate->property("placeholderText").toString() == QStringLiteral("23.976 / 29.97 / 60")) {
        for (const QString &bad : {QStringLiteral("abc"), QStringLiteral("-1e9"), QStringLiteral("1e12"), QString()}) {
          candidate->setProperty("text", bad);
          QVariant fps;
          QVERIFY(QMetaObject::invokeMethod(m_convertPage, "resolvedFps", Qt::DirectConnection,
                                            Q_RETURN_ARG(QVariant, fps)));
          QVERIFY(QMetaObject::invokeMethod(m_convertPage, "currentArgs", Qt::DirectConnection,
                                            Q_RETURN_ARG(QVariant, args)));
        }
        candidate->setProperty("text", QStringLiteral("29.97"));
      }
    }
    fpsCombo->setProperty("currentIndex", 0);
  }

  // Out-of-bounds crop values.
  for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
    if (!QString::fromLatin1(candidate->metaObject()->className()).contains(QStringLiteral("AppTextField")))
      continue;
    const QString placeholder = candidate->property("placeholderText").toString();
    if (placeholder == cropWLabel || placeholder == cropHLabel)
      candidate->setProperty("text", QStringLiteral("999999"));
    else if (placeholder == QStringLiteral("X") || placeholder == QStringLiteral("Y"))
      candidate->setProperty("text", QStringLiteral("-123"));
  }
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "currentArgs", Qt::DirectConnection, Q_RETURN_ARG(QVariant, args)));
  QVERIFY2(!args.toList().isEmpty(), "out-of-bounds crop should not crash argument construction");
  for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
    if (!QString::fromLatin1(candidate->metaObject()->className()).contains(QStringLiteral("AppTextField")))
      continue;
    const QString placeholder = candidate->property("placeholderText").toString();
    if (placeholder == cropWLabel || placeholder == cropHLabel || placeholder == QStringLiteral("X") ||
        placeholder == QStringLiteral("Y"))
      candidate->setProperty("text", QStringLiteral("0"));
  }

  // Every studio mode must tolerate rapid switching.
  for (int mode = 0; mode < 3; ++mode) {
    m_convertPage->setProperty("studioMode", mode);
    QTest::qWait(120);
    QVERIFY(QMetaObject::invokeMethod(m_convertPage, "updateOutputSuggestion", Qt::DirectConnection));
    QVERIFY(
        QMetaObject::invokeMethod(m_convertPage, "currentArgs", Qt::DirectConnection, Q_RETURN_ARG(QVariant, args)));
  }
  m_convertPage->setProperty("studioMode", 0);

  // Extreme crop / zoom values on the picture workbench.
  QVERIFY(m_window->setProperty("currentTab", 2));
  QTest::qWait(500);
  m_picturesPage->setProperty("cropEnabled", true);
  m_picturesPage->setProperty("cropX", -2.0);
  m_picturesPage->setProperty("cropY", 3.0);
  m_picturesPage->setProperty("cropW", 0.0);
  m_picturesPage->setProperty("cropH", -1.0);
  m_picturesPage->setProperty("zoomScale", 0.0);
  QVERIFY(
      QMetaObject::invokeMethod(m_picturesPage, "buildOptions", Qt::DirectConnection, Q_RETURN_ARG(QVariant, args)));
  QVERIFY(!args.toMap().isEmpty());
  QVERIFY(QMetaObject::invokeMethod(m_picturesPage, "resetViewToFit", Qt::DirectConnection));
  m_picturesPage->setProperty("zoomScale", 1.0e9);
  QVERIFY(QMetaObject::invokeMethod(m_picturesPage, "resetViewToFit", Qt::DirectConnection));
  m_picturesPage->setProperty("cropX", 0.0);
  m_picturesPage->setProperty("cropY", 0.0);
  m_picturesPage->setProperty("cropW", 1.0);
  m_picturesPage->setProperty("cropH", 1.0);
  m_picturesPage->setProperty("cropEnabled", false);
  m_picturesPage->setProperty("zoomScale", 1.0);

  // Cycle every document target format and its output suggestion.
  QVERIFY(m_window->setProperty("currentTab", 4));
  QTest::qWait(500);
  const QVariantList formats = readProperty(m_documentsPage, "targetFormats").toList();
  for (int i = 0; i < formats.size(); ++i) {
    const QString ext = formats.at(i).toString();
    m_documentsPage->setProperty("targetIndex", i);
    QVERIFY(QMetaObject::invokeMethod(m_documentsPage, "updateOutputSuggestion", Qt::DirectConnection));
    const QString out = readProperty(m_documentsPage, "outputPath").toString();
    QVERIFY2(out.endsWith(QLatin1Char('.') + ext, Qt::CaseInsensitive),
             qPrintable(QStringLiteral("bad suggestion for %1: %2").arg(ext, out)));
  }
  m_documentsPage->setProperty("targetIndex", 0);
  QVERIFY(QMetaObject::invokeMethod(m_documentsPage, "updateOutputSuggestion", Qt::DirectConnection));

  // Rapid navigation + queue flyout toggling + theme flipping.
  for (int i = 0; i < 10; ++i) {
    QVERIFY(m_window->setProperty("currentTab", i % 6));
    QTest::qWait(30);
  }
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(400);
  QVERIFY(m_queueFlyout);
  for (int i = 0; i < 5; ++i) {
    QVERIFY(invokeQmlFunction(m_queueFlyout, "open"));
    QTest::qWait(50);
    QVERIFY(invokeQmlFunction(m_queueFlyout, "close"));
    QTest::qWait(50);
  }
  for (int i = 0; i < 4; ++i) {
    m_settingsBridge.set(QStringLiteral("theme/mode"), i % 2 == 0 ? QStringLiteral("dark") : QStringLiteral("light"));
    QTest::qWait(80);
  }
  m_settingsBridge.set(QStringLiteral("theme/mode"), QStringLiteral("auto"));
  QTest::qWait(300);

  QVERIFY(m_window->isVisible());
  QVERIFY(!m_engine.rootObjects().isEmpty());
  grabScreenshot(QStringLiteral("smoke-09-extreme-parameters"));
  QVERIFY2(checkpoint(QStringLiteral("extreme parameter interaction")),
           "QML warnings/errors during extreme parameter interaction");
}

// Regression for review P1-1 / R3-P1-16: two enabled `Space` shortcuts inside
// one window make Qt report "Ambiguous shortcut overload" and neither fires.
void TestQmlSmoke::convertPage_bitrateDefaultsFollowSource() {
  const auto expectedKbps = [this](const QString &path) {
    const QVariantMap info = m_ffmpegService.probeMedia(path);
    const qint64 vbr = info.value(QStringLiteral("videoBitRate")).toLongLong();
    const qint64 total = info.value(QStringLiteral("bitRate")).toLongLong();
    const qint64 abr = info.value(QStringLiteral("audioBitRate")).toLongLong();
    qint64 estimate = vbr;
    if (estimate <= 0 && total > 0)
      estimate = qMax<qint64>(200000,
                              total - (abr > 0 ? abr : (info.value(QStringLiteral("hasAudio")).toBool() ? 128000 : 0)));
    if (estimate <= 0)
      return 4000;
    return qBound(200, int(qRound(estimate / 1000.0 / 50.0) * 50), 100000);
  };

  const QString fixtureA = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString fixtureB = FFChanTest::fixturePath(QStringLiteral("sample_mpeg2.mpg"));
  QVERIFY2(QFileInfo::exists(fixtureA) && QFileInfo::exists(fixtureB), "missing bitrate fixtures");
  const int expectedA = expectedKbps(fixtureA);
  const int expectedB = expectedKbps(fixtureB);
  QVERIFY2(expectedA > 0 && expectedB > 0, "probe returned no bitrate");
  QVERIFY2(expectedA != expectedB, "fixtures must have different bitrates to prove per-source defaults");

  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile", fixtureA), "load fixture A failed");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);

  QObject *bitrateField = m_convertPage->findChild<QObject *>(QStringLiteral("videoBitrateField"));
  QVERIFY2(bitrateField, "videoBitrateField objectName not found");
  QTRY_COMPARE_WITH_TIMEOUT(bitrateField->property("text").toString(), QString::number(expectedA), 5000);
  QCOMPARE(readProperty(m_convertPage, "bitrateUserEdited").toBool(), false);

  // Batch: each entry keeps its own source default, not one shared value.
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "loadInputFiles", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(QStringList{fixtureB})), Q_ARG(QVariant, QVariant(true))));
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "batchEntries").toList().size(), 2, 10000);

  QVariant br0;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "effectiveBatchVideoBitrate", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, br0), Q_ARG(QVariant, QVariant(0))));
  QCOMPARE(br0.toInt(), expectedA);
  QVariant br1;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "effectiveBatchVideoBitrate", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, br1), Q_ARG(QVariant, QVariant(1))));
  QCOMPARE(br1.toInt(), expectedB);

  // A manual edit overrides every entry (existing single-value behaviour).
  QVERIFY(bitrateField->setProperty("text", QStringLiteral("1234")));
  QVERIFY(m_convertPage->setProperty("bitrateUserEdited", true));
  QVariant overridden;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "effectiveBatchVideoBitrate", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, overridden), Q_ARG(QVariant, QVariant(1))));
  QCOMPARE(overridden.toInt(), 1234);

  QVERIFY(m_convertPage->setProperty("bitrateUserEdited", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "clearLoadedFile"), "clearLoadedFile is not invokable");
}

void TestQmlSmoke::convertPage_singleSpaceShortcut() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(300);
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);
  QTest::qWait(300);

  const QKeySequence space(Qt::Key_Space);
  int spaceShortcuts = 0;
  int enabledSpaceShortcuts = 0;
  QStringList details;
  const QList<QObject *> children = m_convertPage->findChildren<QObject *>();
  for (QObject *candidate : children) {
    const QString cls = QString::fromLatin1(candidate->metaObject()->className());
    if (!cls.contains(QStringLiteral("Shortcut"), Qt::CaseInsensitive))
      continue;
    if (cls.contains(QStringLiteral("Text"), Qt::CaseInsensitive))
      continue;
    bool hasSpace = false;
    const QVariant sequence = candidate->property("sequence");
    if (sequence.isValid() && sequence.value<QKeySequence>() == space) {
      hasSpace = true;
    }
    for (const QVariant &entry : candidate->property("sequences").toList()) {
      const QKeySequence seq = entry.value<QKeySequence>();
      if (!seq.isEmpty() && seq == space)
        hasSpace = true;
    }
    if (!hasSpace)
      continue;
    ++spaceShortcuts;
    const bool enabled = candidate->property("enabled").toBool();
    details << QStringLiteral("%1 enabled=%2").arg(cls, enabled ? QStringLiteral("1") : QStringLiteral("0"));
    if (enabled)
      ++enabledSpaceShortcuts;
  }
  qInfo().noquote() << "ConvertPage Space shortcuts:" << details.join(QStringLiteral(", "))
                    << "enabled:" << enabledSpaceShortcuts;
  // Exactly one declaration; a second Space shortcut makes Qt treat the
  // sequence as ambiguous and neither one fires.
  QCOMPARE(spaceShortcuts, 1);
}

// Regression for review P2-7: manual trim input must be clamped to the media
// duration and a start>=end range must block enqueueing with a visible error.
void TestQmlSmoke::convertPage_trimValidationClampsRanges() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(300);
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);
  const double duration = readProperty(m_convertPage, "mediaInfo").toMap().value("duration").toDouble();
  QVERIFY(duration > 0.0);

  QVERIFY2(invokeQmlFunction(m_convertPage, "applyTrimStart", QVariant(-5.0)),
           "ConvertPage.applyTrimStart is not invokable");
  QCOMPARE(readProperty(m_convertPage, "startSec").toDouble(), 0.0);

  QVERIFY2(invokeQmlFunction(m_convertPage, "applyTrimEnd", QVariant(99999.0)),
           "ConvertPage.applyTrimEnd is not invokable");
  const double clampedEnd = readProperty(m_convertPage, "endSec").toDouble();
  QVERIFY2(clampedEnd > 0.0 && clampedEnd <= duration + 0.06,
           qPrintable(QStringLiteral("endSec %1 not clamped to duration %2").arg(clampedEnd).arg(duration)));

  // start >= end must be rejected before enqueueing.
  m_convertPage->setProperty("startSec", 2.0);
  m_convertPage->setProperty("endSec", 1.0);
  QVariant trimError;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "trimValidationError", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, trimError)));
  QCOMPARE(trimError.toString(), m_translator.tr(QStringLiteral("convert.errTrimOrder")));
  QVERIFY2(invokeQmlFunction(m_convertPage, "enqueueCurrentTask"), "ConvertPage.enqueueCurrentTask is not invokable");
  // Other pre-enqueue validators (e.g. encoder/container combination checks) may
  // take priority, but the task must never be queued with an invalid range.
  QVERIFY2(!readProperty(m_convertPage, "validationError").toString().isEmpty(),
           "invalid trim range must surface a visible validation error");
  QCOMPARE(readProperty(&m_taskQueue, "activeCount").toInt(), 0);

  m_convertPage->setProperty("startSec", 0.0);
  m_convertPage->setProperty("endSec", 0.0);
  m_convertPage->setProperty("validationError", QString());
  QVERIFY2(checkpoint(QStringLiteral("ConvertPage trim validation")), "QML warnings/errors after trim validation");
}

// Regression for review P2-8: removing a batch entry down to one file must keep
// the shared parameters (they used to be reset to defaults).
void TestQmlSmoke::convertPage_batchRemovePreservesParams() {
  QVERIFY(m_convertPage);
  const QString first = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString second = FFChanTest::fixturePath(QStringLiteral("sample_hevc.mkv"));
  QVERIFY2(QFileInfo::exists(first), qPrintable("missing fixture " + first));
  QVERIFY2(QFileInfo::exists(second), qPrintable("missing fixture " + second));

  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(300);
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY(m_convertPage->setProperty("studioMode", 0));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "loadInputFiles", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(QVariantList{first, second})),
                                    Q_ARG(QVariant, QVariant(false))));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "batchEntries").toList().size() == 2, 15000);

  // Tune a few shared parameters and switch to a non-default container.
  m_convertPage->setProperty("vBrightness", 42);
  m_convertPage->setProperty("vFilterPreset", QStringLiteral("sepia"));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "selectContainer", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(QStringLiteral("mkv"))), Q_ARG(QVariant, QVariant(true))));
  QCOMPARE(readProperty(m_convertPage, "selectedContainer").toString(), QStringLiteral("mkv"));
  QCOMPARE(readProperty(m_convertPage, "hasUnsavedChanges").toBool(), true);

  QVERIFY(
      QMetaObject::invokeMethod(m_convertPage, "removeBatchItem", Qt::DirectConnection, Q_ARG(QVariant, QVariant(0))));
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "batchEntries").toList().size(), 1, 10000);
  QCOMPARE(readProperty(m_convertPage, "inputPath").toString(), second);
  QCOMPARE(readProperty(m_convertPage, "vBrightness").toInt(), 42);
  QCOMPARE(readProperty(m_convertPage, "vFilterPreset").toString(), QStringLiteral("sepia"));
  QCOMPARE(readProperty(m_convertPage, "selectedContainer").toString(), QStringLiteral("mkv"));
  QCOMPARE(readProperty(m_convertPage, "hasUnsavedChanges").toBool(), true);
  QVERIFY2(checkpoint(QStringLiteral("ConvertPage batch remove")), "QML warnings/errors after removing a batch entry");

  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "clearLoadedFile", Qt::DirectConnection));
  QCOMPARE(readProperty(m_convertPage, "inputPath").toString(), QString());
}

// Round-5 subtitle UI: external track editor, burn-in style wiring, cue cache
// and the live AppSpinBox/FontPicker components.
void TestQmlSmoke::convertPage_subtitleTrackEditor() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(400);
  QVERIFY(m_convertPage->setProperty("studioMode", 0));
  QVERIFY(m_convertPage->setProperty("inspectorTab", 0));
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 0);
  QCOMPARE(readProperty(m_convertPage, "subtitlePanelMode").toInt(), 0);

  // With "no subtitles" selected, adding a file must be greyed out.
  QObject *addFileButton = m_convertPage->findChild<QObject *>(QStringLiteral("subtitleAddFileButton"));
  QVERIFY2(addFileButton, "subtitleAddFileButton objectName not found");
  QCOMPARE(addFileButton->property("enabled").toBool(), false);

  const QString srtPath = m_workDir.filePath(QStringLiteral("subtitle_ui.srt"));
  QFile srt(srtPath);
  QVERIFY(srt.open(QIODevice::WriteOnly | QIODevice::Truncate));
  srt.write("1\n00:00:00,000 --> 00:00:01,500\nHello subtitle\n\n"
            "2\n00:00:01,500 --> 00:00:03,000\nSecond line\n\n");
  srt.close();

  QVariantMap track;
  track[QStringLiteral("source")] = QStringLiteral("external");
  track[QStringLiteral("path")] = srtPath;
  track[QStringLiteral("language")] = QStringLiteral("chi");
  track[QStringLiteral("title")] = QStringLiteral("Main");
  track[QStringLiteral("mode")] = QStringLiteral("soft");
  QVERIFY2(invokeQmlFunction(m_convertPage, "addSubtitleTrack", track),
           "ConvertPage.addSubtitleTrack is not invokable");
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 1);
  QCOMPARE(readProperty(m_convertPage, "subtitlePanelMode").toInt(), 1);
  QTest::qWait(250);

  QVERIFY2(invokeQmlFunction(m_convertPage, "setSubtitlePanelMode", 2),
           "ConvertPage.setSubtitlePanelMode is not invokable");
  QCOMPARE(readProperty(m_convertPage, "subtitlePanelMode").toInt(), 2);
  QCOMPARE(readProperty(m_convertPage, "subtitleBurnMode").toBool(), true);
  QCOMPARE(readProperty(m_convertPage, "subtitleMainTrackIndex").toInt(), 0);
  QCOMPARE(addFileButton->property("enabled").toBool(), true);

  const auto payload = [this]() {
    QVariant payloadVariant;
    const bool ok = QMetaObject::invokeMethod(m_convertPage, "subtitleTracksPayload", Qt::DirectConnection,
                                              Q_RETURN_ARG(QVariant, payloadVariant), Q_ARG(QVariant, QVariant(false)));
    return ok ? payloadVariant.toList() : QVariantList();
  };
  QVariantList tracks = payload();
  QCOMPARE(tracks.size(), 1);
  const QVariantMap entry = tracks.value(0).toMap();
  QCOMPARE(entry.value(QStringLiteral("source")).toString(), QStringLiteral("external"));
  QCOMPARE(entry.value(QStringLiteral("path")).toString(), srtPath);
  QCOMPARE(entry.value(QStringLiteral("mode")).toString(), QStringLiteral("burnMain"));
  const QVariantMap style = entry.value(QStringLiteral("style")).toMap();
  QVERIFY(style.contains(QStringLiteral("font")));
  QVERIFY(style.contains(QStringLiteral("outlineColor")));
  QCOMPARE(style.value(QStringLiteral("fontSize")).toInt(), 24);

  // setSubtitleTrackStyle(index, key, value) is invoked with three QVariant args.
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleTrackStyle", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(QStringLiteral("fontSize"))),
                                    Q_ARG(QVariant, QVariant(36))));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleTrackStyle", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(QStringLiteral("color"))),
                                    Q_ARG(QVariant, QVariant(QStringLiteral("#FF0000")))));
  QVERIFY(QMetaObject::invokeMethod(
      m_convertPage, "setSubtitleTrackStyle", Qt::DirectConnection, Q_ARG(QVariant, QVariant(0)),
      Q_ARG(QVariant, QVariant(QStringLiteral("outlineWidth"))), Q_ARG(QVariant, QVariant(4))));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleTrackStyle", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(QStringLiteral("marginV"))),
                                    Q_ARG(QVariant, QVariant(48))));
  QVERIFY(QMetaObject::invokeMethod(
      m_convertPage, "setSubtitleTrackStyle", Qt::DirectConnection, Q_ARG(QVariant, QVariant(0)),
      Q_ARG(QVariant, QVariant(QStringLiteral("alignment"))), Q_ARG(QVariant, QVariant(8))));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleTrackField", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(QStringLiteral("language"))),
                                    Q_ARG(QVariant, QVariant(QStringLiteral("eng")))));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleTrackField", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(QStringLiteral("default"))),
                                    Q_ARG(QVariant, QVariant(true))));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleTrackField", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(QStringLiteral("forced"))),
                                    Q_ARG(QVariant, QVariant(true))));

  tracks = payload();
  QCOMPARE(tracks.size(), 1);
  const QVariantMap edited = tracks.value(0).toMap();
  QCOMPARE(edited.value(QStringLiteral("language")).toString(), QStringLiteral("eng"));
  QCOMPARE(edited.value(QStringLiteral("default")).toBool(), true);
  QCOMPARE(edited.value(QStringLiteral("forced")).toBool(), true);
  const QVariantMap editedStyle = edited.value(QStringLiteral("style")).toMap();
  QCOMPARE(editedStyle.value(QStringLiteral("fontSize")).toInt(), 36);
  QCOMPARE(editedStyle.value(QStringLiteral("color")).toString(), QStringLiteral("#FF0000"));
  QCOMPARE(editedStyle.value(QStringLiteral("outlineWidth")).toInt(), 4);
  QCOMPARE(editedStyle.value(QStringLiteral("marginV")).toInt(), 48);
  QCOMPARE(editedStyle.value(QStringLiteral("alignment")).toInt(), 8);
  QCOMPARE(readProperty(m_convertPage, "subtitlePreviewStyle").toMap().value(QStringLiteral("fontSize")).toInt(), 36);

  // Cue cache: the SRT is parsed once per track, then reused by the preview.
  QVERIFY2(invokeQmlFunction(m_convertPage, "refreshSubtitlePreviewState"),
           "ConvertPage.refreshSubtitlePreviewState is not invokable");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "subtitleCues").toList().size(), 2, 5000);
  QCOMPARE(readProperty(m_convertPage, "subtitleCueCache").toMap().size(), 1);
  QVariant cue;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "subtitleCueAt", Qt::DirectConnection, Q_RETURN_ARG(QVariant, cue),
                                    Q_ARG(QVariant, QVariant(700))));
  QVERIFY2(cue.toString().contains(QStringLiteral("Hello subtitle")),
           qPrintable(QStringLiteral("unexpected cue text: %1").arg(cue.toString())));

  QObject *subtitleMode = m_convertPage->findChild<QObject *>(QStringLiteral("subtitleModeBox"));
  QVERIFY2(subtitleMode, "subtitleModeBox objectName not found");

  // AppSpinBox: user-style setValue() clamps to the configured range.
  QObject *threadSpin = m_convertPage->findChild<QObject *>(QStringLiteral("threadLimitSpin"));
  QVERIFY2(threadSpin, "threadLimitSpin objectName not found");
  const int spinMax = threadSpin->property("to").toInt();
  QVERIFY(spinMax >= 1);
  QVERIFY(QMetaObject::invokeMethod(threadSpin, "setValue", Qt::DirectConnection, Q_ARG(QVariant, QVariant(9999))));
  QCOMPARE(threadSpin->property("value").toInt(), spinMax);

  // FontPicker component exists and exposes the font list / recent list.
  QObject *fontPicker = nullptr;
  for (QObject *candidate : m_convertPage->findChildren<QObject *>()) {
    if (QString::fromLatin1(candidate->metaObject()->className())
            .contains(QStringLiteral("FontPicker"), Qt::CaseInsensitive)) {
      fontPicker = candidate;
      break;
    }
  }
  QVERIFY2(fontPicker, "FontPicker component not instantiated in ConvertPage");
  QVERIFY(fontPicker->property("recentFonts").isValid());

  // Expand the burn-in style editor of the first track for the screenshot.
  // Repeater delegates are not QObject children of the page root, so address the
  // row through the Repeater itself.
  QObject *trackRepeater = m_convertPage->findChild<QObject *>(QStringLiteral("subtitleTrackRepeater"));
  QVERIFY2(trackRepeater, "subtitle track repeater not found");
  QQuickItem *trackDelegate = nullptr;
  QVERIFY(QMetaObject::invokeMethod(trackRepeater, "itemAt", Qt::DirectConnection,
                                    Q_RETURN_ARG(QQuickItem *, trackDelegate), Q_ARG(int, 0)));
  QVERIFY2(trackDelegate, "subtitle track delegate not found");
  QVERIFY(trackDelegate->setProperty("styleExpanded", true));
  QQuickItem *styleEditor = trackDelegate->findChild<QQuickItem *>(QStringLiteral("subtitleStyleEditor"));
  QVERIFY2(styleEditor, "inline subtitleStyleEditor not found inside trackDelegate");
  QTRY_VERIFY_WITH_TIMEOUT(styleEditor->isVisible(), 1000);
  QTest::qWait(200);
  QVERIFY2(styleEditor->height() > 100.0, "inline subtitleStyleEditor did not expand in height");
  QVERIFY2(styleEditor->width() <= trackDelegate->width() + 0.5,
           "inline subtitleStyleEditor overflows trackDelegate horizontally");
  QVERIFY(m_convertPage->setProperty("subtitlePreviewText", QStringLiteral("Preview cue · 预览字幕")));
  QTest::qWait(150);
  QVERIFY2(!grabScreenshot(QStringLiteral("smoke-10-subtitle-track-editor")).isEmpty(),
           "subtitle editor screenshot could not be captured");
  QVERIFY(m_convertPage->setProperty("subtitlePreviewText", QString()));

  // FontPicker: choosing a family remembers it through the settings bridge.
  QVERIFY(QMetaObject::invokeMethod(fontPicker, "openWithFont", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(QStringLiteral("DejaVu Sans")))));
  QTest::qWait(150);
  QVERIFY2(!grabScreenshot(QStringLiteral("smoke-10b-subtitle-font-picker")).isEmpty(),
           "font picker screenshot could not be captured");
  QVERIFY(QMetaObject::invokeMethod(fontPicker, "choose", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(QStringLiteral("DejaVu Sans")))));
  QStringList recents;
  for (const QVariant &value : fontPicker->property("recentFonts").toList())
    recents << value.toString();
  QVERIFY2(
      recents.contains(QStringLiteral("DejaVu Sans")),
      qPrintable(
          QStringLiteral("font/recent did not record the chosen family: %1").arg(recents.join(QStringLiteral(", ")))));
  QVERIFY(m_settingsBridge.get(QStringLiteral("font/recent")).contains(QStringLiteral("DejaVu Sans")));

  // Subtitle language picker shows the common ISO 639-1 code and the tooltip
  // exposes the other notations (639-2B / 639-2T).
  QVariant label;
  QVERIFY2(QMetaObject::invokeMethod(m_convertPage, "subtitleLanguageLabel", Q_RETURN_ARG(QVariant, label),
                                     Q_ARG(QVariant, QVariant(QStringLiteral("zho")))),
           "subtitleLanguageLabel is not invokable");
  QVERIFY2(label.toString().contains(QStringLiteral("zh")) && !label.toString().contains(QStringLiteral("zho")),
           qPrintable(QStringLiteral("unexpected language label: %1").arg(label.toString())));
  QVariant aliases;
  QVERIFY2(QMetaObject::invokeMethod(m_convertPage, "subtitleLanguageAliases", Q_RETURN_ARG(QVariant, aliases),
                                     Q_ARG(QVariant, QVariant(QStringLiteral("zho")))),
           "subtitleLanguageAliases is not invokable");
  QVERIFY2(aliases.toString().contains(QStringLiteral("chi")) && aliases.toString().contains(QStringLiteral("zho")),
           qPrintable(QStringLiteral("unexpected language aliases: %1").arg(aliases.toString())));

  QVERIFY2(invokeQmlFunction(m_convertPage, "removeSubtitleTrack", 0), "removeSubtitleTrack not invokable");
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 0);
  QVERIFY2(checkpoint(QStringLiteral("ConvertPage subtitle track editor")),
           "QML warnings/errors after subtitle editor checks");
}

// M-8: switching the UI language rebuilds the subtitle mode labels; the selected
// panel mode must survive instead of snapping back to "none".
void TestQmlSmoke::convertPage_subtitleModeSurvivesLanguageSwitch() {
  QVERIFY(m_convertPage);
  QObject *modeBox = m_convertPage->findChild<QObject *>(QStringLiteral("subtitleModeBox"));
  QVERIFY2(modeBox, "subtitleModeBox objectName not found");

  // Reproduce the user path: pick "burn in" in the combo box, which drives the page mode.
  modeBox->setProperty("currentIndex", 2);
  QVERIFY2(invokeQmlFunction(m_convertPage, "setSubtitlePanelMode", 2), "setSubtitlePanelMode is not invokable");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "subtitlePanelMode").toInt(), 2, 2000);
  QCOMPARE(modeBox->property("currentIndex").toInt(), 2);

  m_settingsBridge.set(QStringLiteral("language"), QStringLiteral("zh_CN"));
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(&m_translator, "locale").toString(), QStringLiteral("zh_CN"), 3000);
  QTest::qWait(150);
  QVERIFY2(checkpoint(QStringLiteral("subtitle mode after zh_CN")), "QML defects after language switch");
  QCOMPARE(readProperty(m_convertPage, "subtitlePanelMode").toInt(), 2);
  QCOMPARE(modeBox->property("currentIndex").toInt(), 2);

  m_settingsBridge.set(QStringLiteral("language"), QStringLiteral("en"));
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(&m_translator, "locale").toString(), QStringLiteral("en"), 3000);
  QTest::qWait(150);
  QCOMPARE(readProperty(m_convertPage, "subtitlePanelMode").toInt(), 2);
  QCOMPARE(modeBox->property("currentIndex").toInt(), 2);
}

// Batch mode must carry external subtitle tracks (shared file) and drop embedded
// tracks (per-entry streams) from the queued per-file command.
void TestQmlSmoke::convertPage_subtitleBilingualPreview() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(300);
  // Start from a clean page so the screenshot is not covered by the unsaved
  // changes confirmation of a previous test.
  QVERIFY2(invokeQmlFunction(m_convertPage, "clearLoadedFile"), "clearLoadedFile is not invokable");
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);

  const QString zhPath = m_workDir.filePath(QStringLiteral("preview_zh.srt"));
  const QString enPath = m_workDir.filePath(QStringLiteral("preview_en.srt"));
  const auto writeSrt = [](const QString &path, const QByteArray &cue) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
      return false;
    file.write(cue);
    return true;
  };
  QVERIFY(writeSrt(zhPath, "1\n00:00:00,000 --> 00:00:04,000\n\xE7\xAC\xAC\xE4\xBA\x8C\xE6\x9D\xA1\xEF\xBC\x9A"
                           "\xE4\xB8\xBB\xE5\xAD\x97\xE5\xB9\x95\xE5\x9C\xA8\xE7\x94\xBB\xE9\x9D\xA2"
                           "\xE4\xB8\x8B\xE6\x96\xB9\n\n"));
  QVERIFY(writeSrt(enPath, "1\n00:00:00,000 --> 00:00:04,000\nSecond cue: the main track sits at the bottom\n\n"));

  QVariantMap mainTrack;
  mainTrack[QStringLiteral("source")] = QStringLiteral("external");
  mainTrack[QStringLiteral("path")] = zhPath;
  mainTrack[QStringLiteral("language")] = QStringLiteral("chi");
  mainTrack[QStringLiteral("mode")] = QStringLiteral("burnMain");
  QVERIFY2(invokeQmlFunction(m_convertPage, "addSubtitleTrack", mainTrack), "add main track failed");
  QVERIFY2(invokeQmlFunction(m_convertPage, "setSubtitlePanelMode", 2), "setSubtitlePanelMode failed");
  QVERIFY2(invokeQmlFunction(m_convertPage, "refreshSubtitlePreviewState"), "refresh subtitle preview failed");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "subtitleMainTrackIndex").toInt(), 0, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "subtitleCues").toList().size(), 1, 5000);

  // 1) Single track look (only the main cue layer exists at this point, so the
  // periodic preview refresh cannot re-add a secondary line).
  QVariantMap singleStyle;
  singleStyle[QStringLiteral("fontSize")] = 30;
  singleStyle[QStringLiteral("color")] = QStringLiteral("#FFFFFF");
  singleStyle[QStringLiteral("outlineColor")] = QStringLiteral("#000000");
  singleStyle[QStringLiteral("outlineWidth")] = 1.5;
  singleStyle[QStringLiteral("marginV")] = 30;
  singleStyle[QStringLiteral("alignment")] = 2;
  QVERIFY(m_convertPage->setProperty("subtitlePreviewStyle", singleStyle));
  QTest::qWait(400);
  grabScreenshot(QStringLiteral("smoke-10c-subtitle-preview-single"));

  // 1b) Style editor accordion: use a taller window so the whole editor fits.
  QVERIFY(m_window->setProperty("height", 1000));
  QCOMPARE(m_window->property("width").toInt(), 1180);
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleStyleEditorExpanded", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(true))));
  QObject *trackRepeater = m_convertPage->findChild<QObject *>(QStringLiteral("subtitleTrackRepeater"));
  QVERIFY2(trackRepeater, "subtitle track repeater not found");
  QQuickItem *trackDelegate = nullptr;
  QVERIFY(QMetaObject::invokeMethod(trackRepeater, "itemAt", Qt::DirectConnection,
                                    Q_RETURN_ARG(QQuickItem *, trackDelegate), Q_ARG(int, 0)));
  QVERIFY2(trackDelegate, "subtitle track delegate not found");
  QVERIFY(trackDelegate->property("styleExpanded").toBool());
  QQuickItem *styleEditor = trackDelegate->findChild<QQuickItem *>(QStringLiteral("subtitleStyleEditor"));
  QVERIFY2(styleEditor, "inline subtitleStyleEditor not found inside trackDelegate");
  QTRY_VERIFY_WITH_TIMEOUT(styleEditor->isVisible(), 1000);
  QTest::qWait(600);
  QVERIFY2(styleEditor->height() > 100.0, "inline subtitleStyleEditor did not expand in height");
  QVERIFY2(styleEditor->width() <= trackDelegate->width() + 0.5,
           "inline subtitleStyleEditor overflows trackDelegate horizontally");
  QQuickItem *inspectorScroll = m_convertPage->findChild<QQuickItem *>(QStringLiteral("inspectorScroll"));
  QVERIFY2(inspectorScroll, "inspectorScroll not found");
  QTRY_VERIFY_WITH_TIMEOUT(
      styleEditor->mapToItem(inspectorScroll, QPointF(0.0, styleEditor->height())).y() <=
          inspectorScroll->height() + 0.5,
      1000);
  const QPointF editorTopInScroll = styleEditor->mapToItem(inspectorScroll, QPointF(0.0, 0.0));
  QVERIFY2(editorTopInScroll.y() >= -0.5, "inline subtitleStyleEditor top scrolled above inspectorScroll");
  QVERIFY2(!grabScreenshot(QStringLiteral("smoke-10c-subtitle-style-editor")).isEmpty(),
           "inline subtitle style editor screenshot could not be captured");
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleStyleEditorExpanded", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(false))));
  QTRY_VERIFY_WITH_TIMEOUT(!styleEditor->isVisible(), 1000);
  QVERIFY(!trackDelegate->property("styleExpanded").toBool());
  QVERIFY(m_window->setProperty("height", 730));
  QTest::qWait(300);

  // 2) Bilingual: add the burnSub track and resolve its own cue layer+style.
  QVariantMap subTrack;
  subTrack[QStringLiteral("source")] = QStringLiteral("external");
  subTrack[QStringLiteral("path")] = enPath;
  subTrack[QStringLiteral("language")] = QStringLiteral("eng");
  subTrack[QStringLiteral("mode")] = QStringLiteral("burnSub");
  QVERIFY2(invokeQmlFunction(m_convertPage, "addSubtitleTrack", subTrack), "add sub track failed");
  QVERIFY2(invokeQmlFunction(m_convertPage, "refreshSubtitlePreviewState"), "refresh subtitle preview failed");
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "subtitleSubTrackIndex").toInt(), 1, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "subtitleSubCues").toList().size(), 1, 5000);

  QVariant subCue;
  QVERIFY(QMetaObject::invokeMethod(
      m_convertPage, "subtitleCueAtIn", Qt::DirectConnection, Q_RETURN_ARG(QVariant, subCue),
      Q_ARG(QVariant, readProperty(m_convertPage, "subtitleSubCues")), Q_ARG(QVariant, QVariant(1500))));
  QVERIFY2(subCue.toString().contains(QStringLiteral("Second cue")), qPrintable(subCue.toString()));

  // Default bilingual look: the secondary track is white (not yellow) and clearly
  // smaller than the 24pt main cue.
  QVariant payloadVariant;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "subtitleTracksPayload", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, payloadVariant), Q_ARG(QVariant, QVariant(false))));
  const QVariantList payloadTracks = payloadVariant.toList();
  QCOMPARE(payloadTracks.size(), 2);
  const QVariantMap subEntry = payloadTracks.value(1).toMap();
  const QVariantMap subEntryStyle = subEntry.value(QStringLiteral("style")).toMap();
  QCOMPARE(subEntryStyle.value(QStringLiteral("color")).toString(), QStringLiteral("#FFFFFF"));
  QCOMPARE(subEntryStyle.value(QStringLiteral("fontSize")).toInt(), 19); // 80% of the 24pt main cue
  QCOMPARE(subEntryStyle.value(QStringLiteral("marginV")).toInt(), 46);  // compact main(20) + 24 + 2

  QObject *mainOverlay = m_convertPage->findChild<QObject *>(QStringLiteral("subtitlePreviewOverlay"));
  QObject *subOverlay = m_convertPage->findChild<QObject *>(QStringLiteral("subtitlePreviewSubOverlay"));
  QVERIFY2(mainOverlay, "main subtitle overlay not found");
  QVERIFY2(subOverlay, "subtitle overlay for the secondary track not found");

  QVariantMap subStyle;
  subStyle[QStringLiteral("fontSize")] = 22;
  subStyle[QStringLiteral("color")] = QStringLiteral("#FFD700");
  subStyle[QStringLiteral("outlineColor")] = QStringLiteral("#000000");
  subStyle[QStringLiteral("outlineWidth")] = 1.2;
  subStyle[QStringLiteral("marginV")] = 30;
  subStyle[QStringLiteral("bold")] = true;
  subStyle[QStringLiteral("alignment")] = 2;
  QVERIFY(m_convertPage->setProperty("subtitlePreviewSubStyle", subStyle));
  QTest::qWait(400);
  grabScreenshot(QStringLiteral("smoke-10c-subtitle-preview-bilingual"));

  // 3) Special style: top-aligned boxed red main cue + green secondary cue.
  QVariantMap specialStyle;
  specialStyle[QStringLiteral("fontSize")] = 34;
  specialStyle[QStringLiteral("color")] = QStringLiteral("#FF3030");
  specialStyle[QStringLiteral("outlineColor")] = QStringLiteral("#FFD700");
  specialStyle[QStringLiteral("outlineWidth")] = 3;
  specialStyle[QStringLiteral("shadow")] = 2;
  specialStyle[QStringLiteral("backColor")] = QStringLiteral("#80000000");
  specialStyle[QStringLiteral("marginV")] = 18;
  specialStyle[QStringLiteral("alignment")] = 8;
  QVERIFY(m_convertPage->setProperty("subtitlePreviewStyle", specialStyle));
  QVariantMap greenStyle;
  greenStyle[QStringLiteral("fontSize")] = 20;
  greenStyle[QStringLiteral("color")] = QStringLiteral("#40FF40");
  greenStyle[QStringLiteral("outlineColor")] = QStringLiteral("#000000");
  greenStyle[QStringLiteral("outlineWidth")] = 1.2;
  greenStyle[QStringLiteral("marginV")] = 24;
  greenStyle[QStringLiteral("alignment")] = 2;
  QVERIFY(m_convertPage->setProperty("subtitlePreviewSubStyle", greenStyle));
  QTest::qWait(400);
  grabScreenshot(QStringLiteral("smoke-10c-subtitle-preview-special"));

  QVERIFY2(checkpoint(QStringLiteral("bilingual subtitle preview")),
           "QML warnings/errors after the bilingual subtitle preview");

  // Switching panel mode soft -> burn when ComboBox already moved currentIndex
  // to 2 (as happens onActivated) must reconcile all soft tracks to burnMain/burnSub
  // instead of leaving stale "soft" tracks that snap to "none".
  QVERIFY2(invokeQmlFunction(m_convertPage, "setSubtitlePanelMode", 1), "switch back to soft failed");
  QObject *subtitleModeBox = m_convertPage->findChild<QObject *>(QStringLiteral("subtitleModeBox"));
  QVERIFY(subtitleModeBox);
  QVERIFY(subtitleModeBox->setProperty("currentIndex", 2));
  QVERIFY2(invokeQmlFunction(m_convertPage, "setSubtitlePanelMode", 2), "reconcile soft->burn failed");
  QVariant reconciledPayload;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "subtitleTracksPayload", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, reconciledPayload), Q_ARG(QVariant, QVariant(false))));
  const QVariantList reconciled = reconciledPayload.toList();
  QCOMPARE(reconciled.size(), 2);
  QCOMPARE(reconciled.at(0).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("burnMain"));
  QCOMPARE(reconciled.at(1).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("burnSub"));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "setSubtitleTrackMode", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(QStringLiteral("burnSub")))));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "subtitleTracksPayload", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, reconciledPayload), Q_ARG(QVariant, QVariant(false))));
  const QVariantList swapped = reconciledPayload.toList();
  QCOMPARE(swapped.at(0).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("burnSub"));
  QCOMPARE(swapped.at(1).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("burnMain"));

  // Leave the page clean for the following batch-payload test.
  QVERIFY2(invokeQmlFunction(m_convertPage, "resetSubtitleTracks"), "resetSubtitleTracks is not invokable");
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 0);
}

void TestQmlSmoke::convertPage_subtitleBatchPayload() {
  QVERIFY(m_convertPage);
  const QString first = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString second = FFChanTest::fixturePath(QStringLiteral("sample_hevc.mkv"));
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(300);
  QVERIFY(m_convertPage->setProperty("studioMode", 0));
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "loadInputFiles", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(QVariantList{first, second})),
                                    Q_ARG(QVariant, QVariant(false))));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "batchEntries").toList().size() == 2, 15000);
  QVERIFY(readProperty(m_convertPage, "batchMode").toBool());

  const QString srtPath = m_workDir.filePath(QStringLiteral("subtitle_batch.srt"));
  QFile srt(srtPath);
  QVERIFY(srt.open(QIODevice::WriteOnly | QIODevice::Truncate));
  srt.write("1\n00:00:00,000 --> 00:00:02,000\nBatch cue\n\n");
  srt.close();

  // Batch media outputs follow the shared <stem>_{n} numbering rule.
  QVariant batchPath;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "computeBatchOutputPath", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, batchPath), Q_ARG(QVariant, QVariant(first)),
                                    Q_ARG(QVariant, QVariant(1))));
  QVERIFY2(batchPath.toString().endsWith(QStringLiteral("_1.mp4")),
           qPrintable(QStringLiteral("batch output does not use the indexed stem: %1").arg(batchPath.toString())));

  QVariantMap external;
  external[QStringLiteral("source")] = QStringLiteral("external");
  external[QStringLiteral("path")] = srtPath;
  external[QStringLiteral("language")] = QStringLiteral("eng");
  QVERIFY(invokeQmlFunction(m_convertPage, "addSubtitleTrack", external));
  QVariantMap embedded;
  embedded[QStringLiteral("source")] = QStringLiteral("embedded");
  embedded[QStringLiteral("path")] = first;
  embedded[QStringLiteral("streamIndex")] = 0;
  embedded[QStringLiteral("language")] = QStringLiteral("chi");
  QVERIFY(invokeQmlFunction(m_convertPage, "addSubtitleTrack", embedded));
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 2);

  QVariant batchVariant;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "subtitleTracksPayloadForBatch", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, batchVariant)));
  const QVariantList batchTracks = batchVariant.toList();
  QCOMPARE(batchTracks.size(), 1);
  QCOMPARE(batchTracks.value(0).toMap().value(QStringLiteral("source")).toString(), QStringLiteral("external"));
  QCOMPARE(batchTracks.value(0).toMap().value(QStringLiteral("path")).toString(), srtPath);

  QVariant allVariant;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "subtitleTracksPayload", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, allVariant), Q_ARG(QVariant, QVariant(false))));
  QCOMPARE(allVariant.toList().size(), 2);

  QVERIFY2(checkpoint(QStringLiteral("ConvertPage subtitle batch payload")),
           "QML warnings/errors after subtitle batch checks");
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "clearLoadedFile", Qt::DirectConnection));
}

// Fixed-format codecs expose constraints that lock the resolution/fps controls,
// and impossible combinations disable enqueue with a visible reason.
// A subtitle file dropped onto the media workbench appends a subtitle track
// instead of loading itself as the video; containers that cannot carry subtitle
// streams reject the drop, and repeats are deduplicated.
void TestQmlSmoke::convertPage_subtitleDropAppendsTrack() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(350);
  QVERIFY(m_convertPage->setProperty("studioMode", 0));
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 0, 5000);

  const auto appendTrack = [this](const QString &path) {
    QVariant result;
    const bool invoked = QMetaObject::invokeMethod(m_convertPage, "appendSubtitleFile", Qt::DirectConnection,
                                                   Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, path));
    return invoked && result.toBool();
  };

  const QString srtPath = m_workDir.filePath(QStringLiteral("dropped_track.ja.srt"));
  QFile srt(srtPath);
  QVERIFY(srt.open(QIODevice::WriteOnly | QIODevice::Truncate));
  srt.write("1\n00:00:00,000 --> 00:00:02,000\nDropped subtitle\n\n");
  srt.close();

  QVERIFY(m_convertPage->setProperty("selectedContainer", "mp4"));
  QTest::qWait(250);
  QVERIFY2(appendTrack(srtPath), "MP4 can carry mov_text subtitles, so the drop must append a track");
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 1);
  QCOMPARE(readProperty(m_convertPage, "subtitlePanelMode").toInt(), 1);
  QVariant droppedPayload;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "subtitleTracksPayload", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, droppedPayload), Q_ARG(QVariant, QVariant(false))));
  QCOMPARE(droppedPayload.toList().first().toMap().value(QStringLiteral("language")).toString(),
           QStringLiteral("jpn"));

  // Dropping the same subtitle again must not duplicate the track.
  QVERIFY(!appendTrack(srtPath));
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 1);

  // Containers without subtitle stream support reject the drop.
  const QString secondSrt = m_workDir.filePath(QStringLiteral("dropped_track_avi.srt"));
  QFile srt2(secondSrt);
  QVERIFY(srt2.open(QIODevice::WriteOnly | QIODevice::Truncate));
  srt2.write("1\n00:00:00,000 --> 00:00:01,000\nAVI subtitle\n\n");
  srt2.close();
  QVERIFY(m_convertPage->setProperty("selectedContainer", "avi"));
  QTest::qWait(250);
  QVERIFY(!appendTrack(secondSrt));
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 1);

  // Loading a video that already contains an embedded subtitle stream must
  // preserve embeddedSubtitleStreams and auto-populate subtitleTrackModel.
  const QString muxedWithSub = m_workDir.filePath(QStringLiteral("embedded_sub.mkv"));
  const auto muxRes = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-y"), QStringLiteral("-i"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
       QStringLiteral("-i"), srtPath, QStringLiteral("-c:v"), QStringLiteral("copy"), QStringLiteral("-c:a"),
       QStringLiteral("copy"), QStringLiteral("-c:s"), QStringLiteral("srt"), QStringLiteral("-metadata:s:s:0"),
       QStringLiteral("language=chi"), muxedWithSub});
  QVERIFY2(muxRes.ok(), qPrintable(muxRes.stderrText()));
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY(invokeQmlFunction(m_convertPage, "requestLoadInputFile", muxedWithSub));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "embeddedSubtitleStreams").toList().size() == 1, 15000);
  QCOMPARE(readProperty(m_convertPage, "subtitleTrackCount").toInt(), 1);
  QCOMPARE(readProperty(m_convertPage, "subtitlePanelMode").toInt(), 1);
  QVariant embeddedPayload;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "subtitleTracksPayload", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, embeddedPayload), Q_ARG(QVariant, QVariant(false))));
  QCOMPARE(embeddedPayload.toList().first().toMap().value(QStringLiteral("source")).toString(),
           QStringLiteral("embedded"));
  QCOMPARE(embeddedPayload.toList().first().toMap().value(QStringLiteral("language")).toString(),
           QStringLiteral("zho"));

  // Restore the default container for the rest of the suite.
  QVERIFY(m_convertPage->setProperty("selectedContainer", "mp4"));
  QTest::qWait(200);
  QVERIFY(checkpoint("subtitle drop routing"));
}

void TestQmlSmoke::convertPage_codecConstraintsAndCombination() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(300);
  QVERIFY(m_convertPage->setProperty("studioMode", 0));
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);

  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "selectContainer", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(QStringLiteral("3gp"))), Q_ARG(QVariant, QVariant(true))));
  QVERIFY2(invokeQmlFunction(m_convertPage, "selectVideoCodecById", QStringLiteral("h263")),
           "H.263 codec not available for 3gp");
  const QVariantMap constraints = readProperty(m_convertPage, "codecConstraints").toMap();
  QVERIFY2(!constraints.isEmpty(), "codecSpecConstraints returned an empty map for H.263");
  QVERIFY(readProperty(m_convertPage, "codecConstraintHint").toString().length() > 0);
  QVERIFY2(readProperty(m_convertPage, "codecResolutionLocked").toBool(), "H.263 must lock the resolution controls");
  QVERIFY2(readProperty(m_convertPage, "codecFpsLocked").toBool(), "H.263 must lock the frame rate controls");

  // AVI has no portable soft-subtitle codec → validateCombination must block it.
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "selectContainer", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(QStringLiteral("avi"))), Q_ARG(QVariant, QVariant(true))));
  QString srtPath = m_workDir.filePath(QStringLiteral("subtitle_invalid.srt"));
  QFile srt(srtPath);
  QVERIFY(srt.open(QIODevice::WriteOnly | QIODevice::Truncate));
  srt.write("1\n00:00:00,000 --> 00:00:02,000\nInvalid combo\n\n");
  srt.close();
  QVariantMap softTrack;
  softTrack[QStringLiteral("source")] = QStringLiteral("external");
  softTrack[QStringLiteral("path")] = srtPath;
  softTrack[QStringLiteral("mode")] = QStringLiteral("soft");
  QVERIFY(invokeQmlFunction(m_convertPage, "addSubtitleTrack", softTrack));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "combinationError").toString().length() > 0, 5000);
  const QString reason = readProperty(m_convertPage, "combinationError").toString();
  QVERIFY(!reason.isEmpty());

  m_convertPage->setProperty("validationError", QString());
  const int activeBefore = readProperty(&m_taskQueue, "activeCount").toInt();
  QVERIFY(invokeQmlFunction(m_convertPage, "enqueueCurrentTask"));
  QCOMPARE(readProperty(m_convertPage, "validationError").toString(), reason);
  QCOMPARE(readProperty(&m_taskQueue, "activeCount").toInt(), activeBefore);

  QVERIFY2(checkpoint(QStringLiteral("ConvertPage codec constraints")),
           "QML warnings/errors after codec constraint checks");
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "clearLoadedFile", Qt::DirectConnection));
}

void TestQmlSmoke::convertPage_speedControlsAndCoordination() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(250);
  QVERIFY(m_convertPage->setProperty("studioMode", 0));
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);

  QVERIFY(m_convertPage->setProperty("inspectorTab", 4));
  QTest::qWait(200);
  QCOMPARE(readProperty(m_convertPage, "videoSpeed").toDouble(), 1.0);
  QCOMPARE(readProperty(m_convertPage, "audioSpeed").toDouble(), 1.0);
  QCOMPARE(readProperty(m_convertPage, "audioSpeedMode").toString(), QStringLiteral("stretch"));

  QObject *player = readProperty(m_convertPage, "mediaPlayer").value<QObject *>();
  QVERIFY2(player, "ConvertPage.mediaPlayer is null");

  const double baseDur = readProperty(m_convertPage, "mediaInfo").toMap().value(QStringLiteral("duration")).toDouble();
  QVERIFY(baseDur > 0.5);

  // Independent video (2.0x) and audio (0.5x) speeds: playbackRate follows video,
  // audioMixActive turns on for mismatched A/V speed, and effectiveDuration is max(vDur, aDur).
  QVERIFY(m_convertPage->setProperty("videoSpeed", 2.0));
  QVERIFY(m_convertPage->setProperty("audioSpeed", 0.5));
  QTest::qWait(100);
  QCOMPARE(player->property("playbackRate").toDouble(), 2.0);
  QVERIFY(readProperty(m_convertPage, "audioMixActive").toBool());
  QVariant effDur;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "effectiveDuration", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, effDur)));
  QVERIFY2(std::abs(effDur.toDouble() - baseDur * 2.0) < 0.05,
           qPrintable(QStringLiteral("expected effectiveDuration=%1, got %2").arg(baseDur * 2.0).arg(effDur.toDouble())));

  // Matched 2.0x in resample mode keeps audioMixActive true (pitch-shifted PCM stream).
  QVERIFY(m_convertPage->setProperty("audioSpeed", 2.0));
  QVERIFY(m_convertPage->setProperty("audioSpeedMode", QStringLiteral("resample")));
  QTest::qWait(100);
  QVERIFY(readProperty(m_convertPage, "audioMixActive").toBool());

  // Matched 2.0x in stretch mode with no mixing FX lets MediaPlayer handle native speed.
  QVERIFY(m_convertPage->setProperty("audioSpeedMode", QStringLiteral("stretch")));
  QTest::qWait(100);
  QVERIFY(!readProperty(m_convertPage, "audioMixActive").toBool());

  // "Show Original" bypasses playbackRate back to 1.0x.
  QVERIFY(m_convertPage->setProperty("showOriginalVideo", true));
  QTest::qWait(100);
  QCOMPARE(player->property("playbackRate").toDouble(), 1.0);
  QVERIFY(m_convertPage->setProperty("showOriginalVideo", false));
  QTest::qWait(100);
  QCOMPARE(player->property("playbackRate").toDouble(), 2.0);

  // Stream copy + videoSpeed != 1.0 surfaces combinationError.
  QVERIFY(invokeQmlFunction(m_convertPage, "selectVideoCodecById", QStringLiteral("copy")));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "combinationError").toString().length() > 0, 5000);

  // Reloading a file without preserveParams resets speeds back to defaults.
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))));
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "videoSpeed").toDouble() == 1.0, 5000);
  QCOMPARE(readProperty(m_convertPage, "audioSpeed").toDouble(), 1.0);
  QCOMPARE(readProperty(m_convertPage, "audioSpeedMode").toString(), QStringLiteral("stretch"));

  QVERIFY2(checkpoint(QStringLiteral("ConvertPage speed controls")),
           "QML warnings/errors during speed control checks");
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "clearLoadedFile", Qt::DirectConnection));
}

// The speed card must never re-flow while the user drags the speed slider across
// 1.0x: the reset pill and the "sync video speed" pill used to appear/disappear
// there, and the bold active preset used to change the pill width so the preset
// Flow re-wrapped (both shoved the sections below around by several pixels).
void TestQmlSmoke::convertPage_speedCardKeepsStableGeometry() {
  QVERIFY(m_convertPage);
  QVERIFY(m_window->setProperty("currentTab", 1));
  QTest::qWait(250);
  QVERIFY(m_convertPage->setProperty("studioMode", 0));
  QVERIFY(m_convertPage->setProperty("hasUnsavedChanges", false));
  QVERIFY2(invokeQmlFunction(m_convertPage, "requestLoadInputFile",
                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           "ConvertPage.requestLoadInputFile is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(m_convertPage, "mediaInfo").toMap().value("valid").toBool(), 15000);
  QVERIFY(m_convertPage->setProperty("inspectorTab", 4));
  QTest::qWait(300);

  // A stream-copy video codec legitimately grows the card with an amber warning
  // whenever the speed is not 1.0x; that is not the jitter under test, so make
  // sure a real encoder is selected.
  QVariant videoCodecId;
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "selectedVideoCodecId", Qt::DirectConnection,
                                    Q_RETURN_ARG(QVariant, videoCodecId)));
  if (videoCodecId.toString() == QStringLiteral("copy")) {
    const QVariantList codecOptions = readProperty(m_convertPage, "videoCodecOptions").toList();
    for (const QVariant &option : codecOptions) {
      const QString id = option.toMap().value(QStringLiteral("id")).toString();
      if (!id.isEmpty() && id != QStringLiteral("copy") && id != QStringLiteral("none")) {
        QVERIFY(invokeQmlFunction(m_convertPage, "selectVideoCodecById", id));
        QTest::qWait(200);
        break;
      }
    }
    QVERIFY(QMetaObject::invokeMethod(m_convertPage, "selectedVideoCodecId", Qt::DirectConnection,
                                      Q_RETURN_ARG(QVariant, videoCodecId)));
    QVERIFY2(videoCodecId.toString() != QStringLiteral("copy"), "could not select a real video codec");
  }

  QObject *cardObject = m_convertPage->findChild<QObject *>(QStringLiteral("speedCard"));
  auto *card = qobject_cast<QQuickItem *>(cardObject);
  QVERIFY2(card, "ConvertSpeedCard (objectName \"speedCard\") was not found");
  QVERIFY(card->height() > 0);

  auto *videoPresets = qobject_cast<QQuickItem *>(
      cardObject->findChild<QObject *>(QStringLiteral("speedVideoPresets")));
  auto *audioPresets = qobject_cast<QQuickItem *>(
      cardObject->findChild<QObject *>(QStringLiteral("speedAudioPresets")));
  QVERIFY2(videoPresets && audioPresets, "speed preset rows were not found");

  auto applySpeeds = [&](double video, double audio) {
    m_convertPage->setProperty("videoSpeed", video);
    m_convertPage->setProperty("audioSpeed", audio);
    m_convertPage->setProperty("audioSpeedMode", QStringLiteral("stretch"));
    QTest::qWait(180);
  };

  // Moving through 1.00x must leave the card height untouched.
  applySpeeds(1.0, 1.0);
  const qreal heightAt100 = card->height();
  applySpeeds(0.95, 0.95);
  const qreal heightBelow = card->height();
  applySpeeds(1.05, 1.05);
  const qreal heightAbove = card->height();
  qInfo() << "speed card height at 1.00 / 0.95 / 1.05 =" << heightAt100 << heightBelow << heightAbove;
  QVERIFY2(qAbs(heightBelow - heightAt100) <= 0.5,
           qPrintable(QStringLiteral("speed card height jumped below 1.0x: %1 -> %2")
                          .arg(heightAt100)
                          .arg(heightBelow)));
  QVERIFY2(qAbs(heightAbove - heightAt100) <= 0.5,
           qPrintable(QStringLiteral("speed card height jumped above 1.0x: %1 -> %2")
                          .arg(heightAt100)
                          .arg(heightAbove)));

  // Activating a preset pill must not resize it, otherwise the wrapping Flow
  // and everything below it shifts on every preset crossing.
  applySpeeds(1.0, 1.0);
  QQuickItem *onePill = nullptr;
  for (QQuickItem *child : videoPresets->childItems()) {
    if (child->property("text").toString() == QStringLiteral("1×")) {
      onePill = child;
      break;
    }
  }
  QVERIFY2(onePill, "1x video preset pill was not found");
  QVERIFY(onePill->property("active").toBool());
  const qreal activeWidth = onePill->width();
  const qreal activeHeight = onePill->height();
  const qreal activeRowHeight = videoPresets->height();
  applySpeeds(1.25, 1.25);
  QVERIFY(!onePill->property("active").toBool());
  const qreal idleWidth = onePill->width();
  const qreal idleHeight = onePill->height();
  const qreal idleRowHeight = videoPresets->height();
  qInfo() << "1x preset width active/idle =" << activeWidth << idleWidth << "height =" << activeHeight << idleHeight
          << "row height =" << activeRowHeight << idleRowHeight;
  QVERIFY2(qAbs(idleWidth - activeWidth) <= 0.01,
           qPrintable(QStringLiteral("preset pill width changed with active state: %1 -> %2")
                          .arg(activeWidth)
                          .arg(idleWidth)));
  QVERIFY2(qAbs(idleHeight - activeHeight) <= 0.01,
           qPrintable(QStringLiteral("preset pill height changed with active state: %1 -> %2")
                          .arg(activeHeight)
                          .arg(idleHeight)));
  QVERIFY2(qAbs(idleRowHeight - activeRowHeight) <= 0.5,
           qPrintable(QStringLiteral("preset row height changed with the active pill: %1 -> %2")
                          .arg(activeRowHeight)
                          .arg(idleRowHeight)));

  // Showing the "sync video speed" pill (only actionable when audio != video
  // speed) must not grow or re-flow the audio header row either.
  auto *syncPill = qobject_cast<QQuickItem *>(
      cardObject->findChild<QObject *>(QStringLiteral("syncAudioSpeedButton")));
  QVERIFY2(syncPill, "sync audio speed pill was not found");
  applySpeeds(2.0, 2.0);
  const qreal syncHiddenHeight = card->height();
  const qreal syncHiddenOpacity = syncPill->opacity();
  QVERIFY2(syncPill->isVisible(), "sync pill left the layout instead of fading out");
  applySpeeds(2.0, 1.5);
  const qreal syncShownHeight = card->height();
  const qreal syncShownOpacity = syncPill->opacity();
  qInfo() << "speed card height with sync pill hidden/shown =" << syncHiddenHeight << syncShownHeight
          << "opacity =" << syncHiddenOpacity << syncShownOpacity;
  QVERIFY2(qAbs(syncShownHeight - syncHiddenHeight) <= 0.5,
           qPrintable(QStringLiteral("speed card height jumped when the sync pill appeared: %1 -> %2")
                          .arg(syncHiddenHeight)
                          .arg(syncShownHeight)));
  QVERIFY2(syncHiddenOpacity <= 0.05,
           qPrintable(QStringLiteral("sync pill is not hidden when both speeds match (opacity %1)")
                          .arg(syncHiddenOpacity)));
  QVERIFY2(syncShownOpacity >= 0.95,
           qPrintable(QStringLiteral("sync pill did not fade back in (opacity %1)").arg(syncShownOpacity)));

  // Screenshots: matched speeds (sync pill faded out) and a mismatched pair
  // (sync pill visible) so the reserved slot can be eyeballed.
  applySpeeds(1.0, 1.0);
  grabScreenshot(QStringLiteral("smoke-speed-stable-1.00x"));
  applySpeeds(1.5, 1.5);
  grabScreenshot(QStringLiteral("smoke-speed-stable-1.50x"));
  applySpeeds(2.0, 1.5);
  grabScreenshot(QStringLiteral("smoke-speed-sync-visible"));
  QVERIFY2(checkpoint(QStringLiteral("ConvertPage speed card geometry")),
           "QML warnings/errors while driving the speed card");
  QVERIFY(QMetaObject::invokeMethod(m_convertPage, "clearLoadedFile", Qt::DirectConnection));
}

void TestQmlSmoke::wizard_fiveStepFlow() {
  QQmlApplicationEngine wizardEngine;
  registerContextProperties(wizardEngine);
  wizardEngine.load(QUrl(QStringLiteral("qrc:/qml/Wizard.qml")));
  QVERIFY2(!wizardEngine.rootObjects().isEmpty(), "qrc:/qml/Wizard.qml produced no root object");
  QObject *wizard = wizardEngine.rootObjects().first();
  auto *wizardWindow = qobject_cast<QQuickWindow *>(wizard);
  QVERIFY(wizardWindow);
  QVERIFY(QTest::qWaitForWindowExposed(wizardWindow));
  QTest::qWait(500);

  const int wizardLastStep = wizard->property("lastStep").toInt();
  QCOMPARE(wizardLastStep, 5); // welcome / theme / ffmpeg / document engines / hardware / finish
  QCOMPARE(wizard->property("step").toInt(), 0);
  QVERIFY2(checkpoint(QStringLiteral("Wizard initial load")), "QML warnings/errors while loading Wizard.qml");

  for (int step = 0; step <= wizardLastStep; ++step) {
    QVERIFY2(wizard->setProperty("step", step), "cannot advance the wizard");
    QTest::qWait(320);
    QCOMPARE(wizard->property("step").toInt(), step);
    saveWindowScreenshot(wizardWindow, QStringLiteral("smoke-10-wizard-step%1").arg(step));
    QVERIFY2(checkpoint(QStringLiteral("Wizard step %1").arg(step)),
             qPrintable(QStringLiteral("QML warnings/errors at wizard step %1").arg(step)));
  }

  // Portable FFmpeg download dialog (opened from the FFmpeg step / Settings card).
  QVERIFY2(invokeQmlFunction(wizard, "openDownloadDialog"), "Wizard.openDownloadDialog() is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(readProperty(wizard, "downloadDialogVisible").toBool(), 3000);
  QTest::qWait(300);
  saveWindowScreenshot(wizardWindow, QStringLiteral("smoke-10-wizard-download-dialog"));
  QVERIFY2(checkpoint(QStringLiteral("FFmpeg download dialog")),
           "QML warnings/errors while opening the FFmpeg download dialog");
  QVERIFY2(invokeQmlFunction(wizard, "closeDownloadDialog"), "Wizard.closeDownloadDialog() is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(!readProperty(wizard, "downloadDialogVisible").toBool(), 3000);

  // Finishing must create MainWindow and keep a strong reference (AGENTS.md:
  // the wizard must not let the created window be garbage collected).
  QVERIFY2(invokeQmlFunction(wizard, "finishWizard"), "Wizard.finishWizard() is not invokable");
  QTRY_VERIFY_WITH_TIMEOUT(wizard->property("mainWin").value<QObject *>() != nullptr, 8000);
  QObject *createdMainWindow = wizard->property("mainWin").value<QObject *>();
  QVERIFY(createdMainWindow);
  auto *createdWindow = qobject_cast<QQuickWindow *>(createdMainWindow);
  QVERIFY2(createdWindow, "wizard did not create a QQuickWindow as MainWindow");
  QTRY_VERIFY_WITH_TIMEOUT(createdWindow->isVisible(), 4000);
  saveWindowScreenshot(createdWindow, QStringLiteral("smoke-10-wizard-finished-mainwindow"));
  QVERIFY2(checkpoint(QStringLiteral("Wizard finish -> MainWindow")),
           "QML warnings/errors while the wizard handed over to MainWindow");

  createdWindow->close();
  wizardWindow->close();
  QTest::qWait(200);
}

void TestQmlSmoke::shell_routesFilesAndAttachesWindow() {
  // The offscreen platform has no system tray: residency must degrade to the
  // plain "closing the window quits" behaviour instead of hiding the window.
  QVERIFY(!m_appShell.trayAvailable());
  QVERIFY(!m_appShell.closeToTray());
  QVERIFY(!m_appShell.widgetEnabled());
  QVERIFY(m_window->isVisible());

  // Files delivered through the shell (floating widget, Explorer context menu,
  // second launch) must be routed exactly like a drop on the main window.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString pyPath = dir.filePath(QStringLiteral("hello.py"));
  QFile file(pyPath);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("def hello():\n    return 42\n");
  file.close();

  m_codeShotPage->setProperty("openedFileName", QString());
  QVERIFY(m_window->setProperty("currentTab", 0));
  m_appShell.openFiles({pyPath}, QString());
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_window, "currentTab").toInt(), 3, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(readProperty(m_codeShotPage, "openedFileName").toString(), QStringLiteral("hello.py"),
                            5000);

  // Paths that do not exist are dropped, and an action never reaches a
  // non-media file as a media preset.
  m_appShell.openFiles({dir.filePath(QStringLiteral("missing.mp4"))}, QStringLiteral("mp4_h264"));
  QTest::qWait(200);
  QVERIFY2(checkpoint(QStringLiteral("AppShell file routing")), "QML warnings/errors while routing shell files");
}

void TestQmlSmoke::appTextField_cursorResetsOnProgrammaticText() {
  // R6-12: a long output path set from C++/QML must show its beginning, not its tail.
  QQmlComponent component(&m_engine, QUrl(QStringLiteral("qrc:/qml/components/AppTextField.qml")));
  QVERIFY2(!component.isError(), qPrintable(component.errorString()));
  std::unique_ptr<QObject> field(component.create());
  QVERIFY2(field, "AppTextField could not be created");

  const QString stem = QStringLiteral("extremely-long-directory-name/").repeated(20);
  const QString first = QStringLiteral("/media/Coding/") + stem + QStringLiteral("clip.mp4");
  field->setProperty("text", first);
  QCOMPARE(field->property("cursorPosition").toInt(), 0);

  const QString second = QStringLiteral("/home/user/Videos/") + stem + QStringLiteral("out.mp4");
  field->setProperty("text", second);
  QCOMPARE(field->property("cursorPosition").toInt(), 0);
}

void TestQmlSmoke::floatingWidget_loadsWithoutQmlErrors() {
  QQmlComponent component(&m_engine, QUrl(QStringLiteral("qrc:/qml/components/FloatingDropWidget.qml")));
  QVERIFY2(!component.isError(), qPrintable(component.errorString()));
  std::unique_ptr<QObject> widget(component.create());
  QVERIFY2(widget, "FloatingDropWidget could not be created");
  auto *window = qobject_cast<QQuickWindow *>(widget.get());
  QVERIFY(window);
  // Hidden until AppShell enables it; loading alone must not pop a window up.
  QCOMPARE(widget->property("visible").toBool(), false);
  QCOMPARE(widget->property("orbSize").toInt(), 60);
  QCOMPARE(window->width(), 60);
  QCOMPARE(window->height(), 60);

  // Even while collapsed, the expanded panel's DashedFrame must keep its full
  // panel width rather than being squished to the 60 px orb width.
  auto *dropFrame = window->findChild<QQuickItem *>(QStringLiteral("panelDropDashedFrame"));
  QVERIFY2(dropFrame, "panelDropDashedFrame missing");
  QVERIFY2(dropFrame->width() >= 250.0,
           qPrintable(QStringLiteral("unexpected collapsed DashedFrame width %1").arg(dropFrame->width())));

  // Expand and collapse transitions animate panelProgress and settle cleanly.
  QVERIFY(QMetaObject::invokeMethod(widget.get(), "setExpanded", Qt::DirectConnection, Q_ARG(QVariant, true)));
  QCOMPARE(widget->property("expanded").toBool(), true);
  QCOMPARE(widget->property("panelShown").toBool(), true);
  QTRY_COMPARE_WITH_TIMEOUT(widget->property("panelProgress").toReal(), 1.0, 2000);
  QCOMPARE(window->width(), 320);
  QVERIFY(dropFrame->width() >= 250.0);

  QVERIFY(QMetaObject::invokeMethod(widget.get(), "setExpanded", Qt::DirectConnection, Q_ARG(QVariant, false)));
  QCOMPARE(widget->property("expanded").toBool(), false);
  QTRY_COMPARE_WITH_TIMEOUT(widget->property("panelShown").toBool(), false, 2000);
  QCOMPARE(widget->property("panelProgress").toReal(), 0.0);
  QCOMPARE(window->width(), 60);
  QCOMPARE(window->height(), 60);

  // Losing focus / clicking outside auto-collapses an expanded panel.
  QVERIFY(QMetaObject::invokeMethod(widget.get(), "setExpanded", Qt::DirectConnection, Q_ARG(QVariant, true)));
  QTRY_COMPARE_WITH_TIMEOUT(widget->property("panelProgress").toReal(), 1.0, 2000);
  QVERIFY(QMetaObject::invokeMethod(widget.get(), "collapseIfUnpinned", Qt::DirectConnection));
  QCOMPARE(widget->property("expanded").toBool(), false);
  QTRY_COMPARE_WITH_TIMEOUT(widget->property("panelShown").toBool(), false, 2000);

  // Custom Fluent tray context menu (used on Windows) loads without QML errors.
  QQmlComponent trayComp(&m_engine, QUrl(QStringLiteral("qrc:/qml/components/TrayContextMenu.qml")));
  QVERIFY2(!trayComp.isError(), qPrintable(trayComp.errorString()));
  std::unique_ptr<QObject> trayMenu(trayComp.create());
  QVERIFY2(trayMenu, "TrayContextMenu could not be created");
  auto *trayWin = qobject_cast<QQuickWindow *>(trayMenu.get());
  QVERIFY(trayWin);
  QCOMPARE(trayWin->isVisible(), false);
  QVERIFY(QMetaObject::invokeMethod(trayMenu.get(), "openAt", Qt::DirectConnection, Q_ARG(QVariant, 100),
                                    Q_ARG(QVariant, 100)));
  trayWin->setVisible(false);

  // Recent files recorded on AppShell (including from main-window drops) sync to the widget panel.
  m_appShell.recordRecentFiles({QStringLiteral("/tmp/demo_clip.mp4")});
  const QVariantList recent = m_appShell.recentFiles();
  QVERIFY(!recent.isEmpty() && recent.size() <= 5);
  QCOMPARE(recent.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("demo_clip.mp4"));
  QTRY_COMPARE_WITH_TIMEOUT(widget->property("panelShown").toBool(), false, 100);

  // Close confirmation prompt opens cleanly on MainWindow.
  QVERIFY(QMetaObject::invokeMethod(m_window, "requestCloseConfirmation", Qt::DirectConnection));
  QTest::qWait(80);

  QVERIFY2(checkpoint(QStringLiteral("FloatingDropWidget load")),
           "QML warnings/errors while loading the floating widget");
}

void TestQmlSmoke::cleanupTestCase() {
  qInfo().noquote() << QStringLiteral("Screenshots captured: %1/%2")
                           .arg(m_screenshots)
                           .arg(m_screenshots + m_screenshotFailures.size());
  for (const QString &path : m_screenshotPaths) {
    qInfo().noquote() << "  screenshot:" << path;
  }
  for (const QString &failure : m_screenshotFailures) {
    qWarning().noquote() << "  screenshot FAILED:" << failure;
  }

  QVERIFY2(m_screenshots >= 9, qPrintable(QStringLiteral("only %1 screenshots were captured").arg(m_screenshots)));

  // Report any QML defect that no checkpoint consumed (e.g. emitted during
  // teardown still counts).
  QVERIFY2(checkpoint(QStringLiteral("test teardown")), "QML warnings/errors emitted after the last checkpoint");

  s_instance = nullptr;
  qInstallMessageHandler(s_previousHandler);
  s_previousHandler = nullptr;
}

int main(int argc, char *argv[]) {
  // The interactive shell may export QT_QPA_PLATFORM=wayland; force the
  // offscreen software stack unless the caller picked something explicit.
  const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
  if (platform.isEmpty() || platform == "wayland") {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) {
    qputenv("QT_QUICK_BACKEND", "software");
  }

  QQuickStyle::setStyle(QStringLiteral("Basic"));
  QApplication app(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("FFChan"));
  QCoreApplication::setOrganizationName(QStringLiteral("FFChan"));

  TestQmlSmoke test;
  return QTest::qExec(&test, argc, argv);
}

#include "tst_qml_smoke.moc"
