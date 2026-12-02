#include "app/Loader.h"
#include "app/Settings.h"
#include "app/SettingsBridge.h"
#include "core/Sysfetch.h"
#include "core/TaskQueueManager.h"
#include "core/ThemeManager.h"
#include "core/AppPaths.h"
#include "core/Translator.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"
#include "services/LinuxFFmpegSetup.h"
#include "QtAwesome.h"
#include "QtAwesomeQuickImageProvider.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlContext>
#include <QUrl>

namespace FFChan {

bool loadConfigIfExists(const QString &cfgPath, QSettings &settings) {
  if (!QFile::exists(cfgPath)) return false;
  FFChan::SettingsManager manager;
  return manager.loadYaml(cfgPath, settings);
}

bool prepareSettings(const QString &cfgPath) {
  bool existed = QFile::exists(cfgPath);
  initializeSettings(cfgPath);
  return existed;
}

bool prepareEngine(QQmlApplicationEngine &engine) {
  const QString cfgPath = AppPaths::configFilePath();
  bool existed = prepareSettings(cfgPath);
  if (existed) {
    engine.load(QUrl(QStringLiteral("qrc:/qml/MainWindow.qml")));
  } else {
    engine.load(QUrl(QStringLiteral("qrc:/qml/Wizard.qml")));
  }
  return !engine.rootObjects().isEmpty();
}

int initializeAndRunEngine() {
  const QString cfgPath = AppPaths::configFilePath();
  const bool configExisted = prepareSettings(cfgPath);

  QQmlApplicationEngine engine;

  // Core services
  Translator translator;
  translator.setLocale(getSetting("language", "zh_CN"));
  engine.rootContext()->setContextProperty(
      "appVersion", QStringLiteral(FFCHAN_VERSION_STRING));
  engine.rootContext()->setContextProperty("i18n", &translator);

  Sysfetch sysfetch;
  engine.rootContext()->setContextProperty("sysfetch", &sysfetch);

  SettingsBridge settingsBridge;
  engine.rootContext()->setContextProperty("settings", &settingsBridge);

  ThemeManager themeManager;
  themeManager.setColor(QColor(getSetting("theme/color", "#f5b1c3")));
  themeManager.setMode(getSetting("theme/mode", "auto"));
  themeManager.applyTheme();
  engine.rootContext()->setContextProperty("theme", &themeManager);

  // Domain services
  FFmpegService ffmpegService;
  ffmpegService.refreshVersion();
  ffmpegService.applyPlaybackHwDecode(ffmpegService.hwAccelAvailable());
  engine.rootContext()->setContextProperty("ffmpeg", &ffmpegService);

  ImageService imageService;
  engine.rootContext()->setContextProperty("imageService", &imageService);
  engine.addImageProvider("imgpreview", new ImagePreviewProvider(&imageService));

  DocumentService docService;
  engine.rootContext()->setContextProperty("docService", &docService);

  LinuxFFmpegSetup linuxFFmpegSetup;
  engine.rootContext()->setContextProperty("linuxFFmpegSetup", &linuxFFmpegSetup);

  // Global task queue
  TaskQueueManager taskQueue(&ffmpegService, &imageService, &docService);
  taskQueue.initHistory(AppPaths::historyFilePath(),
                        getSetting("history/enabled", "false") == "true");
  taskQueue.setOverwriteWarnEnabled(getSetting("overwrite/warn", "true") == "true");
  taskQueue.setMaxConcurrency(getSetting("queue/concurrency", "2").toInt());
  engine.rootContext()->setContextProperty("taskQueue", &taskQueue);

  // FontAwesome icon provider
  fa::QtAwesome *awesome = new fa::QtAwesome(qApp);
  awesome->initFontAwesome();
  engine.addImageProvider("fa", new QtAwesomeQuickImageProvider(awesome));

  QObject::connect(
      &settingsBridge, &SettingsBridge::settingChanged,
      [&translator, &themeManager, &ffmpegService, &taskQueue](const QString &key,
                                                              const QVariant &value) {
        if (key == "language") {
          translator.setLocale(value.toString());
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
          taskQueue.setMaxConcurrency(value.toInt());
        }
      });

  if (configExisted) {
    engine.load(QUrl(QStringLiteral("qrc:/qml/MainWindow.qml")));
  } else {
    engine.load(QUrl(QStringLiteral("qrc:/qml/Wizard.qml")));
  }

  if (engine.rootObjects().isEmpty()) {
    return -1;
  }

  return QCoreApplication::exec();
}

} // namespace FFChan
