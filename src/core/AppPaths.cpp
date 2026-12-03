#include "core/AppPaths.h"

#include "app/Settings.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <utility>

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
  if (dir.isEmpty())
    return false;
  const QFileInfo info(dir);
  return info.exists() && info.isDir() && info.isWritable();
}

// Only a real file counts: a *directory* named ffchan_config.yaml must not
// make the directory look like a portable install.
bool hasCurrentConfig(const QString &dir) {
  if (dir.isEmpty())
    return false;
  const QFileInfo info(QDir(dir).filePath(QLatin1String(kConfigName)));
  return info.exists() && info.isFile();
}

// A legacy config.yaml is only migrated when it actually looks like an FFChan
// config (marker/expected keys). Any other tool's config.yaml is left alone.
bool hasMigratableLegacyConfig(const QString &dir) {
  if (dir.isEmpty())
    return false;
  const QString legacy = QDir(dir).filePath(QLatin1String(kLegacyConfigName));
  const QFileInfo info(legacy);
  if (!info.exists() || !info.isFile())
    return false;
  if (QFileInfo::exists(QDir(dir).filePath(QLatin1String(kConfigName))))
    return false;
  return isLegacyFFChanConfig(legacy);
}

void migrateOne(const QString &dir, const char *legacyName, const char *newName, bool (*isOwned)(const QString &)) {
  const QString legacy = QDir(dir).filePath(QLatin1String(legacyName));
  const QString target = QDir(dir).filePath(QLatin1String(newName));
  const QFileInfo legacyInfo(legacy);
  if (!legacyInfo.exists() || !legacyInfo.isFile() || QFileInfo::exists(target))
    return;
  if (isOwned && !isOwned(legacy)) {
    qWarning() << "AppPaths: not migrating unrecognized legacy file" << legacy;
    return;
  }
  if (QFile::rename(legacy, target))
    return;
  // Cross-device or permission edge case: copy then drop the legacy file.
  if (QFile::copy(legacy, target) && QFile::remove(legacy))
    return;
  qWarning() << "AppPaths: failed to migrate legacy file" << legacy;
}

QString firstWritableCandidate(const QStringList &candidates) {
  for (const QString &dir : candidates) {
    if (isWritableDir(dir))
      return dir;
  }
  return QString();
}

} // namespace

QString appImageDirectory() {
  const QString appImage = qEnvironmentVariable("APPIMAGE");
  if (appImage.isEmpty())
    return QString();
  const QFileInfo info(appImage);
  if (!info.exists())
    return QString();
  return info.absolutePath();
}

QString resolveDataDirectory(const QString &appImageDir, const QString &appDir, const QString &cwd,
                             const QString &userConfigDir) {
  QStringList candidates;
  for (const QString &raw : {appImageDir, appDir, cwd}) {
    if (raw.isEmpty())
      continue;
    const QString clean = QDir::cleanPath(raw);
    if (!clean.isEmpty() && !candidates.contains(clean))
      candidates << clean;
  }

  // 1) An existing (current) config wins, but only in a directory we can write
  //    to: silently selecting a read-only directory makes every save fail.
  for (const QString &dir : candidates) {
    if (hasCurrentConfig(dir) && isWritableDir(dir))
      return dir;
  }
  // 2) A genuine FFChan legacy config.yaml is migrated next (writable only).
  for (const QString &dir : candidates) {
    if (hasMigratableLegacyConfig(dir) && isWritableDir(dir))
      return dir;
  }
  // 3) Otherwise write next to the app (portable), then in the launch dir.
  if (const QString writable = firstWritableCandidate(candidates); !writable.isEmpty()) {
    return writable;
  }
  // 4) Read-only install (e.g. /usr/bin): fall back to the user config dir.
  const QString fallback = userConfigDir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
                                                   : QDir::cleanPath(userConfigDir);
  return fallback.isEmpty() ? QDir::homePath() : fallback;
}

QString migrateLegacyFiles(const QString &dir) {
  if (dir.isEmpty())
    return QString();
  migrateOne(dir, kLegacyConfigName, kConfigName, &isLegacyFFChanConfig);
  migrateOne(dir, kLegacyHistoryName, kHistoryName, &isLegacyFFChanHistory);
  return QDir(dir).filePath(QLatin1String(kConfigName));
}

QString dataDirectory() {
  if (s_resolved)
    return s_dataDir;

  const QString override = qEnvironmentVariable("FFCHAN_CONFIG_DIR").trimmed();
  if (!override.isEmpty()) {
    // Normalize relative overrides to an absolute path so later process-cwd
    // changes cannot move the config directory.
    QString clean = QDir::cleanPath(override);
    if (!QDir::isAbsolutePath(clean)) {
      clean = QDir::cleanPath(QDir::current().absoluteFilePath(clean));
    }
    s_dataDir = std::move(clean);
  } else {
    s_dataDir = resolveDataDirectory(appImageDirectory(), QCoreApplication::applicationDirPath(), QDir::currentPath(),
                                     QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
  }

  if (s_dataDir.isEmpty())
    s_dataDir = QDir::homePath();

  if (!QDir().mkpath(s_dataDir)) {
    qWarning() << "AppPaths: cannot create data directory" << s_dataDir;
    // Honour an explicit override (the user asked for it); otherwise fall back
    // to a directory we know how to create.
    if (override.isEmpty()) {
      const QString fallback = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
      if (!fallback.isEmpty() && fallback != s_dataDir && QDir().mkpath(fallback)) {
        s_dataDir = QDir::cleanPath(fallback);
      }
    }
  }
  if (!isWritableDir(s_dataDir)) {
    qWarning() << "AppPaths: data directory is not writable" << s_dataDir;
  }

  migrateLegacyFiles(s_dataDir);
  s_resolved = true;
  return s_dataDir;
}

QString configFilePath() { return QDir(dataDirectory()).filePath(QLatin1String(kConfigName)); }

QString historyFilePath() { return QDir(dataDirectory()).filePath(QLatin1String(kHistoryName)); }

void resetForTests() {
  s_dataDir.clear();
  s_resolved = false;
}

} // namespace AppPaths
} // namespace FFChan
