
// Settings.cpp — implementation
#include "app/Settings.h"
#include "app/settings/SettingsInternals.h"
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

bool SettingsManager::loadYaml(const QString &path, SettingsStore &store) {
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
  if (!store.contains("theme/color")) {
    store.setValue("theme/color", Sysfetch().getSystemThemeColor().name());
  }
  if (!store.contains("theme/mode"))
    store.setValue("theme/mode", "auto");
  if (!store.contains("ffmpeg-path"))
    store.setValue("ffmpeg-path", QString());
  if (!store.contains("language"))
    store.setValue("language", QStringLiteral("zh_CN"));
  for (const CheckerColorDefault &entry : kCheckerColorDefaults) {
    const QString key = QString::fromLatin1(entry.key);
    if (!store.contains(key))
      store.setValue(key, QString::fromLatin1(entry.value));
  }

  const QString ffmpegPath = sanitizedYamlScalar(config["ffmpeg-path"]);
  if (!ffmpegPath.isEmpty() || (config["ffmpeg-path"] && config["ffmpeg-path"].IsScalar())) {
    store.setValue("ffmpeg-path", ffmpegPath);
  }

  const YAML::Node theme = config["theme"];
  if (theme && theme.IsMap()) {
    const QString color = sanitizedYamlScalar(theme["color"]);
    if (!color.isEmpty())
      store.setValue("theme/color", color);
    QString mode = sanitizedYamlScalar(theme["mode"]);
    if (!mode.isEmpty()) {
      if (mode != "auto" && mode != "light" && mode != "dark")
        mode = "auto";
      store.setValue("theme/mode", mode);
    }
  }

  const QString language = sanitizedYamlScalar(config["language"]);
  if (!language.isEmpty())
    store.setValue("language", language);

  const YAML::Node checker = config["checker"];
  if (checker && checker.IsMap()) {
    for (const CheckerColorDefault &entry : kCheckerColorDefaults) {
      const QString key = QString::fromLatin1(entry.key);
      const QString yamlKey = key.section(QLatin1Char('/'), 1);
      const QString value = sanitizedYamlScalar(checker[yamlKey.toStdString()]);
      // Invalid colours keep the default instead of painting a black canvas.
      if (!value.isEmpty() && QColor::fromString(value).isValid()) {
        store.setValue(key, normalizedCheckerColor(value, entry.value));
      }
    }
  }

  const YAML::Node history = config["history"];
  if (history && history.IsMap() && history["enabled"]) {
    writeBoolSetting(store, "history/enabled", sanitizedYamlScalar(history["enabled"]), false);
  }
  const YAML::Node overwrite = config["overwrite"];
  if (overwrite && overwrite.IsMap() && overwrite["warn"]) {
    writeBoolSetting(store, "overwrite/warn", sanitizedYamlScalar(overwrite["warn"]), true);
  }
  const YAML::Node queue = config["queue"];
  if (queue && queue.IsMap() && queue["concurrency"]) {
    bool ok = false;
    int value = sanitizedYamlScalar(queue["concurrency"]).toInt(&ok);
    if (!ok)
      value = 2;
    store.setValue("queue/concurrency", QString::number(qBound(1, value, 8)));
  }
  const YAML::Node openNode = config["open"];
  if (openNode && openNode.IsMap()) {
    QString behavior = sanitizedYamlScalar(openNode["behavior"]);
    if (!behavior.isEmpty()) {
      if (behavior != "replace" && behavior != "append")
        behavior = "replace";
      store.setValue("open/behavior", behavior);
    }
    if (openNode["clear-params"]) {
      writeBoolSetting(store, "open/clear-params", sanitizedYamlScalar(openNode["clear-params"]), true);
    }
    if (openNode["confirm-clear"]) {
      writeBoolSetting(store, "open/confirm-clear", sanitizedYamlScalar(openNode["confirm-clear"]), true);
    }
  }
  const YAML::Node tray = config["tray"];
  if (tray && tray.IsMap()) {
    if (tray["enabled"]) {
      writeBoolSetting(store, "tray/enabled", sanitizedYamlScalar(tray["enabled"]), true);
    }
    if (tray["close-to-tray"]) {
      writeBoolSetting(store, "tray/close-to-tray", sanitizedYamlScalar(tray["close-to-tray"]), false);
    }
    if (tray["close-prompted"]) {
      writeBoolSetting(store, "tray/close-prompted", sanitizedYamlScalar(tray["close-prompted"]), false);
    }
    if (tray["start-minimized"]) {
      writeBoolSetting(store, "tray/start-minimized", sanitizedYamlScalar(tray["start-minimized"]), false);
    }
    if (tray["notify-task-complete"]) {
      writeBoolSetting(store, "tray/notify-task-complete", sanitizedYamlScalar(tray["notify-task-complete"]), true);
    }
    if (tray["notify-hide"]) {
      writeBoolSetting(store, "tray/notify-hide", sanitizedYamlScalar(tray["notify-hide"]), true);
    }
    if (tray["autostart"]) {
      writeBoolSetting(store, "tray/autostart", sanitizedYamlScalar(tray["autostart"]), false);
    }
  }
  const YAML::Node widget = config["widget"];
  if (widget && widget.IsMap()) {
    if (widget["enabled"]) {
      writeBoolSetting(store, "widget/enabled", sanitizedYamlScalar(widget["enabled"]), false);
    }
    for (const char *axis : {"x", "y"}) {
      if (widget[axis]) {
        store.setValue(QStringLiteral("widget/") + QLatin1String(axis),
                       normalizedWidgetPosition(sanitizedYamlScalar(widget[axis])));
      }
    }
    if (widget["screen"]) {
      store.setValue(QStringLiteral("widget/screen"), sanitizedYamlScalar(widget["screen"]));
    }
  }
  const YAML::Node shellNode = config["shell"];
  if (shellNode && shellNode.IsMap()) {
    if (shellNode["context-menu"])
      writeBoolSetting(store, "shell/context-menu", sanitizedYamlScalar(shellNode["context-menu"]), false);
    if (shellNode["open-with"])
      writeBoolSetting(store, "shell/open-with", sanitizedYamlScalar(shellNode["open-with"]), false);
  }
  const YAML::Node ff = config["ffmpeg"];
  if (ff && ff.IsMap()) {
    if (ff["hwaccel"]) {
      const QString value = sanitizedYamlScalar(ff["hwaccel"]);
      if (!value.isEmpty())
        store.setValue("ffmpeg/hwaccel", value);
    }
    if (ff["vaapi-device"]) {
      store.setValue("ffmpeg/vaapi-device", sanitizedYamlScalar(ff["vaapi-device"]));
    }
    if (ff["user-choice"]) {
      writeBoolSetting(store, "ffmpeg/user-choice", sanitizedYamlScalar(ff["user-choice"]), false);
    }
  }
  const YAML::Node outNode = config["output"];
  if (outNode && outNode.IsMap()) {
    if (outNode["name-regex"]) {
      store.setValue("output/name-regex", sanitizedYamlScalar(outNode["name-regex"]));
    }
    if (outNode["name-replace"]) {
      store.setValue("output/name-replace", sanitizedYamlScalar(outNode["name-replace"]));
    }
    if (outNode["index-regex"]) {
      store.setValue("output/index-regex", sanitizedYamlScalar(outNode["index-regex"]));
    }
    if (outNode["index-replace"]) {
      store.setValue("output/index-replace", sanitizedYamlScalar(outNode["index-replace"]));
    }
  }
  const YAML::Node fontNode = config["font"];
  if (fontNode && fontNode.IsMap()) {
    // JSON-encoded lists (recent fonts / favourites) stored as plain strings.
    if (fontNode["recent"]) {
      store.setValue("font/recent", sanitizedYamlScalar(fontNode["recent"]));
    }
    if (fontNode["favorites"]) {
      store.setValue("font/favorites", sanitizedYamlScalar(fontNode["favorites"]));
    }
  }
  const YAML::Node docNode = config["doc"];
  if (docNode && docNode.IsMap()) {
    if (docNode["engine-priority"]) {
      store.setValue("doc/engine-priority", sanitizedYamlScalar(docNode["engine-priority"]));
    }
    for (const char *key :
         {"libreoffice-path", "pandoc-path", "wine-prefix", "wine-bin", "linux-wps-path", "conversion-timeout"}) {
      if (docNode[key]) {
        store.setValue(QStringLiteral("doc/") + QLatin1String(key), sanitizedYamlScalar(docNode[key]));
      }
    }
  }

  return true;
}

bool SettingsManager::saveYaml(const QString &path, const SettingsStore &store) {
  try {
    YAML::Emitter out;
    out << YAML::BeginMap;

    // Explicit ownership marker for legacy detection in AppPaths.
    out << YAML::Key << "app" << YAML::Value << "FFChan";

    if (store.contains("ffmpeg-path")) {
      out << YAML::Key << "ffmpeg-path";
      out << YAML::Value << store.value("ffmpeg-path").toString().toStdString();
    }

    // Write nested theme object
    out << YAML::Key << "theme";
    out << YAML::BeginMap;
    if (store.contains("theme/color")) {
      out << YAML::Key << "color";
      out << YAML::Value << store.value("theme/color").toString().toStdString();
    }
    if (store.contains("theme/mode")) {
      out << YAML::Key << "mode";
      out << YAML::Value << store.value("theme/mode").toString().toStdString();
    }
    out << YAML::EndMap;

    if (store.contains("language")) {
      out << YAML::Key << "language";
      out << YAML::Value << store.value("language").toString().toStdString();
    }

    out << YAML::Key << "history";
    out << YAML::BeginMap;
    out << YAML::Key << "enabled" << YAML::Value << store.value("history/enabled", "false").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "overwrite";
    out << YAML::BeginMap;
    out << YAML::Key << "warn" << YAML::Value << store.value("overwrite/warn", "false").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "checker";
    out << YAML::BeginMap;
    for (const CheckerColorDefault &entry : kCheckerColorDefaults) {
      const QString key = QString::fromLatin1(entry.key);
      out << YAML::Key << key.section(QLatin1Char('/'), 1).toStdString();
      out << YAML::Value << store.value(key, QString::fromLatin1(entry.value)).toString().toStdString();
    }
    out << YAML::EndMap;

    out << YAML::Key << "queue";
    out << YAML::BeginMap;
    out << YAML::Key << "concurrency" << YAML::Value << store.value("queue/concurrency", "2").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "open";
    out << YAML::BeginMap;
    out << YAML::Key << "behavior" << YAML::Value << store.value("open/behavior", "replace").toString().toStdString();
    out << YAML::Key << "clear-params" << YAML::Value
        << store.value("open/clear-params", "true").toString().toStdString();
    out << YAML::Key << "confirm-clear" << YAML::Value
        << store.value("open/confirm-clear", "true").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "tray";
    out << YAML::BeginMap;
    out << YAML::Key << "enabled" << YAML::Value << store.value("tray/enabled", "true").toString().toStdString();
    out << YAML::Key << "close-to-tray" << YAML::Value
        << store.value("tray/close-to-tray", "false").toString().toStdString();
    out << YAML::Key << "close-prompted" << YAML::Value
        << store.value("tray/close-prompted", "false").toString().toStdString();
    out << YAML::Key << "start-minimized" << YAML::Value
        << store.value("tray/start-minimized", "false").toString().toStdString();
    out << YAML::Key << "notify-task-complete" << YAML::Value
        << store.value("tray/notify-task-complete", "true").toString().toStdString();
    out << YAML::Key << "notify-hide" << YAML::Value
        << store.value("tray/notify-hide", "true").toString().toStdString();
    out << YAML::Key << "autostart" << YAML::Value << store.value("tray/autostart", "false").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "widget";
    out << YAML::BeginMap;
    out << YAML::Key << "enabled" << YAML::Value << store.value("widget/enabled", "false").toString().toStdString();
    out << YAML::Key << "x" << YAML::Value << store.value("widget/x", "-1").toString().toStdString();
    out << YAML::Key << "y" << YAML::Value << store.value("widget/y", "-1").toString().toStdString();
    const QString widgetScreen = store.value("widget/screen").toString().trimmed();
    if (!widgetScreen.isEmpty())
      out << YAML::Key << "screen" << YAML::Value << widgetScreen.toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "shell";
    out << YAML::BeginMap;
    out << YAML::Key << "context-menu" << YAML::Value
        << store.value("shell/context-menu", "false").toString().toStdString();
    out << YAML::Key << "open-with" << YAML::Value
        << store.value("shell/open-with", "false").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "ffmpeg";
    out << YAML::BeginMap;
    out << YAML::Key << "hwaccel" << YAML::Value << store.value("ffmpeg/hwaccel", "none").toString().toStdString();
    out << YAML::Key << "vaapi-device" << YAML::Value
        << store.value("ffmpeg/vaapi-device", "/dev/dri/renderD128").toString().toStdString();
    out << YAML::Key << "user-choice" << YAML::Value
        << store.value("ffmpeg/user-choice", "false").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "output";
    out << YAML::BeginMap;
    out << YAML::Key << "name-regex" << YAML::Value
        << store.value("output/name-regex", "(.+)").toString().toStdString();
    out << YAML::Key << "name-replace" << YAML::Value
        << store.value("output/name-replace", "\\1_out").toString().toStdString();
    out << YAML::Key << "index-regex" << YAML::Value
        << store.value("output/index-regex", "(.+)").toString().toStdString();
    out << YAML::Key << "index-replace" << YAML::Value
        << store.value("output/index-replace", "\\1_{n}").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "font";
    out << YAML::BeginMap;
    // Optional font picker state (JSON-encoded list strings); empty by default.
    out << YAML::Key << "recent" << YAML::Value << store.value("font/recent", QString()).toString().toStdString();
    out << YAML::Key << "favorites" << YAML::Value << store.value("font/favorites", QString()).toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "doc";
    out << YAML::BeginMap;
    out << YAML::Key << "engine-priority" << YAML::Value
        << store.value("doc/engine-priority", "auto").toString().toStdString();
    if (store.contains("doc/libreoffice-path")) {
      out << YAML::Key << "libreoffice-path" << YAML::Value
          << store.value("doc/libreoffice-path").toString().toStdString();
    }
    if (store.contains("doc/pandoc-path")) {
      out << YAML::Key << "pandoc-path" << YAML::Value << store.value("doc/pandoc-path").toString().toStdString();
    }
    if (store.contains("doc/wine-prefix")) {
      out << YAML::Key << "wine-prefix" << YAML::Value << store.value("doc/wine-prefix").toString().toStdString();
    }
    if (store.contains("doc/wine-bin")) {
      out << YAML::Key << "wine-bin" << YAML::Value << store.value("doc/wine-bin").toString().toStdString();
    }
    if (store.contains("doc/linux-wps-path")) {
      out << YAML::Key << "linux-wps-path" << YAML::Value << store.value("doc/linux-wps-path").toString().toStdString();
    }
    if (store.contains("doc/conversion-timeout")) {
      out << YAML::Key << "conversion-timeout" << YAML::Value
          << store.value("doc/conversion-timeout").toString().toStdString();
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

} // namespace FFChan
