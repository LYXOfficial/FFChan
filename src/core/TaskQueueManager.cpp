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

namespace {
// History is a convenience log, not a database: bound both the number of rows
// and the total log bytes so a long session cannot grow it without limit.
constexpr int kMaxHistoryTasks = 200;
constexpr int kMaxHistoryLogBytes = 2 * 1024 * 1024;
constexpr int kMaxTaskLogBytes = 8192;
} // namespace

#if defined(Q_OS_WIN)
#include <windows.h>
#include <tlhelp32.h>
#else
#include <csignal>
#include <sys/resource.h>
#endif

namespace FFChan {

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

void TaskQueueManager::initHistory(const QString &path, bool enabled) {
  m_historyPath = path;
  m_historyEnabled = enabled;
  if (enabled)
    loadHistory();
}

void TaskQueueManager::scheduleSaveHistory() {
  if (m_loadingHistory)
    return; // loading history must not immediately rewrite it
  if (m_historyEnabled && m_saveTimer)
    m_saveTimer->start();
}

void TaskQueueManager::setHistoryEnabled(bool enabled) {
  if (m_historyEnabled == enabled)
    return;
  m_historyEnabled = enabled;
  if (enabled) {
    saveHistory();
  } else {
    if (m_saveTimer)
      m_saveTimer->stop();
    if (!m_historyPath.isEmpty())
      QFile::remove(m_historyPath);
  }
}

void TaskQueueManager::saveHistory() {
  if (!m_historyEnabled || m_historyPath.isEmpty())
    return;

  // Bound the number of stored rows (newest first for log budgeting) and the
  // total log bytes so the file cannot grow without limit.
  const int firstIndex = qMax(0, m_tasks.size() - kMaxHistoryTasks);
  QVector<QString> logs(m_tasks.size());
  int logBudget = kMaxHistoryLogBytes;
  for (int i = m_tasks.size() - 1; i >= firstIndex; --i) {
    const QString tail = tailUtf8(m_tasks[i].log, kMaxTaskLogBytes);
    const int bytes = tail.toUtf8().size();
    if (bytes <= logBudget) {
      logs[i] = tail;
      logBudget -= bytes;
    }
  }

  QJsonArray arr;
  for (int i = firstIndex; i < m_tasks.size(); ++i) {
    const QueueTask &t = m_tasks[i];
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
    o["log"] = logs.value(i);
    o["createdAt"] = t.createdAt;
    o["cpuPriority"] = t.cpuPriority;
    o["ffmpegArgs"] = QJsonArray::fromStringList(t.ffmpegArgs);
    o["payloadOpts"] = QJsonObject::fromVariantMap(t.payloadOpts);
    arr.append(o);
  }
  QJsonObject root;
  root["version"] = 1;
  root["tasks"] = arr;
  QSaveFile f(m_historyPath);
  if (!f.open(QIODevice::WriteOnly)) {
    qWarning() << "TaskQueueManager: cannot open history file" << m_historyPath;
    return;
  }
  f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
  if (!f.commit()) {
    qWarning() << "TaskQueueManager: failed to commit history file" << m_historyPath;
  }
}

bool TaskQueueManager::backupCorruptHistory() {
  if (m_historyPath.isEmpty())
    return false;
  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
  const QString backup = QStringLiteral("%1.bad-%2").arg(m_historyPath, stamp);
  if (QFile::rename(m_historyPath, backup)) {
    qWarning() << "TaskQueueManager: corrupt history backed up to" << backup;
    return true;
  }
  if (QFile::copy(m_historyPath, backup) && QFile::remove(m_historyPath)) {
    qWarning() << "TaskQueueManager: corrupt history backed up to" << backup;
    return true;
  }
  qWarning() << "TaskQueueManager: corrupt history could not be backed up" << m_historyPath;
  return false;
}

void TaskQueueManager::loadHistory() {
  if (m_historyPath.isEmpty())
    return;
  QFile f(m_historyPath);
  if (!f.open(QIODevice::ReadOnly))
    return;
  const QByteArray data = f.readAll();
  f.close();

  QJsonParseError parseError{};
  const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
  const bool looksValid = parseError.error == QJsonParseError::NoError && doc.isObject() &&
                          doc.object().value(QStringLiteral("tasks")).isArray();
  if (!looksValid) {
    // Never silently rewrite a malformed file: preserve it for recovery, then
    // let the next save create a fresh one.
    // Only drop the original when a recovery copy exists; otherwise leave it
    // in place so the user can still recover it manually.
    backupCorruptHistory();
    return;
  }

  const QJsonArray arr = doc.object().value(QStringLiteral("tasks")).toArray();
  const QStringList validCategories{QStringLiteral("media"), QStringLiteral("image"), QStringLiteral("doc")};
  const QStringList validStatuses{QStringLiteral("queued"),    QStringLiteral("running"), QStringLiteral("paused"),
                                  QStringLiteral("completed"), QStringLiteral("failed"),  QStringLiteral("cancelled"),
                                  QStringLiteral("conflict")};
  const QStringList validPriorities{QStringLiteral("normal"), QStringLiteral("low"), QStringLiteral("idle")};

  m_loadingHistory = true;
  for (const auto &v : arr) {
    const QJsonObject o = v.toObject();
    QueueTask t;
    t.id = o["id"].toInt();
    if (t.id <= 0 || findTaskIndex(t.id) >= 0)
      continue;
    t.title = o["title"].toString();
    t.category = o["category"].toString();
    if (!validCategories.contains(t.category)) {
      t.category = QStringLiteral("media");
      t.status = QStringLiteral("failed");
      t.message = QStringLiteral("任务类型无效，无法重跑");
    }
    t.inputPath = o["inputPath"].toString();
    t.outputPath = o["outputPath"].toString();
    t.status = o["status"].toString();
    if (!validStatuses.contains(t.status))
      t.status = QStringLiteral("failed");
    if (t.status == "queued" || t.status == "running" || t.status == "paused" || t.status == "conflict") {
      t.status = QStringLiteral("cancelled");
      if (t.message.isEmpty())
        t.message = QStringLiteral("已中断");
    }
    t.progress = t.status == "completed" ? 1.0 : 0.0;
    t.durationSec = o["durationSec"].toDouble();
    t.message = o["message"].toString();
    t.log = o["log"].toString();
    t.createdAt = o["createdAt"].toString();
    t.cpuPriority = o["cpuPriority"].toString();
    if (!validPriorities.contains(t.cpuPriority))
      t.cpuPriority = QStringLiteral("normal");
    for (const auto &a : o["ffmpegArgs"].toArray())
      t.ffmpegArgs << a.toString();
    t.payloadOpts = o["payloadOpts"].toObject().toVariantMap();
    // Historical tasks never own a live temp file.
    t.writePath.clear();
    m_tasks.append(t);
    m_nextId = qMax(m_nextId, t.id + 1);
  }
  emit tasksChanged();
  m_loadingHistory = false;
}

void TaskQueueManager::setOverwriteWarnEnabled(bool enabled) {
  if (m_overwriteWarnEnabled == enabled)
    return;
  m_overwriteWarnEnabled = enabled;
  if (enabled)
    return;
  // Turning the warning off must also unblock tasks that are only waiting on a
  // disk-file conflict; queue-duplicate conflicts stay (two jobs writing the
  // same path would silently clobber each other).
  bool changed = false;
  for (QueueTask &task : m_tasks) {
    if (task.status != QStringLiteral("conflict"))
      continue;
    if (task.conflictReason == QStringLiteral("queue"))
      continue;
    task.status = QStringLiteral("queued");
    task.conflictReason.clear();
    task.message.clear();
    changed = true;
  }
  if (changed) {
    emit tasksChanged();
    processNext();
  }
}

QString TaskQueueManager::normalizePath(const QString &path) {
  if (path.isEmpty())
    return QString();
  const QFileInfo info(path);
  QString normalized = info.exists() ? info.canonicalFilePath() : QString();
  if (normalized.isEmpty())
    normalized = QDir::cleanPath(info.absoluteFilePath());
  if (normalized.isEmpty())
    normalized = QDir::cleanPath(path);
#if defined(Q_OS_WIN)
  normalized = normalized.toLower();
#endif
  return normalized;
}

QString TaskQueueManager::tailUtf8(const QString &text, int maxBytes) {
  if (maxBytes <= 0 || text.isEmpty())
    return QString();
  const QByteArray bytes = text.toUtf8();
  if (bytes.size() <= maxBytes)
    return text;
  int start = bytes.size() - maxBytes;
  // Do not start in the middle of a multi-byte UTF-8 sequence.
  while (start < bytes.size()) {
    const quint8 byte = static_cast<quint8>(bytes.at(start));
    if ((byte & 0xC0u) != 0x80u)
      break;
    ++start;
  }
  return QString::fromUtf8(bytes.constData() + start, bytes.size() - start);
}

bool TaskQueueManager::isDirectoryOutput(const QueueTask &task) const {
  if (task.outputPath.isEmpty())
    return false;
  if (QFileInfo(task.outputPath).isDir())
    return true;
  // Batch frame export: the queue-level "output" is a directory, while the
  // final ffmpeg argument is the <dir>/<prefix>_%04d.<ext> pattern inside it.
  if (task.category == QStringLiteral("media") && !task.ffmpegArgs.isEmpty() &&
      normalizePath(task.ffmpegArgs.last()) != normalizePath(task.outputPath)) {
    return true;
  }
  return false;
}

bool TaskQueueManager::isSingleFileOutput(const QueueTask &task) const {
  // Process-backed image jobs (conversion-only large sources) use the same
  // same-directory temp + atomic rename contract as media jobs.
  const bool processBacked =
      task.category == QStringLiteral("media") ||
      (task.category == QStringLiteral("image") && !task.ffmpegArgs.isEmpty());
  if (!processBacked || task.outputPath.isEmpty() || task.ffmpegArgs.isEmpty()) {
    return false;
  }
  const QString suffix = QFileInfo(task.outputPath).suffix().toLower();
  // HLS playlists spawn a whole directory of segment files.
  if (suffix == QLatin1String("m3u8") || suffix == QLatin1String("m3u"))
    return false;
  if (isDirectoryOutput(task))
    return false;
  return normalizePath(task.ffmpegArgs.last()) == normalizePath(task.outputPath);
}

QString TaskQueueManager::computeWritePath(const QueueTask &task) const {
  if (!isSingleFileOutput(task))
    return QString();
  const QFileInfo info(task.outputPath);
  const QString suffix = info.suffix();
  QString name = QStringLiteral(".%1.ffchan-tmp-%2").arg(info.completeBaseName()).arg(task.id);
  if (!suffix.isEmpty())
    name += QLatin1Char('.') + suffix;
  return info.dir().filePath(name);
}

void TaskQueueManager::resetOutputState(QueueTask &task) {
  const QFileInfo info(task.outputPath);
  task.outputExistedBefore = info.exists() && info.isFile();
  task.outputSizeBefore = task.outputExistedBefore ? info.size() : 0;
  task.outputMtimeBefore = task.outputExistedBefore ? info.lastModified().toMSecsSinceEpoch() : 0;
  task.writePath = computeWritePath(task);
}

void TaskQueueManager::reserveOutputPath(const QueueTask &task) {
  if (task.outputPath.isEmpty())
    return;
  const QString key = normalizePath(task.outputPath);
  if (key.isEmpty())
    return;
  ++m_reservedPaths[key];
}

void TaskQueueManager::releaseOutputPath(const QueueTask &task) {
  if (task.outputPath.isEmpty())
    return;
  const QString key = normalizePath(task.outputPath);
  auto it = m_reservedPaths.find(key);
  if (it == m_reservedPaths.end())
    return;
  if (--it.value() <= 0)
    m_reservedPaths.erase(it);
}

bool TaskQueueManager::hasFileConflict(const QueueTask &task) const {
  if (task.outputPath.isEmpty())
    return false;
  const QString key = normalizePath(task.outputPath);
  if (m_reservedPaths.value(key, 0) > 0)
    return true; // another queued/running task owns it
  if (!m_overwriteWarnEnabled)
    return false;
  const QFileInfo fi(task.outputPath);
  return fi.exists() && fi.isFile();
}

QString TaskQueueManager::makeUniqueOutputPath(const QString &outputPath) const {
  const QFileInfo fi(outputPath);
  const QDir dir = fi.dir();
  const QString base = fi.completeBaseName();
  const QString ext = fi.suffix();
  for (int i = 1; i < 10000; ++i) {
    const QString name = ext.isEmpty() ? QStringLiteral("%1 (%2)").arg(base).arg(i)
                                       : QStringLiteral("%1 (%2).%3").arg(base).arg(i).arg(ext);
    const QString candidate = QDir::fromNativeSeparators(dir.filePath(name));
    // Both the filesystem and the reservation table must be free: a previous
    // rename may have picked this name for a task that has not written yet.
    if (QFileInfo::exists(candidate))
      continue;
    if (m_reservedPaths.value(normalizePath(candidate), 0) > 0)
      continue;
    return candidate;
  }
  return outputPath;
}

void TaskQueueManager::updateTaskOutputPath(QueueTask &task, const QString &newPath) {
  task.outputPath = newPath;
  if (!task.ffmpegArgs.isEmpty()) {
    task.ffmpegArgs.last() = newPath;
  } else if (task.category == QStringLiteral("image") || task.category == QStringLiteral("doc")) {
    task.payloadOpts[QStringLiteral("outputPath")] = newPath;
  }
  resetOutputState(task);
}

void TaskQueueManager::resolveConflict(int id, const QString &action, const QString &newPath) {
  const int idx = findTaskIndex(id);
  if (idx < 0)
    return;
  QueueTask &t = m_tasks[idx];
  if (t.status != QStringLiteral("conflict"))
    return;

  if (action == QStringLiteral("overwrite") || action == QStringLiteral("continue")) {
    t.status = QStringLiteral("queued");
    t.conflictReason.clear();
    t.message.clear();
    resetOutputState(t);
  } else if (action == QStringLiteral("rename")) {
    const QString unique = makeUniqueOutputPath(t.outputPath);
    releaseOutputPath(t);
    updateTaskOutputPath(t, unique);
    reserveOutputPath(t);
    t.status = QStringLiteral("queued");
    t.conflictReason.clear();
    t.message.clear();
  } else if (action == QStringLiteral("reselect")) {
    if (newPath.isEmpty())
      return;
    releaseOutputPath(t);
    updateTaskOutputPath(t, newPath);
    // Check before reserving the new path so our own reservation is not
    // mistaken for a conflict.
    if (hasFileConflict(t)) {
      t.status = QStringLiteral("conflict");
      t.conflictReason =
          m_reservedPaths.value(normalizePath(t.outputPath), 0) > 0 ? QStringLiteral("queue") : QStringLiteral("file");
      t.message = t.conflictReason == QStringLiteral("queue") ? QStringLiteral("队列中已有使用同一输出路径的任务")
                                                              : QStringLiteral("目标文件已存在");
    } else {
      t.status = QStringLiteral("queued");
      t.conflictReason.clear();
      t.message.clear();
    }
    reserveOutputPath(t);
  } else {
    return;
  }

  emit tasksChanged();
  processNext();
}

void TaskQueueManager::resolveAllConflicts(const QString &action) {
  QString mode;
  if (action == QStringLiteral("replace") || action == QStringLiteral("overwrite") ||
      action == QStringLiteral("continue")) {
    mode = QStringLiteral("replace");
  } else if (action == QStringLiteral("rename")) {
    mode = QStringLiteral("rename");
  } else if (action == QStringLiteral("skip")) {
    mode = QStringLiteral("skip");
  } else {
    return;
  }

  int resolved = 0;
  for (QueueTask &t : m_tasks) {
    if (t.status != QStringLiteral("conflict"))
      continue;
    ++resolved;
    if (mode == QStringLiteral("skip")) {
      t.status = QStringLiteral("cancelled");
      t.message = QStringLiteral("已跳过");
      t.conflictReason.clear();
      releaseOutputPath(t);
    } else if (mode == QStringLiteral("rename")) {
      const QString unique = makeUniqueOutputPath(t.outputPath);
      releaseOutputPath(t);
      updateTaskOutputPath(t, unique);
      reserveOutputPath(t);
      t.status = QStringLiteral("queued");
      t.conflictReason.clear();
      t.message.clear();
    } else {
      t.status = QStringLiteral("queued");
      t.conflictReason.clear();
      t.message.clear();
      resetOutputState(t);
    }
  }
  if (resolved <= 0)
    return;
  // One emit + one scheduler pass: resolving N conflicts must never deadlock or
  // rebuild the QML delegates N times.
  emit tasksChanged();
  emit conflictsResolved(resolved);
  processNext();
}

int TaskQueueManager::conflictCount() const {
  int count = 0;
  for (const QueueTask &t : m_tasks) {
    if (t.status == QStringLiteral("conflict"))
      ++count;
  }
  return count;
}

QString TaskQueueManager::taskErrorMessage(int id) const {
  const int idx = findTaskIndex(id);
  return idx >= 0 ? m_tasks[idx].message : QString();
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
    t.message = QStringLiteral("源文件不存在，无法重跑");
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
  resetOutputState(t);
  if (hasFileConflict(t)) {
    t.status = QStringLiteral("conflict");
    t.conflictReason =
        m_reservedPaths.value(normalizePath(t.outputPath), 0) > 0 ? QStringLiteral("queue") : QStringLiteral("file");
    t.message = t.conflictReason == QStringLiteral("queue") ? QStringLiteral("队列中已有使用同一输出路径的任务")
                                                            : QStringLiteral("目标文件已存在");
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
  // truncate the source file before it can be read.
  if (!task.inputPath.isEmpty() && !task.outputPath.isEmpty() &&
      normalizePath(task.inputPath) == normalizePath(task.outputPath)) {
    task.status = QStringLiteral("failed");
    task.message = QStringLiteral("输出路径与输入文件相同，已拒绝执行");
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
    task.message = ownedByQueue ? QStringLiteral("队列中已有使用同一输出路径的任务") : QStringLiteral("目标文件已存在");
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

int TaskQueueManager::enqueueImageFfmpegTask(const QString &title, const QString &inputPath,
                                             const QString &outputPath, const QStringList &arguments) {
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
      m_tasks[idx].message = QStringLiteral("已暂停");
      emit tasksChanged();
    }
    return;
  }
  if (job)
    return; // image/document workers cannot be suspended once dispatched
  if (m_tasks[idx].status == "queued") {
    m_tasks[idx].status = QStringLiteral("paused");
    m_tasks[idx].message = QStringLiteral("已暂停");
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
      m_tasks[idx].message = QStringLiteral("已取消");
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
    m_tasks[idx].message = QStringLiteral("已取消");
    releaseOutputPath(m_tasks[idx]);
    emit tasksChanged();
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
      finishJob(job, false, QStringLiteral("图片服务不可用"));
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
      finishJob(job, false, QStringLiteral("文档服务不可用"));
      return;
    }
    const QString inPath = task.inputPath;
    const QString outPath = task.outputPath;
    const QVariantMap opts = task.payloadOpts;
    DocumentService *docSvc = m_doc;
    job->timer.start();
    job->placebo = true;
    if (!m_placeboTimer->isActive())
      m_placeboTimer->start();
    m_workerPool.start([this, taskId, docSvc, inPath, outPath, opts]() {
      if (m_shuttingDown.load())
        return;
      const QVariantMap res = docSvc->convertDocument(inPath, outPath, opts);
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
  } else {
    finishJob(job, false, QStringLiteral("未知任务类型"));
  }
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
    // Ease toward, but never reach, 20%: fast initial movement then a slow crawl.
    const double seconds = job->timer.elapsed() / 1000.0;
    const double placeboProgress = 0.2 * (1.0 - std::exp(-seconds / 1.6));
    if (placeboProgress > task.progress) {
      task.progress = qMin(placeboProgress, 0.2);
      changed = true;
    }
  }
  if (changed)
    emit runningProgressChanged();
  if (!anyPlacebo)
    m_placeboTimer->stop();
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
  // time; workers must not read the global settings/QSettings store.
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
      task.message = message.isEmpty() ? QStringLiteral("处理完成") : message;
      m_lastCompletedOutput = task.outputPath;
    } else if (cancelled) {
      task.status = QStringLiteral("cancelled");
      task.message = QStringLiteral("已取消");
      cleanupRunArtifacts(task);
    } else {
      task.status = QStringLiteral("failed");
      QString reason = msg.isEmpty() ? QStringLiteral("处理失败") : msg;
      // Document/image services report the engine/failure in their own message;
      // if that is missing, fall back to the tail of their log so the user gets
      // the real reason (never truncated here).
      if (task.category != QStringLiteral("media") && !task.log.isEmpty()) {
        const QString tail = lastLogLines(task.log, 3);
        if (!tail.isEmpty() && !reason.contains(tail.left(40)))
          reason += QLatin1Char('\n') + tail;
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

bool TaskQueueManager::commitOutput(QueueTask &task, QString *error) {
  // Multi-file outputs (HLS, batch frame dirs) are written in place by ffmpeg
  // and cannot be renamed atomically.
  if (task.writePath.isEmpty())
    return true;

  const QFileInfo temp(task.writePath);
  if (!temp.exists() || !temp.isFile() || temp.size() <= 0) {
    if (temp.exists())
      QFile::remove(task.writePath);
    task.writePath.clear();
    if (error)
      *error = QStringLiteral("输出文件未生成");
    return false;
  }

  // Replace the user's target only after the new file is complete. This is the
  // documented "overwrite" semantics; a failure/cancel path never reaches here
  // and therefore never deletes a pre-existing file.
  // POSIX rename replaces atomically; Windows refuses to overwrite, so remove
  // the old file only as a fallback and retry the rename.
  if (!QFile::rename(task.writePath, task.outputPath)) {
    const bool removed = QFileInfo::exists(task.outputPath) && QFile::remove(task.outputPath);
    if (removed && QFile::rename(task.writePath, task.outputPath)) {
      task.writePath.clear();
      return true;
    }
    // Same directory, so a rename should always work; fall back to copy.
    if (!QFile::copy(task.writePath, task.outputPath)) {
      QFile::remove(task.writePath);
      task.writePath.clear();
      if (error)
        *error = QStringLiteral("无法写入输出文件");
      return false;
    }
    QFile::remove(task.writePath);
  }
  task.writePath.clear();
  return true;
}

void TaskQueueManager::cleanupRunArtifacts(QueueTask &task) {
  // Always remove our own temp file, never the final output path.
  if (!task.writePath.isEmpty()) {
    if (QFileInfo(task.writePath).isFile())
      QFile::remove(task.writePath);
    task.writePath.clear();
    return;
  }
  // Services that write the final path directly (image/document): only delete a
  // file this run actually created, and never a pre-existing user file or a
  // multi-file/directory output.
  if (task.outputPath.isEmpty() || task.outputExistedBefore)
    return;
  if (isDirectoryOutput(task))
    return;
  if (task.category == QStringLiteral("media") && !isSingleFileOutput(task))
    return;
  const QFileInfo info(task.outputPath);
  if (info.isFile())
    QFile::remove(task.outputPath);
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
    finishJob(job, true, QStringLiteral("处理完成"));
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
  QString message = QStringLiteral("FFmpeg 执行失败（退出码 %1）").arg(exitCode);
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
  const QString msg = job->process ? QStringLiteral("进程启动失败: %1").arg(job->process->errorString())
                                   : QStringLiteral("进程启动失败");
  finishJob(job, false, msg);
}

} // namespace FFChan
