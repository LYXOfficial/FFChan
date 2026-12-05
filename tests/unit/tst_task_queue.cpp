// TaskQueueManager tests: concurrency window, pause/resume/cancel per job.
//
// The queue runs real ffmpeg processes generated with lavfi (no fixture media
// needed) and deliberately uses a slow preset so the tests can observe two
// jobs overlapping in the concurrency window.
#include "support/ffchan_test.h"

#include "app/Settings.h"
#include "core/Sysfetch.h"
#include "core/TaskQueueManager.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace FFChan;

namespace {

QStringList slowVideoArgs(const QString &output, double seconds) {
  return {QStringLiteral("-y"),
          QStringLiteral("-hide_banner"),
          QStringLiteral("-v"),
          QStringLiteral("error"),
          QStringLiteral("-f"),
          QStringLiteral("lavfi"),
          QStringLiteral("-i"),
          QStringLiteral("testsrc2=size=640x360:rate=30:duration=%1").arg(seconds, 0, 'f', 0),
          QStringLiteral("-c:v"),
          QStringLiteral("libx264"),
          QStringLiteral("-preset"),
          QStringLiteral("veryslow"),
          QStringLiteral("-crf"),
          QStringLiteral("30"),
          output};
}

QStringList fastVideoArgs(const QString &output) {
  return {QStringLiteral("-y"),
          QStringLiteral("-hide_banner"),
          QStringLiteral("-v"),
          QStringLiteral("error"),
          QStringLiteral("-f"),
          QStringLiteral("lavfi"),
          QStringLiteral("-i"),
          QStringLiteral("testsrc2=size=64x64:rate=5:duration=1"),
          QStringLiteral("-c:v"),
          QStringLiteral("libx264"),
          QStringLiteral("-preset"),
          QStringLiteral("ultrafast"),
          output};
}

QStringList failingVideoArgs(const QString &output) {
  return {QStringLiteral("-y"),
          QStringLiteral("-hide_banner"),
          QStringLiteral("-v"),
          QStringLiteral("error"),
          QStringLiteral("-f"),
          QStringLiteral("lavfi"),
          QStringLiteral("-i"),
          QStringLiteral("testsrc2=size=64x64:rate=5:duration=1"),
          QStringLiteral("-vf"),
          QStringLiteral("definitely_not_a_real_filter"),
          QStringLiteral("-c:v"),
          QStringLiteral("libx264"),
          output};
}

int countStatus(const QVariantList &tasks, const QString &status) {
  int count = 0;
  for (const QVariant &entry : tasks) {
    if (entry.toMap().value(QStringLiteral("status")).toString() == status)
      ++count;
  }
  return count;
}

int countUnfinished(const QVariantList &tasks) {
  int count = 0;
  for (const QVariant &entry : tasks) {
    const QString status = entry.toMap().value(QStringLiteral("status")).toString();
    if (status == QStringLiteral("queued") || status == QStringLiteral("running") ||
        status == QStringLiteral("paused")) {
      ++count;
    }
  }
  return count;
}

QVariantMap taskById(const QVariantList &tasks, int id) {
  for (const QVariant &entry : tasks) {
    const QVariantMap map = entry.toMap();
    if (map.value(QStringLiteral("id")).toInt() == id)
      return map;
  }
  return {};
}

bool waitForStatus(TaskQueueManager &queue, int id, const QString &status, int timeoutMs = 60000) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < timeoutMs) {
    if (taskById(queue.tasks(), id).value(QStringLiteral("status")).toString() == status) {
      return true;
    }
    QTest::qWait(20);
  }
  return false;
}

QStringList tempLeftovers(const QString &dir) {
  QStringList leftovers;
  for (const QString &name : QDir(dir).entryList(QDir::Files | QDir::Hidden)) {
    if (name.contains(QStringLiteral(".ffchan-tmp-")))
      leftovers << name;
  }
  return leftovers;
}

QByteArray readAll(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  return file.readAll();
}

} // namespace

class TestTaskQueue : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  void maxConcurrency_defaultsToTwo();
  void maxConcurrency_clampsToSupportedRange();
  void maxConcurrency_isInvokableFromQml();
  void concurrency_runsAtMostConfiguredJobs();
  void concurrency_raisingLimitStartsWaitingJobs();
  void pauseResumeAndCancel_applyToSingleJob();
  void capabilities_softCancelAsyncTasks();
  void outputEqualsInput_isRejected();
  void imageFfmpegTask_completesAtomically();
  void failedRun_keepsPreexistingOutput();
  void successfulRun_replacesPreexistingOutputAtomically();
  void directoryOutput_isDetectedAndNeverTrashed();
  void duplicateQueuedOutput_conflictsAndRenameStaysUnique();
  void taskCapabilities_matchTaskState();
  void taskLogTail_isBounded();
  void history_corruptFileBackedUp();
  void history_persistsCpuPriority();
  void history_toggleOffAndOnPreservesHistory();
  void history_reEnableMergesWithCurrentSessionTasks();
  void resolveAllConflicts_replaceAll();
  void resolveAllConflicts_renameAllUnique();
  void resolveAllConflicts_skipAll();
  void resolveAllConflicts_invalidActionIsNoop();
  void taskErrorMessage_isUntruncated();

private:
  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<FFmpegService> m_ffmpeg;
  std::unique_ptr<ImageService> m_image;
  std::unique_ptr<DocumentService> m_doc;
  std::unique_ptr<TaskQueueManager> m_queue;
};

void TestTaskQueue::initTestCase() {
  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("TaskQueueTest"));
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
  FFChan::setSetting(QStringLiteral("ffmpeg-path"), FFChanTest::ffmpegBin());

  m_ffmpeg = std::make_unique<FFmpegService>();
  m_ffmpeg->refreshVersion();
  m_image = std::make_unique<ImageService>();
  m_doc = std::make_unique<DocumentService>();
  m_queue = std::make_unique<TaskQueueManager>(m_ffmpeg.get(), m_image.get(), m_doc.get());
}

void TestTaskQueue::cleanupTestCase() {
  m_queue.reset();
  m_doc.reset();
  m_image.reset();
  m_ffmpeg.reset();
  m_settingsDir.reset();
}

void TestTaskQueue::maxConcurrency_defaultsToTwo() {
  QCOMPARE(m_queue->maxConcurrency(), 2);
  QCOMPARE(m_queue->runningCount(), 0);
  QVERIFY(!m_queue->running());
}

void TestTaskQueue::maxConcurrency_clampsToSupportedRange() {
  m_queue->setMaxConcurrency(0);
  QCOMPARE(m_queue->maxConcurrency(), 1);
  m_queue->setMaxConcurrency(-5);
  QCOMPARE(m_queue->maxConcurrency(), 1);
  m_queue->setMaxConcurrency(99);
  QCOMPARE(m_queue->maxConcurrency(), 8);
  m_queue->setMaxConcurrency(2);
  QCOMPARE(m_queue->maxConcurrency(), 2);
}

void TestTaskQueue::concurrency_runsAtMostConfiguredJobs() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(2);

  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  for (int i = 0; i < 4; ++i) {
    const QString output = outDir.filePath(QStringLiteral("concurrent-%1.mp4").arg(i));
    const int id = m_queue->enqueueFFmpegTask(QStringLiteral("concurrent %1").arg(i), fixture, output,
                                              slowVideoArgs(output, 6.0), 6.0);
    QVERIFY2(id > 0, "enqueueFFmpegTask returned no task id");
  }

  QElapsedTimer timer;
  timer.start();
  int maxRunning = 0;
  while (timer.elapsed() < 120000) {
    const QVariantList tasks = m_queue->tasks();
    maxRunning = qMax(maxRunning, countStatus(tasks, QStringLiteral("running")));
    if (countUnfinished(tasks) == 0)
      break;
    QTest::qWait(25);
  }

  QCOMPARE(m_queue->runningCount(), 0);
  QCOMPARE(countStatus(m_queue->tasks(), QStringLiteral("completed")), 4);
  QCOMPARE(maxRunning, 2); // the window is honoured, and it is actually filled

  for (int i = 0; i < 4; ++i) {
    const QString output = outDir.filePath(QStringLiteral("concurrent-%1.mp4").arg(i));
    QVERIFY2(QFileInfo(output).size() > 0, qPrintable(QStringLiteral("job %1 produced no output").arg(i)));
  }
}

void TestTaskQueue::concurrency_raisingLimitStartsWaitingJobs() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(1);

  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString first = outDir.filePath(QStringLiteral("raise-1.mp4"));
  const QString second = outDir.filePath(QStringLiteral("raise-2.mp4"));
  const int firstId =
      m_queue->enqueueFFmpegTask(QStringLiteral("raise 1"), fixture, first, slowVideoArgs(first, 8.0), 8.0);
  const int secondId =
      m_queue->enqueueFFmpegTask(QStringLiteral("raise 2"), fixture, second, slowVideoArgs(second, 8.0), 8.0);
  QVERIFY(firstId > 0 && secondId > 0);

  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 1, 20000);
  QCOMPARE(countStatus(m_queue->tasks(), QStringLiteral("queued")), 1);

  m_queue->setMaxConcurrency(2);
  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 2, 20000);

  m_queue->cancelTask(firstId);
  m_queue->cancelTask(secondId);
  // runningCount() stops counting a job the moment its cancel is *requested*, but
  // the row only becomes "cancelled" once the killed process is reaped and
  // finishJob() runs. Waiting on the count alone returns before that, so wait for
  // the statuses themselves.
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("cancelled")) == 2, 30000);
  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 0, 20000);
}

void TestTaskQueue::pauseResumeAndCancel_applyToSingleJob() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(1);

  const QString output = outDir.filePath(QStringLiteral("pausable.mp4"));
  const int id =
      m_queue->enqueueFFmpegTask(QStringLiteral("pausable"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 output, slowVideoArgs(output, 10.0), 10.0);
  QVERIFY(id > 0);

  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 1, 20000);
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("running")) == 1, 20000);
  QTest::qWait(250); // let ffmpeg produce at least one progress line

  m_queue->pauseTask(id);
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("paused")) == 1, 20000);
  QVERIFY(m_queue->paused());
  const double pausedProgress = m_queue->taskProgress(id);
  QTest::qWait(700);
  QCOMPARE(m_queue->taskProgress(id), pausedProgress); // suspended process must not advance

  m_queue->resumeTask(id);
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("running")) == 1, 20000);

  m_queue->cancelTask(id);
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("cancelled")) == 1, 20000);
  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 0, 20000);
  QVERIFY2(!QFileInfo::exists(output), "cancelled job left a partial output behind");
}

void TestTaskQueue::maxConcurrency_isInvokableFromQml() {
  // SettingsPage.qml calls this as a method; without Q_INVOKABLE it throws
  // "Property 'setMaxConcurrency' ... is not a function".
  QVERIFY(m_queue->metaObject()->indexOfMethod("setMaxConcurrency(int)") >= 0);
  QVERIFY(QMetaObject::invokeMethod(m_queue.get(), "setMaxConcurrency", Q_ARG(int, 3)));
  QCOMPARE(m_queue->maxConcurrency(), 3);
  QVERIFY(QMetaObject::invokeMethod(m_queue.get(), "setMaxConcurrency", Q_ARG(int, 99)));
  QCOMPARE(m_queue->maxConcurrency(), 8);
  m_queue->setMaxConcurrency(2);
}

void TestTaskQueue::capabilities_softCancelAsyncTasks() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(1);

  QVariantMap opts;
  opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_image.png"));
  opts["outputPath"] = outDir.filePath(QStringLiteral("async-capabilities.png"));
  opts["format"] = QStringLiteral("png");

  const int id = m_queue->enqueueImageTask(QStringLiteral("async image"), opts.value("inputPath").toString(),
                                           opts.value("outputPath").toString(), opts);
  QVERIFY(id > 0);
  QCOMPARE(m_queue->taskCategory(id), QStringLiteral("image"));
  // The worker runs on a separate thread: it cannot be paused, but it can be
  // soft-cancelled (the result is discarded and run artifacts are cleaned when
  // the service call returns).
  QCOMPARE(taskById(m_queue->tasks(), id).value(QStringLiteral("status")).toString(), QStringLiteral("running"));
  QVERIFY(!m_queue->canPause(id));
  QVERIFY(m_queue->canCancel(id));

  QSignalSpy completedSpy(m_queue.get(), &TaskQueueManager::taskCompleted);
  m_queue->cancelTask(id);
  QCOMPARE(taskById(m_queue->tasks(), id).value(QStringLiteral("status")).toString(), QStringLiteral("cancelled"));
  QVERIFY(!m_queue->canCancel(id));
  QTRY_COMPARE_WITH_TIMEOUT(completedSpy.count(), 1, 60000);
  QCOMPARE(taskById(m_queue->tasks(), id).value(QStringLiteral("status")).toString(), QStringLiteral("cancelled"));
  QVERIFY2(!QFileInfo::exists(opts.value("outputPath").toString()),
           "soft-cancelled image task must not publish its output");
  QCOMPARE(countUnfinished(m_queue->tasks()), 0);
}

void TestTaskQueue::outputEqualsInput_isRejected() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();

  const QString source = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const qint64 sizeBefore = QFileInfo(source).size();
  const QByteArray contentBefore = readAll(source);

  const int id =
      m_queue->enqueueFFmpegTask(QStringLiteral("self overwrite"), source, source, fastVideoArgs(source), 4.0);
  QVERIFY2(id > 0, "rejected task must still be visible in the queue");
  const QVariantMap task = taskById(m_queue->tasks(), id);
  QCOMPARE(task.value(QStringLiteral("status")).toString(), QStringLiteral("failed"));
  QVERIFY2(task.value(QStringLiteral("message")).toString().contains(QStringLiteral("相同")),
           qPrintable(task.value(QStringLiteral("message")).toString()));
  // The source file must be byte-identical afterwards.
  QCOMPARE(QFileInfo(source).size(), sizeBefore);
  QCOMPARE(readAll(source), contentBefore);
  QCOMPARE(tempLeftovers(QFileInfo(source).absolutePath()).size(), 0);
}

void TestTaskQueue::imageFfmpegTask_completesAtomically() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString src = dir.filePath(QStringLiteral("large_source.png"));
  const QString dst = dir.filePath(QStringLiteral("large_output.png"));
  QImage source(64, 64, QImage::Format_ARGB32);
  source.fill(Qt::darkGreen);
  QVERIFY(source.save(src, "PNG"));

  const QStringList args{QStringLiteral("-y"),
                         QStringLiteral("-i"),
                         src,
                         QStringLiteral("-vf"),
                         QStringLiteral("scale=32:32:flags=lanczos"),
                         QStringLiteral("-frames:v"),
                         QStringLiteral("1"),
                         dst};
  const int id = m_queue->enqueueImageFfmpegTask(QStringLiteral("large image → PNG"), src, dst, args);
  QVERIFY(id > 0);
  QVERIFY2(waitForStatus(*m_queue, id, QStringLiteral("completed")), "process-backed image task did not finish");
  QVERIFY(QFileInfo(dst).size() > 0);
  QCOMPARE(m_queue->taskCategory(id), QStringLiteral("image"));
  QCOMPARE(tempLeftovers(dir.path()).size(), 0);
  QVERIFY(readAll(dst).startsWith(QByteArray::fromHex("89504e47")));
}

void TestTaskQueue::failedRun_keepsPreexistingOutput() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(2);

  const QString output = outDir.filePath(QStringLiteral("user-owned.mp4"));
  const QByteArray sentinel("SENTINEL: must survive a failed run");
  {
    QFile file(output);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(sentinel);
  }

  const int id =
      m_queue->enqueueFFmpegTask(QStringLiteral("failing"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 output, failingVideoArgs(output), 4.0);
  QVERIFY(id > 0);
  QVERIFY(waitForStatus(*m_queue, id, QStringLiteral("failed")));
  QCOMPARE(readAll(output), sentinel);
  QCOMPARE(tempLeftovers(outDir.path()).size(), 0);
}

void TestTaskQueue::successfulRun_replacesPreexistingOutputAtomically() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(2);

  const QString output = outDir.filePath(QStringLiteral("replace-me.mp4"));
  {
    QFile file(output);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("old content");
  }

  const int id =
      m_queue->enqueueFFmpegTask(QStringLiteral("success"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 output, fastVideoArgs(output), 1.0);
  QVERIFY(id > 0);
  QVERIFY(waitForStatus(*m_queue, id, QStringLiteral("completed")));
  QVERIFY(QFileInfo(output).size() > 1000);
  QVERIFY(readAll(output) != QByteArray("old content"));
  QCOMPARE(tempLeftovers(outDir.path()).size(), 0);
}

void TestTaskQueue::directoryOutput_isDetectedAndNeverTrashed() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(2);

  const QString framesDir = outDir.filePath(QStringLiteral("frames"));
  QVERIFY(QDir().mkpath(framesDir));
  const QString pattern = QDir(framesDir).filePath(QStringLiteral("frame_%04d.png"));
  const QStringList args{QStringLiteral("-y"),
                         QStringLiteral("-hide_banner"),
                         QStringLiteral("-v"),
                         QStringLiteral("error"),
                         QStringLiteral("-f"),
                         QStringLiteral("lavfi"),
                         QStringLiteral("-i"),
                         QStringLiteral("testsrc2=size=64x64:rate=5:duration=1"),
                         QStringLiteral("-frames:v"),
                         QStringLiteral("1"),
                         pattern};

  const int id = m_queue->enqueueFFmpegTask(
      QStringLiteral("batch frames"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), framesDir, args, 1.0);
  QVERIFY(id > 0);
  QVERIFY(m_queue->outputIsDirectory(id));
  QVERIFY(waitForStatus(*m_queue, id, QStringLiteral("completed")));
  QVERIFY(m_queue->outputIsDirectory(id));
  QVERIFY(QFileInfo(framesDir).isDir());
  QVERIFY(!QDir(framesDir).entryList(QDir::Files).isEmpty());

  // The queue's trash button must never move a directory (with unrelated user
  // files) to the recycle bin.
  Sysfetch sysfetch;
  QVERIFY(!sysfetch.deleteFile(framesDir));
  QVERIFY(QFileInfo(framesDir).isDir());
  QVERIFY(!QDir(framesDir).entryList(QDir::Files).isEmpty());
  m_queue->removeTask(id);
}

void TestTaskQueue::duplicateQueuedOutput_conflictsAndRenameStaysUnique() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(1);

  const QString output = outDir.filePath(QStringLiteral("same-target.mp4"));
  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const int first =
      m_queue->enqueueFFmpegTask(QStringLiteral("first"), fixture, output, slowVideoArgs(output, 8.0), 8.0);
  QVERIFY(first > 0);
  const int second = m_queue->enqueueFFmpegTask(QStringLiteral("second"), fixture, output, fastVideoArgs(output), 1.0);
  QVERIFY(second > 0);

  const QVariantMap secondTask = taskById(m_queue->tasks(), second);
  QCOMPARE(secondTask.value(QStringLiteral("status")).toString(), QStringLiteral("conflict"));
  QVERIFY(secondTask.value(QStringLiteral("message")).toString().contains(QStringLiteral("队列")));

  m_queue->resolveConflict(second, QStringLiteral("rename"));
  const QVariantMap renamed = taskById(m_queue->tasks(), second);
  QCOMPARE(renamed.value(QStringLiteral("status")).toString(), QStringLiteral("queued"));
  const QString renamedPath = renamed.value(QStringLiteral("outputPath")).toString();
  QVERIFY(!renamedPath.isEmpty());
  QVERIFY2(renamedPath != output, "rename must pick a different path");
  QCOMPARE(QFileInfo(renamedPath).suffix(), QStringLiteral("mp4"));

  m_queue->cancelTask(first);
  m_queue->cancelTask(second);
  // Wait for finalization, not just the badge count: cancelling a running media
  // job only flips its status when the killed process has been reaped.
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("cancelled")) == 2, 30000);
  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 0, 30000);
}

void TestTaskQueue::taskCapabilities_matchTaskState() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(1);

  const QString output = outDir.filePath(QStringLiteral("caps.mp4"));
  const int id =
      m_queue->enqueueFFmpegTask(QStringLiteral("caps"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 output, slowVideoArgs(output, 8.0), 8.0);
  QVERIFY(id > 0);
  QVERIFY(waitForStatus(*m_queue, id, QStringLiteral("running")));
  QVERIFY(m_queue->canPause(id));
  QVERIFY(m_queue->canCancel(id));
  QCOMPARE(m_queue->taskCategory(id), QStringLiteral("media"));
  QVERIFY(!m_queue->outputIsDirectory(id));
  m_queue->cancelTask(id);
  // Same race as concurrency_raisingLimitStartsWaitingJobs: runningCount() is
  // already 0 while the row still reads "running". Wait for the finalized row.
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("cancelled")) == 1, 30000);
  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 0, 30000);
  QCOMPARE(taskById(m_queue->tasks(), id).value(QStringLiteral("status")).toString(), QStringLiteral("cancelled"));
  QVERIFY(!m_queue->canPause(id));
  QVERIFY(!m_queue->canCancel(id));
}

void TestTaskQueue::taskLogTail_isBounded() {
  m_queue->clearFinished();
  const int missing = 987654;
  QVERIFY(m_queue->taskLogTail(missing, 10).isEmpty());

  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  const QString output = outDir.filePath(QStringLiteral("logtail.mp4"));
  const int id =
      m_queue->enqueueFFmpegTask(QStringLiteral("log tail"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 output, failingVideoArgs(output), 1.0);
  QVERIFY(id > 0);
  QVERIFY(waitForStatus(*m_queue, id, QStringLiteral("failed")));
  QVERIFY(!m_queue->taskLog(id).isEmpty());
  const QString tail = m_queue->taskLogTail(id, 16);
  QVERIFY(tail.size() <= 16);
  QVERIFY(m_queue->taskLogTail(id, 0).isEmpty());
  QCOMPARE(m_queue->taskLogTail(id, 1 << 20), m_queue->taskLog(id));
}

void TestTaskQueue::history_corruptFileBackedUp() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString historyPath = dir.filePath(QStringLiteral("ffchan_history.json"));
  {
    QFile file(historyPath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{ this is not json ");
  }

  TaskQueueManager queue(m_ffmpeg.get(), m_image.get(), m_doc.get());
  queue.initHistory(historyPath, true);
  QVERIFY(queue.tasks().isEmpty());

  const QStringList entries = QDir(dir.path()).entryList(QDir::Files);
  bool backedUp = false;
  for (const QString &name : entries) {
    if (name.startsWith(QStringLiteral("ffchan_history.json.bad-")))
      backedUp = true;
  }
  QVERIFY2(backedUp, "corrupt history must be preserved as a .bad-* backup");
  QVERIFY(!QFileInfo::exists(historyPath));
}

void TestTaskQueue::history_persistsCpuPriority() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString historyPath = dir.filePath(QStringLiteral("ffchan_history.json"));

  TaskQueueManager queue(m_ffmpeg.get(), m_image.get(), m_doc.get());
  queue.initHistory(historyPath, true);
  queue.setMaxConcurrency(1);

  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  const QString output = outDir.filePath(QStringLiteral("history.mp4"));
  const int id =
      queue.enqueueFFmpegTask(QStringLiteral("history"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                              output, fastVideoArgs(output), 1.0, QStringLiteral("low"));
  QVERIFY(id > 0);
  QVERIFY(waitForStatus(queue, id, QStringLiteral("completed")));
  QTest::qWait(700); // history save is debounced by 400 ms

  QFile file(historyPath);
  QVERIFY2(file.open(QIODevice::ReadOnly), "history file was not written");
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
  QVERIFY(doc.isObject());
  const QJsonArray tasks = doc.object().value(QStringLiteral("tasks")).toArray();
  QCOMPARE(tasks.size(), 1);
  QCOMPARE(tasks.at(0).toObject().value(QStringLiteral("cpuPriority")).toString(), QStringLiteral("low"));
}

void TestTaskQueue::history_toggleOffAndOnPreservesHistory() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString historyPath = dir.filePath(QStringLiteral("ffchan_history.json"));

  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  const QString output = outDir.filePath(QStringLiteral("kept.mp4"));

  {
    TaskQueueManager queue(m_ffmpeg.get(), m_image.get(), m_doc.get());
    queue.initHistory(historyPath, true);
    queue.setMaxConcurrency(1);
    const int id = queue.enqueueFFmpegTask(QStringLiteral("saved-task"),
                                           FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output,
                                           fastVideoArgs(output), 1.0);
    QVERIFY(id > 0);
    QVERIFY(waitForStatus(queue, id, QStringLiteral("completed")));
    QTest::qWait(700); // wait for the 400 ms debounced history write

    // Turning history off must stop writing without deleting existing history.
    queue.setHistoryEnabled(false);
    QVERIFY(QFileInfo::exists(historyPath));
  }

  // Reopen with history disabled (nothing loaded), then turn history back on.
  TaskQueueManager reopened(m_ffmpeg.get(), m_image.get(), m_doc.get());
  reopened.initHistory(historyPath, false);
  QVERIFY(reopened.tasks().isEmpty());

  reopened.setHistoryEnabled(true);
  const QVariantList restored = reopened.tasks();
  QCOMPARE(restored.size(), 1);
  QCOMPARE(restored.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("saved-task"));

  QFile file(historyPath);
  QVERIFY(file.open(QIODevice::ReadOnly));
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
  QCOMPARE(doc.object().value(QStringLiteral("tasks")).toArray().size(), 1);
}

void TestTaskQueue::history_reEnableMergesWithCurrentSessionTasks() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString historyPath = dir.filePath(QStringLiteral("ffchan_history.json"));

  QJsonObject oldTask;
  oldTask[QStringLiteral("id")] = 1;
  oldTask[QStringLiteral("title")] = QStringLiteral("previous-session");
  oldTask[QStringLiteral("category")] = QStringLiteral("media");
  oldTask[QStringLiteral("inputPath")] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  oldTask[QStringLiteral("outputPath")] = dir.filePath(QStringLiteral("old.mp4"));
  oldTask[QStringLiteral("status")] = QStringLiteral("completed");
  QJsonObject root;
  root[QStringLiteral("version")] = 1;
  root[QStringLiteral("tasks")] = QJsonArray{oldTask};
  {
    QFile file(historyPath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(root).toJson());
  }

  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  const QString output = outDir.filePath(QStringLiteral("new.mp4"));

  TaskQueueManager queue(m_ffmpeg.get(), m_image.get(), m_doc.get());
  queue.initHistory(historyPath, false);
  queue.setMaxConcurrency(1);
  const int liveId = queue.enqueueFFmpegTask(QStringLiteral("current-session"),
                                             FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output,
                                             fastVideoArgs(output), 1.0);
  QCOMPARE(liveId, 1);
  QVERIFY(waitForStatus(queue, liveId, QStringLiteral("completed")));

  // Re-enabling mid-session must load previous-session (reassigning colliding ID 1)
  // and keep current-session first in newest-first order.
  queue.setHistoryEnabled(true);
  const QVariantList all = queue.tasks();
  QCOMPARE(all.size(), 2);
  QCOMPARE(all.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("current-session"));
  QCOMPARE(all.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("previous-session"));
  QVERIFY(all.at(0).toMap().value(QStringLiteral("id")).toInt() !=
          all.at(1).toMap().value(QStringLiteral("id")).toInt());
}

void TestTaskQueue::resolveAllConflicts_replaceAll() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(2);
  m_queue->setOverwriteWarnEnabled(true);

  QVector<QString> outputs;
  for (int i = 0; i < 3; ++i) {
    const QString output = outDir.filePath(QStringLiteral("batch-replace-%1.mp4").arg(i));
    QFile f(output);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("sentinel");
    f.close();
    outputs << output;
    const int id = m_queue->enqueueFFmpegTask(QStringLiteral("replace %1").arg(i),
                                              FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output,
                                              fastVideoArgs(output), 1.0);
    QVERIFY(id > 0);
  }

  QCOMPARE(m_queue->conflictCount(), 3);
  QSignalSpy resolvedSpy(m_queue.get(), &TaskQueueManager::conflictsResolved);
  m_queue->resolveAllConflicts(QStringLiteral("replace"));
  QCOMPARE(resolvedSpy.count(), 1);
  QCOMPARE(resolvedSpy.first().at(0).toInt(), 3);
  QCOMPARE(m_queue->conflictCount(), 0);

  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("completed")) == 3, 60000);
  for (const QString &output : outputs) {
    QVERIFY2(QFileInfo(output).size() > 1000, qPrintable(output + " was not replaced"));
  }
  m_queue->setOverwriteWarnEnabled(false);
  m_queue->clearFinished();
}

void TestTaskQueue::resolveAllConflicts_renameAllUnique() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(2);
  m_queue->setOverwriteWarnEnabled(true);

  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QStringList originalPaths;
  for (int i = 0; i < 3; ++i) {
    const QString output = outDir.filePath(QStringLiteral("batch-rename-%1.mp4").arg(i));
    QFile f(output);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("sentinel");
    f.close();
    originalPaths << output;
    QVERIFY(m_queue->enqueueFFmpegTask(QStringLiteral("rename %1").arg(i), fixture, output, fastVideoArgs(output),
                                       1.0) > 0);
  }
  QCOMPARE(m_queue->conflictCount(), 3);
  m_queue->resolveAllConflicts(QStringLiteral("rename"));
  QCOMPARE(m_queue->conflictCount(), 0);

  // Every conflicted task must own a distinct, non-conflicting output path.
  QSet<QString> chosen;
  for (const QVariant &entry : m_queue->tasks()) {
    const QVariantMap task = entry.toMap();
    const QString path = task.value(QStringLiteral("outputPath")).toString();
    if (task.value(QStringLiteral("status")).toString() == QStringLiteral("queued") ||
        task.value(QStringLiteral("status")).toString() == QStringLiteral("running") ||
        task.value(QStringLiteral("status")).toString() == QStringLiteral("completed")) {
      QVERIFY2(!originalPaths.contains(path), qPrintable("rename kept a conflicting path: " + path));
      QVERIFY2(!chosen.contains(path), qPrintable("duplicate renamed path: " + path));
      chosen.insert(path);
    }
  }
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("completed")) == 3, 60000);
  m_queue->setOverwriteWarnEnabled(false);
  m_queue->clearFinished();

  // Queue-duplicate conflicts (target does not exist yet) also resolve uniquely.
  m_queue->setMaxConcurrency(1);
  const QString shared = outDir.filePath(QStringLiteral("shared-name.mp4"));
  const int first =
      m_queue->enqueueFFmpegTask(QStringLiteral("first"), fixture, shared, slowVideoArgs(shared, 6.0), 6.0);
  const int second = m_queue->enqueueFFmpegTask(QStringLiteral("second"), fixture, shared, fastVideoArgs(shared), 1.0);
  QVERIFY(first > 0 && second > 0);
  QCOMPARE(m_queue->conflictCount(), 1);
  m_queue->resolveAllConflicts(QStringLiteral("rename"));
  QCOMPARE(m_queue->conflictCount(), 0);
  const QString renamed = taskById(m_queue->tasks(), second).value(QStringLiteral("outputPath")).toString();
  QVERIFY2(renamed != shared, "queue-duplicate conflict was not renamed");
  m_queue->cancelTask(first);
  m_queue->cancelTask(second);
  // clearFinished() must not run while the killed process is still unwinding, or
  // its leftover "running" row leaks into the next test.
  QTRY_VERIFY_WITH_TIMEOUT(countStatus(m_queue->tasks(), QStringLiteral("cancelled")) == 2, 30000);
  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 0, 30000);
  m_queue->clearFinished();
}

void TestTaskQueue::resolveAllConflicts_skipAll() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(2);
  m_queue->setOverwriteWarnEnabled(true);

  const QString fixture = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QVector<int> ids;
  for (int i = 0; i < 2; ++i) {
    const QString output = outDir.filePath(QStringLiteral("batch-skip-%1.mp4").arg(i));
    QFile f(output);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("sentinel");
    f.close();
    ids << m_queue->enqueueFFmpegTask(QStringLiteral("skip %1").arg(i), fixture, output, fastVideoArgs(output), 1.0);
  }
  QCOMPARE(m_queue->conflictCount(), 2);
  m_queue->resolveAllConflicts(QStringLiteral("skip"));
  QCOMPARE(m_queue->conflictCount(), 0);
  for (int id : ids) {
    const QVariantMap task = taskById(m_queue->tasks(), id);
    QCOMPARE(task.value(QStringLiteral("status")).toString(), QStringLiteral("cancelled"));
    QCOMPARE(task.value(QStringLiteral("message")).toString(), QStringLiteral("已跳过"));
  }
  QCOMPARE(m_queue->runningCount(), 0);
  m_queue->setOverwriteWarnEnabled(false);
  m_queue->clearFinished();
}

void TestTaskQueue::resolveAllConflicts_invalidActionIsNoop() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setOverwriteWarnEnabled(true);

  const QString output = outDir.filePath(QStringLiteral("noop-conflict.mp4"));
  QFile f(output);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write("sentinel");
  f.close();
  const int id =
      m_queue->enqueueFFmpegTask(QStringLiteral("noop"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 output, fastVideoArgs(output), 1.0);
  QVERIFY(id > 0);
  QCOMPARE(m_queue->conflictCount(), 1);
  m_queue->resolveAllConflicts(QStringLiteral("bogus"));
  QCOMPARE(m_queue->conflictCount(), 1);
  QCOMPARE(taskById(m_queue->tasks(), id).value(QStringLiteral("status")).toString(), QStringLiteral("conflict"));
  m_queue->resolveConflict(id, QStringLiteral("skip"));
  m_queue->setOverwriteWarnEnabled(false);
  m_queue->clearFinished();
}

void TestTaskQueue::taskErrorMessage_isUntruncated() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(2);
  m_queue->setOverwriteWarnEnabled(false);

  const QString output = outDir.filePath(QStringLiteral("full-error.mp4"));
  const int id = m_queue->enqueueFFmpegTask(QStringLiteral("full error"),
                                            FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output,
                                            failingVideoArgs(output), 1.0);
  QVERIFY(id > 0);
  QVERIFY(waitForStatus(*m_queue, id, QStringLiteral("failed")));

  const QString message = m_queue->taskErrorMessage(id);
  QCOMPARE(message, taskById(m_queue->tasks(), id).value(QStringLiteral("message")).toString());
  QVERIFY2(message.contains(QStringLiteral("退出码")), qPrintable(message));
  QVERIFY2(message.contains(QStringLiteral("definitely_not_a_real_filter")), qPrintable(message));
  QVERIFY2(message.length() > 120, "failure reason was truncated in C++");

  // Document service failure text must also be preserved verbatim.
  const int docId = m_queue->enqueueDocumentTask(QStringLiteral("missing document"),
                                                 outDir.filePath(QStringLiteral("does-not-exist.docx")),
                                                 outDir.filePath(QStringLiteral("doc-out.pdf")));
  QVERIFY(docId > 0);
  QVERIFY(waitForStatus(*m_queue, docId, QStringLiteral("failed")));
  QVERIFY2(m_queue->taskErrorMessage(docId).contains(QStringLiteral("输入文档不存在")),
           qPrintable(m_queue->taskErrorMessage(docId)));
  m_queue->clearFinished();
}

QTEST_MAIN(TestTaskQueue)
#include "tst_task_queue.moc"
