#include "core/shell/OpenWithRegistry.h"
#include "core/shell/OpenWithRegistryInternal.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#elif defined(Q_OS_LINUX)
#include "core/shell/LinuxContextMenu.h"
#include <QProcess>
#endif

namespace FFChan {
namespace OpenWithRegistry {

namespace {

#ifdef Q_OS_WIN

QString desktopShortcutPath() {
  const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
  return desktop.isEmpty() ? QString() : QDir(desktop).filePath(QStringLiteral("FFChan.lnk"));
}

QString publicDesktopShortcutPath() {
  wchar_t buf[MAX_PATH] = {};
  if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_COMMON_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, buf)) &&
      buf[0] != L'\0') {
    return QDir(QString::fromWCharArray(buf)).filePath(QStringLiteral("FFChan.lnk"));
  }
  return QString();
}

QString resolveShortcutTarget(const QString &lnkPath) {
  if (lnkPath.isEmpty() || !QFileInfo::exists(lnkPath))
    return QString();
  const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool shouldUninit = (initHr == S_OK || initHr == S_FALSE);
  if (FAILED(initHr) && initHr != RPC_E_CHANGED_MODE)
    return QString();

  QString resolved;
  IShellLinkW *shellLink = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                 reinterpret_cast<void **>(&shellLink))) &&
      shellLink) {
    IPersistFile *persistFile = nullptr;
    if (SUCCEEDED(shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&persistFile))) &&
        persistFile) {
      const QString nativeLink = QDir::toNativeSeparators(lnkPath);
      if (SUCCEEDED(persistFile->Load(reinterpret_cast<LPCWSTR>(nativeLink.utf16()), STGM_READ))) {
        wchar_t target[MAX_PATH] = {};
        if (SUCCEEDED(shellLink->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH)) && target[0] != L'\0') {
          resolved = QDir::cleanPath(QDir::fromNativeSeparators(QString::fromWCharArray(target)));
        } else if (SUCCEEDED(shellLink->GetPath(target, MAX_PATH, nullptr, 0)) && target[0] != L'\0') {
          resolved = QDir::cleanPath(QDir::fromNativeSeparators(QString::fromWCharArray(target)));
        }
      }
      persistFile->Release();
    }
    shellLink->Release();
  }
  if (shouldUninit)
    CoUninitialize();
  return resolved;
}

bool shortcutTargetMatches(const QString &lnkPath, const QString &exePath) {
  const QString target = resolveShortcutTarget(lnkPath);
  if (target.isEmpty() || exePath.isEmpty())
    return false;
  const QString cleanExe = QDir::cleanPath(QDir::fromNativeSeparators(exePath));
  return QString::compare(target, cleanExe, Qt::CaseInsensitive) == 0;
}

#elif defined(Q_OS_LINUX)

QString desktopShortcutPath() {
  const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
  return desktop.isEmpty() ? QString() : QDir(desktop).filePath(QStringLiteral("ffchan.desktop"));
}

// GNOME (Desktop Icons NG / Nautilus) and MATE Caja require metadata::trusted
// on desktop .desktop files in addition to +x before launching or accepting drops.
void markDesktopFileTrusted(const QString &desktopFilePath) {
  const QString gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
  if (gio.isEmpty() || desktopFilePath.isEmpty())
    return;
  QProcess proc;
  proc.start(gio, {QStringLiteral("set"), desktopFilePath, QStringLiteral("metadata::trusted"), QStringLiteral("true")});
  proc.waitForFinished(2000);
}

#else

QString desktopShortcutPath() { return QString(); }

#endif

} // namespace

bool desktopShortcutSupported() {
#if defined(Q_OS_WIN)
  return !desktopShortcutPath().isEmpty() || !publicDesktopShortcutPath().isEmpty();
#elif defined(Q_OS_LINUX)
  return !desktopShortcutPath().isEmpty();
#else
  return false;
#endif
}

bool desktopShortcutExists() {
#ifdef Q_OS_WIN
  const QString userPath = desktopShortcutPath();
  const QString publicPath = publicDesktopShortcutPath();
  return (!userPath.isEmpty() && QFileInfo::exists(userPath)) ||
         (!publicPath.isEmpty() && QFileInfo::exists(publicPath));
#else
  const QString path = desktopShortcutPath();
  return !path.isEmpty() && QFileInfo::exists(path);
#endif
}

bool hasUserDesktopShortcut() {
  const QString path = desktopShortcutPath();
  return !path.isEmpty() && QFileInfo::exists(path);
}

bool desktopShortcutMatches(const QString &exePath) {
  if (exePath.isEmpty())
    return false;
#ifdef Q_OS_WIN
  const QString userPath = desktopShortcutPath();
  const QString publicPath = publicDesktopShortcutPath();
  const bool userExists = !userPath.isEmpty() && QFileInfo::exists(userPath);
  const bool publicExists = !publicPath.isEmpty() && QFileInfo::exists(publicPath);
  if (userExists) {
    // If both exist and Public already points to us, force deduplication.
    if (publicExists && shortcutTargetMatches(publicPath, exePath))
      return false;
    return shortcutTargetMatches(userPath, exePath);
  }
  if (publicExists)
    return shortcutTargetMatches(publicPath, exePath);
  return false;
#elif defined(Q_OS_LINUX)
  const QString path = desktopShortcutPath();
  return !path.isEmpty() && QFileInfo::exists(path) && detail::desktopFileMatches(path, exePath);
#else
  return false;
#endif
}

bool createDesktopShortcut(const QString &exePath, QString *error) {
  if (exePath.isEmpty()) {
    detail::setError(error, QStringLiteral("empty executable path"));
    return false;
  }
  const QString path = desktopShortcutPath();
  if (path.isEmpty()) {
    detail::setError(error, QStringLiteral("cannot locate desktop directory"));
    return false;
  }
#ifdef Q_OS_WIN
  const QString publicPath = publicDesktopShortcutPath();
  if (!publicPath.isEmpty() && QFileInfo::exists(publicPath) && shortcutTargetMatches(publicPath, exePath)) {
    if (QFileInfo::exists(path))
      QFile::remove(path);
    return true;
  }
  const QString nativeExe = detail::nativeExePath(exePath);
  const QString nativeDir = QDir::toNativeSeparators(QFileInfo(exePath).absolutePath());
  const QString nativeLink = QDir::toNativeSeparators(path);
  QDir().mkpath(QFileInfo(path).absolutePath());

  const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool shouldUninit = (initHr == S_OK || initHr == S_FALSE);
  if (FAILED(initHr) && initHr != RPC_E_CHANGED_MODE) {
    detail::setError(error, QStringLiteral("CoInitializeEx failed"));
    return false;
  }

  bool ok = false;
  IShellLinkW *shellLink = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void **>(&shellLink));
  if (SUCCEEDED(hr) && shellLink) {
    shellLink->SetPath(reinterpret_cast<LPCWSTR>(nativeExe.utf16()));
    shellLink->SetWorkingDirectory(reinterpret_cast<LPCWSTR>(nativeDir.utf16()));
    shellLink->SetIconLocation(reinterpret_cast<LPCWSTR>(nativeExe.utf16()), 0);
    shellLink->SetDescription(L"FFChan");

    IPersistFile *persistFile = nullptr;
    hr = shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&persistFile));
    if (SUCCEEDED(hr) && persistFile) {
      hr = persistFile->Save(reinterpret_cast<LPCWSTR>(nativeLink.utf16()), TRUE);
      ok = SUCCEEDED(hr);
      persistFile->Release();
    }
    shellLink->Release();
  }
  if (shouldUninit)
    CoUninitialize();

  if (!ok) {
    detail::setError(error, QStringLiteral("failed to write desktop shortcut (%1)")
                                .arg(QString::number(static_cast<unsigned long>(hr), 16)));
  }
  return ok;
#elif defined(Q_OS_LINUX)
  QString iconError;
  LinuxContextMenu::ensureIcon(&iconError);
  if (!detail::writeDesktopFile(path, detail::desktopEntryContent(exePath, LinuxContextMenu::menuIcon()), true, error))
    return false;
  markDesktopFileTrusted(path);
  return true;
#else
  detail::setError(error, QStringLiteral("unsupported platform"));
  return false;
#endif
}

bool removeDesktopShortcut(QString *error) {
  const QString path = desktopShortcutPath();
  if (!path.isEmpty() && QFileInfo::exists(path)) {
    if (!QFile::remove(path)) {
      detail::setError(error, path + QStringLiteral(": cannot remove"));
      return false;
    }
  }
#ifdef Q_OS_WIN
  const QString publicPath = publicDesktopShortcutPath();
  if (!publicPath.isEmpty() && QFileInfo::exists(publicPath)) {
    if (!QFile::remove(publicPath)) {
      const QString nativePublic = QDir::toNativeSeparators(publicPath);
      const std::wstring params = L"/d /c del /f /q \"" + nativePublic.toStdWString() + L"\"";
      if (!detail::runElevated(L"cmd.exe", params, error,
                               QStringLiteral("removing the public desktop shortcut requires administrator approval"),
                               QStringLiteral("failed to remove public desktop shortcut"))) {
        return false;
      }
      if (QFileInfo::exists(publicPath)) {
        detail::setError(error, publicPath + QStringLiteral(": cannot remove"));
        return false;
      }
    }
  }
#endif
  return true;
}

} // namespace OpenWithRegistry
} // namespace FFChan
