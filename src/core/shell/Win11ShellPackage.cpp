#include "core/shell/Win11ShellPackage.h"

#include "shell/FFChanShellGuids.h"

#include <QDir>
#include <QFileInfo>
#include <QOperatingSystemVersion>
#include <QProcess>
#include <QSettings>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <string>
#endif

namespace FFChan {
namespace ShellRegistry {

namespace {

[[maybe_unused]] void setError(QString *error, const QString &message) {
  if (error)
    *error = message;
}

[[maybe_unused]] void appendLog(QString *logOut, const QString &line) {
  if (!logOut || line.isEmpty())
    return;
  if (!logOut->isEmpty() && !logOut->endsWith(QLatin1Char('\n')))
    *logOut += QLatin1Char('\n');
  *logOut += line;
}

#ifdef Q_OS_WIN

const QString kWin11FamilyName = QStringLiteral(FFCHAN_SHELL_PACKAGE_NAME "_dbs0z9zcc9sga");

QString appShellKeyPath() { return QStringLiteral("HKEY_CURRENT_USER\\") + QLatin1String(FFCHAN_SHELL_APP_SUBKEY); }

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

QString quotePowerShellDouble(const QString &value) {
  QString escaped = value;
  escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
  return QLatin1Char('"') + escaped + QLatin1Char('"');
}

bool writeAppShellValues(const std::initializer_list<QPair<QString, QString>> &values, QString *error) {
  QSettings key(appShellKeyPath(), QSettings::NativeFormat);
  for (const auto &value : values)
    key.setValue(value.first, value.second);
  key.sync();
  if (key.status() == QSettings::NoError)
    return true;
  setError(error, appShellKeyPath() + QStringLiteral(": registry write failed"));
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
  setError(error, QStringLiteral("Software\\FFChan\\Shell: registry remove failed"));
  return false;
}

bool removeLegacyComEntries(QString *error) {
  bool ok = true;
  for (const char *scope : {"*", "Directory", "Directory\\Background"}) {
    const QString parentPath =
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\%1\\shellex\\ContextMenuHandlers")
            .arg(QLatin1String(scope));
    QSettings parent(parentPath, QSettings::NativeFormat);
    if (!parent.childGroups().contains(QStringLiteral("FFChan")))
      continue;
    parent.remove(QStringLiteral("FFChan"));
    parent.sync();
    if (parent.status() != QSettings::NoError) {
      setError(error, parentPath + QStringLiteral(": registry remove failed"));
      ok = false;
    }
  }
  QSettings classes(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\CLSID"), QSettings::NativeFormat);
  if (classes.childGroups().contains(QLatin1String(FFCHAN_SHELL_CLSID))) {
    classes.remove(QLatin1String(FFCHAN_SHELL_CLSID));
    classes.sync();
    if (classes.status() != QSettings::NoError) {
      setError(error, QStringLiteral("CLSID: registry remove failed"));
      ok = false;
    }
  }
  return ok;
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

QString decodeConsoleOutput(const QByteArray &raw) {
  if (raw.isEmpty())
    return QString();
  const int utf8Len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.constData(), raw.size(), nullptr, 0);
  if (utf8Len > 0) {
    std::wstring wide(static_cast<size_t>(utf8Len), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.constData(), raw.size(), wide.data(), utf8Len);
    return QString::fromStdWString(wide);
  }
  const UINT oemCp = GetOEMCP();
  const int oemLen = MultiByteToWideChar(oemCp, 0, raw.constData(), raw.size(), nullptr, 0);
  if (oemLen > 0) {
    std::wstring wide(static_cast<size_t>(oemLen), L'\0');
    MultiByteToWideChar(oemCp, 0, raw.constData(), raw.size(), wide.data(), oemLen);
    return QString::fromStdWString(wide);
  }
  return QString::fromLocal8Bit(raw);
}

bool runPowerShell(const QString &displayCmd, const QString &script, QString *error, QString *logOut) {
  appendLog(logOut, QStringLiteral("$ ") + displayCmd);
  // Suppress progress CLIXML noise and force UTF-8 text output so Chinese Windows
  // hosts do not emit #< CLIXML or GBK bytes into the log box.
  const QString wrappedScript = QStringLiteral(
                                    "$ProgressPreference = 'SilentlyContinue'\n"
                                    "$__ffchanUtf8 = New-Object System.Text.UTF8Encoding($false)\n"
                                    "[Console]::OutputEncoding = $__ffchanUtf8\n"
                                    "$OutputEncoding = $__ffchanUtf8\n") +
                                script;
  const QByteArray utf16Bytes(reinterpret_cast<const char *>(wrappedScript.utf16()),
                              wrappedScript.size() * static_cast<qsizetype>(sizeof(char16_t)));
  QProcess proc;
  proc.setProcessChannelMode(QProcess::MergedChannels);
  proc.start(QStringLiteral("powershell.exe"),
             {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-ExecutionPolicy"),
              QStringLiteral("Bypass"), QStringLiteral("-OutputFormat"), QStringLiteral("Text"),
              QStringLiteral("-EncodedCommand"), QString::fromLatin1(utf16Bytes.toBase64())});
  if (!proc.waitForStarted(15000)) {
    const QString msg = QStringLiteral("failed to start powershell.exe: ") + proc.errorString();
    appendLog(logOut, msg);
    setError(error, msg);
    return false;
  }
  if (!proc.waitForFinished(30000)) {
    proc.kill();
    proc.waitForFinished(2000);
    const QString msg = QStringLiteral("PowerShell deployment timed out");
    appendLog(logOut, msg);
    setError(error, msg);
    return false;
  }
  const QString output = decodeConsoleOutput(proc.readAllStandardOutput()).trimmed();
  if (!output.isEmpty())
    appendLog(logOut, output);
  appendLog(logOut, QStringLiteral("[exit %1]").arg(proc.exitCode()));
  if (proc.exitCode() == 0)
    return true;
  setError(error, output.isEmpty() ? QStringLiteral("PowerShell exited with %1").arg(proc.exitCode()) : output);
  return false;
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

bool installCertElevated(const QString &cerPath, QString *error, QString *logOut) {
  if (!QFileInfo::exists(cerPath)) {
    const QString msg = QStringLiteral("%1 not found next to the executable").arg(QLatin1String(FFCHAN_SHELL_CER));
    appendLog(logOut, msg);
    setError(error, msg);
    return false;
  }
  appendLog(logOut, QStringLiteral("$ certutil.exe -addstore -f TrustedPeople \"%1\"").arg(cerPath));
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
    const QString msg = err == ERROR_CANCELLED ? QStringLiteral("certificate trust requires administrator approval")
                                               : QStringLiteral("certutil elevation failed (%1)").arg(err);
    appendLog(logOut, msg);
    setError(error, msg);
    return false;
  }
  DWORD exitCode = 1;
  if (sei.hProcess != nullptr) {
    WaitForSingleObject(sei.hProcess, 30000);
    GetExitCodeProcess(sei.hProcess, &exitCode);
    CloseHandle(sei.hProcess);
  }
  appendLog(logOut, QStringLiteral("[exit %1]").arg(exitCode));
  if (exitCode != 0) {
    setError(error, QStringLiteral("certutil failed with exit code %1").arg(exitCode));
    return false;
  }
  return true;
}

bool addSparsePackage(const QString &exePath, const QString &msixPath, const QString &extDir, QString *error,
                      QString *logOut) {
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
  return runPowerShell(win11CommandFor(exePath, true), script, error, logOut);
}

bool removeSparsePackage(QString *error, QString *logOut) {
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
  return runPowerShell(win11CommandFor(QString(), false), script, error, logOut);
}

#endif // Q_OS_WIN

} // namespace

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

QString win11CommandFor(const QString &exePath, bool registerAction) {
#ifdef Q_OS_WIN
  if (!registerAction) {
    return QStringLiteral(
               "powershell -NoProfile -ExecutionPolicy Bypass -Command "
               "\"Get-AppxPackage -Name '%1' | Remove-AppxPackage\"")
        .arg(QLatin1String(FFCHAN_SHELL_PACKAGE_NAME));
  }
  if (exePath.isEmpty())
    return QString();
  const QString msixPath = siblingFilePath(exePath, FFCHAN_SHELL_MSIX);
  const QString extDir = externalLocationFor(exePath);
  const QString inner = QStringLiteral("Add-AppxPackage -Path %1 -ExternalLocation %2")
                            .arg(quotePowerShellSingle(msixPath), quotePowerShellSingle(extDir));
  return QStringLiteral("powershell -NoProfile -ExecutionPolicy Bypass -Command ") + quotePowerShellDouble(inner);
#else
  Q_UNUSED(exePath);
  Q_UNUSED(registerAction);
  return QString();
#endif
}

bool ensureWin11Title(const QString &label, QString *error) {
#ifdef Q_OS_WIN
  const QString text = label.isEmpty() ? QStringLiteral("Open with FFChan") : label;
  QSettings appShell(appShellKeyPath(), QSettings::NativeFormat);
  if (appShell.value(QStringLiteral("open")).toString() == text)
    return true;
  return writeAppShellValues({{QStringLiteral("open"), text}}, error);
#else
  Q_UNUSED(label);
  Q_UNUSED(error);
  return false;
#endif
}

bool registerWin11Handler(const QString &exePath, const QString &label, bool allowElevation, QString *error,
                          QString *logOut) {
#ifdef Q_OS_WIN
  if (!writeAppShellValues({{QStringLiteral("open"), label}}, error))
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
  if (!addSparsePackage(exePath, msixPath, extDir, &appxError, logOut)) {
    if (allowElevation && looksLikeUntrustedCertError(appxError)) {
      QString certError;
      if (!installCertElevated(siblingFilePath(exePath, FFCHAN_SHELL_CER), &certError, logOut)) {
        setError(error, certError);
        return false;
      }
      appxError.clear();
      if (!addSparsePackage(exePath, msixPath, extDir, &appxError, logOut)) {
        setError(error, appxError);
        return false;
      }
    } else {
      setError(error, appxError);
      return false;
    }
  }
  writeAppShellValues({{QStringLiteral("ExternalLocation"), extDir}}, nullptr);
  return true;
#else
  Q_UNUSED(exePath);
  Q_UNUSED(label);
  Q_UNUSED(allowElevation);
  Q_UNUSED(error);
  Q_UNUSED(logOut);
  return false;
#endif
}

bool removeWin11Handler(QString *error, QString *logOut) {
#ifdef Q_OS_WIN
  bool ok = removeLegacyComEntries(error);
  if (!removeSparsePackage(error, logOut))
    ok = false;
  if (!removeAppShellSubkey(error))
    ok = false;
  return ok;
#else
  Q_UNUSED(error);
  Q_UNUSED(logOut);
  return false;
#endif
}

} // namespace ShellRegistry
} // namespace FFChan
