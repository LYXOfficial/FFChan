#include "services/LinuxFFmpegSetup.h"
#include "app/Settings.h"
#include "core/AppPaths.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTextStream>
#include <QVariantList>

#if defined(Q_OS_LINUX)
#include <unistd.h>
#endif

namespace FFChan {

namespace {

// --- Cross-platform helpers (Linux + Windows) -------------------------------

QString probeBinaryVersion(const QString &binaryPath, const QString &expectedToken) {
  if (binaryPath.isEmpty())
    return {};
  const QFileInfo fi(binaryPath);
  if (!fi.exists() || !fi.isFile())
    return {};
#if !defined(Q_OS_WIN)
  if (!fi.isExecutable())
    return {};
#endif

  QProcess proc;
  proc.start(binaryPath, {QStringLiteral("-version")});
  if (!proc.waitForStarted(600))
    return {};
  if (!proc.waitForFinished(2000)) {
    proc.kill();
    proc.waitForFinished(300);
    return {};
  }
  const QString out = QString::fromUtf8(proc.readAllStandardOutput() + proc.readAllStandardError());
  QString firstLine = out.section('\n', 0, 0).trimmed();
  if (!firstLine.contains(expectedToken, Qt::CaseInsensitive))
    return {};
  return firstLine;
}

QString resolveCompanionFFprobe(const QString &ffmpegPath) {
  if (!ffmpegPath.isEmpty()) {
    const QFileInfo fi(ffmpegPath);
#if defined(Q_OS_WIN)
    const QString probeName = QStringLiteral("ffprobe.exe");
#else
    const QString probeName = QStringLiteral("ffprobe");
#endif
    const QString sibling = fi.dir().filePath(probeName);
    const QFileInfo sfi(sibling);
#if defined(Q_OS_WIN)
    // Windows executability is implied by the file existing (.exe).
    if (sfi.exists() && sfi.isFile()) {
      return sfi.absoluteFilePath();
    }
#else
    if (sfi.exists() && sfi.isFile() && sfi.isExecutable()) {
      return sfi.absoluteFilePath();
    }
#endif
  }
  return QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
}

#if defined(Q_OS_WIN)

QStringList scanWindowsFFmpegCandidates() {
  QStringList candidates;
  auto addIfFile = [&candidates](const QString &raw) {
    if (raw.isEmpty())
      return;
    const QFileInfo fi(raw);
    if (!fi.exists() || !fi.isFile())
      return;
    const QString abs = fi.absoluteFilePath();
    if (!candidates.contains(abs))
      candidates.append(abs);
  };

  addIfFile(QStandardPaths::findExecutable(QStringLiteral("ffmpeg")));
  const QStringList pathDirs = QString::fromLocal8Bit(qgetenv("PATH")).split(';', Qt::SkipEmptyParts);
  for (const QString &dir : pathDirs) {
    addIfFile(QDir(dir).filePath(QStringLiteral("ffmpeg.exe")));
  }
  const QString appDir = QCoreApplication::applicationDirPath();
  addIfFile(QDir(appDir).filePath(QStringLiteral("ffmpeg/ffmpeg.exe")));
  addIfFile(QDir(appDir).filePath(QStringLiteral("ffmpeg.exe")));
  addIfFile(QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("ffmpeg/ffmpeg.exe")));
  return candidates;
}

#endif // defined(Q_OS_WIN)

#if defined(Q_OS_LINUX)

struct DistroInfo {
  QString prettyName;
  QString id;
  QString idLike;
  QString packageManager;
  QString installCommand;
  QString hwDriverCommand;
  QString extraNote;
};

QString stripQuotes(QString value) {
  value = value.trimmed();
  if (value.size() >= 2 &&
      ((value.startsWith('"') && value.endsWith('"')) || (value.startsWith('\'') && value.endsWith('\'')))) {
    return value.mid(1, value.size() - 2);
  }
  return value;
}

DistroInfo detectDistroAndPackageManager() {
  DistroInfo info;
  QFile osRelease(QStringLiteral("/etc/os-release"));
  if (osRelease.open(QIODevice::ReadOnly | QIODevice::Text)) {
    QTextStream in(&osRelease);
    while (!in.atEnd()) {
      const QString line = in.readLine().trimmed();
      if (line.isEmpty() || line.startsWith('#'))
        continue;
      const qsizetype eq = line.indexOf('=');
      if (eq <= 0)
        continue;
      const QString key = line.left(eq).trimmed();
      const QString val = stripQuotes(line.mid(eq + 1));
      if (key == QLatin1String("PRETTY_NAME") || (key == QLatin1String("NAME") && info.prettyName.isEmpty())) {
        info.prettyName = val;
      } else if (key == QLatin1String("ID")) {
        info.id = val.toLower();
      } else if (key == QLatin1String("ID_LIKE")) {
        info.idLike = val.toLower();
      }
    }
  }
  if (info.prettyName.isEmpty()) {
    info.prettyName = QStringLiteral("Linux");
  }

  auto hasBin = [](const char *name) { return !QStandardPaths::findExecutable(QString::fromLatin1(name)).isEmpty(); };

  if (hasBin("pacman")) {
    info.packageManager = QStringLiteral("pacman");
    info.installCommand = QStringLiteral("sudo pacman -S --needed ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo pacman -S --needed libva-mesa-driver intel-media-driver libva-utils");
  } else if (hasBin("apt-get") || hasBin("apt")) {
    info.packageManager = QStringLiteral("apt");
    info.installCommand = QStringLiteral("sudo apt update && sudo apt install -y ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo apt install -y va-driver-all vainfo");
  } else if (hasBin("dnf")) {
    info.packageManager = QStringLiteral("dnf");
    info.installCommand = QStringLiteral("sudo dnf install -y ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo dnf install -y libva-utils mesa-va-drivers");
    if (info.id == QLatin1String("fedora") || info.idLike.contains(QLatin1String("fedora"))) {
      info.extraNote = QStringLiteral("rpmfusion");
    }
  } else if (hasBin("zypper")) {
    info.packageManager = QStringLiteral("zypper");
    info.installCommand = QStringLiteral("sudo zypper install -y ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo zypper install -y libva-utils Mesa-libva");
  } else if (hasBin("apk")) {
    info.packageManager = QStringLiteral("apk");
    info.installCommand = QStringLiteral("sudo apk add ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo apk add mesa-va-gallium libva-utils");
  } else if (hasBin("xbps-install")) {
    info.packageManager = QStringLiteral("xbps-install");
    info.installCommand = QStringLiteral("sudo xbps-install -Sy ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo xbps-install -Sy mesa-vaapi intel-media-driver libva-utils");
  } else if (hasBin("emerge")) {
    info.packageManager = QStringLiteral("emerge");
    info.installCommand = QStringLiteral("sudo emerge -av media-video/ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo emerge -av media-libs/libva media-video/libva-utils");
  } else if (hasBin("nix-env")) {
    info.packageManager = QStringLiteral("nix-env");
    info.installCommand = QStringLiteral("nix-env -iA nixpkgs.ffmpeg-full");
  }

  return info;
}

QString detectTerminalEmulator() {
  static const char *const kTerminals[] = {
      "konsole", "gnome-terminal", "kitty",      "alacritty",     "xfce4-terminal",
      "wezterm", "foot",           "lxterminal", "mate-terminal", "xterm",
  };
  for (const char *term : kTerminals) {
    if (!QStandardPaths::findExecutable(QString::fromLatin1(term)).isEmpty()) {
      return QString::fromLatin1(term);
    }
  }
  return {};
}

QStringList scanLinuxFFmpegCandidates() {
  QStringList candidates;
  auto addIfExec = [&candidates](const QString &raw) {
    if (raw.isEmpty())
      return;
    const QFileInfo fi(raw);
    if (!fi.exists() || !fi.isFile() || !fi.isExecutable())
      return;
    const QString abs = fi.absoluteFilePath();
    if (!candidates.contains(abs))
      candidates.append(abs);
  };

  addIfExec(QStandardPaths::findExecutable(QStringLiteral("ffmpeg")));

  const QString home = QDir::homePath();
  const QStringList common = {
      QStringLiteral("/usr/bin/ffmpeg"),           QStringLiteral("/usr/local/bin/ffmpeg"),
      home + QStringLiteral("/.local/bin/ffmpeg"), QStringLiteral("/opt/ffmpeg/bin/ffmpeg"),
      QStringLiteral("/snap/bin/ffmpeg"),          QStringLiteral("/home/linuxbrew/.linuxbrew/bin/ffmpeg"),
  };
  for (const QString &p : common) {
    addIfExec(p);
  }

  const QStringList pathDirs = QString::fromUtf8(qgetenv("PATH")).split(':', Qt::SkipEmptyParts);
  for (const QString &dir : pathDirs) {
    addIfExec(QDir(dir).filePath(QStringLiteral("ffmpeg")));
  }

  return candidates;
}

QVariantList detectDrmRenderNodes(bool *hasInaccessibleOut) {
  QVariantList list;
  bool anyInaccessible = false;
  const QDir driDir(QStringLiteral("/dev/dri"));
  if (driDir.exists()) {
    const QStringList entries =
        driDir.entryList({QStringLiteral("renderD*")}, QDir::System | QDir::Readable | QDir::Files, QDir::Name);
    for (const QString &entry : entries) {
      const QString fullPath = driDir.filePath(entry);
      const bool accessible = (::access(fullPath.toLocal8Bit().constData(), R_OK | W_OK) == 0);
      if (!accessible)
        anyInaccessible = true;
      QVariantMap item;
      item.insert(QStringLiteral("path"), fullPath);
      item.insert(QStringLiteral("accessible"), accessible);
      list.append(item);
    }
  }
  if (hasInaccessibleOut)
    *hasInaccessibleOut = anyInaccessible;
  return list;
}

bool buildPkexecInstallCommand(const QString &pkgMgr, QString &programOut, QStringList &argsOut) {
  if (pkgMgr == QLatin1String("pacman")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("pacman"), QStringLiteral("-S"), QStringLiteral("--noconfirm"),
               QStringLiteral("--needed"), QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("apt")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("sh"), QStringLiteral("-c"),
               QStringLiteral("apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("dnf")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("dnf"), QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("zypper")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("zypper"), QStringLiteral("--non-interactive"), QStringLiteral("install"),
               QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("apk")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("apk"), QStringLiteral("add"), QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("xbps-install")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("xbps-install"), QStringLiteral("-Sy"), QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("nix-env")) {
    programOut = QStringLiteral("nix-env");
    argsOut = {QStringLiteral("-iA"), QStringLiteral("nixpkgs.ffmpeg-full")};
    return true;
  }
  return false;
}

#endif // defined(Q_OS_LINUX)

} // namespace

// ---------------------------------------------------------------------------
// Pure helpers (testable on any host; no process or OS side effects)
// ---------------------------------------------------------------------------

QString LinuxFFmpegSetup::binaryArchPart(const QString &cpuArch, bool windows) {
  const QString arch = cpuArch.trimmed().toLower();
  const bool isArm64 = arch.contains(QStringLiteral("arm64")) || arch.contains(QStringLiteral("aarch64"));
  if (windows)
    return isArm64 ? QStringLiteral("winarm64") : QStringLiteral("win64");
  return isArm64 ? QStringLiteral("linuxarm64") : QStringLiteral("linux64");
}

QString LinuxFFmpegSetup::binaryDownloadUrl(const QString &cpuArch, bool windows, bool useChinaMirror) {
  const QString origin =
      QStringLiteral("https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/"
                     "ffmpeg-master-latest-%1-gpl.%2")
          .arg(binaryArchPart(cpuArch, windows), windows ? QStringLiteral("zip") : QStringLiteral("tar.xz"));
  return useChinaMirror ? (QStringLiteral("https://gh-proxy.com/") + origin) : origin;
}

QString LinuxFFmpegSetup::chooseInstallDir(const QString &appDir, const QString &dataDir, bool appDirWritable) {
  if (appDirWritable && !appDir.trimmed().isEmpty())
    return QDir(appDir).filePath(QStringLiteral("ffmpeg"));
  const QString data = dataDir.trimmed().isEmpty() ? appDir : dataDir;
  return QDir(data).filePath(QStringLiteral("ffmpeg"));
}

bool LinuxFFmpegSetup::isPortableTarget(const QString &installDir, const QString &appDir) {
  if (installDir.trimmed().isEmpty() || appDir.trimmed().isEmpty())
    return false;
  return QDir::cleanPath(installDir) == QDir::cleanPath(QDir(appDir).filePath(QStringLiteral("ffmpeg")));
}

QString LinuxFFmpegSetup::installedFfmpegPath(const QString &installDir, bool windows) {
  return QDir(installDir).filePath(windows ? QStringLiteral("ffmpeg.exe") : QStringLiteral("ffmpeg"));
}

QStringList LinuxFFmpegSetup::windowsPowerShellArgs() {
  return {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-ExecutionPolicy"),
          QStringLiteral("Bypass"),     QStringLiteral("-Command"),        QStringLiteral("-")};
}

QString LinuxFFmpegSetup::windowsInstallScript(const QString &url, const QString &targetDir, const QString &tempZipPath,
                                               const QString &tempExtractDir) {
  const auto psQuote = [](QString value) {
    value.replace(QLatin1Char('\''), QStringLiteral("''"));
    return value;
  };
  QString script = QStringLiteral(R"PS1($ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$url = '__URL__'
$zip = '__ZIP__'
$extract = '__EXTRACT__'
$target = '__TARGET__'
New-Item -ItemType Directory -Force -Path $target | Out-Null
New-Item -ItemType Directory -Force -Path $extract | Out-Null
try {
  Write-Output "Downloading $url ..."
  if (Get-Command curl.exe -ErrorAction SilentlyContinue) {
    & curl.exe -fL --retry 2 --progress-bar -o $zip $url
    if ($LASTEXITCODE -ne 0) { throw "curl.exe failed with exit code $LASTEXITCODE" }
  } else {
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $zip
  }
  Write-Output "Extracting ffmpeg & ffprobe to $target ..."
  if (Get-Command tar.exe -ErrorAction SilentlyContinue) {
    & tar.exe -xf $zip -C $extract
    if ($LASTEXITCODE -ne 0) { throw "tar.exe failed with exit code $LASTEXITCODE" }
  } else {
    Expand-Archive -LiteralPath $zip -DestinationPath $extract -Force
  }
  $src = Get-ChildItem -Path $extract -Recurse -Filter 'ffmpeg.exe' | Where-Object { $_.DirectoryName -like '*\bin' } | Select-Object -First 1
  if (-not $src) { throw 'ffmpeg.exe was not found inside the downloaded archive' }
  $binDir = $src.DirectoryName
  Copy-Item -Force (Join-Path $binDir 'ffmpeg.exe') $target
  Copy-Item -Force (Join-Path $binDir 'ffprobe.exe') $target
  $dlls = @(Get-ChildItem -Path $binDir -Filter '*.dll')
  if ($dlls.Count -gt 0) {
    $dlls | Copy-Item -Destination $target -Force
    Write-Output "Copied $($dlls.Count) shared-build DLL(s) to $target"
  } else {
    Write-Output 'Static build: no DLLs to copy'
  }
  Write-Output 'Verifying installed ffmpeg ...'
  & (Join-Path $target 'ffmpeg.exe') -version | Select-Object -First 1 | Write-Output
  if ($LASTEXITCODE -ne 0) { throw 'ffmpeg.exe -version failed' }
  Write-Output 'Done.'
} finally {
  Remove-Item -LiteralPath $zip -Force -Recurse -ErrorAction SilentlyContinue
  Remove-Item -LiteralPath $extract -Force -Recurse -ErrorAction SilentlyContinue
}
)PS1");
  script.replace(QStringLiteral("__URL__"), psQuote(url));
  script.replace(QStringLiteral("__ZIP__"), psQuote(tempZipPath));
  script.replace(QStringLiteral("__EXTRACT__"), psQuote(tempExtractDir));
  script.replace(QStringLiteral("__TARGET__"), psQuote(targetDir));
  return script;
}

LinuxFFmpegSetup::LinuxFFmpegSetup(QObject *parent) : QObject(parent) {}

LinuxFFmpegSetup::~LinuxFFmpegSetup() {
  cancelInstall();
  removeInstallTempDir();
}

void LinuxFFmpegSetup::removeInstallTempDir() {
  if (m_installTempDir.isEmpty())
    return;
  QDir(m_installTempDir).removeRecursively();
  m_installTempDir.clear();
}

bool LinuxFFmpegSetup::supported() const {
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
  return true;
#else
  return false;
#endif
}

QVariantMap LinuxFFmpegSetup::inspectEnvironment(const QString &currentFFmpegPath) const {
  QVariantMap out;
#if defined(Q_OS_LINUX)
  const DistroInfo distro = detectDistroAndPackageManager();
  const QStringList scanned = scanLinuxFFmpegCandidates();
  QString activePath = currentFFmpegPath.trimmed();
  if (activePath.isEmpty() && !scanned.isEmpty()) {
    activePath = scanned.first();
  }

  const QString ffmpegVer = probeBinaryVersion(activePath, QStringLiteral("ffmpeg"));
  const bool ffmpegValid = !ffmpegVer.isEmpty();

  const QString ffprobePath = resolveCompanionFFprobe(activePath);
  const QString ffprobeVer = probeBinaryVersion(ffprobePath, QStringLiteral("ffprobe"));
  const bool ffprobeValid = !ffprobeVer.isEmpty();

  bool hasInaccessibleDrm = false;
  const QVariantList drmDevices = detectDrmRenderNodes(&hasInaccessibleDrm);

  const bool hasPkexec = !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty();
  const QString terminalName = detectTerminalEmulator();

  QString prog;
  QStringList args;
  const bool canDirectInstall =
      buildPkexecInstallCommand(distro.packageManager, prog, args) && (prog != QLatin1String("pkexec") || hasPkexec);

  const QString rawArch = QSysInfo::currentCpuArchitecture().toLower();
  const bool isArm64 = rawArch.contains(QStringLiteral("arm64")) || rawArch.contains(QStringLiteral("aarch64"));

  out.insert(QStringLiteral("supported"), true);
  out.insert(QStringLiteral("arch"), isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64"));
  out.insert(QStringLiteral("diskEst"), QStringLiteral("~80–120 MB"));
  out.insert(QStringLiteral("portableDir"), AppPaths::dataDirectory());
  out.insert(QStringLiteral("canBinaryInstall"), true);
  out.insert(QStringLiteral("distroName"), distro.prettyName);
  out.insert(QStringLiteral("distroId"), distro.id);
  out.insert(QStringLiteral("packageManager"), distro.packageManager);
  out.insert(QStringLiteral("installCommand"), distro.installCommand);
  out.insert(QStringLiteral("hwDriverCommand"), distro.hwDriverCommand);
  out.insert(QStringLiteral("extraNote"), distro.extraNote);
  out.insert(QStringLiteral("hasPkexec"), hasPkexec);
  out.insert(QStringLiteral("canDirectInstall"), canDirectInstall);
  out.insert(QStringLiteral("terminalName"), terminalName);
  out.insert(QStringLiteral("ffmpegPath"), activePath);
  out.insert(QStringLiteral("ffmpegValid"), ffmpegValid);
  out.insert(QStringLiteral("ffmpegVersion"), ffmpegVer);
  out.insert(QStringLiteral("ffprobePath"), ffprobePath);
  out.insert(QStringLiteral("ffprobeValid"), ffprobeValid);
  out.insert(QStringLiteral("scannedPaths"), scanned);
  out.insert(QStringLiteral("drmDevices"), drmDevices);
  out.insert(QStringLiteral("hasInaccessibleDrm"), hasInaccessibleDrm);
  out.insert(QStringLiteral("drmFixCommand"), QStringLiteral("sudo usermod -aG render,video $USER"));
#elif defined(Q_OS_WIN)
  const QStringList scanned = scanWindowsFFmpegCandidates();
  QString activePath = currentFFmpegPath.trimmed();
  if (activePath.isEmpty() && !scanned.isEmpty())
    activePath = scanned.first();

  const QString ffmpegVer = probeBinaryVersion(activePath, QStringLiteral("ffmpeg"));
  const QString ffprobePath = resolveCompanionFFprobe(activePath);
  const QString ffprobeVer = probeBinaryVersion(ffprobePath, QStringLiteral("ffprobe"));

  out.insert(QStringLiteral("supported"), true);
  out.insert(QStringLiteral("arch"), binaryArchPart(QSysInfo::currentCpuArchitecture(), true));
  out.insert(QStringLiteral("diskEst"), QStringLiteral("~80–120 MB"));
  out.insert(QStringLiteral("portableDir"), AppPaths::dataDirectory());
  out.insert(QStringLiteral("canBinaryInstall"), true);
  out.insert(QStringLiteral("distroName"), QStringLiteral("Windows"));
  out.insert(QStringLiteral("distroId"), QStringLiteral("windows"));
  out.insert(QStringLiteral("packageManager"), QString());
  out.insert(QStringLiteral("installCommand"), QString());
  out.insert(QStringLiteral("hwDriverCommand"), QString());
  out.insert(QStringLiteral("extraNote"), QString());
  out.insert(QStringLiteral("hasPkexec"), false);
  out.insert(QStringLiteral("canDirectInstall"), false);
  out.insert(QStringLiteral("terminalName"), QString());
  out.insert(QStringLiteral("ffmpegPath"), activePath);
  out.insert(QStringLiteral("ffmpegValid"), !ffmpegVer.isEmpty());
  out.insert(QStringLiteral("ffmpegVersion"), ffmpegVer);
  out.insert(QStringLiteral("ffprobePath"), ffprobePath);
  out.insert(QStringLiteral("ffprobeValid"), !ffprobeVer.isEmpty());
  out.insert(QStringLiteral("scannedPaths"), scanned);
  out.insert(QStringLiteral("drmDevices"), QVariantList());
  out.insert(QStringLiteral("hasInaccessibleDrm"), false);
  out.insert(QStringLiteral("drmFixCommand"), QString());
#else
  Q_UNUSED(currentFFmpegPath);
  out.insert(QStringLiteral("supported"), false);
#endif
  return out;
}

bool LinuxFFmpegSetup::startPackageInstall() {
#if defined(Q_OS_LINUX)
  if (m_installing)
    return false;

  const DistroInfo distro = detectDistroAndPackageManager();
  QString program;
  QStringList args;
  if (!buildPkexecInstallCommand(distro.packageManager, program, args)) {
    setInstallStatus(QStringLiteral("error"));
    emit installFinished(false, QStringLiteral("Unsupported package manager"));
    return false;
  }
  if (program == QLatin1String("pkexec") && QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty()) {
    setInstallStatus(QStringLiteral("error"));
    emit installFinished(false, QStringLiteral("pkexec not found"));
    return false;
  }

  clearLog();
  m_cancelRequested = false;
  setInstalling(true);
  setInstallStatus(QStringLiteral("running"));
  appendLog(QStringLiteral("$ ") + program + QLatin1Char(' ') + args.join(QLatin1Char(' ')) + QLatin1Char('\n'));

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);

  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (!m_installProc)
      return;
    appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
  });

  connect(m_installProc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
          [this](int exitCode, QProcess::ExitStatus exitStatus) {
            if (m_installProc) {
              const QByteArray rest = m_installProc->readAllStandardOutput();
              if (!rest.isEmpty())
                appendLog(QString::fromUtf8(rest));
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            const bool ok = !m_cancelRequested && exitStatus == QProcess::NormalExit && exitCode == 0;
            setInstalling(false);
            if (m_cancelRequested) {
              setInstallStatus(QStringLiteral("cancelled"));
              emit installFinished(false, QStringLiteral("Cancelled"));
            } else if (ok) {
              setInstallStatus(QStringLiteral("done"));
              emit installFinished(true, QStringLiteral("OK"));
            } else {
              setInstallStatus(QStringLiteral("error"));
              emit installFinished(false, QStringLiteral("Exit code %1").arg(exitCode));
            }
          });

  connect(m_installProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
    if (err == QProcess::FailedToStart) {
      if (m_installProc) {
        m_installProc->deleteLater();
        m_installProc = nullptr;
      }
      setInstalling(false);
      setInstallStatus(QStringLiteral("error"));
      appendLog(QStringLiteral("Failed to launch installer process.\n"));
      emit installFinished(false, QStringLiteral("Failed to start"));
    }
  });

  m_installProc->start(program, args);
  return true;
#else
  return false;
#endif
}

bool LinuxFFmpegSetup::startBinaryInstall(bool useChinaMirror) {
#if defined(Q_OS_WIN)
  return startWindowsBinaryInstall(useChinaMirror);
#elif !defined(Q_OS_LINUX)
  Q_UNUSED(useChinaMirror);
  return false;
#else
  if (m_installing)
    return false;
  const QString rawArch = QSysInfo::currentCpuArchitecture().toLower();
  const bool isArm64 = rawArch.contains(QStringLiteral("arm64")) || rawArch.contains(QStringLiteral("aarch64"));
  const QString archPart = isArm64 ? QStringLiteral("linuxarm64") : QStringLiteral("linux64");
  const QString originUrl =
      QStringLiteral(
          "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-%1-gpl.tar.xz")
          .arg(archPart);
  const QString url = useChinaMirror ? (QStringLiteral("https://gh-proxy.com/") + originUrl) : originUrl;
  const QString targetDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("ffmpeg"));

  const QString script =
      QStringLiteral("set -e\n"
                     "mkdir -p '%1'\n"
                     "TMP_ARC=\"%1/ffmpeg.tar.xz\"\n"
                     "echo 'Downloading %2 ...'\n"
                     "if command -v curl >/dev/null 2>&1; then curl -fL --progress-bar '%2' -o \"$TMP_ARC\"; "
                     "else wget -O \"$TMP_ARC\" '%2'; fi\n"
                     "echo 'Extracting ffmpeg & ffprobe to %1 ...'\n"
                     "tar -xJf \"$TMP_ARC\" -C '%1' --strip-components=2 --wildcards '*/bin/ffmpeg' '*/bin/ffprobe'\n"
                     "rm -f \"$TMP_ARC\"\n"
                     "chmod +x '%1/ffmpeg' '%1/ffprobe'\n"
                     "echo 'Done.'\n")
          .arg(targetDir, url);

  clearLog();
  m_cancelRequested = false;
  setInstalling(true);
  setInstallStatus(QStringLiteral("running"));
  appendLog(QStringLiteral("$ Portable FFmpeg binary (%1%2) -> %3\n")
                .arg(isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64"),
                     useChinaMirror ? QStringLiteral(", CN mirror") : QString(), targetDir));

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (m_installProc)
      appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int exitCode, QProcess::ExitStatus exitStatus) {
            if (m_installProc) {
              appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            setInstalling(false);
            if (m_cancelRequested) {
              setInstallStatus(QStringLiteral("cancelled"));
              emit installFinished(false, QStringLiteral("已取消安装"));
            } else if (exitStatus == QProcess::NormalExit && exitCode == 0) {
              setInstallStatus(QStringLiteral("success"));
              emit installFinished(true, QStringLiteral("便携 FFmpeg 解压安装完成"));
            } else {
              setInstallStatus(QStringLiteral("failed"));
              emit installFinished(false, QStringLiteral("便携包下载或解压失败"));
            }
          });
  m_installProc->start(QStringLiteral("/bin/sh"), QStringList() << QStringLiteral("-c") << script);
  return true;
#endif
}

// Windows path: download the BtbN static GPL zip, unpack it with the bundled
// bsdtar (tar.exe) or PowerShell, then install ffmpeg.exe/ffprobe.exe into a
// bundled-first folder when possible and otherwise into the per-user data dir
// (pointing `ffmpeg-path` at it).  Linux keeps its existing sh/tar.xz script.
bool LinuxFFmpegSetup::startWindowsBinaryInstall(bool useChinaMirror) {
#if !defined(Q_OS_WIN)
  Q_UNUSED(useChinaMirror);
  return false;
#else
  if (m_installing)
    return false;

  const QString cpuArch = QSysInfo::currentCpuArchitecture();
  const QString archPart = binaryArchPart(cpuArch, true);
  const QString url = binaryDownloadUrl(cpuArch, true, useChinaMirror);

  // Prefer <app-dir>/ffmpeg so the portable/bundled-first lookup finds it with
  // no setting change; otherwise install next to the user config data.
  const QString appDir = QCoreApplication::applicationDirPath();
  bool appDirWritable = QFileInfo(appDir).isWritable();
  if (appDirWritable) {
    const QString portableCandidate = QDir(appDir).filePath(QStringLiteral("ffmpeg"));
    if (QFileInfo::exists(portableCandidate) && !QFileInfo(portableCandidate).isWritable())
      appDirWritable = false;
  }
  QString targetDir = chooseInstallDir(appDir, AppPaths::dataDirectory(), appDirWritable);
  if (!QDir().mkpath(targetDir)) {
    // Read-only install location (e.g. Program Files without elevation):
    // fall back to the per-user data directory and record that in settings.
    targetDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("ffmpeg"));
    if (!QDir().mkpath(targetDir)) {
      setInstallStatus(QStringLiteral("failed"));
      emit installFinished(false, QStringLiteral("无法创建 FFmpeg 安装目录"));
      return false;
    }
  }
  const bool portableTarget = isPortableTarget(targetDir, appDir);

  m_installTargetDir = targetDir;
  m_installPortableTarget = portableTarget;
  m_installTempDir =
      QDir::temp().filePath(QStringLiteral("ffchan_ffmpeg_install_%1").arg(QCoreApplication::applicationPid()));
  QDir(m_installTempDir).removeRecursively();
  if (!QDir().mkpath(m_installTempDir)) {
    m_installTempDir.clear();
    setInstallStatus(QStringLiteral("failed"));
    emit installFinished(false, QStringLiteral("无法创建 FFmpeg 临时下载目录"));
    return false;
  }
  const QString tempZip = QDir(m_installTempDir).filePath(QStringLiteral("ffmpeg.zip"));
  const QString tempExtract = QDir(m_installTempDir).filePath(QStringLiteral("extract"));
  const QString script = windowsInstallScript(url, targetDir, tempZip, tempExtract);

  clearLog();
  m_cancelRequested = false;
  setInstalling(true);
  setInstallStatus(QStringLiteral("running"));
  appendLog(QStringLiteral("$ Portable FFmpeg binary (%1%2) -> %3\n")
                .arg(archPart, useChinaMirror ? QStringLiteral(", CN mirror") : QString(), targetDir));

  const QString powerShell = QStandardPaths::findExecutable(QStringLiteral("powershell"));
  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (m_installProc)
      appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
  });
  // PowerShell reads the whole script from stdin ("-Command -"), which avoids
  // every cmd/PowerShell quoting trap around spaces, quotes and CJK paths.
  connect(m_installProc, &QProcess::started, this, [this, script]() {
    if (!m_installProc)
      return;
    m_installProc->write(script.toUtf8());
    m_installProc->closeWriteChannel();
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int exitCode, QProcess::ExitStatus exitStatus) {
            if (m_installProc) {
              appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            removeInstallTempDir();
            setInstalling(false);
            if (m_cancelRequested) {
              setInstallStatus(QStringLiteral("cancelled"));
              emit installFinished(false, QStringLiteral("已取消安装"));
              return;
            }
            if (exitStatus != QProcess::NormalExit || exitCode != 0) {
              setInstallStatus(QStringLiteral("failed"));
              emit installFinished(false, QStringLiteral("便携包下载或解压失败"));
              return;
            }

            // Post-install check: a truncated download/extract must never be
            // reported as a successful install.
            const QString ffmpegExe = installedFfmpegPath(m_installTargetDir, true);
            const QString ffprobeExe = QDir(m_installTargetDir).filePath(QStringLiteral("ffprobe.exe"));
            const bool filesPresent = QFileInfo::exists(ffmpegExe) && QFileInfo::exists(ffprobeExe);
            bool versionOk = false;
            if (filesPresent) {
              QProcess verify;
              verify.start(ffmpegExe, QStringList() << QStringLiteral("-version"));
              versionOk = verify.waitForFinished(10000) && verify.exitCode() == 0;
              if (versionOk) {
                const QString firstLine =
                    QString::fromUtf8(verify.readAllStandardOutput()).section(QLatin1Char('\n'), 0, 0).trimmed();
                if (!firstLine.isEmpty())
                  appendLog(firstLine + QLatin1Char('\n'));
              }
            }
            if (!filesPresent || !versionOk) {
              setInstallStatus(QStringLiteral("failed"));
              emit installFinished(false, QStringLiteral("便携 FFmpeg 校验失败（ffmpeg.exe -version 未通过）"));
              return;
            }
            if (!m_installPortableTarget) {
              // Not the portable app-dir folder: point the app at this copy and
              // stop preferring a bundled ffmpeg that is not there.
              setSetting(QStringLiteral("ffmpeg-path"), ffmpegExe);
              setSetting(QStringLiteral("ffmpeg/use-bundled"), QStringLiteral("false"));
            }
            setInstallStatus(QStringLiteral("success"));
            emit installFinished(true, QStringLiteral("便携 FFmpeg 解压安装完成"));
          });
  connect(m_installProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
    if (err != QProcess::FailedToStart)
      return;
    if (m_installProc) {
      m_installProc->deleteLater();
      m_installProc = nullptr;
    }
    removeInstallTempDir();
    setInstalling(false);
    setInstallStatus(QStringLiteral("failed"));
    appendLog(QStringLiteral("Failed to launch PowerShell.\n"));
    emit installFinished(false, QStringLiteral("Failed to start PowerShell"));
  });

  m_installProc->start(powerShell.isEmpty() ? QStringLiteral("powershell.exe") : powerShell, windowsPowerShellArgs());
  return true;
#endif
}

void LinuxFFmpegSetup::cancelInstall() {
  if (!m_installProc) {
    removeInstallTempDir();
    return;
  }
  m_cancelRequested = true;
  if (m_installProc->state() != QProcess::NotRunning) {
    m_installProc->terminate();
    if (!m_installProc->waitForFinished(1200)) {
      m_installProc->kill();
      m_installProc->waitForFinished(400);
    }
  }
}

bool LinuxFFmpegSetup::openInstallInTerminal() {
#if defined(Q_OS_LINUX)
  const DistroInfo distro = detectDistroAndPackageManager();
  if (distro.installCommand.isEmpty())
    return false;
  const QString term = detectTerminalEmulator();
  if (term.isEmpty())
    return false;

  const QString shellCmd = distro.installCommand + QStringLiteral("; echo ''; read -rp 'Press Enter to close...' _");

  QStringList args;
  if (term == QLatin1String("gnome-terminal")) {
    args = {QStringLiteral("--"), QStringLiteral("bash"), QStringLiteral("-c"), shellCmd};
  } else if (term == QLatin1String("xfce4-terminal") || term == QLatin1String("mate-terminal") ||
             term == QLatin1String("lxterminal")) {
    args = {QStringLiteral("-e"), QStringLiteral("bash -c \"%1\"").arg(QString(shellCmd).replace('"', "\\\""))};
  } else if (term == QLatin1String("wezterm")) {
    args = {QStringLiteral("start"), QStringLiteral("--"), QStringLiteral("bash"), QStringLiteral("-c"), shellCmd};
  } else {
    // konsole, kitty, alacritty, foot, xterm
    args = {QStringLiteral("-e"), QStringLiteral("bash"), QStringLiteral("-c"), shellCmd};
  }
  return QProcess::startDetached(term, args);
#else
  return false;
#endif
}

void LinuxFFmpegSetup::copyToClipboard(const QString &text) const {
  if (QClipboard *cb = QGuiApplication::clipboard()) {
    cb->setText(text);
  }
}

void LinuxFFmpegSetup::clearLog() {
  if (!m_installLog.isEmpty()) {
    m_installLog.clear();
    emit installLogChanged();
  }
  if (!m_installing && m_installStatus != QLatin1String("idle")) {
    setInstallStatus(QStringLiteral("idle"));
  }
}

void LinuxFFmpegSetup::setInstalling(bool installing) {
  if (m_installing == installing)
    return;
  m_installing = installing;
  emit installingChanged();
}

void LinuxFFmpegSetup::setInstallStatus(const QString &status) {
  if (m_installStatus == status)
    return;
  m_installStatus = status;
  emit installStatusChanged();
}

void LinuxFFmpegSetup::appendLog(const QString &chunk) {
  if (chunk.isEmpty())
    return;
  m_installLog.append(chunk);
  if (m_installLog.size() > 32768) {
    m_installLog = m_installLog.right(32768);
  }
  emit installLogChanged();
}

} // namespace FFChan
