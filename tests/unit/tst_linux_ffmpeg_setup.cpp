#include <QtTest>

#include "services/LinuxFFmpegSetup.h"

#include <QSignalSpy>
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

  // task-14: real mirror/source ids + winget package-manager track.
  void binaryDownloadUrlForSource_buildsPerSourceUrls_data();
  void binaryDownloadUrlForSource_buildsPerSourceUrls();
  void binarySourceCatalogue_matchesPlatform();
  void sourceAvailability_matrix_data();
  void sourceAvailability_matrix();
  void sourceTrack_classifiesTracks();
  void wingetInstallArgs_buildsCommand();
  void parseWingetAvailability_readsWhereOutput_data();
  void parseWingetAvailability_readsWhereOutput();
  void parseWhereExecutable_picksMatchingLine();
  void wingetPackageMissing_detectsMissingId();
  void wingetFfmpegSearchRoots_usesLocalAppData();
  void isPathUnderDirectory_handlesPrefixes();
  void startBinaryInstallFrom_wingetOnlyFailsOnLinux();
};

void TestLinuxFFmpegSetup::inspectEnvironment_detectsLinuxFields() {
  LinuxFFmpegSetup setup;
#if defined(Q_OS_LINUX)
  QVERIFY(setup.supported());
  const QVariantMap info = setup.inspectEnvironment();
  QVERIFY(info.value(QStringLiteral("supported")).toBool());
  QVERIFY(!info.value(QStringLiteral("distroName")).toString().isEmpty());
  QVERIFY(!info.value(QStringLiteral("drmFixCommand")).toString().isEmpty());

  QCOMPARE(info.value(QStringLiteral("binarySources")).toStringList(),
           (QStringList{QStringLiteral("github"), QStringLiteral("jellyfin"), QStringLiteral("ghproxy"),
                        QStringLiteral("ghfast")}));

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
                                   << QStringLiteral("https://gh-proxy.org/") + base +
                                          QStringLiteral("ffmpeg-master-latest-winarm64-gpl.zip");
  // Regression: the Linux portable URL must stay exactly what the existing
  // sh/tar.xz installer has always downloaded.
  QTest::newRow("linux64-tarxz") << "x86_64" << false << false
                                 << base + QStringLiteral("ffmpeg-master-latest-linux64-gpl.tar.xz");
  QTest::newRow("linuxarm64-tarxz-mirror")
      << "arm64" << false << true
      << QStringLiteral("https://gh-proxy.org/") + base + QStringLiteral("ffmpeg-master-latest-linuxarm64-gpl.tar.xz");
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

// ---------------------------------------------------------------------------
// task-14: source/mirror ids + winget track
// ---------------------------------------------------------------------------

void TestLinuxFFmpegSetup::binaryDownloadUrlForSource_buildsPerSourceUrls_data() {
  QTest::addColumn<QString>("source");
  QTest::addColumn<QString>("cpuArch");
  QTest::addColumn<bool>("windows");
  QTest::addColumn<QString>("expected");

  const QString base = QStringLiteral("https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/");
  const QString win64 = base + QStringLiteral("ffmpeg-master-latest-win64-gpl.zip");
  const QString winArm = base + QStringLiteral("ffmpeg-master-latest-winarm64-gpl.zip");
  const QString linux64 = base + QStringLiteral("ffmpeg-master-latest-linux64-gpl.tar.xz");
  const QString linuxArm = base + QStringLiteral("ffmpeg-master-latest-linuxarm64-gpl.tar.xz");

  QTest::newRow("github-win64") << "github" << "x86_64" << true << win64;
  QTest::newRow("jellyfin-win64") << "jellyfin" << "x86_64" << true
                                  << QStringLiteral("https://mirror.lzu.edu.cn/jellyfin/ffmpeg/windows/8.x/8.1.3-2/"
                                                    "win64/jellyfin-ffmpeg_8.1.3-2_portable_win64-clang-gpl.zip");
  QTest::newRow("jellyfin-winarm64") << "jellyfin" << "arm64" << true
                                     << QStringLiteral(
                                            "https://mirror.lzu.edu.cn/jellyfin/ffmpeg/windows/8.x/8.1.3-2/"
                                            "winarm64/jellyfin-ffmpeg_8.1.3-2_portable_winarm64-clang-gpl.zip");
  QTest::newRow("jellyfin-linux64") << "jellyfin" << "x86_64" << false
                                    << QStringLiteral("https://mirror.lzu.edu.cn/jellyfin/ffmpeg/linux/8.x/8.1.3-2/"
                                                      "amd64/jellyfin-ffmpeg_8.1.3-2_portable_linux64-gpl.tar.xz");
  QTest::newRow("jellyfin-linuxarm64") << "jellyfin" << "aarch64" << false
                                       << QStringLiteral(
                                              "https://mirror.lzu.edu.cn/jellyfin/ffmpeg/linux/8.x/8.1.3-2/"
                                              "arm64/jellyfin-ffmpeg_8.1.3-2_portable_linuxarm64-gpl.tar.xz");
  QTest::newRow("ghproxy-winarm64") << "ghproxy" << "aarch64" << true
                                    << QStringLiteral("https://gh-proxy.org/") + winArm;
  QTest::newRow("ghfast-linux64") << "ghfast" << "x86_64" << false << QStringLiteral("https://ghfast.top/") + linux64;
  QTest::newRow("ghfast-linuxarm64") << "ghfast" << "arm64" << false
                                     << QStringLiteral("https://ghfast.top/") + linuxArm;
  QTest::newRow("gyan-win64") << "gyan" << "x86_64" << true
                              << QStringLiteral("https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip");
  // gyan has no winarm64 (or non-Windows) archive: fall back to official BtbN.
  QTest::newRow("gyan-winarm64-falls-back") << "gyan" << "arm64" << true << winArm;
  QTest::newRow("gyan-linux-falls-back") << "gyan" << "x86_64" << false << linux64;
  QTest::newRow("unknown-source-falls-back") << "definitely-not-a-source" << "x86_64" << true << win64;
  QTest::newRow("gh-proxy-alias") << "GH-PROXY" << "x86_64" << false
                                  << QStringLiteral("https://gh-proxy.org/") + linux64;
}

void TestLinuxFFmpegSetup::binaryDownloadUrlForSource_buildsPerSourceUrls() {
  QFETCH(QString, source);
  QFETCH(QString, cpuArch);
  QFETCH(bool, windows);
  QFETCH(QString, expected);

  QCOMPARE(LinuxFFmpegSetup::binaryDownloadUrlForSource(source, cpuArch, windows), expected);
}

void TestLinuxFFmpegSetup::binarySourceCatalogue_matchesPlatform() {
  const QStringList windows = LinuxFFmpegSetup::binarySourceIds(true);
  QCOMPARE(windows, (QStringList{QStringLiteral("github"), QStringLiteral("jellyfin"), QStringLiteral("ghproxy"),
                                 QStringLiteral("ghfast"), QStringLiteral("gyan")}));
  QCOMPARE(LinuxFFmpegSetup::binarySourceIds(false),
           (QStringList{QStringLiteral("github"), QStringLiteral("jellyfin"), QStringLiteral("ghproxy"),
                        QStringLiteral("ghfast")}));
  QVERIFY2(!windows.contains(QStringLiteral("winget")),
           "winget is a separate package-manager track, not a binary source id");

  // Availability lookup primitives use where.exe, not a shell.
  QCOMPARE(LinuxFFmpegSetup::wingetExecutableLookupProgram(), QStringLiteral("where"));
  QCOMPARE(LinuxFFmpegSetup::wingetExecutableLookupArgs(QStringLiteral("winget")),
           QStringList{QStringLiteral("winget")});
  QCOMPARE(LinuxFFmpegSetup::wingetExecutableLookupArgs(QStringLiteral("ffmpeg")),
           QStringList{QStringLiteral("ffmpeg")});

  LinuxFFmpegSetup setup;
#if defined(Q_OS_LINUX)
  QCOMPARE(setup.binarySources(), (QStringList{QStringLiteral("github"), QStringLiteral("jellyfin"),
                                               QStringLiteral("ghproxy"), QStringLiteral("ghfast")}));
#elif defined(Q_OS_WIN)
  QCOMPARE(setup.binarySources(), windows);
#endif
}

void TestLinuxFFmpegSetup::sourceAvailability_matrix_data() {
  QTest::addColumn<QString>("source");
  QTest::addColumn<bool>("windows");
  QTest::addColumn<QString>("cpuArch");
  QTest::addColumn<bool>("expected");

  QTest::newRow("github-win") << "github" << true << "x86_64" << true;
  QTest::newRow("ghproxy-linux") << "ghproxy" << false << "x86_64" << true;
  QTest::newRow("jellyfin-linux") << "jellyfin" << false << "x86_64" << true;
  QTest::newRow("jellyfin-winarm64") << "jellyfin" << true << "arm64" << true;
  QTest::newRow("ghfast-linux-arm") << "ghfast" << false << "arm64" << true;
  QTest::newRow("gyan-win64") << "gyan" << true << "x86_64" << true;
  QTest::newRow("gyan-winarm64") << "gyan" << true << "arm64" << false;
  QTest::newRow("gyan-linux") << "gyan" << false << "x86_64" << false;
  QTest::newRow("winget-win") << "winget" << true << "x86_64" << true;
  QTest::newRow("winget-linux") << "winget" << false << "x86_64" << false;
  QTest::newRow("system-linux") << "system" << false << "x86_64" << true;
  QTest::newRow("system-win") << "system" << true << "x86_64" << false;
  QTest::newRow("unknown") << "nope" << false << "x86_64" << false;
}

void TestLinuxFFmpegSetup::sourceAvailability_matrix() {
  QFETCH(QString, source);
  QFETCH(bool, windows);
  QFETCH(QString, cpuArch);
  QFETCH(bool, expected);

  QCOMPARE(LinuxFFmpegSetup::sourceAvailable(source, windows, cpuArch), expected);
}

void TestLinuxFFmpegSetup::sourceTrack_classifiesTracks() {
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("github")), QStringLiteral("binary"));
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("ghproxy")), QStringLiteral("binary"));
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("ghfast")), QStringLiteral("binary"));
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("jellyfin")), QStringLiteral("binary"));
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("gyan")), QStringLiteral("binary"));
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("winget")), QStringLiteral("winget"));
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("system")), QStringLiteral("system"));
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("package")), QStringLiteral("system"));
  QCOMPARE(LinuxFFmpegSetup::sourceTrack(QStringLiteral("unexpected")), QStringLiteral("binary"));
}

void TestLinuxFFmpegSetup::wingetInstallArgs_buildsCommand() {
  const QStringList gyan = LinuxFFmpegSetup::wingetInstallArgs();
  QCOMPARE(gyan,
           (QStringList{QStringLiteral("install"), QStringLiteral("--id"), QStringLiteral("Gyan.FFmpeg"),
                        QStringLiteral("-e"), QStringLiteral("--accept-source-agreements"),
                        QStringLiteral("--accept-package-agreements"), QStringLiteral("--disable-interactivity")}));

  const QStringList btbn = LinuxFFmpegSetup::wingetInstallArgs(QStringLiteral("BtbN.FFmpeg"));
  QCOMPARE(btbn.at(2), QStringLiteral("BtbN.FFmpeg"));
  const QStringList expectedBtbn{gyan.at(0), gyan.at(1), QStringLiteral("BtbN.FFmpeg"), gyan.at(3), gyan.at(4),
                                 gyan.at(5), gyan.at(6)};
  QCOMPARE(btbn, expectedBtbn);
}

void TestLinuxFFmpegSetup::parseWingetAvailability_readsWhereOutput_data() {
  QTest::addColumn<QString>("output");
  QTest::addColumn<bool>("expected");

  QTest::newRow("path") << QStringLiteral("C:\\Users\\Test\\AppData\\Local\\Microsoft\\WindowsApps\\winget.exe\r\n")
                        << true;
  QTest::newRow("two-paths") << QStringLiteral("C:\\a\\winget.exe\nD:\\b\\winget.exe\n") << true;
  QTest::newRow("info-only") << QStringLiteral("INFO: Could not find files for the given pattern(s).\r\n") << false;
  QTest::newRow("empty") << QString() << false;
  QTest::newRow("noise") << QStringLiteral("just some output") << false;
}

void TestLinuxFFmpegSetup::parseWingetAvailability_readsWhereOutput() {
  QFETCH(QString, output);
  QFETCH(bool, expected);

  QCOMPARE(LinuxFFmpegSetup::parseWingetAvailability(output), expected);
}

void TestLinuxFFmpegSetup::parseWhereExecutable_picksMatchingLine() {
  const QString ffmpeg = QStringLiteral("C:\\Users\\Test\\AppData\\Local\\Microsoft\\WinGet\\Links\\ffmpeg.exe");
  const QString winget = QStringLiteral("C:\\Users\\Test\\AppData\\Local\\Microsoft\\WindowsApps\\winget.exe");
  QCOMPARE(LinuxFFmpegSetup::parseWhereExecutable(ffmpeg + QStringLiteral("\r\n"), QStringLiteral("ffmpeg.exe")),
           ffmpeg);
  QCOMPARE(LinuxFFmpegSetup::parseWhereExecutable(winget + QStringLiteral("\r\n") + ffmpeg + QStringLiteral("\n"),
                                                  QStringLiteral("ffmpeg.exe")),
           ffmpeg);
  // Case-insensitive suffix match, but a different executable must not match.
  QCOMPARE(
      LinuxFFmpegSetup::parseWhereExecutable(QStringLiteral("C:\\Bin\\FFMPEG.EXE\r\n"), QStringLiteral("ffmpeg.exe")),
      QStringLiteral("C:\\Bin\\FFMPEG.EXE"));
  QVERIFY(LinuxFFmpegSetup::parseWhereExecutable(winget, QStringLiteral("ffmpeg.exe")).isEmpty());
  QVERIFY(LinuxFFmpegSetup::parseWhereExecutable(
              QStringLiteral("INFO: Could not find files for the given pattern(s).\r\n"), QStringLiteral("ffmpeg.exe"))
              .isEmpty());
  QVERIFY(LinuxFFmpegSetup::parseWhereExecutable(QString(), QStringLiteral("ffmpeg.exe")).isEmpty());
}

void TestLinuxFFmpegSetup::wingetPackageMissing_detectsMissingId() {
  QVERIFY(LinuxFFmpegSetup::wingetPackageMissing(QStringLiteral("No package found matching input criteria.")));
  QVERIFY(LinuxFFmpegSetup::wingetPackageMissing(QStringLiteral("exit code: 0x8A150014")));
  QVERIFY(LinuxFFmpegSetup::wingetPackageMissing(QStringLiteral("找不到与输入条件匹配的已安装包")));
  QVERIFY(!LinuxFFmpegSetup::wingetPackageMissing(QStringLiteral("network connection lost")));
  QVERIFY(!LinuxFFmpegSetup::wingetPackageMissing(QString()));
}

void TestLinuxFFmpegSetup::wingetFfmpegSearchRoots_usesLocalAppData() {
  const QString localAppData = QStringLiteral("C:/Users/Test/AppData/Local");
  const QStringList roots = LinuxFFmpegSetup::wingetFfmpegSearchRoots(localAppData);
  QCOMPARE(roots.size(), 2);
  QCOMPARE(roots.at(0), localAppData + QStringLiteral("/Microsoft/WinGet/Links"));
  QCOMPARE(roots.at(1), localAppData + QStringLiteral("/Microsoft/WinGet/Packages"));

  // Empty LOCALAPPDATA still yields usable roots (home fallback), never "".
  const QStringList fallback = LinuxFFmpegSetup::wingetFfmpegSearchRoots(QString());
  QCOMPARE(fallback.size(), 2);
  QVERIFY(!fallback.at(0).isEmpty());
  QVERIFY(!fallback.at(1).isEmpty());
}

void TestLinuxFFmpegSetup::isPathUnderDirectory_handlesPrefixes() {
  QVERIFY(LinuxFFmpegSetup::isPathUnderDirectory(QStringLiteral("/opt/FFChan/ffmpeg/ffmpeg.exe"),
                                                 QStringLiteral("/opt/FFChan")));
  QVERIFY(LinuxFFmpegSetup::isPathUnderDirectory(QStringLiteral("/opt/FFChan"), QStringLiteral("/opt/FFChan")));
  QVERIFY2(
      !LinuxFFmpegSetup::isPathUnderDirectory(QStringLiteral("/opt/FFChan2/ffmpeg.exe"), QStringLiteral("/opt/FFChan")),
      "sibling directories sharing a prefix must not match");
  QVERIFY(!LinuxFFmpegSetup::isPathUnderDirectory(QString(), QStringLiteral("/opt/FFChan")));
  QVERIFY(!LinuxFFmpegSetup::isPathUnderDirectory(QStringLiteral("/opt/FFChan/x"), QString()));
}

void TestLinuxFFmpegSetup::startBinaryInstallFrom_wingetOnlyFailsOnLinux() {
#if defined(Q_OS_LINUX)
  LinuxFFmpegSetup setup;
  QSignalSpy finished(&setup, &LinuxFFmpegSetup::installFinished);
  QVERIFY2(!setup.startBinaryInstallFrom(QStringLiteral("winget"), false), "winget is a Windows-only track");
  QCOMPARE(finished.count(), 1);
  QCOMPARE(finished.at(0).at(0).toBool(), false);
  QVERIFY(!setup.installing());
  QCOMPARE(setup.installStatus(), QStringLiteral("failed"));
  QVERIFY(setup.installLog().contains(QStringLiteral("winget")));
#else
  QSKIP("Linux-only unsupported-track check");
#endif
}

QTEST_MAIN(TestLinuxFFmpegSetup)
#include "tst_linux_ffmpeg_setup.moc"
