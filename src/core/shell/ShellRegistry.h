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
// session" registration. Windows registers two menus: the classic one through
// plain verbs (Windows 10, "Show more options" on Windows 11) and the modern
// Windows 11 menu through the FFChanShell.dll COM handler. Everything is
// written under HKCU, so no administrator rights are needed, and every function
// is a safe no-op on platforms that do not support it.
namespace ShellRegistry {

struct ContextMenuResult {
  bool classic = false; // legacy verbs registered
  bool win11 = false;   // Windows 11 COM handler registered
  QString error;        // why the classic registration failed
  QString win11Error;   // why the Windows 11 handler is missing
};

bool contextMenuSupported();

// Creates (or refreshes) both menus. Stale entries are wiped first so a moved
// portable copy or a language switch never leaves old labels behind. The
// classic verbs are mandatory; the Windows 11 handler is best effort because
// it needs FFChanShell.dll next to the executable.
ContextMenuResult registerContextMenu(const QString &exePath, const ShellMenuLabels &labels);
bool unregisterContextMenu(QString *error);
// True when the classic file verb exists and points at |exePath|.
bool contextMenuRegisteredFor(const QString &exePath);
// Windows 11 menu: the handler DLL exists / is registered for |exePath|.
bool win11MenuAvailable(const QString &exePath);
bool win11MenuRegisteredFor(const QString &exePath);

bool autostartSupported();
// The command this platform registers for |exePath| (always starts hidden).
QString autostartCommandFor(const QString &exePath);
bool setAutostart(bool enabled, const QString &exePath, QString *error);
// Reads back the registered launch command; empty when autostart is off.
QString autostartCommand();

} // namespace ShellRegistry
} // namespace FFChan
