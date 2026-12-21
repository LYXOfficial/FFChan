#include "core/shell/ShellRegistry.h"

#include "core/shell/ShellCli.h"
#include "core/shell/Win11ShellPackage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QXmlStreamReader>

#include <initializer_list>

namespace FFChan {
namespace ShellRegistry {

namespace {

void setError(QString *error, const QString &message) {
  if (error)
    *error = message;
}

[[maybe_unused]] QString statusText(QSettings::Status status) {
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

// Registry paths must be native: QCoreApplication::applicationFilePath() (and
// therefore ShellIntegration::executablePath()) hands out forward slashes, and
// Explorer executes the verb through the shell rather than re-parsing argv, so
// `D:/Program Files/FFChan/FFChan.exe` made every verb fail with "Windows
// cannot access the specified device, path, or file" while the same command
// typed into PowerShell worked. Compare with the raw exePath nowhere: all
// writers and readers go through this helper.
QString nativeExePath(const QString &exePath) { return QDir::toNativeSeparators(exePath); }

// One plain verb: "Open with FFChan". The quick Convert presets live in the
// app (floating widget / CLI), not in the shell context menu.
//
// Explorer substitutes %1 / %V verbatim and never quotes the result itself, so
// the quotes have to be part of the registered command: unquoted, every path
// containing a space reaches the app as several arguments.
QString entryCommand(const QString &exePath, const char *placeholder) {
  return ShellCli::quoteWindowsArgument(nativeExePath(exePath)) + QStringLiteral(" \"") +
         QLatin1String(placeholder) + QLatin1Char('"');
}

QString runKeyPath() { return QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"); }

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

bool removeClassicVerbs(QString *error) {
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
  return ok;
}

#elif defined(Q_OS_MAC)

// macOS login items live in ~/Library/LaunchAgents/*.plist; launchd ignores the
// FreeDesktop autostart directory, so writing a .desktop file there (the Linux
// branch below) would silently do nothing.
QString autostartFilePath() {
  const QString home = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QDir(home).filePath(QStringLiteral("Library/LaunchAgents/com.ffchan.FFChan.plist"));
}

QString launchAgentLabel() { return QStringLiteral("com.ffchan.FFChan"); }

QString xmlEscape(const QString &value) {
  QString out = value;
  out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
  out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
  out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
  return out;
}

// First ProgramArguments entry of the plist we wrote (the executable). A
// hand-edited or foreign plist that does not parse simply reads as "off".
QString launchAgentProgram(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return QString();
  const QString xml = QString::fromUtf8(file.readAll());
  const int key = xml.indexOf(QStringLiteral("<key>ProgramArguments</key>"));
  if (key < 0)
    return QString();
  const int arrayStart = xml.indexOf(QStringLiteral("<array>"), key);
  const int arrayEnd = xml.indexOf(QStringLiteral("</array>"), arrayStart);
  if (arrayStart < 0 || arrayEnd < 0)
    return QString();
  QXmlStreamReader reader(xml.mid(arrayStart, arrayEnd - arrayStart));
  while (!reader.atEnd()) {
    if (reader.readNext() == QXmlStreamReader::StartElement && reader.name() == QLatin1StringView("string"))
      return reader.readElementText();
  }
  return QString();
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

bool registerClassicContextMenu(const QString &exePath, const ShellMenuLabels &labels, QString *error) {
#ifdef Q_OS_WIN
  if (exePath.isEmpty()) {
    setError(error, QStringLiteral("empty executable path"));
    return false;
  }
  // Drop stale classic verbs first so a moved portable copy or a language
  // switch never leaves old labels behind.
  removeClassicVerbs(nullptr);

  const QString label = labels.open.isEmpty() ? QStringLiteral("Open with FFChan") : labels.open;
  const QString iconValue = nativeExePath(exePath) + QStringLiteral(",0");
  for (const Scope &scope : kScopes) {
    if (!writeKey(verbKeyPath(scope.key),
                  {{QStringLiteral("MUIVerb"), label}, {QStringLiteral("Icon"), iconValue}}, error)) {
      return false;
    }
    if (!writeKey(verbKeyPath(scope.key) + QStringLiteral("\\command"),
                  {{kUnnamedValue, entryCommand(exePath, scope.placeholder)}}, error)) {
      return false;
    }
  }
  return true;
#else
  Q_UNUSED(exePath);
  Q_UNUSED(labels);
  setError(error, QStringLiteral("context menu integration is only available on Windows"));
  return false;
#endif
}

bool unregisterClassicContextMenu(QString *error) {
#ifdef Q_OS_WIN
  return removeClassicVerbs(error);
#else
  setError(error, QStringLiteral("context menu integration is only available on Windows"));
  return false;
#endif
}

bool registerWin11ContextMenu(const QString &exePath, const ShellMenuLabels &labels, bool allowElevation,
                              QString *error, QString *win11Log) {
#ifdef Q_OS_WIN
  if (exePath.isEmpty()) {
    setError(error, QStringLiteral("empty executable path"));
    return false;
  }
  const QString label = labels.open.isEmpty() ? QStringLiteral("Open with FFChan") : labels.open;
  return registerWin11Handler(exePath, label, allowElevation, error, win11Log);
#else
  Q_UNUSED(exePath);
  Q_UNUSED(labels);
  Q_UNUSED(allowElevation);
  Q_UNUSED(win11Log);
  setError(error, QStringLiteral("context menu integration is only available on Windows"));
  return false;
#endif
}

bool unregisterWin11ContextMenu(QString *error, QString *win11Log) {
#ifdef Q_OS_WIN
  return removeWin11Handler(error, win11Log);
#else
  Q_UNUSED(win11Log);
  setError(error, QStringLiteral("context menu integration is only available on Windows"));
  return false;
#endif
}

ContextMenuResult registerContextMenu(const QString &exePath, const ShellMenuLabels &labels, bool allowElevation) {
  ContextMenuResult result;
#ifdef Q_OS_WIN
  if (!registerClassicContextMenu(exePath, labels, &result.error))
    return result;
  result.classic = true;

  // The Windows 11 menu is best effort: if the sparse package files are absent
  // or cert trust was declined, the classic menu still works.
  if (!registerWin11ContextMenu(exePath, labels, allowElevation, &result.win11Error, &result.win11Log)) {
    if (!result.win11Error.isEmpty())
      qWarning() << "ShellRegistry: Windows 11 context menu not registered:" << result.win11Error;
  } else {
    result.win11 = true;
  }
  return result;
#else
  Q_UNUSED(exePath);
  Q_UNUSED(labels);
  Q_UNUSED(allowElevation);
  result.error = QStringLiteral("context menu integration is only available on Windows");
  return result;
#endif
}

bool unregisterContextMenu(QString *error, QString *win11Log) {
#ifdef Q_OS_WIN
  const bool classicOk = unregisterClassicContextMenu(error);
  const bool win11Ok = unregisterWin11ContextMenu(error, win11Log);
  return classicOk && win11Ok;
#else
  Q_UNUSED(win11Log);
  setError(error, QStringLiteral("context menu integration is only available on Windows"));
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
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX) || defined(Q_OS_MAC)
  return true;
#else
  return false;
#endif
}

QString autostartCommandFor(const QString &exePath) {
#ifdef Q_OS_WIN
  // Same native-separator rule as the classic verbs: the Run value is handed to
  // the shell verbatim.
  return ShellCli::buildShellCommand(nativeExePath(exePath), {QStringLiteral("--tray")});
#elif defined(Q_OS_MAC)
  // launchd execs ProgramArguments directly (no shell), so this is the argv
  // form the plist stores, and autostartCommand() compares against it verbatim.
  return exePath + QStringLiteral(" --tray");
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
#elif defined(Q_OS_MAC)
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
  const QString body = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                      "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                                      "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                                      "<plist version=\"1.0\">\n"
                                      "<dict>\n"
                                      "  <key>Label</key>\n"
                                      "  <string>%1</string>\n"
                                      "  <key>ProgramArguments</key>\n"
                                      "  <array>\n"
                                      "    <string>%2</string>\n"
                                      "    <string>--tray</string>\n"
                                      "  </array>\n"
                                      "  <key>RunAtLoad</key>\n"
                                      "  <true/>\n"
                                      "  <key>ProcessType</key>\n"
                                      "  <string>Interactive</string>\n"
                                      "</dict>\n"
                                      "</plist>\n")
                           .arg(launchAgentLabel(), xmlEscape(exePath));
  file.write(body.toUtf8());
  if (!file.commit()) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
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
#elif defined(Q_OS_MAC)
  const QString program = launchAgentProgram(autostartFilePath());
  if (program.isEmpty())
    return QString();
  return program + QStringLiteral(" --tray");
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
