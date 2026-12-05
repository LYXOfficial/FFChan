// winget package-manager track of LinuxFFmpegSetup: pure command/response
// helpers plus wingetAvailable()/locateWingetFfmpeg()/install entry points.
//
// Split out of services/LinuxFFmpegSetup.cpp (behaviour unchanged); see
// .agents/refactor/plan-core.md §5.2.  Function bodies were moved verbatim;
// only the translation unit (and, where noted, the namespace of a helper that
// is shared through services/linuxsetup/SetupInternal.h) changed.

#include "services/LinuxFFmpegSetup.h"
#include "services/linuxsetup/SetupInternal.h"

#include "app/Settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace FFChan {

using setupdetail::probeBinaryVersion;

QStringList LinuxFFmpegSetup::wingetInstallArgs(const QString &packageId) {
  return {QStringLiteral("install"),
          QStringLiteral("--id"),
          packageId,
          QStringLiteral("-e"),
          QStringLiteral("--accept-source-agreements"),
          QStringLiteral("--accept-package-agreements"),
          QStringLiteral("--disable-interactivity")};
}

QString LinuxFFmpegSetup::wingetExecutableLookupProgram() { return QStringLiteral("where"); }

QStringList LinuxFFmpegSetup::wingetExecutableLookupArgs(const QString &executableName) { return {executableName}; }

bool LinuxFFmpegSetup::parseWingetAvailability(const QString &lookupOutput) {
  const QStringList lines = lookupOutput.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts);
  for (const QString &raw : lines) {
    const QString line = raw.trimmed();
    if (line.isEmpty())
      continue;
    if (line.startsWith(QLatin1String("INFO:"), Qt::CaseInsensitive))
      continue;
    if (line.contains(QLatin1String("winget"), Qt::CaseInsensitive))
      return true;
  }
  return false;
}

bool LinuxFFmpegSetup::wingetPackageMissing(const QString &wingetOutput) {
  static const QStringList needles{
      QStringLiteral("No package found"), QStringLiteral("No applications found"),
      QStringLiteral("0x8A150014"),       QStringLiteral("找不到"),
      QStringLiteral("未找到"),           QStringLiteral("没有找到"),
  };
  for (const QString &needle : needles) {
    if (wingetOutput.contains(needle, Qt::CaseInsensitive))
      return true;
  }
  return false;
}

QString LinuxFFmpegSetup::parseWhereExecutable(const QString &lookupOutput, const QString &executableName) {
  if (executableName.trimmed().isEmpty())
    return {};
  const QStringList lines = lookupOutput.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts);
  for (const QString &raw : lines) {
    const QString line = raw.trimmed();
    if (line.isEmpty())
      continue;
    if (line.startsWith(QLatin1String("INFO:"), Qt::CaseInsensitive))
      continue;
    if (line.endsWith(executableName, Qt::CaseInsensitive))
      return line;
  }
  return {};
}

QStringList LinuxFFmpegSetup::wingetFfmpegSearchRoots(const QString &localAppData) {
  const QString base =
      localAppData.trimmed().isEmpty() ? QDir::homePath() + QStringLiteral("/AppData/Local") : localAppData.trimmed();
  const QDir dir(base);
  return {dir.filePath(QStringLiteral("Microsoft/WinGet/Links")),
          dir.filePath(QStringLiteral("Microsoft/WinGet/Packages"))};
}

bool LinuxFFmpegSetup::isPathUnderDirectory(const QString &path, const QString &directory) {
  if (path.trimmed().isEmpty() || directory.trimmed().isEmpty())
    return false;
  const QString dir = QDir::cleanPath(QFileInfo(directory).absoluteFilePath());
  const QString candidate = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#if defined(Q_OS_WIN)
  constexpr Qt::CaseSensitivity kCase = Qt::CaseInsensitive;
#else
  constexpr Qt::CaseSensitivity kCase = Qt::CaseSensitive;
#endif
  if (candidate.compare(dir, kCase) == 0)
    return true;
  return candidate.startsWith(dir + QLatin1Char('/'), kCase);
}

// --- winget package-manager track (Windows) --------------------------------

bool LinuxFFmpegSetup::wingetAvailable() const {
#if !defined(Q_OS_WIN)
  return false;
#else
  if (m_wingetProbed)
    return m_wingetAvailable;
  m_wingetProbed = true;
  // App Installer registers winget.exe on the user PATH; fall back to `where`
  // for shells whose PATH the running process has not picked up yet.
  m_wingetAvailable = !QStandardPaths::findExecutable(QStringLiteral("winget")).isEmpty();
  if (!m_wingetAvailable) {
    QProcess lookup;
    lookup.start(wingetExecutableLookupProgram(), wingetExecutableLookupArgs(QStringLiteral("winget")));
    if (lookup.waitForFinished(4000)) {
      m_wingetAvailable = parseWingetAvailability(QString::fromLocal8Bit(lookup.readAllStandardOutput()));
    }
  }
  return m_wingetAvailable;
#endif
}

QString LinuxFFmpegSetup::locateWingetFfmpeg() const {
#if !defined(Q_OS_WIN)
  return {};
#else
  auto existing = [](const QString &candidate) -> QString {
    if (candidate.trimmed().isEmpty())
      return {};
    const QFileInfo fi(candidate.trimmed());
    if (!fi.exists() || !fi.isFile())
      return {};
    return fi.absoluteFilePath();
  };

  // 1) `where ffmpeg` in the environment winget just updated.
  QProcess where;
  where.start(wingetExecutableLookupProgram(), wingetExecutableLookupArgs(QStringLiteral("ffmpeg")));
  if (where.waitForFinished(5000)) {
    const QString hit = existing(
        parseWhereExecutable(QString::fromLocal8Bit(where.readAllStandardOutput()), QStringLiteral("ffmpeg.exe")));
    if (!hit.isEmpty())
      return hit;
  }

  // 2) Process PATH (winget's Links shim is normally on it).
  if (const QString hit = existing(QStandardPaths::findExecutable(QStringLiteral("ffmpeg"))); !hit.isEmpty())
    return hit;

  // 3) Fixed winget locations: this process' PATH may predate the install.
  const QStringList roots = wingetFfmpegSearchRoots(qEnvironmentVariable("LOCALAPPDATA"));
  if (const QString hit = existing(QDir(roots.first()).filePath(QStringLiteral("ffmpeg.exe"))); !hit.isEmpty())
    return hit;
  if (!roots.at(1).isEmpty() && QFileInfo::exists(roots.at(1))) {
    QString fallback;
    QDirIterator it(roots.at(1), {QStringLiteral("ffmpeg.exe")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
      const QString hit = existing(it.next());
      if (hit.isEmpty())
        continue;
      // Prefer the real payload (<pkg>/.../bin/ffmpeg.exe) over helper copies.
      if (QFileInfo(hit).absolutePath().endsWith(QStringLiteral("/bin"), Qt::CaseInsensitive))
        return hit;
      if (fallback.isEmpty())
        fallback = hit;
    }
    if (!fallback.isEmpty())
      return fallback;
  }
  return {};
#endif
}

bool LinuxFFmpegSetup::startWingetInstall() {
#if !defined(Q_OS_WIN)
  return false;
#else
  if (m_installing)
    return false;
  if (!wingetAvailable()) {
    clearLog();
    appendLog(QStringLiteral("# track: winget\n"));
    appendLog(QStringLiteral("未找到 winget（App Installer）。\n"));
    setInstallStatus(QStringLiteral("failed"));
    emit installFinished(false, QStringLiteral("未找到 winget（App Installer）"));
    return false;
  }
  return startWingetInstallForPackage(QStringLiteral("Gyan.FFmpeg"), false);
#endif
}

bool LinuxFFmpegSetup::startWingetInstallForPackage(const QString &packageId, bool retried) {
#if !defined(Q_OS_WIN)
  Q_UNUSED(packageId);
  Q_UNUSED(retried);
  return false;
#else
  if (m_installing)
    return false;

  QString winget = QStandardPaths::findExecutable(QStringLiteral("winget"));
  if (winget.isEmpty()) {
    QProcess lookup;
    lookup.start(wingetExecutableLookupProgram(), wingetExecutableLookupArgs(QStringLiteral("winget")));
    if (lookup.waitForFinished(4000)) {
      const QString hit =
          parseWhereExecutable(QString::fromLocal8Bit(lookup.readAllStandardOutput()), QStringLiteral("winget.exe"));
      if (QFileInfo::exists(hit))
        winget = hit;
    }
  }
  if (winget.isEmpty()) {
    setInstallStatus(QStringLiteral("failed"));
    appendLog(QStringLiteral("未找到 winget（App Installer）。\n"));
    emit installFinished(false, QStringLiteral("未找到 winget（App Installer）"));
    return false;
  }

  if (!retried)
    clearLog();
  m_cancelRequested = false;
  m_installSource = QStringLiteral("winget");
  setInstalling(true);
  setInstallStatus(QStringLiteral("running"));
  if (!retried)
    appendLog(QStringLiteral("# track: winget\n"));
  appendLog(QStringLiteral("$ winget %1\n").arg(wingetInstallArgs(packageId).join(QLatin1Char(' '))));

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (m_installProc)
      appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, packageId, retried](int exitCode, QProcess::ExitStatus exitStatus) {
            if (m_installProc) {
              appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            setInstalling(false);
            if (m_cancelRequested) {
              setInstallStatus(QStringLiteral("cancelled"));
              emit installFinished(false, QStringLiteral("已取消安装"));
              return;
            }
            const bool ok = exitStatus == QProcess::NormalExit && exitCode == 0;
            if (!ok) {
              // Winget's Gyan.FFmpeg id is the common one; some sources only
              // ship BtbN.FFmpeg.  Retry once when the id was not found.
              if (!retried && packageId == QLatin1String("Gyan.FFmpeg") && wingetPackageMissing(m_installLog)) {
                appendLog(QStringLiteral("# Gyan.FFmpeg 未找到，改用 BtbN.FFmpeg 重试\n"));
                startWingetInstallForPackage(QStringLiteral("BtbN.FFmpeg"), true);
                return;
              }
              setInstallStatus(QStringLiteral("failed"));
              emit installFinished(false, QStringLiteral("winget 安装失败"));
              return;
            }

            const QString ffmpegExe = locateWingetFfmpeg();
            const QString version = probeBinaryVersion(ffmpegExe, QStringLiteral("ffmpeg"));
            if (ffmpegExe.isEmpty() || version.isEmpty()) {
              setInstallStatus(QStringLiteral("failed"));
              appendLog(QStringLiteral("winget 安装完成，但未找到可用的 ffmpeg.exe。\n"));
              emit installFinished(false, QStringLiteral("winget 安装完成，但未找到可用的 ffmpeg"));
              return;
            }
            appendLog(QStringLiteral("# ffmpeg: %1\n%2\n").arg(ffmpegExe, version));
            if (!isPathUnderDirectory(ffmpegExe, QCoreApplication::applicationDirPath())) {
              // Built-in/bundled lookup must not shadow the package-manager
              // copy: persist the resolved binary and stop preferring app-dir.
              setSetting(QStringLiteral("ffmpeg-path"), ffmpegExe);
              setSetting(QStringLiteral("ffmpeg/use-bundled"), QStringLiteral("false"));
            }
            setInstallStatus(QStringLiteral("success"));
            emit installFinished(true, QStringLiteral("winget FFmpeg 安装完成"));
          });
  connect(m_installProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
    if (err != QProcess::FailedToStart)
      return;
    if (m_installProc) {
      m_installProc->deleteLater();
      m_installProc = nullptr;
    }
    setInstalling(false);
    setInstallStatus(QStringLiteral("failed"));
    appendLog(QStringLiteral("Failed to launch winget.\n"));
    emit installFinished(false, QStringLiteral("Failed to start winget"));
  });

  m_installProc->start(winget, wingetInstallArgs(packageId));
  return true;
#endif
}

} // namespace FFChan
