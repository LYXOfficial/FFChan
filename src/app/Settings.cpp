
// Settings.cpp — implementation
#include "app/Settings.h"
#include "core/AppPaths.h"
#include "core/Sysfetch.h"
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <yaml-cpp/yaml.h>

namespace FFChan {

bool SettingsManager::loadYaml(const QString &path, QSettings &qsettings) {
  // Set sensible defaults from the system if not already present
  if (!qsettings.contains("theme/color")) {
    qsettings.setValue("theme/color", Sysfetch().getSystemThemeColor().name());
  }
  if (!qsettings.contains("theme/mode")) {
    qsettings.setValue("theme/mode", "auto");
  }
  if (!qsettings.contains("ffmpeg-path")) {
    qsettings.setValue("ffmpeg-path", QString());
  }
  if (!qsettings.contains("language")) {
    qsettings.setValue("language", QStringLiteral("zh_CN"));
  }

  try {
    YAML::Node config = YAML::LoadFile(path.toStdString());

    if (config["ffmpeg-path"]) {
      QString ffmpegPath =
          QString::fromStdString(config["ffmpeg-path"].as<std::string>());
      qsettings.setValue("ffmpeg-path", ffmpegPath);
    }

    if (config["theme"]) {
      YAML::Node theme = config["theme"];
      if (theme["color"]) {
        QString themeColor =
            QString::fromStdString(theme["color"].as<std::string>());
        qsettings.setValue("theme/color", themeColor);
      }
      if (theme["mode"]) {
        QString themeMode =
            QString::fromStdString(theme["mode"].as<std::string>());
        if (themeMode != "auto" && themeMode != "light" &&
            themeMode != "dark") {
          themeMode = "auto";
        }
        qsettings.setValue("theme/mode", themeMode);
      }
    }

    if (config["language"]) {
      QString lang =
          QString::fromStdString(config["language"].as<std::string>());
      qsettings.setValue("language", lang);
    }
    if (config["history"] && config["history"]["enabled"]) {
      qsettings.setValue("history/enabled",
                         QString::fromStdString(config["history"]["enabled"].as<std::string>()));
    }
    if (config["overwrite"] && config["overwrite"]["warn"]) {
      qsettings.setValue("overwrite/warn",
                         QString::fromStdString(config["overwrite"]["warn"].as<std::string>()));
    }
    if (config["queue"] && config["queue"]["concurrency"]) {
      qsettings.setValue("queue/concurrency",
                         QString::fromStdString(config["queue"]["concurrency"].as<std::string>()));
    }
    if (config["ffmpeg"]) {
      YAML::Node ff = config["ffmpeg"];
      if (ff["hwaccel"]) qsettings.setValue("ffmpeg/hwaccel", QString::fromStdString(ff["hwaccel"].as<std::string>()));
      if (ff["vaapi-device"]) qsettings.setValue("ffmpeg/vaapi-device", QString::fromStdString(ff["vaapi-device"].as<std::string>()));
      if (ff["use-bundled"]) qsettings.setValue("ffmpeg/use-bundled", QString::fromStdString(ff["use-bundled"].as<std::string>()));
    }

    return true;
  } catch (const YAML::Exception &e) {
    return false;
  }
}

bool SettingsManager::saveYaml(const QString &path,
                               const QSettings &qsettings) {
  try {
    YAML::Emitter out;
    out << YAML::BeginMap;

    if (qsettings.contains("ffmpeg-path")) {
      out << YAML::Key << "ffmpeg-path";
      out << YAML::Value
          << qsettings.value("ffmpeg-path").toString().toStdString();
    }

    // Write nested theme object
    out << YAML::Key << "theme";
    out << YAML::BeginMap;
    if (qsettings.contains("theme/color")) {
      out << YAML::Key << "color";
      out << YAML::Value
          << qsettings.value("theme/color").toString().toStdString();
    }
    if (qsettings.contains("theme/mode")) {
      out << YAML::Key << "mode";
      out << YAML::Value
          << qsettings.value("theme/mode").toString().toStdString();
    }
    out << YAML::EndMap;

    if (qsettings.contains("language")) {
      out << YAML::Key << "language";
      out << YAML::Value
          << qsettings.value("language").toString().toStdString();
    }

    out << YAML::Key << "history";
    out << YAML::BeginMap;
    out << YAML::Key << "enabled" << YAML::Value
        << qsettings.value("history/enabled", "false").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "overwrite";
    out << YAML::BeginMap;
    out << YAML::Key << "warn" << YAML::Value
        << qsettings.value("overwrite/warn", "true").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "queue";
    out << YAML::BeginMap;
    out << YAML::Key << "concurrency" << YAML::Value
        << qsettings.value("queue/concurrency", "2").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::Key << "ffmpeg";
    out << YAML::BeginMap;
    out << YAML::Key << "hwaccel" << YAML::Value
        << qsettings.value("ffmpeg/hwaccel", "none").toString().toStdString();
    out << YAML::Key << "vaapi-device" << YAML::Value
        << qsettings.value("ffmpeg/vaapi-device", "/dev/dri/renderD128").toString().toStdString();
    out << YAML::Key << "use-bundled" << YAML::Value
        << qsettings.value("ffmpeg/use-bundled", "true").toString().toStdString();
    out << YAML::EndMap;

    out << YAML::EndMap;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
      return false;
    }

    QTextStream stream(&file);
    stream << QString::fromStdString(out.c_str());
    file.close();

    return true;
  } catch (const YAML::Exception &e) {
    return false;
  }
}

// Global settings implementation
static QSettings *g_settings = nullptr;
static QString g_configPath;

void initializeSettings(const QString &configPath) {
  if (g_settings)
    return;
  g_settings = new QSettings();
  g_configPath = configPath;
  const Sysfetch *sysfetch = new Sysfetch();

  // Populate defaults from system
  if (!g_settings->contains("theme/color")) {
    g_settings->setValue("theme/color", sysfetch->getSystemThemeColor().name());
  }
  if (!g_settings->contains("theme/mode")) {
    g_settings->setValue("theme/mode", "auto");
  }
  if (!g_settings->contains("ffmpeg-path")) {
    const QStringList found = sysfetch->getFFmpegPath();
    g_settings->setValue("ffmpeg-path", found.isEmpty() ? QString() : found.first());
  }
  if (!g_settings->contains("language")) {
    g_settings->setValue("language", QStringLiteral("zh_CN"));
  }
  if (!g_settings->contains("ffmpeg/use-bundled")) {
    g_settings->setValue("ffmpeg/use-bundled", "true");
  }

  SettingsManager mgr;
  if (QFile::exists(configPath)) {
    mgr.loadYaml(configPath, *g_settings);
  } else {
    // create file with defaults
    mgr.saveYaml(configPath, *g_settings);
  }
}

QSettings &globalSettings() {
  if (!g_settings) {
    initializeSettings(AppPaths::configFilePath());
  }
  return *g_settings;
}

QString getSetting(const QString &key, const QString &defaultValue) {
  QSettings &s = globalSettings();
  return s.value(key, defaultValue).toString();
}

void setSetting(const QString &key, const QVariant &value) {
  QSettings &s = globalSettings();
  s.setValue(key, value);
  // persist immediately
  if (!g_configPath.isEmpty()) {
    SettingsManager mgr;
    mgr.saveYaml(g_configPath, s);
  }
}

} // namespace FFChan
