#include "core/shell/LinuxContextMenu.h"

#include "core/shell/LinuxMenuFiles.h"
#include "core/shell/OpenWithRegistry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>

#include <initializer_list>

namespace FFChan {
namespace LinuxContextMenu {

namespace {

void setError(QString *error, const QString &message) {
  if (error)
    *error = message;
}

QString dataHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }

bool hasExecutable(const char *name) { return !QStandardPaths::findExecutable(QLatin1String(name)).isEmpty(); }

QString sessionDesktops() {
  QStringList parts;
  parts << qEnvironmentVariable("XDG_CURRENT_DESKTOP") << qEnvironmentVariable("XDG_SESSION_DESKTOP")
        << qEnvironmentVariable("DESKTOP_SESSION");
  return parts.join(QLatin1Char(';')).toUpper();
}

bool sessionMatches(std::initializer_list<const char *> names) {
  const QString session = sessionDesktops();
  for (const char *name : names) {
    if (session.contains(QLatin1String(name)))
      return true;
  }
  return false;
}

bool detectBackend(Backend backend) {
  switch (backend) {
  case Backend::Kde:
    return sessionMatches({"KDE", "PLASMA"}) || hasExecutable("dolphin") || hasExecutable("plasmashell") ||
           hasExecutable("konqueror");
  case Backend::Gnome:
    return sessionMatches({"GNOME", "UNITY", "BUDGIE", "PANTHEON"}) || hasExecutable("nautilus");
  case Backend::Nemo:
    return sessionMatches({"CINNAMON"}) || hasExecutable("nemo");
  case Backend::Thunar:
    return sessionMatches({"XFCE"}) || hasExecutable("thunar");
  case Backend::Caja:
    return sessionMatches({"MATE"}) || hasExecutable("caja");
  case Backend::Pcmanfm:
    return sessionMatches({"LXQT", "LXDE"}) || hasExecutable("pcmanfm-qt") || hasExecutable("pcmanfm");
  }
  return false;
}

// Single-quoted POSIX argument. KShell (service menus), g_shell_parse_argv
// (Nemo) and /bin/sh (Thunar commands, generated scripts) all understand it.
// Percent signs are doubled separately for Exec/command fields, where a single
// `%` starts a field code.
QString shellQuote(const QString &value) {
  QString out;
  out.reserve(value.size() + 2);
  out += QLatin1Char('\'');
  for (const QChar character : value) {
    if (character == QLatin1Char('\''))
      out += QStringLiteral("'\\''");
    else
      out += character;
  }
  out += QLatin1Char('\'');
  return out;
}

QString execQuoted(const QString &value) {
  QString quoted = shellQuote(value);
  quoted.replace(QLatin1Char('%'), QStringLiteral("%%"));
  return quoted;
}

QString xmlEscape(QString value) {
  value.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
  value.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
  value.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
  value.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
  return value;
}

QString menuLabel(const ShellMenuLabels &labels) {
  return labels.open.isEmpty() ? QStringLiteral("Open with FFChan") : labels.open;
}

} // namespace

bool supported() {
#ifdef Q_OS_LINUX
  return true;
#else
  return false;
#endif
}

QString backendKey(Backend backend) {
  switch (backend) {
  case Backend::Kde:
    return QStringLiteral("kde");
  case Backend::Gnome:
    return QStringLiteral("gnome");
  case Backend::Nemo:
    return QStringLiteral("nemo");
  case Backend::Thunar:
    return QStringLiteral("thunar");
  case Backend::Caja:
    return QStringLiteral("caja");
  case Backend::Pcmanfm:
    return QStringLiteral("pcmanfm");
  }
  return QString();
}

QVector<Backend> allBackends() {
  return {Backend::Kde, Backend::Gnome, Backend::Nemo, Backend::Thunar, Backend::Caja, Backend::Pcmanfm};
}

QVector<Backend> detectedBackends() {
  QVector<Backend> out;
  for (const Backend backend : allBackends()) {
    if (detectBackend(backend))
      out.append(backend);
  }
  return out;
}

QVector<Backend> targets() {
  const QVector<Backend> detected = detectedBackends();
  return detected.isEmpty() ? allBackends() : detected;
}

QVector<BackendInfo> backends(const QString &exePath, const ShellMenuLabels &labels) {
  const QString icon = menuIcon();
  QVector<BackendInfo> out;
  for (const Backend backend : allBackends()) {
    BackendInfo info;
    info.backend = backend;
    info.key = backendKey(backend);
    info.detected = detectBackend(backend);
    info.installed = LinuxMenuFiles::installed(backend, exePath, labels, icon);
    out.append(info);
  }
  return out;
}

bool install(const QString &exePath, const ShellMenuLabels &labels, QString *error) {
  if (exePath.isEmpty()) {
    setError(error, QStringLiteral("empty executable path"));
    return false;
  }
  QString iconError;
  if (!ensureIcon(&iconError))
    qWarning() << "LinuxContextMenu: icon not installed:" << iconError;
  const QString icon = menuIcon();
  QStringList errors;
  for (const Backend backend : targets()) {
    QString backendError;
    if (!LinuxMenuFiles::install(backend, exePath, labels, icon, &backendError))
      errors << backendKey(backend) + QStringLiteral(": ") + backendError;
  }
  if (!errors.isEmpty())
    setError(error, errors.join(QStringLiteral("; ")));
  // A partially successful install still gives the user a working menu in at
  // least some file managers, so the switch follows the real state.
  return anyInstalled(exePath, labels);
}

bool installBackend(Backend backend, const QString &exePath, const ShellMenuLabels &labels, QString *error) {
  if (exePath.isEmpty()) {
    setError(error, QStringLiteral("empty executable path"));
    return false;
  }
  QString iconError;
  if (!ensureIcon(&iconError))
    qWarning() << "LinuxContextMenu: icon not installed:" << iconError;
  if (!LinuxMenuFiles::install(backend, exePath, labels, menuIcon(), error))
    return false;
  return LinuxMenuFiles::installed(backend, exePath, labels, menuIcon());
}

bool uninstall(QString *error) {
  QStringList errors;
  for (const Backend backend : allBackends()) {
    QString backendError;
    if (!LinuxMenuFiles::remove(backend, &backendError))
      errors << backendKey(backend) + QStringLiteral(": ") + backendError;
  }
  if (!OpenWithRegistry::hasUserOpenWithRegistration() && !OpenWithRegistry::desktopShortcutExists())
    removeIcon();
  if (!errors.isEmpty()) {
    setError(error, errors.join(QStringLiteral("; ")));
    return false;
  }
  return true;
}

bool anyInstalled(const QString &exePath, const ShellMenuLabels &labels) {
  const QString icon = menuIcon();
  for (const Backend backend : targets()) {
    if (LinuxMenuFiles::installed(backend, exePath, labels, icon))
      return true;
  }
  return false;
}

bool installedFor(const QString &exePath, const ShellMenuLabels &labels) {
  const QVector<Backend> wanted = targets();
  if (wanted.isEmpty())
    return false;
  const QString icon = menuIcon();
  for (const Backend backend : wanted) {
    if (!LinuxMenuFiles::installed(backend, exePath, labels, icon))
      return false;
  }
  return true;
}

QString iconPath() { return QDir(dataHome()).filePath(QStringLiteral("icons/hicolor/256x256/apps/ffchan.png")); }

QString menuIcon() { return QFileInfo::exists(iconPath()) ? iconPath() : QStringLiteral("video-x-generic"); }

bool ensureIcon(QString *error) {
  const QString path = iconPath();
  if (QFileInfo(path).size() > 0)
    return true;
  QFile resource(QStringLiteral(":/icon.png"));
  if (!resource.open(QIODevice::ReadOnly)) {
    setError(error, QStringLiteral(":/icon.png: not available"));
    return false;
  }
  const QByteArray bytes = resource.readAll();
  if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
    setError(error, QFileInfo(path).absolutePath() + QStringLiteral(": cannot create directory"));
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
    return false;
  }
  file.write(bytes);
  if (!file.commit()) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
    return false;
  }
  return true;
}

void removeIcon() { QFile::remove(iconPath()); }

QString kdeServiceMenuContent(const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  // The command is written twice on purpose: the service itself needs an Exec
  // (KIO runs the service when it has no usable command and then tries to
  // execute the clicked file, which fails with "you are not authorized to
  // execute this file"), and the single action needs one for the menu entry
  // Dolphin actually lists. No X-KDE-Priority=TopLevel / X-KDE-Submenu, so the
  // entry stays in Dolphin's "Actions" submenu.
  return QStringLiteral("[Desktop Entry]\n"
                        "Type=Service\n"
                        "ServiceTypes=KonqPopupMenu/Plugin\n"
                        "X-KDE-ServiceTypes=KonqPopupMenu/Plugin\n"
                        "MimeType=all/allfiles;all/all;application/octet-stream;inode/directory;\n"
                        "Icon=%1\n"
                        "Name=%2\n"
                        "Exec=%3 %F\n"
                        "Actions=ffchan-open;\n"
                        "\n[Desktop Action ffchan-open]\n"
                        "Name=%2\n"
                        "Icon=%1\n"
                        "Exec=%3 %F\n")
      .arg(icon, menuLabel(labels), execQuoted(exePath));
}

QString nemoActionContent(const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  // Nemo lists each action at the top level, exactly like the Windows verb.
  return QStringLiteral("[Nemo Action]\n"
                        "Active=true\n"
                        "Name=%1\n"
                        "Comment=%2\n"
                        "Exec=%3 %F\n"
                        "Icon-Name=%4\n"
                        "Selection=notnone\n"
                        "Extensions=any;\n"
                        "Quote=double\n")
      .arg(menuLabel(labels), labels.root, execQuoted(exePath), icon);
}

QString thunarActionBlock(const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  // Thunar expands %F itself and shell-quotes every path, so the placeholder
  // must stay unquoted; the executable path is still quoted for /bin/sh.
  const QString command = shellQuote(exePath) + QStringLiteral(" %F");
  const QString label = xmlEscape(menuLabel(labels));
  return QStringLiteral("<action>\n"
                        "  <icon>%1</icon>\n"
                        "  <name>%2</name>\n"
                        "  <unique-id>ffchan-open</unique-id>\n"
                        "  <command>%3</command>\n"
                        "  <description>%2</description>\n"
                        "  <patterns>*</patterns>\n"
                        "  <directories/>\n"
                        "  <audio-files/>\n"
                        "  <image-files/>\n"
                        "  <other-files/>\n"
                        "  <text-files/>\n"
                        "  <video-files/>\n"
                        "</action>\n")
      .arg(xmlEscape(icon), label, xmlEscape(command));
}

QString pcmanfmActionContent(const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  // DES-EMA (Desktop Entry Extension - Menu Actions) used by PCManFM /
  // PCManFM-Qt. Highly experimental and untested on real LXDE / LXQt hosts.
  return QStringLiteral("[Desktop Entry]\n"
                        "Type=Action\n"
                        "Name=%1\n"
                        "Tooltip=%1\n"
                        "Icon=%2\n"
                        "Profiles=profile-zero;\n"
                        "\n[X-Action-Profile profile-zero]\n"
                        "MimeTypes=all/all;all/allfiles;inode/directory;\n"
                        "SelectionCount=>0\n"
                        "Exec=%3 %F\n")
      .arg(menuLabel(labels), icon, execQuoted(exePath));
}

QString scriptContent(const QString &exePath) {
  const QString command = shellQuote(exePath) + QStringLiteral(" \"$@\"");
  // Nautilus/Caja run scripts with the viewed folder as working directory and
  // hand relative file names to argv; the newline-separated environment
  // variables contain absolute paths, which is also what a second FFChan
  // instance needs to resolve them after forwarding the request.
  return QStringLiteral("#!/bin/sh\n"
                        "# Generated by FFChan for the file manager context menu.\n"
                        "# Manage it from FFChan Settings > Desktop context menu.\n"
                        "paths=${NAUTILUS_SCRIPT_SELECTED_FILE_PATHS:-$CAJA_SCRIPT_SELECTED_FILE_PATHS}\n"
                        "if [ -z \"$paths\" ] && [ \"$#\" -eq 0 ]; then\n"
                        "  paths=${NAUTILUS_SCRIPT_SELECTED_URIS:-$CAJA_SCRIPT_SELECTED_URIS}\n"
                        "fi\n"
                        "if [ -n \"$paths\" ]; then\n"
                        "  old_ifs=$IFS\n"
                        "  IFS='\n"
                        "'\n"
                        "  set -f\n"
                        "  set -- $paths\n"
                        "  IFS=$old_ifs\n"
                        "elif [ \"$#\" -eq 0 ]; then\n"
                        "  uri=${NAUTILUS_SCRIPT_CURRENT_URI:-$CAJA_SCRIPT_CURRENT_URI}\n"
                        "  if [ -n \"$uri\" ]; then\n"
                        "    set -- \"$uri\"\n"
                        "  fi\n"
                        "fi\n"
                        "exec %1\n")
      .arg(command);
}

QString scriptFileName(const ShellMenuLabels &labels) {
  QString name = menuLabel(labels);
  name.replace(QLatin1Char('/'), QStringLiteral("-"));
  name.replace(QLatin1Char('\\'), QStringLiteral("-"));
  name = name.trimmed();
  return name.isEmpty() ? QStringLiteral("Open with FFChan") : name;
}

} // namespace LinuxContextMenu
} // namespace FFChan
