// Windows portable-binary install track (PowerShell + zip) of
// LinuxFFmpegSetup: install-dir decisions and the install script.
//
// Split out of services/LinuxFFmpegSetup.cpp (behaviour unchanged); see
// .agents/refactor/plan-core.md §5.2.  Function bodies were moved verbatim;
// only the translation unit (and, where noted, the namespace of a helper that
// is shared through services/linuxsetup/SetupInternal.h) changed.

#include "services/LinuxFFmpegSetup.h"
#include "services/linuxsetup/SetupInternal.h"

#include "app/Settings.h"
#include "core/AppPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QThreadPool>

namespace FFChan {

using setupdetail::normalizedSourceId;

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
  $urls = @($url)
  if ($url -match '^https://(gh-proxy\.org|ghfast\.top|ghproxy\.net|githubproxy\.cc|gh-proxy\.com)/(https://github\.com/.+)$') {
    $origin = $Matches[2]
    foreach ($prefix in @('https://gh-proxy.org/', 'https://ghfast.top/', 'https://ghproxy.net/', 'https://githubproxy.cc/')) {
      $candidate = $prefix + $origin
      if ($urls -notcontains $candidate) { $urls += $candidate }
    }
  }
  $hasCurl = [bool](Get-Command curl.exe -ErrorAction SilentlyContinue)
  $downloaded = $false
  foreach ($candidate in $urls) {
    Write-Output "Downloading $candidate ..."
    try {
      if ($hasCurl) {
        & curl.exe -fL --connect-timeout 15 --retry 1 --progress-bar -o $zip $candidate
        if ($LASTEXITCODE -eq 0) { $downloaded = $true; break }
      } else {
        Invoke-WebRequest -UseBasicParsing -TimeoutSec 20 -Uri $candidate -OutFile $zip
        $downloaded = $true
        break
      }
    } catch {
      Write-Output "Mirror failed: $($_.Exception.Message)"
    }
  }
  if (-not $downloaded) { throw "Download failed across all candidate mirrors ($($urls.Count))" }
  Write-Output "Extracting ffmpeg & ffprobe to $target ..."
  if (Get-Command tar.exe -ErrorAction SilentlyContinue) {
    & tar.exe -xf $zip -C $extract
    if ($LASTEXITCODE -ne 0) { throw "tar.exe failed with exit code $LASTEXITCODE" }
  } else {
    Expand-Archive -LiteralPath $zip -DestinationPath $extract -Force
  }
  # BtbN archives keep the binaries under ...\bin; Jellyfin's portable ZIP is
  # flat (ffmpeg.exe at the archive root), so fall back to any match.
  $src = Get-ChildItem -Path $extract -Recurse -Filter 'ffmpeg.exe' | Where-Object { $_.DirectoryName -like '*\bin' } | Select-Object -First 1
  if (-not $src) { $src = Get-ChildItem -Path $extract -Recurse -Filter 'ffmpeg.exe' | Select-Object -First 1 }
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

// Windows path: download the BtbN static GPL zip, unpack it with the bundled
// bsdtar (tar.exe) or PowerShell, then install ffmpeg.exe/ffprobe.exe into a
// bundled-first folder when possible and otherwise into the per-user data dir
// (pointing `ffmpeg-path` at it).  Linux keeps its existing sh/tar.xz script.
bool LinuxFFmpegSetup::startWindowsBinaryInstallFrom(const QString &source) {
#if !defined(Q_OS_WIN)
  Q_UNUSED(source);
  return false;
#else
  if (m_installing)
    return false;

  const QString cpuArch = QSysInfo::currentCpuArchitecture();
  const QString archPart = binaryArchPart(cpuArch, true);
  const QString requested = normalizedSourceId(source);
  // gyan only publishes an x64 Windows essentials build: arm64 falls back to
  // the official BtbN winarm64 archive (reported in the install log).
  const bool gyanFallback = requested == QLatin1String("gyan") && archPart.endsWith(QStringLiteral("arm64"));
  const QString urlSource = gyanFallback ? QStringLiteral("github") : requested;
  const QString url = binaryDownloadUrlForSource(urlSource, cpuArch, true);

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
  m_installSource = urlSource;
  setInstalling(true);
  setInstallStatus(QStringLiteral("running"));
  if (gyanFallback)
    appendLog(QStringLiteral("# gyan 暂无 arm64 构建，已回退到 github\n"));
  auto sourceNote = [](const QString &src) -> QString {
    if (src == QLatin1String("ghproxy"))
      return QStringLiteral(", CN mirror");
    if (src != QLatin1String("github"))
      return QStringLiteral(", ") + src;
    return {};
  };
  appendLog(QStringLiteral("# track: binary (%1)\n").arg(urlSource));
  appendLog(QStringLiteral("$ Portable FFmpeg binary (%1%2) -> %3\n").arg(archPart, sourceNote(urlSource), targetDir));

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
            if (m_cancelRequested) {
              setInstalling(false);
              setInstallStatus(QStringLiteral("cancelled"));
              flushLog();
              emit installFinished(false, QStringLiteral("已取消安装"));
              return;
            }
            if (exitStatus != QProcess::NormalExit || exitCode != 0) {
              setInstalling(false);
              setInstallStatus(QStringLiteral("failed"));
              flushLog();
              emit installFinished(false, QStringLiteral("便携包下载或解压失败"));
              return;
            }

            // Post-install check runs off the GUI thread so a cold AV scan of
            // ffmpeg.exe never freezes the dialog.
            const QString targetDir = m_installTargetDir;
            const bool portableTarget = m_installPortableTarget;
            const QString ffmpegExe = installedFfmpegPath(targetDir, true);
            const QString ffprobeExe = QDir(targetDir).filePath(QStringLiteral("ffprobe.exe"));
            const bool filesPresent = QFileInfo::exists(ffmpegExe) && QFileInfo::exists(ffprobeExe);
            if (!filesPresent) {
              setInstalling(false);
              setInstallStatus(QStringLiteral("failed"));
              flushLog();
              emit installFinished(false, QStringLiteral("便携 FFmpeg 校验失败（ffmpeg.exe -version 未通过）"));
              return;
            }
            const QPointer<LinuxFFmpegSetup> self(this);
            QThreadPool::globalInstance()->start([self, ffmpegExe, portableTarget]() {
              QProcess verify;
              verify.start(ffmpegExe, QStringList() << QStringLiteral("-version"));
              const bool versionOk = verify.waitForFinished(10000) && verify.exitCode() == 0;
              const QString firstLine =
                  versionOk ? QString::fromUtf8(verify.readAllStandardOutput()).section(QLatin1Char('\n'), 0, 0).trimmed()
                            : QString();
              if (!self)
                return;
              QMetaObject::invokeMethod(
                  self,
                  [self, ffmpegExe, portableTarget, versionOk, firstLine]() {
                    if (!self || !self->m_installing || self->m_cancelRequested)
                      return;
                    self->setInstalling(false);
                    if (!firstLine.isEmpty())
                      self->appendLog(firstLine + QLatin1Char('\n'));
                    self->flushLog();
                    if (!versionOk) {
                      self->setInstallStatus(QStringLiteral("failed"));
                      emit self->installFinished(false, QStringLiteral("便携 FFmpeg 校验失败（ffmpeg.exe -version 未通过）"));
                      return;
                    }
                    if (!portableTarget) {
                      // Not the portable app-dir folder: point the app at this copy and
                      // stop preferring a bundled ffmpeg that is not there.
                      setSetting(QStringLiteral("ffmpeg-path"), ffmpegExe);
                      setSetting(QStringLiteral("ffmpeg/user-choice"), QStringLiteral("true"));
                    }
                    self->setInstallStatus(QStringLiteral("success"));
                    emit self->installFinished(true, QStringLiteral("便携 FFmpeg 解压安装完成"));
                  },
                  Qt::QueuedConnection);
            });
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

} // namespace FFChan
