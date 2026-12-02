// Extreme-parameter / hostile-input tests for FFChan::ImageService (task-6).
//
// These tests deliberately feed out-of-range UI values, malformed files and
// combined edit stacks through the public ImageService API.  The contract is:
//   * never crash, never hang for an unreasonable amount of time;
//   * on failure lastSuccess == false and lastMessage explains why;
//   * on success the produced file is readable and has sane dimensions.
//
// Dangerous memory scenarios (100000x100000 export, 16384x16384 export,
// 12000x12000 source load) are executed in a *separate* process with RLIMIT_AS
// / RLIMIT_FSIZE / RLIMIT_CPU applied by a bash wrapper, so an allocation
// failure cannot take down the whole test run.  The child process is this same
// test binary, restricted to the `childScenario` slot.
#include "services/ImageService.h"
#include "support/ffchan_test.h"

#include <QBuffer>
#include <QColor>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdio>

using namespace FFChan;

namespace {

constexpr qint64 kCorruptLoadBudgetMs = 15000;
constexpr qint64 kExtremeExportBudgetMs = 120000;

void recordFailure(const QString &message) {
  QTest::qFail(qPrintable(message), __FILE__, __LINE__);
}

QString fixture(const QString &name) { return FFChanTest::fixturePath(name); }

QByteArray readFileBytes(const QString &path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return f.readAll();
}

QString readFileText(const QString &path) { return QString::fromUtf8(readFileBytes(path)); }

bool writeFileBytes(const QString &path, const QByteArray &bytes) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly)) return false;
  return f.write(bytes) == bytes.size();
}

bool writePng(const QString &path, const QImage &img) { return img.save(path, "PNG"); }

QImage readImageFile(const QString &path, QString *error = nullptr) {
  QImageReader reader(path);
  reader.setAutoTransform(false);
  QImage img = reader.read();
  if (img.isNull() && error) *error = reader.errorString();
  return img;
}

QSize ffprobeImageSize(const QString &path) {
  const QByteArray json = FFChanTest::probeJson(path);
  const QJsonDocument doc = QJsonDocument::fromJson(json);
  const QJsonArray streams = doc.object().value(QStringLiteral("streams")).toArray();
  if (streams.isEmpty()) return {};
  const QJsonObject s = streams.first().toObject();
  return QSize(s.value(QStringLiteral("width")).toInt(),
               s.value(QStringLiteral("height")).toInt());
}

bool ffmpegHasEncoder(const QString &name) {
  static QSet<QString> encoders;
  static bool scanned = false;
  if (!scanned) {
    const auto result = FFChanTest::runProcess(
        FFChanTest::ffmpegBin(), {QStringLiteral("-hide_banner"), QStringLiteral("-encoders")});
    for (const QString &line : QString::fromUtf8(result.out).split('\n')) {
      for (const QString &part : line.split(QRegularExpression(QStringLiteral("\\s+")),
                                            Qt::SkipEmptyParts)) {
        encoders.insert(part);
      }
    }
    scanned = true;
  }
  return encoders.contains(name);
}

qint64 peakRssKb() {
#ifdef Q_OS_LINUX
  QFile f(QStringLiteral("/proc/self/status"));
  if (!f.open(QIODevice::ReadOnly)) return -1;
  const QByteArray data = f.readAll();
  const int idx = data.indexOf("VmHWM:");
  if (idx < 0) return -1;
  const int end = data.indexOf('\n', idx);
  const QByteArray line = data.mid(idx, end - idx);
  const QList<QByteArray> parts = line.simplified().split(' ');
  if (parts.size() < 2) return -1;
  return parts.at(1).toLongLong();
#else
  return -1;
#endif
}

QImage makeAlphaSource(const QSize &size = QSize(320, 240)) {
  QImage img(size, QImage::Format_ARGB32);
  img.fill(Qt::transparent);
  QPainter p(&img);
  p.fillRect(QRect(80, 60, 160, 120), QColor(0, 0, 255, 255));
  p.fillRect(QRect(140, 100, 60, 40), QColor(255, 0, 0, 128));
  p.end();
  return img;
}

QImage makeSolid(const QSize &size, const QColor &color) {
  QImage img(size, QImage::Format_ARGB32);
  img.fill(color);
  return img;
}

struct IcoEntry {
  int width = 0;
  int height = 0;
  QByteArray payload;
};

QList<IcoEntry> parseIco(const QString &path) {
  QList<IcoEntry> entries;
  const QByteArray d = readFileBytes(path);
  if (d.size() < 6) return entries;
  auto u16 = [&](int off) -> int {
    return static_cast<quint8>(d[off]) | (static_cast<quint8>(d[off + 1]) << 8);
  };
  auto u32 = [&](int off) -> quint32 {
    return static_cast<quint32>(static_cast<quint8>(d[off])) |
           (static_cast<quint32>(static_cast<quint8>(d[off + 1])) << 8) |
           (static_cast<quint32>(static_cast<quint8>(d[off + 2])) << 16) |
           (static_cast<quint32>(static_cast<quint8>(d[off + 3])) << 24);
  };
  if (u16(0) != 0 || u16(2) != 1) return entries;
  const int count = u16(4);
  for (int i = 0; i < count; ++i) {
    const int base = 6 + 16 * i;
    if (base + 16 > d.size()) break;
    IcoEntry e;
    e.width = static_cast<quint8>(d[base]) == 0 ? 256 : static_cast<quint8>(d[base]);
    e.height = static_cast<quint8>(d[base + 1]) == 0 ? 256 : static_cast<quint8>(d[base + 1]);
    const quint32 size = u32(base + 8);
    const quint32 offset = u32(base + 12);
    if (static_cast<int>(offset + size) <= d.size()) e.payload = d.mid(static_cast<int>(offset), static_cast<int>(size));
    entries.append(e);
  }
  return entries;
}

int gifLoopCount(const QString &path) {
  const QByteArray d = readFileBytes(path);
  const int idx = d.indexOf("NETSCAPE2.0");
  if (idx < 0 || idx + 15 > d.size()) return -1;
  if (static_cast<quint8>(d[idx + 11]) != 0x03 || static_cast<quint8>(d[idx + 12]) != 0x01) return -1;
  return static_cast<quint8>(d[idx + 13]) | (static_cast<quint8>(d[idx + 14]) << 8);
}

// Patches every Graphic Control Extension in a GIF to delayCs centiseconds.
// Returns the number of patched blocks.
int patchGifDelays(QByteArray &data, quint16 delayCs) {
  int patched = 0;
  for (int i = 0; i + 7 < data.size(); ++i) {
    if (static_cast<quint8>(data[i]) == 0x21 && static_cast<quint8>(data[i + 1]) == 0xF9 &&
        static_cast<quint8>(data[i + 2]) == 0x04) {
      data[i + 4] = static_cast<char>(delayCs & 0xFF);
      data[i + 5] = static_cast<char>((delayCs >> 8) & 0xFF);
      ++patched;
      i += 6;
    }
  }
  return patched;
}

struct ChildRun {
  bool started = false;
  bool crashed = false;
  bool timedOut = false;
  int exitCode = -1;
  qint64 wallMs = 0;
  QString out;
  QString err;
};

struct ChildOutcome {
  bool ok = false;
  bool lastSuccess = false;
  bool readable = false;
  qint64 fileSize = -1;
  int outW = -1;
  int outH = -1;
  bool loadOk = false;
  int previewW = -1;
  int previewH = -1;
  bool generationOk = false;
  qint64 elapsedMs = -1;
  qint64 peakRssKb = -1;
  QString message;
};

ChildOutcome parseChildOutcome(const QString &output) {
  ChildOutcome c;
  const QRegularExpression re(QStringLiteral(
      "CHILD_RESULT ok=(\\d+) lastSuccess=(\\d+) readable=(\\d+) fileSize=(-?\\d+) "
      "outW=(-?\\d+) outH=(-?\\d+) loadOk=(\\d+) previewW=(-?\\d+) previewH=(-?\\d+) "
      "generationOk=(\\d+) elapsedMs=(-?\\d+) peakRssKb=(-?\\d+) message=(.*)"));
  for (const QString &line : output.split('\n')) {
    const int marker = line.indexOf(QStringLiteral("CHILD_RESULT"));
    if (marker < 0) continue;
    const QRegularExpressionMatch m = re.match(line.mid(marker));
    if (!m.hasMatch()) continue;
    c.ok = m.captured(1).toInt() != 0;
    c.lastSuccess = m.captured(2).toInt() != 0;
    c.readable = m.captured(3).toInt() != 0;
    c.fileSize = m.captured(4).toLongLong();
    c.outW = m.captured(5).toInt();
    c.outH = m.captured(6).toInt();
    c.loadOk = m.captured(7).toInt() != 0;
    c.previewW = m.captured(8).toInt();
    c.previewH = m.captured(9).toInt();
    c.generationOk = m.captured(10).toInt() != 0;
    c.elapsedMs = m.captured(11).toLongLong();
    c.peakRssKb = m.captured(12).toLongLong();
    c.message = m.captured(13).trimmed();
    break;
  }
  return c;
}

ChildRun runIsolatedScenario(const QString &scenario, int timeoutMs) {
  ChildRun r;
  const QString self = QCoreApplication::applicationFilePath();

  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(QStringLiteral("FFCHAN_EXTREME_CHILD"), QStringLiteral("1"));
  env.insert(QStringLiteral("FFCHAN_EXTREME_SCENARIO"), scenario);
  if (env.value(QStringLiteral("QT_QPA_PLATFORM")).isEmpty())
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));

  QProcess p;
  p.setProcessEnvironment(env);
  QElapsedTimer timer;
  timer.start();
  // ulimit -v 3 GiB, -f ~1-2 GiB, -t 170 s; then exec the test binary itself.
  const QString script = QStringLiteral(
      "ulimit -v 3145728; ulimit -f 2097152; ulimit -t 170; exec \"$0\" childScenario");
  p.start(QStringLiteral("/bin/bash"), QStringList{QStringLiteral("-c"), script, self});
  r.started = p.waitForStarted(5000);
  if (!r.started) return r;
  if (!p.waitForFinished(timeoutMs)) {
    r.timedOut = true;
    p.kill();
    p.waitForFinished(5000);
  }
  r.wallMs = timer.elapsed();
  r.exitCode = p.exitCode();
  r.crashed = p.exitStatus() == QProcess::CrashExit;
  r.out = QString::fromUtf8(p.readAllStandardOutput());
  r.err = QString::fromUtf8(p.readAllStandardError());
  return r;
}

QString childEvidence(const ChildRun &r) {
  const QString outTail = r.out.right(1600);
  const QString errTail = r.err.right(1600);
  return QStringLiteral("exitCode=%1 crashed=%2 timedOut=%3 wallMs=%4\n--- stdout ---\n%5\n--- stderr ---\n%6")
      .arg(r.exitCode)
      .arg(r.crashed)
      .arg(r.timedOut)
      .arg(r.wallMs)
      .arg(outTail, errTail);
}

void printChildOutcome(const ChildOutcome &c) {
  QString msg = c.message;
  msg.replace(QLatin1Char('\n'), QLatin1Char(' '));
  msg.replace(QLatin1Char('\r'), QLatin1Char(' '));
  msg.truncate(300);
  fprintf(stdout,
          "CHILD_RESULT ok=%d lastSuccess=%d readable=%d fileSize=%lld outW=%d outH=%d "
          "loadOk=%d previewW=%d previewH=%d generationOk=%d elapsedMs=%lld peakRssKb=%lld "
          "message=%s\n",
          c.ok ? 1 : 0, c.lastSuccess ? 1 : 0, c.readable ? 1 : 0,
          static_cast<long long>(c.fileSize), c.outW, c.outH, c.loadOk ? 1 : 0, c.previewW,
          c.previewH, c.generationOk ? 1 : 0, static_cast<long long>(c.elapsedMs),
          static_cast<long long>(c.peakRssKb), msg.toUtf8().constData());
  fflush(stdout);
}

} // namespace

class TestImageExtreme : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  // 1) Extreme export parameters
  void cropExtremes_data();
  void cropExtremes();
  void targetSizeExtremes();
  void rotateExtremes();
  void cornerRadiusExtremes();
  void blurFilterExtremes();
  void alphaFillExtremes();
  void icoExtremes_data();
  void icoExtremes();
  void gifStaticExtremes();
  void gifAnimatedExtremes();
  void gifDelayExtremes();
  void qualityExtremes();
  void pngCompressionParameterHasEffect();
  void exportFailureExtremes();

  // 2) Corrupted / hostile inputs
  void corruptedInputs_data();
  void corruptedInputs();
  void fakeExtensions();
  void singleFrameGif();
  void corruptHugeDimensionsHeader();

  // 3) Full parameter stack
  void parameterStacking();
  void parameterStackingTinyOutput();

  // 4) Isolated memory-risk scenarios (subprocess)
  void childScenario();
  void isolatedMegaSizeExport();
  void isolatedUIMaxExport();
  void isolatedHugeSource();
};

void TestImageExtreme::initTestCase() {
  QVERIFY2(QDir(FFChanTest::fixturesDir()).exists(),
           qPrintable(QStringLiteral("fixtures dir missing: %1").arg(FFChanTest::fixturesDir())));
  for (const QString &name : {"sample_image.png", "sample_anim.gif"}) {
    if (!FFChanTest::requireFixture(name))
      QSKIP(qPrintable(QStringLiteral("缺少 fixture: %1").arg(name)));
  }
  if (!ffmpegHasEncoder(QStringLiteral("png")))
    QSKIP("环境中的 FFmpeg 不可用，无法验证导出路径");
  qInfo().noquote() << "extreme snapshot: ImageService.cpp line-baseline loaded;"
                    << "peakRssKb(before)=" << peakRssKb();
}

void TestImageExtreme::cleanupTestCase() {
  qInfo().noquote() << "peakRssKb(after)=" << peakRssKb();
}

// ---------------------------------------------------------------------------
// 1) Extreme export parameters
// ---------------------------------------------------------------------------

void TestImageExtreme::cropExtremes_data() {
  QTest::addColumn<QVariantMap>("crop");
  QTest::addColumn<QSize>("expectedPreview");

  QTest::newRow("negative") << QVariantMap{{"cropEnabled", true},
                                           {"cropX", -1.0},
                                           {"cropY", -1.0},
                                           {"cropW", 0.0},
                                           {"cropH", 0.0}}
                            << QSize(1, 1);
  QTest::newRow("overflow") << QVariantMap{{"cropEnabled", true},
                                           {"cropX", 2.0},
                                           {"cropY", 2.0},
                                           {"cropW", 0.5},
                                           {"cropH", 0.5}}
                            << QSize(1, 1);
  QTest::newRow("zero-size") << QVariantMap{{"cropEnabled", true},
                                            {"cropX", 0.0},
                                            {"cropY", 0.0},
                                            {"cropW", 0.0},
                                            {"cropH", 0.0}}
                              << QSize(1, 1);
  QTest::newRow("tiny") << QVariantMap{{"cropEnabled", true},
                                       {"cropX", 0.99},
                                       {"cropY", 0.99},
                                       {"cropW", 0.001},
                                       {"cropH", 0.001}}
                        << QSize(1, 1);
  QTest::newRow("negative-w") << QVariantMap{{"cropEnabled", true},
                                             {"cropX", 0.5},
                                             {"cropY", 0.5},
                                             {"cropW", -5.0},
                                             {"cropH", -5.0}}
                               << QSize(1, 1);
  QTest::newRow("valid-half") << QVariantMap{{"cropEnabled", true},
                                             {"cropX", 0.25},
                                             {"cropY", 0.25},
                                             {"cropW", 0.5},
                                             {"cropH", 0.5}}
                               << QSize(320, 240);
}

void TestImageExtreme::cropExtremes() {
  QFETCH(QVariantMap, crop);
  QFETCH(QSize, expectedPreview);

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));

  QVariantMap previewOpts = crop;
  svc.updatePreview(previewOpts);
  const QImage preview = svc.currentPreview(false);
  QVERIFY2(!preview.isNull(), "越界 crop 的预览为空");
  QCOMPARE(preview.size(), expectedPreview);
  // currentPreview(true) intentionally returns the untouched base image.
  QCOMPARE(svc.currentPreview(true).size(), QSize(640, 480));

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("crop.png"));
  QVariantMap exportOpts = crop;
  exportOpts["outputPath"] = out;
  exportOpts["format"] = "png";
  exportOpts["pngCompression"] = 1;
  QElapsedTimer t;
  t.start();
  const bool ok = svc.exportImage(exportOpts);
  const qint64 elapsed = t.elapsed();
  QVERIFY2(ok, qPrintable(QStringLiteral("越界 crop 导出失败: %1").arg(svc.lastMessage())));
  QVERIFY(svc.lastSuccess());
  QVERIFY(QFileInfo(out).size() > 0);
  const QImage img = readImageFile(out);
  QVERIFY2(!img.isNull(), "越界 crop 导出的 PNG 无法读取");
  QCOMPARE(img.size(), expectedPreview);
  QVERIFY(elapsed < 30000);
  qInfo() << "crop" << crop.value("cropX") << crop.value("cropW") << "->" << img.size()
          << "elapsedMs=" << elapsed;
}

void TestImageExtreme::targetSizeExtremes() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  struct Case {
    int width;
    int height;
    QSize expected;
    QString name;
  };
  const QList<Case> cases = {
      {0, 0, QSize(640, 480), QStringLiteral("none")},
      {1, 0, QSize(1, 1), QStringLiteral("w1")},
      {0, 1, QSize(1, 1), QStringLiteral("h1")},
      {-5, -5, QSize(640, 480), QStringLiteral("negative")},
      {100000, 1, QSize(100000, 1), QStringLiteral("w100000")},
      {1, 100000, QSize(1, 100000), QStringLiteral("h100000")},
      {16384, 1, QSize(16384, 1), QStringLiteral("ui-max-width")},
  };

  for (const Case &c : cases) {
    const QString out = dir.filePath(QStringLiteral("size_%1.png").arg(c.name));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["pngCompression"] = 1;
    opts["width"] = c.width;
    opts["height"] = c.height;
    QElapsedTimer t;
    t.start();
    const bool ok = svc.exportImage(opts);
    const qint64 elapsed = t.elapsed();
    QVERIFY2(ok, qPrintable(QStringLiteral("width=%1 height=%2 导出失败: %3")
                                .arg(c.width)
                                .arg(c.height)
                                .arg(svc.lastMessage())));
    QVERIFY(svc.lastSuccess());
    QString err;
    const QImage img = readImageFile(out, &err);
    QVERIFY2(!img.isNull(), qPrintable(QStringLiteral("width=%1 height=%2 输出无法读取: %3")
                                           .arg(c.width)
                                           .arg(c.height)
                                           .arg(err)));
    QCOMPARE(img.size(), c.expected);
    QVERIFY2(elapsed < kExtremeExportBudgetMs,
             qPrintable(QStringLiteral("width=%1 height=%2 导出耗时 %3ms 超预算")
                            .arg(c.width)
                            .arg(c.height)
                            .arg(elapsed)));
    qInfo() << "target" << c.name << "->" << img.size() << "elapsedMs=" << elapsed
            << "peakRssKb=" << peakRssKb();
  }
}

void TestImageExtreme::rotateExtremes() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto exportRotated = [&](double deg, const QString &name) -> QSize {
    const QString out = dir.filePath(QStringLiteral("rot_%1.png").arg(name));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["rotateDeg"] = deg;
    opts["pngCompression"] = 1;
    QElapsedTimer t;
    t.start();
    const bool ok = svc.exportImage(opts);
    const qint64 elapsed = t.elapsed();
    if (!ok) {
      recordFailure(QStringLiteral("rotateDeg=%1 导出失败: %2").arg(deg).arg(svc.lastMessage()));
      return {};
    }
    const QImage img = readImageFile(out);
    if (img.isNull()) {
      recordFailure(QStringLiteral("rotateDeg=%1 输出无法读取").arg(deg));
      return {};
    }
    if (elapsed >= kExtremeExportBudgetMs) {
      recordFailure(QStringLiteral("rotateDeg=%1 导出耗时 %2ms 超预算").arg(deg).arg(elapsed));
    }
    qInfo() << "rotate" << deg << "->" << img.size() << "elapsedMs=" << elapsed;
    return img.size();
  };

  const QSize r45 = exportRotated(45.0, QStringLiteral("45"));
  QVERIFY(!r45.isEmpty());
  QVERIFY2(r45.width() > 640 && r45.height() > 480, "45 度旋转应扩大外接矩形");
  QVERIFY2(qAbs(r45.width() - r45.height()) <= 2, "45 度旋转 640x480 后应近似正方形");

  const QSize r360 = exportRotated(360.0, QStringLiteral("360"));
  QCOMPARE(r360, QSize(640, 480));

  const QSize rNeg90 = exportRotated(-90.0, QStringLiteral("neg90"));
  QCOMPARE(rNeg90, QSize(480, 640));

  // Long-tail: absurd angle must not crash/hang.
  const QSize huge = exportRotated(1.0e9, QStringLiteral("huge"));
  QVERIFY(!huge.isEmpty());
  QVERIFY(huge.width() > 0 && huge.height() > 0);
}

void TestImageExtreme::cornerRadiusExtremes() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString src = dir.filePath(QStringLiteral("square.png"));
  QVERIFY(writePng(src, makeSolid(QSize(64, 64), QColor(255, 255, 255, 255))));
  ImageService svc;
  QVERIFY(svc.loadImage(src));

  for (const int radius : {100, 200, 1000}) {
    svc.updatePreview(QVariantMap{{"cornerRadius", radius}});
    const QImage img = svc.currentPreview(false);
    QCOMPARE(img.size(), QSize(64, 64));
    QCOMPARE(qAlpha(img.pixel(0, 0)), 0);
    QCOMPARE(qAlpha(img.pixel(63, 0)), 0);
    QCOMPARE(qAlpha(img.pixel(32, 32)), 255);
  }

  // Negative radius is a no-op, not a crash.
  svc.updatePreview(QVariantMap{{"cornerRadius", -50}});
  QCOMPARE(qAlpha(svc.currentPreview(false).pixel(0, 0)), 255);

  const QString out = dir.filePath(QStringLiteral("rounded.png"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "png";
  opts["cornerRadius"] = 100;
  QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
  const QImage exported = readImageFile(out);
  QVERIFY(!exported.isNull());
  QCOMPARE(exported.size(), QSize(64, 64));
  QCOMPARE(qAlpha(exported.pixel(0, 0)), 0);
}

void TestImageExtreme::blurFilterExtremes() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QVariantMap opts;
  opts["outputPath"] = dir.filePath(QStringLiteral("filters.png"));
  opts["format"] = "png";
  opts["pngCompression"] = 1;
  opts["blurRadius"] = 1000;
  opts["sharpen"] = 1000;
  opts["vignette"] = 1000;
  opts["tintStrength"] = 1000;
  opts["tintColor"] = QStringLiteral("#00ffff");
  opts["cornerRadius"] = 1000;
  opts["brightness"] = 1000;
  opts["contrast"] = -1000;
  opts["saturation"] = 1000;
  opts["hueShift"] = 1000;
  opts["width"] = 320;
  opts["height"] = 240;
  QElapsedTimer t;
  t.start();
  const bool ok = svc.exportImage(opts);
  const qint64 elapsed = t.elapsed();
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  QVERIFY2(elapsed < kExtremeExportBudgetMs,
           qPrintable(QStringLiteral("极端滤镜导出耗时 %1ms").arg(elapsed)));
  const QImage img = readImageFile(opts.value("outputPath").toString());
  QVERIFY(!img.isNull());
  QCOMPARE(img.size(), QSize(320, 240));
  qInfo() << "extreme filters elapsedMs=" << elapsed;
}

void TestImageExtreme::alphaFillExtremes() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString src = dir.filePath(QStringLiteral("alpha.png"));
  QVERIFY(writePng(src, makeAlphaSource(QSize(64, 64))));
  ImageService svc;
  QVERIFY(svc.loadImage(src));

  struct FillCase {
    QString mode;
    QString color;
  };
  const QList<FillCase> cases = {
      {QStringLiteral("color"), QStringLiteral("#00ff00")},
      {QStringLiteral("color"), QStringLiteral("not-a-color")},
      {QStringLiteral("checker"), QStringLiteral("not-a-color")},
      {QStringLiteral("bogus-mode"), QStringLiteral("#00000000")},
  };

  for (int caseIndex = 0; caseIndex < cases.size(); ++caseIndex) {
    const FillCase &c = cases.at(caseIndex);
    const QString out = dir.filePath(QStringLiteral("fill_%1_%2.jpg")
                                         .arg(c.mode)
                                         .arg(caseIndex));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "jpg";
    opts["quality"] = 95;
    opts["alphaFillMode"] = c.mode;
    opts["alphaFillColor"] = c.color;
    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    const QImage img = readImageFile(out);
    QVERIFY2(!img.isNull(), qPrintable(QStringLiteral("alphaFillMode=%1 输出无法读取").arg(c.mode)));
    QVERIFY2(!img.hasAlphaChannel(), "JPG 输出不应带 alpha");
    // Flattening must have produced an opaque pixel (whatever the fill colour).
    QCOMPARE(qAlpha(img.pixel(0, 0)), 255);
  }
}

void TestImageExtreme::icoExtremes_data() {
  QTest::addColumn<QVariantList>("sizes");
  QTest::addColumn<int>("expectedCount");
  QTest::addColumn<QList<int>>("expectedDims");

  QTest::newRow("16+256") << QVariantList{16, 256} << 2 << QList<int>({16, 256});
  QTest::newRow("only-512") << QVariantList{512} << 6 << QList<int>({16, 32, 48, 64, 128, 256});
  QTest::newRow("duplicates") << QVariantList{32, 32, 32} << 1 << QList<int>({32});
  QTest::newRow("empty") << QVariantList{} << 6 << QList<int>({16, 32, 48, 64, 128, 256});
  QTest::newRow("invalid") << QVariantList{0, -5, 1000} << 6
                           << QList<int>({16, 32, 48, 64, 128, 256});
  QTest::newRow("single-16") << QVariantList{16} << 1 << QList<int>({16});
}

void TestImageExtreme::icoExtremes() {
  QFETCH(QVariantList, sizes);
  QFETCH(int, expectedCount);
  QFETCH(QList<int>, expectedDims);

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("extreme.ico"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "ico";
  opts["icoSizes"] = sizes;
  opts["scaleAlgo"] = "neighbor";
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  QVERIFY(QFileInfo(out).size() > 0);
  const QList<IcoEntry> entries = parseIco(out);
  QCOMPARE(entries.size(), expectedCount);
  for (int i = 0; i < entries.size(); ++i) {
    QCOMPARE(entries.at(i).width, expectedDims.at(i));
    QVERIFY(entries.at(i).payload.startsWith("\x89PNG\r\n\x1a\n"));
    QVERIFY(!QImage::fromData(entries.at(i).payload, "PNG").isNull());
  }
}

void TestImageExtreme::gifStaticExtremes() {
  if (!ffmpegHasEncoder(QStringLiteral("gif")))
    QSKIP("当前 FFmpeg 缺少 GIF 编码器");
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto exportGif = [&](const QString &name, const QVariantMap &extra) -> QString {
    const QString out = dir.filePath(name);
    QVariantMap opts{{"format", "gif"}, {"width", 64}, {"height", 48}};
    for (auto it = extra.cbegin(); it != extra.cend(); ++it) opts.insert(it.key(), it.value());
    opts["outputPath"] = out;
    if (!svc.exportImage(opts)) {
      recordFailure(QStringLiteral("%1 导出失败: %2").arg(name, svc.lastMessage()));
      return {};
    }
    return out;
  };

  for (const int colors : {0, 2, 256}) {
    const QString out = exportGif(QStringLiteral("colors_%1.gif").arg(colors),
                                  QVariantMap{{"gifMaxColors", colors},
                                              {"gifDither", "none"},
                                              {"gifLoop", -1}});
    if (out.isEmpty()) return;
    const QImage img = readImageFile(out);
    QVERIFY2(!img.isNull(), qPrintable(QStringLiteral("gifMaxColors=%1 输出无法读取").arg(colors)));
    QCOMPARE(img.size(), QSize(64, 48));
  }

  // A still GIF has no observable loop behaviour; out-of-range loop values must
  // at least not crash and must produce a readable file.
  for (const int loop : {-1, 0, 5, 1000, 70000}) {
    const QString out = exportGif(QStringLiteral("loop_%1.gif").arg(loop),
                                  QVariantMap{{"gifLoop", loop}, {"gifMaxColors", 16}});
    if (out.isEmpty()) return;
    QVERIFY2(!readImageFile(out).isNull(),
             qPrintable(QStringLiteral("gifLoop=%1 输出无法读取").arg(loop)));
  }

  // Invalid dither values must fail cleanly with a message, not crash.
  {
    const QString badOut = dir.filePath(QStringLiteral("bad_dither.gif"));
    QVariantMap badOpts;
    badOpts["outputPath"] = badOut;
    badOpts["format"] = "gif";
    badOpts["gifDither"] = QStringLiteral("definitely-not-a-dither");
    const bool ok = svc.exportImage(badOpts);
    QVERIFY2(!ok, "非法 gifDither 竟然导出成功（应明确失败）");
    QVERIFY(!svc.lastSuccess());
    QVERIFY(!svc.lastMessage().isEmpty());
  }

  // 1x1 output is still a valid GIF.
  const QString tiny = exportGif(QStringLiteral("tiny.gif"),
                                 QVariantMap{{"width", 1}, {"height", 1}, {"gifMaxColors", 2}});
  if (!tiny.isEmpty()) {
    QCOMPARE(readImageFile(tiny).size(), QSize(1, 1));
  }
}

void TestImageExtreme::gifAnimatedExtremes() {
  if (!ffmpegHasEncoder(QStringLiteral("gif")))
    QSKIP("当前 FFmpeg 缺少 GIF 编码器");
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_anim.gif")));
  QVERIFY(svc.isAnimated());
  svc.setAnimPlaying(false);
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto exportAnimated = [&](const QString &name, const QVariantMap &extra) -> QString {
    const QString out = dir.filePath(name);
    QVariantMap opts = extra;
    opts["outputPath"] = out;
    opts["format"] = "gif";
    opts["exportAnimated"] = true;
    if (!svc.exportImage(opts)) {
      recordFailure(QStringLiteral("%1 导出失败: %2").arg(name, svc.lastMessage()));
      return {};
    }
    return out;
  };

  const QString tiny = exportAnimated(
      QStringLiteral("animated_tiny.gif"),
      QVariantMap{{"width", 1},
                  {"height", 1},
                  {"gifMaxColors", 2},
                  {"gifLoop", -1},
                  {"gifDither", "none"},
                  {"gifBayerScale", 1000}});
  if (tiny.isEmpty()) return;
  QImageReader reader(tiny);
  QVERIFY(reader.canRead());
  QCOMPARE(reader.size(), QSize(1, 1));
  if (reader.supportsAnimation()) QVERIFY(reader.imageCount() > 1);
  QCOMPARE(gifLoopCount(tiny), 0);

  // stats_mode is passed verbatim into the FFmpeg filtergraph; an invalid value
  // must produce an explicit failure, not a crash.
  {
    const QString badOut = dir.filePath(QStringLiteral("bad_stats.gif"));
    QVariantMap badOpts;
    badOpts["outputPath"] = badOut;
    badOpts["format"] = "gif";
    badOpts["exportAnimated"] = true;
    badOpts["width"] = 16;
    badOpts["height"] = 16;
    badOpts["gifStatsMode"] = QStringLiteral("not-a-stats-mode");
    const bool ok = svc.exportImage(badOpts);
    QVERIFY2(!ok, "非法 gifStatsMode 竟然导出成功（应明确失败）");
    QVERIFY(!svc.lastSuccess());
    QVERIFY(!svc.lastMessage().isEmpty());
  }

  if (ffmpegHasEncoder(QStringLiteral("libwebp_anim"))) {
    const QString webp = dir.filePath(QStringLiteral("animated_tiny.webp"));
    QVariantMap opts;
    opts["outputPath"] = webp;
    opts["format"] = "webp";
    opts["exportAnimated"] = true;
    opts["width"] = 1;
    opts["height"] = 1;
    opts["webpLossless"] = false;
    opts["webpMethod"] = 6;
    const bool ok = svc.exportImage(opts);
    QVERIFY2(ok, qPrintable(QStringLiteral("极端动图 WebP 导出失败: %1").arg(svc.lastMessage())));
    QImageReader wr(webp);
    QVERIFY(wr.canRead());
    QCOMPARE(wr.size(), QSize(1, 1));
  } else {
    qInfo() << "skip animated WebP: libwebp_anim missing";
  }
}

void TestImageExtreme::gifDelayExtremes() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QByteArray original = readFileBytes(fixture("sample_anim.gif"));
  QVERIFY(!original.isEmpty());

  QByteArray zeroDelay = original;
  const int patchedZero = patchGifDelays(zeroDelay, 0);
  QVERIFY2(patchedZero >= 2, "未能定位 GIF 帧延时块");
  const QString zeroPath = dir.filePath(QStringLiteral("delay_zero.gif"));
  QVERIFY(writeFileBytes(zeroPath, zeroDelay));

  ImageService zeroSvc;
  QVERIFY2(zeroSvc.loadImage(zeroPath), qPrintable(zeroSvc.lastMessage()));
  QCOMPARE(zeroSvc.frameCount(), 10);
  QVERIFY(zeroSvc.animPlaying());
  // 0 ms delay is clamped to 80 ms, so the frame index must still advance.
  QTRY_VERIFY_WITH_TIMEOUT(zeroSvc.currentFrame() != 0, 3000);
  zeroSvc.setAnimPlaying(false);

  // 0xFFFF is the largest 16-bit delay; interpreted as -1 by a signed reader it
  // must not crash, divide by zero or hang the preview timer.
  QByteArray maxDelay = original;
  QVERIFY(patchGifDelays(maxDelay, 0xFFFF) >= 2);
  const QString maxPath = dir.filePath(QStringLiteral("delay_max.gif"));
  QVERIFY(writeFileBytes(maxPath, maxDelay));

  ImageService maxSvc;
  QElapsedTimer t;
  t.start();
  QVERIFY2(maxSvc.loadImage(maxPath), qPrintable(maxSvc.lastMessage()));
  const qint64 loadMs = t.elapsed();
  QCOMPARE(maxSvc.frameCount(), 10);
  QVERIFY(maxSvc.animPlaying());
  maxSvc.setAnimPlaying(false);
  QVERIFY(loadMs < kCorruptLoadBudgetMs);

  // Export with the pathological delays: success must yield a readable file,
  // failure must be explicit. No crash/hang either way.
  const QString out = dir.filePath(QStringLiteral("delay_max_export.gif"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "gif";
  opts["exportAnimated"] = true;
  opts["width"] = 16;
  opts["height"] = 16;
  opts["gifMaxColors"] = 4;
  opts["gifLoop"] = -1;
  t.restart();
  const bool ok = maxSvc.exportImage(opts);
  const qint64 exportMs = t.elapsed();
  qInfo() << "max-delay animated export ok=" << ok << "elapsedMs=" << exportMs
          << "message=" << maxSvc.lastMessage();
  QVERIFY2(exportMs < kExtremeExportBudgetMs,
           qPrintable(QStringLiteral("极端延时动图导出耗时 %1ms").arg(exportMs)));
  if (ok) {
    QImageReader reader(out);
    QVERIFY(reader.canRead());
    QVERIFY(reader.size().isValid());
  } else {
    QVERIFY(!maxSvc.lastSuccess());
    QVERIFY(!maxSvc.lastMessage().isEmpty());
  }
}

void TestImageExtreme::qualityExtremes() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  struct Case {
    QString format;
    int quality;
    QString name;
  };
  const QList<Case> cases = {
      {QStringLiteral("jpg"), 0, QStringLiteral("jpg_q0")},
      {QStringLiteral("jpg"), 100, QStringLiteral("jpg_q100")},
      {QStringLiteral("webp"), 0, QStringLiteral("webp_q0")},
      {QStringLiteral("webp"), 100, QStringLiteral("webp_q100")},
      {QStringLiteral("png"), 0, QStringLiteral("png_q0")},
      {QStringLiteral("png"), 100, QStringLiteral("png_q100")},
  };

  QMap<QString, qint64> sizes;
  for (const Case &c : cases) {
    if (c.format == "webp" && !ffmpegHasEncoder(QStringLiteral("libwebp"))) {
      qInfo() << "skip" << c.name << ": libwebp missing";
      continue;
    }
    const QString out = dir.filePath(QStringLiteral("%1.%2").arg(c.name, c.format));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = c.format;
    opts["quality"] = c.quality;
    opts["width"] = 64;
    opts["height"] = 48;
    QElapsedTimer t;
    t.start();
    const bool ok = svc.exportImage(opts);
    const qint64 elapsed = t.elapsed();
    QVERIFY2(ok, qPrintable(QStringLiteral("%1 导出失败: %2").arg(c.name, svc.lastMessage())));
    QVERIFY(QFileInfo(out).size() > 0);
    const QImage img = readImageFile(out);
    QVERIFY2(!img.isNull(), qPrintable(QStringLiteral("%1 输出无法读取").arg(c.name)));
    QCOMPARE(img.size(), QSize(64, 48));
    QVERIFY(elapsed < kExtremeExportBudgetMs);
    sizes.insert(c.name, QFileInfo(out).size());
    qInfo() << c.name << "size=" << QFileInfo(out).size() << "elapsedMs=" << elapsed;
  }

  // PNG uses pngCompression (0..9) rather than quality: 100 must clamp to 9.
  for (const int compression : {0, 100}) {
    const QString out = dir.filePath(QStringLiteral("png_comp_%1.png").arg(compression));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["pngCompression"] = compression;
    opts["width"] = 64;
    opts["height"] = 48;
    QElapsedTimer t;
    t.start();
    const bool ok = svc.exportImage(opts);
    const qint64 elapsed = t.elapsed();
    QVERIFY2(ok, qPrintable(QStringLiteral("pngCompression=%1 导出失败: %2")
                                .arg(compression)
                                .arg(svc.lastMessage())));
    QVERIFY(QFileInfo(out).size() > 0);
    const QImage img = readImageFile(out);
    QVERIFY2(!img.isNull(), qPrintable(QStringLiteral("pngCompression=%1 输出无法读取").arg(compression)));
    QCOMPARE(img.size(), QSize(64, 48));
    qInfo() << "png compression" << compression << "size=" << QFileInfo(out).size()
            << "elapsedMs=" << elapsed;
  }

  if (!ffmpegHasEncoder(QStringLiteral("libaom-av1"))) {
    qInfo() << "skip AVIF extreme speed: libaom-av1 missing";
    return;
  }
  for (const int speed : {0, 10}) {
    const QString out = dir.filePath(QStringLiteral("speed_%1.avif").arg(speed));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "avif";
    opts["quality"] = 20;
    opts["avifSpeed"] = speed;
    opts["avifBitDepth"] = 8;
    opts["width"] = 32;
    opts["height"] = 24;
    QElapsedTimer t;
    t.start();
    const bool ok = svc.exportImage(opts);
    const qint64 elapsed = t.elapsed();
    QVERIFY2(ok, qPrintable(QStringLiteral("avifSpeed=%1 导出失败: %2")
                                .arg(speed)
                                .arg(svc.lastMessage())));
    QVERIFY(elapsed < kExtremeExportBudgetMs);
    // Qt < 6.12 official builds do not ship the AVIF image plugin. The export
    // itself is produced by FFmpeg, so validate it with ffprobe instead of
    // failing merely because the test host cannot read AVIF through Qt.
    const QImage img = readImageFile(out);
    const QSize size = img.isNull() ? ffprobeImageSize(out) : img.size();
    QVERIFY2(size.isValid(), qPrintable(QStringLiteral("avifSpeed=%1 输出无法读取（Qt/ffprobe 均失败）")
                                            .arg(speed)));
    QCOMPARE(size, QSize(32, 24));
    qInfo() << "avif speed" << speed << "elapsedMs=" << elapsed
            << "validatedBy=" << (img.isNull() ? "ffprobe" : "Qt");
  }
}

void TestImageExtreme::pngCompressionParameterHasEffect() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto exportPng = [&](int compression, const QString &name) -> QString {
    const QString out = dir.filePath(name);
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["pngCompression"] = compression;
    if (!svc.exportImage(opts)) {
      recordFailure(QStringLiteral("pngCompression=%1 导出失败: %2")
                        .arg(compression)
                        .arg(svc.lastMessage()));
      return {};
    }
    return out;
  };

  const QString none = exportPng(0, QStringLiteral("comp0.png"));   // requested: no compression
  const QString max = exportPng(9, QStringLiteral("comp9.png"));    // requested: max compression
  const QString qmlDefault = exportPng(6, QStringLiteral("comp6.png")); // PicturesPage default
  if (none.isEmpty() || max.isEmpty() || qmlDefault.isEmpty()) return;

  const qint64 size0 = QFileInfo(none).size();
  const qint64 size9 = QFileInfo(max).size();
  const qint64 size6 = QFileInfo(qmlDefault).size();
  const QImage img0 = readImageFile(none);
  const QImage img9 = readImageFile(max);
  QVERIFY(!img0.isNull());
  QVERIFY(!img9.isNull());
  QCOMPARE(img0.size(), QSize(640, 480));
  QCOMPARE(img9.size(), QSize(640, 480));

  qInfo() << "pngCompression sizes: comp0=" << size0 << "comp6=" << size6
          << "comp9=" << size9;
  // max compression must be meaningfully smaller than no compression on a
  // detailed test image; if both are the same the parameter is being ignored.
  QVERIFY2(size9 * 10 < size0 * 9,
           qPrintable(QStringLiteral(
                          "pngCompression 参数无效：comp0=%1 B、comp9=%2 B、QML 默认 comp6=%3 B"
                          "（三档均为无压缩输出，压缩滑块不影响文件体积）")
                          .arg(size0)
                          .arg(size9)
                          .arg(size6)));
}

void TestImageExtreme::exportFailureExtremes() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto expectFailure = [&](const QVariantMap &opts, const QString &what) {
    const bool ok = svc.exportImage(opts);
    if (ok) {
      recordFailure(QStringLiteral("%1 本应失败却成功: %2").arg(what, svc.lastMessage()));
      return;
    }
    if (svc.lastSuccess()) recordFailure(QStringLiteral("%1 失败但 lastSuccess 仍为 true").arg(what));
    if (svc.lastMessage().isEmpty())
      recordFailure(QStringLiteral("%1 失败但没有错误信息").arg(what));
  };

  expectFailure(QVariantMap{{"outputPath", QString()}, {"format", "png"}},
                QStringLiteral("空输出路径"));

  // Path length beyond the filesystem limit.
  const QString longName = dir.filePath(QString(300, QLatin1Char('a')) + QStringLiteral(".png"));
  expectFailure(QVariantMap{{"outputPath", longName}, {"format", "png"}},
                QStringLiteral("超长输出文件名"));

#ifdef Q_OS_LINUX
  if (QFileInfo::exists(QStringLiteral("/dev/full"))) {
    expectFailure(QVariantMap{{"outputPath", QStringLiteral("/dev/full")}, {"format", "png"}},
                  QStringLiteral("/dev/full 写入"));
  }
#endif

  // Trailing space / unknown format must fail cleanly, not crash.
  expectFailure(QVariantMap{{"outputPath", dir.filePath(QStringLiteral("x.png "))},
                            {"format", "png "}},
                QStringLiteral("未知 format"));

  // Uppercase format is accepted by toLower() and must still work.
  const QString upper = dir.filePath(QStringLiteral("upper.PNG"));
  const bool upperOk = svc.exportImage(QVariantMap{{"outputPath", upper}, {"format", "PNG"}});
  QVERIFY2(upperOk, qPrintable(svc.lastMessage()));
  QVERIFY(!readImageFile(upper).isNull());
}

// ---------------------------------------------------------------------------
// 2) Corrupted / hostile inputs
// ---------------------------------------------------------------------------

void TestImageExtreme::corruptedInputs_data() {
  QTest::addColumn<QString>("kind");
  QTest::addColumn<QString>("fileName");
  QTest::addColumn<int>("expect"); // 0 = must fail, 1 = must succeed, 2 = either but consistent

  QTest::newRow("empty-png") << "empty-png" << "empty.png" << 0;
  QTest::newRow("empty-gif") << "empty-gif" << "empty.gif" << 0;
  QTest::newRow("garbage-png") << "garbage-png" << "garbage.png" << 0;
  QTest::newRow("garbage-gif") << "garbage-gif" << "garbage.gif" << 0;
  QTest::newRow("truncated-png") << "truncated-png" << "truncated.png" << 2;
  QTest::newRow("truncated-jpg") << "truncated-jpg" << "truncated.jpg" << 2;
  QTest::newRow("truncated-webp") << "truncated-webp" << "truncated.webp" << 2;
  QTest::newRow("gif-header-only") << "gif-header-only" << "header.gif" << 2;
  QTest::newRow("png-as-jpg") << "png-as-jpg" << "renamed.jpg" << 2;
  QTest::newRow("png-as-mp4") << "png-as-mp4" << "renamed.mp4" << 0;
  QTest::newRow("svg") << "svg" << "vector.svg" << 2;
}

void TestImageExtreme::corruptedInputs() {
  QFETCH(QString, kind);
  QFETCH(QString, fileName);
  QFETCH(int, expect);

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(fileName);

  const QByteArray png = readFileBytes(fixture("sample_image.png"));
  const QByteArray gif = readFileBytes(fixture("sample_anim.gif"));
  QVERIFY(!png.isEmpty());
  QVERIFY(!gif.isEmpty());

  if (kind == "empty-png" || kind == "empty-gif") {
    QVERIFY(writeFileBytes(path, QByteArray()));
  } else if (kind == "garbage-png") {
    QVERIFY(writeFileBytes(path, QByteArrayLiteral("this is definitely not an image")));
  } else if (kind == "garbage-gif") {
    QVERIFY(writeFileBytes(path, QByteArrayLiteral("GIF89a garbage garbage garbage")));
  } else if (kind == "truncated-png") {
    QVERIFY(writeFileBytes(path, png.left(qMin(512, png.size()))));
  } else if (kind == "truncated-jpg") {
    QVERIFY(writeFileBytes(path, readFileBytes(fixture("sample_image.jpg")).left(500)));
  } else if (kind == "truncated-webp") {
    QVERIFY(writeFileBytes(path, readFileBytes(fixture("sample_image.webp")).left(400)));
  } else if (kind == "gif-header-only") {
    QVERIFY(writeFileBytes(path, gif.left(10)));
  } else if (kind == "png-as-jpg") {
    QVERIFY(writeFileBytes(path, png));
  } else if (kind == "png-as-mp4") {
    QVERIFY(writeFileBytes(path, png));
  } else if (kind == "svg") {
    QVERIFY(writeFileBytes(path,
                           QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" "
                                             "width=\"64\" height=\"48\"><rect width=\"64\" "
                                             "height=\"48\" fill=\"red\"/></svg>")));
  } else {
    QFAIL("unknown corrupted-input kind");
  }

  ImageService svc;
  QElapsedTimer t;
  t.start();
  const bool ok = svc.loadImage(path);
  const qint64 loadMs = t.elapsed();
  qInfo() << fileName << "loadOk=" << ok << "elapsedMs=" << loadMs
          << "message=" << svc.lastMessage().left(120);

  QVERIFY2(loadMs < kCorruptLoadBudgetMs,
           qPrintable(QStringLiteral("%1 加载耗时 %2ms，疑似卡死").arg(fileName).arg(loadMs)));
  if (kind == "png-as-mp4") {
    QVERIFY2(!ok, "非图片扩展名应被拒绝");
    QVERIFY(!svc.lastMessage().isEmpty());
  }

  if (ok) {
    QVERIFY2(svc.lastSuccess(), qPrintable(fileName + " 加载成功但 lastSuccess=false"));
    QVERIFY(!svc.currentPreview(false).isNull());
    QVERIFY(svc.sourceWidth() > 0);
    QVERIFY(svc.sourceHeight() > 0);
  } else {
    QVERIFY2(!svc.lastSuccess(), qPrintable(fileName + " 加载失败但 lastSuccess=true"));
    QVERIFY2(!svc.lastMessage().isEmpty(), qPrintable(fileName + " 加载失败但没有错误信息"));
    QVERIFY(svc.currentPreview(false).isNull());
  }
  if (expect == 0) QVERIFY2(!ok, qPrintable(fileName + " 不应被解码成功"));
  if (expect == 1) QVERIFY2(ok, qPrintable(fileName + " 应能加载"));

  // A follow-up edit on a failed/partial service must not crash.
  svc.updatePreview(QVariantMap{{"brightness", 50}, {"rotateDeg", 45}, {"cornerRadius", 100}});
}

void TestImageExtreme::fakeExtensions() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QByteArray png = readFileBytes(fixture("sample_image.png"));

  const QString upper = dir.filePath(QStringLiteral("upper.PNG"));
  QVERIFY(writeFileBytes(upper, png));
  ImageService upperSvc;
  QVERIFY2(upperSvc.loadImage(upper), qPrintable(upperSvc.lastMessage()));
  QCOMPARE(upperSvc.sourceWidth(), 640);
  QCOMPARE(upperSvc.sourceHeight(), 480);

  // No extension at all is rejected up-front (isAllowedImageExt("")).
  const QString noExt = dir.filePath(QStringLiteral("noext"));
  QVERIFY(writeFileBytes(noExt, png));
  ImageService noExtSvc;
  QVERIFY(!noExtSvc.loadImage(noExt));
  QVERIFY(!noExtSvc.lastMessage().isEmpty());
}

void TestImageExtreme::singleFrameGif() {
  if (!ffmpegHasEncoder(QStringLiteral("gif")))
    QSKIP("当前 FFmpeg 缺少 GIF 编码器");
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString gif = dir.filePath(QStringLiteral("single.gif"));
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-y"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"),
       QStringLiteral("error"), QStringLiteral("-i"), fixture("sample_image.png"),
       QStringLiteral("-frames:v"), QStringLiteral("1"), gif},
      60000);
  if (!result.ok() || !QFileInfo(gif).size()) QSKIP("无法生成单帧 GIF fixture");

  ImageService svc;
  QElapsedTimer t;
  t.start();
  QVERIFY2(svc.loadImage(gif), qPrintable(svc.lastMessage()));
  QCOMPARE(svc.frameCount(), 1);
  QVERIFY(!svc.isAnimated());
  QVERIFY(!svc.animPlaying());
  QCOMPARE(svc.currentFrame(), 0);
  svc.setCurrentFrame(5); // clamps to 0 on a still image without crashing
  QCOMPARE(svc.currentFrame(), 0);

  const QString out = dir.filePath(QStringLiteral("single_out.gif"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "gif";
  QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
  QVERIFY(!readImageFile(out).isNull());
  qInfo() << "single frame gif elapsedMs=" << t.elapsed();
}

void TestImageExtreme::corruptHugeDimensionsHeader() {
  // A PNG whose IHDR claims a large canvas but whose IDAT is corrupted.
  // Reading it must fail fast without allocating a multi-GB canvas or crashing.
  // The real 12000x12000 *valid* source is exercised in the memory-limited
  // child process by isolatedHugeSource(); a huge header here would risk the
  // whole test harness on a loaded machine, so this in-process probe uses a
  // smaller but still large 3000x3000 canvas.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QImage headerOnly(3000, 3000, QImage::Format_ARGB32);
  headerOnly.fill(Qt::red);
  QByteArray png;
  {
    QBuffer buf(&png);
    QVERIFY(buf.open(QIODevice::WriteOnly));
    QVERIFY(headerOnly.save(&buf, "PNG"));
  }
  headerOnly = QImage(); // drop the 576 MB buffer before decoding
  // Corrupt the IDAT stream: keep signature + IHDR, flip bytes in the middle.
  if (png.size() > 64) {
    for (int i = png.size() / 2; i < png.size() / 2 + 32 && i < png.size(); ++i)
      png[i] = static_cast<char>(~png.at(i));
  }
  const QString path = dir.filePath(QStringLiteral("huge_head.png"));
  QVERIFY(writeFileBytes(path, png));

  ImageService svc;
  QElapsedTimer t;
  t.start();
  const bool ok = svc.loadImage(path);
  const qint64 elapsed = t.elapsed();
  qInfo() << "3000x3000 corrupted-IDAT PNG loadOk=" << ok << "elapsedMs=" << elapsed
          << "message=" << svc.lastMessage().left(160);
  QVERIFY2(elapsed < kCorruptLoadBudgetMs,
           qPrintable(QStringLiteral("3000x3000 头部损坏 PNG 加载耗时 %1ms").arg(elapsed)));
  if (!ok) {
    QVERIFY(!svc.lastSuccess());
    QVERIFY(!svc.lastMessage().isEmpty());
  } else {
    QVERIFY(svc.sourceWidth() > 0);
  }
}

// ---------------------------------------------------------------------------
// 3) Full parameter stacking
// ---------------------------------------------------------------------------

void TestImageExtreme::parameterStacking() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString src = dir.filePath(QStringLiteral("stack_src.png"));
  QVERIFY(writePng(src, makeAlphaSource(QSize(320, 240))));

  ImageService svc;
  QVERIFY(svc.loadImage(src));

  QVariantMap opts;
  opts["cropEnabled"] = true;
  opts["cropX"] = 0.1;
  opts["cropY"] = 0.1;
  opts["cropW"] = 0.8;
  opts["cropH"] = 0.8;
  opts["mattingMode"] = "global";
  opts["keyColor"] = QStringLiteral("#ff0000");
  opts["mattingTolerance"] = 50;
  opts["mattingFeather"] = 10;
  opts["useRegionBox"] = false;
  opts["brightness"] = 20;
  opts["contrast"] = 15;
  opts["saturation"] = -10;
  opts["hueShift"] = 5;
  opts["filterPreset"] = "warm";
  opts["blurRadius"] = 2;
  opts["sharpen"] = 15;
  opts["tintColor"] = QStringLiteral("#00ffff");
  opts["tintStrength"] = 15;
  opts["vignette"] = 15;
  opts["cornerRadius"] = 40;
  opts["rotateDeg"] = 45.0;
  opts["flipH"] = true;
  opts["alphaFillMode"] = "color";
  opts["alphaFillColor"] = QStringLiteral("#00ff00");

  svc.beginStroke(true, 0.5, 0.5, 0.15); // keep brush participates in the stack

  QElapsedTimer timer;
  timer.start();
  svc.updatePreview(opts);
  const QImage preview = svc.currentPreview(false);
  QVERIFY2(!preview.isNull(), "叠加参数预览为空");
  QVERIFY(preview.width() > 0 && preview.height() > 0);
  QVERIFY2(preview.width() > 300 && preview.width() < 340, "45 度旋转后的预览尺寸异常");
  QCOMPARE(qAlpha(preview.pixel(0, 0)), 0); // rotated bounding-box corner is empty
  QVERIFY(qAlpha(preview.pixel(preview.width() / 2, preview.height() / 2)) > 0);
  const qint64 previewMs = timer.elapsed();
  QVERIFY(previewMs < 30000);

  // PNG export: size comes from crop + rotate + resize, alpha must survive.
  const QString png = dir.filePath(QStringLiteral("stack.png"));
  QVariantMap exportOpts = opts;
  exportOpts["outputPath"] = png;
  exportOpts["format"] = "png";
  exportOpts["width"] = 120;
  exportOpts["height"] = 0;
  exportOpts["pngCompression"] = 1;
  QVERIFY2(svc.exportImage(exportOpts), qPrintable(svc.lastMessage()));
  QVERIFY(svc.lastSuccess());
  const QImage pngImg = readImageFile(png);
  QVERIFY2(!pngImg.isNull(), "叠加参数 PNG 无法读取");
  QCOMPARE(pngImg.size(), QSize(120, 120));
  QCOMPARE(qAlpha(pngImg.pixel(0, 0)), 0);

  // JPG export: the transparent rotated corners are flattened to the fill colour.
  const QString jpg = dir.filePath(QStringLiteral("stack.jpg"));
  exportOpts["outputPath"] = jpg;
  exportOpts["format"] = "jpg";
  QVERIFY2(svc.exportImage(exportOpts), qPrintable(svc.lastMessage()));
  const QImage jpgImg = readImageFile(jpg);
  QVERIFY(!jpgImg.isNull());
  QCOMPARE(jpgImg.size(), QSize(120, 120));
  QVERIFY2(qGreen(jpgImg.pixel(0, 0)) > 180 && qRed(jpgImg.pixel(0, 0)) < 90,
           qPrintable(QStringLiteral("JPG 透明填充颜色异常: (%1,%2,%3)")
                          .arg(qRed(jpgImg.pixel(0, 0)))
                          .arg(qGreen(jpgImg.pixel(0, 0)))
                          .arg(qBlue(jpgImg.pixel(0, 0)))));

  // GIF export with reserved transparency keeps the corner transparent.
  if (ffmpegHasEncoder(QStringLiteral("gif"))) {
    const QString gif = dir.filePath(QStringLiteral("stack.gif"));
    exportOpts["outputPath"] = gif;
    exportOpts["format"] = "gif";
    exportOpts["gifReserveTransparent"] = true;
    exportOpts["gifMaxColors"] = 32;
    QVERIFY2(svc.exportImage(exportOpts), qPrintable(svc.lastMessage()));
    const QImage gifImg = readImageFile(gif);
    QVERIFY(!gifImg.isNull());
    QCOMPARE(gifImg.size(), QSize(120, 120));
    QCOMPARE(qAlpha(gifImg.pixel(0, 0)), 0);
  }

  // ICO export: transparent bounding-box corners must survive into the icon.
  {
    const QString ico = dir.filePath(QStringLiteral("stack.ico"));
    exportOpts["outputPath"] = ico;
    exportOpts["format"] = "ico";
    exportOpts["icoSizes"] = QVariantList{32, 256};
    QVERIFY2(svc.exportImage(exportOpts), qPrintable(svc.lastMessage()));
    const QList<IcoEntry> entries = parseIco(ico);
    QCOMPARE(entries.size(), 2);
    const QImage frame = QImage::fromData(entries.last().payload, "PNG");
    QVERIFY(!frame.isNull());
    QCOMPARE(qAlpha(frame.pixel(0, 0)), 0);
  }

  qInfo() << "stacking previewMs=" << previewMs << "peakRssKb=" << peakRssKb();
}

void TestImageExtreme::parameterStackingTinyOutput() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QVariantMap opts;
  opts["outputPath"] = dir.filePath(QStringLiteral("tiny_stack.png"));
  opts["format"] = "png";
  opts["cropEnabled"] = true;
  opts["cropX"] = -5.0;
  opts["cropY"] = 2.0;
  opts["cropW"] = -1.0;
  opts["cropH"] = 0.0;
  opts["rotateDeg"] = 720.0;
  opts["flipV"] = true;
  opts["blurRadius"] = 1000;
  opts["sharpen"] = 1000;
  opts["cornerRadius"] = 1000;
  opts["brightness"] = 999;
  opts["filterPreset"] = QStringLiteral("grayscale");
  opts["filterPreset"] = QStringLiteral("invert");
  opts["width"] = 1;
  opts["height"] = 1;

  QElapsedTimer t;
  t.start();
  const bool ok = svc.exportImage(opts);
  const qint64 elapsed = t.elapsed();
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  QVERIFY(elapsed < kExtremeExportBudgetMs);
  const QImage img = readImageFile(opts.value("outputPath").toString());
  QVERIFY(!img.isNull());
  QCOMPARE(img.size(), QSize(1, 1));
  qInfo() << "tiny stacked export elapsedMs=" << elapsed;
}

// ---------------------------------------------------------------------------
// 4) Memory-risk isolation: the child runs this same binary with RLIMIT_AS.
// ---------------------------------------------------------------------------

void TestImageExtreme::childScenario() {
  if (!qEnvironmentVariableIsSet("FFCHAN_EXTREME_CHILD"))
    QSKIP("仅由父测试在受内存限制的子进程中运行");
  const QString scenario = qEnvironmentVariable("FFCHAN_EXTREME_SCENARIO");

  ChildOutcome c;
  QTemporaryDir dir;
  if (!dir.isValid()) {
    c.message = QStringLiteral("无法创建临时目录");
    printChildOutcome(c);
    return;
  }

  QElapsedTimer timer;
  timer.start();
  ImageService svc;

  auto verifyHeader = [](const QString &path) -> QSize {
    QImageReader reader(path);
    if (!reader.canRead()) return {};
    return reader.size();
  };

  if (scenario == QStringLiteral("megasize")) {
    c.loadOk = svc.loadImage(fixture("sample_image.png"));
    const QString out = dir.filePath(QStringLiteral("mega.png"));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["width"] = 100000;
    opts["height"] = 100000;
    opts["pngCompression"] = 1;
    c.ok = svc.exportImage(opts);
    c.lastSuccess = svc.lastSuccess();
    c.message = svc.lastMessage();
    c.fileSize = QFileInfo(out).size();
    if (c.ok) {
      // Header-only validation: a full 100000x100000 decode is impossible under
      // the artificial memory limit (and pointless for a robustness test).
      const QSize declared = verifyHeader(out);
      c.readable = declared.isValid();
      c.outW = declared.width();
      c.outH = declared.height();
    }
  } else if (scenario == QStringLiteral("ui-max")) {
    c.loadOk = svc.loadImage(fixture("sample_image.png"));
    const QString out = dir.filePath(QStringLiteral("ui_max.png"));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["width"] = 16384; // PicturesPage width/height IntValidator top
    opts["height"] = 16384;
    opts["pngCompression"] = 1;
    opts["scaleAlgo"] = "neighbor";
    c.ok = svc.exportImage(opts);
    c.lastSuccess = svc.lastSuccess();
    c.message = svc.lastMessage();
    c.fileSize = QFileInfo(out).size();
    if (c.ok) {
      // Header-only validation: fully decoding 16384x16384 (~1 GiB ARGB32) does
      // not fit in the 3 GiB address-space cap together with the decoder copy.
      const QSize declared = verifyHeader(out);
      c.readable = declared.isValid();
      c.outW = declared.width();
      c.outH = declared.height();
    }
  } else if (scenario == QStringLiteral("huge-source")) {
    const QString src = dir.filePath(QStringLiteral("huge_12000.png"));
    const auto gen = FFChanTest::runProcess(
        FFChanTest::ffmpegBin(),
        {QStringLiteral("-y"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"),
         QStringLiteral("error"), QStringLiteral("-f"), QStringLiteral("lavfi"),
         QStringLiteral("-i"), QStringLiteral("color=c=red:s=12000x12000"),
         QStringLiteral("-frames:v"), QStringLiteral("1"), src},
        170000);
    c.generationOk = gen.ok() && QFileInfo(src).size() > 0;
    if (c.generationOk) {
      c.loadOk = svc.loadImage(src);
      c.message = svc.lastMessage();
      if (!c.loadOk) {
        QImageReader probe(src);
        const QSize declared = probe.size();
        const bool canRead = probe.canRead();
        probe.read();
        c.message = QStringLiteral("%1 [canRead=%2 declared=%3x%4 readerErr=%5 allocLimit=%6MiB]")
                        .arg(svc.lastMessage())
                        .arg(canRead)
                        .arg(declared.width())
                        .arg(declared.height())
                        .arg(probe.errorString())
                        .arg(QImageReader::allocationLimit());
      }
      if (c.loadOk) {
        const QImage preview = svc.currentPreview(false);
        c.previewW = preview.width();
        c.previewH = preview.height();
        svc.updatePreview(QVariantMap{{"rotateDeg", 45.0}, {"brightness", 10}});
        const QImage edited = svc.currentPreview(false);
        c.outW = edited.width();
        c.outH = edited.height();
      }
    } else {
      c.message = QStringLiteral("无法生成 12000x12000 PNG fixture（内存限制）");
    }
  } else {
    c.message = QStringLiteral("未知 scenario: %1").arg(scenario);
  }

  c.elapsedMs = timer.elapsed();
  c.peakRssKb = peakRssKb();
  printChildOutcome(c);
}

void TestImageExtreme::isolatedMegaSizeExport() {
#if !defined(Q_OS_UNIX)
  QSKIP("子进程 RLIMIT_AS/RLIMIT_FSIZE 隔离依赖 bash + ulimit，仅在 Unix 测试环境可用");
#endif
  const ChildRun run = runIsolatedScenario(QStringLiteral("megasize"), 180000);
  QVERIFY2(run.started, qPrintable(childEvidence(run)));
  QVERIFY2(!run.crashed,
           qPrintable(QStringLiteral("100000x100000 导出使隔离子进程崩溃（疑似 bad_alloc/SIGABRT）\n")
                      + childEvidence(run)));
  QVERIFY2(!run.timedOut, qPrintable(QStringLiteral("100000x100000 导出超时（疑似卡死）\n") +
                                    childEvidence(run)));
  QVERIFY2(run.exitCode == 0, qPrintable(childEvidence(run)));

  const ChildOutcome c = parseChildOutcome(run.out);
  QVERIFY2(c.elapsedMs >= 0, qPrintable(QStringLiteral("子进程未输出 CHILD_RESULT\n") + childEvidence(run)));
  qInfo() << "megasize: ok=" << c.ok << "lastSuccess=" << c.lastSuccess
          << "elapsedMs=" << c.elapsedMs << "peakRssKb=" << c.peakRssKb
          << "message=" << c.message.left(200);
  if (c.ok) {
    QVERIFY2(c.readable, "100000x100000 导出声称成功但输出不可读");
    QCOMPARE(c.outW, 100000);
    QCOMPARE(c.outH, 100000);
  } else {
    QVERIFY2(!c.message.isEmpty(), "100000x100000 导出失败但没有错误信息");
    QVERIFY(!c.lastSuccess);
  }
  QVERIFY(run.wallMs < 180000);
}

void TestImageExtreme::isolatedUIMaxExport() {
#if !defined(Q_OS_UNIX)
  QSKIP("子进程 RLIMIT_AS/RLIMIT_FSIZE 隔离依赖 bash + ulimit，仅在 Unix 测试环境可用");
#endif
  const ChildRun run = runIsolatedScenario(QStringLiteral("ui-max"), 180000);
  QVERIFY2(run.started, qPrintable(childEvidence(run)));
  QVERIFY2(!run.crashed,
           qPrintable(QStringLiteral("16384x16384 导出使隔离子进程崩溃（UI 允许的最大尺寸）\n") +
                      childEvidence(run)));
  QVERIFY2(!run.timedOut, qPrintable(QStringLiteral("16384x16384 导出超时（疑似卡死）\n") +
                                    childEvidence(run)));
  QVERIFY2(run.exitCode == 0, qPrintable(childEvidence(run)));

  const ChildOutcome c = parseChildOutcome(run.out);
  QVERIFY2(c.elapsedMs >= 0, qPrintable(QStringLiteral("子进程未输出 CHILD_RESULT\n") + childEvidence(run)));
  qInfo() << "ui-max: ok=" << c.ok << "fileSize=" << c.fileSize << "elapsedMs=" << c.elapsedMs
          << "peakRssKb=" << c.peakRssKb << "message=" << c.message.left(200);
  QVERIFY2(c.elapsedMs < 170000, "16384x16384 导出接近/超过 CPU 时间上限");
  if (c.ok) {
    QVERIFY2(c.readable, "16384x16384 导出声称成功但输出不可读");
    QCOMPARE(c.outW, 16384);
    QCOMPARE(c.outH, 16384);
  } else {
    QVERIFY2(!c.message.isEmpty(), "16384x16384 导出失败但没有错误信息");
    QVERIFY(!c.lastSuccess);
  }
}

void TestImageExtreme::isolatedHugeSource() {
#if !defined(Q_OS_UNIX)
  QSKIP("子进程 RLIMIT_AS/RLIMIT_FSIZE 隔离依赖 bash + ulimit，仅在 Unix 测试环境可用");
#endif
  const ChildRun run = runIsolatedScenario(QStringLiteral("huge-source"), 240000);
  QVERIFY2(run.started, qPrintable(childEvidence(run)));
  QVERIFY2(!run.crashed,
           qPrintable(QStringLiteral("12000x12000 源图加载使隔离子进程崩溃\n") +
                      childEvidence(run)));
  QVERIFY2(!run.timedOut, qPrintable(QStringLiteral("12000x12000 源图加载超时（疑似卡死）\n") +
                                    childEvidence(run)));
  QVERIFY2(run.exitCode == 0, qPrintable(childEvidence(run)));

  const ChildOutcome c = parseChildOutcome(run.out);
  QVERIFY2(c.elapsedMs >= 0, qPrintable(QStringLiteral("子进程未输出 CHILD_RESULT\n") + childEvidence(run)));
  qInfo() << "huge-source: generationOk=" << c.generationOk << "loadOk=" << c.loadOk
          << "preview=" << c.previewW << "x" << c.previewH << "edited=" << c.outW << "x"
          << c.outH << "elapsedMs=" << c.elapsedMs << "peakRssKb=" << c.peakRssKb;
  if (!c.generationOk) QSKIP("12000x12000 fixture 在内存限制下无法生成，跳过该内存风险场景");
  QVERIFY2(c.loadOk, qPrintable(QStringLiteral("12000x12000 有效 PNG 加载失败: %1")
                                    .arg(c.message)));
  QVERIFY(c.previewW > 0 && c.previewH > 0);
  QVERIFY(c.outW > 0 && c.outH > 0);
  QVERIFY2(c.elapsedMs < 240000, "12000x12000 加载+预览耗时过长");
}

QTEST_MAIN(TestImageExtreme)
#include "tst_image_extreme.moc"
