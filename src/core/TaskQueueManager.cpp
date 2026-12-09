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

namespace {
// Workers with no real progress signal (document conversion) get a placebo
// ramp: ease the bar toward kPlaceboCap and lock it there, so the jump to
// 100 % on completion is only the reserved last 10 %.
constexpr double kPlaceboCap = 0.9;
constexpr double kPlaceboTauSec = 10.0;
// 0.5 %: snap to the cap as soon as the rounded display would read 90 %, so a
// long job never lingers on a stuck 89 % (and the timer stops emitting).
constexpr double kPlaceboSettleEps = 0.005;
} // namespace

TaskQueueManager::TaskQueueManager(FFmpegService *ffmpeg, ImageService *image, DocumentService *doc, QObject *parent)
    : QObject(parent), m_ffmpeg(ffmpeg), m_image(image), m_doc(doc) {
  m_workerPool.setMaxThreadCount(1);
  m_saveTimer = new QTimer(this);
  m_saveTimer->setSingleShot(true);
  m_saveTimer->setInterval(400);
  connect(m_saveTimer, &QTimer::timeout, this, &TaskQueueManager::saveHistory);
  connect(this, &TaskQueueManager::tasksChanged, this, &TaskQueueManager::scheduleSaveHistory);

  // Document conversion has no real progress source; keep its bar alive with a
  // bounded "placebo" ramp instead of a dead 0% until completion.
  m_placeboTimer = new QTimer(this);
  m_placeboTimer->setInterval(200);
  connect(m_placeboTimer, &QTimer::timeout, this, &TaskQueueManager::updatePlaceboProgress);
}

TaskQueueManager::~TaskQueueManager() {
  m_shuttingDown.store(true);
  if (m_saveTimer)
    m_saveTimer->stop();
  if (m_placeboTimer)
    m_placeboTimer->stop();

  // Terminate child processes first: otherwise a long image/document worker
  // would keep the media processes alive while we wait for the worker pool.
  for (Job *job : m_jobs) {
    if (job && job->process) {
      QObject::disconnect(job->process, nullptr, this, nullptr);
      if (job->process->state() != QProcess::NotRunning) {
        if (job->paused)
          setProcessSuspended(job->process->processId(), false);
        job->process->kill();
        job->process->waitForFinished(500);
      }
      job->process->deleteLater();
    }
    delete job;
  }
  m_jobs.clear();

  if (m_historyEnabled)
    saveHistory();

  // Image/document services run inside the pool and cannot be interrupted;
  // wait for them (logging progress) so no worker touches |this| after we die.
  m_workerPool.clear();
  while (!m_workerPool.waitForDone(2000)) {
    qWarning("TaskQueueManager: still waiting for image/document worker to finish");
  }
}

bool TaskQueueManager::setProcessSuspended(qint64 pid, bool suspend) {
  if (pid <= 0)
    return false;
#if defined(Q_OS_WIN)
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE)
    return false;
  THREADENTRY32 te;
  te.dwSize = sizeof(te);
  bool any = false;
  if (Thread32First(snap, &te)) {
    do {
      if (te.th32OwnerProcessID == static_cast<DWORD>(pid)) {
        HANDLE hThread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
        if (hThread) {
          if (suspend)
            SuspendThread(hThread);
          else
            ResumeThread(hThread);
          CloseHandle(hThread);
          any = true;
        }
      }
    } while (Thread32Next(snap, &te));
  }
  CloseHandle(snap);
  return any;
#else
  return ::kill(static_cast<pid_t>(pid), suspend ? SIGSTOP : SIGCONT) == 0;
#endif
}

void TaskQueueManager::setMaxConcurrency(int value) {
  const int clamped = qBound(1, value, 8);
  if (clamped == m_maxConcurrency)
    return;
  m_maxConcurrency = clamped;
  emit maxConcurrencyChanged();
  processNext();
}

int TaskQueueManager::findTaskIndex(int id) const {
  for (int i = 0; i < m_tasks.size(); ++i) {
    if (m_tasks[i].id == id)
      return i;
  }
  return -1;
}

void TaskQueueManager::pauseTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0)
    return;

  Job *job = jobFor(id);
  if (job && job->process) {
    if (setProcessSuspended(job->process->processId(), true)) {
      job->paused = true;
      if (job->timer.isValid())
        job->pauseStartMs = job->timer.elapsed();
      m_tasks[idx].status = QStringLiteral("paused");
      m_tasks[idx].message = localizeText(QStringLiteral("已暂停"));
      emit tasksChanged();
    }
    return;
  }
  if (job)
    return; // image/document workers cannot be suspended once dispatched
  if (m_tasks[idx].status == "queued") {
    m_tasks[idx].status = QStringLiteral("paused");
    m_tasks[idx].message = localizeText(QStringLiteral("已暂停"));
    emit tasksChanged();
  }
}

void TaskQueueManager::resumeTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0 || m_tasks[idx].status != "paused")
    return;

  Job *job = jobFor(id);
  if (job && job->process) {
    if (setProcessSuspended(job->process->processId(), false)) {
      job->paused = false;
      if (job->timer.isValid() && job->pauseStartMs >= 0) {
        job->pausedAccumMs += qMax<qint64>(0, job->timer.elapsed() - job->pauseStartMs);
        job->pauseStartMs = -1;
      }
      m_tasks[idx].status = QStringLiteral("running");
      m_tasks[idx].message.clear();
      emit tasksChanged();
    }
    return;
  }
  m_tasks[idx].status = QStringLiteral("queued");
  m_tasks[idx].message.clear();
  emit tasksChanged();
  processNext();
}

void TaskQueueManager::cancelTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0)
    return;

  Job *job = jobFor(id);
  if (job) {
    if (job->cancelRequested)
      return;
    if (!job->process) {
      // Image/document work runs synchronously inside the worker pool and has no
      // safe abort point. Mark the row cancelled immediately; when the service
      // returns, finishJob() discards the result and cleans run artifacts.
      job->cancelRequested = true;
      m_tasks[idx].status = QStringLiteral("cancelled");
      m_tasks[idx].message = localizeText(QStringLiteral("已取消"));
      // Free the CPU the user just cancelled: for document conversions the
      // engine child (LibreOffice/Office COM/Pandoc/WPS) is killed from its wait
      // loop, so the worker unwinds in ~100 ms instead of burning a core to the
      // end of the conversion.
      if (m_doc && m_tasks[idx].category == QLatin1String("doc"))
        m_doc->requestConversionAbort();
      emit tasksChanged();
      return;
    }
    if (job->process->state() == QProcess::NotRunning) {
      // finished() is already queued: let handleJobFinished decide. Success is
      // checked first, so a process that completed normally is never reported
      // as cancelled.
      job->cancelRequested = true;
      return;
    }
    job->cancelRequested = true;
    // Resume first if paused so the OS delivers termination immediately
    if (job->paused) {
      setProcessSuspended(job->process->processId(), false);
      job->paused = false;
    }
    job->process->kill();
    return;
  }

  if (m_tasks[idx].status == "queued" || m_tasks[idx].status == "conflict" || m_tasks[idx].status == "paused") {
    m_tasks[idx].status = QStringLiteral("cancelled");
    m_tasks[idx].message = localizeText(QStringLiteral("已取消"));
    const QString msg = m_tasks[idx].message;
    releaseOutputPath(m_tasks[idx]);
    emit tasksChanged();
    emit taskCompleted(id, false, QString(), msg);
  }
}

void TaskQueueManager::removeTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0 || jobFor(id))
    return;
  releaseOutputPath(m_tasks[idx]);
  m_tasks.removeAt(idx);
  emit tasksChanged();
}

void TaskQueueManager::clearFinished() {
  for (int i = m_tasks.size() - 1; i >= 0; --i) {
    const QString &st = m_tasks[i].status;
    if (st == "completed" || st == "failed" || st == "cancelled") {
      releaseOutputPath(m_tasks[i]);
      m_tasks.removeAt(i);
    }
  }
  emit tasksChanged();
}

void TaskQueueManager::processNext() {
  if (m_shuttingDown.load() || m_scheduling)
    return;
  m_scheduling = true;

  // Media processes fill the user-configured concurrency window; image/document
  // conversions are serialized on the single worker thread and must not take
  // slots in that window (otherwise they would starve ffmpeg jobs while only
  // one of them can actually run).
  int mediaActive = 0;
  int asyncActive = 0;
  for (Job *job : m_jobs) {
    if (!job)
      continue;
    if (job->process) {
      ++mediaActive;
    } else {
      ++asyncActive;
    }
  }

  for (int i = 0; i < m_tasks.size(); ++i) {
    if (m_tasks[i].status != QStringLiteral("queued"))
      continue;
    const bool isMedia = m_tasks[i].category == QStringLiteral("media");
    if (isMedia) {
      if (mediaActive >= m_maxConcurrency)
        continue;
      ++mediaActive;
    } else {
      if (asyncActive >= 1)
        continue;
      ++asyncActive;
    }

    const int taskId = m_tasks[i].id;
    QueueTask &task = m_tasks[i];
    auto *job = new Job;
    job->taskId = taskId;
    m_jobs.insert(taskId, job);
    task.status = QStringLiteral("running");
    task.progress = 0.0;
    emit tasksChanged();
    emit runningProgressChanged();
    dispatchTask(job, task);
  }

  m_scheduling = false;
}

void TaskQueueManager::updatePlaceboProgress() {
  bool anyPlacebo = false;
  bool changed = false;
  for (Job *job : m_jobs) {
    if (!job || !job->placebo)
      continue;
    anyPlacebo = true;
    const int idx = findTaskIndex(job->taskId);
    if (idx < 0)
      continue;
    QueueTask &task = m_tasks[idx];
    if (task.status != QStringLiteral("running"))
      continue;
    // Ease toward the 90 % placebo cap: ≈23 % at 3 s, ≈57 % at 10 s, ≈86 % at
    // 30 s. The tail is snapped to exactly 90 % once it would display as 90 %,
    // so a long document parks at a steady 90 % instead of hovering at 89 %.
    const double seconds = job->timer.elapsed() / 1000.0;
    double placeboProgress = kPlaceboCap * (1.0 - std::exp(-seconds / kPlaceboTauSec));
    if (placeboProgress >= kPlaceboCap - kPlaceboSettleEps)
      placeboProgress = kPlaceboCap;
    if (placeboProgress > task.progress) {
      task.progress = placeboProgress;
      changed = true;
    }
  }
  if (changed)
    emit runningProgressChanged();
  if (!anyPlacebo)
    m_placeboTimer->stop();
}

} // namespace FFChan
