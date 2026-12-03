// Portable data-directory resolution: config/history live next to the app.
#include "core/AppPaths.h"
#include "core/Sysfetch.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

#if defined(Q_OS_UNIX)
#include <unistd.h>
#endif

using namespace FFChan;

namespace {

bool writeFile(const QString &path, const QByteArray &data = QByteArray()) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly))
    return false;
  f.write(data);
  return true;
}

bool makeWritable(const QString &dir) {
  return QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

bool makeReadOnly(const QString &dir) {
  return QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
}

} // namespace

class TestAppPaths : public QObject {
  Q_OBJECT

private slots:
  void cleanup();
  void existingConfigInAppDirWins();
  void legacyConfigInCwdIsFound();
  void appImageDirTakesPriority();
  void writableAppDirBeatsCwd();
  void readOnlyAppDirFallsBackToCwd();
  void readOnlyCandidatesFallBackToUserDir();
  void dataDirectoryMigratesLegacyFiles();
  void dataDirectoryKeepsForeignLegacyFilesUntouched();
  void dataDirectoryIgnoresDirectoryNamedLikeConfig();
  void readOnlyConfigDirFallsBackToWritableCandidate();
  void dataDirectoryHonoursEnvOverride();
  void dataDirectoryNormalizesRelativeEnvOverride();
  void appImageDirectoryReadsEnv();
  void ffmpegScan_isStrictAndDeduplicated();
};

void TestAppPaths::cleanup() {
  qunsetenv("FFCHAN_CONFIG_DIR");
  qunsetenv("APPIMAGE");
  AppPaths::resetForTests();
}

void TestAppPaths::existingConfigInAppDirWins() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString cwd = root.filePath(QStringLiteral("cwd"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(QDir().mkpath(cwd));
  QVERIFY(writeFile(QDir(appDir).filePath(QStringLiteral("ffchan_config.yaml"))));
  QVERIFY(writeFile(QDir(cwd).filePath(QStringLiteral("ffchan_config.yaml"))));

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, cwd, root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(appDir));
}

void TestAppPaths::legacyConfigInCwdIsFound() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString cwd = root.filePath(QStringLiteral("cwd"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(QDir().mkpath(cwd));
  // Only a legacy file that really looks like an FFChan config is migrated.
  QVERIFY(writeFile(QDir(cwd).filePath(QStringLiteral("config.yaml")), "ffmpeg-path: /usr/bin/ffmpeg\nlanguage: en\n"));

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, cwd, root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(cwd));
}

void TestAppPaths::appImageDirTakesPriority() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString imageDir = root.filePath(QStringLiteral("image"));
  const QString appDir = root.filePath(QStringLiteral("app"));
  QVERIFY(QDir().mkpath(imageDir));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(writeFile(QDir(imageDir).filePath(QStringLiteral("ffchan_config.yaml"))));
  QVERIFY(writeFile(QDir(appDir).filePath(QStringLiteral("ffchan_config.yaml"))));

  QCOMPARE(AppPaths::resolveDataDirectory(imageDir, appDir, root.filePath(QStringLiteral("cwd")),
                                          root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(imageDir));
}

void TestAppPaths::writableAppDirBeatsCwd() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString cwd = root.filePath(QStringLiteral("cwd"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(QDir().mkpath(cwd));

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, cwd, root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(appDir));
}

void TestAppPaths::readOnlyAppDirFallsBackToCwd() {
#if defined(Q_OS_UNIX)
  if (::geteuid() == 0)
    QSKIP("permission checks are bypassed for root");
#endif
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString cwd = root.filePath(QStringLiteral("cwd"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(QDir().mkpath(cwd));
  QVERIFY(makeReadOnly(appDir));

  const QString resolved =
      AppPaths::resolveDataDirectory(QString(), appDir, cwd, root.filePath(QStringLiteral("user")));
  QVERIFY(makeWritable(appDir));
  QCOMPARE(resolved, QDir::cleanPath(cwd));
}

void TestAppPaths::readOnlyCandidatesFallBackToUserDir() {
#if defined(Q_OS_UNIX)
  if (::geteuid() == 0)
    QSKIP("permission checks are bypassed for root");
#endif
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString cwd = root.filePath(QStringLiteral("cwd"));
  const QString userDir = root.filePath(QStringLiteral("user-config"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(QDir().mkpath(cwd));
  QVERIFY(makeReadOnly(appDir));
  QVERIFY(makeReadOnly(cwd));

  const QString resolved = AppPaths::resolveDataDirectory(QString(), appDir, cwd, userDir);
  QVERIFY(makeWritable(appDir));
  QVERIFY(makeWritable(cwd));
  QCOMPARE(resolved, QDir::cleanPath(userDir));
}

void TestAppPaths::dataDirectoryMigratesLegacyFiles() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVERIFY(writeFile(dir.filePath(QStringLiteral("config.yaml")), "theme:\n  mode: dark\nlanguage: en\n"));
  QVERIFY(writeFile(dir.filePath(QStringLiteral("history.json")), "{\"tasks\": []}"));
  qputenv("FFCHAN_CONFIG_DIR", dir.path().toLocal8Bit());
  AppPaths::resetForTests();

  const QString dataDir = AppPaths::dataDirectory();
  QCOMPARE(dataDir, QDir::cleanPath(dir.path()));
  QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("ffchan_config.yaml"))));
  QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("ffchan_history.json"))));
  QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("config.yaml"))));
  QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("history.json"))));
  QCOMPARE(AppPaths::configFilePath(), QDir(dir.path()).filePath(QStringLiteral("ffchan_config.yaml")));
  QCOMPARE(AppPaths::historyFilePath(), QDir(dir.path()).filePath(QStringLiteral("ffchan_history.json")));
}

void TestAppPaths::dataDirectoryKeepsForeignLegacyFilesUntouched() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  // A config.yaml belonging to another tool (and a junk history.json) must not
  // be renamed or treated as FFChan's portable config.
  QVERIFY(writeFile(dir.filePath(QStringLiteral("config.yaml")), "server:\n  port: 8080\n"));
  QVERIFY(writeFile(dir.filePath(QStringLiteral("history.json")), "{\"unrelated\": true}"));
  qputenv("FFCHAN_CONFIG_DIR", dir.path().toLocal8Bit());
  AppPaths::resetForTests();

  QCOMPARE(AppPaths::dataDirectory(), QDir::cleanPath(dir.path()));
  QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("config.yaml"))));
  QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("history.json"))));
  QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("ffchan_config.yaml"))));
}

void TestAppPaths::dataDirectoryIgnoresDirectoryNamedLikeConfig() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  // A *directory* named ffchan_config.yaml is not a portable config file; it
  // must not stop legacy/portable resolution.
  QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("ffchan_config.yaml"))));
  qputenv("FFCHAN_CONFIG_DIR", dir.path().toLocal8Bit());
  AppPaths::resetForTests();

  QCOMPARE(AppPaths::dataDirectory(), QDir::cleanPath(dir.path()));
  QVERIFY(QFileInfo(dir.filePath(QStringLiteral("ffchan_config.yaml"))).isDir());
}

void TestAppPaths::readOnlyConfigDirFallsBackToWritableCandidate() {
#if defined(Q_OS_UNIX)
  if (::geteuid() == 0)
    QSKIP("permission checks are bypassed for root");
#endif
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString cwd = root.filePath(QStringLiteral("cwd"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(QDir().mkpath(cwd));
  QVERIFY(writeFile(QDir(appDir).filePath(QStringLiteral("ffchan_config.yaml")), "language: en\n"));
  QVERIFY(makeReadOnly(appDir));

  const QString resolved =
      AppPaths::resolveDataDirectory(QString(), appDir, cwd, root.filePath(QStringLiteral("user")));
  QVERIFY(makeWritable(appDir));
  // The config directory is read-only, so saving there can never work: pick the
  // next writable candidate instead of silently failing on every write.
  QCOMPARE(resolved, QDir::cleanPath(cwd));
}

void TestAppPaths::dataDirectoryHonoursEnvOverride() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString nested = dir.filePath(QStringLiteral("portable/config"));
  qputenv("FFCHAN_CONFIG_DIR", nested.toLocal8Bit());
  AppPaths::resetForTests();

  QCOMPARE(AppPaths::dataDirectory(), QDir::cleanPath(nested));
  QVERIFY(QFileInfo(nested).isDir());
  QCOMPARE(AppPaths::configFilePath(), QDir(nested).filePath(QStringLiteral("ffchan_config.yaml")));
}

void TestAppPaths::dataDirectoryNormalizesRelativeEnvOverride() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString previousCwd = QDir::currentPath();
  QVERIFY(QDir::setCurrent(dir.path()));
  qputenv("FFCHAN_CONFIG_DIR", "portable/config");
  AppPaths::resetForTests();

  const QString dataDir = AppPaths::dataDirectory();
  QVERIFY2(QDir::isAbsolutePath(dataDir), qPrintable(dataDir));
  QCOMPARE(QDir::cleanPath(dataDir), QDir::cleanPath(QDir(dir.path()).filePath("portable/config")));
  QVERIFY(QFileInfo(dataDir).isDir());

  QVERIFY(QDir::setCurrent(previousCwd));
}

void TestAppPaths::ffmpegScan_isStrictAndDeduplicated() {
#if defined(Q_OS_WIN)
  const QString ffName = QStringLiteral("ffmpeg.exe");
#else
  const QString ffName = QStringLiteral("ffmpeg");
#endif
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString binDir = root.filePath(QStringLiteral("bin"));
  QVERIFY(QDir().mkpath(binDir));
  // A *directory* named ffmpeg must never be listed as an executable.
  const QString decoyDir = root.filePath(QStringLiteral("decoy"));
  QVERIFY(QDir().mkpath(QDir(decoyDir).filePath(ffName)));
  QVERIFY(QDir().mkpath(QDir(decoyDir).filePath(QStringLiteral("nested"))));
  // A real executable candidate.
  const QString exe = QDir(binDir).filePath(ffName);
  QVERIFY(writeFile(exe, "#!/bin/sh\nexit 0\n"));
  QVERIFY(QFile::setPermissions(exe, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                         QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther |
                                         QFileDevice::ExeOther));

  const QByteArray oldPath = qgetenv("PATH");
  const QChar sep = QDir::listSeparator();
  qputenv("PATH", (binDir + sep + decoyDir + sep + binDir + sep + QString::fromLocal8Bit(oldPath)).toLocal8Bit());
  Sysfetch sys;
  const QStringList found = sys.getFFmpegPath();
  qputenv("PATH", oldPath);

  QVERIFY2(!found.isEmpty(), "the temporary ffmpeg candidate was not found");
  QSet<QString> canonicalPaths;
  for (const QString &path : found) {
    const QFileInfo info(path);
    QVERIFY2(info.exists() && info.isFile(), qPrintable("not a regular file: " + path));
    QVERIFY2(info.fileName().compare(QStringLiteral("ffmpeg"), Qt::CaseInsensitive) == 0 ||
                 info.fileName().compare(QStringLiteral("ffmpeg.exe"), Qt::CaseInsensitive) == 0,
             qPrintable("unexpected basename: " + path));
    QVERIFY2(!info.isDir(), qPrintable("directory listed as ffmpeg: " + path));
    const QString key =
        info.canonicalFilePath().isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : info.canonicalFilePath();
    QVERIFY2(!canonicalPaths.contains(key), qPrintable("duplicate entry: " + path));
    canonicalPaths.insert(key);
  }
  // Bundled-first ordering: with no bundled copy, PATH candidates come first.
  QCOMPARE(QFileInfo(found.first()).canonicalFilePath(), QFileInfo(exe).canonicalFilePath());
}

void TestAppPaths::appImageDirectoryReadsEnv() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString image = dir.filePath(QStringLiteral("FFChan.AppImage"));
  QVERIFY(writeFile(image));

  qputenv("APPIMAGE", image.toLocal8Bit());
  QCOMPARE(AppPaths::appImageDirectory(), QDir::cleanPath(dir.path()));

  qunsetenv("APPIMAGE");
  QVERIFY(AppPaths::appImageDirectory().isEmpty());
}

QTEST_MAIN(TestAppPaths)
#include "tst_app_paths.moc"
