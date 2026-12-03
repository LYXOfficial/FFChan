#pragma once

#include <QString>

namespace FFChan {
namespace AppPaths {

// Directory that stores FFChan's own portable files.
//
// Resolution order (see resolveDataDirectory()):
//   1. <AppImage-dir>  (directory containing the running .AppImage, when any)
//   2. <app-dir>       (directory containing the FFChan executable)
//   3. <cwd>           (the directory FFChan was launched from)
//   4. user config dir (QStandardPaths::AppConfigLocation)
//
// A candidate that already contains a config file wins immediately; otherwise
// the first writable candidate is used.
QString dataDirectory();

// Absolute path of ffchan_config.yaml / ffchan_history.json.
QString configFilePath();
QString historyFilePath();

// Directory containing the running .AppImage, or an empty string when FFChan
// was not started from an AppImage ($APPIMAGE is set by the AppImage runtime).
QString appImageDirectory();

// Pure resolver used by dataDirectory() and by unit tests. Empty appImageDir is
// allowed. userConfigDir is the final fallback when no candidate is writable.
QString resolveDataDirectory(const QString &appImageDir, const QString &appDir, const QString &cwd,
                             const QString &userConfigDir);

// Renames legacy config.yaml / history.json in |dir| to the ffchan_* names.
// Returns the absolute config path (whether or not a legacy file existed).
QString migrateLegacyFiles(const QString &dir);

// Drop the cached directory (unit tests only).
void resetForTests();

} // namespace AppPaths
} // namespace FFChan
