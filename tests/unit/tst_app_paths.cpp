// Portable data-directory resolution: config/history live next to the app.
// The launch working directory is intentionally not a candidate anymore, so a
// random `cd` can never scatter another ffchan_config.yaml.
#include "core/AppPaths.h"
#include "core/Sysfetch.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QLockFile>
#include <QSet>
#include <QStandardPaths>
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
  void legacyConfigInAppDirIsFound();
  void appImageDirTakesPriority();
  void writableAppDirWins();
  void readOnlyAppDirFallsBackToUserDir();
  void readOnlyCandidatesFallBackToUserDir();
  void dataDirectoryMigratesLegacyFiles();
  void dataDirectoryKeepsForeignLegacyFilesUntouched();
  void dataDirectoryIgnoresDirectoryNamedLikeConfig();
  void readOnlyConfigDirFallsBackToUserDir();
  void dataDirectoryHonoursEnvOverride();
  void dataDirectoryNormalizesRelativeEnvOverride();
  void cleanupLegacyArtifactsBacksUpOldBackends();
  void appImageDirectoryReadsEnv();
  void instanceLockPathLivesOutsideDataDirectory();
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

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(appDir));
}

void TestAppPaths::legacyConfigInAppDirIsFound() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  QVERIFY(QDir().mkpath(appDir));
  // Only a legacy file that really looks like an FFChan config is migrated.
  QVERIFY(writeFile(QDir(appDir).filePath(QStringLiteral("config.yaml")),
                    "ffmpeg-path: /usr/bin/ffmpeg\nlanguage: en\n"));

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(appDir));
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

  QCOMPARE(AppPaths::resolveDataDirectory(imageDir, appDir, root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(imageDir));
}

void TestAppPaths::writableAppDirWins() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  QVERIFY(QDir().mkpath(appDir));

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(appDir));
}

void TestAppPaths::readOnlyAppDirFallsBackToUserDir() {
#if defined(Q_OS_UNIX)
  if (::geteuid() == 0)
    QSKIP("permission checks are bypassed for root");
#endif
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString userDir = root.filePath(QStringLiteral("user"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(makeReadOnly(appDir));

  const QString resolved = AppPaths::resolveDataDirectory(QString(), appDir, userDir);
  QVERIFY(makeWritable(appDir));
  // The launch directory is no longer a candidate: fall straight through to the
  // user config directory instead of writing next to a read-only install.
  QCOMPARE(resolved, QDir::cleanPath(userDir));
}

void TestAppPaths::readOnlyCandidatesFallBackToUserDir() {
#if defined(Q_OS_UNIX)
  if (::geteuid() == 0)
    QSKIP("permission checks are bypassed for root");
#endif
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString userDir = root.filePath(QStringLiteral("user-config"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(makeReadOnly(appDir));

  const QString resolved = AppPaths::resolveDataDirectory(QString(), appDir, userDir);
  QVERIFY(makeWritable(appDir));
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

void TestAppPaths::readOnlyConfigDirFallsBackToUserDir() {
#if defined(Q_OS_UNIX)
  if (::geteuid() == 0)
    QSKIP("permission checks are bypassed for root");
#endif
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString userDir = root.filePath(QStringLiteral("user"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(writeFile(QDir(appDir).filePath(QStringLiteral("ffchan_config.yaml")), "language: en\n"));
  QVERIFY(makeReadOnly(appDir));

  const QString resolved = AppPaths::resolveDataDirectory(QString(), appDir, userDir);
  QVERIFY(makeWritable(appDir));
  // The config directory is read-only, so saving there can never work: pick the
  // user config directory instead of silently failing on every write.
  QCOMPARE(resolved, QDir::cleanPath(userDir));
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

void TestAppPaths::cleanupLegacyArtifactsBacksUpOldBackends() {
  // Redirect QStandardPaths (~/.config -> ~/.qttest/config) so the purge never
  // touches the developer's real FFChan directory.
  QStandardPaths::setTestModeEnabled(true);
  const QString configRoot = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  const QString legacyDir = QDir(configRoot).filePath(QStringLiteral("FFChan"));
  QVERIFY(!configRoot.isEmpty());
  QVERIFY(QDir().mkpath(legacyDir));

  const QString conf = QDir(legacyDir).filePath(QStringLiteral("FFChan.conf"));
  const QString ini = QDir(legacyDir).filePath(QStringLiteral("FFChan.ini"));
  QVERIFY(writeFile(conf, "[General]\nffmpeg-path=/usr/bin/ffmpeg\nlanguage=zh_CN\n"));
  QVERIFY(writeFile(ini, "[General]\nlanguage=zh_CN\n"));

  AppPaths::cleanupLegacyArtifacts();

  QVERIFY2(!QFileInfo::exists(conf), "legacy FFChan.conf was not removed");
  QVERIFY2(!QFileInfo::exists(ini), "legacy FFChan.ini was not removed");
  const QStringList backups =
      QDir(legacyDir).entryList({QStringLiteral("FFChan.conf.legacy-*.bak"), QStringLiteral("FFChan.ini.legacy-*.bak")},
                                QDir::Files);
  QCOMPARE(backups.size(), 2);

  QDir(legacyDir).removeRecursively();
  QStandardPaths::setTestModeEnabled(false);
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

void TestAppPaths::instanceLockPathLivesOutsideDataDirectory() {
  QTemporaryDir data;
  QVERIFY(data.isValid());
  qputenv("FFCHAN_CONFIG_DIR", data.path().toLocal8Bit());
  AppPaths::resetForTests();
  const QString dataDir = AppPaths::dataDirectory();

  const QString lockPath = AppPaths::instanceLockPath();
  QVERIFY2(QDir::isAbsolutePath(lockPath), qPrintable(lockPath));
  QVERIFY2(lockPath.endsWith(QStringLiteral(".lock")), qPrintable(lockPath));
  // Never the portable data directory: an AppImage mount is read-only and a
  // portable install must not collect lock files next to its config.
  QVERIFY2(!lockPath.startsWith(dataDir + QLatin1Char('/')), qPrintable(lockPath));

  // Fixed per-user runtime directory under the system temp root.
  QString tempBase = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
  if (tempBase.isEmpty())
    tempBase = QDir::tempPath();
  tempBase = QDir::cleanPath(tempBase);
  QVERIFY2(lockPath.startsWith(tempBase + QLatin1Char('/')), qPrintable(lockPath));
#if defined(Q_OS_UNIX)
  // /tmp is shared between accounts, so the lock must sit in our own subdir.
  const QString perUser = tempBase + QStringLiteral("/ffchan-%1").arg(static_cast<qulonglong>(::getuid()));
  QCOMPARE(QFileInfo(lockPath).absolutePath(), perUser);
#endif

  // The file name still encodes the data directory: separate portable copies
  // (different FFCHAN_CONFIG_DIR) never fight over one lock.
  const QString expectedName = QStringLiteral("ffchan_instance_%1.lock").arg(static_cast<qulonglong>(qHash(dataDir)));
  QCOMPARE(QFileInfo(lockPath).fileName(), expectedName);

  // The directory is real and the lock is genuinely exclusive.
  QLockFile first(lockPath);
  QVERIFY2(first.tryLock(100), "the fixed instance lock path cannot be locked");
  QLockFile second(lockPath);
  QVERIFY2(!second.tryLock(100), "a second instance could take the same lock");
  first.unlock();
  QVERIFY(QFileInfo(lockPath).absoluteDir().exists());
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

QTEST_MAIN(TestAppPaths)
#include "tst_app_paths.moc"
