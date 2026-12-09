#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringConverter>
#include <QThreadPool>
#include <QTimer>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <atomic>
#include <memory>

namespace FFChan {

class FFmpegService;
class ImageService;
class DocumentService;

struct QueueTask {
  int id = 0;
  QString title;
  QString category; // "media", "image", "doc"
  QString inputPath;
  QString outputPath;
  QString status = QStringLiteral("queued"); // queued, running, paused, completed, failed, cancelled
  double progress = 0.0;
  double durationSec = 0.0;
  QString message;
  // Engine that produced the output (documents: LibreOffice / WPS / Native / ...);
  // shown on the finished row so the user can tell what actually converted it.
  QString engine;
  QString log;
  QString createdAt;

  QStringList ffmpegArgs;
  QString cpuPriority = QStringLiteral("normal");
  QVariantMap payloadOpts;

  // Immutable per-task snapshots taken on the UI thread at enqueue time so the
  // worker threads never touch the global settings store.
  QString ffmpegBin;

  // Output safety bookkeeping (see commitOutput()/cleanupRunArtifacts()).
  // writePath is a same-directory temp file used for single-file outputs; it is
  // empty for multi-file outputs (HLS playlists/segments, batch frame dirs).
  QString writePath;
  QString conflictReason; // "file" or "queue" while status == conflict
  bool outputExistedBefore = false;
  qint64 outputSizeBefore = 0;
  qint64 outputMtimeBefore = 0;
};

class TaskQueueManager : public QObject {
  Q_OBJECT
  Q_PROPERTY(QVariantList tasks READ tasks NOTIFY tasksChanged)
  Q_PROPERTY(int activeCount READ activeCount NOTIFY tasksChanged)
  Q_PROPERTY(bool running READ running NOTIFY tasksChanged)
  Q_PROPERTY(bool paused READ paused NOTIFY tasksChanged)
  Q_PROPERTY(int runningTaskId READ runningTaskId NOTIFY tasksChanged)
  Q_PROPERTY(int runningCount READ runningCount NOTIFY tasksChanged)
  Q_PROPERTY(int maxConcurrency READ maxConcurrency WRITE setMaxConcurrency NOTIFY maxConcurrencyChanged)
  Q_PROPERTY(double runningProgress READ currentProgress NOTIFY runningProgressChanged)
  Q_PROPERTY(double currentProgress READ currentProgress NOTIFY runningProgressChanged)
  Q_PROPERTY(QString runningStats READ runningStats NOTIFY runningProgressChanged)
  Q_PROPERTY(QString runningEta READ runningEta NOTIFY runningProgressChanged)
  Q_PROPERTY(int logRevision READ logRevision NOTIFY logRevisionChanged)
  Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY tasksChanged)
  Q_PROPERTY(QString lastCompletedOutput READ lastCompletedOutput NOTIFY tasksChanged)

public:
  TaskQueueManager(FFmpegService *ffmpeg, ImageService *image, DocumentService *doc, QObject *parent = nullptr);
  ~TaskQueueManager() override;

  QVariantList tasks() const;
  int activeCount() const;
  // "Running" means "still doing work the user is waiting on": a soft-cancelled
  // document/image job keeps its slot until the service call returns, but it
  // must no longer drive the running badge, percentage or live stats.
  bool running() const { return liveJob() != nullptr; }
  bool paused() const;
  int runningTaskId() const;
  int runningCount() const;
  int maxConcurrency() const { return m_maxConcurrency; }
  Q_INVOKABLE void setMaxConcurrency(int value);
  double currentProgress() const;
  QString runningStats() const;
  QString runningEta() const;
  int logRevision() const { return m_logRevision; }
  QString currentTitle() const;
  QString lastCompletedOutput() const { return m_lastCompletedOutput; }
  Q_INVOKABLE QString taskLog(int id) const;
  // Tail of the task log (at most |maxChars| UTF-16 units) without shipping the
  // whole buffer to QML on every stderr chunk.
  Q_INVOKABLE QString taskLogTail(int id, int maxChars) const;

  // Live per-task progress/stats for queue rows that are not the primary row.
  Q_INVOKABLE double taskProgress(int id) const;
  Q_INVOKABLE QString taskStats(int id) const;
  Q_INVOKABLE QString taskEta(int id) const;

  // Per-task capability queries so QML can hide buttons that would be no-ops.
  // Media jobs run as real child processes (pause/cancel supported); image and
  // document jobs run on the single worker thread and cannot be interrupted
  // once dispatched.
  Q_INVOKABLE QString taskCategory(int id) const;
  Q_INVOKABLE bool canPause(int id) const;
  Q_INVOKABLE bool canCancel(int id) const;
  // True when the task's output is a directory (batch frame export): the queue
  // must never move such a path to the recycle bin.
  Q_INVOKABLE bool outputIsDirectory(int id) const;

  Q_INVOKABLE int enqueueFFmpegTask(const QString &title, const QString &inputPath, const QString &outputPath,
                                    const QStringList &arguments, double durationSec = 0.0,
                                    const QString &cpuPriority = QStringLiteral("normal"));
  Q_INVOKABLE int enqueueImageTask(const QString &title, const QString &inputPath, const QString &outputPath,
                                   const QVariantMap &imageOpts);
  // Conversion-only image export (sources above the editable pixel budget).
  // Runs as a real FFmpeg child process so the queue can show live stats,
  // cancel/pause it, and keep the full-resolution bitmap out of this process.
  Q_INVOKABLE int enqueueImageFfmpegTask(const QString &title, const QString &inputPath, const QString &outputPath,
                                         const QStringList &arguments);
  Q_INVOKABLE int enqueueDocumentTask(const QString &title, const QString &inputPath, const QString &outputPath,
                                      const QVariantMap &docOpts = {});
  // Multi-input document compose (image -> PDF, matrix handout): the inputs and
  // the pipeline are carried in |docOpts| ("mode" + "inputs"), so history,
  // rerun and conflict handling keep working unchanged.
  Q_INVOKABLE int enqueueDocumentComposeTask(const QString &title, const QStringList &inputPaths,
                                             const QString &outputPath, const QVariantMap &docOpts = {});

  Q_INVOKABLE void pauseTask(int id);
  Q_INVOKABLE void resumeTask(int id);
  Q_INVOKABLE void cancelTask(int id);
  Q_INVOKABLE void removeTask(int id);
  Q_INVOKABLE void clearFinished();
  Q_INVOKABLE void rerunTask(int id);

  // Persistent history (stored in a separate JSON file, off by default).
  void initHistory(const QString &path, bool enabled);
  Q_INVOKABLE void setHistoryEnabled(bool enabled);
  Q_INVOKABLE bool historyEnabled() const { return m_historyEnabled; }

  // Existing-file overwrite warning & per-task conflict resolution
  Q_INVOKABLE void setOverwriteWarnEnabled(bool enabled);
  Q_INVOKABLE bool overwriteWarnEnabled() const { return m_overwriteWarnEnabled; }
  Q_INVOKABLE void resolveConflict(int id, const QString &action, const QString &newPath = QString());
  // Resolve every task currently waiting in "conflict" at once.
  // |action|: "replace" (keep the target path), "rename" (pick a unique name per
  // task) or "skip" (cancel the task). Emits conflictsResolved(count) once.
  Q_INVOKABLE void resolveAllConflicts(const QString &action);
  Q_INVOKABLE int conflictCount() const;
  // Full, untruncated failure/status message for a task (no C++ elision). QML
  // shows it in a scrollable detail area instead of a one-line elided label.
  Q_INVOKABLE QString taskErrorMessage(int id) const;
  QString taskStatus(int id) const;
  QString taskTitle(int id) const;

signals:
  void tasksChanged();
  void runningProgressChanged();
  void logRevisionChanged();
  void maxConcurrencyChanged();
  void taskEnqueued(int id);
  void taskCompleted(int id, bool success, const QString &outputPath, const QString &message);
  void conflictsResolved(int count);

private:
  // One slot of the concurrency window: a task that is actively executing.
  struct Job {
    int taskId = 0;
    QProcess *process = nullptr; // null for asynchronous image/document jobs
    bool cancelRequested = false;
    bool paused = false;
    QString stdoutBuffer;
    QString stats;
    QString eta;
    qint64 lastFrame = 0;
    double lastOutSec = 0.0;
    QString lastFps;
    QString lastSpeed;
    QElapsedTimer timer;
    bool placebo = false; // document worker: crawl progress toward the 90 % placebo cap
    qint64 pausedAccumMs = 0;
    qint64 pauseStartMs = -1;
    // Streaming decoder: multi-byte UTF-8 chars split across readAllStandardError
    // chunks must not turn into U+FFFD.
    std::unique_ptr<QStringDecoder> stderrDecoder;
  };

  int findTaskIndex(int id) const;
  QueueTask *taskAt(int id);
  Job *jobFor(int taskId) const;
  Job *primaryJob() const;
  // First job that has not been soft-cancelled (nullptr when only cancelled
  // zombies are unwinding).
  const Job *liveJob() const;
  int primaryTaskId() const;

  // --- output safety / conflict helpers -------------------------------
  static QString normalizePath(const QString &path);
  static QString tailUtf8(const QString &text, int maxBytes);
  bool isDirectoryOutput(const QueueTask &task) const;
  bool isSingleFileOutput(const QueueTask &task) const;
  QString computeWritePath(const QueueTask &task) const;
  void resetOutputState(QueueTask &task);
  void reserveOutputPath(const QueueTask &task);
  void releaseOutputPath(const QueueTask &task);
  bool commitOutput(QueueTask &task, QString *error);
  void cleanupRunArtifacts(QueueTask &task);
  bool hasFileConflict(const QueueTask &task) const;
  // True when |task.outputPath| is one of the task's inputs: the single
  // |inputPath| or any entry of the multi-input compose list in payloadOpts.
  bool outputCollidesWithInput(const QueueTask &task) const;
  QString makeUniqueOutputPath(const QString &outputPath) const;
  void updateTaskOutputPath(QueueTask &task, const QString &newPath);
  int scheduleNewTask(QueueTask task);

  void scheduleSaveHistory();
  void saveHistory();
  void loadHistory();
  bool backupCorruptHistory();
  void processNext();
  void dispatchTask(Job *job, QueueTask &task);
  void updatePlaceboProgress();
  void startProcess(Job *job, QueueTask &task);
  void finishJob(Job *job, bool ok, const QString &message, bool cancelled = false);
  void handleJobStdout(int taskId);
  void handleJobStderr(int taskId);
  void handleJobFinished(int taskId, int exitCode, QProcess::ExitStatus exitStatus);
  void handleJobError(int taskId, QProcess::ProcessError error);
  static QString lastLogLines(const QString &log, int maxLines);
  bool setProcessSuspended(qint64 pid, bool suspend);
  void applyProcessPriority(qint64 pid, const QString &priority);

  FFmpegService *m_ffmpeg = nullptr;
  ImageService *m_image = nullptr;
  DocumentService *m_doc = nullptr;

  QVector<QueueTask> m_tasks;
  int m_nextId = 1;
  QMap<int, Job *> m_jobs; // ordered by task id = start order
  int m_maxConcurrency = 2;
  QString m_lastCompletedOutput;
  int m_logRevision = 0;

  // Reserved output paths (ref-counted) so two queued tasks can never target
  // the same path and two "rename" resolutions never pick the same candidate.
  QHash<QString, int> m_reservedPaths;
  bool m_scheduling = false;
  bool m_loadingHistory = false;

  QString m_historyPath;
  bool m_historyEnabled = false;
  bool m_historyLoaded = false;
  bool m_overwriteWarnEnabled = false;
  QTimer *m_saveTimer = nullptr;
  QTimer *m_placeboTimer = nullptr;
  QThreadPool m_workerPool;
  std::atomic<bool> m_shuttingDown{false};
};

} // namespace FFChan
