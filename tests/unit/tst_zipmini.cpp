// Regression tests for FFChan::ZipMini (docs review P0 D1/D2/D27).
//
// These tests never trust the production writer to produce malformed input: a
// minimal ZIP is assembled byte-by-byte here so the central directory can
// declare absurd uncompressed sizes, bogus CRCs or out-of-bounds offsets and
// the reader must reject the archive without allocating/crashing.
#include "core/ZipMini.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QMap>
#include <QTemporaryDir>
#include <QtTest>

using namespace FFChan;

namespace {

void appendU16(QByteArray &b, quint16 v) {
  b.append(static_cast<char>(v & 0xFF));
  b.append(static_cast<char>((v >> 8) & 0xFF));
}

void appendU32(QByteArray &b, quint32 v) {
  b.append(static_cast<char>(v & 0xFF));
  b.append(static_cast<char>((v >> 8) & 0xFF));
  b.append(static_cast<char>((v >> 16) & 0xFF));
  b.append(static_cast<char>((v >> 24) & 0xFF));
}

void setU32(QByteArray &b, qsizetype off, quint32 v) {
  QVERIFY2(off + 4 <= b.size(), "patch offset out of range");
  b[off] = static_cast<char>(v & 0xFF);
  b[off + 1] = static_cast<char>((v >> 8) & 0xFF);
  b[off + 2] = static_cast<char>((v >> 16) & 0xFF);
  b[off + 3] = static_cast<char>((v >> 24) & 0xFF);
}

quint32 crcOf(const QByteArray &data) {
  return static_cast<quint32>(mz_crc32(MZ_CRC32_INIT,
                                       reinterpret_cast<const unsigned char *>(data.constData()),
                                       static_cast<size_t>(data.size())));
}

struct EntrySpec {
  QByteArray name;
  QByteArray data;
};

struct BuiltZip {
  QByteArray bytes;
  QList<qsizetype> centralOffsets;
  QList<qsizetype> localOffsets;
};

// Assembles a ZIP with correct fields so individual fields can then be patched.
BuiltZip buildZip(const QList<EntrySpec> &entries) {
  BuiltZip z;
  QByteArray &b = z.bytes;
  for (const EntrySpec &e : entries) {
    const QByteArray &payload = e.data;
    z.localOffsets << b.size();
    appendU32(b, 0x04034b50u);
    appendU16(b, 20);
    appendU16(b, 0x0800u);
    appendU16(b, 0);  // stored: the malformed-archive tests only need valid framing
    appendU16(b, 0);
    appendU16(b, 0);
    appendU32(b, crcOf(e.data));
    appendU32(b, static_cast<quint32>(payload.size()));
    appendU32(b, static_cast<quint32>(e.data.size()));
    appendU16(b, static_cast<quint16>(e.name.size()));
    appendU16(b, 0);
    b.append(e.name);
    b.append(payload);
  }
  const qsizetype cdStart = b.size();
  for (int i = 0; i < entries.size(); ++i) {
    const EntrySpec &e = entries.at(i);
    z.centralOffsets << b.size();
    appendU32(b, 0x02014b50u);
    appendU16(b, 20);
    appendU16(b, 20);
    appendU16(b, 0x0800u);
    appendU16(b, 0);
    appendU16(b, 0);
    appendU16(b, 0);
    appendU32(b, crcOf(e.data));
    appendU32(b, static_cast<quint32>(e.data.size()));
    appendU32(b, static_cast<quint32>(e.data.size()));
    appendU16(b, static_cast<quint16>(e.name.size()));
    appendU16(b, 0);
    appendU16(b, 0);
    appendU16(b, 0);
    appendU16(b, 0);
    appendU32(b, 0);
    appendU32(b, static_cast<quint32>(z.localOffsets.at(i)));
    b.append(e.name);
  }
  const qsizetype cdEnd = b.size();
  appendU32(b, 0x06054b50u);
  appendU16(b, 0);
  appendU16(b, 0);
  appendU16(b, static_cast<quint16>(entries.size()));
  appendU16(b, static_cast<quint16>(entries.size()));
  appendU32(b, static_cast<quint32>(cdEnd - cdStart));
  appendU32(b, static_cast<quint32>(cdStart));
  appendU16(b, 0);
  return z;
}

bool writeBytes(const QString &path, const QByteArray &bytes) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly)) return false;
  return f.write(bytes) == bytes.size();
}

QByteArray readBytes(const QString &path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return f.readAll();
}

} // namespace

class TestZipMini : public QObject {
  Q_OBJECT

private slots:
  void roundTrip_allEntries();
  void writeSetsUtf8NameFlag();
  void rejectsGarbage();
  void rejectsTruncatedArchive();
  void malformedDeclaredSize_data();
  void malformedDeclaredSize();
  void badCrcRejected();
  void badLocalHeaderOffsetRejected();
  void zipBombRatioRejected();
  void writeFailureKeepsExistingTarget();
};

void TestZipMini::roundTrip_allEntries() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString zipPath = dir.filePath(QStringLiteral("roundtrip.zip"));

  QMap<QString, QByteArray> entries;
  entries.insert(QStringLiteral("[Content_Types].xml"), QByteArrayLiteral("<Types/>"));
  entries.insert(QStringLiteral("word/document.xml"),
                 QByteArrayLiteral("<w:document><w:body>中文内容</w:body></w:document>"));
  entries.insert(QStringLiteral("word/empty.txt"), QByteArray());
  entries.insert(QStringLiteral("word/中文名.txt"), QByteArrayLiteral("utf8 name payload"));
  QVERIFY2(ZipMini::writeAllEntries(zipPath, entries), "writeAllEntries failed");
  QVERIFY(QFileInfo(zipPath).size() > 0);

  QMap<QString, QByteArray> readBack;
  QVERIFY2(ZipMini::readAllEntries(zipPath, readBack), "readAllEntries failed");
  QCOMPARE(readBack.size(), static_cast<qsizetype>(entries.size()));
  for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
    QVERIFY2(readBack.contains(it.key()), qPrintable(QStringLiteral("missing entry %1").arg(it.key())));
    QCOMPARE(readBack.value(it.key()), it.value());
  }
}

void TestZipMini::writeSetsUtf8NameFlag() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString zipPath = dir.filePath(QStringLiteral("flags.zip"));
  QMap<QString, QByteArray> entries;
  entries.insert(QStringLiteral("word/中文.txt"), QByteArrayLiteral("payload"));
  QVERIFY(ZipMini::writeAllEntries(zipPath, entries));

  const QByteArray raw = readBytes(zipPath);
  QVERIFY(raw.size() > 40);
  // Local file header: general purpose bit flag lives at offset 6.
  const quint16 localFlags = static_cast<quint8>(raw.at(6)) |
                             (static_cast<quint16>(static_cast<quint8>(raw.at(7))) << 8);
  QVERIFY2((localFlags & 0x0800u) != 0, "local header lacks UTF-8 name flag (bit 11)");

  // Central directory header: signature 0x02014b50, flags at +8.
  const QByteArray sig = QByteArrayLiteral("PK\x01\x02");
  const int cd = raw.indexOf(sig);
  QVERIFY(cd > 0);
  const quint16 cdFlags = static_cast<quint8>(raw.at(cd + 8)) |
                          (static_cast<quint16>(static_cast<quint8>(raw.at(cd + 9))) << 8);
  QVERIFY2((cdFlags & 0x0800u) != 0, "central header lacks UTF-8 name flag (bit 11)");
}

void TestZipMini::rejectsGarbage() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString path = dir.filePath(QStringLiteral("garbage.zip"));
  QVERIFY(writeBytes(path, QByteArrayLiteral("this is definitely not a zip file at all")));
  QMap<QString, QByteArray> entries;
  entries.insert(QStringLiteral("stale"), QByteArrayLiteral("must be cleared"));
  QVERIFY(!ZipMini::readAllEntries(path, entries));
  QVERIFY2(entries.isEmpty(), "rejected archive must not leave stale entries behind");

  QVERIFY(!ZipMini::readAllEntries(dir.filePath(QStringLiteral("missing.zip")), entries));
}

void TestZipMini::rejectsTruncatedArchive() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const BuiltZip zip = buildZip({{QByteArrayLiteral("a.txt"), QByteArrayLiteral("hello world")}});
  QVERIFY(zip.bytes.size() > 30);

  const QString half = dir.filePath(QStringLiteral("half.zip"));
  QVERIFY(writeBytes(half, zip.bytes.left(zip.bytes.size() / 2)));
  QMap<QString, QByteArray> entries;
  QVERIFY2(!ZipMini::readAllEntries(half, entries), "truncated archive must be rejected");

  const QString noEocd = dir.filePath(QStringLiteral("noeocd.zip"));
  QVERIFY(writeBytes(noEocd, zip.bytes.left(zip.bytes.size() - 22)));
  QVERIFY(!ZipMini::readAllEntries(noEocd, entries));
}

void TestZipMini::malformedDeclaredSize_data() {
  // Declared uncompressed sizes that previously corrupted the heap
  // (int truncation / absurd allocations) / exceeded the entry budget.
  QTest::addColumn<quint32>("declaredSize");
  QTest::newRow("0xFFFFFFFF") << quint32(0xFFFFFFFFu);
  QTest::newRow("0x80000000") << quint32(0x80000000u);
  QTest::newRow("0x7FFFFFFF") << quint32(0x7FFFFFFFu);
  QTest::newRow(">64MiB") << quint32(64u * 1024u * 1024u + 1u);
  QTest::newRow("2GiB") << quint32(2u * 1024u * 1024u * 1024u);
}

void TestZipMini::malformedDeclaredSize() {
  QFETCH(quint32, declaredSize);
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  BuiltZip zip = buildZip({{QByteArrayLiteral("word/document.xml"), QByteArrayLiteral("payload")}});
  QCOMPARE(zip.centralOffsets.size(), static_cast<qsizetype>(1));
  setU32(zip.bytes, zip.centralOffsets.first() + 24, declaredSize);

  const QString path = dir.filePath(QStringLiteral("badsize.zip"));
  QVERIFY(writeBytes(path, zip.bytes));
  QMap<QString, QByteArray> entries;
  QVERIFY2(!ZipMini::readAllEntries(path, entries),
           "declared uncompressed size out of budget must be rejected");
  QVERIFY(entries.isEmpty());
}

void TestZipMini::badCrcRejected() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  BuiltZip zip = buildZip({{QByteArrayLiteral("word/document.xml"),
                            QByteArrayLiteral("crc will be corrupted")}});
  // Corrupt the CRC in the central directory (offset +16) and local header (+14).
  setU32(zip.bytes, zip.centralOffsets.first() + 16, 0xDEADBEEFu);
  setU32(zip.bytes, zip.localOffsets.first() + 14, 0xDEADBEEFu);

  const QString path = dir.filePath(QStringLiteral("badcrc.zip"));
  QVERIFY(writeBytes(path, zip.bytes));
  QMap<QString, QByteArray> entries;
  QVERIFY2(!ZipMini::readAllEntries(path, entries), "CRC mismatch must not be silently accepted");
  QVERIFY(entries.isEmpty());
}

void TestZipMini::badLocalHeaderOffsetRejected() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  BuiltZip zip = buildZip({{QByteArrayLiteral("word/document.xml"), QByteArrayLiteral("payload")}});
  // Point the local header offset far past the end of the file.
  setU32(zip.bytes, zip.centralOffsets.first() + 42, 0x00FFFFFFu);

  const QString path = dir.filePath(QStringLiteral("badoffset.zip"));
  QVERIFY(writeBytes(path, zip.bytes));
  QMap<QString, QByteArray> entries;
  QVERIFY(!ZipMini::readAllEntries(path, entries));
}

void TestZipMini::zipBombRatioRejected() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  // 1 KiB of compressed data claiming 60 MiB uncompressed: ratio ~60000:1.
  const QByteArray declaredPayload(1024, 'A');
  BuiltZip zip;
  QByteArray &b = zip.bytes;
  zip.localOffsets << b.size();
  appendU32(b, 0x04034b50u);
  appendU16(b, 20);
  appendU16(b, 0x0800u);
  appendU16(b, 8);
  appendU16(b, 0);
  appendU16(b, 0);
  appendU32(b, crcOf(declaredPayload));
  appendU32(b, 1024);
  appendU32(b, 60u * 1024u * 1024u);
  appendU16(b, 20);
  appendU16(b, 0);
  b.append("word/document.xml");
  b.append(declaredPayload);

  const qsizetype cdStart = b.size();
  zip.centralOffsets << b.size();
  appendU32(b, 0x02014b50u);
  appendU16(b, 20);
  appendU16(b, 20);
  appendU16(b, 0x0800u);
  appendU16(b, 8);
  appendU16(b, 0);
  appendU16(b, 0);
  appendU32(b, crcOf(declaredPayload));
  appendU32(b, 1024);
  appendU32(b, 60u * 1024u * 1024u);
  appendU16(b, 20);
  appendU16(b, 0);
  appendU16(b, 0);
  appendU16(b, 0);
  appendU16(b, 0);
  appendU32(b, 0);
  appendU32(b, 0);
  b.append("word/document.xml");
  const qsizetype cdEnd = b.size();
  appendU32(b, 0x06054b50u);
  appendU16(b, 0);
  appendU16(b, 0);
  appendU16(b, 1);
  appendU16(b, 1);
  appendU32(b, static_cast<quint32>(cdEnd - cdStart));
  appendU32(b, static_cast<quint32>(cdStart));
  appendU16(b, 0);

  const QString path = dir.filePath(QStringLiteral("bomb.zip"));
  QVERIFY(writeBytes(path, b));
  QMap<QString, QByteArray> entries;
  QVERIFY2(!ZipMini::readAllEntries(path, entries),
           "suspicious compression ratio (zip bomb) must be rejected");
}

void TestZipMini::writeFailureKeepsExistingTarget() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Writing to a missing directory must fail cleanly.
  QVERIFY(!ZipMini::writeAllEntries(dir.filePath(QStringLiteral("nope/x.zip")),
                                    {{QStringLiteral("a"), QByteArrayLiteral("b")}}));

  // An entry beyond the per-entry budget is refused and must not clobber a target.
  const QString target = dir.filePath(QStringLiteral("keep.zip"));
  QVERIFY(writeBytes(target, QByteArrayLiteral("SENTINEL-OLD-CONTENT")));
  QMap<QString, QByteArray> oversized;
  oversized.insert(QStringLiteral("boom.bin"),
                   QByteArray(static_cast<int>(ZipMini::kMaxEntryUncompressed + 1), 'x'));
  QVERIFY(!ZipMini::writeAllEntries(target, oversized));
  QCOMPARE(readBytes(target), QByteArrayLiteral("SENTINEL-OLD-CONTENT"));

  // No stray QSaveFile temp files must be left behind.
  const QStringList leftovers = QDir(dir.path()).entryList(QStringList{QStringLiteral(".*")},
                                                           QDir::Files | QDir::Hidden);
  QVERIFY2(leftovers.isEmpty(), qPrintable(leftovers.join(QStringLiteral(", "))));
}

QTEST_GUILESS_MAIN(TestZipMini)
#include "tst_zipmini.moc"
