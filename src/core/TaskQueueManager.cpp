#include "core/TaskQueueManager.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QRegularExpression>
#include <QTimer>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <tlhelp32.h>
#else
#include <csignal>
#include <sys/resource.h>
#endif

namespace FFChan {

TaskQueueManager::TaskQueueManager(FFmpegService *ffmpeg,
                                   ImageService *image,
                                   DocumentService *doc,
                                   QObject *parent)
    : QObject(parent), m_ffmpeg(ffmpeg), m_image(image), m_doc(doc) {
  m_saveTimer = new QTimer(this);
  m_saveTimer->setSingleShot(true);
  m_saveTimer->setInterval(400);
  connect(m_saveTimer, &QTimer::timeout, this, &TaskQueueManager::saveHistory);
  connect(this, &TaskQueueManager::tasksChanged, this, &TaskQueueManager::scheduleSaveHistory);
}

TaskQueueManager::~TaskQueueManager() {
  if (m_historyEnabled) saveHistory();
  for (Job *job : m_jobs) {
    if (job && job->process) {
      QObject::disconnect(job->process, nullptr, this, nullptr);
      if (job->process->state() != QProcess::NotRunning) {
        if (job->paused) setProcessSuspended(job->process->processId(), false);
        job->process->kill();
        job->process->waitForFinished(500);
      }
      job->process->deleteLater();
    }
    delete job;
  }
  m_jobs.clear();
}

bool TaskQueueManager::setProcessSuspended(qint64 pid, bool suspend) {
  if (pid <= 0) return false;
#if defined(Q_OS_WIN)
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return false;
  THREADENTRY32 te;
  te.dwSize = sizeof(te);
  bool any = false;
  if (Thread32First(snap, &te)) {
    do {
      if (te.th32OwnerProcessID == static_cast<DWORD>(pid)) {
        HANDLE hThread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
        if (hThread) {
          if (suspend) SuspendThread(hThread);
          else ResumeThread(hThread);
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

void TaskQueueManager::initHistory(const QString &path, bool enabled) {
  m_historyPath = path;
  m_historyEnabled = enabled;
  if (enabled) loadHistory();
}

void TaskQueueManager::scheduleSaveHistory() {
  if (m_historyEnabled && m_saveTimer) m_saveTimer->start();
}

void TaskQueueManager::setHistoryEnabled(bool enabled) {
  if (m_historyEnabled == enabled) return;
  m_historyEnabled = enabled;
  if (enabled) {
    saveHistory();
  } else {
    if (m_saveTimer) m_saveTimer->stop();
    if (!m_historyPath.isEmpty()) QFile::remove(m_historyPath);
  }
}

void TaskQueueManager::saveHistory() {
  if (!m_historyEnabled || m_historyPath.isEmpty()) return;
  QJsonArray arr;
  for (const QueueTask &t : m_tasks) {
    QJsonObject o;
    o["id"] = t.id;
    o["title"] = t.title;
    o["category"] = t.category;
    o["inputPath"] = t.inputPath;
    o["outputPath"] = t.outputPath;
    QString st = t.status;
    QString msg = t.message;
    // Unfinished work cannot continue after exit: keep it as an interrupted task that can be re-run.
    if (st == "queued" || st == "running" || st == "paused" || st == "conflict") {
      st = QStringLiteral("cancelled");
      msg = QStringLiteral("已中断");
    }
    o["status"] = st;
    o["progress"] = st == "completed" ? 1.0 : 0.0;
    o["durationSec"] = t.durationSec;
    o["message"] = msg;
    o["log"] = t.log.right(8192);
    o["createdAt"] = t.createdAt;
    o["ffmpegArgs"] = QJsonArray::fromStringList(t.ffmpegArgs);
    o["payloadOpts"] = QJsonObject::fromVariantMap(t.payloadOpts);
    arr.append(o);
  }
  QJsonObject root;
  root["version"] = 1;
  root["tasks"] = arr;
  QSaveFile f(m_historyPath);
  if (!f.open(QIODevice::WriteOnly)) return;
  f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
  f.commit();
}

void TaskQueueManager::loadHistory() {
  QFile f(m_historyPath);
  if (m_historyPath.isEmpty() || !f.open(QIODevice::ReadOnly)) return;
  const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
  const QJsonArray arr = doc.object().value("tasks").toArray();
  for (const auto &v : arr) {
    const QJsonObject o = v.toObject();
    QueueTask t;
    t.id = o["id"].toInt();
    if (t.id <= 0 || findTaskIndex(t.id) >= 0) continue;
    t.title = o["title"].toString();
    t.category = o["category"].toString();
    t.inputPath = o["inputPath"].toString();
    t.outputPath = o["outputPath"].toString();
    t.status = o["status"].toString();
    if (t.status == "queued" || t.status == "running" || t.status == "paused" || t.status == "conflict") t.status = QStringLiteral("cancelled");
    t.progress = t.status == "completed" ? 1.0 : 0.0;
    t.durationSec = o["durationSec"].toDouble();
    t.message = o["message"].toString();
    t.log = o["log"].toString();
    t.createdAt = o["createdAt"].toString();
    for (const auto &a : o["ffmpegArgs"].toArray()) t.ffmpegArgs << a.toString();
    t.payloadOpts = o["payloadOpts"].toObject().toVariantMap();
    m_tasks.append(t);
    m_nextId = qMax(m_nextId, t.id + 1);
  }
  emit tasksChanged();
}

void TaskQueueManager::setOverwriteWarnEnabled(bool enabled) {
  m_overwriteWarnEnabled = enabled;
}

bool TaskQueueManager::hasFileConflict(const QString &outputPath) const {
  if (!m_overwriteWarnEnabled || outputPath.isEmpty()) return false;
  const QFileInfo fi(outputPath);
  return fi.exists() && fi.isFile();
}

QString TaskQueueManager::makeUniqueOutputPath(const QString &outputPath) const {
  const QFileInfo fi(outputPath);
  const QDir dir = fi.dir();
  const QString base = fi.completeBaseName();
  const QString ext = fi.suffix();
  for (int i = 1; i < 10000; ++i) {
    const QString name = ext.isEmpty()
                             ? QStringLiteral("%1 (%2)").arg(base).arg(i)
                             : QStringLiteral("%1 (%2).%3").arg(base).arg(i).arg(ext);
    const QString candidate = QDir::fromNativeSeparators(dir.filePath(name));
    if (!QFileInfo::exists(candidate)) return candidate;
  }
  return outputPath;
}

void TaskQueueManager::updateTaskOutputPath(QueueTask &task, const QString &newPath) {
  task.outputPath = newPath;
  if (task.category == QStringLiteral("media") && !task.ffmpegArgs.isEmpty()) {
    task.ffmpegArgs.last() = newPath;
  } else if (task.category == QStringLiteral("image") || task.category == QStringLiteral("doc")) {
    task.payloadOpts[QStringLiteral("outputPath")] = newPath;
  }
}

void TaskQueueManager::resolveConflict(int id, const QString &action, const QString &newPath) {
  const int idx = findTaskIndex(id);
  if (idx < 0) return;
  QueueTask &t = m_tasks[idx];
  if (t.status != QStringLiteral("conflict")) return;

  if (action == QStringLiteral("overwrite") || action == QStringLiteral("continue")) {
    t.status = QStringLiteral("queued");
    t.message.clear();
  } else if (action == QStringLiteral("rename")) {
    updateTaskOutputPath(t, makeUniqueOutputPath(t.outputPath));
    t.status = QStringLiteral("queued");
    t.message.clear();
  } else if (action == QStringLiteral("reselect")) {
    if (newPath.isEmpty()) return;
    updateTaskOutputPath(t, newPath);
    if (hasFileConflict(newPath)) {
      t.message = QStringLiteral("目标文件已存在");
    } else {
      t.status = QStringLiteral("queued");
      t.message.clear();
    }
  } else {
    return;
  }

  emit tasksChanged();
  processNext();
}

void TaskQueueManager::rerunTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0) return;
  QueueTask &t = m_tasks[idx];
  if (t.status != "failed" && t.status != "cancelled") return;
  t.progress = 0.0;
  t.log.clear();
  if (hasFileConflict(t.outputPath)) {
    t.status = QStringLiteral("conflict");
    t.message = QStringLiteral("目标文件已存在");
  } else {
    t.status = QStringLiteral("queued");
    t.message.clear();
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
    m["log"] = t.log;
    m["createdAt"] = t.createdAt;
    list << m;
  }
  return list;
}

int TaskQueueManager::activeCount() const {
  int cnt = 0;
  for (const QueueTask &t : m_tasks) {
    if (t.status == "queued" || t.status == "running" || t.status == "paused" || t.status == "conflict") cnt++;
  }
  return cnt;
}

TaskQueueManager::Job *TaskQueueManager::jobFor(int taskId) const {
  return m_jobs.value(taskId, nullptr);
}

TaskQueueManager::Job *TaskQueueManager::primaryJob() const {
  return m_jobs.isEmpty() ? nullptr : m_jobs.constBegin().value();
}

int TaskQueueManager::primaryTaskId() const {
  return m_jobs.isEmpty() ? 0 : m_jobs.constBegin().key();
}

bool TaskQueueManager::paused() const {
  for (const Job *job : m_jobs) {
    if (job && job->paused) return true;
  }
  return false;
}

int TaskQueueManager::runningTaskId() const { return primaryTaskId(); }

double TaskQueueManager::currentProgress() const {
  const int idx = findTaskIndex(primaryTaskId());
  return idx >= 0 ? m_tasks[idx].progress : 0.0;
}

QString TaskQueueManager::runningStats() const {
  const Job *job = primaryJob();
  return job ? job->stats : QString();
}

QString TaskQueueManager::runningEta() const {
  const Job *job = primaryJob();
  return job ? job->eta : QString();
}

QString TaskQueueManager::currentTitle() const {
  const int idx = findTaskIndex(primaryTaskId());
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

void TaskQueueManager::setMaxConcurrency(int value) {
  const int clamped = qBound(1, value, 8);
  if (clamped == m_maxConcurrency) return;
  m_maxConcurrency = clamped;
  emit maxConcurrencyChanged();
  processNext();
}

int TaskQueueManager::findTaskIndex(int id) const {
  for (int i = 0; i < m_tasks.size(); ++i) {
    if (m_tasks[i].id == id) return i;
  }
  return -1;
}

int TaskQueueManager::enqueueFFmpegTask(const QString &title,
                                        const QString &inputPath,
                                        const QString &outputPath,
                                        const QStringList &arguments,
                                        double durationSec,
                                        const QString &cpuPriority) {
  if (arguments.isEmpty()) return -1;
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("media");
  t.inputPath = inputPath;
  t.outputPath = outputPath;
  t.durationSec = durationSec;
  t.ffmpegArgs = arguments;
  t.cpuPriority = cpuPriority.isEmpty() ? QStringLiteral("normal") : cpuPriority;
  t.createdAt = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
  if (hasFileConflict(t.outputPath)) {
    t.status = QStringLiteral("conflict");
    t.message = QStringLiteral("目标文件已存在");
  }
  m_tasks.append(t);
  emit tasksChanged();
  emit taskEnqueued(t.id);
  processNext();
  return t.id;
}

int TaskQueueManager::enqueueImageTask(const QString &title,
                                       const QString &inputPath,
                                       const QString &outputPath,
                                       const QVariantMap &imageOpts) {
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("image");
  t.inputPath = inputPath;
  t.outputPath = outputPath;
  t.payloadOpts = imageOpts;
  t.createdAt = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
  if (hasFileConflict(t.outputPath)) {
    t.status = QStringLiteral("conflict");
    t.message = QStringLiteral("目标文件已存在");
  }
  m_tasks.append(t);
  emit tasksChanged();
  emit taskEnqueued(t.id);
  processNext();
  return t.id;
}

int TaskQueueManager::enqueueDocumentTask(const QString &title,
                                          const QString &inputPath,
                                          const QString &outputPath,
                                          const QVariantMap &docOpts) {
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("doc");
  t.inputPath = inputPath;
  t.outputPath = outputPath;
  t.payloadOpts = docOpts;
  t.createdAt = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
  if (hasFileConflict(t.outputPath)) {
    t.status = QStringLiteral("conflict");
    t.message = QStringLiteral("目标文件已存在");
  }
  m_tasks.append(t);
  emit tasksChanged();
  emit taskEnqueued(t.id);
  processNext();
  return t.id;
}

void TaskQueueManager::pauseTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0) return;

  Job *job = jobFor(id);
  if (job && job->process) {
    if (setProcessSuspended(job->process->processId(), true)) {
      job->paused = true;
      if (job->timer.isValid()) job->pauseStartMs = job->timer.elapsed();
      m_tasks[idx].status = QStringLiteral("paused");
      m_tasks[idx].message = QStringLiteral("已暂停");
      emit tasksChanged();
    }
    return;
  }
  if (job) return; // image/document jobs run on the UI thread and cannot be suspended
  if (m_tasks[idx].status == "queued") {
    m_tasks[idx].status = QStringLiteral("paused");
    m_tasks[idx].message = QStringLiteral("已暂停");
    emit tasksChanged();
  }
}

void TaskQueueManager::resumeTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0 || m_tasks[idx].status != "paused") return;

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
  if (idx < 0) return;

  Job *job = jobFor(id);
  if (job) {
    if (!job->process) return; // synchronous jobs cannot be interrupted
    job->cancelRequested = true;
    // Resume first if paused so the OS delivers termination immediately
    if (job->paused) {
      setProcessSuspended(job->process->processId(), false);
      job->paused = false;
    }
    job->process->kill();
    return;
  }

  if (m_tasks[idx].status == "queued" || m_tasks[idx].status == "conflict" ||
      m_tasks[idx].status == "paused") {
    m_tasks[idx].status = QStringLiteral("cancelled");
    m_tasks[idx].message = QStringLiteral("已取消");
    emit tasksChanged();
  }
}

void TaskQueueManager::removeTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0 || jobFor(id)) return;
  m_tasks.removeAt(idx);
  emit tasksChanged();
}

void TaskQueueManager::clearFinished() {
  for (int i = m_tasks.size() - 1; i >= 0; --i) {
    const QString &st = m_tasks[i].status;
    if (st == "completed" || st == "failed" || st == "cancelled") {
      m_tasks.removeAt(i);
    }
  }
  emit tasksChanged();
}

void TaskQueueManager::processNext() {
  // Fill the concurrency window (bounded by the user setting) with queued work.
  while (m_jobs.size() < m_maxConcurrency) {
    int nextIdx = -1;
    for (int i = 0; i < m_tasks.size(); ++i) {
      if (m_tasks[i].status == QStringLiteral("queued")) {
        nextIdx = i;
        break;
      }
    }
    if (nextIdx < 0) break;

    QueueTask &task = m_tasks[nextIdx];
    auto *job = new Job;
    job->taskId = task.id;
    m_jobs.insert(task.id, job);
    task.status = QStringLiteral("running");
    task.progress = 0.0;
    emit tasksChanged();
    emit runningProgressChanged();
    dispatchTask(job, task);
  }
}

void TaskQueueManager::dispatchTask(Job *job, QueueTask &task) {
  if (task.category == QStringLiteral("media")) {
    startProcess(job, task);
    return;
  }

  const int taskId = job->taskId;
  if (task.category == QStringLiteral("image")) {
    QTimer::singleShot(15, this, [this, taskId]() {
      Job *job = jobFor(taskId);
      QueueTask *task = taskAt(taskId);
      if (!job || !task) return;
      const bool ok = m_image && m_image->exportImage(task->payloadOpts);
      finishJob(job, ok, m_image ? m_image->lastMessage() : QString());
    });
  } else if (task.category == QStringLiteral("doc")) {
    QTimer::singleShot(15, this, [this, taskId]() {
      Job *job = jobFor(taskId);
      QueueTask *task = taskAt(taskId);
      if (!job || !task) return;
      const QVariantMap res =
          m_doc ? m_doc->convertDocument(task->inputPath, task->outputPath, task->payloadOpts)
                : QVariantMap();
      finishJob(job, res.value("ok").toBool(), res.value("message").toString());
    });
  } else {
    finishJob(job, false, QStringLiteral("未知任务类型"));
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

  job->process = new QProcess(this);
  const int taskId = job->taskId;
  connect(job->process, &QProcess::readyReadStandardOutput, this,
          [this, taskId]() { handleJobStdout(taskId); });
  connect(job->process, &QProcess::readyReadStandardError, this,
          [this, taskId]() { handleJobStderr(taskId); });
  connect(job->process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, taskId](int exitCode, QProcess::ExitStatus exitStatus) {
            handleJobFinished(taskId, exitCode, exitStatus);
          });
  connect(job->process, &QProcess::errorOccurred, this,
          [this, taskId](QProcess::ProcessError error) { handleJobError(taskId, error); });

  QStringList execArgs;
  execArgs << QStringLiteral("-progress") << QStringLiteral("pipe:1")
           << QStringLiteral("-nostats")
           << task.ffmpegArgs;

  const QString prio = task.cpuPriority;
  if (prio == QLatin1String("low") || prio == QLatin1String("idle")) {
    connect(job->process, &QProcess::started, this, [this, taskId, prio]() {
      Job *startedJob = jobFor(taskId);
      if (startedJob && startedJob->process) {
        applyProcessPriority(startedJob->process->processId(), prio);
      }
    });
  }

  const QString bin = m_ffmpeg ? m_ffmpeg->ffmpegPath() : QStringLiteral("ffmpeg");
  task.log = QStringLiteral("> %1\n").arg(m_ffmpeg ? m_ffmpeg->formatCommand(task.ffmpegArgs) : bin);
  job->process->start(bin, execArgs);
}

void TaskQueueManager::finishJob(Job *job, bool ok, const QString &message, bool cancelled) {
  if (!job) return;
  const int taskId = job->taskId;
  const int idx = findTaskIndex(taskId);
  QString outPath;
  QString msg = message;

  if (idx >= 0) {
    QueueTask &task = m_tasks[idx];
    outPath = task.outputPath;
    if (cancelled) {
      task.status = QStringLiteral("cancelled");
      task.message = QStringLiteral("已取消");
      if (!outPath.isEmpty() && outPath != task.inputPath) {
        const QFileInfo fi(outPath);
        if (fi.exists() && fi.isFile()) QFile::remove(outPath);
      }
    } else if (ok) {
      task.progress = 1.0;
      task.status = QStringLiteral("completed");
      task.message = message.isEmpty() ? QStringLiteral("处理完成") : message;
      m_lastCompletedOutput = task.outputPath;
    } else {
      task.status = QStringLiteral("failed");
      task.message = message.isEmpty() ? QStringLiteral("处理失败") : message;
      if (!outPath.isEmpty() && outPath != task.inputPath) {
        const QFileInfo fi(outPath);
        if (fi.exists() && fi.isFile()) QFile::remove(outPath);
      }
    }
    msg = task.message;
  }

  m_jobs.remove(taskId);
  if (job->process) {
    QObject::disconnect(job->process, nullptr, this, nullptr);
    job->process->deleteLater();
  }
  delete job;

  emit tasksChanged();
  emit runningProgressChanged();
  emit taskCompleted(taskId, ok, outPath, msg);
  processNext();
}

void TaskQueueManager::applyProcessPriority(qint64 pid, const QString &priority) {
  if (pid <= 0 || priority == QLatin1String("normal")) return;
#if defined(Q_OS_WIN)
  HANDLE hProc = OpenProcess(PROCESS_SET_INFORMATION, FALSE, static_cast<DWORD>(pid));
  if (hProc) {
    const DWORD cls = (priority == QLatin1String("idle"))
                          ? IDLE_PRIORITY_CLASS
                          : BELOW_NORMAL_PRIORITY_CLASS;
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
  if (parts.size() != 3) return -1.0;
  bool ok1 = false, ok2 = false, ok3 = false;
  const double h = parts[0].toDouble(&ok1);
  const double m = parts[1].toDouble(&ok2);
  const double s = parts[2].toDouble(&ok3);
  if (!ok1 || !ok2 || !ok3 || h < 0 || m < 0 || s < 0) return -1.0;
  return h * 3600.0 + m * 60.0 + s;
}

void TaskQueueManager::handleJobStdout(int taskId) {
  Job *job = jobFor(taskId);
  if (!job || !job->process) return;
  QueueTask *task = taskAt(taskId);
  if (!task) return;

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
      if (ok && f >= 0) job->lastFrame = f;
    } else if (line.startsWith(QStringLiteral("fps="))) {
      const QString v = line.mid(4).trimmed();
      if (!v.isEmpty() && v != QLatin1String("N/A")) job->lastFps = v;
    } else if (line.startsWith(QStringLiteral("speed="))) {
      const QString v = line.mid(6).trimmed();
      if (!v.isEmpty() && v != QLatin1String("N/A")) job->lastSpeed = v;
    } else if (line.startsWith(QStringLiteral("out_time_us="))) {
      bool ok = false;
      const qint64 us = line.mid(12).trimmed().toLongLong(&ok);
      if (ok && us >= 0) outSec = static_cast<double>(us) / 1000000.0;
    } else if (line.startsWith(QStringLiteral("out_time_ms="))) {
      bool ok = false;
      const qint64 us = line.mid(12).trimmed().toLongLong(&ok);
      if (ok && us >= 0) outSec = static_cast<double>(us) / 1000000.0;
    } else if (line.startsWith(QStringLiteral("out_time="))) {
      outSec = parseHmsToSec(line.mid(9));
    } else if (line == QStringLiteral("progress=continue") ||
               line == QStringLiteral("progress=end")) {
      QStringList parts;
      if (job->lastFrame > 0) parts << QStringLiteral("%1f").arg(job->lastFrame);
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
          if (sNum.endsWith('x', Qt::CaseInsensitive)) sNum.chop(1);
          bool okSpd = false;
          const double spd = sNum.trimmed().toDouble(&okSpd);
          if (okSpd && spd > 0.0005 && job->lastOutSec > 0.0) {
            etaSec = remainMedia / spd;
          }
        }
        if (etaSec < 0.0 && task->progress > 0.005 && job->timer.isValid()) {
          const double elapsedSec = qMax(
              0.0, static_cast<double>(job->timer.elapsed() - job->pausedAccumMs) / 1000.0);
          if (elapsedSec >= 1.0) {
            etaSec = elapsedSec * (1.0 - task->progress) / task->progress;
          }
        }
        if (etaSec >= 0.0 && etaSec < 86400.0 * 7.0) {
          const qint64 secs = static_cast<qint64>(qRound(etaSec));
          if (secs < 60) {
            nextEta = QStringLiteral("%1s").arg(secs);
          } else if (secs < 3600) {
            nextEta = QStringLiteral("%1:%2")
                          .arg(secs / 60, 2, 10, QLatin1Char('0'))
                          .arg(secs % 60, 2, 10, QLatin1Char('0'));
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
      if (outSec > job->lastOutSec) job->lastOutSec = outSec;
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
  if (progressUpdated && taskId == primaryTaskId()) emit runningProgressChanged();
}

void TaskQueueManager::handleJobStderr(int taskId) {
  Job *job = jobFor(taskId);
  if (!job || !job->process) return;
  QueueTask *task = taskAt(taskId);
  if (!task) return;
  const QString chunk = QString::fromUtf8(job->process->readAllStandardError());
  if (!chunk.isEmpty()) {
    task->log += chunk;
    if (task->log.size() > 49152) {
      task->log = task->log.right(32768);
    }
    // Fallback: if probeMedia couldn't determine duration (common on WebM/AVI), parse FFmpeg stderr Duration: HH:MM:SS.xx
    if (task->durationSec <= 0.05) {
      static const QRegularExpression durRe(
          QStringLiteral("Duration:\\s*(\\d+:\\d+:\\d+(?:\\.\\d+)?)"));
      const QRegularExpressionMatch m = durRe.match(chunk);
      if (m.hasMatch()) {
        const double d = parseHmsToSec(m.captured(1));
        if (d > 0.05) task->durationSec = d;
      }
    }
    ++m_logRevision;
    emit logRevisionChanged();
  }
}

void TaskQueueManager::handleJobFinished(int taskId, int exitCode,
                                           QProcess::ExitStatus exitStatus) {
  Job *job = jobFor(taskId);
  if (!job) return; // already finalized (e.g. cancelled)
  QueueTask *task = taskAt(taskId);
  if (!task) {
    finishJob(job, false, QString());
    return;
  }

  if (job->cancelRequested) {
    finishJob(job, false, QString(), true);
    return;
  }

  if (exitStatus == QProcess::NormalExit && exitCode == 0) {
    finishJob(job, true, QStringLiteral("处理完成"));
    return;
  }

  QString errDetail;
  const QStringList logLines = task->log.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  for (int li = logLines.size() - 1; li >= 0; --li) {
    const QString line = logLines.at(li).trimmed();
    const QString low = line.toLower();
    if (low.contains(QStringLiteral("error")) || low.contains(QStringLiteral("invalid")) ||
        low.contains(QStringLiteral("does not support")) || low.contains(QStringLiteral("not supported")) ||
        low.contains(QStringLiteral("not divisible")) || low.contains(QStringLiteral("could not")) ||
        low.contains(QStringLiteral("failed"))) {
      errDetail = line.left(120);
      break;
    }
  }
  finishJob(job, false,
            errDetail.isEmpty() ? QStringLiteral("FFmpeg 执行失败")
                                : QStringLiteral("FFmpeg 执行失败: %1").arg(errDetail));
}

void TaskQueueManager::handleJobError(int taskId, QProcess::ProcessError error) {
  Job *job = jobFor(taskId);
  if (!job) return;
  if (job->cancelRequested) return; // kill() emits Crashed, finished() finalizes it
  if (error != QProcess::FailedToStart) return; // crashed processes still emit finished()
  const QString msg = job->process
                          ? QStringLiteral("进程启动失败: %1").arg(job->process->errorString())
                          : QStringLiteral("进程启动失败");
  finishJob(job, false, msg);
}

} // namespace FFChan
