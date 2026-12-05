#include "core/shell/ShellRegistry.h"

#include "core/shell/ShellCli.h"
#include "shell/FFChanShellGuids.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <initializer_list>

namespace FFChan {
namespace ShellRegistry {

namespace {

void setError(QString *error, const QString &message) {
  if (error)
    *error = message;
}

QString statusText(QSettings::Status status) {
  switch (status) {
  case QSettings::NoError:
    return QStringLiteral("ok");
  case QSettings::AccessError:
    return QStringLiteral("access denied");
  case QSettings::FormatError:
    return QStringLiteral("format error");
  }
  return QStringLiteral("unknown error");
}

#ifdef Q_OS_WIN

constexpr auto kVerbName = "FFChan";
constexpr auto kAutostartValue = "FFChan";

// Registry keys address their *unnamed* ("(Default)") value through the
// literal name "Default": QSettings maps it to the empty value name, and it
// rejects an empty key outright ("QSettings::setValue: Empty key passed").
// Passing QString() there silently wrote nothing, which left every verb
// without a command line and Explorer complaining that no app handles the
// file.
const QString kUnnamedValue = QStringLiteral("Default");

// Files, folders and the folder background. The placeholder is what Explorer
// substitutes: %1 for the clicked item, %V for the folder being displayed.
struct Scope {
  const char *key;
  const char *placeholder;
};
constexpr Scope kScopes[] = {
    {"*", "%1"},
    {"Directory", "%1"},
    {"Directory\\Background", "%V"},
};

QString verbKeyPath(const char *scope) {
  return QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\%1\\shell\\%2")
      .arg(QLatin1String(scope), QLatin1String(kVerbName));
}

QString shellKeyPath(const char *scope) {
  return QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\%1\\shell").arg(QLatin1String(scope));
}

// One plain verb: "Open with FFChan". The quick Convert presets live in the
// app (floating widget / CLI), not in the shell context menu.
//
// Explorer substitutes %1 / %V verbatim and never quotes the result itself, so
// the quotes have to be part of the registered command: unquoted, every path
// containing a space reaches the app as several arguments.
QString entryCommand(const QString &exePath, const char *placeholder) {
  return ShellCli::quoteWindowsArgument(exePath) + QStringLiteral(" \"") + QLatin1String(placeholder) +
         QLatin1Char('"');
}

QString runKeyPath() { return QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"); }

// Windows 11 menu: the COM handler FFChanShell.dll, loaded by Explorer through
// IExplorerCommand. The localized titles are stored next to the CLSID so a
// language switch only needs a re-registration, never a rebuilt DLL.
QString clsidKeyPath() {
  return QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\CLSID\\%1").arg(QLatin1String(FFCHAN_SHELL_CLSID));
}

QString handlerParentKeyPath(const char *scope) {
  return QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\%1\\shellex\\ContextMenuHandlers")
      .arg(QLatin1String(scope));
}

QString handlerKeyPath(const char *scope) {
  return handlerParentKeyPath(scope) + QStringLiteral("\\%1").arg(QLatin1String(kVerbName));
}

QString shellDllPath(const QString &exePath) {
  const QString path = QDir(QFileInfo(exePath).absolutePath()).filePath(QLatin1String(FFCHAN_SHELL_DLL));
  return QDir::toNativeSeparators(path);
}

bool writeKey(const QString &path, const std::initializer_list<QPair<QString, QString>> &values, QString *error) {
  QSettings key(path, QSettings::NativeFormat);
  for (const auto &value : values)
    key.setValue(value.first, value.second);
  key.sync();
  if (key.status() == QSettings::NoError)
    return true;
  setError(error, path + QStringLiteral(": ") + statusText(key.status()));
  return false;
}

// Registers the Windows 11 handler; |error| explains a missing DLL or a
// registry failure.
bool registerWin11Handler(const QString &exePath, const ShellMenuLabels &labels, QString *error) {
  const QString dll = shellDllPath(exePath);
  if (!QFileInfo::exists(dll)) {
    setError(error, QStringLiteral("%1 not found next to the executable").arg(QLatin1String(FFCHAN_SHELL_DLL)));
    return false;
  }
  if (!writeKey(clsidKeyPath(), {{kUnnamedValue, QStringLiteral("FFChan")}}, error))
    return false;
  if (!writeKey(clsidKeyPath() + QStringLiteral("\\InprocServer32"),
                {{kUnnamedValue, dll}, {QStringLiteral("ThreadingModel"), QLatin1String(FFCHAN_SHELL_THREADING)}}, error)) {
    return false;
  }
  const QString titles = clsidKeyPath() + QStringLiteral("\\") + QLatin1String(FFCHAN_SHELL_TITLES_SUBKEY);
  if (!writeKey(titles, {{QStringLiteral("open"), labels.open}}, error))
    return false;
  for (const Scope &scope : kScopes) {
    if (!writeKey(handlerKeyPath(scope.key), {{kUnnamedValue, QLatin1String(FFCHAN_SHELL_CLSID)}}, error))
      return false;
  }
  return true;
}

bool removeWin11Handler(QString *error) {
  bool ok = true;
  for (const Scope &scope : kScopes) {
    QSettings parent(handlerParentKeyPath(scope.key), QSettings::NativeFormat);
    if (!parent.childGroups().contains(QLatin1String(kVerbName)))
      continue;
    parent.remove(QLatin1String(kVerbName));
    parent.sync();
    if (parent.status() != QSettings::NoError) {
      setError(error, handlerParentKeyPath(scope.key) + QStringLiteral(": ") + statusText(parent.status()));
      ok = false;
    }
  }
  QSettings classes(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\CLSID"), QSettings::NativeFormat);
  if (classes.childGroups().contains(QLatin1String(FFCHAN_SHELL_CLSID))) {
    classes.remove(QLatin1String(FFCHAN_SHELL_CLSID));
    classes.sync();
    if (classes.status() != QSettings::NoError) {
      setError(error, QStringLiteral("CLSID: ") + statusText(classes.status()));
      ok = false;
    }
  }
  return ok;
}

#else

QString autostartFilePath() {
  const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  return QDir(base).filePath(QStringLiteral("autostart/ffchan.desktop"));
}

#endif // Q_OS_WIN

} // namespace

bool contextMenuSupported() {
#ifdef Q_OS_WIN
  return true;
#else
  return false;
#endif
}

ContextMenuResult registerContextMenu(const QString &exePath, const ShellMenuLabels &labels) {
  ContextMenuResult result;
#ifdef Q_OS_WIN
  if (exePath.isEmpty()) {
    result.error = QStringLiteral("empty executable path");
    return result;
  }
  // Drop the previous entries first: labels, the executable path and the
  // handler DLL may all have changed since the last registration.
  unregisterContextMenu(nullptr);

  const QString label = labels.open.isEmpty() ? QStringLiteral("Open with FFChan") : labels.open;
  for (const Scope &scope : kScopes) {
    if (!writeKey(verbKeyPath(scope.key),
                  {{QStringLiteral("MUIVerb"), label}, {QStringLiteral("Icon"), exePath + QStringLiteral(",0")}},
                  &result.error)) {
      return result;
    }
    if (!writeKey(verbKeyPath(scope.key) + QStringLiteral("\\command"),
                  {{kUnnamedValue, entryCommand(exePath, scope.placeholder)}}, &result.error)) {
      return result;
    }
  }
  result.classic = true;

  // The Windows 11 menu is best effort: without the handler DLL the classic
  // menu still works and the settings page reports why the new menu is absent.
  if (!registerWin11Handler(exePath, labels, &result.win11Error))
    qWarning() << "ShellRegistry: Windows 11 context menu not registered:" << result.win11Error;
  else
    result.win11 = true;
  return result;
#else
  Q_UNUSED(exePath);
  Q_UNUSED(labels);
  result.error = QStringLiteral("context menu integration is only available on Windows");
  return result;
#endif
}

bool unregisterContextMenu(QString *error) {
#ifdef Q_OS_WIN
  bool ok = true;
  for (const Scope &scope : kScopes) {
    QSettings parent(shellKeyPath(scope.key), QSettings::NativeFormat);
    if (!parent.childGroups().contains(QLatin1String(kVerbName)) &&
        !parent.contains(QStringLiteral("%1/MUIVerb").arg(QLatin1String(kVerbName)))) {
      continue; // nothing registered for this scope
    }
    // remove() on a group deletes the whole subtree (verb + nested commands).
    parent.remove(QLatin1String(kVerbName));
    parent.sync();
    if (parent.status() != QSettings::NoError) {
      setError(error, shellKeyPath(scope.key) + QStringLiteral(": ") + statusText(parent.status()));
      ok = false;
    }
  }
  return ok && removeWin11Handler(error);
#else
  setError(error, QStringLiteral("context menu integration is only available on Windows"));
  return false;
#endif
}

bool win11MenuAvailable(const QString &exePath) {
#ifdef Q_OS_WIN
  return !exePath.isEmpty() && QFileInfo::exists(shellDllPath(exePath));
#else
  Q_UNUSED(exePath);
  return false;
#endif
}

bool win11MenuRegisteredFor(const QString &exePath) {
#ifdef Q_OS_WIN
  if (!win11MenuAvailable(exePath))
    return false;
  QSettings inproc(clsidKeyPath() + QStringLiteral("\\InprocServer32"), QSettings::NativeFormat);
  return QString::compare(inproc.value(kUnnamedValue).toString(), shellDllPath(exePath), Qt::CaseInsensitive) == 0;
#else
  Q_UNUSED(exePath);
  return false;
#endif
}

bool contextMenuRegisteredFor(const QString &exePath) {
#ifdef Q_OS_WIN
  if (exePath.isEmpty())
    return false;
  QSettings command(verbKeyPath(kScopes[0].key) + QStringLiteral("\\command"), QSettings::NativeFormat);
  const QString expected = entryCommand(exePath, kScopes[0].placeholder);
  return command.value(kUnnamedValue).toString() == expected;
#else
  Q_UNUSED(exePath);
  return false;
#endif
}

bool autostartSupported() {
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
  return true;
#else
  return false;
#endif
}

QString autostartCommandFor(const QString &exePath) {
#ifdef Q_OS_WIN
  return ShellCli::buildShellCommand(exePath, {QStringLiteral("--tray")});
#else
  return ShellCli::quotePosixArgument(exePath) + QStringLiteral(" --tray");
#endif
}

bool setAutostart(bool enabled, const QString &exePath, QString *error) {
  if (!autostartSupported()) {
    setError(error, QStringLiteral("autostart is not supported on this platform"));
    return false;
  }
  if (enabled && exePath.isEmpty()) {
    setError(error, QStringLiteral("empty executable path"));
    return false;
  }
#ifdef Q_OS_WIN
  QSettings run(runKeyPath(), QSettings::NativeFormat);
  if (enabled)
    run.setValue(QLatin1String(kAutostartValue), autostartCommandFor(exePath));
  else
    run.remove(QLatin1String(kAutostartValue));
  run.sync();
  if (run.status() != QSettings::NoError) {
    setError(error, runKeyPath() + QStringLiteral(": ") + statusText(run.status()));
    return false;
  }
  return true;
#else
  const QString path = autostartFilePath();
  if (!enabled) {
    if (QFile::exists(path) && !QFile::remove(path)) {
      setError(error, path + QStringLiteral(": cannot remove"));
      return false;
    }
    return true;
  }
  if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
    setError(error, path + QStringLiteral(": cannot create directory"));
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
    return false;
  }
  const QString body = QStringLiteral("[Desktop Entry]\n"
                                      "Type=Application\n"
                                      "Name=FFChan\n"
                                      "Exec=%1\n"
                                      "Icon=ffchan\n"
                                      "Terminal=false\n"
                                      "X-GNOME-Autostart-enabled=true\n")
                           .arg(autostartCommandFor(exePath));
  file.write(body.toUtf8());
  if (!file.commit()) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
    return false;
  }
  return true;
#endif
}

QString autostartCommand() {
#ifdef Q_OS_WIN
  QSettings run(runKeyPath(), QSettings::NativeFormat);
  return run.value(QLatin1String(kAutostartValue)).toString();
#else
  const QString path = autostartFilePath();
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return QString();
  const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
  for (const QString &line : lines) {
    if (line.startsWith(QStringLiteral("Exec=")))
      return line.mid(5).trimmed();
  }
  return QString();
#endif
}

} // namespace ShellRegistry
} // namespace FFChan
