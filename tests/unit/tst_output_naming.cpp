// Unified multi-file / sequence naming: Sysfetch::formatIndexedStem + the
// output/index-* and font/* settings round-trip.
#include "app/Settings.h"
#include "core/Sysfetch.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace FFChan;

class TestOutputNaming : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanup();

  void indexedStem_defaultsToOneBasedSuffix();
  void indexedStem_appliesRegexPair();
  void indexedStem_supportsZeroPadding();
  void indexedStem_invalidRegexFallsBack();
  void indexedStem_stripsPathSeparators();
  void indexedStem_handlesEmptyStemAndInvalidIndex();
  void indexedStem_previewMatchesFormat();
  void settings_roundTripIndexAndFontKeys();

private:
  std::unique_ptr<QTemporaryDir> m_settingsDir;
};

void TestOutputNaming::initTestCase() {
  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, m_settingsDir->path());
  initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
}

void TestOutputNaming::cleanup() {
  setSetting(QStringLiteral("output/index-regex"), QStringLiteral("(.+)"));
  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("\\1_{n}"));
}

void TestOutputNaming::indexedStem_defaultsToOneBasedSuffix() {
  Sysfetch sys;
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("sample"), 1), QStringLiteral("sample_1"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("sample"), 2), QStringLiteral("sample_2"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("sample"), 10), QStringLiteral("sample_10"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("sample"), 123), QStringLiteral("sample_123"));
}

void TestOutputNaming::indexedStem_appliesRegexPair() {
  Sysfetch sys;
  setSetting(QStringLiteral("output/index-regex"), QStringLiteral("^(.*)$"));
  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("*\\1_page{n}"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("report"), 3), QStringLiteral("*report_page3"));

  // A regex that matches only part of the stem leaves the rest untouched.
  setSetting(QStringLiteral("output/index-regex"), QStringLiteral("report"));
  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("doc_{n}"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("report_v2"), 2), QStringLiteral("doc_2_v2"));
}

void TestOutputNaming::indexedStem_supportsZeroPadding() {
  Sysfetch sys;
  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("\\1_{n:03d}"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("frame"), 7), QStringLiteral("frame_007"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("frame"), 1234), QStringLiteral("frame_1234"));

  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("\\1_{n:02d}"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("page"), 5), QStringLiteral("page_05"));
}

void TestOutputNaming::indexedStem_invalidRegexFallsBack() {
  Sysfetch sys;
  setSetting(QStringLiteral("output/index-regex"), QStringLiteral("(["));    // invalid
  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("\\1_{n}"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("clip"), 4), QStringLiteral("clip_4"));
}

void TestOutputNaming::indexedStem_stripsPathSeparators() {
  Sysfetch sys;
  // A hostile replacement must never escape the target directory.
  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("sub/\\1_{n}"));
  const QString out = sys.formatIndexedStem(QStringLiteral("clip"), 1);
  QVERIFY(!out.contains(QLatin1Char('/')));
  QVERIFY(!out.contains(QLatin1Char('\\')));

  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("\\1_{n}"));
  const QString withSlash = sys.formatIndexedStem(QStringLiteral("a/b"), 1);
  QVERIFY(!withSlash.contains(QLatin1Char('/')));
}

void TestOutputNaming::indexedStem_handlesEmptyStemAndInvalidIndex() {
  Sysfetch sys;
  QCOMPARE(sys.formatIndexedStem(QString(), 3), QStringLiteral("output_3"));
  // index <= 0 is treated as the first item.
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("sample"), 0), QStringLiteral("sample_1"));
  QCOMPARE(sys.formatIndexedStem(QStringLiteral("sample"), -5), QStringLiteral("sample_1"));
}

void TestOutputNaming::indexedStem_previewMatchesFormat() {
  Sysfetch sys;
  setSetting(QStringLiteral("output/index-replace"), QStringLiteral("\\1_{n:02d}"));
  QCOMPARE(sys.previewIndexedStem(QStringLiteral("shot"), 2), sys.formatIndexedStem(QStringLiteral("shot"), 2));
}

void TestOutputNaming::settings_roundTripIndexAndFontKeys() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  {
    QSettings src(dir.filePath(QStringLiteral("src.ini")), QSettings::IniFormat);
    src.setValue("output/index-regex", QStringLiteral("^(.*)$"));
    src.setValue("output/index-replace", QStringLiteral("\\1_{n:04d}"));
    src.setValue("font/recent", QStringLiteral("[\"Noto Sans\",\"JetBrains Mono\"]"));
    src.setValue("font/favorites", QStringLiteral("[\"Fira Code\"]"));
    SettingsManager mgr;
    const QString yamlPath = dir.filePath(QStringLiteral("ffchan_config.yaml"));
    QVERIFY(mgr.saveYaml(yamlPath, src));

    QSettings dst(dir.filePath(QStringLiteral("dst.ini")), QSettings::IniFormat);
    QVERIFY(mgr.loadYaml(yamlPath, dst));
    QCOMPARE(dst.value("output/index-regex").toString(), QStringLiteral("^(.*)$"));
    QCOMPARE(dst.value("output/index-replace").toString(), QStringLiteral("\\1_{n:04d}"));
    QCOMPARE(dst.value("font/recent").toString(), QStringLiteral("[\"Noto Sans\",\"JetBrains Mono\"]"));
    QCOMPARE(dst.value("font/favorites").toString(), QStringLiteral("[\"Fira Code\"]"));
  }

  // Defaults: a config that does not mention the keys loads them as empty.
  const QString minimal = dir.filePath(QStringLiteral("minimal.yaml"));
  {
    QFile f(minimal);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("language: en\n");
  }
  QSettings loaded(dir.filePath(QStringLiteral("loaded.ini")), QSettings::IniFormat);
  // Loading a valid minimal file must not fail.
  SettingsManager mgr;
  QVERIFY(mgr.loadYaml(minimal, loaded));
  QVERIFY(loaded.value("font/recent").toString().isEmpty());
}

QTEST_MAIN(TestOutputNaming)
#include "tst_output_naming.moc"
