#include <QtTest>

#include "services/LinuxFFmpegSetup.h"

#include <QStandardPaths>

using namespace FFChan;

class TestLinuxFFmpegSetup : public QObject {
  Q_OBJECT

private slots:
  void inspectEnvironment_detectsLinuxFields() {
    LinuxFFmpegSetup setup;
#if defined(Q_OS_LINUX)
    QVERIFY(setup.supported());
    const QVariantMap info = setup.inspectEnvironment();
    QVERIFY(info.value(QStringLiteral("supported")).toBool());
    QVERIFY(!info.value(QStringLiteral("distroName")).toString().isEmpty());
    QVERIFY(!info.value(QStringLiteral("drmFixCommand")).toString().isEmpty());

    const QString sysFFmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (!sysFFmpeg.isEmpty()) {
      QVERIFY(info.value(QStringLiteral("ffmpegValid")).toBool());
      QVERIFY(!info.value(QStringLiteral("ffmpegVersion")).toString().isEmpty());
      QVERIFY(!info.value(QStringLiteral("scannedPaths")).toStringList().isEmpty());
    }
#else
    QVERIFY(!setup.supported());
    const QVariantMap info = setup.inspectEnvironment();
    QVERIFY(!info.value(QStringLiteral("supported")).toBool());
#endif
  }

  void inspectEnvironment_rejectsInvalidPath() {
    LinuxFFmpegSetup setup;
#if defined(Q_OS_LINUX)
    const QVariantMap info = setup.inspectEnvironment(QStringLiteral("/nonexistent/path/to/ffmpeg"));
    QVERIFY(!info.value(QStringLiteral("ffmpegValid")).toBool());
    QVERIFY(info.value(QStringLiteral("ffmpegVersion")).toString().isEmpty());
#else
    QSKIP("Linux-only test");
#endif
  }
};

QTEST_MAIN(TestLinuxFFmpegSetup)
#include "tst_linux_ffmpeg_setup.moc"
