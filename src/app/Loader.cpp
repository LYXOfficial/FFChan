#include "app/Loader.h"
#include "app/Settings.h"
#include "app/SettingsBridge.h"
#include "core/Sysfetch.h"
#include "core/TaskQueueManager.h"
#include "core/ThemeManager.h"
#include "core/AppPaths.h"
#include "core/Translator.h"
#include "services/CodeShotService.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"
#include "services/LinuxFFmpegSetup.h"
#include "QtAwesome.h"
#include "QtAwesomeQuickImageProvider.h"

#include <QDir>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMouseEvent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QUrl>

namespace FFChan {

namespace {

// Clicking anywhere outside a text editor must end its editing session. Qt Quick
// Controls only moves focus when the click lands on another focusable control,
// so clicking a card/blank canvas leaves the caret blinking in the old field.
class TextFocusDismisser final : public QObject {
public:
  explicit TextFocusDismisser(QObject *parent) : QObject(parent) {}

protected:
  bool eventFilter(QObject *watched, QEvent *event) override {
    if (event->type() != QEvent::MouseButtonPress)
      return false;
    auto *window = qobject_cast<QQuickWindow *>(watched);
    if (!window)
      return false;
    QQuickItem *focus = window->activeFocusItem();
    if (!focus || (!focus->inherits("QQuickTextInput") && !focus->inherits("QQuickTextEdit")))
      return false;

    auto *mouse = static_cast<QMouseEvent *>(event);
    const QPointF pos = mouse->position();
    QQuickItem *hit = window->contentItem()->childAt(pos.x(), pos.y());
    QQuickItem *control = focus->parentItem();
    for (QQuickItem *item = hit; item; item = item->parentItem()) {
      // Presses inside the editor (caret, selection) or its control (padding,
      // clear button) keep focus.
      if (item == focus || item == control)
        return false;
      // A popup (context menu, queue flyout, combo list) manages its own focus;
      // closing it returns control to the editor.
      if (QByteArray(item->metaObject()->className()).contains("PopupItem"))
        return false;
    }
    focus->setFocus(false);
    return false;
  }
};

bool singleInstanceEnabled() {
  return qEnvironmentVariable("QT_QPA_PLATFORM") != QLatin1String("offscreen") &&
         !qEnvironmentVariableIsSet("FFCHAN_ALLOW_MULTI_INSTANCE");
}

// Separate activation channel per config directory: portable copies sharing the
// same FFCHAN_CONFIG_DIR talk to each other, different ones stay independent.
QString instanceServerName() {
  return QStringLiteral("ffchan-activate-%1").arg(static_cast<qulonglong>(qHash(AppPaths::dataDirectory())));
}

void raiseMainWindow(QQmlApplicationEngine &engine) {
  if (engine.rootObjects().isEmpty())
    return;
  auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
  if (!window)
    return;
  if (window->visibility() == QWindow::Minimized)
    window->showNormal();
  if (!window->isVisible())
    window->show();
  window->raise();
  window->requestActivate();
}

// Answers the second process' activation request by raising this window. The
// second process also shows the "already running" dialog as a reminder, so the
// handshake itself is fire-and-forget.
void startActivationServer(QLocalServer &server, QQmlApplicationEngine &engine) {
  if (!singleInstanceEnabled())
    return;
  const QString name = instanceServerName();
  QLocalServer::removeServer(name);
  if (!server.listen(name)) {
    qWarning() << "FFChan: cannot start single-instance activation server" << server.errorString();
    return;
  }
  QObject::connect(&server, &QLocalServer::newConnection, &engine, [&server, &engine]() {
    while (QLocalSocket *socket = server.nextPendingConnection()) {
      QObject::connect(socket, &QLocalSocket::disconnected, socket, &QLocalSocket::deleteLater);
      socket->readAll();
      raiseMainWindow(engine);
      socket->disconnectFromServer();
    }
  });
}

QString sanitizeLanguage(const Translator &translator, const QString &language) {
  const QStringList available = translator.availableLocales();
  if (available.contains(language))
    return language;
  // An unsupported language would leave every UI string as its raw key.
  return available.contains(QStringLiteral("zh_CN")) ? QStringLiteral("zh_CN") : available.value(0);
}

void registerCommonContext(QQmlApplicationEngine &engine, Translator &translator, ThemeManager &themeManager,
                           Sysfetch &sysfetch) {
  engine.rootContext()->setContextProperty("appVersion", QStringLiteral(FFCHAN_VERSION_STRING));
  engine.rootContext()->setContextProperty("i18n", &translator);
  engine.rootContext()->setContextProperty("sysfetch", &sysfetch);
  engine.rootContext()->setContextProperty("theme", &themeManager);
}

void applyTheme(ThemeManager &themeManager, Sysfetch &sysfetch) {
  const QString savedColor = getSetting("theme/color");
  QColor initialColor =
      (!savedColor.isEmpty() && QColor(savedColor).isValid()) ? QColor(savedColor) : sysfetch.getSystemThemeColor();
  if (!initialColor.isValid())
    initialColor = QColor("#f5b1c3");
  themeManager.setColor(initialColor);
  themeManager.setMode(getSetting("theme/mode", "auto"));
  themeManager.applyTheme();
}

} // namespace

bool activateRunningInstance() {
  if (!singleInstanceEnabled())
    return false;
  QLocalSocket socket;
  socket.connectToServer(instanceServerName());
  if (!socket.waitForConnected(500))
    return false;
  socket.write("activate\n");
  socket.flush();
  socket.waitForBytesWritten(300);
  socket.disconnectFromServer();
  return true;
}

bool prepareSettings(const QString &cfgPath) {
  const bool existed = QFile::exists(cfgPath);
  initializeSettings(cfgPath);
  return existed;
}

int initializeAndRunEngine() {
  const QString cfgPath = AppPaths::configFilePath();
  const bool configExisted = prepareSettings(cfgPath);

  int exitCode = -1;
  {
    // Services are declared before the QML engine (which is declared last), so
    // the engine and its image providers are destroyed *before* the services
    // they point at. Declaring the engine first would leave it alive during
    // service destruction (latent use-after-free).
    Translator translator;
    translator.setLocale(sanitizeLanguage(translator, getSetting("language", "zh_CN")));

    Sysfetch sysfetch;
    SettingsBridge settingsBridge;

    ThemeManager themeManager;
    applyTheme(themeManager, sysfetch);

    FFmpegService ffmpegService;
    ffmpegService.refreshVersion();
    ffmpegService.applyPlaybackHwDecode(ffmpegService.hwAccelAvailable());

    ImageService imageService;
    CodeShotService codeShotService;
    DocumentService docService;
    LinuxFFmpegSetup linuxFFmpegSetup;

    TaskQueueManager taskQueue(&ffmpegService, &imageService, &docService);
    taskQueue.initHistory(AppPaths::historyFilePath(), getSettingBool("history/enabled", false));
    taskQueue.setOverwriteWarnEnabled(getSettingBool("overwrite/warn", true));
    taskQueue.setMaxConcurrency(getSettingInt("queue/concurrency", 2, 1, 8));

    QQmlApplicationEngine engine; // destroyed before the services above
    registerCommonContext(engine, translator, themeManager, sysfetch);
    engine.rootContext()->setContextProperty("settings", &settingsBridge);
    engine.rootContext()->setContextProperty("ffmpeg", &ffmpegService);
    engine.rootContext()->setContextProperty("imageService", &imageService);
    engine.addImageProvider("imgpreview", new ImagePreviewProvider(&imageService));
    engine.rootContext()->setContextProperty("codeShot", &codeShotService);
    engine.addImageProvider("codeshot", new CodeShotPreviewProvider(&codeShotService));
    engine.rootContext()->setContextProperty("docService", &docService);
    engine.rootContext()->setContextProperty("linuxFFmpegSetup", &linuxFFmpegSetup);
    engine.rootContext()->setContextProperty("taskQueue", &taskQueue);

    // FontAwesome icon provider
    fa::QtAwesome *awesome = new fa::QtAwesome(qApp);
    awesome->initFontAwesome();
    engine.addImageProvider("fa", new QtAwesomeQuickImageProvider(awesome));

    QObject::connect(
        &settingsBridge, &SettingsBridge::settingChanged,
        [&translator, &themeManager, &ffmpegService, &taskQueue](const QString &key, const QVariant &value) {
          if (key == "language") {
            translator.setLocale(sanitizeLanguage(translator, value.toString()));
          } else if (key == "theme/color") {
            themeManager.setColor(QColor(value.toString()));
          } else if (key == "theme/mode") {
            themeManager.setMode(value.toString());
          } else if (key == "ffmpeg-path" || key == "ffmpeg/use-bundled") {
            ffmpegService.refreshVersion();
            ffmpegService.applyPlaybackHwDecode(ffmpegService.hwAccelAvailable());
          } else if (key == "ffmpeg/hwaccel") {
            ffmpegService.applyPlaybackHwDecode(ffmpegService.hwAccelAvailable());
          } else if (key == "queue/concurrency") {
            taskQueue.setMaxConcurrency(getSettingInt("queue/concurrency", 2, 1, 8));
          } else if (key == "overwrite/warn") {
            taskQueue.setOverwriteWarnEnabled(getSettingBool("overwrite/warn", true));
          } else if (key == "history/enabled") {
            taskQueue.setHistoryEnabled(getSettingBool("history/enabled", false));
          }
        });

    // Dismiss text-editing focus when the user clicks outside an editor.
    qApp->installEventFilter(new TextFocusDismisser(qApp));

    if (configExisted) {
      engine.load(QUrl(QStringLiteral("qrc:/qml/MainWindow.qml")));
    } else {
      engine.load(QUrl(QStringLiteral("qrc:/qml/Wizard.qml")));
    }

    if (engine.rootObjects().isEmpty()) {
      return -1;
    }

    // Activation channel for the second instance (declared after the engine so
    // it is destroyed before it).
    QLocalServer activationServer;
    startActivationServer(activationServer, engine);

    exitCode = QCoreApplication::exec();
  }
  return exitCode;
}

int runSingleInstanceDialog() {
  const QString cfgPath = AppPaths::configFilePath();
  prepareSettings(cfgPath);

  int exitCode = 0;
  {
    Translator translator;
    translator.setLocale(sanitizeLanguage(translator, getSetting("language", "zh_CN")));
    Sysfetch sysfetch;
    ThemeManager themeManager;
    applyTheme(themeManager, sysfetch);

    QQmlApplicationEngine engine;
    registerCommonContext(engine, translator, themeManager, sysfetch);

    engine.load(QUrl(QStringLiteral("qrc:/qml/SingleInstanceDialog.qml")));
    if (engine.rootObjects().isEmpty())
      return 0;
    exitCode = QCoreApplication::exec();
  }
  return exitCode;
}

} // namespace FFChan
