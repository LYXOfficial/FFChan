// Install control and install state machine of LinuxFFmpegSetup: system
// package install, cancel, terminal launch, clipboard and log/status setters.
//
// Split out of services/LinuxFFmpegSetup.cpp (behaviour unchanged); see
// .agents/refactor/plan-core.md §5.2.  Function bodies were moved verbatim;
// only the translation unit (and, where noted, the namespace of a helper that
// is shared through services/linuxsetup/SetupInternal.h) changed.

#include "services/LinuxFFmpegSetup.h"
#include "services/linuxsetup/SetupInternal.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

namespace FFChan {

using namespace setupdetail;

void LinuxFFmpegSetup::removeInstallTempDir() {
  if (m_installTempDir.isEmpty())
    return;
  QDir(m_installTempDir).removeRecursively();
  m_installTempDir.clear();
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
  appendLog(QStringLiteral("# track: system\n"));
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

void LinuxFFmpegSetup::cancelInstall() { stopInstallProcess(false); }

void LinuxFFmpegSetup::stopInstallProcess(bool wait) {
  m_cancelRequested = true;
  if (!m_installProc) {
    removeInstallTempDir();
    if (m_installing && !wait) {
      setInstalling(false);
      setInstallStatus(QStringLiteral("cancelled"));
      flushLog();
      emit installFinished(false, QStringLiteral("已取消安装"));
    }
    return;
  }
  if (m_installProc->state() != QProcess::NotRunning) {
    m_installProc->terminate();
    if (wait) {
      if (!m_installProc->waitForFinished(1200)) {
        m_installProc->kill();
        m_installProc->waitForFinished(400);
      }
    } else {
      const QPointer<QProcess> proc(m_installProc);
      QTimer::singleShot(1200, this, [proc]() {
        if (proc && proc->state() != QProcess::NotRunning)
          proc->kill();
      });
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
  if (m_logEmitTimer)
    m_logEmitTimer->stop();
  m_logDirty = false;
  if (!m_installLog.isEmpty()) {
    m_installLog.clear();
    emit installLogChanged();
  }
  if (!m_installing && m_installStatus != QLatin1String("idle")) {
    setInstallStatus(QStringLiteral("idle"));
  }
}

void LinuxFFmpegSetup::flushLog() {
  if (m_logEmitTimer)
    m_logEmitTimer->stop();
  if (m_logDirty) {
    m_logDirty = false;
    emit installLogChanged();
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
  m_logDirty = true;
  if (m_logEmitTimer) {
    if (!m_logEmitTimer->isActive())
      m_logEmitTimer->start();
  } else {
    m_logDirty = false;
    emit installLogChanged();
  }
}

} // namespace FFChan
