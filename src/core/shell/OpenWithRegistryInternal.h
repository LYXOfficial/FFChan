#pragma once

#include <QString>

#ifdef Q_OS_WIN
#include <string>
#endif

namespace FFChan {
namespace OpenWithRegistry {
namespace detail {

inline void setError(QString *error, const QString &message) {
  if (error)
    *error = message;
}

#ifdef Q_OS_WIN
QString nativeExePath(const QString &exePath);
bool runElevated(const wchar_t *file, const std::wstring &params, QString *error, const QString &cancelMsg,
                 const QString &failPrefix);
#elif defined(Q_OS_LINUX)
QString desktopEntryContent(const QString &exePath, const QString &icon);
bool writeDesktopFile(const QString &path, const QString &contents, bool executable, QString *error);
bool desktopFileMatches(const QString &path, const QString &exePath);
#endif

} // namespace detail
} // namespace OpenWithRegistry
} // namespace FFChan
