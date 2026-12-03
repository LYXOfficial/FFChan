#include <QtTest>

#include "services/LinuxFFmpegSetup.h"

#include <QStandardPaths>

using namespace FFChan;

class TestLinuxFFmpegSetup : public QObject {
  Q_OBJECT

private slots:
  void inspectEnvironment_detectsLinuxFields();
  void inspectEnvironment_rejectsInvalidPath();
  void supported_matchesPlatform();

  // Pure helpers behind the Windows portable-binary installer.  These run on
  // every host: no process, network or Windows API is touched.
  void binaryArchPart_mapsCpuArchitecture_data();
  void binaryArchPart_mapsCpuArchitecture();
  void binaryDownloadUrl_buildsBtbNUrls_data();
  void binaryDownloadUrl_buildsBtbNUrls();
  void chooseInstallDir_prefersWritableAppDir();
  void installedFfmpegPath_usesPlatformBinaryName();
  void windowsPowerShellArgs_areNonInteractive();
  void windowsInstallScript_containsDownloadExtractAndCleanup();
};

void TestLinuxFFmpegSetup::inspectEnvironment_detectsLinuxFields() {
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
#elif defined(Q_OS_WIN)
  QVERIFY(setup.supported());
  const QVariantMap info = setup.inspectEnvironment();
  QVERIFY(info.value(QStringLiteral("supported")).toBool());
  QVERIFY(info.value(QStringLiteral("canBinaryInstall")).toBool());
  QVERIFY(!info.value(QStringLiteral("portableDir")).toString().isEmpty());
  const QString arch = info.value(QStringLiteral("arch")).toString();
  QVERIFY(arch == QStringLiteral("win64") || arch == QStringLiteral("winarm64"));

  const QString sysFFmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
  if (!sysFFmpeg.isEmpty()) {
    QVERIFY(info.value(QStringLiteral("ffmpegValid")).toBool());
    QVERIFY(!info.value(QStringLiteral("ffmpegVersion")).toString().isEmpty());
  }
#else
  QVERIFY(!setup.supported());
  const QVariantMap info = setup.inspectEnvironment();
  QVERIFY(!info.value(QStringLiteral("supported")).toBool());
#endif
}

void TestLinuxFFmpegSetup::inspectEnvironment_rejectsInvalidPath() {
  LinuxFFmpegSetup setup;
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
  const QVariantMap info = setup.inspectEnvironment(QStringLiteral("/nonexistent/path/to/ffmpeg"));
  QVERIFY(!info.value(QStringLiteral("ffmpegValid")).toBool());
  QVERIFY(info.value(QStringLiteral("ffmpegVersion")).toString().isEmpty());
#else
  QSKIP("Unsupported platform");
#endif
}

void TestLinuxFFmpegSetup::supported_matchesPlatform() {
  LinuxFFmpegSetup setup;
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
  QVERIFY2(setup.supported(), "Linux and Windows both provide the FFmpeg setup backend");
#else
  QVERIFY(!setup.supported());
#endif
}

void TestLinuxFFmpegSetup::binaryArchPart_mapsCpuArchitecture_data() {
  QTest::addColumn<QString>("cpuArch");
  QTest::addColumn<bool>("windows");
  QTest::addColumn<QString>("expected");

  QTest::newRow("linux-x86_64") << "x86_64" << false << "linux64";
  QTest::newRow("linux-amd64-upper") << "AMD64" << false << "linux64";
  QTest::newRow("linux-aarch64") << "aarch64" << false << "linuxarm64";
  QTest::newRow("linux-arm64") << "arm64" << false << "linuxarm64";
  QTest::newRow("linux-unknown") << "i686" << false << "linux64";
  QTest::newRow("win-x86_64") << "x86_64" << true << "win64";
  QTest::newRow("win-amd64-upper") << "AMD64" << true << "win64";
  QTest::newRow("win-arm64") << "arm64" << true << "winarm64";
  QTest::newRow("win-aarch64") << "aarch64" << true << "winarm64";
  QTest::newRow("win-empty") << "" << true << "win64";
}

void TestLinuxFFmpegSetup::binaryArchPart_mapsCpuArchitecture() {
  QFETCH(QString, cpuArch);
  QFETCH(bool, windows);
  QFETCH(QString, expected);

  QCOMPARE(LinuxFFmpegSetup::binaryArchPart(cpuArch, windows), expected);
}

void TestLinuxFFmpegSetup::binaryDownloadUrl_buildsBtbNUrls_data() {
  QTest::addColumn<QString>("cpuArch");
  QTest::addColumn<bool>("windows");
  QTest::addColumn<bool>("mirror");
  QTest::addColumn<QString>("expected");

  const QString base = QStringLiteral("https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/");

  QTest::newRow("win64-static-gpl") << "x86_64" << true << false
                                    << base + QStringLiteral("ffmpeg-master-latest-win64-gpl.zip");
  QTest::newRow("winarm64-mirror") << "aarch64" << true << true
                                   << QStringLiteral("https://gh-proxy.com/") + base +
                                          QStringLiteral("ffmpeg-master-latest-winarm64-gpl.zip");
  // Regression: the Linux portable URL must stay exactly what the existing
  // sh/tar.xz installer has always downloaded.
  QTest::newRow("linux64-tarxz") << "x86_64" << false << false
                                 << base + QStringLiteral("ffmpeg-master-latest-linux64-gpl.tar.xz");
  QTest::newRow("linuxarm64-tarxz-mirror")
      << "arm64" << false << true
      << QStringLiteral("https://gh-proxy.com/") + base + QStringLiteral("ffmpeg-master-latest-linuxarm64-gpl.tar.xz");
}

void TestLinuxFFmpegSetup::binaryDownloadUrl_buildsBtbNUrls() {
  QFETCH(QString, cpuArch);
  QFETCH(bool, windows);
  QFETCH(bool, mirror);
  QFETCH(QString, expected);

  QCOMPARE(LinuxFFmpegSetup::binaryDownloadUrl(cpuArch, windows, mirror), expected);
}

void TestLinuxFFmpegSetup::chooseInstallDir_prefersWritableAppDir() {
  const QString appDir = QStringLiteral("/opt/FFChan");
  const QString dataDir = QStringLiteral("/home/user/.local/share/FFChan");

  const QString portable = LinuxFFmpegSetup::chooseInstallDir(appDir, dataDir, true);
  QCOMPARE(portable, appDir + QStringLiteral("/ffmpeg"));
  QVERIFY2(LinuxFFmpegSetup::isPortableTarget(portable, appDir),
           "a writable app-dir install must be detected as the portable target");

  const QString perUser = LinuxFFmpegSetup::chooseInstallDir(appDir, dataDir, false);
  QCOMPARE(perUser, dataDir + QStringLiteral("/ffmpeg"));
  QVERIFY2(!LinuxFFmpegSetup::isPortableTarget(perUser, appDir),
           "a data-dir install must be recorded in settings, not treated as portable");

  // Trailing separators/normalisation must not change the portable decision.
  QVERIFY(LinuxFFmpegSetup::isPortableTarget(appDir + QStringLiteral("/ffmpeg"), appDir + QLatin1Char('/')));
  QVERIFY(!LinuxFFmpegSetup::isPortableTarget(QString(), appDir));
  QVERIFY(!LinuxFFmpegSetup::isPortableTarget(portable, QString()));
}

void TestLinuxFFmpegSetup::installedFfmpegPath_usesPlatformBinaryName() {
  QCOMPARE(LinuxFFmpegSetup::installedFfmpegPath(QStringLiteral("/tmp/ffchan/ffmpeg"), true),
           QStringLiteral("/tmp/ffchan/ffmpeg/ffmpeg.exe"));
  QCOMPARE(LinuxFFmpegSetup::installedFfmpegPath(QStringLiteral("/tmp/ffchan/ffmpeg"), false),
           QStringLiteral("/tmp/ffchan/ffmpeg/ffmpeg"));
}

void TestLinuxFFmpegSetup::windowsPowerShellArgs_areNonInteractive() {
  const QStringList expected{QStringLiteral("-NoProfile"),       QStringLiteral("-NonInteractive"),
                             QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                             QStringLiteral("-Command"),         QStringLiteral("-")};
  QCOMPARE(LinuxFFmpegSetup::windowsPowerShellArgs(), expected);
}

void TestLinuxFFmpegSetup::windowsInstallScript_containsDownloadExtractAndCleanup() {
  const QString url = LinuxFFmpegSetup::binaryDownloadUrl(QStringLiteral("x86_64"), true, true);
  const QString target = QStringLiteral("C:/Program Files/FFChan/ffmpeg");
  const QString tempBase = QStringLiteral("C:/Users/O'Brien/AppData/Local/Temp/ffchan_ffmpeg_install_7");
  const QString zip = tempBase + QStringLiteral("/ffmpeg.zip");
  const QString extract = tempBase + QStringLiteral("/extract");

  const QString script = LinuxFFmpegSetup::windowsInstallScript(url, target, zip, extract);

  // Download: curl.exe when present, PowerShell Invoke-WebRequest otherwise.
  QVERIFY(script.contains(QStringLiteral("curl.exe")));
  QVERIFY(script.contains(QStringLiteral("Invoke-WebRequest -UseBasicParsing")));
  QVERIFY2(script.contains(QStringLiteral("Get-Command curl.exe")),
           "the script must detect curl.exe before using Invoke-WebRequest");
  // Extract: bsdtar (tar.exe) when present, Expand-Archive otherwise.
  QVERIFY(script.contains(QStringLiteral("tar.exe -xf")));
  QVERIFY(script.contains(QStringLiteral("Expand-Archive -LiteralPath")));
  // Both binaries, shared-build DLLs, and the post-install version check.
  QVERIFY(script.contains(QStringLiteral("ffmpeg.exe")));
  QVERIFY(script.contains(QStringLiteral("ffprobe.exe")));
  QVERIFY(script.contains(QStringLiteral("*.dll")));
  QVERIFY(script.contains(QStringLiteral("-version")));
  QVERIFY2(script.contains(QStringLiteral("$LASTEXITCODE")), "download/extract failures must abort the install script");
  // Temp zip + extraction directory are removed on success and on failure.
  QVERIFY(script.contains(QStringLiteral("} finally {")));
  QCOMPARE(script.count(QStringLiteral("Remove-Item -LiteralPath")), 2);
  QVERIFY(script.contains(QStringLiteral("$zip")));
  QVERIFY(script.contains(QStringLiteral("$extract")));
  // Paths are single-quoted; an embedded apostrophe is doubled (PowerShell).
  QVERIFY(script.contains(QStringLiteral("'C:/Program Files/FFChan/ffmpeg'")));
  QVERIFY(script.contains(QStringLiteral("'C:/Users/O''Brien/AppData/Local/Temp/ffchan_ffmpeg_install_7/ffmpeg.zip'")));
  QVERIFY(script.contains(QStringLiteral("'C:/Users/O''Brien/AppData/Local/Temp/ffchan_ffmpeg_install_7/extract'")));
  // The URL is injected once and no template token is left behind.
  QVERIFY(script.contains(url));
  QVERIFY(!script.contains(QStringLiteral("__URL__")));
  QVERIFY(!script.contains(QStringLiteral("__ZIP__")));
  QVERIFY(!script.contains(QStringLiteral("__EXTRACT__")));
  QVERIFY(!script.contains(QStringLiteral("__TARGET__")));
}

QTEST_MAIN(TestLinuxFFmpegSetup)
#include "tst_linux_ffmpeg_setup.moc"
