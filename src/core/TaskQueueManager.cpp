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
  if (m_process && m_process->state() != QProcess::NotRunning) {
    if (m_paused) setProcessSuspended(m_process->processId(), false);
    m_process->kill();
    m_process->waitForFinished(500);
  }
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

double TaskQueueManager::currentProgress() const {
  const int idx = findTaskIndex(m_runningTaskId);
  return idx >= 0 ? m_tasks[idx].progress : 0.0;
}

QString TaskQueueManager::currentTitle() const {
  const int idx = findTaskIndex(m_runningTaskId);
  return idx >= 0 ? m_tasks[idx].title : QString();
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

  if (m_tasks[idx].status == "running" && m_runningTaskId == id && m_process) {
    if (setProcessSuspended(m_process->processId(), true)) {
      m_paused = true;
      if (m_taskTimer.isValid()) m_pauseStartMs = m_taskTimer.elapsed();
      m_tasks[idx].status = QStringLiteral("paused");
      m_tasks[idx].message = QStringLiteral("已暂停");
      emit tasksChanged();
    }
  } else if (m_tasks[idx].status == "queued") {
    m_tasks[idx].status = QStringLiteral("paused");
    m_tasks[idx].message = QStringLiteral("已暂停");
    emit tasksChanged();
  }
}

void TaskQueueManager::resumeTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0 || m_tasks[idx].status != "paused") return;

  if (m_runningTaskId == id && m_process) {
    if (setProcessSuspended(m_process->processId(), false)) {
      m_paused = false;
      if (m_taskTimer.isValid() && m_pauseStartMs >= 0) {
        m_pausedAccumMs += qMax<qint64>(0, m_taskTimer.elapsed() - m_pauseStartMs);
        m_pauseStartMs = -1;
      }
      m_tasks[idx].status = QStringLiteral("running");
      m_tasks[idx].message.clear();
      emit tasksChanged();
    }
  } else {
    m_tasks[idx].status = QStringLiteral("queued");
    m_tasks[idx].message.clear();
    emit tasksChanged();
    processNext();
  }
}

void TaskQueueManager::cancelTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0) return;

  if (m_tasks[idx].status == "queued" || m_tasks[idx].status == "conflict" ||
      (m_tasks[idx].status == "paused" && m_runningTaskId != id)) {
    m_tasks[idx].status = QStringLiteral("cancelled");
    m_tasks[idx].message = QStringLiteral("已取消");
    emit tasksChanged();
    return;
  }

  if (m_runningTaskId == id && m_process) {
    m_cancelRequested = true;
    // Resume first if paused so OS delivers termination immediately, then kill cleanly without lag
    if (m_paused) {
      setProcessSuspended(m_process->processId(), false);
      m_paused = false;
    }
    m_process->kill();
  }
}

void TaskQueueManager::removeTask(int id) {
  const int idx = findTaskIndex(id);
  if (idx < 0 || m_tasks[idx].status == "running" || (m_tasks[idx].status == "paused" && m_runningTaskId == id)) {
    return;
  }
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
  if (m_runningTaskId > 0) return;

  int nextIdx = -1;
  for (int i = 0; i < m_tasks.size(); ++i) {
    if (m_tasks[i].status == "queued") {
      nextIdx = i;
      break;
    }
  }
  if (nextIdx < 0) return;

  QueueTask &task = m_tasks[nextIdx];
  task.status = QStringLiteral("running");
  task.progress = 0.0;
  m_paused = false;
  m_runningTaskId = task.id;
  emit tasksChanged();
  emit runningProgressChanged();

  if (task.category == "media") {
    runFFmpegTask(task);
  } else if (task.category == "image") {
    const int taskId = task.id;
    QTimer::singleShot(15, this, [this, taskId]() {
      const int idx = findTaskIndex(taskId);
      if (idx < 0) { m_runningTaskId = 0; processNext(); return; }
      const bool ok = m_image && m_image->exportImage(m_tasks[idx].payloadOpts);
      m_tasks[idx].progress = ok ? 1.0 : 0.0;
      m_tasks[idx].status = ok ? QStringLiteral("completed") : QStringLiteral("failed");
      m_tasks[idx].message = m_image ? m_image->lastMessage() : QString();
      if (ok) m_lastCompletedOutput = m_tasks[idx].outputPath;
      const QString outPath = m_tasks[idx].outputPath;
      const QString msg = m_tasks[idx].message;
      m_runningTaskId = 0;
      emit tasksChanged();
      emit taskCompleted(taskId, ok, outPath, msg);
      processNext();
    });
  } else if (task.category == "doc") {
    const int taskId = task.id;
    QTimer::singleShot(15, this, [this, taskId]() {
      const int idx = findTaskIndex(taskId);
      if (idx < 0) { m_runningTaskId = 0; processNext(); return; }
      const QVariantMap res = m_doc
                                  ? m_doc->convertDocument(m_tasks[idx].inputPath,
                                                           m_tasks[idx].outputPath,
                                                           m_tasks[idx].payloadOpts)
                                  : QVariantMap();
      const bool ok = res.value("ok").toBool();
      m_tasks[idx].progress = ok ? 1.0 : 0.0;
      m_tasks[idx].status = ok ? QStringLiteral("completed") : QStringLiteral("failed");
      m_tasks[idx].message = res.value("message").toString();
      if (ok) m_lastCompletedOutput = m_tasks[idx].outputPath;
      const QString outPath = m_tasks[idx].outputPath;
      const QString msg = m_tasks[idx].message;
      m_runningTaskId = 0;
      emit tasksChanged();
      emit taskCompleted(taskId, ok, outPath, msg);
      processNext();
    });
  }
}

void TaskQueueManager::runFFmpegTask(QueueTask &task) {
  if (m_process) {
    m_process->deleteLater();
    m_process = nullptr;
  }

  m_cancelRequested = false;
  m_paused = false;
  m_stdoutBuffer.clear();
  m_runningStats.clear();
  m_runningEta.clear();
  m_lastFrame = 0;
  m_lastOutSec = 0.0;
  m_lastFps.clear();
  m_lastSpeed.clear();
  m_pausedAccumMs = 0;
  m_pauseStartMs = -1;
  m_taskTimer.start();

  m_process = new QProcess(this);
  connect(m_process, &QProcess::readyReadStandardOutput, this, &TaskQueueManager::onReadyReadStdout);
  connect(m_process, &QProcess::readyReadStandardError, this, &TaskQueueManager::onReadyReadStderr);
  connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
          this, &TaskQueueManager::onProcessFinished);
  connect(m_process, &QProcess::errorOccurred, this, &TaskQueueManager::onProcessError);

  QStringList execArgs;
  execArgs << QStringLiteral("-progress") << QStringLiteral("pipe:1")
           << QStringLiteral("-nostats")
           << task.ffmpegArgs;

  const QString prio = task.cpuPriority;
  if (prio == QLatin1String("low") || prio == QLatin1String("idle")) {
    connect(m_process, &QProcess::started, this, [this, prio]() {
      if (m_process) applyProcessPriority(m_process->processId(), prio);
    });
  }

  const QString bin = m_ffmpeg ? m_ffmpeg->ffmpegPath() : QStringLiteral("ffmpeg");
  task.log = QStringLiteral("> %1\n").arg(m_ffmpeg ? m_ffmpeg->formatCommand(task.ffmpegArgs) : bin);
  m_process->start(bin, execArgs);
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

void TaskQueueManager::onReadyReadStdout() {
  if (!m_process) return;
  const int idx = findTaskIndex(m_runningTaskId);
  if (idx < 0) return;

  m_stdoutBuffer += QString::fromUtf8(m_process->readAllStandardOutput());
  int nl = -1;
  bool progressUpdated = false;
  while ((nl = m_stdoutBuffer.indexOf('\n')) != -1) {
    const QString line = m_stdoutBuffer.left(nl).trimmed();
    m_stdoutBuffer.remove(0, nl + 1);
    double outSec = -1.0;
    if (line.startsWith(QStringLiteral("frame="))) {
      bool ok = false;
      const qint64 f = line.mid(6).trimmed().toLongLong(&ok);
      if (ok && f >= 0) m_lastFrame = f;
    } else if (line.startsWith(QStringLiteral("fps="))) {
      const QString v = line.mid(4).trimmed();
      if (!v.isEmpty() && v != QLatin1String("N/A")) m_lastFps = v;
    } else if (line.startsWith(QStringLiteral("speed="))) {
      const QString v = line.mid(6).trimmed();
      if (!v.isEmpty() && v != QLatin1String("N/A")) m_lastSpeed = v;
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
    } else if (line == QStringLiteral("progress=continue") || line == QStringLiteral("progress=end")) {
      QStringList parts;
      if (m_lastFrame > 0) parts << QStringLiteral("%1f").arg(m_lastFrame);
      if (!m_lastFps.isEmpty() && m_lastFps != QLatin1String("0.00")) parts << (m_lastFps + QStringLiteral(" fps"));
      if (!m_lastSpeed.isEmpty() && m_lastSpeed != QLatin1String("0x")) parts << m_lastSpeed;
      const QString nextStats = parts.join(QStringLiteral(" · "));
      if (nextStats != m_runningStats) {
        m_runningStats = nextStats;
        progressUpdated = true;
      }

      // Compute remaining time (ETA) from FFmpeg speed or elapsed wall-clock rate
      QString nextEta;
      if (line != QStringLiteral("progress=end") && m_tasks[idx].durationSec > 0.05) {
        double etaSec = -1.0;
        const double remainMedia = qMax(0.0, m_tasks[idx].durationSec - m_lastOutSec);
        if (!m_lastSpeed.isEmpty()) {
          QString sNum = m_lastSpeed;
          if (sNum.endsWith('x', Qt::CaseInsensitive)) sNum.chop(1);
          bool okSpd = false;
          const double spd = sNum.trimmed().toDouble(&okSpd);
          if (okSpd && spd > 0.0005 && m_lastOutSec > 0.0) {
            etaSec = remainMedia / spd;
          }
        }
        if (etaSec < 0.0 && m_tasks[idx].progress > 0.005 && m_taskTimer.isValid()) {
          const double elapsedSec = qMax(0.0, static_cast<double>(m_taskTimer.elapsed() - m_pausedAccumMs) / 1000.0);
          if (elapsedSec >= 1.0) {
            etaSec = elapsedSec * (1.0 - m_tasks[idx].progress) / m_tasks[idx].progress;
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
      if (nextEta != m_runningEta) {
        m_runningEta = nextEta;
        progressUpdated = true;
      }

      if (line == QStringLiteral("progress=end")) {
        m_tasks[idx].progress = 1.0;
        m_runningEta.clear();
        progressUpdated = true;
      }
    }

    if (outSec >= 0.0 && m_tasks[idx].durationSec > 0.05) {
      if (outSec > m_lastOutSec) m_lastOutSec = outSec;
      // Strictly monotonic clamped progress so WebM/AVI timestamps NEVER twitch backwards!
      const double nextProg = qBound(0.0, outSec / m_tasks[idx].durationSec, 0.999);
      if (nextProg > m_tasks[idx].progress + 0.0005) {
        m_tasks[idx].progress = nextProg;
        progressUpdated = true;
      }
    }
  }
  // Emit lightweight runningProgressChanged() instead of tasksChanged() so QML Repeater NEVER recreates delegates!
  if (progressUpdated) emit runningProgressChanged();
}

void TaskQueueManager::onReadyReadStderr() {
  if (!m_process) return;
  const int idx = findTaskIndex(m_runningTaskId);
  if (idx < 0) return;
  const QString chunk = QString::fromUtf8(m_process->readAllStandardError());
  if (!chunk.isEmpty()) {
    m_tasks[idx].log += chunk;
    if (m_tasks[idx].log.size() > 49152) {
      m_tasks[idx].log = m_tasks[idx].log.right(32768);
    }
    // Fallback: if probeMedia couldn't determine duration (common on WebM/AVI), parse FFmpeg stderr Duration: HH:MM:SS.xx
    if (m_tasks[idx].durationSec <= 0.05) {
      static const QRegularExpression durRe(QStringLiteral("Duration:\\s*(\\d+:\\d+:\\d+(?:\\.\\d+)?)"));
      const QRegularExpressionMatch m = durRe.match(chunk);
      if (m.hasMatch()) {
        const double d = parseHmsToSec(m.captured(1));
        if (d > 0.05) m_tasks[idx].durationSec = d;
      }
    }
    ++m_logRevision;
    emit logRevisionChanged();
  }
}

void TaskQueueManager::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
  if (m_runningTaskId == 0) return;
  const int taskId = m_runningTaskId;
  const int idx = findTaskIndex(taskId);
  m_runningTaskId = 0;
  m_paused = false;

  bool ok = false;
  QString outPath, msg;
  if (idx >= 0) {
    if (m_cancelRequested) {
      m_tasks[idx].status = QStringLiteral("cancelled");
      m_tasks[idx].message = QStringLiteral("已取消");
    } else if (exitStatus == QProcess::NormalExit && exitCode == 0) {
      ok = true;
      m_tasks[idx].progress = 1.0;
      m_tasks[idx].status = QStringLiteral("completed");
      m_tasks[idx].message = QStringLiteral("处理完成");
      m_lastCompletedOutput = m_tasks[idx].outputPath;
    } else {
      m_tasks[idx].status = QStringLiteral("failed");
      QString errDetail;
      const QStringList logLines = m_tasks[idx].log.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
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
      m_tasks[idx].message = errDetail.isEmpty()
                                 ? QStringLiteral("FFmpeg 执行失败")
                                 : QStringLiteral("FFmpeg 执行失败: %1").arg(errDetail);
    }
    outPath = m_tasks[idx].outputPath;
    msg = m_tasks[idx].message;
    if (!ok && !outPath.isEmpty() && outPath != m_tasks[idx].inputPath) {
      const QFileInfo fi(outPath);
      if (fi.exists() && fi.isFile()) {
        QFile::remove(outPath);
      }
    }
  }

  emit tasksChanged();
  emit runningProgressChanged();
  emit taskCompleted(taskId, ok, outPath, msg);
  processNext();
}

void TaskQueueManager::onProcessError(QProcess::ProcessError error) {
  Q_UNUSED(error);
  if (m_cancelRequested) return; // kill() emits Crashed error, handled cleanly in onProcessFinished
  const int taskId = m_runningTaskId;
  const int idx = findTaskIndex(taskId);
  if (idx < 0) return;

  m_tasks[idx].status = QStringLiteral("failed");
  m_tasks[idx].message = m_process ? m_process->errorString() : QStringLiteral("进程启动失败");
  const QString outPath = m_tasks[idx].outputPath;
  const QString msg = m_tasks[idx].message;
  if (!outPath.isEmpty() && outPath != m_tasks[idx].inputPath) {
    const QFileInfo fi(outPath);
    if (fi.exists() && fi.isFile()) {
      QFile::remove(outPath);
    }
  }
  m_runningTaskId = 0;
  m_paused = false;

  emit tasksChanged();
  emit taskCompleted(taskId, false, outPath, msg);
  processNext();
}

} // namespace FFChan
