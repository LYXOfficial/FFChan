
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

bool isLegacyFFChanConfig(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  const QByteArray raw = file.readAll();
  file.close();
  if (raw.trimmed().isEmpty())
    return false;

  YAML::Node root;
  try {
    root = YAML::Load(std::string(raw.constData(), static_cast<size_t>(raw.size())));
  } catch (const YAML::Exception &) {
    return false;
  }
  if (!root || !root.IsMap())
    return false;

  // Explicit marker written by saveYaml for future-proof detection.
  const QString marker = sanitizedYamlScalar(root["app"]);
  if (!marker.isEmpty() && marker.compare(QStringLiteral("FFChan"), Qt::CaseInsensitive) == 0) {
    return true;
  }

  // Or at least one FFChan-specific structured key. A random config.yaml that
  // merely contains `theme: dark` (scalar) or `language: en` is not enough.
  const YAML::Node theme = root["theme"];
  if (theme && theme.IsMap() && (theme["color"] || theme["mode"]))
    return true;
  if (root["ffmpeg-path"] && root["ffmpeg-path"].IsScalar())
    return true;
  const YAML::Node queue = root["queue"];
  if (queue && queue.IsMap() && queue["concurrency"])
    return true;
  const YAML::Node overwrite = root["overwrite"];
  if (overwrite && overwrite.IsMap() && overwrite["warn"])
    return true;
  const YAML::Node open = root["open"];
  if (open && open.IsMap() && open["behavior"])
    return true;
  const YAML::Node history = root["history"];
  if (history && history.IsMap() && history["enabled"])
    return true;
  const YAML::Node doc = root["doc"];
  if (doc && doc.IsMap() && (doc["engine-priority"] || doc["libreoffice-path"] || doc["pandoc-path"])) {
    return true;
  }
  return false;
}

bool isLegacyFFChanHistory(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  const QByteArray raw = file.readAll();
  file.close();
  if (raw.trimmed().isEmpty())
    return false;

  QJsonParseError error{};
  const QJsonDocument doc = QJsonDocument::fromJson(raw, &error);
  if (error.error != QJsonParseError::NoError)
    return false;
  if (doc.isArray())
    return true; // older flat task array
  if (!doc.isObject())
    return false;
  const QJsonObject root = doc.object();
  if (root.contains(QStringLiteral("version")) && root.value(QStringLiteral("version")).isDouble()) {
    return true;
  }
  return root.value(QStringLiteral("tasks")).isArray();
}

bool SettingsManager::loadYaml(const QString &path, QSettings &qsettings) {
  // Never use YAML::LoadFile here: yaml-cpp opens a narrow-char std::ifstream,
  // which fails for non-ASCII Windows paths (C:\Users\张三\...).
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  const QByteArray raw = file.readAll();
  file.close();

  YAML::Node config;
  try {
    config = YAML::Load(std::string(raw.constData(), static_cast<size_t>(raw.size())));
  } catch (const YAML::Exception &e) {
    qWarning() << "Settings: failed to parse YAML" << path << e.what();
    return false;
  }
  if (!config || !config.IsMap()) {
    qWarning() << "Settings: YAML root is not a map" << path;
    return false;
  }

  // Apply defaults for keys the file does not provide.
  if (!qsettings.contains("theme/color")) {
    qsettings.setValue("theme/color", Sysfetch().getSystemThemeColor().name());
  }
  if (!qsettings.contains("theme/mode"))
    qsettings.setValue("theme/mode", "auto");
  if (!qsettings.contains("ffmpeg-path"))
    qsettings.setValue("ffmpeg-path", QString());
  if (!qsettings.contains("language"))
    qsettings.setValue("language", QStringLiteral("zh_CN"));
  for (const CheckerColorDefault &entry : kCheckerColorDefaults) {
    const QString key = QString::fromLatin1(entry.key);
    if (!qsettings.contains(key))
      qsettings.setValue(key, QString::fromLatin1(entry.value));
  }

  const QString ffmpegPath = sanitizedYamlScalar(config["ffmpeg-path"]);
  if (!ffmpegPath.isEmpty() || (config["ffmpeg-path"] && config["ffmpeg-path"].IsScalar())) {
    qsettings.setValue("ffmpeg-path", ffmpegPath);
  }

  const YAML::Node theme = config["theme"];
  if (theme && theme.IsMap()) {
    const QString color = sanitizedYamlScalar(theme["color"]);
    if (!color.isEmpty())
      qsettings.setValue("theme/color", color);
    QString mode = sanitizedYamlScalar(theme["mode"]);
    if (!mode.isEmpty()) {
      if (mode != "auto" && mode != "light" && mode != "dark")
        mode = "auto";
      qsettings.setValue("theme/mode", mode);
    }
  }

  const QString language = sanitizedYamlScalar(config["language"]);
  if (!language.isEmpty())
    qsettings.setValue("language", language);

  const YAML::Node checker = config["checker"];
  if (checker && checker.IsMap()) {
    for (const CheckerColorDefault &entry : kCheckerColorDefaults) {
      const QString key = QString::fromLatin1(entry.key);
      const QString yamlKey = key.section(QLatin1Char('/'), 1);
      const QString value = sanitizedYamlScalar(checker[yamlKey.toStdString()]);
      // Invalid colours keep the default instead of painting a black canvas.
      if (!value.isEmpty() && QColor::fromString(value).isValid()) {
        qsettings.setValue(key, normalizedCheckerColor(value, entry.value));
      }
    }
  }

  const YAML::Node history = config["history"];
  if (history && history.IsMap() && history["enabled"]) {
    writeBoolSetting(qsettings, "history/enabled", sanitizedYamlScalar(history["enabled"]), false);
  }
  const YAML::Node overwrite = config["overwrite"];
  if (overwrite && overwrite.IsMap() && overwrite["warn"]) {
    writeBoolSetting(qsettings, "overwrite/warn", sanitizedYamlScalar(overwrite["warn"]), true);
  }
  const YAML::Node queue = config["queue"];
  if (queue && queue.IsMap() && queue["concurrency"]) {
    bool ok = false;
    int value = sanitizedYamlScalar(queue["concurrency"]).toInt(&ok);
    if (!ok)
      value = 2;
    qsettings.setValue("queue/concurrency", QString::number(qBound(1, value, 8)));
  }
  const YAML::Node openNode = config["open"];
  if (openNode && openNode.IsMap()) {
    QString behavior = sanitizedYamlScalar(openNode["behavior"]);
    if (!behavior.isEmpty()) {
      if (behavior != "replace" && behavior != "append")
        behavior = "replace";
      qsettings.setValue("open/behavior", behavior);
    }
    if (openNode["clear-params"]) {
      writeBoolSetting(qsettings, "open/clear-params", sanitizedYamlScalar(openNode["clear-params"]), true);
    }
    if (openNode["confirm-clear"]) {
      writeBoolSetting(qsettings, "open/confirm-clear", sanitizedYamlScalar(openNode["confirm-clear"]), true);
    }
  }
  const YAML::Node ff = config["ffmpeg"];
  if (ff && ff.IsMap()) {
    if (ff["hwaccel"]) {
      const QString value = sanitizedYamlScalar(ff["hwaccel"]);
      if (!value.isEmpty())
        qsettings.setValue("ffmpeg/hwaccel", value);
    }
    if (ff["vaapi-device"]) {
      qsettings.setValue("ffmpeg/vaapi-device", sanitizedYamlScalar(ff["vaapi-device"]));
    }
    if (ff["use-bundled"]) {
      writeBoolSetting(qsettings, "ffmpeg/use-bundled", sanitizedYamlScalar(ff["use-bundled"]), true);
    }
  }
  const YAML::Node outNode = config["output"];
  if (outNode && outNode.IsMap()) {
    if (outNode["name-regex"]) {
      qsettings.setValue("output/name-regex", sanitizedYamlScalar(outNode["name-regex"]));
    }
    if (outNode["name-replace"]) {
      qsettings.setValue("output/name-replace", sanitizedYamlScalar(outNode["name-replace"]));
    }
    if (outNode["index-regex"]) {
      qsettings.setValue("output/index-regex", sanitizedYamlScalar(outNode["index-regex"]));
    }
    if (outNode["index-replace"]) {
      qsettings.setValue("output/index-replace", sanitizedYamlScalar(outNode["index-replace"]));
    }
  }
  const YAML::Node fontNode = config["font"];
  if (fontNode && fontNode.IsMap()) {
    // JSON-encoded lists (recent fonts / favourites) stored as plain strings.
    if (fontNode["recent"]) {
      qsettings.setValue("font/recent", sanitizedYamlScalar(fontNode["recent"]));
    }
    if (fontNode["favorites"]) {
      qsettings.setValue("font/favorites", sanitizedYamlScalar(fontNode["favorites"]));
    }
  }
  const YAML::Node docNode = config["doc"];
  if (docNode && docNode.IsMap()) {
    if (docNode["engine-priority"]) {
      qsettings.setValue("doc/engine-priority", sanitizedYamlScalar(docNode["engine-priority"]));
    }
    for (const char *key : {"libreoffice-path", "pandoc-path", "wine-prefix", "wine-bin", "linux-wps-path"}) {
      if (docNode[key]) {
        qsettings.setValue(QStringLiteral("doc/") + QLatin1String(key), sanitizedYamlScalar(docNode[key]));
      }
    }
  }

  return true;
}

bool SettingsManager::saveYaml(const QString &path, const QSettings &qsettings) {
  try {
    YAML::Emitter out;
    out << YAML::BeginMap;

    // Explicit ownership marker for legacy detection in AppPaths.
    out << YAML::Key << "app" << YAML::Value << "FFChan";

    if (qsettings.contains("ffmpeg-path")) {
      out << YAML::Key << "ffmpeg-path";
      out << YAML::Value << qsettings.value("ffmpeg-path").toString().toStdString();
    }

    // Write nested theme object
    out << YAML::Key << "theme";
    out << YAML::BeginMap;
    if (qsettings.contains("theme/color")) {
      out << YAML::Key << "color";
      out << YAML::Value << qsettings.value("theme/color").toString().toStdString();
    }
    if (qsettings.contains("theme/mode")) {
      out << YAML::Key << "mode";
      out << YAML::Value << qsettings.value("theme/mode").toString().toStdString();
    }
    out << YAML::EndMap;

    if (qsettings.contains("language")) {
      out << YAML::Key << "language";
      out << YAML::Value << qsettings.value("language").toString().toStdString();
    }

    out << YAML::Key << "history";
    out << YAML::BeginMap;
    out << YAML::Key << "enabled" << YAML::Value
        << qsettings.value("history/enabled", "false").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "overwrite";
    out << YAML::BeginMap;
    out << YAML::Key << "warn" << YAML::Value << qsettings.value("overwrite/warn", "true").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "checker";
    out << YAML::BeginMap;
    for (const CheckerColorDefault &entry : kCheckerColorDefaults) {
      const QString key = QString::fromLatin1(entry.key);
      out << YAML::Key << key.section(QLatin1Char('/'), 1).toStdString();
      out << YAML::Value << qsettings.value(key, QString::fromLatin1(entry.value)).toString().toStdString();
    }
    out << YAML::EndMap;

    out << YAML::Key << "queue";
    out << YAML::BeginMap;
    out << YAML::Key << "concurrency" << YAML::Value
        << qsettings.value("queue/concurrency", "2").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "open";
    out << YAML::BeginMap;
    out << YAML::Key << "behavior" << YAML::Value
        << qsettings.value("open/behavior", "replace").toString().toStdString();
    out << YAML::Key << "clear-params" << YAML::Value
        << qsettings.value("open/clear-params", "true").toString().toStdString();
    out << YAML::Key << "confirm-clear" << YAML::Value
        << qsettings.value("open/confirm-clear", "true").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "ffmpeg";
    out << YAML::BeginMap;
    out << YAML::Key << "hwaccel" << YAML::Value << qsettings.value("ffmpeg/hwaccel", "none").toString().toStdString();
    out << YAML::Key << "vaapi-device" << YAML::Value
        << qsettings.value("ffmpeg/vaapi-device", "/dev/dri/renderD128").toString().toStdString();
    out << YAML::Key << "use-bundled" << YAML::Value
        << qsettings.value("ffmpeg/use-bundled", "true").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "output";
    out << YAML::BeginMap;
    out << YAML::Key << "name-regex" << YAML::Value
        << qsettings.value("output/name-regex", "(.+)").toString().toStdString();
    out << YAML::Key << "name-replace" << YAML::Value
        << qsettings.value("output/name-replace", "\\1_out").toString().toStdString();
    out << YAML::Key << "index-regex" << YAML::Value
        << qsettings.value("output/index-regex", "(.+)").toString().toStdString();
    out << YAML::Key << "index-replace" << YAML::Value
        << qsettings.value("output/index-replace", "\\1_{n}").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "font";
    out << YAML::BeginMap;
    // Optional font picker state (JSON-encoded list strings); empty by default.
    out << YAML::Key << "recent" << YAML::Value << qsettings.value("font/recent", QString()).toString().toStdString();
    out << YAML::Key << "favorites" << YAML::Value
        << qsettings.value("font/favorites", QString()).toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "doc";
    out << YAML::BeginMap;
    out << YAML::Key << "engine-priority" << YAML::Value
        << qsettings.value("doc/engine-priority", "auto").toString().toStdString();
    if (qsettings.contains("doc/libreoffice-path")) {
      out << YAML::Key << "libreoffice-path" << YAML::Value
          << qsettings.value("doc/libreoffice-path").toString().toStdString();
    }
    if (qsettings.contains("doc/pandoc-path")) {
      out << YAML::Key << "pandoc-path" << YAML::Value << qsettings.value("doc/pandoc-path").toString().toStdString();
    }
    if (qsettings.contains("doc/wine-prefix")) {
      out << YAML::Key << "wine-prefix" << YAML::Value << qsettings.value("doc/wine-prefix").toString().toStdString();
    }
    if (qsettings.contains("doc/wine-bin")) {
      out << YAML::Key << "wine-bin" << YAML::Value << qsettings.value("doc/wine-bin").toString().toStdString();
    }
    if (qsettings.contains("doc/linux-wps-path")) {
      out << YAML::Key << "linux-wps-path" << YAML::Value
          << qsettings.value("doc/linux-wps-path").toString().toStdString();
    }
    out << YAML::EndMap;

    out << YAML::EndMap;

    // Atomic replace: a crash mid-write must never truncate the config file.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
      qWarning() << "Settings: cannot open config for writing" << path;
      return false;
    }
    file.write(QByteArray::fromStdString(out.c_str()));
    if (!file.commit()) {
      qWarning() << "Settings: failed to commit config" << path;
      return false;
    }
    return true;
  } catch (const YAML::Exception &e) {
    qWarning() << "Settings: failed to emit YAML" << e.what();
    return false;
  }
}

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
