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

QString TaskQueueManager::taskErrorMessage(int id) const {
  const int idx = findTaskIndex(id);
  return idx >= 0 ? m_tasks[idx].message : QString();
}

QString TaskQueueManager::taskStatus(int id) const {
  const int idx = findTaskIndex(id);
  return idx >= 0 ? m_tasks[idx].status : QString();
}

QString TaskQueueManager::taskTitle(int id) const {
  const int idx = findTaskIndex(id);
  return idx >= 0 ? m_tasks[idx].title : QString();
}

void TaskQueueManager::rerunTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0)
    return;
  QueueTask &t = m_tasks[idx];
  if (t.status != "completed" && t.status != "failed" && t.status != "cancelled")
    return;
  if (jobFor(id))
    return; // the previous (soft-cancelled) run is still unwinding
  if (!t.inputPath.isEmpty() && !QFileInfo::exists(t.inputPath)) {
    t.message = localizeText(QStringLiteral("源文件不存在，无法重跑"));
    emit tasksChanged();
    return;
  }
  if (t.category == QLatin1String("image") && !t.inputPath.isEmpty()) {
    t.payloadOpts[QStringLiteral("inputPath")] = t.inputPath;
  }
  // Re-snapshot the execution environment: the ffmpeg path may have changed and
  // the output on disk is from the previous run.
  t.ffmpegBin = m_ffmpeg ? m_ffmpeg->ffmpegPath() : QStringLiteral("ffmpeg");
  t.progress = 0.0;
  t.log.clear();
  t.engine.clear();
  resetOutputState(t);
  // A task that was refused at enqueue (output == one of its inputs) must not
  // run through a rerun either.
  if (outputCollidesWithInput(t)) {
    t.status = QStringLiteral("failed");
    t.message = localizeText(QStringLiteral("输出路径与输入文件相同，已拒绝执行"));
    t.log = t.message;
    t.conflictReason.clear();
    emit tasksChanged();
    emit taskCompleted(t.id, false, QString(), t.message);
    return;
  }
  if (hasFileConflict(t)) {
    t.status = QStringLiteral("conflict");
    t.conflictReason =
        m_reservedPaths.value(normalizePath(t.outputPath), 0) > 0 ? QStringLiteral("queue") : QStringLiteral("file");
    t.message = t.conflictReason == QStringLiteral("queue")
                    ? localizeText(QStringLiteral("队列中已有使用同一输出路径的任务"))
                    : localizeText(QStringLiteral("目标文件已存在"));
  } else {
    t.status = QStringLiteral("queued");
    t.conflictReason.clear();
    t.message.clear();
    reserveOutputPath(t);
  }
  emit tasksChanged();
  processNext();
}

QVariantList TaskQueueManager::tasks() const {
  QVariantList list;
  for (int i = m_tasks.size() - 1; i >= 0; --i) {
    const QueueTask &t = m_tasks[i];
    QVariantMap m;
    m["id"] = t.id;
    m["title"] = t.title;
    m["category"] = t.category;
    m["inputPath"] = t.inputPath;
    m["outputPath"] = t.outputPath;
    m["status"] = t.status;
    m["progress"] = t.progress;
    m["message"] = t.message;
    m["engine"] = t.engine;
    // Deliberately no "log": taskLog()/taskLogTail() provide it on demand so a
    // tasksChanged() tick never copies every task's log buffer into QML.
    m["createdAt"] = t.createdAt;
    list << m;
  }
  return list;
}

QString TaskQueueManager::taskCategory(int id) const {
  const int idx = findTaskIndex(id);
  return idx >= 0 ? m_tasks[idx].category : QString();
}

bool TaskQueueManager::canPause(int id) const {
  const QueueTask *task = nullptr;
  const int idx = findTaskIndex(id);
  if (idx >= 0)
    task = &m_tasks[idx];
  if (!task)
    return false;
  const Job *job = jobFor(id);
  if (job)
    return job->process != nullptr; // image/doc workers cannot be suspended
  return task->status == QStringLiteral("queued") || task->status == QStringLiteral("conflict");
}

bool TaskQueueManager::canCancel(int id) const {
  const QueueTask *task = nullptr;
  const int idx = findTaskIndex(id);
  if (idx >= 0)
    task = &m_tasks[idx];
  if (!task)
    return false;
  const Job *job = jobFor(id);
  if (job)
    return !job->cancelRequested; // image/doc jobs stop at the next safe point
  return task->status == QStringLiteral("queued") || task->status == QStringLiteral("paused") ||
         task->status == QStringLiteral("conflict");
}

bool TaskQueueManager::outputIsDirectory(int id) const {
  const int idx = findTaskIndex(id);
  return idx >= 0 && isDirectoryOutput(m_tasks[idx]);
}

QString TaskQueueManager::taskLogTail(int id, int maxChars) const {
  if (maxChars <= 0)
    return QString();
  const int idx = findTaskIndex(id);
  if (idx < 0)
    return QString();
  const QString &log = m_tasks[idx].log;
  if (log.size() <= maxChars)
    return log;
  int start = log.size() - maxChars;
  // Never start between a UTF-16 surrogate pair.
  if (start > 0 && log.at(start - 1).isHighSurrogate() && log.at(start).isLowSurrogate()) {
    ++start;
  }
  return log.mid(start);
}

int TaskQueueManager::activeCount() const {
  int cnt = 0;
  for (const QueueTask &t : m_tasks) {
    if (t.status == "queued" || t.status == "running" || t.status == "paused" || t.status == "conflict")
      cnt++;
  }
  return cnt;
}

TaskQueueManager::Job *TaskQueueManager::jobFor(int taskId) const { return m_jobs.value(taskId, nullptr); }

TaskQueueManager::Job *TaskQueueManager::primaryJob() const {
  return m_jobs.isEmpty() ? nullptr : m_jobs.constBegin().value();
}

const TaskQueueManager::Job *TaskQueueManager::liveJob() const {
  for (const Job *job : m_jobs) {
    if (job && !job->cancelRequested)
      return job;
  }
  return nullptr;
}

int TaskQueueManager::runningCount() const {
  int count = 0;
  for (const Job *job : m_jobs) {
    if (job && !job->cancelRequested)
      ++count;
  }
  return count;
}

int TaskQueueManager::primaryTaskId() const { return m_jobs.isEmpty() ? 0 : m_jobs.constBegin().key(); }

bool TaskQueueManager::paused() const {
  for (const Job *job : m_jobs) {
    if (job && job->paused)
      return true;
  }
  return false;
}

int TaskQueueManager::runningTaskId() const { return primaryTaskId(); }

double TaskQueueManager::currentProgress() const {
  const Job *job = liveJob();
  if (!job)
    return 0.0;
  const int idx = findTaskIndex(job->taskId);
  return idx >= 0 ? m_tasks[idx].progress : 0.0;
}

QString TaskQueueManager::runningStats() const {
  const Job *job = liveJob();
  return job ? job->stats : QString();
}

QString TaskQueueManager::runningEta() const {
  const Job *job = liveJob();
  return job ? job->eta : QString();
}

QString TaskQueueManager::currentTitle() const {
  const Job *job = liveJob();
  if (!job)
    return QString();
  const int idx = findTaskIndex(job->taskId);
  return idx >= 0 ? m_tasks[idx].title : QString();
}

QueueTask *TaskQueueManager::taskAt(int id) {
  const int idx = findTaskIndex(id);
  return idx >= 0 ? &m_tasks[idx] : nullptr;
}

double TaskQueueManager::taskProgress(int id) const {
  const int idx = findTaskIndex(id);
  return idx >= 0 ? m_tasks[idx].progress : 0.0;
}

QString TaskQueueManager::taskStats(int id) const {
  const Job *job = jobFor(id);
  return job ? job->stats : QString();
}

QString TaskQueueManager::taskEta(int id) const {
  const Job *job = jobFor(id);
  return job ? job->eta : QString();
}
int TaskQueueManager::scheduleNewTask(QueueTask task) {
  if (task.id == 0)
    task.id = m_nextId++;
  if (task.createdAt.isEmpty()) {
    task.createdAt = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
  }
  if (task.ffmpegBin.isEmpty()) {
    task.ffmpegBin = m_ffmpeg ? m_ffmpeg->ffmpegPath() : QStringLiteral("ffmpeg");
  }

  // Refuse output == input up front: ffmpeg runs with -y and would otherwise
  // truncate the source file before it can be read. Compose tasks carry more
  // inputs than inputPath, so compare against all of them.
  if (outputCollidesWithInput(task)) {
    task.status = QStringLiteral("failed");
    task.message = localizeText(QStringLiteral("输出路径与输入文件相同，已拒绝执行"));
    task.log = task.message;
    m_tasks.append(task);
    emit tasksChanged();
    emit taskEnqueued(task.id);
    emit taskCompleted(task.id, false, QString(), task.message);
    return task.id;
  }

  resetOutputState(task);
  if (hasFileConflict(task)) {
    const bool ownedByQueue = m_reservedPaths.value(normalizePath(task.outputPath), 0) > 0;
    task.status = QStringLiteral("conflict");
    task.conflictReason = ownedByQueue ? QStringLiteral("queue") : QStringLiteral("file");
    task.message = ownedByQueue ? localizeText(QStringLiteral("队列中已有使用同一输出路径的任务"))
                                : localizeText(QStringLiteral("目标文件已存在"));
  }
  // Reserve for every enqueued task (including conflicted ones) so a second
  // task with the same output can be detected while nothing is on disk yet.
  reserveOutputPath(task);
  m_tasks.append(task);
  emit tasksChanged();
  emit taskEnqueued(task.id);
  processNext();
  return task.id;
}

int TaskQueueManager::enqueueFFmpegTask(const QString &title, const QString &inputPath, const QString &outputPath,
                                        const QStringList &arguments, double durationSec, const QString &cpuPriority) {
  if (arguments.isEmpty())
    return -1;
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("media");
  t.inputPath = inputPath;
  t.outputPath = outputPath;
  t.durationSec = durationSec;
  t.ffmpegArgs = arguments;
  t.cpuPriority = cpuPriority.isEmpty() ? QStringLiteral("normal") : cpuPriority;
  return scheduleNewTask(t);
}

int TaskQueueManager::enqueueImageTask(const QString &title, const QString &inputPath, const QString &outputPath,
                                       const QVariantMap &imageOpts) {
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("image");
  t.inputPath = inputPath;
  t.outputPath = outputPath;
  t.payloadOpts = imageOpts;
  return scheduleNewTask(t);
}

int TaskQueueManager::enqueueImageFfmpegTask(const QString &title, const QString &inputPath, const QString &outputPath,
                                             const QStringList &arguments) {
  if (arguments.isEmpty())
    return -1;
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("image");
  t.inputPath = inputPath;
  t.outputPath = outputPath;
  t.ffmpegArgs = arguments;
  // A single still image has no media duration, so progress is driven by
  // FFmpeg's "progress=end" line while stats show frame/speed.
  t.durationSec = 0.0;
  return scheduleNewTask(t);
}

int TaskQueueManager::enqueueDocumentTask(const QString &title, const QString &inputPath, const QString &outputPath,
                                          const QVariantMap &docOpts) {
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("doc");
  t.inputPath = inputPath;
  t.outputPath = outputPath;
  t.payloadOpts = docOpts;
  return scheduleNewTask(t);
}

int TaskQueueManager::enqueueDocumentComposeTask(const QString &title, const QStringList &inputPaths,
                                                 const QString &outputPath, const QVariantMap &docOpts) {
  if (inputPaths.isEmpty())
    return -1;
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("doc");
  // The first input keeps the queue's single-file bookkeeping (existence check
  // on rerun, "large input" hint) meaningful; the full list lives in the
  // payload so it survives history save/load.
  t.inputPath = inputPaths.first();
  t.outputPath = outputPath;
  t.payloadOpts = docOpts;
  t.payloadOpts[QStringLiteral("inputs")] = inputPaths;
  return scheduleNewTask(t);
}

} // namespace FFChan
