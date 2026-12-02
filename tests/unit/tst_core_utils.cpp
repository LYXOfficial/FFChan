// Core utility tests: Settings YAML round-trip, Translator, ZipMini, Sysfetch.
#include "support/ffchan_test.h"

#include "app/Settings.h"
#include "core/Sysfetch.h"
#include "core/Translator.h"
#include "core/ZipMini.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace FFChan;

class TestCoreUtils : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void settings_loadYaml_readsKnownKeys();
  void settings_loadYaml_sanitizesThemeMode();
  void settings_saveYaml_roundTrip();
  void settings_loadYaml_missingFileFails();
  void translator_loadsBothLocales();
  void translator_unknownKeyFallsBackToKey();
  void translator_emitsSignalsOnChange();
  void zipMini_roundTrip();
  void zipMini_rejectsGarbage();
  void sysfetch_pathHelpers();
};

void TestCoreUtils::initTestCase() {
  // Translator falls back to ./translations when the qrc resource is absent
  // (unit tests link ffchan_core, not the executable's qml.qrc).
  QVERIFY(QDir::setCurrent(FFChanTest::sourceDir()));
}

void TestCoreUtils::settings_loadYaml_readsKnownKeys() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath("ffchan_config.yaml");
  QFile f(path);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write(R"(ffmpeg-path: /usr/bin/ffmpeg
theme:
  color: "#123456"
  mode: dark
language: zh_CN
ffmpeg:
  hwaccel: vaapi
  vaapi-device: /dev/dri/renderD128
queue:
  concurrency: "3"
)");
  f.close();

  QSettings qs(dir.filePath("settings.ini"), QSettings::IniFormat);
  SettingsManager mgr;
  QVERIFY(mgr.loadYaml(path, qs));

  QCOMPARE(qs.value("ffmpeg-path").toString(), QStringLiteral("/usr/bin/ffmpeg"));
  QCOMPARE(qs.value("theme/color").toString(), QStringLiteral("#123456"));
  QCOMPARE(qs.value("theme/mode").toString(), QStringLiteral("dark"));
  QCOMPARE(qs.value("language").toString(), QStringLiteral("zh_CN"));
  QCOMPARE(qs.value("ffmpeg/hwaccel").toString(), QStringLiteral("vaapi"));
  QCOMPARE(qs.value("ffmpeg/vaapi-device").toString(), QStringLiteral("/dev/dri/renderD128"));
  QCOMPARE(qs.value("queue/concurrency").toString(), QStringLiteral("3"));
}

void TestCoreUtils::settings_loadYaml_sanitizesThemeMode() {
  QTemporaryDir dir;
  const QString path = dir.filePath("bad-mode.yaml");
  QFile f(path);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write("theme:\n  mode: neon\n");
  f.close();

  QSettings qs(dir.filePath("settings.ini"), QSettings::IniFormat);
  SettingsManager mgr;
  QVERIFY(mgr.loadYaml(path, qs));
  QCOMPARE(qs.value("theme/mode").toString(), QStringLiteral("auto"));
}

void TestCoreUtils::settings_saveYaml_roundTrip() {
  QTemporaryDir dir;
  QSettings src(dir.filePath("src.ini"), QSettings::IniFormat);
  src.setValue("ffmpeg-path", "/opt/ffmpeg");
  src.setValue("theme/color", "#abcdef");
  src.setValue("theme/mode", "light");
  src.setValue("language", "en");
  src.setValue("ffmpeg/hwaccel", "auto");
  src.setValue("ffmpeg/vaapi-device", "/dev/dri/renderD129");
  src.setValue("queue/concurrency", "5");

  const QString yamlPath = dir.filePath("out.yaml");
  SettingsManager mgr;
  QVERIFY(mgr.saveYaml(yamlPath, src));
  QVERIFY(QFileInfo(yamlPath).size() > 0);

  QSettings dst(dir.filePath("dst.ini"), QSettings::IniFormat);
  QVERIFY(mgr.loadYaml(yamlPath, dst));
  QCOMPARE(dst.value("ffmpeg-path").toString(), QStringLiteral("/opt/ffmpeg"));
  QCOMPARE(dst.value("theme/color").toString(), QStringLiteral("#abcdef"));
  QCOMPARE(dst.value("theme/mode").toString(), QStringLiteral("light"));
  QCOMPARE(dst.value("language").toString(), QStringLiteral("en"));
  QCOMPARE(dst.value("ffmpeg/hwaccel").toString(), QStringLiteral("auto"));
  QCOMPARE(dst.value("ffmpeg/vaapi-device").toString(), QStringLiteral("/dev/dri/renderD129"));
  QCOMPARE(dst.value("queue/concurrency").toString(), QStringLiteral("5"));
}

void TestCoreUtils::settings_loadYaml_missingFileFails() {
  QTemporaryDir dir;
  QSettings qs(dir.filePath("settings.ini"), QSettings::IniFormat);
  SettingsManager mgr;
  QVERIFY(!mgr.loadYaml(dir.filePath("does-not-exist.yaml"), qs));
}

void TestCoreUtils::translator_loadsBothLocales() {
  Translator tr;
  tr.setLocale(QStringLiteral("en"));
  QCOMPARE(tr.locale(), QStringLiteral("en"));
  QVERIFY(!tr.tr(QStringLiteral("app.title")).isEmpty());
  QVERIFY(tr.tr(QStringLiteral("app.title")) != QStringLiteral("app.title"));

  tr.setLocale(QStringLiteral("zh_CN"));
  QCOMPARE(tr.locale(), QStringLiteral("zh_CN"));
  // Chinese catalogue must have a real translation for this key.
  QVERIFY(tr.tr(QStringLiteral("app.title")) != QStringLiteral("app.title"));
}

void TestCoreUtils::translator_unknownKeyFallsBackToKey() {
  Translator tr;
  tr.setLocale(QStringLiteral("en"));
  QCOMPARE(tr.tr(QStringLiteral("__no_such_key__")), QStringLiteral("__no_such_key__"));
}

void TestCoreUtils::translator_emitsSignalsOnChange() {
  Translator tr;
  tr.setLocale(QStringLiteral("en"));
  QSignalSpy localeSpy(&tr, &Translator::localeChanged);
  QSignalSpy updatedSpy(&tr, &Translator::translationsUpdated);
  tr.setLocale(QStringLiteral("zh_CN"));
  QCOMPARE(localeSpy.count(), 1);
  QCOMPARE(updatedSpy.count(), 1);
  // Same locale twice must not re-emit.
  tr.setLocale(QStringLiteral("zh_CN"));
  QCOMPARE(localeSpy.count(), 1);
}

void TestCoreUtils::zipMini_roundTrip() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString zipPath = dir.filePath("roundtrip.zip");

  QMap<QString, QByteArray> entries;
  entries["[Content_Types].xml"] = QByteArray("<?xml version=\"1.0\"?><Types/>");
  entries["word/document.xml"] = QByteArray("<w:document>hello 中文</w:document>");
  QByteArray binary;
  for (int i = 0; i < 4096; ++i) binary.append(static_cast<char>(i % 251));
  entries["media/blob.bin"] = binary;

  QVERIFY(ZipMini::writeAllEntries(zipPath, entries));
  QVERIFY(QFileInfo(zipPath).size() > 0);

  QMap<QString, QByteArray> readBack;
  QVERIFY(ZipMini::readAllEntries(zipPath, readBack));
  QCOMPARE(readBack.size(), entries.size());
  for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
    QVERIFY2(readBack.contains(it.key()), qPrintable(it.key()));
    QCOMPARE(readBack.value(it.key()), it.value());
  }
}

void TestCoreUtils::zipMini_rejectsGarbage() {
  QTemporaryDir dir;
  const QString path = dir.filePath("garbage.zip");
  QFile f(path);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write("this is definitely not a zip file", 32);
  f.close();
  QMap<QString, QByteArray> entries;
  QVERIFY(!ZipMini::readAllEntries(path, entries));
  QVERIFY(entries.isEmpty());
}

void TestCoreUtils::sysfetch_pathHelpers() {
  Sysfetch sys;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  // Use a real temp directory so the test is valid on Linux, Windows and macOS
  // (the previous hard-coded /tmp/... expectations only worked on POSIX).
  const QString path = QDir(dir.path()).filePath(QStringLiteral("ffchan dir/clip.final.mp4"));
  const auto norm = [](const QString &p) { return QDir::fromNativeSeparators(p); };

  QCOMPARE(sys.fileName(path), QStringLiteral("clip.final.mp4"));
  QCOMPARE(sys.baseName(path), QStringLiteral("clip.final"));
  QCOMPARE(sys.dirPath(path), norm(QFileInfo(path).absolutePath()));
  QCOMPARE(sys.fileExtension(path), QStringLiteral("mp4"));
  QCOMPARE(sys.joinPath(dir.path(), QStringLiteral("a.mp4")),
           norm(QDir(dir.path()).filePath(QStringLiteral("a.mp4"))));
  QVERIFY(sys.pathExists(dir.path()));
  QVERIFY(!sys.pathExists(QDir(dir.path()).filePath(QStringLiteral("missing.txt"))));

  QCOMPARE(sys.urlToLocalPath(QUrl::fromLocalFile(path)), norm(path));
  QCOMPARE(norm(sys.localPathToUrl(path).toLocalFile()), norm(path));
}

QTEST_MAIN(TestCoreUtils)
#include "tst_core_utils.moc"
