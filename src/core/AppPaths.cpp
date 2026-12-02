#include "core/AppPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace FFChan {
namespace AppPaths {

namespace {

QString s_dataDir;
bool s_resolved = false;

constexpr const char *kConfigName = "ffchan_config.yaml";
constexpr const char *kHistoryName = "ffchan_history.json";
constexpr const char *kLegacyConfigName = "config.yaml";
constexpr const char *kLegacyHistoryName = "history.json";

bool isWritableDir(const QString &dir) {
  if (dir.isEmpty()) return false;
  const QFileInfo info(dir);
  return info.exists() && info.isDir() && info.isWritable();
}

bool hasConfigFile(const QString &dir) {
  if (dir.isEmpty()) return false;
  const QDir d(dir);
  return QFileInfo::exists(d.filePath(QLatin1String(kConfigName))) ||
         QFileInfo::exists(d.filePath(QLatin1String(kLegacyConfigName)));
}

void migrateOne(const QString &dir, const char *legacyName, const char *newName) {
  const QString legacy = QDir(dir).filePath(QLatin1String(legacyName));
  const QString target = QDir(dir).filePath(QLatin1String(newName));
  if (!QFileInfo::exists(legacy) || QFileInfo::exists(target)) return;
  if (QFile::rename(legacy, target)) return;
  // Cross-device or permission edge case: copy then drop the legacy file.
  if (QFile::copy(legacy, target)) QFile::remove(legacy);
}

} // namespace

QString appImageDirectory() {
  const QString appImage = qEnvironmentVariable("APPIMAGE");
  if (appImage.isEmpty()) return QString();
  const QFileInfo info(appImage);
  if (!info.exists()) return QString();
  return info.absolutePath();
}

QString resolveDataDirectory(const QString &appImageDir, const QString &appDir,
                             const QString &cwd, const QString &userConfigDir) {
  QStringList candidates;
  for (const QString &raw : {appImageDir, appDir, cwd}) {
    if (raw.isEmpty()) continue;
    const QString clean = QDir::cleanPath(raw);
    if (!clean.isEmpty() && !candidates.contains(clean)) candidates << clean;
  }

  // 1) A directory that already holds a config file wins: this keeps portable
  //    copies (and legacy working-directory configs) authoritative.
  for (const QString &dir : candidates) {
    if (hasConfigFile(dir)) return dir;
  }
  // 2) Otherwise write next to the app (portable), then in the launch dir.
  for (const QString &dir : candidates) {
    if (isWritableDir(dir)) return dir;
  }
  // 3) Read-only install (e.g. /usr/bin): fall back to the user config dir.
  const QString fallback =
      userConfigDir.isEmpty()
          ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
          : QDir::cleanPath(userConfigDir);
  return fallback.isEmpty() ? QDir::homePath() : fallback;
}

QString migrateLegacyFiles(const QString &dir) {
  if (dir.isEmpty()) return QString();
  migrateOne(dir, kLegacyConfigName, kConfigName);
  migrateOne(dir, kLegacyHistoryName, kHistoryName);
  return QDir(dir).filePath(QLatin1String(kConfigName));
}

QString dataDirectory() {
  if (s_resolved) return s_dataDir;

  const QString override = qEnvironmentVariable("FFCHAN_CONFIG_DIR").trimmed();
  if (!override.isEmpty()) {
    s_dataDir = QDir::cleanPath(override);
  } else {
    s_dataDir = resolveDataDirectory(
        appImageDirectory(), QCoreApplication::applicationDirPath(),
        QDir::currentPath(),
        QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
  }

  QDir().mkpath(s_dataDir);
  migrateLegacyFiles(s_dataDir);
  s_resolved = true;
  return s_dataDir;
}

QString configFilePath() {
  return QDir(dataDirectory()).filePath(QLatin1String(kConfigName));
}

QString historyFilePath() {
  return QDir(dataDirectory()).filePath(QLatin1String(kHistoryName));
}

void resetForTests() {
  s_dataDir.clear();
  s_resolved = false;
}

} // namespace AppPaths
} // namespace FFChan
