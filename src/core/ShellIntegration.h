#pragma once

#include "core/shell/ShellRegistry.h"

#include <QObject>
#include <QString>
#include <QVariantList>

namespace FFChan {

class Translator;

// QML-facing facade over ShellRegistry & OpenWithRegistry. Owns the settings
// that control OS integration (shell/context-menu, shell/open-with,
// tray/autostart) and keeps registrations in sync with the current executable
// path and UI language.
class ShellIntegration : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool contextMenuSupported READ contextMenuSupported CONSTANT)
  Q_PROPERTY(bool contextMenuRegistered READ contextMenuRegistered NOTIFY stateChanged)
  Q_PROPERTY(bool contextMenuBusy READ contextMenuBusy NOTIFY stateChanged)
  Q_PROPERTY(QString contextMenuError READ contextMenuError NOTIFY stateChanged)
  Q_PROPERTY(bool contextMenuWin11Supported READ contextMenuWin11Supported CONSTANT)
  Q_PROPERTY(bool contextMenuWin11Available READ contextMenuWin11Available CONSTANT)
  Q_PROPERTY(bool contextMenuWin11Registered READ contextMenuWin11Registered NOTIFY stateChanged)
  Q_PROPERTY(QString contextMenuWin11Error READ contextMenuWin11Error NOTIFY stateChanged)
  Q_PROPERTY(QString win11Command READ win11Command NOTIFY stateChanged)
  Q_PROPERTY(QString win11Log READ win11Log NOTIFY stateChanged)
  // Linux: one row per supported file manager ({key, detected, installed}).
  Q_PROPERTY(QVariantList contextMenuBackends READ contextMenuBackends NOTIFY stateChanged)
  Q_PROPERTY(bool openWithSupported READ openWithSupported CONSTANT)
  Q_PROPERTY(bool openWithSystemProvided READ openWithSystemProvided NOTIFY stateChanged)
  Q_PROPERTY(bool openWithLocked READ openWithLocked NOTIFY stateChanged)
  Q_PROPERTY(bool openWithRegistered READ openWithRegistered NOTIFY stateChanged)
  Q_PROPERTY(QString openWithError READ openWithError NOTIFY stateChanged)
  Q_PROPERTY(bool desktopShortcutSupported READ desktopShortcutSupported CONSTANT)
  Q_PROPERTY(bool desktopShortcutExists READ desktopShortcutExists NOTIFY stateChanged)
  Q_PROPERTY(QString desktopShortcutError READ desktopShortcutError NOTIFY stateChanged)
  Q_PROPERTY(QString executablePath READ currentExecutablePath CONSTANT)
  Q_PROPERTY(bool autostartSupported READ autostartSupported CONSTANT)
  Q_PROPERTY(bool autostartEnabled READ autostartEnabled NOTIFY stateChanged)
  Q_PROPERTY(QString autostartError READ autostartError NOTIFY stateChanged)
public:
  explicit ShellIntegration(Translator *translator, QObject *parent = nullptr);

  bool contextMenuSupported() const;
  bool contextMenuRegistered() const;
  bool contextMenuBusy() const { return m_contextMenuBusy; }
  QString contextMenuError() const { return m_contextMenuError; }
  // Windows 11 menu: Windows 11+ host / sparse package files present / registered.
  bool contextMenuWin11Supported() const;
  bool contextMenuWin11Available() const;
  bool contextMenuWin11Registered() const;
  QString contextMenuWin11Error() const { return m_win11Error; }
  QString win11Command() const;
  QString win11Log() const { return m_win11Log; }
  QVariantList contextMenuBackends() const;
  bool openWithSupported() const;
  bool openWithSystemProvided() const;
  bool openWithLocked() const;
  bool openWithRegistered() const;
  QString openWithError() const { return m_openWithError; }
  bool desktopShortcutSupported() const;
  bool desktopShortcutExists() const;
  QString desktopShortcutError() const { return m_desktopShortcutError; }
  bool autostartSupported() const;
  bool autostartEnabled() const;
  QString autostartError() const { return m_autostartError; }

  // Executable Explorer / the session should launch (AppImage-aware).
  static QString executablePath();
  // Non-static accessor for the QML property (moc reads properties on instances).
  QString currentExecutablePath() const { return executablePath(); }

  // Register / unregister and persist the resulting state. Returns false when
  // the platform refused; the reason is then in contextMenuError().
  Q_INVOKABLE bool setContextMenuEnabled(bool enabled);
  Q_INVOKABLE bool setClassicContextMenuEnabled(bool enabled);
  Q_INVOKABLE bool setWin11ContextMenuEnabled(bool enabled);
  Q_INVOKABLE bool setOpenWithEnabled(bool enabled);
  Q_INVOKABLE bool setDesktopShortcutEnabled(bool enabled);
  Q_INVOKABLE bool setAutostartEnabled(bool enabled);

  // Re-applies the persisted settings: a portable copy that moved or a
  // language switch refreshes stale entries, nothing is created otherwise.
  void syncWithSettings();

signals:
  void stateChanged();

private:
  ShellMenuLabels labels() const;
  QString label(const char *key, const char *fallback) const;

  Translator *m_translator = nullptr;
  bool m_contextMenuBusy = false;
  QString m_contextMenuError;
  QString m_win11Error;
  QString m_win11Log;
  QString m_openWithError;
  QString m_desktopShortcutError;
  QString m_autostartError;
};

} // namespace FFChan
