#include "core/shell/OpenWithRegistry.h"

#include "core/shell/ShellCli.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <QSettings>
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#else
#include "core/shell/LinuxContextMenu.h"
#include <QProcess>
#endif

namespace FFChan {
namespace OpenWithRegistry {

namespace {

void setError(QString *error, const QString &message) {
  if (error)
    *error = message;
}

#ifdef Q_OS_WIN

constexpr auto kProgId = "FFChan.OpenWith";
constexpr auto kAppName = "FFChan";
constexpr auto kAppDescription = "FFChan Media, Image, Code & Document Studio";
constexpr auto kCapabilitiesSubkey = "Software\\FFChan\\Capabilities";

constexpr const char *kSupportedExtensions[] = {
    // Video
    "mp4", "mkv", "webm", "mov", "avi", "flv", "ts", "m2ts", "mts", "m4v", "3gp", "3g2", "ogv", "wmv", "asf", "mpg",
    "mpeg", "vob", "mxf", "f4v", "rm", "rmvb", "divx", "y4m", "wtv", "gif",
    // Audio
    "mp3", "m4a", "m4b", "flac", "wav", "ogg", "oga", "opus", "aac", "ac3", "eac3", "aiff", "aif", "wma", "amr", "wv",
    "mka", "caf", "ape", "mpc", "dts", "alac", "tak", "tta", "dsf", "dff", "m3u", "m3u8",
    // Image
    "png", "jpg", "jpeg", "webp", "avif", "bmp", "ico", "tiff", "tif", "tga", "ppm", "pgm", "pbm", "pnm", "jp2", "j2k",
    "qoi", "hdr", "exr", "heic", "heif", "svg", "dds",
    // Document
    "pdf", "doc", "docx", "docm", "wps", "ofd", "odt", "rtf", "ppt", "pptx", "pptm", "ppsx", "odp", "dps", "xls",
    "xlsx", "xlsm", "xlsb", "ods", "et", "xps", "oxps", "csv", "tsv", "txt", "md", "markdown", "html", "htm", "epub",
    "mobi", "azw", "azw3", "rst", "tex", "org", "adoc",
    // Code & config
    "c", "h", "cc", "cpp", "cxx", "hpp", "hxx", "py", "pyw", "js", "mjs", "cjs", "jsx", "tsx", "dart", "java", "scala",
    "cs", "go", "rs", "kt", "kts", "swift", "php", "rb", "vue", "svelte", "xml", "css", "scss", "sass", "less", "json",
    "toml", "yaml", "yml", "ini", "cfg", "conf", "cmake", "ps1", "sh", "bash", "zsh", "fish", "sql",
};

constexpr const char *kPerceivedTypes[] = {"video", "audio", "image", "text"};

QString nativeExePath(const QString &exePath) { return QDir::toNativeSeparators(exePath); }

QString openCommand(const QString &exePath) {
  return ShellCli::quoteWindowsArgument(nativeExePath(exePath)) + QStringLiteral(" \"%1\"");
}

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

bool runElevated(const wchar_t *file, const std::wstring &params, QString *error, const QString &cancelMsg,
                 const QString &failPrefix) {
  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_NOCLOSEPROCESS;
  sei.lpVerb = L"runas";
  sei.lpFile = file;
  sei.lpParameters = params.c_str();
  sei.nShow = SW_HIDE;
  if (!ShellExecuteExW(&sei)) {
    const DWORD err = GetLastError();
    setError(error, err == ERROR_CANCELLED ? cancelMsg : QStringLiteral("%1 (%2)").arg(failPrefix).arg(err));
    return false;
  }
  DWORD exitCode = 1;
  if (sei.hProcess != nullptr) {
    WaitForSingleObject(sei.hProcess, 30000);
    GetExitCodeProcess(sei.hProcess, &exitCode);
    CloseHandle(sei.hProcess);
  }
  if (exitCode != 0) {
    setError(error, QStringLiteral("%1 (exit %2)").arg(failPrefix).arg(exitCode));
    return false;
  }
  return true;
}

bool hklmKeyExists(const wchar_t *subKey) {
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
    RegCloseKey(key);
    return true;
  }
  return false;
}

bool hklmValueExists(const wchar_t *subKey, const wchar_t *valueName) {
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
    return false;
  const LSTATUS status = RegQueryValueExW(key, valueName, nullptr, nullptr, nullptr, nullptr);
  RegCloseKey(key);
  return status == ERROR_SUCCESS;
}

constexpr const wchar_t *kHklmOpenWithKeys[] = {
    L"Software\\Classes\\FFChan.OpenWith",
    L"Software\\Classes\\Applications\\FFChan.exe",
    L"Software\\Classes\\SystemFileAssociations\\video\\OpenWithList\\FFChan.exe",
    L"Software\\Classes\\SystemFileAssociations\\audio\\OpenWithList\\FFChan.exe",
    L"Software\\Classes\\SystemFileAssociations\\image\\OpenWithList\\FFChan.exe",
    L"Software\\Classes\\SystemFileAssociations\\text\\OpenWithList\\FFChan.exe",
    L"Software\\FFChan\\Capabilities",
};

bool hasHklmOpenWithRegistration() {
  for (const wchar_t *subKey : kHklmOpenWithKeys) {
    if (hklmKeyExists(subKey))
      return true;
  }
  return hklmValueExists(L"Software\\RegisteredApplications", L"FFChan");
}

bool unregisterHklmOpenWith(QString *error) {
  if (!hasHklmOpenWithRegistration())
    return true;

  bool accessDenied = false;
  for (const wchar_t *subKey : kHklmOpenWithKeys) {
    HKEY key = nullptr;
    const LSTATUS openRes = RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey, 0, DELETE | KEY_ENUMERATE_SUB_KEYS |
                                                                           KEY_QUERY_VALUE | KEY_WOW64_64KEY,
                                          &key);
    if (openRes == ERROR_FILE_NOT_FOUND)
      continue;
    if (openRes == ERROR_ACCESS_DENIED) {
      accessDenied = true;
      continue;
    }
    if (openRes == ERROR_SUCCESS) {
      const LSTATUS delTreeRes = RegDeleteTreeW(key, nullptr);
      RegCloseKey(key);
      const LSTATUS delSelfRes = RegDeleteKeyExW(HKEY_LOCAL_MACHINE, subKey, KEY_WOW64_64KEY, 0);
      if (delTreeRes == ERROR_ACCESS_DENIED || delSelfRes == ERROR_ACCESS_DENIED)
        accessDenied = true;
    }
  }
  {
    HKEY regApps = nullptr;
    const LSTATUS openRes =
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\RegisteredApplications", 0, KEY_SET_VALUE | KEY_WOW64_64KEY,
                      &regApps);
    if (openRes == ERROR_ACCESS_DENIED) {
      accessDenied = true;
    } else if (openRes == ERROR_SUCCESS) {
      const LSTATUS delVal = RegDeleteValueW(regApps, L"FFChan");
      if (delVal == ERROR_ACCESS_DENIED)
        accessDenied = true;
      RegCloseKey(regApps);
    }
  }
  if (!hasHklmOpenWithRegistration())
    return true;
  if (!accessDenied) {
    setError(error, QStringLiteral("failed to remove HKLM Open With registration"));
    return false;
  }

  std::wstring cmd = L"/d /c \"";
  for (const wchar_t *subKey : kHklmOpenWithKeys) {
    cmd += L"reg delete \"HKLM\\";
    cmd += subKey;
    cmd += L"\" /f /reg:64 >nul 2>&1 & ";
  }
  cmd += L"reg delete \"HKLM\\Software\\RegisteredApplications\" /v \"FFChan\" /f /reg:64 >nul 2>&1 & exit /b 0\"";
  if (!runElevated(L"cmd.exe", cmd, error,
                   QStringLiteral("removing system Open With registration requires administrator approval"),
                   QStringLiteral("failed to remove HKLM Open With registration"))) {
    return false;
  }
  if (hasHklmOpenWithRegistration()) {
    setError(error, QStringLiteral("failed to remove HKLM Open With registration"));
    return false;
  }
  return true;
}

QString hklmAppCommand() {
  QSettings cmd(QStringLiteral("HKEY_LOCAL_MACHINE\\Software\\Classes\\Applications\\FFChan.exe\\shell\\open\\command"),
                QSettings::NativeFormat);
  return cmd.value(QStringLiteral("Default")).toString();
}

QString hkcuAppCommand() {
  QSettings cmd(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\Applications\\FFChan.exe\\shell\\open\\command"),
                QSettings::NativeFormat);
  return cmd.value(QStringLiteral("Default")).toString();
}

QString hkcuProgIdCommand() {
  QSettings cmd(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\FFChan.OpenWith\\shell\\open\\command"),
                QSettings::NativeFormat);
  return cmd.value(QStringLiteral("Default")).toString();
}

bool checkSettings(QSettings &settings, const QString &label, QString *error) {
  settings.sync();
  if (settings.status() == QSettings::NoError)
    return true;
  setError(error, label + QStringLiteral(": registry write failed"));
  return false;
}

#else

QString dataHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }

QString userDesktopEntryPath() {
  const QString base = dataHome();
  return base.isEmpty() ? QString() : QDir(base).filePath(QStringLiteral("applications/ffchan.desktop"));
}

QString desktopShortcutPath() {
  const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
  return desktop.isEmpty() ? QString() : QDir(desktop).filePath(QStringLiteral("ffchan.desktop"));
}

bool systemDesktopEntryExists() {
  const QStringList candidates = {QStringLiteral("/usr/share/applications/ffchan.desktop"),
                                  QStringLiteral("/usr/local/share/applications/ffchan.desktop")};
  for (const QString &path : candidates) {
    if (QFileInfo::exists(path))
      return true;
  }
  const QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
  const QString homeData = dataHome();
  for (const QString &dir : dataDirs) {
    if (dir == homeData)
      continue;
    if (QFileInfo::exists(QDir(dir).filePath(QStringLiteral("applications/ffchan.desktop"))))
      return true;
  }
  return false;
}

QString linuxMimeTypes() {
  return QStringLiteral(
      "video/mp4;video/x-matroska;video/webm;video/quicktime;video/x-msvideo;video/x-flv;video/mp2t;"
      "video/mpeg;video/ogg;video/x-ms-wmv;video/x-ms-asf;video/3gpp;video/3gpp2;video/mp2p;video/mxf;"
      "application/vnd.rn-realmedia;application/vnd.rn-realmedia-vbr;"
      "audio/mpeg;audio/flac;audio/wav;audio/x-wav;audio/ogg;audio/opus;audio/aac;audio/mp4;audio/x-m4a;"
      "audio/x-ms-wma;audio/ac3;audio/eac3;audio/x-aiff;audio/amr;audio/x-ape;audio/x-musepack;"
      "audio/x-wavpack;audio/x-matroska;audio/x-mpegurl;application/vnd.apple.mpegurl;"
      "image/png;image/jpeg;image/webp;image/avif;image/gif;image/bmp;image/x-icon;"
      "image/vnd.microsoft.icon;image/tiff;image/svg+xml;image/heic;image/heif;image/x-tga;"
      "image/x-portable-pixmap;image/x-portable-graymap;image/x-portable-bitmap;"
      "image/x-portable-anymap;image/jp2;image/jpx;image/x-exr;"
      "application/pdf;application/msword;"
      "application/vnd.openxmlformats-officedocument.wordprocessingml.document;"
      "application/vnd.ms-powerpoint;"
      "application/vnd.openxmlformats-officedocument.presentationml.presentation;"
      "application/vnd.ms-excel;"
      "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet;"
      "application/vnd.oasis.opendocument.text;application/vnd.oasis.opendocument.presentation;"
      "application/vnd.oasis.opendocument.spreadsheet;application/rtf;text/rtf;application/epub+zip;"
      "application/x-mobipocket-ebook;application/vnd.ms-xpsdocument;application/oxps;application/ofd;"
      "text/plain;text/markdown;text/html;text/csv;text/tab-separated-values;"
      "text/x-csrc;text/x-c++src;text/x-chdr;text/x-c++hdr;text/x-python;application/javascript;"
      "text/javascript;application/typescript;text/x-java;text/x-go;text/x-rust;text/x-csharp;"
      "text/x-kotlin;text/x-swift;application/x-php;application/x-ruby;text/css;application/json;"
      "application/xml;text/xml;application/yaml;application/x-yaml;text/x-shellscript;"
      "application/x-shellscript;text/x-sql;");
}

QString desktopEntryContent(const QString &exePath, const QString &icon) {
  QString execArg = ShellCli::quotePosixArgument(exePath);
  execArg.replace(QLatin1Char('%'), QStringLiteral("%%"));
  return QStringLiteral("[Desktop Entry]\n"
                        "Type=Application\n"
                        "Name=FFChan\n"
                        "GenericName=Media Studio\n"
                        "GenericName[zh_CN]=媒体小工坊\n"
                        "Comment=FFChan Media, Image, Code & Document Studio\n"
                        "Comment[zh_CN]=媒体、图片、代码截图与办公文档处理工具\n"
                        "Exec=%1 %U\n"
                        "Icon=%2\n"
                        "Categories=AudioVideo;Graphics;Office;Utility;\n"
                        "Terminal=false\n"
                        "StartupWMClass=ffchan\n"
                        "MimeType=%3\n")
      .arg(execArg, icon, linuxMimeTypes());
}

bool writeDesktopFile(const QString &path, const QString &contents, bool executable, QString *error) {
  const QFileInfo info(path);
  if (!QDir().mkpath(info.absolutePath())) {
    setError(error, info.absolutePath() + QStringLiteral(": cannot create directory"));
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
    return false;
  }
  file.write(contents.toUtf8());
  if (!file.commit()) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
    return false;
  }
  if (executable) {
    const QFileDevice::Permissions current = QFile::permissions(path);
    QFile::setPermissions(path, current | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
  }
  return true;
}

bool desktopFileMatches(const QString &path, const QString &exePath) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return false;
  QString expectedExec = ShellCli::quotePosixArgument(exePath);
  expectedExec.replace(QLatin1Char('%'), QStringLiteral("%%"));
  expectedExec += QStringLiteral(" %U");
  const QString expectedLine = QStringLiteral("Exec=") + expectedExec;
  const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
  for (const QString &line : lines) {
    if (line.trimmed() == expectedLine)
      return true;
  }
  return false;
}

void refreshDesktopDatabase(const QString &applicationsDir) {
  const QString updater = QStandardPaths::findExecutable(QStringLiteral("update-desktop-database"));
  if (updater.isEmpty() || applicationsDir.isEmpty())
    return;
  QProcess proc;
  proc.start(updater, {applicationsDir});
  proc.waitForFinished(3000);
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

#endif

} // namespace

bool openWithSupported() {
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
  return true;
#else
  return false;
#endif
}

bool openWithSystemProvided(const QString &exePath) {
  if (exePath.isEmpty())
    return false;
#ifdef Q_OS_WIN
  return QString::compare(hklmAppCommand(), openCommand(exePath), Qt::CaseInsensitive) == 0;
#elif defined(Q_OS_LINUX)
  if (!qEnvironmentVariableIsEmpty("APPIMAGE"))
    return false;
  if (!systemDesktopEntryExists())
    return false;
  const QString cleanDir = QFileInfo(exePath).absolutePath();
  return cleanDir == QLatin1String("/usr/bin") || cleanDir == QLatin1String("/usr/local/bin") ||
         cleanDir == QLatin1String("/bin");
#else
  Q_UNUSED(exePath);
  return false;
#endif
}

bool openWithLocked(const QString &exePath) {
#ifdef Q_OS_LINUX
  return openWithSystemProvided(exePath);
#else
  Q_UNUSED(exePath);
  return false;
#endif
}

bool hasUserOpenWithRegistration() {
#ifdef Q_OS_WIN
  return !hkcuAppCommand().isEmpty() || !hkcuProgIdCommand().isEmpty();
#elif defined(Q_OS_LINUX)
  const QString path = userDesktopEntryPath();
  return !path.isEmpty() && QFileInfo::exists(path);
#else
  return false;
#endif
}

bool openWithRegisteredFor(const QString &exePath) {
  if (exePath.isEmpty())
    return false;
  if (openWithSystemProvided(exePath))
    return true;
#ifdef Q_OS_WIN
  const QString expected = openCommand(exePath);
  return QString::compare(hkcuAppCommand(), expected, Qt::CaseInsensitive) == 0 &&
         QString::compare(hkcuProgIdCommand(), expected, Qt::CaseInsensitive) == 0;
#elif defined(Q_OS_LINUX)
  const QString path = userDesktopEntryPath();
  return !path.isEmpty() && desktopFileMatches(path, exePath);
#else
  return false;
#endif
}

bool registerOpenWith(const QString &exePath, QString *error) {
  if (exePath.isEmpty()) {
    setError(error, QStringLiteral("empty executable path"));
    return false;
  }
#ifdef Q_OS_WIN
  const QString cmd = openCommand(exePath);
  const QString iconValue = nativeExePath(exePath) + QStringLiteral(",0");

  QSettings classes(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"), QSettings::NativeFormat);
  classes.setValue(QStringLiteral("%1/Default").arg(QLatin1String(kProgId)), QLatin1String(kAppName));
  classes.setValue(QStringLiteral("%1/FriendlyTypeName").arg(QLatin1String(kProgId)), QLatin1String(kAppName));
  classes.setValue(QStringLiteral("%1/DefaultIcon/Default").arg(QLatin1String(kProgId)), iconValue);
  classes.setValue(QStringLiteral("%1/shell/open/FriendlyAppName").arg(QLatin1String(kProgId)),
                   QLatin1String(kAppName));
  classes.setValue(QStringLiteral("%1/shell/open/command/Default").arg(QLatin1String(kProgId)), cmd);

  classes.setValue(QStringLiteral("Applications/FFChan.exe/FriendlyAppName"), QLatin1String(kAppName));
  classes.setValue(QStringLiteral("Applications/FFChan.exe/DefaultIcon/Default"), iconValue);
  classes.setValue(QStringLiteral("Applications/FFChan.exe/shell/open/FriendlyAppName"), QLatin1String(kAppName));
  classes.setValue(QStringLiteral("Applications/FFChan.exe/shell/open/command/Default"), cmd);

  for (const char *ext : kSupportedExtensions) {
    const QString dotExt = QStringLiteral(".") + QLatin1String(ext);
    classes.setValue(QStringLiteral("Applications/FFChan.exe/SupportedTypes/") + dotExt, QString());
    classes.setValue(dotExt + QStringLiteral("/OpenWithProgids/") + QLatin1String(kProgId), QString());
  }
  for (const char *perceived : kPerceivedTypes) {
    classes.setValue(QStringLiteral("SystemFileAssociations/%1/OpenWithList/FFChan.exe/Default")
                         .arg(QLatin1String(perceived)),
                     QString());
  }
  if (!checkSettings(classes, QStringLiteral("Software\\Classes"), error))
    return false;

  QSettings caps(QStringLiteral("HKEY_CURRENT_USER\\") + QLatin1String(kCapabilitiesSubkey), QSettings::NativeFormat);
  caps.setValue(QStringLiteral("ApplicationName"), QLatin1String(kAppName));
  caps.setValue(QStringLiteral("ApplicationDescription"), QLatin1String(kAppDescription));
  for (const char *ext : kSupportedExtensions) {
    const QString dotExt = QStringLiteral(".") + QLatin1String(ext);
    caps.setValue(QStringLiteral("FileAssociations/") + dotExt, QLatin1String(kProgId));
  }
  if (!checkSettings(caps, QLatin1String(kCapabilitiesSubkey), error))
    return false;

  QSettings regApps(QStringLiteral("HKEY_CURRENT_USER\\Software\\RegisteredApplications"), QSettings::NativeFormat);
  regApps.setValue(QLatin1String(kAppName), QLatin1String(kCapabilitiesSubkey));
  if (!checkSettings(regApps, QStringLiteral("RegisteredApplications"), error))
    return false;

  SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
  return true;
#elif defined(Q_OS_LINUX)
  const QString path = userDesktopEntryPath();
  if (path.isEmpty()) {
    setError(error, QStringLiteral("cannot locate applications directory"));
    return false;
  }
  QString iconError;
  LinuxContextMenu::ensureIcon(&iconError);
  if (!writeDesktopFile(path, desktopEntryContent(exePath, LinuxContextMenu::menuIcon()), false, error))
    return false;
  refreshDesktopDatabase(QFileInfo(path).absolutePath());
  return true;
#else
  setError(error, QStringLiteral("unsupported platform"));
  return false;
#endif
}

bool unregisterOpenWith(const QString &exePath, QString *error) {
#ifdef Q_OS_WIN
  QSettings classes(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"), QSettings::NativeFormat);
  classes.remove(QLatin1String(kProgId));
  classes.remove(QStringLiteral("Applications/FFChan.exe"));
  for (const char *ext : kSupportedExtensions) {
    classes.remove(QStringLiteral(".%1/OpenWithProgids/%2").arg(QLatin1String(ext), QLatin1String(kProgId)));
  }
  for (const char *perceived : kPerceivedTypes) {
    classes.remove(QStringLiteral("SystemFileAssociations/%1/OpenWithList/FFChan.exe")
                       .arg(QLatin1String(perceived)));
  }
  if (!checkSettings(classes, QStringLiteral("Software\\Classes"), error))
    return false;

  QSettings ffchan(QStringLiteral("HKEY_CURRENT_USER\\Software\\FFChan"), QSettings::NativeFormat);
  ffchan.remove(QStringLiteral("Capabilities"));
  if (!checkSettings(ffchan, QStringLiteral("Software\\FFChan"), error))
    return false;

  QSettings regApps(QStringLiteral("HKEY_CURRENT_USER\\Software\\RegisteredApplications"), QSettings::NativeFormat);
  regApps.remove(QLatin1String(kAppName));
  if (!checkSettings(regApps, QStringLiteral("RegisteredApplications"), error))
    return false;

  if (!exePath.isEmpty() && openWithSystemProvided(exePath)) {
    if (!unregisterHklmOpenWith(error))
      return false;
  }

  SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
  return true;
#elif defined(Q_OS_LINUX)
  Q_UNUSED(exePath);
  const QString path = userDesktopEntryPath();
  if (!path.isEmpty() && QFileInfo::exists(path)) {
    if (!QFile::remove(path)) {
      setError(error, path + QStringLiteral(": cannot remove"));
      return false;
    }
    refreshDesktopDatabase(QFileInfo(path).absolutePath());
  }
  return true;
#else
  Q_UNUSED(exePath);
  setError(error, QStringLiteral("unsupported platform"));
  return false;
#endif
}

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
  return !path.isEmpty() && QFileInfo::exists(path) && desktopFileMatches(path, exePath);
#else
  return false;
#endif
}

bool createDesktopShortcut(const QString &exePath, QString *error) {
  if (exePath.isEmpty()) {
    setError(error, QStringLiteral("empty executable path"));
    return false;
  }
  const QString path = desktopShortcutPath();
  if (path.isEmpty()) {
    setError(error, QStringLiteral("cannot locate desktop directory"));
    return false;
  }
#ifdef Q_OS_WIN
  const QString publicPath = publicDesktopShortcutPath();
  if (!publicPath.isEmpty() && QFileInfo::exists(publicPath) && shortcutTargetMatches(publicPath, exePath)) {
    if (QFileInfo::exists(path))
      QFile::remove(path);
    return true;
  }
  const QString nativeExe = nativeExePath(exePath);
  const QString nativeDir = QDir::toNativeSeparators(QFileInfo(exePath).absolutePath());
  const QString nativeLink = QDir::toNativeSeparators(path);
  QDir().mkpath(QFileInfo(path).absolutePath());

  const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool shouldUninit = (initHr == S_OK || initHr == S_FALSE);
  if (FAILED(initHr) && initHr != RPC_E_CHANGED_MODE) {
    setError(error, QStringLiteral("CoInitializeEx failed"));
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
    setError(error, QStringLiteral("failed to write desktop shortcut (%1)")
                        .arg(QString::number(static_cast<unsigned long>(hr), 16)));
  }
  return ok;
#elif defined(Q_OS_LINUX)
  QString iconError;
  LinuxContextMenu::ensureIcon(&iconError);
  if (!writeDesktopFile(path, desktopEntryContent(exePath, LinuxContextMenu::menuIcon()), true, error))
    return false;
  markDesktopFileTrusted(path);
  return true;
#else
  setError(error, QStringLiteral("unsupported platform"));
  return false;
#endif
}

bool removeDesktopShortcut(QString *error) {
  const QString path = desktopShortcutPath();
  if (!path.isEmpty() && QFileInfo::exists(path)) {
    if (!QFile::remove(path)) {
      setError(error, path + QStringLiteral(": cannot remove"));
      return false;
    }
  }
#ifdef Q_OS_WIN
  const QString publicPath = publicDesktopShortcutPath();
  if (!publicPath.isEmpty() && QFileInfo::exists(publicPath)) {
    if (!QFile::remove(publicPath)) {
      const QString nativePublic = QDir::toNativeSeparators(publicPath);
      const std::wstring params = L"/d /c del /f /q \"" + nativePublic.toStdWString() + L"\"";
      if (!runElevated(L"cmd.exe", params, error,
                       QStringLiteral("removing the public desktop shortcut requires administrator approval"),
                       QStringLiteral("failed to remove public desktop shortcut"))) {
        return false;
      }
      if (QFileInfo::exists(publicPath)) {
        setError(error, publicPath + QStringLiteral(": cannot remove"));
        return false;
      }
    }
  }
#endif
  return true;
}

} // namespace OpenWithRegistry
} // namespace FFChan
