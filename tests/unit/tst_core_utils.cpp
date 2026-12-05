// Core utility tests: Settings YAML round-trip, Translator, ZipMini, Sysfetch.
#include "support/ffchan_test.h"

#include "app/Settings.h"
#include "core/Localization.h"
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
  void settings_loadYaml_checkerColorFallback();
  void settings_loadYaml_nonAsciiPath();
  void settings_loadYaml_normalizesBooleansAndClampsConcurrency();
  void settings_saveYaml_roundTrip();
  void settings_saveYaml_isAtomicAndTagged();
  void settings_recognizesOwnLegacyFiles();
  void settings_loadYaml_missingFileFails();
  void settings_fontKeysRoundTrip();
  void localization_translatesServiceMessagesAndFallsBack();
  void settings_globalYamlIsAuthoritative();
  void translator_loadsBothLocales();
  void translator_unknownKeyFallsBackToKey();
  void translator_emitsSignalsOnChange();
  void zipMini_roundTrip();
  void zipMini_rejectsGarbage();
  void sysfetch_pathHelpers();
  void sysfetch_deleteFileRefusesDirectory();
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

void TestCoreUtils::settings_loadYaml_nonAsciiPath() {
  // Regression for the Windows narrow-char YAML::LoadFile path: reading via
  // QFile + YAML::Load must work for a non-ASCII directory name.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString subdir = dir.filePath(QStringLiteral("配置目录_中文"));
  QVERIFY(QDir().mkpath(subdir));
  const QString path = QDir(subdir).filePath(QStringLiteral("ffchan_config.yaml"));
  QFile f(path);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write("language: zh_CN\ntheme:\n  color: \"#112233\"\n");
  f.close();

  QSettings qs(dir.filePath("settings.ini"), QSettings::IniFormat);
  SettingsManager mgr;
  QVERIFY(mgr.loadYaml(path, qs));
  QCOMPARE(qs.value("language").toString(), QStringLiteral("zh_CN"));
  QCOMPARE(qs.value("theme/color").toString(), QStringLiteral("#112233"));
}

void TestCoreUtils::settings_loadYaml_normalizesBooleansAndClampsConcurrency() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath("booleans.yaml");
  QFile f(path);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write(R"(history:
  enabled: True
overwrite:
  warn: YES
open:
  clear-params: 0
  confirm-clear: off
queue:
  concurrency: "99"
)");
  f.close();

  QSettings qs(dir.filePath("settings.ini"), QSettings::IniFormat);
  SettingsManager mgr;
  QVERIFY(mgr.loadYaml(path, qs));
  // Canonical "true"/"false" so QML's `=== "true"` checks keep working.
  QCOMPARE(qs.value("history/enabled").toString(), QStringLiteral("true"));
  QCOMPARE(qs.value("overwrite/warn").toString(), QStringLiteral("true"));
  QCOMPARE(qs.value("open/clear-params").toString(), QStringLiteral("false"));
  QCOMPARE(qs.value("open/confirm-clear").toString(), QStringLiteral("false"));
  QCOMPARE(qs.value("queue/concurrency").toString(), QStringLiteral("8"));
}

void TestCoreUtils::settings_saveYaml_isAtomicAndTagged() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QSettings src(dir.filePath("src.ini"), QSettings::IniFormat);
  src.setValue("language", "en");
  src.setValue("queue/concurrency", "3");

  const QString yamlPath = dir.filePath("out.yaml");
  SettingsManager mgr;
  QVERIFY(mgr.saveYaml(yamlPath, src));
  QFile f(yamlPath);
  QVERIFY(f.open(QIODevice::ReadOnly));
  const QByteArray data = f.readAll();
  f.close();
  // Ownership marker lets AppPaths tell FFChan configs from foreign ones.
  QVERIFY(data.contains("app: FFChan"));
  // QSaveFile must not leave a temporary sibling behind.
  const QStringList leftovers = QDir(dir.path()).entryList(QStringList() << "*.yaml.*", QDir::Files | QDir::Hidden);
  QVERIFY2(leftovers.isEmpty(), qPrintable(leftovers.join(',')));
}

void TestCoreUtils::settings_recognizesOwnLegacyFiles() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString ownConfig = dir.filePath("own.yaml");
  QFile own(ownConfig);
  QVERIFY(own.open(QIODevice::WriteOnly));
  own.write("queue:\n  concurrency: 3\n");
  own.close();
  QVERIFY(isLegacyFFChanConfig(ownConfig));

  const QString foreignConfig = dir.filePath("foreign.yaml");
  QFile foreign(foreignConfig);
  QVERIFY(foreign.open(QIODevice::WriteOnly));
  foreign.write("server:\n  port: 8080\n");
  foreign.close();
  QVERIFY(!isLegacyFFChanConfig(foreignConfig));

  const QString ownHistory = dir.filePath("own_history.json");
  QFile history(ownHistory);
  QVERIFY(history.open(QIODevice::WriteOnly));
  history.write("{\"tasks\": []}");
  history.close();
  QVERIFY(isLegacyFFChanHistory(ownHistory));

  const QString foreignHistory = dir.filePath("foreign_history.json");
  QFile foreignH(foreignHistory);
  QVERIFY(foreignH.open(QIODevice::WriteOnly));
  foreignH.write("{\"unrelated\": true}");
  foreignH.close();
  QVERIFY(!isLegacyFFChanHistory(foreignHistory));
}

void TestCoreUtils::settings_fontKeysRoundTrip() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QSettings src(dir.filePath(QStringLiteral("src.ini")), QSettings::IniFormat);
  src.setValue("font/recent", QStringLiteral("[\"Noto Sans\",\"JetBrains Mono\"]"));
  src.setValue("font/favorites", QStringLiteral("[\"Fira Code\"]"));

  SettingsManager mgr;
  const QString yamlPath = dir.filePath(QStringLiteral("ffchan_config.yaml"));
  QVERIFY(mgr.saveYaml(yamlPath, src));

  // A restart reads the same values back from YAML (font picker persistence).
  QSettings dst(dir.filePath(QStringLiteral("dst.ini")), QSettings::IniFormat);
  QVERIFY(mgr.loadYaml(yamlPath, dst));
  QCOMPARE(dst.value("font/recent").toString(), QStringLiteral("[\"Noto Sans\",\"JetBrains Mono\"]"));
  QCOMPARE(dst.value("font/favorites").toString(), QStringLiteral("[\"Fira Code\"]"));

  // Defaults stay empty when the keys are absent.
  const QString minimal = dir.filePath(QStringLiteral("minimal.yaml"));
  QFile f(minimal);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write("language: en\n");
  f.close();
  QSettings loaded(dir.filePath(QStringLiteral("loaded.ini")), QSettings::IniFormat);
  QVERIFY(mgr.loadYaml(minimal, loaded));
  QVERIFY(loaded.value("font/recent").toString().isEmpty());
  QVERIFY(loaded.value("font/favorites").toString().isEmpty());
}

void TestCoreUtils::settings_globalYamlIsAuthoritative() {
  // Must stay the only test that initializes the global settings singleton.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Simulate a stale QSettings backend left over from an older run/machine.
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, dir.path());
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
  {
    const QString org = QCoreApplication::organizationName().isEmpty() ? QStringLiteral("FFChan")
                                                                       : QCoreApplication::organizationName();
    const QString app =
        QCoreApplication::applicationName().isEmpty() ? QStringLiteral("FFChan") : QCoreApplication::applicationName();
    QSettings stale(QSettings::IniFormat, QSettings::UserScope, org, app);
    stale.setValue("history/enabled", "true");
    stale.setValue("output/name-replace", "STALE");
    stale.sync();
  }

  const QString configPath = dir.filePath("ffchan_config.yaml");
  {
    QFile f(configPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("language: en\ntheme:\n  mode: light\n");
  }

  initializeSettings(configPath);

  // YAML is authoritative: values absent from ffchan_config.yaml must fall back
  // to defaults instead of resurrecting the stale QSettings values.
  QCOMPARE(getSetting("history/enabled", "false"), QStringLiteral("false"));
  QCOMPARE(getSetting("output/name-replace", "default"), QStringLiteral("default"));
  QVERIFY(!getSettingBool("history/enabled", false));

  // Bad values are clamped/normalized on write and read.
  setSetting("history/enabled", "YES");
  QCOMPARE(getSetting("history/enabled"), QStringLiteral("true"));
  QVERIFY(getSettingBool("history/enabled", false));
  setSetting("queue/concurrency", "999");
  QCOMPARE(getSetting("queue/concurrency"), QStringLiteral("8"));
  QCOMPARE(getSettingInt("queue/concurrency", 2, 1, 8), 8);
  QCOMPARE(getSettingInt("queue/concurrency", 2, 1, 4), 4);

  // Persisted font-picker state must survive a "restart" (YAML reload).
  setSetting("font/recent", "[\"Noto Sans\"]");
  QCOMPARE(getSetting("font/recent"), QStringLiteral("[\"Noto Sans\"]"));
  QSettings reloaded(dir.filePath(QStringLiteral("reloaded.ini")), QSettings::IniFormat);
  SettingsManager mgr;
  QVERIFY(mgr.loadYaml(configPath, reloaded));
  QCOMPARE(reloaded.value("font/recent").toString(), QStringLiteral("[\"Noto Sans\"]"));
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
  src.setValue("checker/light-base", "#FAFAFA");
  src.setValue("checker/light-alt", "#EDEFF2");
  src.setValue("checker/dark-base", "#101214");
  src.setValue("checker/dark-alt", "#1C1F24");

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
  // Checkerboard palettes survive the YAML round trip, normalized to #rrggbb.
  QCOMPARE(dst.value("checker/light-base").toString(), QStringLiteral("#fafafa"));
  QCOMPARE(dst.value("checker/light-alt").toString(), QStringLiteral("#edeff2"));
  QCOMPARE(dst.value("checker/dark-base").toString(), QStringLiteral("#101214"));
  QCOMPARE(dst.value("checker/dark-alt").toString(), QStringLiteral("#1c1f24"));
}

void TestCoreUtils::settings_loadYaml_checkerColorFallback() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath("checker.yaml");
  QFile f(path);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write("checker:\n  light-base: not-a-colour\n  light-alt: \"#ABCDEF\"\n");
  f.close();

  QSettings qs(dir.filePath("settings.ini"), QSettings::IniFormat);
  SettingsManager mgr;
  QVERIFY(mgr.loadYaml(path, qs));
  // A malformed colour must not reach the canvas: the default stays.
  QCOMPARE(qs.value("checker/light-base").toString(), QStringLiteral("#FFFFFF"));
  QCOMPARE(qs.value("checker/light-alt").toString(), QStringLiteral("#abcdef"));
  QCOMPARE(qs.value("checker/dark-base").toString(), QStringLiteral("#2A2D36"));
  QCOMPARE(qs.value("checker/dark-alt").toString(), QStringLiteral("#333743"));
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
  for (int i = 0; i < 4096; ++i)
    binary.append(static_cast<char>(i % 251));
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
  QCOMPARE(sys.joinPath(dir.path(), QStringLiteral("a.mp4")), norm(QDir(dir.path()).filePath(QStringLiteral("a.mp4"))));
  QVERIFY(sys.pathExists(dir.path()));
  QVERIFY(!sys.pathExists(QDir(dir.path()).filePath(QStringLiteral("missing.txt"))));

  QCOMPARE(sys.urlToLocalPath(QUrl::fromLocalFile(path)), norm(path));
  QCOMPARE(norm(sys.localPathToUrl(path).toLocalFile()), norm(path));
}

void TestCoreUtils::sysfetch_deleteFileRefusesDirectory() {
  Sysfetch sys;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString subdir = dir.filePath(QStringLiteral("user-folder"));
  QVERIFY(QDir().mkpath(subdir));
  const QString userFile = QDir(subdir).filePath(QStringLiteral("keep-me.txt"));
  QFile f(userFile);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write("user data");
  f.close();

  // A directory output (batch frames, or any folder the user picked) must never
  // be moved to the recycle bin as a whole.
  QVERIFY(!sys.deleteFile(subdir));
  QVERIFY(QFileInfo(subdir).isDir());
  QVERIFY(QFileInfo::exists(userFile));

  // Regular files still delete normally.
  const QString regular = dir.filePath(QStringLiteral("regular.txt"));
  QFile rf(regular);
  QVERIFY(rf.open(QIODevice::WriteOnly));
  rf.write("x");
  rf.close();
  QVERIFY(sys.deleteFile(regular));
  QVERIFY(!QFileInfo::exists(regular));
}

void TestCoreUtils::localization_translatesServiceMessagesAndFallsBack() {
  // No interface language (unit-test default): the Chinese source text is kept.
  setInterfaceLanguage(QString());
  QCOMPARE(localizeText(QStringLiteral("无法解码该图片文件")), QStringLiteral("无法解码该图片文件"));
  QCOMPARE(localizeText(QStringLiteral("没有翻译过的句子")), QStringLiteral("没有翻译过的句子"));

  // English catalogue comes from FFCHAN_TRANSLATION_DIR (set by CTest).
  setInterfaceLanguage(QStringLiteral("en"));
  QCOMPARE(localizeText(QStringLiteral("无法解码该图片文件")), QStringLiteral("Could not decode the image file"));
  QCOMPARE(localizeText(QStringLiteral("没有翻译过的句子")), QStringLiteral("没有翻译过的句子"));
  QCOMPARE(localizeText(QStringLiteral("输出路径不能为空")), QStringLiteral("The output path cannot be empty"));

  // Chinese UI keeps the source text.
  setInterfaceLanguage(QStringLiteral("zh_CN"));
  QCOMPARE(localizeText(QStringLiteral("无法解码该图片文件")), QStringLiteral("无法解码该图片文件"));

  setInterfaceLanguage(QString());
}

QTEST_MAIN(TestCoreUtils)
#include "tst_core_utils.moc"
