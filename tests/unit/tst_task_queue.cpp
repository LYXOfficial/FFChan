// TaskQueueManager tests: concurrency window, pause/resume/cancel per job.
//
// The queue runs real ffmpeg processes generated with lavfi (no fixture media
// needed) and deliberately uses a slow preset so the tests can observe two
// jobs overlapping in the concurrency window.
#include "support/ffchan_test.h"

#include "app/Settings.h"
#include "core/TaskQueueManager.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSettings>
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
          QStringLiteral("testsrc2=size=640x360:rate=30:duration=%1")
              .arg(seconds, 0, 'f', 0),
          QStringLiteral("-c:v"),
          QStringLiteral("libx264"),
          QStringLiteral("-preset"),
          QStringLiteral("veryslow"),
          QStringLiteral("-crf"),
          QStringLiteral("30"),
          output};
}

int countStatus(const QVariantList &tasks, const QString &status) {
  int count = 0;
  for (const QVariant &entry : tasks) {
    if (entry.toMap().value(QStringLiteral("status")).toString() == status) ++count;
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

} // namespace

class TestTaskQueue : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  void maxConcurrency_defaultsToTwo();
  void maxConcurrency_clampsToSupportedRange();
  void concurrency_runsAtMostConfiguredJobs();
  void concurrency_raisingLimitStartsWaitingJobs();
  void pauseResumeAndCancel_applyToSingleJob();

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
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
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
    const QString output =
        outDir.filePath(QStringLiteral("concurrent-%1.mp4").arg(i));
    const int id = m_queue->enqueueFFmpegTask(QStringLiteral("concurrent %1").arg(i),
                                              fixture, output,
                                              slowVideoArgs(output, 6.0), 6.0);
    QVERIFY2(id > 0, "enqueueFFmpegTask returned no task id");
  }

  QElapsedTimer timer;
  timer.start();
  int maxRunning = 0;
  while (timer.elapsed() < 120000) {
    const QVariantList tasks = m_queue->tasks();
    maxRunning = qMax(maxRunning, countStatus(tasks, QStringLiteral("running")));
    if (countUnfinished(tasks) == 0) break;
    QTest::qWait(25);
  }

  QCOMPARE(m_queue->runningCount(), 0);
  QCOMPARE(countStatus(m_queue->tasks(), QStringLiteral("completed")), 4);
  QCOMPARE(maxRunning, 2); // the window is honoured, and it is actually filled

  for (int i = 0; i < 4; ++i) {
    const QString output = outDir.filePath(QStringLiteral("concurrent-%1.mp4").arg(i));
    QVERIFY2(QFileInfo(output).size() > 0,
             qPrintable(QStringLiteral("job %1 produced no output").arg(i)));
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
  const int firstId = m_queue->enqueueFFmpegTask(QStringLiteral("raise 1"), fixture, first,
                                                   slowVideoArgs(first, 8.0), 8.0);
  const int secondId = m_queue->enqueueFFmpegTask(QStringLiteral("raise 2"), fixture, second,
                                                    slowVideoArgs(second, 8.0), 8.0);
  QVERIFY(firstId > 0 && secondId > 0);

  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 1, 20000);
  QCOMPARE(countStatus(m_queue->tasks(), QStringLiteral("queued")), 1);

  m_queue->setMaxConcurrency(2);
  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 2, 20000);

  m_queue->cancelTask(firstId);
  m_queue->cancelTask(secondId);
  QTRY_VERIFY_WITH_TIMEOUT(m_queue->runningCount() == 0, 20000);
  QCOMPARE(countStatus(m_queue->tasks(), QStringLiteral("cancelled")), 2);
}

void TestTaskQueue::pauseResumeAndCancel_applyToSingleJob() {
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());
  m_queue->clearFinished();
  m_queue->setMaxConcurrency(1);

  const QString output = outDir.filePath(QStringLiteral("pausable.mp4"));
  const int id = m_queue->enqueueFFmpegTask(
      QStringLiteral("pausable"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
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

QTEST_MAIN(TestTaskQueue)
#include "tst_task_queue.moc"
