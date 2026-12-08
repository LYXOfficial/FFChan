#include "core/ShellIntegration.h"

#include "app/Settings.h"
#include "core/Translator.h"
#include "core/shell/LinuxContextMenu.h"
#include "core/shell/OpenWithRegistry.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QThread>
#include <QVariantMap>

namespace FFChan {

namespace {

constexpr auto kContextMenuSetting = "shell/context-menu";
constexpr auto kOpenWithSetting = "shell/open-with";
constexpr auto kAutostartSetting = "tray/autostart";

} // namespace

ShellIntegration::ShellIntegration(Translator *translator, QObject *parent)
    : QObject(parent), m_translator(translator) {}

bool ShellIntegration::contextMenuSupported() const {
#ifdef Q_OS_WIN
  return ShellRegistry::contextMenuSupported();
#elif defined(Q_OS_LINUX)
  return LinuxContextMenu::supported();
#else
  return false;
#endif
}

bool ShellIntegration::contextMenuRegistered() const {
#ifdef Q_OS_WIN
  return ShellRegistry::contextMenuRegisteredFor(executablePath());
#elif defined(Q_OS_LINUX)
  return LinuxContextMenu::anyInstalled(executablePath(), labels());
#else
  return false;
#endif
}

bool ShellIntegration::contextMenuWin11Supported() const { return ShellRegistry::win11MenuSupported(); }

bool ShellIntegration::contextMenuWin11Available() const { return ShellRegistry::win11MenuAvailable(executablePath()); }

bool ShellIntegration::contextMenuWin11Registered() const {
  return ShellRegistry::win11MenuRegisteredFor(executablePath());
}

QString ShellIntegration::win11Command() const {
  if (!contextMenuWin11Supported() || !contextMenuWin11Available())
    return QString();
  return ShellRegistry::win11CommandFor(executablePath(), !contextMenuWin11Registered());
}

QVariantList ShellIntegration::contextMenuBackends() const {
  QVariantList out;
#ifdef Q_OS_LINUX
  for (const LinuxContextMenu::BackendInfo &info : LinuxContextMenu::backends(executablePath(), labels())) {
    QVariantMap entry;
    entry.insert(QStringLiteral("key"), info.key);
    entry.insert(QStringLiteral("detected"), info.detected);
    entry.insert(QStringLiteral("installed"), info.installed);
    out.append(entry);
  }
#endif
  return out;
}

bool ShellIntegration::autostartSupported() const { return ShellRegistry::autostartSupported(); }

bool ShellIntegration::openWithSupported() const { return OpenWithRegistry::openWithSupported(); }

bool ShellIntegration::openWithSystemProvided() const {
  return OpenWithRegistry::openWithSystemProvided(executablePath());
}

bool ShellIntegration::openWithLocked() const {
  return OpenWithRegistry::openWithLocked(executablePath());
}

bool ShellIntegration::openWithRegistered() const {
  return OpenWithRegistry::openWithRegisteredFor(executablePath());
}

bool ShellIntegration::desktopShortcutSupported() const { return OpenWithRegistry::desktopShortcutSupported(); }

bool ShellIntegration::desktopShortcutExists() const { return OpenWithRegistry::desktopShortcutExists(); }

bool ShellIntegration::autostartEnabled() const { return !ShellRegistry::autostartCommand().isEmpty(); }

QString ShellIntegration::executablePath() {
  // Inside an AppImage the running binary lives in a throw-away mount; the
  // launcher users actually start (and that must be registered) is $APPIMAGE.
  const QString appImage = qEnvironmentVariable("APPIMAGE");
  if (!appImage.isEmpty() && QFileInfo::exists(appImage))
    return QFileInfo(appImage).absoluteFilePath();
  return QCoreApplication::applicationFilePath();
}

QString ShellIntegration::label(const char *key, const char *fallback) const {
  const QString name = QString::fromLatin1(key);
  if (!m_translator)
    return QString::fromLatin1(fallback);
  // Translator::tr() echoes unknown keys back; never register a raw key.
  const QString text = m_translator->tr(name);
  return text == name ? QString::fromLatin1(fallback) : text;
}

ShellMenuLabels ShellIntegration::labels() const {
  ShellMenuLabels out;
  out.root = QStringLiteral("FFChan");
  out.open = label("shell.menu.open", "Open with FFChan");
  return out;
}

bool ShellIntegration::setContextMenuEnabled(bool enabled) {
#ifdef Q_OS_LINUX
  m_contextMenuError.clear();
  m_win11Error.clear();
  m_win11Log.clear();
  const bool ok = enabled ? LinuxContextMenu::install(executablePath(), labels(), &m_contextMenuError)
                          : LinuxContextMenu::uninstall(&m_contextMenuError);
  // Persist what is really registered, so a failed attempt never leaves the
  // setting claiming an integration that does not exist.
  setSetting(QLatin1String(kContextMenuSetting), contextMenuRegistered());
  emit stateChanged();
  return ok;
#else
  if (m_contextMenuBusy)
    return false;
  const QString exe = executablePath();
  const ShellMenuLabels menuLabels = labels();
  m_contextMenuBusy = true;
  m_contextMenuError.clear();
  m_win11Error.clear();
  if (contextMenuWin11Supported() && contextMenuWin11Available())
    m_win11Log = QStringLiteral("$ ") + ShellRegistry::win11CommandFor(exe, enabled) + QStringLiteral("\n...");
  else
    m_win11Log.clear();
  emit stateChanged();

  QPointer<ShellIntegration> self(this);
  QThread *worker = QThread::create([self, enabled, exe, menuLabels]() {
    if (enabled) {
      const ShellRegistry::ContextMenuResult result = ShellRegistry::registerContextMenu(exe, menuLabels);
      if (!self)
        return;
      QMetaObject::invokeMethod(
          self,
          [self, result]() {
            if (!self)
              return;
            self->m_contextMenuBusy = false;
            self->m_contextMenuError = result.error;
            self->m_win11Error = result.win11Error;
            if (!result.win11Log.isEmpty())
              self->m_win11Log = result.win11Log;
            setSetting(QLatin1String(kContextMenuSetting), self->contextMenuRegistered());
            emit self->stateChanged();
          },
          Qt::QueuedConnection);
    } else {
      QString err;
      QString log;
      ShellRegistry::unregisterContextMenu(&err, &log);
      if (!self)
        return;
      QMetaObject::invokeMethod(
          self,
          [self, err, log]() {
            if (!self)
              return;
            self->m_contextMenuBusy = false;
            self->m_contextMenuError = err;
            if (!log.isEmpty())
              self->m_win11Log = log;
            setSetting(QLatin1String(kContextMenuSetting), self->contextMenuRegistered());
            emit self->stateChanged();
          },
          Qt::QueuedConnection);
    }
  });
  connect(worker, &QThread::finished, worker, &QObject::deleteLater);
  worker->start();
  return true;
#endif
}

bool ShellIntegration::setOpenWithEnabled(bool enabled) {
  m_openWithError.clear();
  if (openWithLocked()) {
    emit stateChanged();
    return true;
  }
  const QString exe = executablePath();
  const bool ok = enabled ? OpenWithRegistry::registerOpenWith(exe, &m_openWithError)
                          : OpenWithRegistry::unregisterOpenWith(exe, &m_openWithError);
  setSetting(QLatin1String(kOpenWithSetting), openWithRegistered() && !openWithSystemProvided());
  emit stateChanged();
  return ok;
}

bool ShellIntegration::setDesktopShortcutEnabled(bool enabled) {
  m_desktopShortcutError.clear();
  const bool ok = enabled ? OpenWithRegistry::createDesktopShortcut(executablePath(), &m_desktopShortcutError)
                          : OpenWithRegistry::removeDesktopShortcut(&m_desktopShortcutError);
  emit stateChanged();
  return ok;
}

bool ShellIntegration::setAutostartEnabled(bool enabled) {
  m_autostartError.clear();
  const bool ok = ShellRegistry::setAutostart(enabled, executablePath(), &m_autostartError);
  setSetting(QLatin1String(kAutostartSetting), autostartEnabled());
  emit stateChanged();
  return ok;
}

void ShellIntegration::syncWithSettings() {
  m_contextMenuError.clear();
  m_win11Error.clear();
  m_openWithError.clear();
  m_desktopShortcutError.clear();
  m_autostartError.clear();
  const QString exe = executablePath();
#ifdef Q_OS_LINUX
  if (getSettingBool(QLatin1String(kContextMenuSetting), false)) {
    // The portable copy moved, the UI language changed or another file
    // manager was installed since the last run: rewrite the stale menus.
    if (!LinuxContextMenu::installedFor(exe, labels()))
      LinuxContextMenu::install(exe, labels(), &m_contextMenuError);
  } else if (LinuxContextMenu::anyInstalled(exe, labels())) {
    // The setting is off but menu files survived (an older build, a deleted
    // portable config): remove them so no dead entry stays behind.
    LinuxContextMenu::uninstall(&m_contextMenuError);
  }
#else
  if (getSettingBool(QLatin1String(kContextMenuSetting), false)) {
    // The portable copy moved, the entry was removed by hand or the sparse
    // package was added since the last run: refresh silently without prompting
    // UAC at startup.
    const bool stale =
        !ShellRegistry::contextMenuRegisteredFor(exe) ||
        (ShellRegistry::win11MenuSupported() && ShellRegistry::win11MenuAvailable(exe) &&
         !ShellRegistry::win11MenuRegisteredFor(exe));
    if (stale) {
      const ShellRegistry::ContextMenuResult result =
          ShellRegistry::registerContextMenu(exe, labels(), /*allowElevation=*/false);
      m_contextMenuError = result.error;
      m_win11Error = result.win11Error;
      if (!result.win11Log.isEmpty())
        m_win11Log = result.win11Log;
    } else if (ShellRegistry::win11MenuRegisteredFor(exe)) {
      // Keep the localized Win11 label synced on language switches without
      // redeploying the sparse package.
      ShellRegistry::ensureWin11Title(labels().open);
    }
  }
#endif
  if (getSettingBool(QLatin1String(kOpenWithSetting), false)) {
    if (!OpenWithRegistry::openWithRegisteredFor(exe))
      OpenWithRegistry::registerOpenWith(exe, &m_openWithError);
  } else if (!OpenWithRegistry::openWithSystemProvided(exe) && OpenWithRegistry::hasUserOpenWithRegistration()) {
    OpenWithRegistry::unregisterOpenWith(QString(), &m_openWithError);
  }
  if (OpenWithRegistry::hasUserDesktopShortcut() && !OpenWithRegistry::desktopShortcutMatches(exe)) {
    OpenWithRegistry::createDesktopShortcut(exe, &m_desktopShortcutError);
  }
  if (getSettingBool(QLatin1String(kAutostartSetting), false) &&
      ShellRegistry::autostartCommand() != ShellRegistry::autostartCommandFor(exe)) {
    ShellRegistry::setAutostart(true, exe, &m_autostartError);
  }
  emit stateChanged();
}

} // namespace FFChan
