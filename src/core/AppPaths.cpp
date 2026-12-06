#include "core/AppPaths.h"

#include "app/Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <utility>

#if defined(Q_OS_WIN)
#include <windows.h>
#endif

#if defined(Q_OS_UNIX)
#include <unistd.h>
#endif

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
  if (!info.exists() || !info.isDir() || !info.isWritable())
    return false;
  // On Windows, QFileInfo::isWritable() skips NTFS ACL evaluation unless
  // QT_NTFS_PERMISSION_LOOKUP is set, so it falsely reports Program Files as
  // writable for non-admin users. Probe actual file creation instead.
  QTemporaryFile probe(QDir(dir).filePath(QStringLiteral(".ffchan_write_probe_XXXXXX")));
  if (!probe.open())
    return false;
  probe.close();
  probe.remove();
  return true;
}

bool canReplaceExistingFile(const QString &path) {
  const QFileInfo info(path);
  if (!info.exists() || !info.isFile())
    return true;
#if defined(Q_OS_WIN)
  const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
  const HANDLE handle = CreateFileW(native.c_str(), GENERIC_WRITE | DELETE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE)
    return false;
  CloseHandle(handle);
  return true;
#else
  return info.isWritable();
#endif
}

// Fixed per-user directory that holds the single-instance lock. Never the
// portable data directory: an AppImage mount is read-only and a portable install
// must not collect lock files next to its config. On Unix the system temp dir is
// shared between accounts, so the lock goes into a per-uid subdirectory that
// another user cannot pre-create; on Windows %TEMP% is already per-user.
QString instanceLockDirectory() {
  QString base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
  if (base.isEmpty())
    base = QDir::tempPath();
  if (base.isEmpty())
    return dataDirectory();

#if defined(Q_OS_UNIX)
  QString dir = QDir(base).filePath(QStringLiteral("ffchan-%1").arg(static_cast<qulonglong>(::getuid())));
#else
  QString dir = QDir(base).filePath(QStringLiteral("FFChan"));
#endif
  if (QDir().mkpath(dir) && isWritableDir(dir))
    return dir;
  // Temp is unusable (locked down / no space): stay functional even if that
  // means falling back to the portable directory.
  return dataDirectory();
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

// Only touch a file we can recognize as a former FFChan QSettings backend:
// an empty file, or an INI whose [General] section carries one of the keys the
// pre-YAML store always wrote. Never delete an unrelated "FFChan.ini".
bool looksLikeLegacySettings(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  const QByteArray head = file.read(4096);
  if (head.trimmed().isEmpty())
    return true;
  return head.contains("[General]") &&
         (head.contains("ffmpeg-path") || head.contains("language") || head.contains("theme/color"));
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

QString resolveDataDirectory(const QString &appImageDir, const QString &appDir, const QString &userConfigDir) {
  QStringList candidates;
  for (const QString &raw : {appImageDir, appDir}) {
    if (raw.isEmpty())
      continue;
    const QString clean = QDir::cleanPath(raw);
    if (!clean.isEmpty() && !candidates.contains(clean))
      candidates << clean;
  }

  // 1) An existing (current) config wins, but only in a directory we can write
  //    to and where the existing file itself is replaceable (e.g. not left
  //    behind by an elevated installer launch in Program Files).
  for (const QString &dir : candidates) {
    if (hasCurrentConfig(dir) && isWritableDir(dir) &&
        canReplaceExistingFile(QDir(dir).filePath(QLatin1String(kConfigName)))) {
      return dir;
    }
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
    s_dataDir = resolveDataDirectory(appImageDirectory(), QCoreApplication::applicationDirPath(),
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

  // If an earlier elevated run left ffchan_config.yaml in a now-unwritable
  // install directory, copy it read-only into the user config dir once so
  // settings are preserved without failing future saves.
  if (override.isEmpty() && !hasCurrentConfig(s_dataDir)) {
    for (const QString &dir : {appImageDirectory(), QCoreApplication::applicationDirPath()}) {
      if (dir.isEmpty() || QDir::cleanPath(dir) == s_dataDir || !hasCurrentConfig(dir))
        continue;
      const QString src = QDir(dir).filePath(QLatin1String(kConfigName));
      const QString dst = QDir(s_dataDir).filePath(QLatin1String(kConfigName));
      if (QFile::copy(src, dst))
        break;
    }
  }

  migrateLegacyFiles(s_dataDir);
  s_resolved = true;
  return s_dataDir;
}

QString configFilePath() { return QDir(dataDirectory()).filePath(QLatin1String(kConfigName)); }

QString historyFilePath() { return QDir(dataDirectory()).filePath(QLatin1String(kHistoryName)); }

QString instanceLockPath() {
  const QString dataDir = dataDirectory();
  const QString name = QStringLiteral("ffchan_instance_%1.lock").arg(static_cast<qulonglong>(qHash(dataDir)));
  return QDir(instanceLockDirectory()).filePath(name);
}

void cleanupLegacyArtifacts() {
  // Pre-YAML builds stored settings through QSettings, which wrote outside the
  // portable data directory:
  //   Linux:   ~/.config/FFChan/FFChan.conf (NativeFormat) and FFChan.ini
  //   Windows: %APPDATA%\FFChan\FFChan.ini and HKCU\Software\FFChan
  // Back the files up and remove them so only ffchan_config.yaml remains.
  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));

  QStringList legacyDirs;
#ifdef Q_OS_WIN
  const QString appData = qEnvironmentVariable("APPDATA");
  if (!appData.isEmpty())
    legacyDirs << QDir(appData).filePath(QStringLiteral("FFChan"));
#else
  const QString genericConfig = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  if (!genericConfig.isEmpty())
    legacyDirs << QDir(genericConfig).filePath(QStringLiteral("FFChan"));
#endif
  legacyDirs.removeDuplicates();

  for (const QString &dir : legacyDirs) {
    for (const char *name : {"FFChan.conf", "FFChan.ini"}) {
      const QString path = QDir(dir).filePath(QLatin1String(name));
      const QFileInfo info(path);
      if (!info.exists() || !info.isFile())
        continue;
      if (!looksLikeLegacySettings(path)) {
        qWarning() << "AppPaths: leaving unrecognized legacy settings file" << path;
        continue;
      }
      const QString backup = path + QStringLiteral(".legacy-") + stamp + QStringLiteral(".bak");
      if (QFile::rename(path, backup))
        qInfo() << "AppPaths: removed legacy settings" << path << "->" << backup;
      else
        qWarning() << "AppPaths: could not back up legacy settings" << path;
    }
  }

#ifdef Q_OS_WIN
  QSettings registry(QStringLiteral("HKEY_CURRENT_USER\\Software\\FFChan"), QSettings::NativeFormat);
  QStringList legacyGroups;
  for (const QString &group : registry.childGroups()) {
    // Shell, Capabilities and Installer under HKCU\Software\FFChan belong to
    // active Explorer integration and NSIS installer metadata, not old
    // QSettings persistence.
    if (group != QLatin1String("Shell") && group != QLatin1String("Capabilities") &&
        group != QLatin1String("Installer")) {
      legacyGroups << group;
    }
  }
  const QStringList legacyKeys = registry.childKeys();
  if (!legacyKeys.isEmpty() || !legacyGroups.isEmpty()) {
    qInfo() << "AppPaths: removing legacy FFChan registry key";
    for (const QString &group : legacyGroups)
      registry.remove(group);
    for (const QString &key : legacyKeys)
      registry.remove(key);
    registry.sync();
  }
#endif
}

void resetForTests() {
  s_dataDir.clear();
  s_resolved = false;
}

} // namespace AppPaths
} // namespace FFChan
