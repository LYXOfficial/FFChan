#include "services/FFmpegService.h"
#ifndef FFCHAN_MOBILE
#include "core/AppPaths.h"
#include "services/AudioPreviewEngine.h"
#include "app/Settings.h"
#endif
#include "services/ffmpeg/FfmpegUtils.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QThread>
#include <QtMath>

#include <utility>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dxgi.h>
#else
#include <cerrno>
#include <signal.h>
#endif

namespace FFChan {

using namespace ffmpeg;

FFmpegService::FFmpegService(QObject *parent) : QObject(parent) {
#ifndef FFCHAN_MOBILE
  m_audioEngine = new AudioPreviewEngine(this);
  connect(m_audioEngine, &AudioPreviewEngine::activeChanged, this, &FFmpegService::liveMixActiveChanged);
  // Without this forwarding the live-mix error signal is dangling and a
  // failed mix (bad filter, missing device) is completely silent in the UI.
  connect(m_audioEngine, &AudioPreviewEngine::errorOccurred, this, [this](const QString &message) {
    const QString reason = message.trimmed().isEmpty() ? QStringLiteral("live mix audio failed") : message.trimmed();
    appendLog(QStringLiteral("\n[live-mix] %1\n").arg(reason));
    emit liveMixError(reason);
  });
#endif
  cleanupStaleTempFiles();
}

FFmpegService::~FFmpegService() {
  if (m_process && m_process->state() != QProcess::NotRunning) {
    m_process->kill();
    m_process->waitForFinished(1000);
  }
  stopLiveMixAudio();
  cancelCompatProxy();
  cancelPreview();
  for (const QString &copy : std::as_const(m_burnSubtitleCopies)) {
    if (!copy.isEmpty())
      QFile::remove(copy);
  }
  m_burnSubtitleCopies.clear();
  cleanupTempFiles();
}

bool FFmpegService::liveMixActive() const {
#ifdef FFCHAN_MOBILE
  return false;
#else
  return m_audioEngine && m_audioEngine->active();
#endif
}

void FFmpegService::cleanupTempFiles() {
  QStringList remaining;
  for (const QString &p : m_tempFiles) {
    if (!p.isEmpty() && QFileInfo::exists(p)) {
      if (!QFile::remove(p)) {
        remaining << p;
      }
    }
  }
  m_tempFiles = remaining;
}

void FFmpegService::cleanupStaleTempFiles() {
  const QDir tempDir = QDir::temp();
  const QStringList filters = {
      QStringLiteral("ffchan_compat_*"),
      QStringLiteral("ffchan_poster_*"),
      QStringLiteral("ffchan_preview_*"),
      QStringLiteral("ffchan_sub_*"),
  };
  const QFileInfoList entries = tempDir.entryInfoList(filters, QDir::Files | QDir::NoSymLinks);
  if (entries.isEmpty())
    return;

  static const QRegularExpression pidRe(QStringLiteral("^ffchan_(?:compat|poster|preview|sub)_(\\d+)_\\d+\\..+$"));
  static const QRegularExpression legacyRe(QStringLiteral("^ffchan_(?:compat|poster|preview|sub)_\\d+\\..+$"));
  const qint64 selfPid = QCoreApplication::applicationPid();
  const QDateTime now = QDateTime::currentDateTimeUtc();

  for (const QFileInfo &fi : entries) {
    const QString name = fi.fileName();
    const QRegularExpressionMatch m = pidRe.match(name);
    if (m.hasMatch()) {
      bool ok = false;
      const qint64 pid = m.captured(1).toLongLong(&ok);
      if (ok && pid != selfPid && !isProcessAlive(pid)) {
        QFile::remove(fi.absoluteFilePath());
      }
    } else if (legacyRe.match(name).hasMatch()) {
      if (fi.lastModified().toUTC().secsTo(now) > 3600) {
        QFile::remove(fi.absoluteFilePath());
      }
    }
  }
}

void FFmpegService::startLiveMixAudio(const QVariantMap &opts, double startSec, double volume) {
#ifdef FFCHAN_MOBILE
  Q_UNUSED(opts);
  Q_UNUSED(startSec);
  Q_UNUSED(volume);
  return;
#else
  if (!m_audioEngine)
    return;
  const QString inputPath = opts.value("inputPath").toString();
  if (inputPath.isEmpty() || !QFileInfo::exists(inputPath)) {
    m_audioEngine->stop();
    return;
  }
  QVariantMap streamOpts = opts;
  // Streaming PCM preview skips reverseAudio (areverse must buffer entire track)
  streamOpts["reverseAudio"] = false;
  const double audioSpeed = resolvedSpeedFactor(opts.value("audioSpeed", 1.0));
  const QStringList afilters = buildAudioFilters(streamOpts, true);
  m_audioEngine->start(ffmpegPath(), inputPath, afilters, qMax(0.0, startSec), volume, audioSpeed);
#endif
}

void FFmpegService::stopLiveMixAudio() {
#ifndef FFCHAN_MOBILE
  if (m_audioEngine)
    m_audioEngine->stop();
#endif
}

void FFmpegService::setLiveMixVolume(double volume) {
#ifdef FFCHAN_MOBILE
  Q_UNUSED(volume);
#else
  if (m_audioEngine) {
    m_audioEngine->setVolume(volume);
  }
#endif
}

bool FFmpegService::startTask(const QStringList &arguments, double durationSeconds) {
  if (m_running || arguments.isEmpty())
    return false;

  if (m_process) {
    m_process->deleteLater();
    m_process = nullptr;
  }

  m_cancelRequested = false;
  m_durationSeconds = durationSeconds;
  m_stdoutBuffer.clear();
  clearLogs();
  setProgress(0.0);
  setStatus(QStringLiteral("running"));
  setRunning(true);

  m_process = new QProcess(this);
  connect(m_process, &QProcess::readyReadStandardOutput, this, &FFmpegService::onReadyReadStandardOutput);
  connect(m_process, &QProcess::readyReadStandardError, this, &FFmpegService::onReadyReadStandardError);
  connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          &FFmpegService::onProcessFinished);
  connect(m_process, &QProcess::errorOccurred, this, &FFmpegService::onProcessError);

  QStringList execArgs;
  execArgs << QStringLiteral("-progress") << QStringLiteral("pipe:1") << QStringLiteral("-nostats") << arguments;

  appendLog(QStringLiteral("> %1\n").arg(formatCommand(arguments)));
  m_process->start(ffmpegPath(), execArgs);
  return true;
}

void FFmpegService::cancelTask() {
  if (!m_running || !m_process)
    return;
  m_cancelRequested = true;
  m_process->terminate();
}

void FFmpegService::clearLogs() {
  if (!m_logs.isEmpty()) {
    m_logs.clear();
    emit logsChanged();
  }
}

void FFmpegService::onReadyReadStandardOutput() {
  if (!m_process)
    return;
  m_stdoutBuffer += QString::fromUtf8(m_process->readAllStandardOutput());
  int idx = -1;
  while ((idx = m_stdoutBuffer.indexOf('\n')) != -1) {
    const QString line = m_stdoutBuffer.left(idx).trimmed();
    m_stdoutBuffer.remove(0, idx + 1);
    if (!line.isEmpty())
      parseProgressLine(line);
  }
}

void FFmpegService::onReadyReadStandardError() {
  if (!m_process)
    return;
  const QString chunk = QString::fromUtf8(m_process->readAllStandardError());
  if (!chunk.isEmpty())
    appendLog(chunk);
}

void FFmpegService::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
  if (!m_running)
    return;
  setRunning(false);
  if (m_cancelRequested) {
    setStatus(QStringLiteral("cancelled"));
    emit taskFinished(false, m_status);
  } else if (exitStatus == QProcess::NormalExit && exitCode == 0) {
    setProgress(1.0);
    setStatus(QStringLiteral("completed"));
    emit taskFinished(true, m_status);
  } else {
    setStatus(QStringLiteral("failed"));
    emit taskFinished(false, m_status);
  }
}

void FFmpegService::onProcessError(QProcess::ProcessError error) {
  if (!m_running)
    return;
  if (m_cancelRequested && error == QProcess::Crashed)
    return;
  appendLog(QStringLiteral("\n[Error] %1\n").arg(m_process ? m_process->errorString() : QString()));
  setRunning(false);
  setStatus(QStringLiteral("failed"));
  emit taskFinished(false, m_status);
}

void FFmpegService::setRunning(bool running) {
  if (m_running == running)
    return;
  m_running = running;
  emit runningChanged();
}

void FFmpegService::setProgress(double progress) {
  const double clamped = qBound(0.0, progress, 1.0);
  if (qFuzzyCompare(m_progress, clamped))
    return;
  m_progress = clamped;
  emit progressChanged();
}

void FFmpegService::setStatus(const QString &status) {
  if (m_status == status)
    return;
  m_status = status;
  emit statusChanged();
}

void FFmpegService::appendLog(const QString &text) {
  m_logs += text;
  if (m_logs.size() > 65536) {
    QString tail = m_logs.right(49152);
    // QString::right() counts UTF-16 code units: the cut can land in the middle
    // of a surrogate pair (emoji / rare CJK), leaving a mangled glyph in the
    // log panel.  Drop the orphaned low surrogate instead of shipping mojibake.
    if (!tail.isEmpty() && tail.at(0).isLowSurrogate())
      tail.remove(0, 1);
    m_logs = std::move(tail);
  }
  emit logsChanged();
}

void FFmpegService::parseProgressLine(const QString &line) {
  if (line.startsWith(QStringLiteral("out_time_us=")) && m_durationSeconds > 0.0) {
    bool ok = false;
    const qint64 us = line.mid(12).toLongLong(&ok);
    if (ok && us >= 0) {
      setProgress(static_cast<double>(us) / (m_durationSeconds * 1000000.0));
    }
  } else if (line == QStringLiteral("progress=end")) {
    setProgress(1.0);
  }
}
} // namespace FFChan
