// Regression tests for independent video/audio speed control,
// time-stretch vs resample pitch behavior, trim duration handling,
// reverse coordination, subtitle burn-in ordering, and preview clips.

#include "services/FFmpegService.h"
#include "support/ffchan_test.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace FFChan;

namespace {

QVariantMap baseOpts(const QString &input, const QString &output, const QString &container = QStringLiteral("mp4")) {
  QVariantMap opts;
  opts[QStringLiteral("inputPath")] = input;
  opts[QStringLiteral("outputPath")] = output;
  opts[QStringLiteral("container")] = container;
  opts[QStringLiteral("videoCodec")] = container == QStringLiteral("m4a") ? QStringLiteral("none") : QStringLiteral("libx264");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("aac");
  opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
  opts[QStringLiteral("rateMode")] = QStringLiteral("crf");
  opts[QStringLiteral("crf")] = 28;
  return opts;
}

QString argValue(const QStringList &args, const QString &flag) {
  const int idx = args.indexOf(flag);
  if (idx >= 0 && idx + 1 < args.size())
    return args.at(idx + 1);
  return QString();
}

struct StreamDurations {
  double container = -1.0;
  double video = -1.0;
  double audio = -1.0;
};

StreamDurations probeStreamDurations(const QString &path) {
  StreamDurations d;
  const QByteArray raw = FFChanTest::probeJson(path);
  const QJsonDocument doc = QJsonDocument::fromJson(raw);
  if (!doc.isObject())
    return d;
  const QJsonObject root = doc.object();
  bool ok = false;
  const double fmtDur = root.value(QStringLiteral("format")).toObject().value(QStringLiteral("duration")).toString().toDouble(&ok);
  d.container = ok ? fmtDur : -1.0;
  const QJsonArray streams = root.value(QStringLiteral("streams")).toArray();
  for (const auto &v : streams) {
    const QJsonObject s = v.toObject();
    const QString kind = s.value(QStringLiteral("codec_type")).toString();
    bool sOk = false;
    const double dur = s.value(QStringLiteral("duration")).toString().toDouble(&sOk);
    const double resolved = sOk ? dur : -1.0;
    if (kind == QStringLiteral("video") && d.video < 0)
      d.video = resolved;
    else if (kind == QStringLiteral("audio") && d.audio < 0)
      d.audio = resolved;
  }
  return d;
}

double zeroCrossingRate(const QString &audioPath) {
  const auto res = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-i"),
       audioPath, QStringLiteral("-vn"), QStringLiteral("-f"), QStringLiteral("s16le"), QStringLiteral("-ac"),
       QStringLiteral("1"), QStringLiteral("-ar"), QStringLiteral("8000"), QStringLiteral("pipe:1")},
      30000);
  if (!res.ok() || res.out.size() < 400)
    return -1.0;
  const auto *samples = reinterpret_cast<const qint16 *>(res.out.constData());
  const int count = static_cast<int>(res.out.size() / sizeof(qint16));
  int crossings = 0;
  for (int i = 1; i < count; ++i) {
    if ((samples[i - 1] < 0 && samples[i] >= 0) || (samples[i - 1] >= 0 && samples[i] < 0))
      ++crossings;
  }
  return static_cast<double>(crossings) / static_cast<double>(count);
}

int maxLumaAt(const QString &videoPath, double sec) {
  const auto res = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-ss"),
       QString::number(sec, 'f', 3), QStringLiteral("-i"), videoPath, QStringLiteral("-frames:v"),
       QStringLiteral("1"), QStringLiteral("-f"), QStringLiteral("rawvideo"), QStringLiteral("-pix_fmt"),
       QStringLiteral("gray"), QStringLiteral("pipe:1")},
      30000);
  if (!res.ok() || res.out.isEmpty())
    return -1;
  int best = 0;
  for (unsigned char byte : res.out)
    best = qMax(best, static_cast<int>(byte));
  return best;
}

} // namespace

class TestSpeedControl : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void videoAndAudioSpeedFilterStrings();
  void validationRejectsCopyWithSpeed();
  void trimWithIndependentSpeedsProducesExpectedDurations();
  void audioSpeedStretchVsResamplePitchAndDuration();
  void reverseWithSpeedAndTrim();
  void loudnormWithResamplePreservesSpeedAndPitch();
  void burnSubtitlesStaySyncedUnderSpeedAndTrim();
  void previewClipWithReverseAndSpeed();

private:
  FFmpegService m_service;
};

void TestSpeedControl::initTestCase() { m_service.refreshVersion(); }

void TestSpeedControl::videoAndAudioSpeedFilterStrings() {
  // Video speed 2.0 + audio stretch 0.25 (chained atempo=0.5,atempo=0.5)
  QVariantMap opts = baseOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  opts[QStringLiteral("videoSpeed")] = 2.0;
  opts[QStringLiteral("audioSpeed")] = 0.25;
  opts[QStringLiteral("audioSpeedMode")] = QStringLiteral("stretch");
  const QStringList args = m_service.buildTranscodeArgs(opts);
  QCOMPARE(argValue(args, QStringLiteral("-vf")), QStringLiteral("setpts=(PTS-STARTPTS)/2"));
  QCOMPARE(argValue(args, QStringLiteral("-af")), QStringLiteral("atempo=0.5,atempo=0.5"));

  // Audio stretch 4.0 (chained atempo=2.0,atempo=2)
  opts[QStringLiteral("audioSpeed")] = 4.0;
  const QStringList fastArgs = m_service.buildTranscodeArgs(opts);
  QCOMPARE(argValue(fastArgs, QStringLiteral("-af")), QStringLiteral("atempo=2.0,atempo=2"));

  // Audio resample with explicit sourceSampleRate = 44100, speed = 1.5
  opts[QStringLiteral("audioSpeed")] = 1.5;
  opts[QStringLiteral("audioSpeedMode")] = QStringLiteral("resample");
  opts[QStringLiteral("sourceSampleRate")] = 44100;
  const QStringList resampArgs = m_service.buildTranscodeArgs(opts);
  QCOMPARE(argValue(resampArgs, QStringLiteral("-af")), QStringLiteral("asetrate=66150,aresample=44100"));

  // Audio resample with unknown sourceSampleRate (dummy path) falls back safely
  opts.remove(QStringLiteral("sourceSampleRate"));
  const QStringList fallbackArgs = m_service.buildTranscodeArgs(opts);
  QCOMPARE(argValue(fallbackArgs, QStringLiteral("-af")),
           QStringLiteral("aresample=48000,asetrate=72000,aresample=48000"));
}

void TestSpeedControl::validationRejectsCopyWithSpeed() {
  QVariantMap opts = baseOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  opts[QStringLiteral("videoCodec")] = QStringLiteral("copy");
  opts[QStringLiteral("videoSpeed")] = 2.0;
  const QVariantList vItems = m_service.validateCombinationItems(opts);
  QVERIFY(!vItems.isEmpty());
  QCOMPARE(vItems.first().toMap().value(QStringLiteral("code")).toString(), QStringLiteral("videoSpeedCopy"));

  QVariantMap aOpts = baseOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  aOpts[QStringLiteral("audioCodec")] = QStringLiteral("copy");
  aOpts[QStringLiteral("audioSpeed")] = 0.5;
  const QVariantList aItems = m_service.validateCombinationItems(aOpts);
  QVERIFY(!aItems.isEmpty());
  QCOMPARE(aItems.first().toMap().value(QStringLiteral("code")).toString(), QStringLiteral("audioSpeedCopy"));
}

void TestSpeedControl::trimWithIndependentSpeedsProducesExpectedDurations() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("src.mp4"));
  QVERIFY(FFChanTest::generateTestClip(input, 160, 120, 4.0, 24));

  // Trim [0.5, 2.5) = 2.0s source; video 2.0x (~1.0s) and audio 0.5x (~4.0s).
  const QString output = dir.filePath(QStringLiteral("out.mp4"));
  QVariantMap opts = baseOpts(input, output);
  opts[QStringLiteral("startTime")] = 0.5;
  opts[QStringLiteral("endTime")] = 2.5;
  opts[QStringLiteral("videoSpeed")] = 2.0;
  opts[QStringLiteral("audioSpeed")] = 0.5;
  opts[QStringLiteral("audioSpeedMode")] = QStringLiteral("stretch");
  const QStringList args = m_service.buildTranscodeArgs(opts);
  const int inIdx = args.indexOf(QStringLiteral("-i"));
  const int tIdx = args.indexOf(QStringLiteral("-t"));
  QVERIFY(tIdx >= 0 && tIdx < inIdx);

  const auto res = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 60000);
  QVERIFY2(res.ok(), qPrintable(res.stderrText()));
  const StreamDurations d = probeStreamDurations(output);
  QVERIFY2(std::abs(d.video - 1.0) < 0.25, qPrintable(QStringLiteral("expected ~1.0s video, got %1").arg(d.video)));
  QVERIFY2(std::abs(d.audio - 4.0) < 0.35, qPrintable(QStringLiteral("expected ~4.0s audio, got %1").arg(d.audio)));
}

void TestSpeedControl::audioSpeedStretchVsResamplePitchAndDuration() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString srcWav = dir.filePath(QStringLiteral("tone440.wav"));
  const auto gen = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-y"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("sine=frequency=440:sample_rate=44100:duration=2"), srcWav});
  QVERIFY2(gen.ok(), qPrintable(gen.stderrText()));

  // Time-stretch 2.0x: duration halves (~1.0s), pitch stays ~440 Hz (ZCR ~0.11).
  const QString stretchOut = dir.filePath(QStringLiteral("stretch.m4a"));
  QVariantMap stretchOpts = baseOpts(srcWav, stretchOut, QStringLiteral("m4a"));
  stretchOpts[QStringLiteral("audioSpeed")] = 2.0;
  stretchOpts[QStringLiteral("audioSpeedMode")] = QStringLiteral("stretch");
  const auto stretchRes =
      FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service.buildTranscodeArgs(stretchOpts), 60000);
  QVERIFY2(stretchRes.ok(), qPrintable(stretchRes.stderrText()));
  const double stretchDur = probeStreamDurations(stretchOut).audio;
  const double stretchZcr = zeroCrossingRate(stretchOut);
  QVERIFY2(std::abs(stretchDur - 1.0) < 0.2, qPrintable(QStringLiteral("stretch dur=%1").arg(stretchDur)));
  QVERIFY2(stretchZcr >= 0.09 && stretchZcr <= 0.13, qPrintable(QStringLiteral("stretch zcr=%1").arg(stretchZcr)));

  // Resample 2.0x: duration halves (~1.0s), pitch doubles to ~880 Hz (ZCR ~0.22).
  const QString resampleOut = dir.filePath(QStringLiteral("resample.m4a"));
  QVariantMap resampleOpts = baseOpts(srcWav, resampleOut, QStringLiteral("m4a"));
  resampleOpts[QStringLiteral("audioSpeed")] = 2.0;
  resampleOpts[QStringLiteral("audioSpeedMode")] = QStringLiteral("resample");
  const auto resampleRes =
      FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service.buildTranscodeArgs(resampleOpts), 60000);
  QVERIFY2(resampleRes.ok(), qPrintable(resampleRes.stderrText()));
  const double resampleDur = probeStreamDurations(resampleOut).audio;
  const double resampleZcr = zeroCrossingRate(resampleOut);
  QVERIFY2(std::abs(resampleDur - 1.0) < 0.2, qPrintable(QStringLiteral("resample dur=%1").arg(resampleDur)));
  QVERIFY2(resampleZcr >= 0.19 && resampleZcr <= 0.25, qPrintable(QStringLiteral("resample zcr=%1").arg(resampleZcr)));
}

void TestSpeedControl::reverseWithSpeedAndTrim() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("src.mp4"));
  QVERIFY(FFChanTest::generateTestClip(input, 160, 120, 4.0, 24));

  const QString output = dir.filePath(QStringLiteral("rev_speed.mp4"));
  QVariantMap opts = baseOpts(input, output);
  opts[QStringLiteral("startTime")] = 0.5;
  opts[QStringLiteral("endTime")] = 2.5;
  opts[QStringLiteral("reverseVideo")] = true;
  opts[QStringLiteral("reverseAudio")] = true;
  opts[QStringLiteral("videoSpeed")] = 2.0;
  opts[QStringLiteral("audioSpeed")] = 2.0;
  opts[QStringLiteral("audioSpeedMode")] = QStringLiteral("stretch");
  const auto res = FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service.buildTranscodeArgs(opts), 60000);
  QVERIFY2(res.ok(), qPrintable(res.stderrText()));
  const StreamDurations d = probeStreamDurations(output);
  QVERIFY2(std::abs(d.video - 1.0) < 0.25, qPrintable(QStringLiteral("rev video dur=%1").arg(d.video)));
  QVERIFY2(std::abs(d.audio - 1.0) < 0.30, qPrintable(QStringLiteral("rev audio dur=%1").arg(d.audio)));
}

void TestSpeedControl::loudnormWithResamplePreservesSpeedAndPitch() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString srcWav = dir.filePath(QStringLiteral("tone.wav"));
  const auto gen = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-y"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("sine=frequency=440:sample_rate=44100:duration=2"), srcWav});
  QVERIFY2(gen.ok(), qPrintable(gen.stderrText()));

  const QString out = dir.filePath(QStringLiteral("loudnorm_resample.m4a"));
  QVariantMap opts = baseOpts(srcWav, out, QStringLiteral("m4a"));
  opts[QStringLiteral("audioSpeed")] = 2.0;
  opts[QStringLiteral("audioSpeedMode")] = QStringLiteral("resample");
  opts[QStringLiteral("loudnormEnabled")] = true;
  opts[QStringLiteral("loudnormI")] = -14.0;
  const QStringList args = m_service.buildTranscodeArgs(opts);
  const QString af = argValue(args, QStringLiteral("-af"));
  QVERIFY(af.indexOf(QStringLiteral("asetrate=")) < af.indexOf(QStringLiteral("loudnorm=")));

  const auto res = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 60000);
  QVERIFY2(res.ok(), qPrintable(res.stderrText()));
  const double dur = probeStreamDurations(out).audio;
  const double zcr = zeroCrossingRate(out);
  QVERIFY2(std::abs(dur - 1.0) < 0.25, qPrintable(QStringLiteral("loudnorm+resample dur=%1").arg(dur)));
  QVERIFY2(zcr >= 0.19 && zcr <= 0.25, qPrintable(QStringLiteral("loudnorm+resample zcr=%1").arg(zcr)));
}

void TestSpeedControl::burnSubtitlesStaySyncedUnderSpeedAndTrim() {
  if (!m_service.subtitleBurnAvailable())
    QSKIP("FFmpeg build has no libass subtitles filter");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("black.mp4"));
  const auto gen = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-y"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("color=c=black:s=320x240:r=24:duration=4"), QStringLiteral("-c:v"), QStringLiteral("libx264"),
       QStringLiteral("-preset"), QStringLiteral("ultrafast"), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
       input});
  QVERIFY2(gen.ok(), qPrintable(gen.stderrText()));

  const QString srt = dir.filePath(QStringLiteral("cue.srt"));
  QFile f(srt);
  QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
  // Source cue at [2.0, 3.0) -> with trim [1.0, 3.5) and 2.0x speed, cue sits at output [0.5, 1.0).
  f.write("1\n00:00:02,000 --> 00:00:03,000\nSYNC_TEXT\n");
  f.close();

  const QString output = dir.filePath(QStringLiteral("burned.mp4"));
  QVariantMap opts = baseOpts(input, output);
  opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
  opts[QStringLiteral("startTime")] = 1.0;
  opts[QStringLiteral("endTime")] = 3.5;
  opts[QStringLiteral("videoSpeed")] = 2.0;
  opts[QStringLiteral("subtitlePath")] = srt;
  opts[QStringLiteral("subtitleMode")] = QStringLiteral("burn");
  opts[QStringLiteral("subtitleFont")] = QStringLiteral("DejaVu Sans");
  opts[QStringLiteral("subtitleFontSize")] = 40;
  const QStringList args = m_service.buildTranscodeArgs(opts);
  const QString vf = argValue(args, QStringLiteral("-vf"));
  QVERIFY(vf.indexOf(QStringLiteral("subtitles=")) < vf.indexOf(QStringLiteral("setpts=(PTS-STARTPTS)/2")));

  const auto res = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 60000);
  QVERIFY2(res.ok(), qPrintable(res.stderrText()));
  QVERIFY2(maxLumaAt(output, 0.2) < 30, "subtitle should not appear before shifted cue start");
  QVERIFY2(maxLumaAt(output, 0.75) > 100, "subtitle should appear at compressed cue window ~0.75s");
}

void TestSpeedControl::previewClipWithReverseAndSpeed() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("src.mp4"));
  QVERIFY(FFChanTest::generateTestClip(input, 160, 120, 4.0, 24));

  QSignalSpy readySpy(&m_service, &FFmpegService::previewReady);
  QVariantMap opts;
  opts[QStringLiteral("inputPath")] = input;
  opts[QStringLiteral("hasVideo")] = true;
  opts[QStringLiteral("hasAudio")] = true;
  opts[QStringLiteral("previewStartSec")] = 0.0;
  opts[QStringLiteral("previewDurationSec")] = 2.0;
  opts[QStringLiteral("reverseVideo")] = true;
  opts[QStringLiteral("reverseAudio")] = true;
  opts[QStringLiteral("videoSpeed")] = 2.0;
  opts[QStringLiteral("audioSpeed")] = 2.0;
  opts[QStringLiteral("audioSpeedMode")] = QStringLiteral("stretch");
  m_service.renderPreviewClip(opts);
  QVERIFY(readySpy.wait(30000));
  const QList<QVariant> sig = readySpy.takeFirst();
  QVERIFY2(sig.at(1).toBool(), qPrintable(sig.at(2).toString()));
  const QString previewPath = sig.at(0).toString();
  QVERIFY(QFileInfo::exists(previewPath));
  const StreamDurations d = probeStreamDurations(previewPath);
  QVERIFY2(std::abs(d.video - 1.0) < 0.3, qPrintable(QStringLiteral("preview video dur=%1").arg(d.video)));
  QVERIFY2(std::abs(d.audio - 1.0) < 0.3, qPrintable(QStringLiteral("preview audio dur=%1").arg(d.audio)));
  m_service.cleanupTempFiles();
}

QTEST_MAIN(TestSpeedControl)
#include "tst_speed_control.moc"
