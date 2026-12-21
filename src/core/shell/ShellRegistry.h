#pragma once

#include <QString>

namespace FFChan {

// Localized labels of the Explorer context-menu entries. The caller fills them
// from the Translator so this module stays free of UI dependencies.
struct ShellMenuLabels {
  QString root; // app name used in comments/group labels ("FFChan")
  QString open; // the single menu entry: "Open with FFChan"
};

// Per-user OS integration: Explorer context menus and "start with the
// session" registration. Windows registers the classic menu through plain
// verbs (the whole menu on Windows 10, "Show more options" on Windows 11). On
// Windows 11, FFChanShell.dll + FFChanShell.msix (a sparse MSIX package)
// register the top-level modern menu entry via desktop4:FileExplorerContextMenus.
// Everything except trusting a self-signed certificate for the first time on
// portable builds (one-time certutil into LocalMachine\TrustedPeople; the NSIS
// installer does this at install time) stays under HKCU with no admin rights.
namespace ShellRegistry {

struct ContextMenuResult {
  bool classic = false; // classic verbs registered
  bool win11 = false;   // Windows 11 sparse package registered
  QString error;        // why the classic registration failed
  QString win11Error;   // why the Windows 11 sparse package could not be registered
  QString win11Log;     // executed PowerShell / certutil commands and output
};

bool contextMenuSupported();

// Creates (or refreshes) both menus. Stale classic entries are wiped first so
// a moved portable copy or a language switch never leaves old labels behind.
// When |allowElevation| is true, portable builds may prompt once via UAC to
// trust FFChanShell.cer in LocalMachine\TrustedPeople if not already trusted.
ContextMenuResult registerContextMenu(const QString &exePath, const ShellMenuLabels &labels,
                                      bool allowElevation = true);
bool unregisterContextMenu(QString *error, QString *win11Log = nullptr);
// Independent controls for Windows classic registry verbs vs Win11 sparse package.
bool registerClassicContextMenu(const QString &exePath, const ShellMenuLabels &labels, QString *error);
bool unregisterClassicContextMenu(QString *error);
bool registerWin11ContextMenu(const QString &exePath, const ShellMenuLabels &labels, bool allowElevation,
                              QString *error, QString *win11Log = nullptr);
bool unregisterWin11ContextMenu(QString *error, QString *win11Log = nullptr);
// True when the classic file verb exists and points at |exePath|.
bool contextMenuRegisteredFor(const QString &exePath);
// Windows 11 menu: OS is Windows 11+ / handler DLL + MSIX exist / registered for |exePath|.
bool win11MenuSupported();
bool win11MenuAvailable(const QString &exePath);
bool win11MenuRegisteredFor(const QString &exePath);
QString win11CommandFor(const QString &exePath, bool registerAction);
bool ensureWin11Title(const QString &label, QString *error = nullptr);

bool autostartSupported();
// The command this platform registers for |exePath| (always starts hidden).
QString autostartCommandFor(const QString &exePath);
bool setAutostart(bool enabled, const QString &exePath, QString *error);
// Reads back the registered launch command; empty when autostart is off.
QString autostartCommand();

} // namespace ShellRegistry
} // namespace FFChan
