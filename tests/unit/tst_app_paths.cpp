// Portable data-directory resolution: config/history live next to the app.
#include "core/AppPaths.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QTemporaryDir>
#include <QtTest>

#if defined(Q_OS_UNIX)
#include <unistd.h>
#endif

using namespace FFChan;

namespace {

bool writeFile(const QString &path, const QByteArray &data = QByteArray()) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly)) return false;
  f.write(data);
  return true;
}

bool makeWritable(const QString &dir) {
  return QFile::setPermissions(
      dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
               QFileDevice::ExeOwner);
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
  void dataDirectoryHonoursEnvOverride();
  void appImageDirectoryReadsEnv();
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

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, cwd,
                                          root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(appDir));
}

void TestAppPaths::legacyConfigInCwdIsFound() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString cwd = root.filePath(QStringLiteral("cwd"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(QDir().mkpath(cwd));
  QVERIFY(writeFile(QDir(cwd).filePath(QStringLiteral("config.yaml"))));

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, cwd,
                                          root.filePath(QStringLiteral("user"))),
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

  QCOMPARE(AppPaths::resolveDataDirectory(
               imageDir, appDir, root.filePath(QStringLiteral("cwd")),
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

  QCOMPARE(AppPaths::resolveDataDirectory(QString(), appDir, cwd,
                                          root.filePath(QStringLiteral("user"))),
           QDir::cleanPath(appDir));
}

void TestAppPaths::readOnlyAppDirFallsBackToCwd() {
#if defined(Q_OS_UNIX)
  if (::geteuid() == 0) QSKIP("permission checks are bypassed for root");
#endif
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString appDir = root.filePath(QStringLiteral("app"));
  const QString cwd = root.filePath(QStringLiteral("cwd"));
  QVERIFY(QDir().mkpath(appDir));
  QVERIFY(QDir().mkpath(cwd));
  QVERIFY(makeReadOnly(appDir));

  const QString resolved = AppPaths::resolveDataDirectory(
      QString(), appDir, cwd, root.filePath(QStringLiteral("user")));
  QVERIFY(makeWritable(appDir));
  QCOMPARE(resolved, QDir::cleanPath(cwd));
}

void TestAppPaths::readOnlyCandidatesFallBackToUserDir() {
#if defined(Q_OS_UNIX)
  if (::geteuid() == 0) QSKIP("permission checks are bypassed for root");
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

  const QString resolved = AppPaths::resolveDataDirectory(QString(), appDir, cwd,
                                                          userDir);
  QVERIFY(makeWritable(appDir));
  QVERIFY(makeWritable(cwd));
  QCOMPARE(resolved, QDir::cleanPath(userDir));
}

void TestAppPaths::dataDirectoryMigratesLegacyFiles() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVERIFY(writeFile(dir.filePath(QStringLiteral("config.yaml")), "language: en\n"));
  QVERIFY(writeFile(dir.filePath(QStringLiteral("history.json")), "{}"));
  qputenv("FFCHAN_CONFIG_DIR", dir.path().toLocal8Bit());
  AppPaths::resetForTests();

  const QString dataDir = AppPaths::dataDirectory();
  QCOMPARE(dataDir, QDir::cleanPath(dir.path()));
  QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("ffchan_config.yaml"))));
  QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("ffchan_history.json"))));
  QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("config.yaml"))));
  QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("history.json"))));
  QCOMPARE(AppPaths::configFilePath(),
           QDir(dir.path()).filePath(QStringLiteral("ffchan_config.yaml")));
  QCOMPARE(AppPaths::historyFilePath(),
           QDir(dir.path()).filePath(QStringLiteral("ffchan_history.json")));
}

void TestAppPaths::dataDirectoryHonoursEnvOverride() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString nested = dir.filePath(QStringLiteral("portable/config"));
  qputenv("FFCHAN_CONFIG_DIR", nested.toLocal8Bit());
  AppPaths::resetForTests();

  QCOMPARE(AppPaths::dataDirectory(), QDir::cleanPath(nested));
  QVERIFY(QFileInfo(nested).isDir());
  QCOMPARE(AppPaths::configFilePath(),
           QDir(nested).filePath(QStringLiteral("ffchan_config.yaml")));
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
