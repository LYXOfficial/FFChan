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
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThreadPool>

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

namespace {

#if defined(Q_OS_WIN)
QString findWingetExecutableSlow() {
  QString exe = QStandardPaths::findExecutable(QStringLiteral("winget"));
  if (!exe.isEmpty())
    return exe;
  QString localApp = qEnvironmentVariable("LOCALAPPDATA").trimmed();
  if (localApp.isEmpty())
    localApp = QDir::homePath() + QStringLiteral("/AppData/Local");
  const QString aliasExe = QDir(localApp).filePath(QStringLiteral("Microsoft/WindowsApps/winget.exe"));
  if (QFileInfo::exists(aliasExe))
    return aliasExe;
  QProcess lookup;
  lookup.start(LinuxFFmpegSetup::wingetExecutableLookupProgram(),
               LinuxFFmpegSetup::wingetExecutableLookupArgs(QStringLiteral("winget")));
  if (lookup.waitForFinished(4000)) {
    const QString out = QString::fromLocal8Bit(lookup.readAllStandardOutput());
    const QString hit = LinuxFFmpegSetup::parseWhereExecutable(out, QStringLiteral("winget.exe"));
    if (!hit.isEmpty() && QFileInfo::exists(hit))
      return hit;
    if (LinuxFFmpegSetup::parseWingetAvailability(out))
      return QStringLiteral("winget");
  }
  return {};
}

QString locateWingetFfmpegInSystem() {
  auto existing = [](const QString &candidate) -> QString {
    if (candidate.trimmed().isEmpty())
      return {};
    const QFileInfo fi(candidate.trimmed());
    if (!fi.exists() || !fi.isFile())
      return {};
    return fi.absoluteFilePath();
  };

  // 1) Fixed winget locations first: fast and unaffected by stale process PATH.
  const QStringList roots = LinuxFFmpegSetup::wingetFfmpegSearchRoots(qEnvironmentVariable("LOCALAPPDATA"));
  if (const QString hit = existing(QDir(roots.first()).filePath(QStringLiteral("ffmpeg.exe"))); !hit.isEmpty())
    return hit;
  if (!roots.at(1).isEmpty() && QFileInfo::exists(roots.at(1))) {
    const QDir pkgRoot(roots.at(1));
    auto scanDirs = [&](const QStringList &dirs) -> QString {
      QString fallback;
      for (const QString &dirPath : dirs) {
        QDirIterator it(dirPath, {QStringLiteral("ffmpeg.exe")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
          const QString hit = existing(it.next());
          if (hit.isEmpty())
            continue;
          if (QFileInfo(hit).absolutePath().endsWith(QStringLiteral("/bin"), Qt::CaseInsensitive))
            return hit;
          if (fallback.isEmpty())
            fallback = hit;
        }
      }
      return fallback;
    };
    const QStringList ffPkgNames =
        pkgRoot.entryList(QStringList{QStringLiteral("*ffmpeg*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    QStringList ffPkgPaths;
    for (const QString &name : ffPkgNames)
      ffPkgPaths << pkgRoot.filePath(name);
    if (const QString hit = scanDirs(ffPkgPaths); !hit.isEmpty())
      return hit;
    if (const QString hit = scanDirs({roots.at(1)}); !hit.isEmpty())
      return hit;
  }

  // 2) Process PATH (winget's Links shim is normally on it).
  if (const QString hit = existing(QStandardPaths::findExecutable(QStringLiteral("ffmpeg"))); !hit.isEmpty())
    return hit;

  // 3) `where ffmpeg` fallback (runs only on worker thread).
  QProcess where;
  where.start(LinuxFFmpegSetup::wingetExecutableLookupProgram(),
              LinuxFFmpegSetup::wingetExecutableLookupArgs(QStringLiteral("ffmpeg")));
  if (where.waitForFinished(5000)) {
    const QString hit = existing(LinuxFFmpegSetup::parseWhereExecutable(
        QString::fromLocal8Bit(where.readAllStandardOutput()), QStringLiteral("ffmpeg.exe")));
    if (!hit.isEmpty())
      return hit;
  }
  return {};
}

QString sanitizeWingetOutput(const QByteArray &raw) {
  QString text = QString::fromUtf8(raw);
  // winget draws animated spinner / progress bars using bare '\r'; keep the
  // last segment of each overwritten frame so the log stays readable and never
  // thrashes the QML TextArea layout.
  text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  if (text.contains(QLatin1Char('\r'))) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    QStringList cleaned;
    cleaned.reserve(lines.size());
    for (const QString &line : lines) {
      const int lastCr = line.lastIndexOf(QLatin1Char('\r'));
      cleaned << (lastCr >= 0 ? line.mid(lastCr + 1) : line);
    }
    text = cleaned.join(QLatin1Char('\n'));
  }
  return text;
}
#endif

} // namespace

bool LinuxFFmpegSetup::wingetAvailable() const {
#if !defined(Q_OS_WIN)
  return false;
#else
  if (m_wingetProbed)
    return m_wingetAvailable;
  // Never block the GUI thread with `where.exe` here; probe fast PATH/alias
  // synchronously and let probeWingetAsync() complete the full lookup.
  QString exe = QStandardPaths::findExecutable(QStringLiteral("winget"));
  if (exe.isEmpty()) {
    QString localApp = qEnvironmentVariable("LOCALAPPDATA").trimmed();
    if (localApp.isEmpty())
      localApp = QDir::homePath() + QStringLiteral("/AppData/Local");
    const QString aliasExe = QDir(localApp).filePath(QStringLiteral("Microsoft/WindowsApps/winget.exe"));
    if (QFileInfo::exists(aliasExe))
      exe = aliasExe;
  }
  if (!exe.isEmpty()) {
    m_wingetExePath = exe;
    m_wingetAvailable = true;
    m_wingetProbed = true;
    return true;
  }
  return false;
#endif
}

void LinuxFFmpegSetup::probeWingetAsync() {
#if !defined(Q_OS_WIN)
  if (!m_wingetProbed) {
    m_wingetProbed = true;
    m_wingetAvailable = false;
    emit wingetProbeChanged();
  }
#else
  if (m_wingetProbed || m_wingetProbeRunning)
    return;
  m_wingetProbeRunning = true;
  const QPointer<LinuxFFmpegSetup> self(this);
  QThreadPool::globalInstance()->start([self]() {
    const QString exe = findWingetExecutableSlow();
    if (!self)
      return;
    QMetaObject::invokeMethod(
        self,
        [self, exe]() {
          if (!self)
            return;
          self->m_wingetProbeRunning = false;
          self->m_wingetProbed = true;
          self->m_wingetExePath = exe;
          self->m_wingetAvailable = !exe.isEmpty();
          emit self->wingetProbeChanged();
        },
        Qt::QueuedConnection);
  });
#endif
}

QString LinuxFFmpegSetup::locateWingetFfmpeg() const {
#if !defined(Q_OS_WIN)
  return {};
#else
  return locateWingetFfmpegInSystem();
#endif
}

bool LinuxFFmpegSetup::startWingetInstall() {
#if !defined(Q_OS_WIN)
  return false;
#else
  if (m_installing)
    return false;
  if (!m_wingetExePath.isEmpty() || wingetAvailable())
    return startWingetInstallForPackage(QStringLiteral("Gyan.FFmpeg"), false);

  clearLog();
  m_cancelRequested = false;
  m_installSource = QStringLiteral("winget");
  setInstalling(true);
  setInstallStatus(QStringLiteral("running"));
  appendLog(QStringLiteral("# track: winget\n"));
  appendLog(QStringLiteral("# locating winget ...\n"));

  const QPointer<LinuxFFmpegSetup> self(this);
  QThreadPool::globalInstance()->start([self]() {
    const QString exe = findWingetExecutableSlow();
    if (!self)
      return;
    QMetaObject::invokeMethod(
        self,
        [self, exe]() {
          if (!self)
            return;
          self->m_wingetProbed = true;
          self->m_wingetExePath = exe;
          self->m_wingetAvailable = !exe.isEmpty();
          emit self->wingetProbeChanged();
          if (self->m_cancelRequested) {
            self->setInstalling(false);
            self->setInstallStatus(QStringLiteral("cancelled"));
            self->flushLog();
            emit self->installFinished(false, QStringLiteral("已取消安装"));
            return;
          }
          if (exe.isEmpty()) {
            self->setInstalling(false);
            self->appendLog(QStringLiteral("未找到 winget（App Installer）。\n"));
            self->setInstallStatus(QStringLiteral("failed"));
            self->flushLog();
            emit self->installFinished(false, QStringLiteral("未找到 winget（App Installer）"));
            return;
          }
          self->setInstalling(false);
          self->startWingetInstallForPackage(QStringLiteral("Gyan.FFmpeg"), false);
        },
        Qt::QueuedConnection);
  });
  return true;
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

  QString winget = m_wingetExePath;
  if (winget.isEmpty()) {
    winget = QStandardPaths::findExecutable(QStringLiteral("winget"));
    if (winget.isEmpty()) {
      QString localApp = qEnvironmentVariable("LOCALAPPDATA").trimmed();
      if (localApp.isEmpty())
        localApp = QDir::homePath() + QStringLiteral("/AppData/Local");
      const QString aliasExe = QDir(localApp).filePath(QStringLiteral("Microsoft/WindowsApps/winget.exe"));
      if (QFileInfo::exists(aliasExe))
        winget = aliasExe;
    }
  }
  if (winget.isEmpty()) {
    setInstallStatus(QStringLiteral("failed"));
    appendLog(QStringLiteral("未找到 winget（App Installer）。\n"));
    flushLog();
    emit installFinished(false, QStringLiteral("未找到 winget（App Installer）"));
    return false;
  }
  m_wingetExePath = winget;

  if (!retried)
    clearLog();
  m_cancelRequested = false;
  m_installSource = QStringLiteral("winget");
  setInstalling(true);
  setInstallStatus(QStringLiteral("running"));
  if (!retried)
    appendLog(QStringLiteral("# track: winget\n"));
  appendLog(QStringLiteral("$ winget %1\n").arg(wingetInstallArgs(packageId).join(QLatin1Char(' '))));
  flushLog();

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (m_installProc)
      appendLog(sanitizeWingetOutput(m_installProc->readAllStandardOutput()));
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, packageId, retried](int exitCode, QProcess::ExitStatus exitStatus) {
            if (m_installProc) {
              appendLog(sanitizeWingetOutput(m_installProc->readAllStandardOutput()));
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            if (m_cancelRequested) {
              setInstalling(false);
              setInstallStatus(QStringLiteral("cancelled"));
              flushLog();
              emit installFinished(false, QStringLiteral("已取消安装"));
              return;
            }
            const bool ok = exitStatus == QProcess::NormalExit && exitCode == 0;
            if (!ok) {
              setInstalling(false);
              // Winget's Gyan.FFmpeg id is the common one; some sources only
              // ship BtbN.FFmpeg.  Retry once when the id was not found.
              if (!retried && packageId == QLatin1String("Gyan.FFmpeg") && wingetPackageMissing(m_installLog)) {
                appendLog(QStringLiteral("# Gyan.FFmpeg 未找到，改用 BtbN.FFmpeg 重试\n"));
                startWingetInstallForPackage(QStringLiteral("BtbN.FFmpeg"), true);
                return;
              }
              setInstallStatus(QStringLiteral("failed"));
              flushLog();
              emit installFinished(false, QStringLiteral("winget 安装失败"));
              return;
            }

            appendLog(QStringLiteral("# locating & verifying installed ffmpeg.exe ...\n"));
            flushLog();
            const QString appDir = QCoreApplication::applicationDirPath();
            const QPointer<LinuxFFmpegSetup> self(this);
            QThreadPool::globalInstance()->start([self, appDir]() {
              const QString ffmpegExe = locateWingetFfmpegInSystem();
              const QString version = probeBinaryVersion(ffmpegExe, QStringLiteral("ffmpeg"));
              if (!self)
                return;
              QMetaObject::invokeMethod(
                  self,
                  [self, appDir, ffmpegExe, version]() {
                    if (!self || !self->m_installing || self->m_cancelRequested)
                      return;
                    self->setInstalling(false);
                    if (ffmpegExe.isEmpty() || version.isEmpty()) {
                      self->setInstallStatus(QStringLiteral("failed"));
                      self->appendLog(QStringLiteral("winget 安装完成，但未找到可用的 ffmpeg.exe。\n"));
                      self->flushLog();
                      emit self->installFinished(false, QStringLiteral("winget 安装完成，但未找到可用的 ffmpeg"));
                      return;
                    }
                    self->appendLog(QStringLiteral("# ffmpeg: %1\n%2\n").arg(ffmpegExe, version));
                    self->flushLog();
                    if (!isPathUnderDirectory(ffmpegExe, appDir)) {
                      // Built-in/bundled lookup must not shadow the package-manager
                      // copy: persist the resolved binary and stop preferring app-dir.
                      setSetting(QStringLiteral("ffmpeg-path"), ffmpegExe);
                      setSetting(QStringLiteral("ffmpeg/user-choice"), QStringLiteral("true"));
                    }
                    self->setInstallStatus(QStringLiteral("success"));
                    emit self->installFinished(true, QStringLiteral("winget FFmpeg 安装完成"));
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
    setInstalling(false);
    setInstallStatus(QStringLiteral("failed"));
    appendLog(QStringLiteral("Failed to launch winget.\n"));
    flushLog();
    emit installFinished(false, QStringLiteral("Failed to start winget"));
  });

  m_installProc->start(winget, wingetInstallArgs(packageId));
  return true;
#endif
}

} // namespace FFChan
