#pragma once

#include <QString>

namespace FFChan {
namespace OpenWithRegistry {

// Returns true on Windows and Linux where per-user Open With registration and
// desktop shortcuts are supported.
bool openWithSupported();

// True when a system package (/usr/share/applications/ffchan.desktop) or
// installer (HKLM) already registers this executable for "Open With".
bool openWithSystemProvided(const QString &exePath);

// True when the system registration is managed outside the user's control
// (e.g. a Linux distro package in /usr/share/applications) and cannot be
// toggled off from Settings.
bool openWithLocked(const QString &exePath);

// True when this executable is registered as an "Open With" candidate (either
// system-wide or per-user).
bool openWithRegisteredFor(const QString &exePath);

// True when a per-user "Open With" registration exists (even if stale/moved).
bool hasUserOpenWithRegistration();

bool registerOpenWith(const QString &exePath, QString *error);
bool unregisterOpenWith(const QString &exePath, QString *error);

// macOS: LaunchServices re-adds a bundle every time it is launched, so an app
// with the feature switched off reappears in "Open With" after each run. This
// drops the registration again in a detached process (no UI stall). No-op on
// other platforms.
void applyRegistrationOnLaunch(bool enabled);

bool desktopShortcutSupported();
bool desktopShortcutExists();
bool hasUserDesktopShortcut();
bool desktopShortcutMatches(const QString &exePath);
bool createDesktopShortcut(const QString &exePath, QString *error);
bool removeDesktopShortcut(QString *error);

} // namespace OpenWithRegistry
} // namespace FFChan
