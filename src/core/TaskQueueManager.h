#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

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
  QString log;
  QString createdAt;

  QStringList ffmpegArgs;
  QString cpuPriority = QStringLiteral("normal");
  QVariantMap payloadOpts;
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
  TaskQueueManager(FFmpegService *ffmpeg,
                   ImageService *image,
                   DocumentService *doc,
                   QObject *parent = nullptr);
  ~TaskQueueManager() override;

  QVariantList tasks() const;
  int activeCount() const;
  bool running() const { return !m_jobs.isEmpty(); }
  bool paused() const;
  int runningTaskId() const;
  int runningCount() const { return static_cast<int>(m_jobs.size()); }
  int maxConcurrency() const { return m_maxConcurrency; }
  void setMaxConcurrency(int value);
  double currentProgress() const;
  QString runningStats() const;
  QString runningEta() const;
  int logRevision() const { return m_logRevision; }
  QString currentTitle() const;
  QString lastCompletedOutput() const { return m_lastCompletedOutput; }
  Q_INVOKABLE QString taskLog(int id) const;

  // Live per-task progress/stats for queue rows that are not the primary row.
  Q_INVOKABLE double taskProgress(int id) const;
  Q_INVOKABLE QString taskStats(int id) const;
  Q_INVOKABLE QString taskEta(int id) const;

  Q_INVOKABLE int enqueueFFmpegTask(const QString &title,
                                    const QString &inputPath,
                                    const QString &outputPath,
                                    const QStringList &arguments,
                                    double durationSec = 0.0,
                                    const QString &cpuPriority = QStringLiteral("normal"));
  Q_INVOKABLE int enqueueImageTask(const QString &title,
                                   const QString &inputPath,
                                   const QString &outputPath,
                                   const QVariantMap &imageOpts);
  Q_INVOKABLE int enqueueDocumentTask(const QString &title,
                                      const QString &inputPath,
                                      const QString &outputPath,
                                      const QVariantMap &docOpts = {});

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

signals:
  void tasksChanged();
  void runningProgressChanged();
  void logRevisionChanged();
  void maxConcurrencyChanged();
  void taskEnqueued(int id);
  void taskCompleted(int id, bool success, const QString &outputPath, const QString &message);

private:
  // One slot of the concurrency window: a task that is actively executing.
  struct Job {
    int taskId = 0;
    QProcess *process = nullptr; // null for synchronous image/document jobs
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
    qint64 pausedAccumMs = 0;
    qint64 pauseStartMs = -1;
  };

  int findTaskIndex(int id) const;
  QueueTask *taskAt(int id);
  Job *jobFor(int taskId) const;
  Job *primaryJob() const;
  int primaryTaskId() const;
  bool hasFileConflict(const QString &outputPath) const;
  QString makeUniqueOutputPath(const QString &outputPath) const;
  void updateTaskOutputPath(QueueTask &task, const QString &newPath);
  void scheduleSaveHistory();
  void saveHistory();
  void loadHistory();
  void processNext();
  void dispatchTask(Job *job, QueueTask &task);
  void startProcess(Job *job, QueueTask &task);
  void finishJob(Job *job, bool ok, const QString &message, bool cancelled = false);
  void handleJobStdout(int taskId);
  void handleJobStderr(int taskId);
  void handleJobFinished(int taskId, int exitCode, QProcess::ExitStatus exitStatus);
  void handleJobError(int taskId, QProcess::ProcessError error);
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

  QString m_historyPath;
  bool m_historyEnabled = false;
  bool m_overwriteWarnEnabled = false;
  QTimer *m_saveTimer = nullptr;
};

} // namespace FFChan
