// lint:allow-long-file: document engine inspection, install, and cancellation share one backend workflow
#include "core/Localization.h"
#include "services/DocumentService.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include "core/ToolOutputCleanup.h"
#include "core/ZipMini.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPointer>
#include <QStringConverter>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTextStream>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtMath>
#include <algorithm>
#include <atomic>
#include <utility>
#include <yaml-cpp/yaml.h>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif
#include "services/document/DocumentInternals.h"

namespace FFChan {

using namespace document;

namespace document {

QString shellSingleQuote(const QString &value) {
  QString out = value;
  out.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
  return QLatin1Char('\'') + out + QLatin1Char('\'');
}

} // namespace document

namespace {

#if defined(Q_OS_WIN)
QString findWingetExecutable() {
  QString exe = QStandardPaths::findExecutable(QStringLiteral("winget"));
  if (!exe.isEmpty())
    return exe;
  QString localApp = qEnvironmentVariable("LOCALAPPDATA").trimmed();
  if (localApp.isEmpty())
    localApp = QDir::homePath() + QStringLiteral("/AppData/Local");
  const QString aliasExe = QDir(localApp).filePath(QStringLiteral("Microsoft/WindowsApps/winget.exe"));
  if (QFileInfo::exists(aliasExe))
    return aliasExe;
  return {};
}
#endif

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
QStringList buildPandocDownloadUrls(const QString &sourceId, const QString &ver, const QString &assetName) {
  const QString officialUrl =
      QStringLiteral("https://github.com/jgm/pandoc/releases/download/%1/%2").arg(ver, assetName);
  const QString lzuUrl =
      QStringLiteral("https://mirror.lzu.edu.cn/github-release/jgm/pandoc/pandoc%20%1/%2").arg(ver, assetName);
  const QString ghProxyUrl = QStringLiteral("https://gh-proxy.org/") + officialUrl;
  const QString ghFastUrl = QStringLiteral("https://ghfast.top/") + officialUrl;
  const QString ghProxyNetUrl = QStringLiteral("https://ghproxy.net/") + officialUrl;
  const QString githubProxyCcUrl = QStringLiteral("https://githubproxy.cc/") + officialUrl;

  const QString src = sourceId.trimmed().toLower();
  if (src == QLatin1String("github") || src == QLatin1String("official"))
    return {officialUrl};
  if (src == QLatin1String("ghproxy"))
    return {ghProxyUrl, ghFastUrl, lzuUrl, ghProxyNetUrl, githubProxyCcUrl, officialUrl};
  if (src == QLatin1String("ghfast"))
    return {ghFastUrl, ghProxyUrl, lzuUrl, ghProxyNetUrl, githubProxyCcUrl, officialUrl};
  // Default / "lzu"
  return {lzuUrl, ghProxyUrl, ghFastUrl, ghProxyNetUrl, githubProxyCcUrl, officialUrl};
}
#endif

} // namespace

QVariantMap DocumentService::inspectInstallOptions() const {
  const QString rawArch = QSysInfo::currentCpuArchitecture().toLower();
  const bool isArm64 = rawArch.contains(QStringLiteral("arm64")) || rawArch.contains(QStringLiteral("aarch64"));
  const QString archLabel = isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64");

  QVariantMap info;
#if defined(Q_OS_WIN)
  info[QStringLiteral("platform")] = QStringLiteral("windows");
#elif defined(Q_OS_MAC)
  info[QStringLiteral("platform")] = QStringLiteral("macos");
#else
  info[QStringLiteral("platform")] = QStringLiteral("linux");
#endif
  info[QStringLiteral("hasLibreOffice")] = hasLibreOffice();
  info[QStringLiteral("hasPandoc")] = hasPandoc();
  info[QStringLiteral("hasOfficeCom")] = hasOfficeCom();
  info[QStringLiteral("officeComName")] = m_officeComName;
  info[QStringLiteral("hasWordCom")] = m_hasWordCom;
  info[QStringLiteral("hasExcelCom")] = m_hasExcelCom;
  info[QStringLiteral("hasPptCom")] = m_hasPptCom;
  info[QStringLiteral("hasWineOffice")] = hasWineOffice();
  info[QStringLiteral("wineOfficeName")] = m_wineOfficeName;
  info[QStringLiteral("wineBin")] = m_wineBin;
  info[QStringLiteral("winePrefix")] = m_winePrefix;
  info[QStringLiteral("winePrefixManual")] = getSetting("doc/wine-prefix");
  info[QStringLiteral("wineBinManual")] = getSetting("doc/wine-bin");
  info[QStringLiteral("hasWineWord")] = m_hasWineWord;
  info[QStringLiteral("hasWineExcel")] = m_hasWineExcel;
  info[QStringLiteral("hasWinePpt")] = m_hasWinePpt;
  info[QStringLiteral("hasLinuxWps")] = hasLinuxWps();
  info[QStringLiteral("hasLinuxWpsBinary")] = hasLinuxWpsBinary();
  info[QStringLiteral("linuxWpsPath")] = m_linuxWpsPath;
  info[QStringLiteral("linuxWpsManualPath")] = getSetting("doc/linux-wps-path");
  info[QStringLiteral("hasLinuxWpsPyRpc")] = m_hasLinuxWpsPyRpc;
  const QString pyVenvDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("pywpsrpc-venv"));
  info[QStringLiteral("pywpsrpcCmd")] =
      QStringLiteral("python3 -m venv '%1' && '%1/bin/pip' install pywpsrpc").arg(pyVenvDir);
  info[QStringLiteral("pywpsrpcCmdMirror")] =
      QStringLiteral(
          "python3 -m venv '%1' && '%1/bin/pip' install -i https://pypi.tuna.tsinghua.edu.cn/simple pywpsrpc")
          .arg(pyVenvDir);
  info[QStringLiteral("wpsLinuxWebsite")] = QStringLiteral("https://linux.wps.cn/");
  info[QStringLiteral("wpsWinWebsite")] = QStringLiteral("https://www.wps.cn/");
  info[QStringLiteral("msOfficeWebsite")] = QStringLiteral("https://www.microsoft.com/microsoft-365");
  info[QStringLiteral("arch")] = archLabel;
  // PDF page rendering: Qt PDF is linked in for official builds, so pdftoppm
  // (poppler) is only needed by builds without it (e.g. the Arch package).
#ifdef FFCHAN_HAS_QT_PDF
  info[QStringLiteral("hasQtPdf")] = true;
#else
  info[QStringLiteral("hasQtPdf")] = false;
#endif
  info[QStringLiteral("hasPdftoppm")] = !m_pdftoppmPath.isEmpty();
  info[QStringLiteral("pdftoppmWebsite")] = QStringLiteral("https://poppler.freedesktop.org/");
  info[QStringLiteral("portableDir")] = AppPaths::dataDirectory();
  info[QStringLiteral("libreOfficePath")] = m_libreOfficePath;
  info[QStringLiteral("pandocPath")] = m_pandocPath;
  info[QStringLiteral("libreOfficeManualPath")] = getSetting("doc/libreoffice-path");
  info[QStringLiteral("pandocManualPath")] = getSetting("doc/pandoc-path");
  info[QStringLiteral("libreOfficeDiskEst")] = QStringLiteral("~600–800 MB");
  info[QStringLiteral("pandocDiskEst")] = QStringLiteral("~100–150 MB");
  // Direct users to the China mirrors instead of the upstream project pages;
  // these are the same downloads, just cached locally.
  info[QStringLiteral("libreOfficeWebsite")] = QStringLiteral("https://mirrors.tuna.tsinghua.edu.cn/libreoffice/");
  info[QStringLiteral("libreOfficeWebsiteOfficial")] =
      QStringLiteral("https://www.libreoffice.org/download/download-libreoffice/");
  info[QStringLiteral("pandocWebsite")] = QStringLiteral("https://mirror.lzu.edu.cn/github-release/jgm/pandoc/");
  info[QStringLiteral("pandocWebsiteOfficial")] = QStringLiteral("https://github.com/jgm/pandoc/releases/latest");
  info[QStringLiteral("pandocSources")] =
      QStringList{QStringLiteral("lzu"), QStringLiteral("ghproxy"), QStringLiteral("ghfast"), QStringLiteral("github")};
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
  info[QStringLiteral("canBinaryInstallPandoc")] = true;
#else
  info[QStringLiteral("canBinaryInstallPandoc")] = false;
#endif
  // LibreOffice is package-manager only now (deb/rpm/winget); no portable
  // AppImage download button.
  info[QStringLiteral("canBinaryInstallLibreOffice")] = false;

  QString pmName;
  QString loCmd;
  QString pdCmd;
  QString popplerCmd;
  bool canAutoInstall = false;
  bool canInstallPoppler = false;

#if defined(Q_OS_WIN)
  if (!findWingetExecutable().isEmpty()) {
    pmName = QStringLiteral("winget");
    loCmd = QStringLiteral("winget install -e --id TheDocumentFoundation.LibreOffice");
    pdCmd = QStringLiteral("winget install -e --id JohnMacFarlane.Pandoc");
    popplerCmd = QStringLiteral("winget install -e --id oschwartz10612.Poppler");
    canAutoInstall = true;
    canInstallPoppler = true;
  }
#elif defined(Q_OS_LINUX)
  const bool hasPkexec = !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty();
  if (!QStandardPaths::findExecutable(QStringLiteral("pacman")).isEmpty()) {
    pmName = QStringLiteral("pacman");
    loCmd = QStringLiteral("sudo pacman -S --needed --noconfirm libreoffice-fresh");
    pdCmd = QStringLiteral("sudo pacman -S --needed --noconfirm pandoc");
    popplerCmd = QStringLiteral("sudo pacman -S --needed --noconfirm poppler");
    canAutoInstall = hasPkexec;
    canInstallPoppler = hasPkexec;
  } else if (!QStandardPaths::findExecutable(QStringLiteral("apt-get")).isEmpty()) {
    pmName = QStringLiteral("apt");
    loCmd = QStringLiteral("sudo apt-get update && sudo apt-get install -y libreoffice");
    pdCmd = QStringLiteral("sudo apt-get update && sudo apt-get install -y pandoc");
    popplerCmd = QStringLiteral("sudo apt-get update && sudo apt-get install -y poppler-utils");
    canAutoInstall = hasPkexec;
    canInstallPoppler = hasPkexec;
  } else if (!QStandardPaths::findExecutable(QStringLiteral("dnf")).isEmpty()) {
    pmName = QStringLiteral("dnf");
    loCmd = QStringLiteral("sudo dnf install -y libreoffice");
    pdCmd = QStringLiteral("sudo dnf install -y pandoc");
    popplerCmd = QStringLiteral("sudo dnf install -y poppler-utils");
    canAutoInstall = hasPkexec;
    canInstallPoppler = hasPkexec;
  } else if (!QStandardPaths::findExecutable(QStringLiteral("zypper")).isEmpty()) {
    pmName = QStringLiteral("zypper");
    loCmd = QStringLiteral("sudo zypper --non-interactive install libreoffice");
    pdCmd = QStringLiteral("sudo zypper --non-interactive install pandoc");
    popplerCmd = QStringLiteral("sudo zypper --non-interactive install poppler-tools");
    canAutoInstall = hasPkexec;
    canInstallPoppler = hasPkexec;
  } else if (!QStandardPaths::findExecutable(QStringLiteral("flatpak")).isEmpty()) {
    pmName = QStringLiteral("flatpak");
    loCmd = QStringLiteral("flatpak install -y flathub org.libreoffice.LibreOffice");
    pdCmd = QString();
    canAutoInstall = true;
  }
#endif

  info[QStringLiteral("packageManager")] = pmName;
  info[QStringLiteral("libreOfficeCmd")] = loCmd;
  info[QStringLiteral("pandocCmd")] = pdCmd;
  info[QStringLiteral("canAutoInstall")] = canAutoInstall;
  info[QStringLiteral("pdftoppmCmd")] = popplerCmd;
  info[QStringLiteral("canInstallPdftoppm")] = canInstallPoppler;
  return info;
}
void DocumentService::installEngine(const QString &engineId, bool useChinaMirror) {
  Q_UNUSED(useChinaMirror);
  if (m_installProc)
    return;
  const QVariantMap opts = inspectInstallOptions();
  const QString pm = opts.value(QStringLiteral("packageManager")).toString();
  const bool isLo = (engineId == QLatin1String("libreoffice"));
  const bool isPd = (engineId == QLatin1String("pandoc"));
  const bool isPyWpsRpc = (engineId == QLatin1String("pywpsrpc"));
  const bool isPoppler = (engineId == QLatin1String("pdftoppm"));
  if (!isLo && !isPd && !isPyWpsRpc && !isPoppler)
    return;

  QString program;
  QStringList args;
#if defined(Q_OS_WIN)
  Q_UNUSED(useChinaMirror);
  if (pm == QLatin1String("winget") && (isLo || isPd || isPoppler)) {
    const QString wingetExe = findWingetExecutable();
    program = wingetExe.isEmpty() ? QStringLiteral("winget") : wingetExe;
    const QString pkgId = isLo ? QStringLiteral("TheDocumentFoundation.LibreOffice")
                               : (isPd ? QStringLiteral("JohnMacFarlane.Pandoc")
                                       : QStringLiteral("oschwartz10612.Poppler"));
    args << QStringLiteral("install") << QStringLiteral("-e") << QStringLiteral("--id") << pkgId
         << QStringLiteral("--accept-package-agreements") << QStringLiteral("--accept-source-agreements")
         << QStringLiteral("--disable-interactivity");
  }
#elif defined(Q_OS_LINUX)
  if (isPyWpsRpc) {
    // Pick a Python interpreter that actually has the ssl module. Distro or
    // PATH python3 builds without _ssl cannot talk to PyPI over HTTPS (the
    // old script died with "The 'ssl' module is unavailable"), while the
    // system /usr/bin/python3 usually can.
    QStringList pyCandidates;
    const QString pathPy = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (!pathPy.isEmpty())
      pyCandidates << pathPy;
    for (const QString &candidate : {QStringLiteral("/usr/bin/python3"), QStringLiteral("/usr/local/bin/python3"),
                                     QStringLiteral("/usr/bin/python3.12"), QStringLiteral("/usr/bin/python3.11"),
                                     QStringLiteral("/usr/bin/python3.13")}) {
      if (QFileInfo::exists(candidate))
        pyCandidates << candidate;
    }
    pyCandidates.removeDuplicates();

    QString py3;
    bool pyHasSsl = false;
    for (const QString &candidate : pyCandidates) {
      QProcess probe;
      probe.start(candidate, QStringList() << QStringLiteral("-c") << QStringLiteral("import ssl"));
      if (probe.waitForFinished(2500) && probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0) {
        py3 = candidate;
        pyHasSsl = true;
        break;
      }
    }
    if (py3.isEmpty() && !pyCandidates.isEmpty())
      py3 = pyCandidates.first();

    if (!py3.isEmpty()) {
      const QString venvDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("pywpsrpc-venv"));
      const QString mirrorFlag =
          useChinaMirror ? QStringLiteral(" -i https://pypi.tuna.tsinghua.edu.cn/simple") : QString();
      const QString sslNote =
          pyHasSsl ? QStringLiteral("echo 'Python has ssl: %1'\n").arg(py3)
                   : QStringLiteral("echo 'Warning: %1 has no ssl module; will try the HTTP mirror.'\n").arg(py3);
      const QString cmd =
          QStringLiteral("set -e\n"
                         "VENV=%1\n"
                         "PY=%2\n"
                         "%3"
                         "echo 'Creating isolated venv:' \"$VENV\"\n"
                         "if [ -x \"$VENV/bin/python\" ] && ! \"$VENV/bin/python\" -c 'import ssl' 2>/dev/null; then\n"
                         "  echo 'Existing venv has no ssl; recreating it...'\n"
                         "  rm -rf \"$VENV\"\n"
                         "fi\n"
                         "if [ ! -x \"$VENV/bin/python\" ]; then \"$PY\" -m venv \"$VENV\"; fi\n"
                         "if [ ! -x \"$VENV/bin/pip\" ]; then \"$VENV/bin/python\" -m ensurepip --upgrade; fi\n"
                         "echo 'Installing pywpsrpc...'\n"
                         "if \"$VENV/bin/python\" -c 'import ssl' 2>/dev/null; then\n"
                         "  \"$VENV/bin/pip\" install%4 --upgrade pip pywpsrpc\n"
                         "else\n"
                         "  echo 'SSL module missing; retrying over HTTP mirror...'\n"
                         "  \"$VENV/bin/pip\" install --index-url http://pypi.tuna.tsinghua.edu.cn/simple "
                         "--trusted-host pypi.tuna.tsinghua.edu.cn --upgrade pip pywpsrpc\n"
                         "fi\n"
                         "echo 'pywpsrpc ready.'\n")
              .arg(shellSingleQuote(venvDir), shellSingleQuote(py3), sslNote, mirrorFlag);
      program = QStringLiteral("/bin/sh");
      args << QStringLiteral("-c") << cmd;
    } else {
      program = QStringLiteral("/bin/sh");
      args << QStringLiteral("-c")
           << QStringLiteral("echo 'No python3 found. Install python3 and python3-venv first.'; exit 1");
    }
  } else if (pm == QLatin1String("pacman")) {
    program = QStringLiteral("pkexec");
    args << QStringLiteral("pacman") << QStringLiteral("-S") << QStringLiteral("--needed")
         << QStringLiteral("--noconfirm")
         << (isPoppler ? QStringLiteral("poppler")
                       : (isLo ? QStringLiteral("libreoffice-fresh") : QStringLiteral("pandoc")));
  } else if (pm == QLatin1String("apt")) {
    program = QStringLiteral("pkexec");
    const QString aptPkg = isPoppler ? QStringLiteral("apt-get update && apt-get install -y poppler-utils")
                                     : (isLo ? QStringLiteral("apt-get update && apt-get install -y libreoffice")
                                             : QStringLiteral("apt-get update && apt-get install -y pandoc"));
    args << QStringLiteral("sh") << QStringLiteral("-c") << aptPkg;
  } else if (pm == QLatin1String("dnf")) {
    program = QStringLiteral("pkexec");
    args << QStringLiteral("dnf") << QStringLiteral("install") << QStringLiteral("-y")
         << (isPoppler ? QStringLiteral("poppler-utils")
                       : (isLo ? QStringLiteral("libreoffice") : QStringLiteral("pandoc")));
  } else if (pm == QLatin1String("zypper")) {
    program = QStringLiteral("pkexec");
    args << QStringLiteral("zypper") << QStringLiteral("--non-interactive") << QStringLiteral("install")
         << (isPoppler ? QStringLiteral("poppler-tools")
                       : (isLo ? QStringLiteral("libreoffice") : QStringLiteral("pandoc")));
  } else if (pm == QLatin1String("flatpak") && isLo) {
    program = QStringLiteral("flatpak");
    args << QStringLiteral("install") << QStringLiteral("-y") << QStringLiteral("flathub")
         << QStringLiteral("org.libreoffice.LibreOffice");
  }
#endif

  if (program.isEmpty()) {
    emit installFinished(false, localizeText(QStringLiteral("当前环境未检测到可用包管理器，请复制命令或从官网安装")));
    return;
  }

  m_cancelInstallRequested = false;
  m_installLog = QStringLiteral("> %1 %2\n").arg(program, args.join(QLatin1Char(' ')));
  emit installLogChanged();

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (!m_installProc)
      return;
    appendInstallLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
  });
  // A failed start (pkexec/winget removed, policy denied, ...) never emits finished(), which
  // used to leave installing() stuck true forever (docs review D7/R3-P1-08).
  connect(m_installProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (!m_installProc)
      return;
    if (error == QProcess::FailedToStart) {
      const QString message = localizeText(QStringLiteral("无法启动安装进程: %1")).arg(m_installProc->errorString());
      appendInstallLog(message + QLatin1Char('\n'));
      flushInstallLog();
      m_installProc->deleteLater();
      m_installProc = nullptr;
      emit installingChanged();
      emit installFinished(false, message);
    } else if (error != QProcess::UnknownError && !m_cancelInstallRequested) {
      appendInstallLog(localizeText(QStringLiteral("安装进程错误: %1\n")).arg(m_installProc->errorString()));
    }
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int code, QProcess::ExitStatus st) {
            if (m_installProc) {
              appendInstallLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            flushInstallLog();
            emit installingChanged();
            const bool cancelled = m_cancelInstallRequested;
            m_cancelInstallRequested = false;
            const bool ok = !cancelled && (st == QProcess::NormalExit && code == 0);
            if (ok)
              detectEngines();
            emit installFinished(ok, cancelled ? localizeText(QStringLiteral("已取消安装"))
                                               : (ok ? localizeText(QStringLiteral("安装完成"))
                                                     : localizeText(QStringLiteral("安装未完成或已取消"))));
          });
  emit installingChanged();
  m_installProc->start(program, args);
}
void DocumentService::cancelInstall() {
  if (!m_installProc)
    return;
  m_cancelInstallRequested = true;
  appendInstallLog(localizeText(QStringLiteral("\n正在取消安装...\n")));
  flushInstallLog();
  if (m_installProc->state() != QProcess::NotRunning) {
    m_installProc->terminate();
    const QPointer<QProcess> proc(m_installProc);
    QTimer::singleShot(1200, this, [proc]() {
      if (proc && proc->state() != QProcess::NotRunning)
        proc->kill();
    });
  }
}
void DocumentService::installBinaryEngine(const QString &engineId, bool useChinaMirror) {
  installBinaryEngineFrom(engineId, useChinaMirror ? QStringLiteral("lzu") : QStringLiteral("github"));
}
void DocumentService::installBinaryEngineFrom(const QString &engineId, const QString &source) {
  if (m_installProc)
    return;
  if (engineId == QLatin1String("libreoffice")) {
    // LibreOffice is maintained by the distro/winget package manager now; the
    // portable AppImage zipped inside the app is not a supported install path.
    emit installFinished(false, localizeText(QStringLiteral("LibreOffice 请使用包管理器安装")));
    return;
  }
  if (engineId != QLatin1String("pandoc"))
    return;

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
  const QString rawArch = QSysInfo::currentCpuArchitecture().toLower();
  const bool isArm64 = rawArch.contains(QStringLiteral("arm64")) || rawArch.contains(QStringLiteral("aarch64"));
#endif
  const QString sourceId = source.trimmed().isEmpty() ? QStringLiteral("lzu") : source.trimmed().toLower();
  const QString targetDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("pandoc"));
  QString program;
  QStringList args;
  QString stdinScript;
  QString logHeader;

  const QString ver = QStringLiteral("3.14");
#if defined(Q_OS_WIN)
  const QString assetName = QStringLiteral("pandoc-%1-windows-x86_64.zip").arg(ver);
  const QStringList urls = buildPandocDownloadUrls(sourceId, ver, assetName);

  const auto psQuote = [](QString value) {
    value.replace(QLatin1Char('\''), QStringLiteral("''"));
    return value;
  };
  QStringList quotedUrls;
  for (const QString &u : urls)
    quotedUrls << (QLatin1Char('\'') + psQuote(u) + QLatin1Char('\''));

  stdinScript = QStringLiteral(R"PS1($ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$urls = @(__URLS__)
$zip = Join-Path $env:TEMP 'ffchan-pandoc.zip'
$extract = Join-Path $env:TEMP 'ffchan-pandoc-extract'
$target = '__TARGET__'
Remove-Item -Force -Recurse -ErrorAction SilentlyContinue $extract
New-Item -ItemType Directory -Force -Path $target, $extract | Out-Null
$hasCurl = [bool](Get-Command curl.exe -ErrorAction SilentlyContinue)
$downloaded = $false
foreach ($url in $urls) {
  Write-Output "Downloading $url ..."
  try {
    if ($hasCurl) {
      & curl.exe -fL --connect-timeout 15 --retry 1 --progress-bar -o $zip $url
      if ($LASTEXITCODE -eq 0) { $downloaded = $true; break }
    } else {
      Invoke-WebRequest -UseBasicParsing -TimeoutSec 20 -Uri $url -OutFile $zip
      $downloaded = $true
      break
    }
  } catch {
    Write-Output "Mirror failed: $($_.Exception.Message)"
  }
}
if (-not $downloaded) { throw 'Failed to download pandoc from all candidate URLs' }
Write-Output "Extracting pandoc to $target ..."
if (Get-Command tar.exe -ErrorAction SilentlyContinue) {
  & tar.exe -xf $zip -C $extract
  if ($LASTEXITCODE -ne 0) { throw "tar.exe failed with exit code $LASTEXITCODE" }
} else {
  Expand-Archive -LiteralPath $zip -DestinationPath $extract -Force
}
$src = Get-ChildItem -Path $extract -Recurse -Filter 'pandoc.exe' | Select-Object -First 1
if (-not $src) { throw 'pandoc.exe was not found inside the downloaded archive' }
Copy-Item -Force $src.FullName (Join-Path $target 'pandoc.exe')
foreach ($name in @('pandoc-server.exe', 'pandoc-lua.exe')) {
  $extra = Get-ChildItem -Path $extract -Recurse -Filter $name | Select-Object -First 1
  if ($extra) { Copy-Item -Force $extra.FullName (Join-Path $target $name) }
}
Remove-Item -Force -Recurse -ErrorAction SilentlyContinue $extract
Remove-Item -Force -ErrorAction SilentlyContinue $zip
& (Join-Path $target 'pandoc.exe') --version | Select-Object -First 1 | Write-Output
)PS1");
  stdinScript.replace(QStringLiteral("__URLS__"), quotedUrls.join(QStringLiteral(", ")));
  stdinScript.replace(QStringLiteral("__TARGET__"), psQuote(targetDir));
  program = QStandardPaths::findExecutable(QStringLiteral("powershell"));
  if (program.isEmpty())
    program = QStringLiteral("powershell.exe");
  args << QStringLiteral("-NoProfile") << QStringLiteral("-NonInteractive") << QStringLiteral("-ExecutionPolicy")
       << QStringLiteral("Bypass") << QStringLiteral("-Command") << QStringLiteral("-");
  logHeader = QStringLiteral("Windows · portable Pandoc %1 (%2, %3)")
                  .arg(ver, isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64"), sourceId);
#elif defined(Q_OS_LINUX)
  const QString archSuffix = isArm64 ? QStringLiteral("arm64") : QStringLiteral("amd64");
  const QString assetName = QStringLiteral("pandoc-%1-linux-%2.tar.gz").arg(ver, archSuffix);
  const QStringList urls = buildPandocDownloadUrls(sourceId, ver, assetName);

  QString downloadChain;
  for (const QString &candidate : urls) {
    const QString quoted = shellSingleQuote(candidate);
    downloadChain +=
        QStringLiteral("if [ \"$DOWNLOADED\" -eq 0 ]; then\n"
                       "  echo 'Downloading '%1' ...'\n"
                       "  if command -v curl >/dev/null 2>&1; then\n"
                       "    if curl -fL --connect-timeout 15 --retry 1 --progress-bar %1 -o \"$TMP_TGZ\"; then\n"
                       "      DOWNLOADED=1\n"
                       "    fi\n"
                       "  else\n"
                       "    if wget --timeout=15 -O \"$TMP_TGZ\" %1; then\n"
                       "      DOWNLOADED=1\n"
                       "    fi\n"
                       "  fi\n"
                       "fi\n")
            .arg(quoted);
  }

  QString script =
      QStringLiteral(
          "set -e\n"
          "TARGET_DIR=%1\n"
          "mkdir -p \"$TARGET_DIR\"\n"
          "TMP_TGZ=\"$TARGET_DIR/pandoc.tar.gz\"\n"
          "rm -f \"$TMP_TGZ\"\n"
          "DOWNLOADED=0\n"
          "%2"
          "if [ \"$DOWNLOADED\" -ne 1 ]; then echo 'All download mirrors failed.' >&2; rm -f \"$TMP_TGZ\"; exit 1; fi\n"
          "echo 'Extracting pandoc ...'\n"
          "tar -xzf \"$TMP_TGZ\" -C \"$TARGET_DIR\" --strip-components=1\n"
          "rm -f \"$TMP_TGZ\"\n"
          "chmod +x \"$TARGET_DIR/bin/pandoc\" 2>/dev/null || true\n"
          "echo 'Done.'\n")
          .arg(shellSingleQuote(targetDir), downloadChain);
  program = QStringLiteral("/bin/sh");
  args << QStringLiteral("-c") << script;
  logHeader = QStringLiteral("Linux · portable Pandoc %1 (%2, %3)")
                  .arg(ver, isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64"), sourceId);
#else
  Q_UNUSED(sourceId);
  emit installFinished(false, localizeText(QStringLiteral("当前系统不支持便携安装，请使用包管理器")));
  return;
#endif

  m_cancelInstallRequested = false;
  m_installLog = QStringLiteral("> Portable binary install: %1\n").arg(logHeader);
  emit installLogChanged();

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (!m_installProc)
      return;
    appendInstallLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
  });
  // A failed start (pkexec/winget removed, policy denied, ...) never emits finished(), which
  // used to leave installing() stuck true forever (docs review D7/R3-P1-08).
  connect(m_installProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (!m_installProc)
      return;
    if (error == QProcess::FailedToStart) {
      const QString message = localizeText(QStringLiteral("无法启动安装进程: %1")).arg(m_installProc->errorString());
      appendInstallLog(message + QLatin1Char('\n'));
      flushInstallLog();
      m_installProc->deleteLater();
      m_installProc = nullptr;
      emit installingChanged();
      emit installFinished(false, message);
    } else if (error != QProcess::UnknownError && !m_cancelInstallRequested) {
      appendInstallLog(localizeText(QStringLiteral("安装进程错误: %1\n")).arg(m_installProc->errorString()));
    }
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int code, QProcess::ExitStatus st) {
            if (m_installProc) {
              appendInstallLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            flushInstallLog();
            emit installingChanged();
            const bool cancelled = m_cancelInstallRequested;
            m_cancelInstallRequested = false;
            const bool ok = !cancelled && (st == QProcess::NormalExit && code == 0);
            if (ok)
              detectEngines();
            emit installFinished(ok, cancelled ? localizeText(QStringLiteral("已取消安装"))
                                               : (ok ? localizeText(QStringLiteral("便携包解压安装完成"))
                                                     : localizeText(QStringLiteral("下载或解压失败"))));
          });
  if (!stdinScript.isEmpty()) {
    connect(m_installProc, &QProcess::started, this, [this, stdinScript]() {
      if (!m_installProc)
        return;
      m_installProc->write(stdinScript.toUtf8());
      m_installProc->closeWriteChannel();
    });
  }
  emit installingChanged();
  m_installProc->start(program, args);
}

} // namespace FFChan
