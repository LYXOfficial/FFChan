#pragma once

#include <QString>

namespace FFChan {
namespace ShellRegistry {

// Windows 11 modern context menu backed by FFChanShell.dll + FFChanShell.msix.
bool win11MenuSupported();
bool win11MenuAvailable(const QString &exePath);
bool win11MenuRegisteredFor(const QString &exePath);
QString win11CommandFor(const QString &exePath, bool registerAction);
bool ensureWin11Title(const QString &label, QString *error);

bool registerWin11Handler(const QString &exePath, const QString &label, bool allowElevation, QString *error,
                          QString *logOut = nullptr);
bool removeWin11Handler(QString *error, QString *logOut = nullptr);

} // namespace ShellRegistry
} // namespace FFChan
