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

#ifdef Q_OS_WIN
#include <QOperatingSystemVersion>
#include <QProcess>
#include <windows.h>
#include <shellapi.h>
#endif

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

// Windows 11 menu: FFChanShell.dll + FFChanShell.msix (sparse package) with
// localized titles stored under HKCU\Software\FFChan\Shell so a packaged COM
// surrogate reads the real user value without Classes virtualization.
const QString kWin11FamilyName =
    QStringLiteral(FFCHAN_SHELL_PACKAGE_NAME "_dbs0z9zcc9sga");

QString appShellKeyPath() {
  return QStringLiteral("HKEY_CURRENT_USER\\") + QLatin1String(FFCHAN_SHELL_APP_SUBKEY);
}

QString handlerParentKeyPath(const char *scope) {
  return QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\%1\\shellex\\ContextMenuHandlers")
      .arg(QLatin1String(scope));
}

QString siblingFilePath(const QString &exePath, const char *fileName) {
  const QString path = QDir(QFileInfo(exePath).absolutePath()).filePath(QLatin1String(fileName));
  return QDir::toNativeSeparators(path);
}

QString externalLocationFor(const QString &exePath) {
  return QDir::toNativeSeparators(QFileInfo(exePath).absolutePath());
}

QString quotePowerShellSingle(const QString &value) {
  QString escaped = value;
  escaped.replace(QLatin1Char('\''), QStringLiteral("''"));
  return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

bool runPowerShell(const QString &script, QString *error) {
  const QByteArray utf16Bytes(reinterpret_cast<const char *>(script.utf16()),
                              script.size() * static_cast<qsizetype>(sizeof(char16_t)));
  QProcess proc;
  proc.setProcessChannelMode(QProcess::MergedChannels);
  proc.start(QStringLiteral("powershell.exe"),
             {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-ExecutionPolicy"),
              QStringLiteral("Bypass"), QStringLiteral("-EncodedCommand"), QString::fromLatin1(utf16Bytes.toBase64())});
  if (!proc.waitForStarted(15000)) {
    setError(error, QStringLiteral("failed to start powershell.exe: ") + proc.errorString());
    return false;
  }
  if (!proc.waitForFinished(30000)) {
    proc.kill();
    proc.waitForFinished(2000);
    setError(error, QStringLiteral("PowerShell deployment timed out"));
    return false;
  }
  if (proc.exitCode() == 0)
    return true;
  const QString output = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
  setError(error, output.isEmpty() ? QStringLiteral("PowerShell exited with %1").arg(proc.exitCode()) : output);
  return false;
}

bool win11PackageInstalled() {
  using FindPackagesFn = LONG(WINAPI *)(PCWSTR, UINT32, UINT32 *, PWSTR *, UINT32 *, WCHAR *, UINT32 *);
  const HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
  if (!kernel32)
    return false;
  const auto findPackages = reinterpret_cast<FindPackagesFn>(
      reinterpret_cast<void *>(GetProcAddress(kernel32, "FindPackagesByPackageFamily")));
  if (!findPackages)
    return false;
  UINT32 count = 0;
  UINT32 bufferLength = 0;
  const std::wstring family = kWin11FamilyName.toStdWString();
  constexpr UINT32 kPackageFilterHead = 0x00000010;
  const LONG status = findPackages(family.c_str(), kPackageFilterHead, &count, nullptr, &bufferLength, nullptr, nullptr);
  return (status == ERROR_INSUFFICIENT_BUFFER || status == ERROR_SUCCESS) && count > 0;
}

bool looksLikeUntrustedCertError(const QString &message) {
  return message.contains(QStringLiteral("0x800B0109"), Qt::CaseInsensitive) ||
         message.contains(QStringLiteral("0x800B010A"), Qt::CaseInsensitive) ||
         message.contains(QStringLiteral("0x800B0100"), Qt::CaseInsensitive) ||
         message.contains(QStringLiteral("0x80073CFF"), Qt::CaseInsensitive) ||
         message.contains(QStringLiteral("untrusted"), Qt::CaseInsensitive) ||
         message.contains(QStringLiteral("certificate"), Qt::CaseInsensitive) ||
         message.contains(QStringLiteral("证书"), Qt::CaseInsensitive);
}

bool installCertElevated(const QString &cerPath, QString *error) {
  if (!QFileInfo::exists(cerPath)) {
    setError(error, QStringLiteral("%1 not found next to the executable").arg(QLatin1String(FFCHAN_SHELL_CER)));
    return false;
  }
  const std::wstring params = L"-addstore -f TrustedPeople \"" + cerPath.toStdWString() + L"\"";
  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_NOCLOSEPROCESS;
  sei.lpVerb = L"runas";
  sei.lpFile = L"certutil.exe";
  sei.lpParameters = params.c_str();
  sei.nShow = SW_HIDE;
  if (!ShellExecuteExW(&sei)) {
    const DWORD err = GetLastError();
    setError(error, err == ERROR_CANCELLED ? QStringLiteral("certificate trust requires administrator approval")
                                           : QStringLiteral("certutil elevation failed (%1)").arg(err));
    return false;
  }
  DWORD exitCode = 1;
  if (sei.hProcess != nullptr) {
    WaitForSingleObject(sei.hProcess, 30000);
    GetExitCodeProcess(sei.hProcess, &exitCode);
    CloseHandle(sei.hProcess);
  }
  if (exitCode != 0) {
    setError(error, QStringLiteral("certutil failed with exit code %1").arg(exitCode));
    return false;
  }
  return true;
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

bool removeAppShellSubkey(QString *error) {
  QSettings ffchan(QStringLiteral("HKEY_CURRENT_USER\\Software\\FFChan"), QSettings::NativeFormat);
  if (!ffchan.childGroups().contains(QStringLiteral("Shell")))
    return true;
  ffchan.remove(QStringLiteral("Shell"));
  ffchan.sync();
  if (ffchan.status() == QSettings::NoError)
    return true;
  setError(error, QStringLiteral("Software\\FFChan\\Shell: ") + statusText(ffchan.status()));
  return false;
}

bool removeLegacyComEntries(QString *error) {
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

bool addSparsePackage(const QString &msixPath, const QString &extDir, QString *error) {
  const QString script = QStringLiteral(
                             "$ErrorActionPreference = 'Stop'\n"
                             "try {\n"
                             "  $existing = Get-AppxPackage -Name '%1' -ErrorAction SilentlyContinue\n"
                             "  foreach ($pkg in @($existing)) {\n"
                             "    if ($pkg) { Remove-AppxPackage -Package $pkg.PackageFullName -ErrorAction SilentlyContinue }\n"
                             "  }\n"
                             "  Add-AppxPackage -Path %2 -ExternalLocation %3\n"
                             "} catch {\n"
                             "  $msg = $_.Exception.Message\n"
                             "  if ($_.Exception.InnerException -and $_.Exception.InnerException.Message) {\n"
                             "    $msg = \"$msg ($($_.Exception.InnerException.Message))\"\n"
                             "  }\n"
                             "  [Console]::Error.WriteLine($msg)\n"
                             "  exit 1\n"
                             "}\n")
                             .arg(QLatin1String(FFCHAN_SHELL_PACKAGE_NAME), quotePowerShellSingle(msixPath),
                                  quotePowerShellSingle(extDir));
  return runPowerShell(script, error);
}

bool removeSparsePackage(QString *error) {
  if (!win11PackageInstalled())
    return true;
  const QString script = QStringLiteral(
                             "$ErrorActionPreference = 'Stop'\n"
                             "try {\n"
                             "  Get-AppxPackage -Name '%1' -ErrorAction SilentlyContinue | Remove-AppxPackage\n"
                             "} catch {\n"
                             "  [Console]::Error.WriteLine($_.Exception.Message)\n"
                             "  exit 1\n"
                             "}\n")
                             .arg(QLatin1String(FFCHAN_SHELL_PACKAGE_NAME));
  return runPowerShell(script, error);
}

// Registers the Windows 11 sparse package; |error| explains missing files,
// untrusted certificate elevation refusal or Appx deployment failures.
bool registerWin11Handler(const QString &exePath, const QString &label, bool allowElevation, QString *error) {
  if (!writeKey(appShellKeyPath(), {{QStringLiteral("open"), label}}, error))
    return false;
  if (!win11MenuSupported())
    return false;
  if (!QFileInfo::exists(siblingFilePath(exePath, FFCHAN_SHELL_DLL))) {
    setError(error, QStringLiteral("%1 not found next to the executable").arg(QLatin1String(FFCHAN_SHELL_DLL)));
    return false;
  }
  const QString msixPath = siblingFilePath(exePath, FFCHAN_SHELL_MSIX);
  if (!QFileInfo::exists(msixPath)) {
    setError(error, QStringLiteral("%1 not found next to the executable").arg(QLatin1String(FFCHAN_SHELL_MSIX)));
    return false;
  }
  const QString extDir = externalLocationFor(exePath);
  if (win11MenuRegisteredFor(exePath))
    return true;

  QString appxError;
  if (!addSparsePackage(msixPath, extDir, &appxError)) {
    if (allowElevation && looksLikeUntrustedCertError(appxError)) {
      QString certError;
      if (!installCertElevated(siblingFilePath(exePath, FFCHAN_SHELL_CER), &certError)) {
        setError(error, certError);
        return false;
      }
      appxError.clear();
      if (!addSparsePackage(msixPath, extDir, &appxError)) {
        setError(error, appxError);
        return false;
      }
    } else {
      setError(error, appxError);
      return false;
    }
  }
  writeKey(appShellKeyPath(), {{QStringLiteral("ExternalLocation"), extDir}}, nullptr);
  return true;
}

bool removeWin11Handler(QString *error) {
  bool ok = removeLegacyComEntries(error);
  if (!removeSparsePackage(error))
    ok = false;
  if (!removeAppShellSubkey(error))
    ok = false;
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

ContextMenuResult registerContextMenu(const QString &exePath, const ShellMenuLabels &labels, bool allowElevation) {
  ContextMenuResult result;
#ifdef Q_OS_WIN
  if (exePath.isEmpty()) {
    result.error = QStringLiteral("empty executable path");
    return result;
  }
  // Drop stale classic verbs and legacy CLSID entries first so a moved portable
  // copy or a language switch never leaves old labels behind, while keeping an
  // already-valid Win11 sparse package intact across language switches.
  removeClassicVerbs(nullptr);
  removeLegacyComEntries(nullptr);

  const QString label = labels.open.isEmpty() ? QStringLiteral("Open with FFChan") : labels.open;
  const QString iconValue = nativeExePath(exePath) + QStringLiteral(",0");
  for (const Scope &scope : kScopes) {
    if (!writeKey(verbKeyPath(scope.key),
                  {{QStringLiteral("MUIVerb"), label}, {QStringLiteral("Icon"), iconValue}}, &result.error)) {
      return result;
    }
    if (!writeKey(verbKeyPath(scope.key) + QStringLiteral("\\command"),
                  {{kUnnamedValue, entryCommand(exePath, scope.placeholder)}}, &result.error)) {
      return result;
    }
  }
  result.classic = true;

  // The Windows 11 menu is best effort: if the sparse package files are absent
  // or cert trust was declined, the classic menu still works.
  if (!registerWin11Handler(exePath, label, allowElevation, &result.win11Error)) {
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

bool unregisterContextMenu(QString *error) {
#ifdef Q_OS_WIN
  const bool classicOk = removeClassicVerbs(error);
  const bool win11Ok = removeWin11Handler(error);
  return classicOk && win11Ok;
#else
  setError(error, QStringLiteral("context menu integration is only available on Windows"));
  return false;
#endif
}

bool win11MenuSupported() {
#ifdef Q_OS_WIN
  return QOperatingSystemVersion::current() >= QOperatingSystemVersion(QOperatingSystemVersion::Windows, 10, 0, 22000);
#else
  return false;
#endif
}

bool win11MenuAvailable(const QString &exePath) {
#ifdef Q_OS_WIN
  return !exePath.isEmpty() && QFileInfo::exists(siblingFilePath(exePath, FFCHAN_SHELL_DLL)) &&
         QFileInfo::exists(siblingFilePath(exePath, FFCHAN_SHELL_MSIX));
#else
  Q_UNUSED(exePath);
  return false;
#endif
}

bool win11MenuRegisteredFor(const QString &exePath) {
#ifdef Q_OS_WIN
  if (!win11MenuSupported() || !win11MenuAvailable(exePath) || !win11PackageInstalled())
    return false;
  QSettings appShell(appShellKeyPath(), QSettings::NativeFormat);
  const QString registeredLocation = appShell.value(QStringLiteral("ExternalLocation")).toString();
  return registeredLocation.isEmpty() ||
         QString::compare(registeredLocation, externalLocationFor(exePath), Qt::CaseInsensitive) == 0;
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
  // Same native-separator rule as the classic verbs: the Run value is handed to
  // the shell verbatim.
  return ShellCli::buildShellCommand(nativeExePath(exePath), {QStringLiteral("--tray")});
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
