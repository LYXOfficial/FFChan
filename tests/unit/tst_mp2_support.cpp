// MP2 (MPEG Audio Layer II) support tests.
//
// MP2 is still common in broadcast/TS/MPEG-PS and is a natural destination for
// the classic/retro workflow.  These tests cover both directions:
//   * `.mp2` files are recognized as media and probed;
//   * MP2 is offered as an output container and as an audio codec in the
//     containers whose muxers actually accept it;
//   * the generated commands really encode/decode, and the encoder's hard
//     32..384 kbps limit is enforced instead of failing at open time.
#include "support/ffchan_test.h"

#include "app/Settings.h"
#include "services/FFmpegService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace FFChan;

namespace {

QStringList optionIds(const QVariantList &options) {
  QStringList ids;
  for (const QVariant &option : options) ids << option.toMap().value(QStringLiteral("id")).toString();
  return ids;
}

QString argValue(const QStringList &args, const QString &key) {
  const int i = args.indexOf(key);
  return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
}

QString shellJoin(const QStringList &args) {
  QStringList out;
  for (const QString &arg : args) {
    if (arg.contains(QLatin1Char(' '))) {
      out << QLatin1Char('"') + arg + QLatin1Char('"');
    } else {
      out << arg;
    }
  }
  return out.join(QLatin1Char(' '));
}

QString oneLine(const QString &text, int maxLength = 500) {
  QString s = text;
  s.replace(QLatin1Char('\n'), QLatin1Char(' '));
  s = s.simplified();
  if (s.size() > maxLength) s = s.left(maxLength) + QStringLiteral(" ...");
  return s;
}

QString stderrSummary(const FFChanTest::ProcessResult &result) {
  const QStringList lines = result.stderrText().split('\n', Qt::SkipEmptyParts);
  QStringList picked;
  for (const QString &raw : lines) {
    const QString line = raw.trimmed();
    if (line.contains(QStringLiteral("rror")) || line.contains(QStringLiteral("Invalid")) ||
        line.contains(QStringLiteral("not allowed")) ||
        line.contains(QStringLiteral("not supported")) ||
        line.contains(QStringLiteral("ailed")) ||
        line.contains(QStringLiteral("Nothing was written"))) {
      picked << line;
      if (picked.size() >= 2) break;
    }
  }
  if (picked.isEmpty()) return lines.isEmpty() ? QStringLiteral("<no stderr>") : lines.last().trimmed();
  return picked.join(QStringLiteral(" | "));
}

struct ProbeData {
  bool parsed = false;
  QJsonObject format;
  QJsonObject video;
  QJsonObject audio;
};

ProbeData probeFile(const QString &file) {
  ProbeData data;
  const QByteArray json = FFChanTest::probeJson(file);
  if (json.isEmpty()) return data;
  const QJsonObject root = QJsonDocument::fromJson(json).object();
  if (root.isEmpty()) return data;
  data.format = root.value(QStringLiteral("format")).toObject();
  for (const QJsonValue &value : root.value(QStringLiteral("streams")).toArray()) {
    const QJsonObject stream = value.toObject();
    const QString type = stream.value(QStringLiteral("codec_type")).toString();
    if (type == QStringLiteral("video") && data.video.isEmpty()) data.video = stream;
    else if (type == QStringLiteral("audio") && data.audio.isEmpty()) data.audio = stream;
  }
  data.parsed = !data.format.isEmpty();
  return data;
}

bool decodesCleanly(const QString &file) {
  return FFChanTest::runProcess(
             FFChanTest::ffmpegBin(),
             {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
              QStringLiteral("-i"), file, QStringLiteral("-f"), QStringLiteral("null"),
              QStringLiteral("-")})
      .ok();
}

struct RunResult {
  QString output;
  QStringList args;
  FFChanTest::ProcessResult process;
};

QString failureText(const RunResult &result) {
  return QStringLiteral("exit=%1 | %2 | cmd: %3")
      .arg(result.process.exitCode)
      .arg(stderrSummary(result.process))
      .arg(oneLine(shellJoin(result.args), 700));
}

}  // namespace

class TestMp2Support : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  void listsAndContainers();
  void realEncodesAcrossContainers();
  void bitrateAndSampleRateFallback();
  void inputMp2IsRecognized();
  void streamCopyClaims();

private:
  QVariantMap baseOpts(const QString &container, const QString &video, const QString &audio);
  RunResult runCase(const QVariantMap &opts);
  QString nextOutput(const QString &container, const QString &tag);

  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<QTemporaryDir> m_outDir;
  std::unique_ptr<FFmpegService> m_service;
  int m_caseIndex = 0;
};

void TestMp2Support::initTestCase() {
  QVERIFY2(QFileInfo::exists(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           qPrintable(QStringLiteral("Missing fixtures at %1").arg(FFChanTest::fixturesDir())));
  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  m_outDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_outDir->isValid());

  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("Mp2SupportTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
  FFChan::setSetting(QStringLiteral("ffmpeg-path"), FFChanTest::ffmpegBin());

  m_service = std::make_unique<FFmpegService>();
  m_service->refreshVersion();
  QVERIFY2(!m_service->ffmpegVersion().isEmpty(), "ffmpeg version probe failed");
}

void TestMp2Support::cleanupTestCase() {
  m_service.reset();
  m_outDir.reset();
  m_settingsDir.reset();
}

QVariantMap TestMp2Support::baseOpts(const QString &container, const QString &video,
                                     const QString &audio) {
  QVariantMap opts;
  opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  opts["outputPath"] =
      m_outDir->filePath(QStringLiteral("mp2_%1.%2").arg(++m_caseIndex).arg(container));
  opts["container"] = container;
  opts["videoCodec"] = video;
  opts["audioCodec"] = audio;
  opts["startTime"] = 0.0;
  opts["endTime"] = 0.6;
  opts["audioBitrateKbps"] = 192;
  return opts;
}

QString TestMp2Support::nextOutput(const QString &container, const QString &tag) {
  return m_outDir->filePath(
      QStringLiteral("mp2_%1_%2.%3").arg(++m_caseIndex).arg(tag, container));
}

RunResult TestMp2Support::runCase(const QVariantMap &opts) {
  RunResult result;
  result.output = opts.value(QStringLiteral("outputPath")).toString();
  result.args = m_service->buildTranscodeArgs(opts);
  result.process = FFChanTest::runProcess(FFChanTest::ffmpegBin(), result.args, 120000);
  return result;
}

void TestMp2Support::listsAndContainers() {
  const QStringList containers = m_service->availableContainers();
  QVERIFY2(containers.contains(QStringLiteral("mp2")),
           "MP2 must be offered as an output container");
  // MP2 is the least common audio container: keep it after the mainstream and
  // lossless/niche list (the APV container may be appended after it).
  QVERIFY2(containers.indexOf(QStringLiteral("mp2")) >
               containers.indexOf(QStringLiteral("au")),
           "MP2 must be ordered after the common audio containers");
  // Even more niche raw containers (Speex/DTS) may follow MP2, but it must
  // stay below every mainstream audio container.
  QVERIFY(containers.indexOf(QStringLiteral("mp2")) <
          containers.indexOf(QStringLiteral("spx")));
  QVERIFY(m_service->isAudioOnlyContainer(QStringLiteral("mp2")));
  QCOMPARE(optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mp2"))),
           QStringList{QStringLiteral("none")});

  const QStringList mp2Audio = optionIds(m_service->compatibleAudioCodecs(QStringLiteral("mp2")));
  QVERIFY(mp2Audio.contains(QStringLiteral("mp2")));
  QVERIFY(mp2Audio.contains(QStringLiteral("copy")));

  // Only containers whose muxer really accepts MPEG Layer II.
  for (const QString &container :
       {QStringLiteral("avi"), QStringLiteral("mov"), QStringLiteral("wav"),
        QStringLiteral("ts"), QStringLiteral("mpg"), QStringLiteral("vob"),
        QStringLiteral("mkv"), QStringLiteral("mka"), QStringLiteral("nut")}) {
    QVERIFY2(optionIds(m_service->compatibleAudioCodecs(container))
                 .contains(QStringLiteral("mp2")),
             qPrintable(container));
  }
  // MP2 is a legacy codec, so it sits after the mainstream options in each
  // container list (but ahead of the generic copy/none entries).
  const QStringList wavIds = optionIds(m_service->compatibleAudioCodecs(QStringLiteral("wav")));
  QCOMPARE(wavIds.last(), QStringLiteral("mp2"));
  for (const QString &container : {QStringLiteral("mov"), QStringLiteral("mkv"),
                                   QStringLiteral("avi"), QStringLiteral("ts")}) {
    const QStringList ids = optionIds(m_service->compatibleAudioCodecs(container));
    const int mp2 = ids.indexOf(QStringLiteral("mp2"));
    const int copy = ids.indexOf(QStringLiteral("copy"));
    QVERIFY2(mp2 > 0, qPrintable(container));
    if (copy >= 0) {
      QVERIFY2(mp2 == copy - 1,
               qPrintable(QStringLiteral("%1: mp2 must be the last codec before copy")
                              .arg(container)));
    }
  }
  // WMV/ASF video: mainstream H.264/MPEG-4 come before legacy MS-MPEG-4.
  const QStringList wmvVideo =
      optionIds(m_service->compatibleVideoCodecs(QStringLiteral("wmv")));
  QVERIFY(wmvVideo.indexOf(QStringLiteral("libx264")) <
          wmvVideo.indexOf(QStringLiteral("msmpeg4")));
  for (const QString &container :
       {QStringLiteral("mp4"), QStringLiteral("webm"), QStringLiteral("flv"),
        QStringLiteral("wmv"), QStringLiteral("3gp")}) {
    QVERIFY2(!optionIds(m_service->compatibleAudioCodecs(container))
                  .contains(QStringLiteral("mp2")),
             qPrintable(container));
  }

  QVERIFY(m_service->canStreamCopy(QStringLiteral("mp2"), QStringLiteral("mp2"), false));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("avi"), QStringLiteral("mp2"), false));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("mov"), QStringLiteral("mp2"), false));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("wav"), QStringLiteral("mp2"), false));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("ts"), QStringLiteral("mp2"), false));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("mpg"), QStringLiteral("mp2"), false));
  QVERIFY(!m_service->canStreamCopy(QStringLiteral("mp4"), QStringLiteral("mp2"), false));
  QVERIFY(!m_service->canStreamCopy(QStringLiteral("webm"), QStringLiteral("mp2"), false));
  QVERIFY(!m_service->canStreamCopy(QStringLiteral("flv"), QStringLiteral("mp2"), false));
  QVERIFY(!m_service->canStreamCopy(QStringLiteral("mp2"), QStringLiteral("mp3"), false));
}

void TestMp2Support::realEncodesAcrossContainers() {
  struct Case {
    QString container;
    QString video;
    QString audio;
    bool expectVideo;
  };
  const QList<Case> cases{
      {QStringLiteral("mp2"), QStringLiteral("none"), QStringLiteral("mp2"), false},
      {QStringLiteral("wav"), QStringLiteral("none"), QStringLiteral("mp2"), false},
      {QStringLiteral("avi"), QStringLiteral("mpeg4"), QStringLiteral("mp2"), true},
      {QStringLiteral("mkv"), QStringLiteral("libx264"), QStringLiteral("mp2"), true},
      {QStringLiteral("mov"), QStringLiteral("libx264"), QStringLiteral("mp2"), true},
      {QStringLiteral("ts"), QStringLiteral("libx264"), QStringLiteral("mp2"), true},
      {QStringLiteral("mpg"), QStringLiteral("mpeg2video"), QStringLiteral("mp2"), true},
  };

  QStringList failures;
  for (const Case &c : cases) {
    QVariantMap opts = baseOpts(c.container, c.video, c.audio);
    opts["endTime"] = 0.6;
    opts["outputPath"] = nextOutput(c.container, c.video + QStringLiteral("_mp2"));
    const RunResult result = runCase(opts);
    const QString label = QStringLiteral("%1/%2+mp2").arg(c.container, c.video);
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: %2").arg(label, failureText(result));
      QFile::remove(result.output);
      continue;
    }
    const ProbeData info = probeFile(result.output);
    if (!info.parsed || info.audio.isEmpty()) {
      failures << QStringLiteral("%1: missing audio stream").arg(label);
    } else {
      if (info.audio.value(QStringLiteral("codec_name")).toString() != QStringLiteral("mp2")) {
        failures << QStringLiteral("%1: audio codec_name=%2 expected mp2")
                        .arg(label, info.audio.value(QStringLiteral("codec_name")).toString());
      }
      if (c.expectVideo && info.video.isEmpty()) {
        failures << QStringLiteral("%1: missing video stream").arg(label);
      }
      if (!c.expectVideo && !info.video.isEmpty()) {
        failures << QStringLiteral("%1: unexpected video stream").arg(label);
      }
      if (!decodesCleanly(result.output)) {
        failures << QStringLiteral("%1: decode errors").arg(label);
      }
    }
    QFile::remove(result.output);
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("MP2 real encodes failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

void TestMp2Support::bitrateAndSampleRateFallback() {
  const QVariantMap cap = m_service->audioCodecCapabilities(QStringLiteral("mp2"));
  QCOMPARE(cap.value(QStringLiteral("supportsBitrate")).toBool(), true);
  QCOMPARE(cap.value(QStringLiteral("maxBitrate")).toInt(), 384);

  // A custom 1536 kbps value must be clamped to MP2's 384 kbps ceiling.
  QVariantMap high = baseOpts(QStringLiteral("mp2"), QStringLiteral("none"), QStringLiteral("mp2"));
  high["audioBitrateKbps"] = 1536;
  high["endTime"] = 0.4;
  const RunResult highResult = runCase(high);
  QCOMPARE(argValue(highResult.args, QStringLiteral("-b:a")), QStringLiteral("384k"));
  QVERIFY2(highResult.process.ok(), qPrintable(failureText(highResult)));
  {
    const ProbeData info = probeFile(highResult.output);
    const qlonglong br = info.audio.value(QStringLiteral("bit_rate")).toString().toLongLong();
    QVERIFY2(br <= 384000, qPrintable(QStringLiteral("actual bitrate %1").arg(br)));
    QVERIFY(decodesCleanly(highResult.output));
  }
  QFile::remove(highResult.output);

  // A 96 kHz / 5.1 source must still produce a playable MP2 stream (the
  // encoder resamples to 48 kHz and downmixes to stereo).
  QVariantMap wide = baseOpts(QStringLiteral("mp2"), QStringLiteral("none"), QStringLiteral("mp2"));
  wide["sampleRate"] = 96000;
  wide["channels"] = 6;
  wide["endTime"] = 0.4;
  const RunResult wideResult = runCase(wide);
  QVERIFY2(wideResult.process.ok(), qPrintable(failureText(wideResult)));
  {
    const ProbeData info = probeFile(wideResult.output);
    QCOMPARE(info.audio.value(QStringLiteral("sample_rate")).toString(),
             QStringLiteral("48000"));
    QCOMPARE(info.audio.value(QStringLiteral("channels")).toInt(), 2);
    QVERIFY(decodesCleanly(wideResult.output));
  }
  QFile::remove(wideResult.output);

  // 64 kbps is a legal MP2 rate and must survive untouched.
  QVariantMap low = baseOpts(QStringLiteral("mp2"), QStringLiteral("none"), QStringLiteral("mp2"));
  low["audioBitrateKbps"] = 64;
  low["endTime"] = 0.4;
  const RunResult lowResult = runCase(low);
  QCOMPARE(argValue(lowResult.args, QStringLiteral("-b:a")), QStringLiteral("64k"));
  QVERIFY2(lowResult.process.ok(), qPrintable(failureText(lowResult)));
  QFile::remove(lowResult.output);
}

void TestMp2Support::inputMp2IsRecognized() {
  QVariantMap opts = baseOpts(QStringLiteral("mp2"), QStringLiteral("none"), QStringLiteral("mp2"));
  opts["endTime"] = 1.0;
  opts["outputPath"] = m_outDir->filePath(QStringLiteral("input_probe.mp2"));
  const RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));

  QVERIFY2(m_service->isMediaFile(result.output),
           "a real .mp2 file must be accepted by isMediaFile()");
  const QVariantMap info = m_service->probeMedia(result.output);
  QCOMPARE(info.value(QStringLiteral("valid")).toBool(), true);
  QCOMPARE(info.value(QStringLiteral("hasAudio")).toBool(), true);
  QCOMPARE(info.value(QStringLiteral("hasVideo")).toBool(), false);
  QCOMPARE(info.value(QStringLiteral("audioCodec")).toString(), QStringLiteral("mp2"));
  QVERIFY(info.value(QStringLiteral("duration")).toDouble() > 0.5);
  QVERIFY2(!m_service->needsCompatProxy(result.output, info),
           "a plain MP2 audio file does not need a preview proxy");
  QFile::remove(result.output);
}

void TestMp2Support::streamCopyClaims() {
  struct Case {
    QString container;
    QString video;
    QString audio;
    bool copyVideo;
  };
  const QList<Case> cases{
      {QStringLiteral("mp2"), QStringLiteral("none"), QStringLiteral("mp2"), false},
      {QStringLiteral("avi"), QStringLiteral("mpeg4"), QStringLiteral("mp2"), true},
      {QStringLiteral("mkv"), QStringLiteral("libx264"), QStringLiteral("mp2"), true},
      {QStringLiteral("mov"), QStringLiteral("libx264"), QStringLiteral("mp2"), true},
      {QStringLiteral("ts"), QStringLiteral("libx264"), QStringLiteral("mp2"), true},
      {QStringLiteral("wav"), QStringLiteral("none"), QStringLiteral("mp2"), false},
  };
  QStringList failures;
  for (const Case &c : cases) {
    QVariantMap encodeOpts = baseOpts(c.container, c.video, c.audio);
    encodeOpts["outputPath"] = nextOutput(c.container, QStringLiteral("copy_src"));
    const RunResult encoded = runCase(encodeOpts);
    if (!encoded.process.ok()) {
      failures << QStringLiteral("%1: could not create MP2 source: %2")
                      .arg(c.container, failureText(encoded));
      QFile::remove(encoded.output);
      continue;
    }

    QVariantMap copyOpts;
    copyOpts["inputPath"] = encoded.output;
    copyOpts["outputPath"] = nextOutput(c.container, QStringLiteral("copied"));
    copyOpts["container"] = c.container;
    copyOpts["videoCodec"] = c.copyVideo ? QStringLiteral("copy") : QStringLiteral("none");
    copyOpts["audioCodec"] = QStringLiteral("copy");
    copyOpts["startTime"] = 0.0;
    copyOpts["endTime"] = 0.0;
    const QStringList args = m_service->buildTranscodeArgs(copyOpts);
    const auto copyResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
    if (!m_service->canStreamCopy(c.container, QStringLiteral("mp2"), false)) {
      failures << QStringLiteral("%1: canStreamCopy(mp2) returned false").arg(c.container);
    } else if (!copyResult.ok()) {
      failures << QStringLiteral("%1: real MP2 copy failed: %2")
                      .arg(c.container, stderrSummary(copyResult));
    }
    QFile::remove(encoded.output);
    QFile::remove(copyOpts.value(QStringLiteral("outputPath")).toString());
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("MP2 stream-copy claims failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

QTEST_MAIN(TestMp2Support)
#include "tst_mp2_support.moc"
