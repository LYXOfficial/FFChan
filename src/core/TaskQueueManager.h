#pragma once

#include <QDateTime>
#include <QElapsedTimer>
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
  bool running() const { return m_runningTaskId > 0; }
  bool paused() const { return m_paused; }
  int runningTaskId() const { return m_runningTaskId; }
  double currentProgress() const;
  QString runningStats() const { return m_runningStats; }
  QString runningEta() const { return m_runningEta; }
  int logRevision() const { return m_logRevision; }
  QString currentTitle() const;
  QString lastCompletedOutput() const { return m_lastCompletedOutput; }
  Q_INVOKABLE QString taskLog(int id) const;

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
  void taskEnqueued(int id);
  void taskCompleted(int id, bool success, const QString &outputPath, const QString &message);

private slots:
  void onReadyReadStdout();
  void onReadyReadStderr();
  void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
  void onProcessError(QProcess::ProcessError error);

private:
  int findTaskIndex(int id) const;
  bool hasFileConflict(const QString &outputPath) const;
  QString makeUniqueOutputPath(const QString &outputPath) const;
  void updateTaskOutputPath(QueueTask &task, const QString &newPath);
  void scheduleSaveHistory();
  void saveHistory();
  void loadHistory();
  void processNext();
  void runFFmpegTask(QueueTask &task);
  bool setProcessSuspended(qint64 pid, bool suspend);
  void applyProcessPriority(qint64 pid, const QString &priority);

  FFmpegService *m_ffmpeg = nullptr;
  ImageService *m_image = nullptr;
  DocumentService *m_doc = nullptr;

  QVector<QueueTask> m_tasks;
  int m_nextId = 1;
  int m_runningTaskId = 0;
  bool m_paused = false;
  bool m_cancelRequested = false;
  QProcess *m_process = nullptr;
  QString m_stdoutBuffer;
  QString m_runningStats;
  QString m_runningEta;
  qint64 m_lastFrame = 0;
  double m_lastOutSec = 0.0;
  QString m_lastFps;
  QString m_lastSpeed;
  QElapsedTimer m_taskTimer;
  qint64 m_pausedAccumMs = 0;
  qint64 m_pauseStartMs = -1;
  QString m_lastCompletedOutput;
  int m_logRevision = 0;

  QString m_historyPath;
  bool m_historyEnabled = false;
  bool m_overwriteWarnEnabled = false;
  QTimer *m_saveTimer = nullptr;
};

} // namespace FFChan
