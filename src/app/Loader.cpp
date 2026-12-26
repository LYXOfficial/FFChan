#include "app/Loader.h"
#include "app/AppShell.h"
#include "app/FaIconRegistry.h"
#include "app/Settings.h"
#include "app/SettingsBridge.h"
#include "core/Sysfetch.h"
#include "core/TaskQueueManager.h"
#include "core/ThemeManager.h"
#include "core/AppPaths.h"
#include "core/Translator.h"
#include "services/CodeShotService.h"
#include "services/TextCodecService.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"
#include "services/LinuxFFmpegSetup.h"
#include "QtAwesome.h"
#include "QtAwesomeQuickImageProvider.h"

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QLibraryInfo>
#include <QTranslator>
#include <QFile>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMouseEvent>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>

#ifdef Q_OS_MAC
#include "app/MacWindowTweaks.h"
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <functional>
#include <memory>
#include <utility>

namespace FFChan {

namespace {

QQuickItem *deepestVisibleItemAt(QQuickItem *root, const QPointF &scenePos) {
  if (!root || !root->isVisible() || !root->isEnabled())
    return nullptr;
  const QList<QQuickItem *> children = root->childItems();
  for (qsizetype i = children.size() - 1; i >= 0; --i) {
    QQuickItem *child = children.at(i);
    if (!child || !child->isVisible() || child->opacity() <= 0.0)
      continue;
    const QPointF childPos = child->mapFromScene(scenePos);
    if (!child->contains(childPos))
      continue;
    if (QQuickItem *nested = deepestVisibleItemAt(child, scenePos))
      return nested;
    return child;
  }
  return root;
}

// Raises Qt Quick Flickable's default maximumFlickVelocity (2500 px/s) on the
// first wheel event over any scrollable container so rapid desktop wheel spins
// glide smoothly down long pages without intercepting or blocking events.
class FlickableWheelTuner final : public QObject {
public:
  explicit FlickableWheelTuner(QObject *parent) : QObject(parent) {}

protected:
  bool eventFilter(QObject *watched, QEvent *event) override {
    if (event->type() != QEvent::Wheel)
      return false;
    auto *window = qobject_cast<QQuickWindow *>(watched);
    if (!window || !window->contentItem())
      return false;
    const auto *wheel = static_cast<QWheelEvent *>(event);
    QQuickItem *item = deepestVisibleItemAt(window->contentItem(), wheel->position());
    while (item) {
      if (item->inherits("QQuickFlickable") && item->property("interactive").toBool() &&
          !item->property("_ffchanWheelTuned").toBool()) {
        item->setProperty("_ffchanWheelTuned", true);
        item->setProperty("pixelAligned", true);
        if (item->property("maximumFlickVelocity").toDouble() < 3800.0)
          item->setProperty("maximumFlickVelocity", 4000.0);
      }
      item = item->parentItem();
    }
    return false;
  }
};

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

// Payload of the second-instance channel: the first line is "activate" or
// "open <action>", every following line is one file path.
QByteArray buildActivationPayload(const ShellCli::Request &request) {
  QByteArray payload = request.files.isEmpty() ? QByteArrayLiteral("activate\n")
                                               : QByteArrayLiteral("open ") + request.action.toUtf8() + '\n';
  for (const QString &path : request.files)
    payload += path.toUtf8() + '\n';
  return payload;
}

void handleActivationRequest(const QByteArray &payload, AppShell &shell) {
  const QList<QByteArray> lines = payload.split('\n');
  const QString command = QString::fromUtf8(lines.value(0)).trimmed();
  QStringList paths;
  for (int i = 1; i < lines.size(); ++i) {
    const QString path = QString::fromUtf8(lines.at(i)).trimmed();
    if (!path.isEmpty())
      paths.append(path);
  }
  if (command.startsWith(QLatin1String("open")))
    shell.openFiles(paths, command.mid(4).trimmed());
  else
    shell.showMainWindow();
}

// Collects one second-instance request. The payload is handled as soon as the
// peer disconnects; a fast client (write + disconnect) can finish before this
// socket is handed out, so already-buffered data and an already-closed
// connection are both checked explicitly instead of relying on the signals.
void serveActivationConnection(QLocalSocket *socket, AppShell &shell) {
  auto buffer = std::make_shared<QByteArray>();
  auto handled = std::make_shared<bool>(false);
  auto *idle = new QTimer(socket);
  idle->setSingleShot(true);
  idle->setInterval(1000); // a client that never disconnects must not hang the request

  const auto finish = [socket, buffer, handled, &shell]() {
    if (*handled)
      return;
    *handled = true;
    buffer->append(socket->readAll());
    handleActivationRequest(*buffer, shell);
    socket->deleteLater();
  };

  QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket, buffer, idle]() {
    buffer->append(socket->readAll());
    idle->start(); // restart on every chunk: the payload may span several reads
  });
  QObject::connect(socket, &QLocalSocket::disconnected, socket, finish);
  QObject::connect(idle, &QTimer::timeout, socket, finish);

  buffer->append(socket->readAll());
  if (socket->state() == QLocalSocket::UnconnectedState)
    finish();
  else if (!buffer->isEmpty())
    idle->start();
}

// Answers the second process' activation request by raising this window and
// opening the files it was launched with (Explorer context menu, "open with").
void startActivationServer(QLocalServer &server, AppShell &shell) {
  if (!singleInstanceEnabled())
    return;
  const QString name = instanceServerName();
  QLocalServer::removeServer(name);
  if (!server.listen(name)) {
    qWarning() << "FFChan: cannot start single-instance activation server" << server.errorString();
    return;
  }
  QObject::connect(&server, &QLocalServer::newConnection, &server, [&server, &shell]() {
    while (QLocalSocket *socket = server.nextPendingConnection())
      serveActivationConnection(socket, shell);
  });
}

// Qt's own strings (file chooser, message boxes, standard buttons) come from
// the qtbase catalogue, which this app never installed — that is why the file
// picker stayed English while the rest of the UI followed the chosen language.
// The catalogue follows the app language, not the system locale.
QTranslator *g_qtTranslator = nullptr;

void installQtTranslation(const QString &locale) {
  if (g_qtTranslator) {
    QCoreApplication::removeTranslator(g_qtTranslator);
    delete g_qtTranslator;
    g_qtTranslator = nullptr;
  }
  if (locale.isEmpty())
    return;
  auto *candidate = new QTranslator(QCoreApplication::instance());
  const QStringList dirs = {QLibraryInfo::path(QLibraryInfo::TranslationsPath),
                            QCoreApplication::applicationDirPath() + QStringLiteral("/translations"),
                            QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/translations")};
  bool loaded = false;
  for (const QString &dir : dirs) {
    if (candidate->load(QStringLiteral("qtbase_") + locale, dir) ||
        candidate->load(QStringLiteral("qt_") + locale, dir)) {
      loaded = true;
      break;
    }
  }
  if (!loaded) {
    // Missing catalogue is not fatal (Qt falls back to English), but it is
    // worth seeing when a deployment forgot to ship the translations.
    qWarning() << "Loader: Qt translation catalogue not found for" << locale;
    delete candidate;
    return;
  }
  QCoreApplication::installTranslator(candidate);
  g_qtTranslator = candidate;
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

// See dispatchFileOpen(): files that arrive before the shell exists wait here.
QStringList &pendingFileOpens() {
  static QStringList paths;
  return paths;
}

std::function<void(const QStringList &)> &fileOpenHandler() {
  static std::function<void(const QStringList &)> handler;
  return handler;
}

// Installs the Finder relay for the lifetime of the engine. A QFileOpenEvent
// can only be user-visible after the event loop starts, but the handler must
// still be dropped before AppShell dies, so the relay is RAII.
class FileOpenHandlerGuard {
public:
  explicit FileOpenHandlerGuard(std::function<void(const QStringList &)> handler) {
    fileOpenHandler() = std::move(handler);
  }
  ~FileOpenHandlerGuard() { fileOpenHandler() = nullptr; }
  FileOpenHandlerGuard(const FileOpenHandlerGuard &) = delete;
  FileOpenHandlerGuard &operator=(const FileOpenHandlerGuard &) = delete;
};

} // namespace

void dispatchFileOpen(const QStringList &paths) {
  if (paths.isEmpty())
    return;
  if (fileOpenHandler()) {
    fileOpenHandler()(paths);
    return;
  }
  pendingFileOpens() += paths;
}

void setFileOpenHandler(std::function<void(const QStringList &)> handler) {
  fileOpenHandler() = std::move(handler);
}

QStringList takePendingFileOpens() {
  QStringList paths;
  paths.swap(pendingFileOpens());
  return paths;
}

bool requestRunningInstance(const ShellCli::Request &request) {
  if (!singleInstanceEnabled())
    return false;
#ifdef Q_OS_WIN
  // Let the already-running instance raise its window above Explorer when
  // activated from a context menu or shortcut launch that exits immediately.
  AllowSetForegroundWindow(ASFW_ANY);
#endif
  QLocalSocket socket;
  socket.connectToServer(instanceServerName());
  if (!socket.waitForConnected(500))
    return false;
  socket.write(buildActivationPayload(request));
  socket.flush();
  socket.waitForBytesWritten(300);
  socket.disconnectFromServer();
  // Give the running instance a moment to read the payload before this process
  // (and the socket) goes away.
  if (socket.state() != QLocalSocket::UnconnectedState)
    socket.waitForDisconnected(200);
  return true;
}

bool prepareSettings(const QString &cfgPath) {
  const bool existed = QFile::exists(cfgPath);
  initializeSettings(cfgPath);
  return existed;
}

int initializeAndRunEngine(const ShellCli::Request &request) {
  // Files macOS delivered before the event loop started (double-click in
  // Finder, Dock drop, "Open With") join the startup request, exactly like the
  // argv paths the other platforms pass in.
  ShellCli::Request startupRequest = request;
  startupRequest.files += takePendingFileOpens();

  // Snapshot untouched OS palette accent/highlight before settings or
  // ThemeManager ever override QGuiApplication::palette().
  Sysfetch::captureInitialSystemAppearance();

  const QString cfgPath = AppPaths::configFilePath();
  const bool configExisted = prepareSettings(cfgPath);

  int exitCode = -1;
  {
    // Services are declared before the QML engine (which is declared last), so
    // the engine and its image providers are destroyed *before* the services
    // they point at. Declaring the engine first would leave it alive during
    // service destruction (latent use-after-free).
    Translator translator;
    const QString initialLanguage = sanitizeLanguage(translator, getSetting("language", "zh_CN"));
    translator.setLocale(initialLanguage);
    installQtTranslation(initialLanguage);

    Sysfetch sysfetch;
    SettingsBridge settingsBridge;

    ThemeManager themeManager;
    applyTheme(themeManager, sysfetch);

    FFmpegService ffmpegService;
    // refreshVersion() also runs the hardware-capability probe: it spawns
    // FFmpeg once per compiled hardware encoder and test-encodes a frame to
    // see whether the session really opens. On macOS a rejected VideoToolbox
    // session (e.g. -12903 on unsupported GPUs) costs seconds per encoder and
    // used to hold up the first frame, which made startup feel much slower than
    // the Linux/Windows builds. Resolve it right after the event loop starts so
    // the window paints first and the capability lists fill in behind it.
    QTimer::singleShot(250, &ffmpegService, [&ffmpegService] {
      ffmpegService.refreshVersion();
    });
    QObject::connect(&ffmpegService, &FFmpegService::hwEncodersChanged, &ffmpegService,
                     [&ffmpegService] { ffmpegService.applyPlaybackHwDecode(ffmpegService.hwAccelAvailable()); });

    ImageService imageService;
    CodeShotService codeShotService;
    TextCodecService textCodecService;
    DocumentService docService;
    LinuxFFmpegSetup linuxFFmpegSetup;

    TaskQueueManager taskQueue(&ffmpegService, &imageService, &docService);
    taskQueue.initHistory(AppPaths::historyFilePath(), getSettingBool("history/enabled", false));
    taskQueue.setOverwriteWarnEnabled(getSettingBool("overwrite/warn", true));
    taskQueue.setMaxConcurrency(getSettingInt("queue/concurrency", 2, 1, 8));

    // AppShell outlives |engine| so QML tear-down never reads a null appShell
    // context property; the guard below tears down shell-owned QML windows
    // (floating widget, drag ghost, tray menu) before |engine| is destroyed.
    AppShell appShell(&translator);
    QQmlApplicationEngine engine; // destroyed before appShell and services
    struct ShellUiGuard {
      AppShell &shell;
      ~ShellUiGuard() { shell.shutdown(); }
    } shellUiGuard{appShell};
#ifdef Q_OS_MAC
    struct ReopenHandlerGuard {
      ~ReopenHandlerGuard() { mac::installReopenHandler({}); }
    } reopenHandlerGuard;
    QPointer<QQuickWindow> alreadyRunningDialog;
#endif
    registerCommonContext(engine, translator, themeManager, sysfetch);
    engine.rootContext()->setContextProperty("settings", &settingsBridge);
    engine.rootContext()->setContextProperty("ffmpeg", &ffmpegService);
    engine.rootContext()->setContextProperty("imageService", &imageService);
    engine.addImageProvider("imgpreview", new ImagePreviewProvider(&imageService));
    engine.rootContext()->setContextProperty("codeShot", &codeShotService);
    engine.rootContext()->setContextProperty("textCodec", &textCodecService);
    engine.addImageProvider("codeshot", new CodeShotPreviewProvider(&codeShotService));
    engine.rootContext()->setContextProperty("docService", &docService);
    engine.rootContext()->setContextProperty("linuxFFmpegSetup", &linuxFFmpegSetup);
    engine.rootContext()->setContextProperty("taskQueue", &taskQueue);
    engine.rootContext()->setContextProperty("appShell", &appShell);

    // FontAwesome icon provider + GPU glyph registry (FaIcon renders directly
    // as distance-field Text glyphs so theme switches never re-rasterize pixmaps).
    fa::QtAwesome *awesome = new fa::QtAwesome(qApp);
    awesome->initFontAwesome();
    auto *faIcons = new FaIconRegistry(awesome, qApp);
    engine.rootContext()->setContextProperty("faIcons", faIcons);
    engine.addImageProvider("fa", new QtAwesomeQuickImageProvider(awesome));

    QObject::connect(
        &settingsBridge, &SettingsBridge::settingChanged,
        [&translator, &themeManager, &ffmpegService, &taskQueue](const QString &key, const QVariant &value) {
          if (key == "language") {
            const QString chosen = sanitizeLanguage(translator, value.toString());
            translator.setLocale(chosen);
            installQtTranslation(chosen);
          } else if (key == "theme/color") {
            themeManager.setColor(QColor(value.toString()));
          } else if (key == "theme/mode") {
            themeManager.setMode(value.toString());
          } else if (key == "ffmpeg-path" || key == "ffmpeg/user-choice") {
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
    // Smooth native mouse-wheel flick ceiling without blocking WheelHandlers.
    qApp->installEventFilter(new FlickableWheelTuner(qApp));

    // Tray / floating widget / command-line files. Started before the QML is
    // loaded so MainWindow can attach itself and consume the startup request.
    appShell.setStartupRequest(startupRequest.files, startupRequest.action, startupRequest.hidden);
    appShell.start(engine, &settingsBridge, &taskQueue);

    // Finder keeps sending files to this process for as long as it runs: hand
    // them to the live shell instead of the startup request. Anything that
    // arrived while the engine was still booting is delivered right after the
    // handler is in place, so nothing is dropped.
    FileOpenHandlerGuard fileOpenGuard([&appShell](const QStringList &paths) {
      if (paths.isEmpty())
        appShell.showMainWindow();
      else
        appShell.openFiles(paths);
    });
    const QStringList lateFileOpens = takePendingFileOpens();
    if (!lateFileOpens.isEmpty())
      appShell.openFiles(lateFileOpens);

    if (configExisted) {
      engine.load(QUrl(QStringLiteral("qrc:/qml/MainWindow.qml")));
    } else {
      engine.load(QUrl(QStringLiteral("qrc:/qml/Wizard.qml")));
    }

    if (engine.rootObjects().isEmpty()) {
      return -1;
    }

    // Activation channel for the second instance (declared after the shell so
    // it is destroyed before it).
    QLocalServer activationServer;
    startActivationServer(activationServer, appShell);

#ifdef Q_OS_MAC
    // LaunchServices never spawns a second process for a running bundle:
    // Dock icon clicks and Finder double-clicks both deliver a reopen event
    // to this process. Dock clicks simply raise/restore the existing window;
    // Finder / LaunchServices duplicate launches also show the already-running
    // dialog (mirroring the lock path on the other platforms).
    if (QGuiApplication::platformName() == QLatin1String("cocoa")) {
      mac::installReopenHandler([&engine, &appShell, &alreadyRunningDialog](bool fromDock) {
        // Run after AppKit finishes the reopen AppleEvent; creating and
        // stacking a new NSWindow inside the delegate callback leaves it
        // un-ordered on screen.
        QTimer::singleShot(0, &engine, [&engine, &appShell, &alreadyRunningDialog, fromDock]() {
          appShell.showMainWindow();
          if (fromDock)
            return;
          if (!alreadyRunningDialog) {
            QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qml/SingleInstanceDialog.qml")));
            QObject *root = component.create();
            if (!root) {
              qWarning() << "FFChan: cannot create already-running dialog" << component.errorString();
              return;
            }
            // Button / Esc / Return close only the dialog here; the standalone
            // second-process dialog keeps the default (true) and quits itself.
            root->setProperty("standalone", false);
            alreadyRunningDialog = qobject_cast<QQuickWindow *>(root);
            if (!alreadyRunningDialog) {
              delete root;
              return;
            }
          }
          if (alreadyRunningDialog->visibility() == QWindow::Minimized)
            alreadyRunningDialog->showNormal();
          else
            alreadyRunningDialog->show();
          alreadyRunningDialog->raise();
          alreadyRunningDialog->requestActivate();
        });
      });
    }
#endif

    exitCode = QCoreApplication::exec();
#ifdef Q_OS_MAC
    if (alreadyRunningDialog)
      delete alreadyRunningDialog.data();
#endif
  }
  return exitCode;
}

int runSingleInstanceDialog() {
  // Snapshot untouched OS palette accent/highlight before settings or
  // ThemeManager ever override QGuiApplication::palette().
  Sysfetch::captureInitialSystemAppearance();

  const QString cfgPath = AppPaths::configFilePath();
  prepareSettings(cfgPath);

  int exitCode = 0;
  {
    Translator translator;
    const QString initialLanguage = sanitizeLanguage(translator, getSetting("language", "zh_CN"));
    translator.setLocale(initialLanguage);
    installQtTranslation(initialLanguage);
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
