#include "core/Localization.h"
#include "core/TaskQueueManager.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QRegularExpression>
#include <QTimer>

#include <cmath>
#include <utility>
#if defined(Q_OS_WIN)
#include <windows.h>
#include <tlhelp32.h>
#else
#include <csignal>
#include <sys/resource.h>
#endif
#include "core/queue/QueueLimits.h"

namespace FFChan {

void TaskQueueManager::dispatchTask(Job *job, QueueTask &task) {
  if (task.category == QStringLiteral("media")) {
    startProcess(job, task);
    return;
  }

  const int taskId = job->taskId;
  if (task.category == QStringLiteral("image")) {
    if (!task.ffmpegArgs.isEmpty()) {
      // Conversion-only large image: FFmpeg child process (live stats, cancel,
      // pause and atomic output), no full-resolution Qt decode in this process.
      startProcess(job, task);
      return;
    }
    if (!m_image) {
      finishJob(job, false, localizeText(QStringLiteral("图片服务不可用")));
      return;
    }
    const QVariantMap opts = task.payloadOpts;
    const ImageService::ExportSnapshot snap = m_image->captureExportSnapshot();
    ImageService *imgSvc = m_image;
    m_workerPool.start([this, taskId, imgSvc, opts, snap]() {
      if (m_shuttingDown.load())
        return;
      const QVariantMap res = imgSvc->exportImageWithSnapshot(opts, snap);
      if (m_shuttingDown.load())
        return;
      const bool ok = res.value(QStringLiteral("ok"), false).toBool();
      const QString msg = res.value(QStringLiteral("message")).toString();
      const QString log = res.value(QStringLiteral("log")).toString();
      QMetaObject::invokeMethod(
          this,
          [this, taskId, ok, msg, log]() {
            if (!log.isEmpty()) {
              const int idx = findTaskIndex(taskId);
              if (idx >= 0)
                m_tasks[idx].log = log;
            }
            if (Job *j = jobFor(taskId))
              finishJob(j, ok, msg);
          },
          Qt::QueuedConnection);
    });
  } else if (task.category == QStringLiteral("doc")) {
    if (!m_doc) {
      finishJob(job, false, localizeText(QStringLiteral("文档服务不可用")));
      return;
    }
    const QString inPath = task.inputPath;
    const QString outPath = task.outputPath;
    const QVariantMap opts = task.payloadOpts;
    // Multi-input compose pipelines (image -> PDF, matrix handout) carry their
    // pipeline and input list in the payload; everything else is a plain
    // single-file conversion.
    const QString mode = opts.value(QStringLiteral("mode")).toString();
    const QStringList inputs = opts.value(QStringLiteral("inputs")).toStringList();
    const bool compose = !mode.isEmpty() && !inputs.isEmpty();
    DocumentService *docSvc = m_doc;
    job->timer.start();
    job->placebo = true;
    // The placebo bar cannot say how long a big document really needs, so say
    // it in words on the task row instead.
    if (!compose && docSvc->isLargeInput(inPath))
      job->stats = localizeText(QStringLiteral("文件较大，转换可能需要较久"));
    if (!m_placeboTimer->isActive())
      m_placeboTimer->start();
    // A cancel from the previous run must not abort this fresh conversion.
    docSvc->resetConversionAbort();
    m_workerPool.start([this, taskId, docSvc, inPath, outPath, opts, mode, inputs, compose]() {
      if (m_shuttingDown.load())
        return;
      QVariantMap res;
      if (!compose) {
        res = docSvc->convertDocument(inPath, outPath, opts);
      } else if (mode == QLatin1String("matrix-handout")) {
        res = docSvc->exportMatrixHandout(inputs, outPath, opts);
      } else {
        res = docSvc->imagesToPdf(inputs, outPath, opts);
      }
      if (m_shuttingDown.load())
        return;
      const bool ok = res.value(QStringLiteral("ok"), false).toBool();
      const QString msg = res.value(QStringLiteral("message")).toString();
      const QString log = res.value(QStringLiteral("log")).toString();
      const QString engine = res.value(QStringLiteral("engine")).toString();
      QMetaObject::invokeMethod(
          this,
          [this, taskId, ok, msg, log, engine]() {
            // The run is over (finished or aborted): do not let a stale cancel
            // abort the next conversion.
            if (m_doc)
              m_doc->resetConversionAbort();
            const int idx = findTaskIndex(taskId);
            if (idx >= 0) {
              if (!log.isEmpty())
                m_tasks[idx].log = log;
              if (ok)
                m_tasks[idx].engine = engine;
            }
            if (Job *j = jobFor(taskId))
              finishJob(j, ok, msg);
          },
          Qt::QueuedConnection);
    });
  } else {
    finishJob(job, false, localizeText(QStringLiteral("未知任务类型")));
  }
}
void TaskQueueManager::startProcess(Job *job, QueueTask &task) {
  job->cancelRequested = false;
  job->paused = false;
  job->stdoutBuffer.clear();
  job->stats.clear();
  job->eta.clear();
  job->lastFrame = 0;
  job->lastOutSec = 0.0;
  job->lastFps.clear();
  job->lastSpeed.clear();
  job->pausedAccumMs = 0;
  job->pauseStartMs = -1;
  job->timer.start();
  job->stderrDecoder = std::make_unique<QStringDecoder>(QStringConverter::Utf8);

  job->process = new QProcess(this);
  const int taskId = job->taskId;
  connect(job->process, &QProcess::readyReadStandardOutput, this, [this, taskId]() { handleJobStdout(taskId); });
  connect(job->process, &QProcess::readyReadStandardError, this, [this, taskId]() { handleJobStderr(taskId); });
  connect(job->process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, taskId](int exitCode, QProcess::ExitStatus exitStatus) {
            handleJobFinished(taskId, exitCode, exitStatus);
          });
  connect(job->process, &QProcess::errorOccurred, this,
          [this, taskId](QProcess::ProcessError error) { handleJobError(taskId, error); });

  // Single-file outputs are produced into a same-directory temp file and only
  // renamed onto the user's path after ffmpeg exits successfully. Multi-file
  // outputs (HLS playlists/segments, batch frame directories) are written
  // directly: renaming the playlist would break the segment references.
  QStringList effectiveArgs = task.ffmpegArgs;
  if (!task.writePath.isEmpty() && !effectiveArgs.isEmpty()) {
    effectiveArgs.last() = task.writePath;
  }

  QStringList execArgs;
  execArgs << QStringLiteral("-progress") << QStringLiteral("pipe:1") << QStringLiteral("-nostats") << effectiveArgs;

  const QString prio = task.cpuPriority;
  if (prio == QLatin1String("low") || prio == QLatin1String("idle")) {
    connect(job->process, &QProcess::started, this, [this, taskId, prio]() {
      Job *startedJob = jobFor(taskId);
      if (startedJob && startedJob->process) {
        applyProcessPriority(startedJob->process->processId(), prio);
      }
    });
  }

  // Use the immutable ffmpeg path snapshot taken on the UI thread at enqueue
  // time; workers must not read the global in-memory settings store.
  QString bin = task.ffmpegBin;
  if (bin.isEmpty())
    bin = m_ffmpeg ? m_ffmpeg->ffmpegPath() : QStringLiteral("ffmpeg");
  task.log = QStringLiteral("> %1\n").arg(m_ffmpeg ? m_ffmpeg->formatCommand(effectiveArgs) : bin);
  job->process->start(bin, execArgs);
}

void TaskQueueManager::finishJob(Job *job, bool ok, const QString &message, bool cancelled) {
  if (!job)
    return;
  const int taskId = job->taskId;
  const int idx = findTaskIndex(taskId);
  QString outPath;
  QString msg = message;
  // A cancel requested while an image/document job was already inside its
  // synchronous service call must win over a successful return.
  if (job->cancelRequested)
    cancelled = true;

  if (idx >= 0) {
    QueueTask &task = m_tasks[idx];
    outPath = task.outputPath;

    // Commit the atomic temp file before declaring success. A failed commit
    // (e.g. the temp file was not produced) downgrades the task to failed so a
    // stale pre-existing output is never reported as this run's result.
    if (ok && !cancelled) {
      QString commitError;
      if (!commitOutput(task, &commitError)) {
        ok = false;
        msg = std::move(commitError);
      }
    }

    if (ok && !cancelled) {
      task.progress = 1.0;
      task.status = QStringLiteral("completed");
      task.message = message.isEmpty() ? localizeText(QStringLiteral("处理完成")) : message;
      m_lastCompletedOutput = task.outputPath;
    } else if (cancelled) {
      task.status = QStringLiteral("cancelled");
      task.message = localizeText(QStringLiteral("已取消"));
      cleanupRunArtifacts(task);
    } else {
      task.status = QStringLiteral("failed");
      QString reason = msg.isEmpty() ? localizeText(QStringLiteral("处理失败")) : msg;
      // Document/image services report the engine/failure in their own message;
      // if that is missing, fall back to the tail of their log so the user gets
      // the real reason (never truncated here).
      if (task.category != QStringLiteral("media") && !task.log.isEmpty()) {
        const QString tail = lastLogLines(task.log, 3);
        // R6-06: service messages and log lines often carry a "[Native]"/"[Pandoc]" tag,
        // so a raw prefix test never matched and the same sentence was appended twice.
        // Compare tag-stripped, whitespace-collapsed text line by line instead.
        auto normalized = [](QString text) {
          static const QRegularExpression tag(QStringLiteral(R"(^\s*\[[^\]]{1,32}\]\s*)"));
          text.remove(tag);
          return text.simplified();
        };
        const QString normalizedReason = normalized(reason);
        QStringList missing;
        for (const QString &line : tail.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
          const QString key = normalized(line);
          if (!key.isEmpty() && !normalizedReason.contains(key))
            missing << line.trimmed();
        }
        if (!missing.isEmpty())
          reason += QLatin1Char('\n') + missing.join(QLatin1Char('\n'));
      }
      task.message = std::move(reason);
      cleanupRunArtifacts(task);
    }
    msg = task.message;
    releaseOutputPath(task);
    task.conflictReason.clear();
  }

  m_jobs.remove(taskId);
  if (job->process) {
    QObject::disconnect(job->process, nullptr, this, nullptr);
    job->process->deleteLater();
  }
  delete job;

  emit tasksChanged();
  emit runningProgressChanged();
  emit taskCompleted(taskId, ok && !cancelled, outPath, msg);
  processNext();
}
void TaskQueueManager::applyProcessPriority(qint64 pid, const QString &priority) {
  if (pid <= 0 || priority == QLatin1String("normal"))
    return;
#if defined(Q_OS_WIN)
  HANDLE hProc = OpenProcess(PROCESS_SET_INFORMATION, FALSE, static_cast<DWORD>(pid));
  if (hProc) {
    const DWORD cls = (priority == QLatin1String("idle")) ? IDLE_PRIORITY_CLASS : BELOW_NORMAL_PRIORITY_CLASS;
    SetPriorityClass(hProc, cls);
    CloseHandle(hProc);
  }
#else
  const int niceVal = (priority == QLatin1String("idle")) ? 19 : 10;
  ::setpriority(PRIO_PROCESS, static_cast<id_t>(pid), niceVal);
#endif
}

QString TaskQueueManager::taskLog(int id) const {
  const int idx = findTaskIndex(id);
  return idx >= 0 ? m_tasks[idx].log : QString();
}

static double parseHmsToSec(const QString &hms) {
  const QStringList parts = hms.trimmed().split(':');
  if (parts.size() != 3)
    return -1.0;
  bool ok1 = false, ok2 = false, ok3 = false;
  const double h = parts[0].toDouble(&ok1);
  const double m = parts[1].toDouble(&ok2);
  const double s = parts[2].toDouble(&ok3);
  if (!ok1 || !ok2 || !ok3 || h < 0 || m < 0 || s < 0)
    return -1.0;
  return h * 3600.0 + m * 60.0 + s;
}

void TaskQueueManager::handleJobStdout(int taskId) {
  Job *job = jobFor(taskId);
  if (!job || !job->process)
    return;
  QueueTask *task = taskAt(taskId);
  if (!task)
    return;

  job->stdoutBuffer += QString::fromUtf8(job->process->readAllStandardOutput());
  int nl = -1;
  bool progressUpdated = false;
  while ((nl = job->stdoutBuffer.indexOf('\n')) != -1) {
    const QString line = job->stdoutBuffer.left(nl).trimmed();
    job->stdoutBuffer.remove(0, nl + 1);
    double outSec = -1.0;
    if (line.startsWith(QStringLiteral("frame="))) {
      bool ok = false;
      const qint64 f = line.mid(6).trimmed().toLongLong(&ok);
      if (ok && f >= 0)
        job->lastFrame = f;
    } else if (line.startsWith(QStringLiteral("fps="))) {
      const QString v = line.mid(4).trimmed();
      if (!v.isEmpty() && v != QLatin1String("N/A"))
        job->lastFps = v;
    } else if (line.startsWith(QStringLiteral("speed="))) {
      const QString v = line.mid(6).trimmed();
      if (!v.isEmpty() && v != QLatin1String("N/A"))
        job->lastSpeed = v;
    } else if (line.startsWith(QStringLiteral("out_time_us="))) {
      bool ok = false;
      const qint64 us = line.mid(12).trimmed().toLongLong(&ok);
      if (ok && us >= 0)
        outSec = static_cast<double>(us) / 1000000.0;
    } else if (line.startsWith(QStringLiteral("out_time_ms="))) {
      bool ok = false;
      const qint64 us = line.mid(12).trimmed().toLongLong(&ok);
      if (ok && us >= 0)
        outSec = static_cast<double>(us) / 1000000.0;
    } else if (line.startsWith(QStringLiteral("out_time="))) {
      outSec = parseHmsToSec(line.mid(9));
    } else if (line == QStringLiteral("progress=continue") || line == QStringLiteral("progress=end")) {
      QStringList parts;
      if (job->lastFrame > 0)
        parts << QStringLiteral("%1f").arg(job->lastFrame);
      if (!job->lastFps.isEmpty() && job->lastFps != QLatin1String("0.00"))
        parts << (job->lastFps + QStringLiteral(" fps"));
      if (!job->lastSpeed.isEmpty() && job->lastSpeed != QLatin1String("0x"))
        parts << job->lastSpeed;
      const QString nextStats = parts.join(QStringLiteral(" \u00b7 "));
      if (nextStats != job->stats) {
        job->stats = nextStats;
        progressUpdated = true;
      }

      // Compute remaining time (ETA) from FFmpeg speed or elapsed wall-clock rate
      QString nextEta;
      if (line != QStringLiteral("progress=end") && task->durationSec > 0.05) {
        double etaSec = -1.0;
        const double remainMedia = qMax(0.0, task->durationSec - job->lastOutSec);
        if (!job->lastSpeed.isEmpty()) {
          QString sNum = job->lastSpeed;
          if (sNum.endsWith('x', Qt::CaseInsensitive))
            sNum.chop(1);
          bool okSpd = false;
          const double spd = sNum.trimmed().toDouble(&okSpd);
          if (okSpd && spd > 0.0005 && job->lastOutSec > 0.0) {
            etaSec = remainMedia / spd;
          }
        }
        if (etaSec < 0.0 && task->progress > 0.005 && job->timer.isValid()) {
          const double elapsedSec = qMax(0.0, static_cast<double>(job->timer.elapsed() - job->pausedAccumMs) / 1000.0);
          if (elapsedSec >= 1.0) {
            etaSec = elapsedSec * (1.0 - task->progress) / task->progress;
          }
        }
        if (etaSec >= 0.0 && etaSec < 86400.0 * 7.0) {
          const qint64 secs = static_cast<qint64>(qRound(etaSec));
          if (secs < 60) {
            nextEta = QStringLiteral("%1s").arg(secs);
          } else if (secs < 3600) {
            nextEta =
                QStringLiteral("%1:%2").arg(secs / 60, 2, 10, QLatin1Char('0')).arg(secs % 60, 2, 10, QLatin1Char('0'));
          } else {
            nextEta = QStringLiteral("%1:%2:%3")
                          .arg(secs / 3600)
                          .arg((secs % 3600) / 60, 2, 10, QLatin1Char('0'))
                          .arg(secs % 60, 2, 10, QLatin1Char('0'));
          }
        }
      }
      if (nextEta != job->eta) {
        job->eta = nextEta;
        progressUpdated = true;
      }

      if (line == QStringLiteral("progress=end")) {
        task->progress = 1.0;
        job->eta.clear();
        progressUpdated = true;
      }
    }

    if (outSec >= 0.0 && task->durationSec > 0.05) {
      if (outSec > job->lastOutSec)
        job->lastOutSec = outSec;
      // Strictly monotonic clamped progress so WebM/AVI timestamps NEVER twitch backwards!
      const double nextProg = qBound(0.0, outSec / task->durationSec, 0.999);
      if (nextProg > task->progress + 0.0005) {
        task->progress = nextProg;
        progressUpdated = true;
      }
    }
  }
  // Only the primary row drives the lightweight live-progress properties; other
  // concurrent rows are polled through taskProgress()/taskStats()/taskEta() so
  // QML delegates are never recreated just for a progress tick.
  if (progressUpdated && taskId == primaryTaskId())
    emit runningProgressChanged();
}

void TaskQueueManager::handleJobStderr(int taskId) {
  Job *job = jobFor(taskId);
  if (!job || !job->process)
    return;
  QueueTask *task = taskAt(taskId);
  if (!task)
    return;
  const QByteArray raw = job->process->readAllStandardError();
  if (raw.isEmpty())
    return;
  // Decode incrementally so a multi-byte UTF-8 char split across chunks is not
  // turned into two replacement characters.
  const QString chunk = job->stderrDecoder ? (*job->stderrDecoder)(raw) : QString::fromUtf8(raw);
  if (!chunk.isEmpty()) {
    task->log += chunk;
    if (task->log.toUtf8().size() > kMaxTaskLogBytes * 2) {
      task->log = tailUtf8(task->log, kMaxTaskLogBytes);
    }
    // Fallback: if probeMedia couldn't determine duration (common on WebM/AVI), parse FFmpeg stderr Duration:
    // HH:MM:SS.xx
    if (task->durationSec <= 0.05) {
      static const QRegularExpression durRe(QStringLiteral("Duration:\\s*(\\d+:\\d+:\\d+(?:\\.\\d+)?)"));
      const QRegularExpressionMatch m = durRe.match(chunk);
      if (m.hasMatch()) {
        const double d = parseHmsToSec(m.captured(1));
        if (d > 0.05)
          task->durationSec = d;
      }
    }
    ++m_logRevision;
    emit logRevisionChanged();
  }
}

QString TaskQueueManager::lastLogLines(const QString &log, int maxLines) {
  if (log.isEmpty() || maxLines <= 0)
    return QString();
  const QStringList lines = log.split(QLatin1Char('\n'));
  QStringList tail;
  for (int i = lines.size() - 1; i >= 0 && tail.size() < maxLines; --i) {
    const QString line = lines.at(i).trimmed();
    if (line.isEmpty() || line.startsWith(QStringLiteral("> ")))
      continue;
    tail.prepend(line);
  }
  return tail.join(QLatin1Char('\n'));
}

void TaskQueueManager::handleJobFinished(int taskId, int exitCode, QProcess::ExitStatus exitStatus) {
  Job *job = jobFor(taskId);
  if (!job)
    return; // already finalized (e.g. cancelled)
  QueueTask *task = taskAt(taskId);
  if (!task) {
    finishJob(job, false, QString());
    return;
  }

  // Success wins over a late cancel request: if ffmpeg already exited cleanly
  // (finished() was queued before the user pressed cancel), the output is valid
  // and must be committed, not marked cancelled/deleted.
  if (exitStatus == QProcess::NormalExit && exitCode == 0) {
    if (task->log.contains(QLatin1String("Output file is empty, nothing was encoded"), Qt::CaseInsensitive)) {
      finishJob(job, false, localizeText(QStringLiteral("输出为空（请检查裁剪区间或输入时长）")));
      return;
    }
    finishJob(job, true, localizeText(QStringLiteral("处理完成")));
    return;
  }

  if (job->cancelRequested) {
    finishJob(job, false, QString(), true);
    return;
  }

  // Keep the whole stderr tail (no .left(120) elision): the queue flyout shows
  // the full reason in a scrollable detail area, and the exit code must be
  // visible to tell a user error from a crash.
  const QString errDetail = lastLogLines(task->log, 6);
  QString message = localizeText(QStringLiteral("FFmpeg 执行失败（退出码 %1）")).arg(exitCode);
  if (!errDetail.isEmpty())
    message += QLatin1Char('\n') + errDetail;
  finishJob(job, false, message);
}

void TaskQueueManager::handleJobError(int taskId, QProcess::ProcessError error) {
  Job *job = jobFor(taskId);
  if (!job)
    return;
  if (job->cancelRequested)
    return; // kill() emits Crashed, finished() finalizes it
  if (error != QProcess::FailedToStart)
    return; // crashed processes still emit finished()
  const QString msg = job->process ? localizeText(QStringLiteral("进程启动失败: %1")).arg(job->process->errorString())
                                   : localizeText(QStringLiteral("进程启动失败"));
  finishJob(job, false, msg);
}

} // namespace FFChan
