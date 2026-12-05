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
#include <QSet>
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

void TaskQueueManager::initHistory(const QString &path, bool enabled) {
  m_historyPath = path;
  m_historyEnabled = enabled;
  m_historyLoaded = false;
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
    // History stays unparsed while disabled; load any preserved records first
    // so re-enabling after a restart never overwrites the file with an empty queue.
    if (!m_historyLoaded)
      loadHistory();
    saveHistory();
  } else {
    if (m_saveTimer)
      m_saveTimer->stop();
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
      msg = localizeText(QStringLiteral("已中断"));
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
  m_historyLoaded = true;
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

  QSet<int> usedIds;
  int maxId = m_nextId - 1;
  for (const QueueTask &existing : m_tasks) {
    usedIds.insert(existing.id);
    maxId = qMax(maxId, existing.id);
  }
  for (const auto &v : arr)
    maxId = qMax(maxId, v.toObject().value(QStringLiteral("id")).toInt());
  int nextFreeId = qMax(m_nextId, maxId + 1);

  m_loadingHistory = true;
  QVector<QueueTask> loaded;
  QSet<int> seenDiskIds;
  for (const auto &v : arr) {
    const QJsonObject o = v.toObject();
    QueueTask t;
    const int diskId = o["id"].toInt();
    if (diskId <= 0 || seenDiskIds.contains(diskId))
      continue;
    seenDiskIds.insert(diskId);
    // Keep live session task IDs intact (running jobs reference them) and
    // reassign colliding historical IDs instead of dropping older entries.
    t.id = usedIds.contains(diskId) ? nextFreeId++ : diskId;
    usedIds.insert(t.id);
    t.title = o["title"].toString();
    t.category = o["category"].toString();
    if (!validCategories.contains(t.category)) {
      t.category = QStringLiteral("media");
      t.status = QStringLiteral("failed");
      t.message = localizeText(QStringLiteral("任务类型无效，无法重跑"));
    }
    t.inputPath = o["inputPath"].toString();
    t.outputPath = o["outputPath"].toString();
    t.status = o["status"].toString();
    if (!validStatuses.contains(t.status))
      t.status = QStringLiteral("failed");
    if (t.status == "queued" || t.status == "running" || t.status == "paused" || t.status == "conflict") {
      t.status = QStringLiteral("cancelled");
      if (t.message.isEmpty())
        t.message = localizeText(QStringLiteral("已中断"));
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
    loaded.append(t);
  }
  m_nextId = qMax(m_nextId, nextFreeId);
  if (!loaded.isEmpty()) {
    loaded += m_tasks;
    m_tasks = std::move(loaded);
    emit tasksChanged();
  }
  m_loadingHistory = false;
}

} // namespace FFChan
