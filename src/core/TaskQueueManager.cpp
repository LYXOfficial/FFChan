#include "core/TaskQueueManager.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"

#include <QFile>
#include <QRegularExpression>
#include <QTimer>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <tlhelp32.h>
#else
#include <csignal>
#endif

namespace FFChan {

TaskQueueManager::TaskQueueManager(FFmpegService *ffmpeg,
                                   ImageService *image,
                                   DocumentService *doc,
                                   QObject *parent)
    : QObject(parent), m_ffmpeg(ffmpeg), m_image(image), m_doc(doc) {}

TaskQueueManager::~TaskQueueManager() {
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
    if (t.status == "queued" || t.status == "running" || t.status == "paused") cnt++;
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
                                        double durationSec) {
  if (arguments.isEmpty()) return -1;
  QueueTask t;
  t.id = m_nextId++;
  t.title = title;
  t.category = QStringLiteral("media");
  t.inputPath = inputPath;
  t.outputPath = outputPath;
  t.durationSec = durationSec;
  t.ffmpegArgs = arguments;
  t.createdAt = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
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

  if (m_tasks[idx].status == "queued" || (m_tasks[idx].status == "paused" && m_runningTaskId != id)) {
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

  const QString bin = m_ffmpeg ? m_ffmpeg->ffmpegPath() : QStringLiteral("ffmpeg");
  task.log = QStringLiteral("> %1\n").arg(m_ffmpeg ? m_ffmpeg->formatCommand(task.ffmpegArgs) : bin);
  m_process->start(bin, execArgs);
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
    if (line.startsWith(QStringLiteral("out_time_us="))) {
      bool ok = false;
      const qint64 us = line.mid(12).toLongLong(&ok);
      if (ok && us >= 0) outSec = static_cast<double>(us) / 1000000.0;
    } else if (line.startsWith(QStringLiteral("out_time="))) {
      outSec = parseHmsToSec(line.mid(9));
    } else if (line == QStringLiteral("progress=end")) {
      m_tasks[idx].progress = 1.0;
      progressUpdated = true;
    }

    if (outSec >= 0.0 && m_tasks[idx].durationSec > 0.05) {
      // Strictly monotonic clamped progress so WebM/AVI timestamps NEVER twitch backwards!
      const double nextProg = qBound(0.0, outSec / m_tasks[idx].durationSec, 0.995);
      if (nextProg > m_tasks[idx].progress + 0.002) {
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
      m_tasks[idx].message = QStringLiteral("FFmpeg 执行失败");
    }
    outPath = m_tasks[idx].outputPath;
    msg = m_tasks[idx].message;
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
  m_runningTaskId = 0;
  m_paused = false;

  emit tasksChanged();
  emit taskCompleted(taskId, false, outPath, msg);
  processNext();
}

} // namespace FFChan
