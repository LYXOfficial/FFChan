
// Settings.cpp — implementation
#include "app/Settings.h"
#include "core/AppPaths.h"
#include "core/Sysfetch.h"
#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QSaveFile>
#include <yaml-cpp/yaml.h>

#include <string>

namespace FFChan {

namespace {

QRecursiveMutex g_mutex;
QSettings *g_settings = nullptr;
QString g_configPath;

// Plain constexpr C strings: a namespace-scope QStringList would be a
// dynamically-initialized global that may throw during static init.
constexpr const char *kBoolSettingKeys[]{
    "history/enabled", "overwrite/warn", "open/clear-params", "open/confirm-clear", "ffmpeg/use-bundled",
};

// Transparency checkerboard palettes for the picture workbench: one pair of
// colours per light/dark theme. Stored as #rrggbb strings.
struct CheckerColorDefault {
  const char *key;
  const char *value;
};
constexpr CheckerColorDefault kCheckerColorDefaults[]{
    {"checker/light-base", "#FFFFFF"},
    {"checker/light-alt", "#E8ECF4"},
    {"checker/dark-base", "#2A2D36"},
    {"checker/dark-alt", "#333743"},
};

QString normalizedCheckerColor(const QString &raw, const char *fallback) {
  const QColor color = QColor::fromString(raw.trimmed());
  if (color.isValid())
    return color.name(QColor::HexRgb);
  return QString::fromLatin1(fallback);
}

bool isBoolSettingKey(const QString &key) {
  for (const char *candidate : kBoolSettingKeys) {
    if (key == QLatin1String(candidate))
      return true;
  }
  return false;
}

QString boolToString(bool value) { return value ? QStringLiteral("true") : QStringLiteral("false"); }

// Accept "true/1/yes/on" case-insensitively (the old `== "true"` checks did not).
bool parseBoolSetting(const QString &raw, bool defaultValue) {
  const QString v = raw.trimmed().toLower();
  if (v.isEmpty())
    return defaultValue;
  if (v == QLatin1String("true") || v == QLatin1String("1") || v == QLatin1String("yes") || v == QLatin1String("on")) {
    return true;
  }
  if (v == QLatin1String("false") || v == QLatin1String("0") || v == QLatin1String("no") || v == QLatin1String("off")) {
    return false;
  }
  return defaultValue;
}

QString sanitizedYamlScalar(const YAML::Node &node) {
  if (!node || !node.IsScalar())
    return QString();
  try {
    return QString::fromStdString(node.as<std::string>()).trimmed();
  } catch (const YAML::Exception &) {
    return QString();
  }
}

void writeBoolSetting(QSettings &settings, const QString &key, const QString &raw, bool defaultValue) {
  settings.setValue(key, boolToString(parseBoolSetting(raw, defaultValue)));
}

// Normalize the in-memory store after loading so a malformed value can never
// reach the UI/queue as-is.
void normalizeSettings(QSettings &settings) {
  for (const char *candidate : kBoolSettingKeys) {
    const QString key = QString::fromLatin1(candidate);
    const bool defaultValue = key != QLatin1String("history/enabled");
    const QString raw = settings.value(key, boolToString(defaultValue)).toString();
    writeBoolSetting(settings, key, raw, defaultValue);
  }

  bool ok = false;
  int concurrency = settings.value(QStringLiteral("queue/concurrency")).toString().toInt(&ok);
  if (!ok)
    concurrency = 2;
  concurrency = qBound(1, concurrency, 8);
  settings.setValue(QStringLiteral("queue/concurrency"), QString::number(concurrency));

  QString language = settings.value(QStringLiteral("language")).toString().trimmed();
  if (language.isEmpty())
    language = QStringLiteral("zh_CN");
  settings.setValue(QStringLiteral("language"), language);

  QString mode = settings.value(QStringLiteral("theme/mode")).toString().trimmed();
  if (mode != QLatin1String("auto") && mode != QLatin1String("light") && mode != QLatin1String("dark")) {
    mode = QStringLiteral("auto");
  }
  settings.setValue(QStringLiteral("theme/mode"), mode);

  for (const CheckerColorDefault &entry : kCheckerColorDefaults) {
    const QString key = QString::fromLatin1(entry.key);
    settings.setValue(key, normalizedCheckerColor(settings.value(key, QString::fromLatin1(entry.value)).toString(),
                                                  entry.value));
  }

  // A configured ffmpeg path that no longer exists (config copied from another
  // machine, deleted tool) must not disable every task: fall back to discovery.
  QString ffmpegPath = settings.value(QStringLiteral("ffmpeg-path")).toString().trimmed();
  if (!ffmpegPath.isEmpty() && !QFileInfo(ffmpegPath).isFile()) {
    qWarning() << "Settings: configured ffmpeg-path is not a file, falling back:" << ffmpegPath;
    ffmpegPath.clear();
  }
  if (ffmpegPath.isEmpty()) {
    const QStringList found = Sysfetch().getFFmpegPath();
    if (!found.isEmpty())
      ffmpegPath = found.first();
  }
  settings.setValue(QStringLiteral("ffmpeg-path"), ffmpegPath);
}

void cleanupGlobalSettings() {
  QMutexLocker locker(&g_mutex);
  if (!g_settings)
    return;
  g_settings->sync();
  delete g_settings;
  g_settings = nullptr;
}

} // namespace

void initializeSettings(const QString &configPath) {
  QMutexLocker locker(&g_mutex);
  if (g_settings)
    return;

  const QString org =
      QCoreApplication::organizationName().isEmpty() ? QStringLiteral("FFChan") : QCoreApplication::organizationName();
  const QString app =
      QCoreApplication::applicationName().isEmpty() ? QStringLiteral("FFChan") : QCoreApplication::applicationName();
  // Use IniFormat with explicit org/app fallbacks so unit tests that omit
  // organizationName() never hit QSettings::AccessError on Windows Registry.
  g_settings = new QSettings(QSettings::IniFormat, QSettings::UserScope, org, app);
  g_configPath = configPath;
  qAddPostRoutine(&cleanupGlobalSettings);

  // YAML is the single source of truth: start from a clean store so values that
  // no longer exist in ffchan_config.yaml cannot leak back from a stale
  // QSettings backend (the old code only ever set values, never cleared).
  g_settings->clear();

  // Defaults from the system when the config file does not provide them.
  g_settings->setValue("theme/color", Sysfetch().getSystemThemeColor().name());
  g_settings->setValue("theme/mode", "auto");
  {
    const QStringList found = Sysfetch().getFFmpegPath();
    g_settings->setValue("ffmpeg-path", found.isEmpty() ? QString() : found.first());
  }
  g_settings->setValue("language", QStringLiteral("zh_CN"));
  g_settings->setValue("ffmpeg/use-bundled", "true");

  SettingsManager mgr;
  bool loaded = false;
  if (QFile::exists(configPath)) {
    loaded = mgr.loadYaml(configPath, *g_settings);
    if (!loaded) {
      // Preserve the corrupt file and rebuild a fresh one instead of silently
      // running on defaults forever.
      const QString backup =
          QStringLiteral("%1.bad-%2")
              .arg(configPath, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
      if (QFile::rename(configPath, backup)) {
        qWarning() << "Settings: corrupt config backed up to" << backup;
      } else {
        qWarning() << "Settings: corrupt config could not be backed up" << configPath;
      }
    }
  }

  normalizeSettings(*g_settings);

  if (!loaded)
    mgr.saveYaml(configPath, *g_settings);
}

QSettings &globalSettings() {
  QMutexLocker locker(&g_mutex);
  if (!g_settings)
    initializeSettings(AppPaths::configFilePath());
  return *g_settings;
}

QString getSetting(const QString &key, const QString &defaultValue) {
  QMutexLocker locker(&g_mutex);
  QSettings &s = globalSettings();
  return s.value(key, defaultValue).toString();
}

bool getSettingBool(const QString &key, bool defaultValue) {
  QMutexLocker locker(&g_mutex);
  QSettings &s = globalSettings();
  const QVariant value = s.value(key);
  if (!value.isValid())
    return defaultValue;
  return parseBoolSetting(value.toString(), defaultValue);
}

int getSettingInt(const QString &key, int defaultValue, int min, int max) {
  QMutexLocker locker(&g_mutex);
  QSettings &s = globalSettings();
  bool ok = false;
  const int value = s.value(key).toString().toInt(&ok);
  if (!ok)
    return qBound(min, defaultValue, max);
  return qBound(min, value, max);
}

void setSetting(const QString &key, const QVariant &value) {
  QMutexLocker locker(&g_mutex);
  QSettings &s = globalSettings();

  QVariant normalized = value;
  const QString text = value.toString();
  if (isBoolSettingKey(key)) {
    const bool defaultValue = key != QLatin1String("history/enabled");
    normalized = boolToString(parseBoolSetting(text, defaultValue));
  } else if (key == QLatin1String("queue/concurrency")) {
    bool ok = false;
    int concurrency = text.toInt(&ok);
    if (!ok)
      concurrency = 2;
    normalized = QString::number(qBound(1, concurrency, 8));
  } else if (key == QLatin1String("language")) {
    normalized = text.trimmed();
  }
  s.setValue(key, normalized);

  if (!g_configPath.isEmpty()) {
    SettingsManager mgr;
    if (!mgr.saveYaml(g_configPath, s)) {
      qWarning() << "Settings: failed to persist" << key;
    }
  }
}

} // namespace FFChan
