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
  const bool processBacked = task.category == QStringLiteral("media") ||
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

bool TaskQueueManager::outputCollidesWithInput(const QueueTask &task) const {
  if (task.outputPath.isEmpty())
    return false;
  const QString output = normalizePath(task.outputPath);
  if (output.isEmpty())
    return false;
  const auto matches = [this, &output](const QString &input) {
    return !input.isEmpty() && normalizePath(input) == output;
  };
  if (matches(task.inputPath))
    return true;
  // Multi-input compose tasks only keep the first path in inputPath; the rest
  // live in the payload. Writing over any of them is data loss.
  const QVariantList inputs = task.payloadOpts.value(QStringLiteral("inputs")).toList();
  for (const QVariant &input : inputs) {
    if (matches(input.toString()))
      return true;
  }
  return false;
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
    // A reselected output can still point at one of the task's sources.
    if (outputCollidesWithInput(t)) {
      t.status = QStringLiteral("failed");
      t.message = localizeText(QStringLiteral("输出路径与输入文件相同，已拒绝执行"));
      t.log = t.message;
      t.conflictReason.clear();
      emit tasksChanged();
      emit taskCompleted(t.id, false, QString(), t.message);
      processNext();
      return;
    }
    // Check before reserving the new path so our own reservation is not
    // mistaken for a conflict.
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
  QList<QPair<int, QString>> skipped;
  for (QueueTask &t : m_tasks) {
    if (t.status != QStringLiteral("conflict"))
      continue;
    ++resolved;
    if (mode == QStringLiteral("skip")) {
      t.status = QStringLiteral("cancelled");
      t.message = localizeText(QStringLiteral("已跳过"));
      t.conflictReason.clear();
      releaseOutputPath(t);
      skipped.append({t.id, t.message});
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
  for (const auto &item : std::as_const(skipped))
    emit taskCompleted(item.first, false, QString(), item.second);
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
      *error = localizeText(QStringLiteral("输出文件未生成"));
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
        *error = localizeText(QStringLiteral("无法写入输出文件"));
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

} // namespace FFChan
