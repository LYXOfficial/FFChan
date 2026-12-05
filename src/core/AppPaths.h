#pragma once

#include <QString>

namespace FFChan {
namespace AppPaths {

// Directory that stores FFChan's own portable files.
//
// Resolution order (see resolveDataDirectory()):
//   1. <AppImage-dir>  (directory containing the running .AppImage, when any)
//   2. <app-dir>       (directory containing the FFChan executable)
//   3. user config dir (QStandardPaths::AppConfigLocation)
//
// A candidate that already contains a config file wins immediately; otherwise
// the first writable candidate is used. The launch working directory is
// deliberately NOT a candidate: launching FFChan from a random folder must not
// scatter another ffchan_config.yaml next to whatever the shell happened to be
// in.
QString dataDirectory();

// Absolute path of ffchan_config.yaml / ffchan_history.json.
QString configFilePath();
QString historyFilePath();

// Absolute path of the single-instance lock file.
//
// The lock deliberately does NOT live in dataDirectory(): that directory may be
// read-only (AppImage) and must stay free of runtime litter. It is written to a
// fixed per-user runtime directory instead — %TEMP%\FFChan on Windows,
// $TMPDIR/ffchan-<uid> (usually /tmp/ffchan-<uid>) elsewhere. The data directory
// is still encoded in the file name, so separate portable copies (different
// FFCHAN_CONFIG_DIR) can run side by side.
QString instanceLockPath();

// Directory containing the running .AppImage, or an empty string when FFChan
// was not started from an AppImage ($APPIMAGE is set by the AppImage runtime).
QString appImageDirectory();

// Pure resolver used by dataDirectory() and by unit tests. Empty appImageDir is
// allowed. userConfigDir is the final fallback when no candidate is writable.
QString resolveDataDirectory(const QString &appImageDir, const QString &appDir, const QString &userConfigDir);

// Renames legacy config.yaml / history.json in |dir| to the ffchan_* names.
// Returns the absolute config path (whether or not a legacy file existed).
QString migrateLegacyFiles(const QString &dir);

// One-time purge of pre-YAML configuration backends. Older FFChan builds used
// QSettings, which wrote a redundant FFChan.conf (Linux NativeFormat) or
// FFChan.ini (IniFormat) outside the portable data directory, and on Windows
// also HKCU\Software\FFChan. Those are stale mirrors of ffchan_config.yaml;
// this backs the files up as *.legacy-<ts>.bak and clears the registry key.
// Only files that look like a former FFChan settings backend are touched.
// Safe to call on every start.
void cleanupLegacyArtifacts();

// Drop the cached directory (unit tests only).
void resetForTests();

} // namespace AppPaths
} // namespace FFChan
