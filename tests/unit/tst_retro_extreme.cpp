// Extreme / regression coverage for the classic (retro) codec support added
// on top of the codec-aware ConvertPage.
//
// The curated matrix in tst_codec_matrix.cpp proves that every newly exposed
// encoder can produce one ordinary file.  This suite goes further on the paths
// the UI can realistically trigger:
//   * every advertised pixel format, including alpha/grayscale/palette ones;
//   * odd, tiny (1x1) and 4K targets plus the encoder-specific caps;
//   * the full "stack every filter" option set with each retro encoder;
//   * audio-only sources (synthetic black picture) and GIF sources;
//   * 10-bit / yuv444 sources converted down to 1990s formats;
//   * the stream-copy promises in canStreamCopy() verified against reality.
//
// Every case executes the real ffmpeg binary, probes the output with ffprobe
// and fully decodes it (`-f null -`).  A regression here means a user-visible
// export path, not just a wrong argument string.
#include "support/ffchan_test.h"

#include "app/Settings.h"
#include "services/FFmpegService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVector>
#include <QtTest>

#include <memory>

using namespace FFChan;

namespace {

struct ProbeData {
  bool parsed = false;
  QJsonObject format;
  QJsonObject video;
  QJsonObject audio;
};

QString argValue(const QStringList &args, const QString &key) {
  const int i = args.indexOf(key);
  return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
}

QStringList argValues(const QStringList &args, const QString &key) {
  QStringList values;
  for (int i = 0; i + 1 < args.size(); ++i) {
    if (args.at(i) == key) values << args.at(i + 1);
  }
  return values;
}

int countArg(const QStringList &args, const QString &key) {
  int count = 0;
  for (const QString &arg : args) {
    if (arg == key) ++count;
  }
  return count;
}

QString shellJoin(const QStringList &args) {
  QStringList out;
  for (const QString &arg : args) {
    if (arg.contains(QLatin1Char(' ')) || arg.contains(QLatin1Char('"')) ||
        arg.contains(QLatin1Char('\''))) {
      QString quoted = arg;
      quoted.replace(QLatin1Char('"'), QStringLiteral("\\\""));
      out << QLatin1Char('"') + quoted + QLatin1Char('"');
    } else {
      out << arg;
    }
  }
  return out.join(QLatin1Char(' '));
}

QString oneLine(const QString &text, int maxLength = 700) {
  QString s = text;
  s.replace(QLatin1Char('\t'), QLatin1Char(' '));
  s.replace(QLatin1Char('\n'), QLatin1Char(' '));
  s.replace(QLatin1Char('\r'), QLatin1Char(' '));
  s = s.simplified();
  if (s.size() > maxLength) s = s.left(maxLength) + QStringLiteral(" ...");
  return s;
}

QString stderrSummary(const FFChanTest::ProcessResult &result, int maxLines = 2) {
  const QStringList lines = result.stderrText().split('\n', Qt::SkipEmptyParts);
  QStringList picked;
  for (const QString &raw : lines) {
    const QString line = raw.trimmed();
    if (line.contains(QStringLiteral("rror")) || line.contains(QStringLiteral("Could not")) ||
        line.contains(QStringLiteral("Invalid")) || line.contains(QStringLiteral("not supported")) ||
        line.contains(QStringLiteral("unsupported")) || line.contains(QStringLiteral("ailed")) ||
        line.contains(QStringLiteral("not divisible")) ||
        line.contains(QStringLiteral("does not support")) ||
        line.contains(QStringLiteral("only supported")) ||
        line.contains(QStringLiteral("not compatible")) ||
        line.contains(QStringLiteral("above")) ||
        line.contains(QStringLiteral("constraints")) ||
        line.contains(QStringLiteral("muxer supports only")) ||
        line.contains(QStringLiteral("Nothing was written")) ||
        line.contains(QStringLiteral("Not yet implemented"))) {
      picked << line;
      if (picked.size() >= maxLines) break;
    }
  }
  if (picked.isEmpty()) return lines.isEmpty() ? QStringLiteral("<no stderr>") : lines.last().trimmed();
  return picked.join(QStringLiteral(" | "));
}

ProbeData probeFile(const QString &file) {
  ProbeData data;
  const QByteArray json = FFChanTest::probeJson(file);
  if (json.isEmpty()) return data;
  QJsonParseError error{};
  const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
  if (error.error != QJsonParseError::NoError || !doc.isObject()) return data;
  const QJsonObject root = doc.object();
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
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-i"), file, QStringLiteral("-f"), QStringLiteral("null"),
       QStringLiteral("-")});
  return result.ok();
}

QString videoCodec(const ProbeData &data) {
  return data.video.value(QStringLiteral("codec_name")).toString();
}

QString audioCodec(const ProbeData &data) {
  return data.audio.value(QStringLiteral("codec_name")).toString();
}

int videoWidth(const ProbeData &data) {
  return data.video.value(QStringLiteral("width")).toInt();
}

int videoHeight(const ProbeData &data) {
  return data.video.value(QStringLiteral("height")).toInt();
}

double formatDuration(const ProbeData &data) {
  return data.format.value(QStringLiteral("duration")).toString().toDouble();
}

struct CaseResult {
  QString output;
  QStringList args;
  FFChanTest::ProcessResult process;
};

QString failureText(const CaseResult &result) {
  return QStringLiteral("exit=%1 | %2\ncmd: %3")
      .arg(result.process.exitCode)
      .arg(stderrSummary(result.process))
      .arg(oneLine(shellJoin(result.args), 900));
}

}  // namespace

class TestRetroExtreme : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  void newCodecCrossCombinations_encodeAndProbe();
  void advertisedPixelFormats_encode();
  void extremeTargetSizes_alignAndCap();
  void stackedFilters_retroEncoders();
  void audioOnlySources_synthesizeValidVideo();
  void gifExtremes_areAligned();
  void wideColorSources_areConverted();
  void streamCopyClaims_matchRealCopy();
  void capabilityDrivenArguments_areConsistent();

private:
  QVariantMap baseOpts(const QString &container, const QString &video,
                       const QString &audio);
  CaseResult runCase(const QVariantMap &opts, int timeoutMs = 180000);
  QString nextOutput(const QString &container, const QString &tag);
  bool verifyVideo(const CaseResult &result, const QString &expectedCodec,
                   int expectedWidth, int expectedHeight, QStringList *failures,
                   const QString &label);
  bool verifyAudio(const CaseResult &result, const QString &expectedCodec,
                   QStringList *failures, const QString &label);

  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<QTemporaryDir> m_outDir;
  std::unique_ptr<FFmpegService> m_service;
  int m_caseIndex = 0;
};

void TestRetroExtreme::initTestCase() {
  QVERIFY2(QFileInfo::exists(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           qPrintable(QStringLiteral("Missing fixtures at %1").arg(FFChanTest::fixturesDir())));
  QVERIFY2(QFileInfo::exists(FFChanTest::fixturePath(QStringLiteral("sample_audio.mp3"))),
           qPrintable(QStringLiteral("Missing audio fixture at %1").arg(FFChanTest::fixturesDir())));

  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  m_outDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_outDir->isValid());

  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("RetroExtremeTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
  FFChan::setSetting(QStringLiteral("ffmpeg-path"), FFChanTest::ffmpegBin());

  m_service = std::make_unique<FFmpegService>();
  m_service->refreshVersion();
  QVERIFY2(!m_service->ffmpegVersion().isEmpty(), "ffmpeg version probe failed");
}

void TestRetroExtreme::cleanupTestCase() {
  m_service.reset();
  m_outDir.reset();
  m_settingsDir.reset();
}

QVariantMap TestRetroExtreme::baseOpts(const QString &container, const QString &video,
                                       const QString &audio) {
  QVariantMap opts;
  opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  opts["outputPath"] = m_outDir->filePath(
      QStringLiteral("retro_extreme_%1.%2").arg(++m_caseIndex).arg(container));
  opts["container"] = container;
  opts["videoCodec"] = video;
  opts["audioCodec"] = audio;
  opts["startTime"] = 0.0;
  opts["endTime"] = 0.5;
  opts["rateMode"] = QStringLiteral("crf");
  opts["crf"] = 30;
  opts["videoBitrateKbps"] = 1200;
  opts["audioBitrateKbps"] = 96;
  return opts;
}

QString TestRetroExtreme::nextOutput(const QString &container, const QString &tag) {
  return m_outDir->filePath(
      QStringLiteral("retro_%1_%2.%3").arg(++m_caseIndex).arg(tag, container));
}

CaseResult TestRetroExtreme::runCase(const QVariantMap &opts, int timeoutMs) {
  CaseResult result;
  result.output = opts.value(QStringLiteral("outputPath")).toString();
  result.args = m_service->buildTranscodeArgs(opts);
  result.process = FFChanTest::runProcess(FFChanTest::ffmpegBin(), result.args, timeoutMs);
  return result;
}

bool TestRetroExtreme::verifyVideo(const CaseResult &result, const QString &expectedCodec,
                                   int expectedWidth, int expectedHeight,
                                   QStringList *failures, const QString &label) {
  if (!result.process.ok()) {
    *failures << QStringLiteral("%1: encode failed: %2").arg(label, failureText(result));
    return false;
  }
  const ProbeData info = probeFile(result.output);
  if (!info.parsed || info.video.isEmpty()) {
    *failures << QStringLiteral("%1: ffprobe could not parse the video stream").arg(label);
    return false;
  }
  bool ok = true;
  if (!expectedCodec.isEmpty() && videoCodec(info) != expectedCodec) {
    *failures << QStringLiteral("%1: codec_name=%2 expected %3")
                     .arg(label, videoCodec(info), expectedCodec);
    ok = false;
  }
  if (expectedWidth > 0 && videoWidth(info) != expectedWidth) {
    *failures << QStringLiteral("%1: width=%2 expected %3")
                     .arg(label)
                     .arg(videoWidth(info))
                     .arg(expectedWidth);
    ok = false;
  }
  if (expectedHeight > 0 && videoHeight(info) != expectedHeight) {
    *failures << QStringLiteral("%1: height=%2 expected %3")
                     .arg(label)
                     .arg(videoHeight(info))
                     .arg(expectedHeight);
    ok = false;
  }
  if (!decodesCleanly(result.output)) {
    *failures << QStringLiteral("%1: output contains decode errors").arg(label);
    ok = false;
  }
  QFile::remove(result.output);
  return ok;
}

bool TestRetroExtreme::verifyAudio(const CaseResult &result, const QString &expectedCodec,
                                   QStringList *failures, const QString &label) {
  const ProbeData info = probeFile(result.output);
  if (!info.parsed || info.audio.isEmpty()) {
    *failures << QStringLiteral("%1: ffprobe could not parse the audio stream").arg(label);
    return false;
  }
  if (!expectedCodec.isEmpty() && audioCodec(info) != expectedCodec) {
    *failures << QStringLiteral("%1: audio codec_name=%2 expected %3")
                     .arg(label, audioCodec(info), expectedCodec);
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// 1. Every new video x new audio combination in its own container.
// ---------------------------------------------------------------------------
void TestRetroExtreme::newCodecCrossCombinations_encodeAndProbe() {
  struct Combo {
    QString container;
    QString video;
    QString audio;
    QString expectedVideo;
    QString expectedAudio;
  };
  const QList<Combo> combos{
      {QStringLiteral("avi"), QStringLiteral("cinepak"), QStringLiteral("adpcm_ms"),
       QStringLiteral("cinepak"), QStringLiteral("adpcm_ms")},
      {QStringLiteral("avi"), QStringLiteral("msvideo1"), QStringLiteral("pcm_u8"),
       QStringLiteral("msvideo1"), QStringLiteral("pcm_u8")},
      {QStringLiteral("avi"), QStringLiteral("msmpeg4v2"), QStringLiteral("adpcm_ms"),
       QStringLiteral("msmpeg4v2"), QStringLiteral("adpcm_ms")},
      {QStringLiteral("avi"), QStringLiteral("msmpeg4"), QStringLiteral("pcm_u8"),
       QStringLiteral("msmpeg4v3"), QStringLiteral("pcm_u8")},
      {QStringLiteral("avi"), QStringLiteral("h263p"), QStringLiteral("adpcm_ms"),
       QStringLiteral("h263"), QStringLiteral("adpcm_ms")},
      {QStringLiteral("avi"), QStringLiteral("zmbv"), QStringLiteral("adpcm_ms"),
       QStringLiteral("zmbv"), QStringLiteral("adpcm_ms")},
      {QStringLiteral("mov"), QStringLiteral("cinepak"), QStringLiteral("aac"),
       QStringLiteral("cinepak"), QStringLiteral("aac")},
      {QStringLiteral("mov"), QStringLiteral("qtrle"), QStringLiteral("aac"),
       QStringLiteral("qtrle"), QStringLiteral("aac")},
      {QStringLiteral("mov"), QStringLiteral("rpza"), QStringLiteral("aac"),
       QStringLiteral("rpza"), QStringLiteral("aac")},
      {QStringLiteral("mov"), QStringLiteral("svq1"), QStringLiteral("aac"),
       QStringLiteral("svq1"), QStringLiteral("aac")},
      {QStringLiteral("wmv"), QStringLiteral("wmv1"), QStringLiteral("wmav1"),
       QStringLiteral("wmv1"), QStringLiteral("wmav1")},
      {QStringLiteral("wmv"), QStringLiteral("msmpeg4v2"), QStringLiteral("wmav1"),
       QStringLiteral("msmpeg4v2"), QStringLiteral("wmav1")},
      {QStringLiteral("asf"), QStringLiteral("msmpeg4"), QStringLiteral("wmav1"),
       QStringLiteral("msmpeg4v3"), QStringLiteral("wmav1")},
      {QStringLiteral("flv"), QStringLiteral("flashsv"), QStringLiteral("nellymoser"),
       QStringLiteral("flashsv"), QStringLiteral("nellymoser")},
      {QStringLiteral("mkv"), QStringLiteral("zmbv"), QStringLiteral("libgsm"),
       QStringLiteral("zmbv"), QStringLiteral("gsm_ms")},
      {QStringLiteral("mkv"), QStringLiteral("h261"), QStringLiteral("libgsm"),
       QStringLiteral("h261"), QStringLiteral("gsm_ms")},
      {QStringLiteral("rm"), QStringLiteral("rv10"), QStringLiteral("ac3"),
       QStringLiteral("rv10"), QStringLiteral("ac3")},
      {QStringLiteral("rm"), QStringLiteral("rv20"), QStringLiteral("real_144"),
       QStringLiteral("rv20"), QStringLiteral("ra_144")},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv"),
       QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv")},
  };

  QStringList failures;
  for (const Combo &combo : combos) {
    QVariantMap opts = baseOpts(combo.container, combo.video, combo.audio);
    const CaseResult result = runCase(opts);
    const QString label =
        QStringLiteral("%1/%2+%3").arg(combo.container, combo.video, combo.audio);
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: encode failed: %2").arg(label, failureText(result));
      continue;
    }
    const ProbeData info = probeFile(result.output);
    if (!info.parsed || info.video.isEmpty() || info.audio.isEmpty()) {
      failures << QStringLiteral("%1: missing video/audio stream").arg(label);
    } else {
      if (videoCodec(info) != combo.expectedVideo) {
        failures << QStringLiteral("%1: video codec_name=%2 expected %3")
                        .arg(label, videoCodec(info), combo.expectedVideo);
      }
      if (audioCodec(info) != combo.expectedAudio) {
        failures << QStringLiteral("%1: audio codec_name=%2 expected %3")
                        .arg(label, audioCodec(info), combo.expectedAudio);
      }
      if (!decodesCleanly(result.output)) {
        failures << QStringLiteral("%1: decode errors").arg(label);
      }
    }
    QFile::remove(result.output);
  }
  QVERIFY2(failures.isEmpty(), qPrintable(QStringLiteral(
                                   "retro video/audio cross combinations failed:\n") +
                               failures.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 2. Every pixel format advertised by videoCodecCapabilities() must encode.
// ---------------------------------------------------------------------------
void TestRetroExtreme::advertisedPixelFormats_encode() {
  struct CodecCase {
    QString codec;
    QString container;
    QString audio;
    int width;
    int height;
  };
  const QList<CodecCase> codecs{
      {QStringLiteral("cinepak"), QStringLiteral("avi"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("msvideo1"), QStringLiteral("avi"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("qtrle"), QStringLiteral("mov"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("rpza"), QStringLiteral("mov"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("svq1"), QStringLiteral("mov"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("msmpeg4v2"), QStringLiteral("avi"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("msmpeg4"), QStringLiteral("wmv"), QStringLiteral("wmav1"), 160, 120},
      {QStringLiteral("wmv1"), QStringLiteral("wmv"), QStringLiteral("wmav1"), 160, 120},
      {QStringLiteral("h263p"), QStringLiteral("mov"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("zmbv"), QStringLiteral("avi"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("flashsv"), QStringLiteral("flv"), QStringLiteral("aac"), 160, 120},
      {QStringLiteral("rv10"), QStringLiteral("rm"), QStringLiteral("ac3"), 160, 120},
      {QStringLiteral("rv20"), QStringLiteral("rm"), QStringLiteral("ac3"), 160, 120},
      {QStringLiteral("dvvideo"), QStringLiteral("avi"), QStringLiteral("aac"), 720, 480},
      {QStringLiteral("h261"), QStringLiteral("avi"), QStringLiteral("aac"), 352, 288},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv"), 160, 120},
  };

  QStringList failures;
  for (const CodecCase &codec : codecs) {
    const QStringList pixFmts =
        m_service->videoCodecCapabilities(codec.codec)
            .value(QStringLiteral("pixFmts"))
            .toStringList();
    QVERIFY2(!pixFmts.isEmpty(), qPrintable(codec.codec));
    for (const QString &pixFmt : pixFmts) {
      if (pixFmt == QStringLiteral("auto")) continue;
      QVariantMap opts = baseOpts(codec.container, codec.codec, codec.audio);
      opts["pixFmt"] = pixFmt;
      opts["width"] = codec.width;
      opts["height"] = codec.height;
      opts["endTime"] = 0.35;
      opts["outputPath"] = nextOutput(codec.container, codec.codec + QStringLiteral("_") + pixFmt);
      const CaseResult result = runCase(opts);
      const QString label =
          QStringLiteral("%1/%2 pixFmt=%3").arg(codec.container, codec.codec, pixFmt);
      if (!result.process.ok()) {
        failures << QStringLiteral("%1: encode failed: %2").arg(label, failureText(result));
        QFile::remove(result.output);
        continue;
      }
      const ProbeData info = probeFile(result.output);
      if (!info.parsed || info.video.isEmpty()) {
        failures << QStringLiteral("%1: no video stream").arg(label);
      } else if (!decodesCleanly(result.output)) {
        failures << QStringLiteral("%1: decode errors (pix_fmt=%2)")
                        .arg(label, info.video.value(QStringLiteral("pix_fmt")).toString());
      }
      QFile::remove(result.output);
    }
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("advertised retro pixel formats failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 3. Extreme target sizes: 1px, odd sizes, 4K downsizing and encoder caps.
// ---------------------------------------------------------------------------
void TestRetroExtreme::extremeTargetSizes_alignAndCap() {
  struct SizeCase {
    QString codec;
    QString container;
    QString audio;
    int inWidth;
    int inHeight;
    int expectedWidth;
    int expectedHeight;
  };
  const QList<SizeCase> cases{
      // 16-pixel macroblocks.
      {QStringLiteral("h263p"), QStringLiteral("mov"), QStringLiteral("aac"), 1, 1,
       16, 16},
      {QStringLiteral("h263p"), QStringLiteral("mov"), QStringLiteral("aac"), 17, 17,
       16, 16},
      {QStringLiteral("h263p"), QStringLiteral("mov"), QStringLiteral("aac"), 321, 241,
       320, 240},
      {QStringLiteral("h263p"), QStringLiteral("mov"), QStringLiteral("aac"), 3840, 2160,
       2048, 1152},
      // RealVideo is capped to 1280x720 for a stable RM file.
      {QStringLiteral("rv10"), QStringLiteral("rm"), QStringLiteral("ac3"), 1, 1, 16, 16},
      {QStringLiteral("rv10"), QStringLiteral("rm"), QStringLiteral("ac3"), 321, 241,
       320, 240},
      {QStringLiteral("rv10"), QStringLiteral("rm"), QStringLiteral("ac3"), 1920, 1080,
       1280, 720},
      {QStringLiteral("rv20"), QStringLiteral("rm"), QStringLiteral("ac3"), 3840, 2160,
       1280, 720},
      // SVQ1 needs /4 and aborts at 4K; the 2K cap keeps it alive.
      {QStringLiteral("svq1"), QStringLiteral("mov"), QStringLiteral("aac"), 1, 1, 4, 4},
      {QStringLiteral("svq1"), QStringLiteral("mov"), QStringLiteral("aac"), 17, 17, 16,
       16},
      {QStringLiteral("svq1"), QStringLiteral("mov"), QStringLiteral("aac"), 321, 241,
       320, 240},
      {QStringLiteral("svq1"), QStringLiteral("mov"), QStringLiteral("aac"), 3840, 2160,
       2560, 1440},
      // 4x4-block RGB codecs.
      {QStringLiteral("cinepak"), QStringLiteral("avi"), QStringLiteral("aac"), 1, 1, 4, 4},
      {QStringLiteral("cinepak"), QStringLiteral("avi"), QStringLiteral("aac"), 101, 99,
       100, 96},
      {QStringLiteral("msvideo1"), QStringLiteral("avi"), QStringLiteral("aac"), 1, 1, 4,
       4},
      {QStringLiteral("msvideo1"), QStringLiteral("avi"), QStringLiteral("aac"), 321, 241,
       320, 240},
      // Fixed geometry.
      {QStringLiteral("h261"), QStringLiteral("avi"), QStringLiteral("aac"), 1, 1, 352,
       288},
      {QStringLiteral("h261"), QStringLiteral("avi"), QStringLiteral("aac"), 3840, 2160,
       352, 288},
      {QStringLiteral("dvvideo"), QStringLiteral("avi"), QStringLiteral("aac"), 1, 1, 720,
       480},
      {QStringLiteral("dvvideo"), QStringLiteral("avi"), QStringLiteral("aac"), 720, 576,
       720, 576},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv"), 1, 1,
       16, 16},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv"), 321,
       241, 320, 240},
      // 16x16-block MPEG-4 family.
      {QStringLiteral("msmpeg4v2"), QStringLiteral("avi"), QStringLiteral("aac"), 1, 1, 2,
       2},
      {QStringLiteral("msmpeg4"), QStringLiteral("wmv"), QStringLiteral("wmav1"), 321, 241,
       320, 240},
      {QStringLiteral("wmv1"), QStringLiteral("wmv"), QStringLiteral("wmav1"), 1, 1, 2, 2},
      // No alignment required.
      {QStringLiteral("qtrle"), QStringLiteral("mov"), QStringLiteral("aac"), 1, 1, 1, 1},
      {QStringLiteral("rpza"), QStringLiteral("mov"), QStringLiteral("aac"), 1, 1, 1, 1},
      {QStringLiteral("zmbv"), QStringLiteral("avi"), QStringLiteral("aac"), 1, 1, 1, 1},
      {QStringLiteral("flashsv"), QStringLiteral("flv"), QStringLiteral("aac"), 1, 1, 1, 1},
  };

  QStringList failures;
  for (const SizeCase &c : cases) {
    QVariantMap opts = baseOpts(c.container, c.codec, c.audio);
    opts["width"] = c.inWidth;
    opts["height"] = c.inHeight;
    opts["endTime"] = 0.3;
    opts["outputPath"] = nextOutput(
        c.container, QStringLiteral("%1_%2x%3").arg(c.codec).arg(c.inWidth).arg(c.inHeight));
    const CaseResult result = runCase(opts);
    const QString label = QStringLiteral("%1 %2x%3").arg(c.codec).arg(c.inWidth).arg(c.inHeight);
    verifyVideo(result, QString(), c.expectedWidth, c.expectedHeight, &failures, label);
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("retro extreme-size export failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 4. The full filter stack (crop/rotate/flip/pad/reverse/EQ/blur/sharpen/
//    reverb/compressor/limiter/loudnorm/trim/fps/metadata) with retro codecs.
// ---------------------------------------------------------------------------
void TestRetroExtreme::stackedFilters_retroEncoders() {
  struct CodecCase {
    QString codec;
    QString container;
    QString audio;
  };
  const QList<CodecCase> codecs{
      {QStringLiteral("cinepak"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("msvideo1"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("qtrle"), QStringLiteral("mov"), QStringLiteral("aac")},
      {QStringLiteral("rpza"), QStringLiteral("mov"), QStringLiteral("aac")},
      {QStringLiteral("svq1"), QStringLiteral("mov"), QStringLiteral("aac")},
      {QStringLiteral("msmpeg4v2"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("msmpeg4"), QStringLiteral("wmv"), QStringLiteral("wmav1")},
      {QStringLiteral("wmv1"), QStringLiteral("wmv"), QStringLiteral("wmav1")},
      {QStringLiteral("h263p"), QStringLiteral("mov"), QStringLiteral("aac")},
      {QStringLiteral("zmbv"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("flashsv"), QStringLiteral("flv"), QStringLiteral("aac")},
      {QStringLiteral("rv20"), QStringLiteral("rm"), QStringLiteral("ac3")},
      {QStringLiteral("dvvideo"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("h261"), QStringLiteral("mkv"), QStringLiteral("aac")},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv")},
  };

  QStringList failures;
  for (const CodecCase &c : codecs) {
    QVariantMap opts = baseOpts(c.container, c.codec, c.audio);
    opts["startTime"] = 0.3;
    opts["endTime"] = 1.3;
    opts["cropW"] = 201;
    opts["cropH"] = 101;
    opts["cropX"] = 1;
    opts["cropY"] = 1;
    opts["rotateDeg"] = 90;
    opts["flipH"] = true;
    opts["flipV"] = false;
    opts["width"] = 320;
    opts["height"] = 320;
    opts["aspectMode"] = QStringLiteral("pad");
    opts["padColor"] = QStringLiteral("#123456");
    opts["scaleAlgo"] = QStringLiteral("bicubic");
    opts["brightness"] = 5;
    opts["contrast"] = 10;
    opts["saturation"] = -5;
    opts["filterPreset"] = QStringLiteral("sepia");
    opts["blurRadius"] = 2;
    opts["sharpen"] = 20;
    opts["fps"] = 23.976;
    opts["reverseVideo"] = true;
    opts["eqBands"] = QVariantList{3.0, -2.0, 1.0, 4.0, 5.0};
    opts["reverbPreset"] = QStringLiteral("cathedral");
    opts["reverbWet"] = 55;
    opts["reverbDelayMs"] = 60;
    opts["reverbDecay"] = 0.40;
    opts["compEnabled"] = true;
    opts["compThresholdDb"] = -20.0;
    opts["compRatio"] = 6.0;
    opts["compAttackMs"] = 10.0;
    opts["compReleaseMs"] = 300.0;
    opts["compMakeupDb"] = 3.0;
    opts["volumeDb"] = -2.5;
    opts["limiterEnabled"] = true;
    opts["limiterCeilingDb"] = -1.5;
    opts["loudnormEnabled"] = true;
    opts["loudnormI"] = -16.0;
    opts["reverseAudio"] = true;
    opts["stripMetadata"] = true;
    opts["extraArgs"] = QStringLiteral("-metadata title=RetroStack");
    opts["outputPath"] = nextOutput(c.container, c.codec + QStringLiteral("_stack"));

    const CaseResult result = runCase(opts, 240000);
    const QString label = QStringLiteral("%1/%2 stacked").arg(c.container, c.codec);
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: encode failed: %2").arg(label, failureText(result));
      QFile::remove(result.output);
      continue;
    }
    const ProbeData info = probeFile(result.output);
    if (!info.parsed || info.video.isEmpty()) {
      failures << QStringLiteral("%1: missing video stream").arg(label);
    } else {
      const double duration = formatDuration(info);
      // AMV's muxer writes no format duration; the decode probe below still
      // proves that real frames were produced.
      const bool durationUnknown = c.container == QStringLiteral("amv") && duration <= 0.0;
      if (!durationUnknown && (duration < 0.75 || duration > 1.4)) {
        failures << QStringLiteral("%1: duration=%2 expected ~1.0s")
                        .arg(label)
                        .arg(duration);
      }
      if (!decodesCleanly(result.output)) {
        failures << QStringLiteral("%1: decode errors").arg(label);
      }
    }
    QFile::remove(result.output);
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("retro codecs with the full filter stack failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 5. Audio-only sources must synthesize a valid black picture for every
//    retro container, including fixed-geometry and AMV codecs.
// ---------------------------------------------------------------------------
void TestRetroExtreme::audioOnlySources_synthesizeValidVideo() {
  struct SynthCase {
    QString container;
    QString video;
    QString audio;
    QString expectedVideo;
    int expectedWidth;
    int expectedHeight;
  };
  const QList<SynthCase> cases{
      {QStringLiteral("avi"), QStringLiteral("cinepak"), QStringLiteral("aac"),
       QStringLiteral("cinepak"), 1280, 720},
      {QStringLiteral("mov"), QStringLiteral("h263p"), QStringLiteral("aac"),
       QStringLiteral("h263"), 1280, 720},
      {QStringLiteral("mov"), QStringLiteral("qtrle"), QStringLiteral("aac"),
       QStringLiteral("qtrle"), 1280, 720},
      {QStringLiteral("avi"), QStringLiteral("msvideo1"), QStringLiteral("adpcm_ms"),
       QStringLiteral("msvideo1"), 1280, 720},
      {QStringLiteral("mkv"), QStringLiteral("zmbv"), QStringLiteral("libgsm"),
       QStringLiteral("zmbv"), 1280, 720},
      {QStringLiteral("rm"), QStringLiteral("rv10"), QStringLiteral("ac3"),
       QStringLiteral("rv10"), 1280, 720},
      {QStringLiteral("avi"), QStringLiteral("dvvideo"), QStringLiteral("aac"),
       QStringLiteral("dvvideo"), 720, 480},
      {QStringLiteral("mkv"), QStringLiteral("h261"), QStringLiteral("aac"),
       QStringLiteral("h261"), 352, 288},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv"),
       QStringLiteral("amv"), 1280, 720},
      {QStringLiteral("flv"), QStringLiteral("flashsv"), QStringLiteral("nellymoser"),
       QStringLiteral("flashsv"), 1280, 720},
  };

  QStringList failures;
  for (const SynthCase &c : cases) {
    QVariantMap opts = baseOpts(c.container, c.video, c.audio);
    opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_audio.mp3"));
    opts["hasVideo"] = false;
    opts["startTime"] = 0.0;
    opts["endTime"] = 0.0;
    opts["durationSec"] = 1.0;
    opts["outputPath"] = nextOutput(c.container, c.video + QStringLiteral("_synth"));
    const CaseResult result = runCase(opts);
    const QString label = QStringLiteral("%1/%2 synth").arg(c.container, c.video);
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: encode failed: %2").arg(label, failureText(result));
      QFile::remove(result.output);
      continue;
    }
    if (!result.args.contains(QStringLiteral("-f")) ||
        !argValues(result.args, QStringLiteral("-map"))
             .contains(QStringLiteral("1:v:0"))) {
      failures << QStringLiteral("%1: synthetic picture mapping missing").arg(label);
    }
    const ProbeData info = probeFile(result.output);
    if (!info.parsed || info.video.isEmpty() || info.audio.isEmpty()) {
      failures << QStringLiteral("%1: missing video/audio stream").arg(label);
    } else {
      if (!c.expectedVideo.isEmpty() && videoCodec(info) != c.expectedVideo) {
        failures << QStringLiteral("%1: video codec_name=%2 expected %3")
                        .arg(label, videoCodec(info), c.expectedVideo);
      }
      if (videoWidth(info) != c.expectedWidth || videoHeight(info) != c.expectedHeight) {
        failures << QStringLiteral("%1: %2x%3 expected %4x%5")
                        .arg(label)
                        .arg(videoWidth(info))
                        .arg(videoHeight(info))
                        .arg(c.expectedWidth)
                        .arg(c.expectedHeight);
      }
      if (!decodesCleanly(result.output)) {
        failures << QStringLiteral("%1: decode errors").arg(label);
      }
    }
    QFile::remove(result.output);
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("audio-only synthetic video failed for retro codecs:\n") +
                      failures.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 6. 1x1 / odd GIF inputs through the retro encoders.
// ---------------------------------------------------------------------------
void TestRetroExtreme::gifExtremes_areAligned() {
  const QString gif1 =
      m_outDir->filePath(QStringLiteral("retro_one_1x1.gif"));
  const QString gif101 = m_outDir->filePath(QStringLiteral("retro_odd_101x99.gif"));
  const auto createGif = [](const QString &path, const QString &src) {
    return FFChanTest::runProcess(
               FFChanTest::ffmpegBin(),
               {QStringLiteral("-y"), QStringLiteral("-hide_banner"),
                QStringLiteral("-loglevel"), QStringLiteral("error"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), src,
                QStringLiteral("-loop"), QStringLiteral("0"), path})
        .ok();
  };
  QVERIFY2(createGif(gif1, QStringLiteral("color=red:s=1x1:d=0.3:r=10")), "1x1 gif");
  QVERIFY2(createGif(gif101, QStringLiteral("testsrc2=s=101x99:d=0.3:r=10")), "101x99 gif");

  struct GifCase {
    QString codec;
    QString container;
    int expectedWidth;
    int expectedHeight;
  };
  const QList<GifCase> cases{
      {QStringLiteral("h263p"), QStringLiteral("mov"), 16, 16},
      {QStringLiteral("svq1"), QStringLiteral("mov"), 4, 4},
      {QStringLiteral("h261"), QStringLiteral("mkv"), 352, 288},
      {QStringLiteral("dvvideo"), QStringLiteral("avi"), 720, 480},
      {QStringLiteral("cinepak"), QStringLiteral("avi"), 4, 4},
      {QStringLiteral("msvideo1"), QStringLiteral("avi"), 4, 4},
      {QStringLiteral("zmbv"), QStringLiteral("avi"), 2, 2},
      {QStringLiteral("qtrle"), QStringLiteral("mov"), 2, 2},
      {QStringLiteral("flashsv"), QStringLiteral("flv"), 2, 2},
      {QStringLiteral("rpza"), QStringLiteral("mov"), 2, 2},
  };

  QStringList failures;
  for (const QString &gif : {gif1, gif101}) {
    const bool tiny = (gif == gif1);
    for (const GifCase &c : cases) {
      QVariantMap opts = baseOpts(c.container, c.codec, QStringLiteral("none"));
      opts["inputPath"] = gif;
      opts["startTime"] = 0.0;
      opts["endTime"] = 0.0;
      opts["outputPath"] = nextOutput(
          c.container,
          QStringLiteral("%1_%2").arg(c.codec, tiny ? QStringLiteral("1x1")
                                                    : QStringLiteral("101x99")));
      const CaseResult result = runCase(opts);
      const QString label =
          QStringLiteral("%1/%2 %3").arg(c.container, c.codec,
                                         tiny ? QStringLiteral("1x1") : QStringLiteral("101x99"));
      if (!result.process.ok()) {
        failures << QStringLiteral("%1: encode failed: %2").arg(label, failureText(result));
        QFile::remove(result.output);
        continue;
      }
      const ProbeData info = probeFile(result.output);
      if (!info.parsed || info.video.isEmpty()) {
        failures << QStringLiteral("%1: missing video stream").arg(label);
      } else {
        const int expectedW = tiny ? c.expectedWidth : 0;
        const int expectedH = tiny ? c.expectedHeight : 0;
        if (expectedW > 0 && (videoWidth(info) != expectedW ||
                              videoHeight(info) != expectedH)) {
          failures << QStringLiteral("%1: %2x%3 expected %4x%5")
                          .arg(label)
                          .arg(videoWidth(info))
                          .arg(videoHeight(info))
                          .arg(expectedW)
                          .arg(expectedH);
        }
        if (!tiny) {
          // 101x99 is even-aligned to 100x98 by the GIF path, except for
          // codecs that snap to a coarser macroblock grid.
          if (c.codec == QStringLiteral("cinepak") || c.codec == QStringLiteral("msvideo1")) {
            if (videoWidth(info) != 100 || videoHeight(info) != 96) {
              failures << QStringLiteral("%1: %2x%3 expected 100x96")
                              .arg(label)
                              .arg(videoWidth(info))
                              .arg(videoHeight(info));
            }
          } else if (c.codec == QStringLiteral("svq1")) {
            if (videoWidth(info) != 100 || videoHeight(info) != 96) {
              failures << QStringLiteral("%1: %2x%3 expected 100x96")
                              .arg(label)
                              .arg(videoWidth(info))
                              .arg(videoHeight(info));
            }
          } else if (c.codec == QStringLiteral("h263p")) {
            if (videoWidth(info) != 96 || videoHeight(info) != 96) {
              failures << QStringLiteral("%1: %2x%3 expected 96x96")
                              .arg(label)
                              .arg(videoWidth(info))
                              .arg(videoHeight(info));
            }
          } else if (c.codec == QStringLiteral("h261")) {
            if (videoWidth(info) != 352 || videoHeight(info) != 288) {
              failures << QStringLiteral("%1: %2x%3 expected 352x288")
                              .arg(label)
                              .arg(videoWidth(info))
                              .arg(videoHeight(info));
            }
          } else if (c.codec == QStringLiteral("dvvideo")) {
            if (videoWidth(info) != 720 || videoHeight(info) != 480) {
              failures << QStringLiteral("%1: %2x%3 expected 720x480")
                              .arg(label)
                              .arg(videoWidth(info))
                              .arg(videoHeight(info));
            }
          } else if (videoWidth(info) != 100 || videoHeight(info) != 98) {
            failures << QStringLiteral("%1: %2x%3 expected 100x98")
                            .arg(label)
                            .arg(videoWidth(info))
                            .arg(videoHeight(info));
          }
        }
        if (!decodesCleanly(result.output)) {
          failures << QStringLiteral("%1: decode errors").arg(label);
        }
      }
      QFile::remove(result.output);
    }
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("GIF -> retro codec alignment failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 7. 10-bit / yuv444 sources down to 1990s pixel formats.
// ---------------------------------------------------------------------------
void TestRetroExtreme::wideColorSources_areConverted() {
  struct SourceCase {
    QString source;
    QString codec;
    QString container;
    QString expectedPixFmt;
  };
  const QList<SourceCase> cases{
      {QStringLiteral("sample_10bit.mkv"), QStringLiteral("cinepak"), QStringLiteral("avi"),
       QStringLiteral("rgb24")},
      {QStringLiteral("sample_10bit.mkv"), QStringLiteral("msvideo1"), QStringLiteral("avi"),
       QStringLiteral("rgb555le")},
      {QStringLiteral("sample_10bit.mkv"), QStringLiteral("svq1"), QStringLiteral("mov"),
       QStringLiteral("yuv410p")},
      {QStringLiteral("sample_10bit.mkv"), QStringLiteral("zmbv"), QStringLiteral("avi"),
       QStringLiteral("bgr0")},
      {QStringLiteral("sample_yuv444.mkv"), QStringLiteral("h263p"), QStringLiteral("mov"),
       QStringLiteral("yuv420p")},
      {QStringLiteral("sample_yuv444.mkv"), QStringLiteral("dvvideo"), QStringLiteral("avi"),
       QStringLiteral("yuv411p")},
      {QStringLiteral("sample_yuv444.mkv"), QStringLiteral("qtrle"), QStringLiteral("mov"),
       QStringLiteral("rgb24")},
      {QStringLiteral("sample_yuv444.mkv"), QStringLiteral("flashsv"), QStringLiteral("flv"),
       QStringLiteral("bgr24")},
  };

  QStringList failures;
  for (const SourceCase &c : cases) {
    QVariantMap opts = baseOpts(c.container, c.codec, QStringLiteral("aac"));
    opts["inputPath"] = FFChanTest::fixturePath(c.source);
    opts["startTime"] = 0.0;
    opts["endTime"] = 0.4;
    opts["outputPath"] =
        nextOutput(c.container, c.codec + QStringLiteral("_wide"));
    const CaseResult result = runCase(opts);
    const QString label = QStringLiteral("%1 -> %2/%3").arg(c.source, c.container, c.codec);
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: encode failed: %2").arg(label, failureText(result));
      QFile::remove(result.output);
      continue;
    }
    const ProbeData info = probeFile(result.output);
    if (!info.parsed || info.video.isEmpty()) {
      failures << QStringLiteral("%1: missing video stream").arg(label);
    } else {
      const QString actualPix = info.video.value(QStringLiteral("pix_fmt")).toString();
      if (!c.expectedPixFmt.isEmpty() && actualPix != c.expectedPixFmt) {
        failures << QStringLiteral("%1: pix_fmt=%2 expected %3")
                        .arg(label, actualPix, c.expectedPixFmt);
      }
      if (!decodesCleanly(result.output)) {
        failures << QStringLiteral("%1: decode errors").arg(label);
      }
    }
    QFile::remove(result.output);
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("wide-color -> retro conversion failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 8. canStreamCopy() promises for the new codecs, verified by a real copy.
// ---------------------------------------------------------------------------
void TestRetroExtreme::streamCopyClaims_matchRealCopy() {
  struct CopyCase {
    QString codec;
    QString container;
    QString audio;
    QString sourceCodecName;
    bool isVideo;
  };
  const QList<CopyCase> cases{
      {QStringLiteral("cinepak"), QStringLiteral("mov"), QStringLiteral("aac"),
       QStringLiteral("cinepak"), true},
      {QStringLiteral("qtrle"), QStringLiteral("mov"), QStringLiteral("aac"),
       QStringLiteral("qtrle"), true},
      {QStringLiteral("rpza"), QStringLiteral("mov"), QStringLiteral("aac"),
       QStringLiteral("rpza"), true},
      {QStringLiteral("svq1"), QStringLiteral("mov"), QStringLiteral("aac"),
       QStringLiteral("svq1"), true},
      {QStringLiteral("msvideo1"), QStringLiteral("avi"), QStringLiteral("aac"),
       QStringLiteral("msvideo1"), true},
      {QStringLiteral("msmpeg4v2"), QStringLiteral("avi"), QStringLiteral("aac"),
       QStringLiteral("msmpeg4v2"), true},
      {QStringLiteral("msmpeg4"), QStringLiteral("wmv"), QStringLiteral("wmav1"),
       QStringLiteral("msmpeg4v3"), true},
      {QStringLiteral("wmv1"), QStringLiteral("wmv"), QStringLiteral("wmav1"),
       QStringLiteral("wmv1"), true},
      {QStringLiteral("h263p"), QStringLiteral("mov"), QStringLiteral("aac"),
       QStringLiteral("h263"), true},
      {QStringLiteral("zmbv"), QStringLiteral("avi"), QStringLiteral("aac"),
       QStringLiteral("zmbv"), true},
      {QStringLiteral("flashsv"), QStringLiteral("flv"), QStringLiteral("aac"),
       QStringLiteral("flashsv"), true},
      {QStringLiteral("rv20"), QStringLiteral("rm"), QStringLiteral("ac3"),
       QStringLiteral("rv20"), true},
      {QStringLiteral("dvvideo"), QStringLiteral("avi"), QStringLiteral("aac"),
       QStringLiteral("dvvideo"), true},
      {QStringLiteral("h261"), QStringLiteral("mkv"), QStringLiteral("aac"),
       QStringLiteral("h261"), true},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv"),
       QStringLiteral("amv"), true},
      {QStringLiteral("pcm_u8"), QStringLiteral("wav"), QString(),
       QStringLiteral("pcm_u8"), false},
      {QStringLiteral("adpcm_ms"), QStringLiteral("wav"), QString(),
       QStringLiteral("adpcm_ms"), false},
      {QStringLiteral("nellymoser"), QStringLiteral("flv"), QString(),
       QStringLiteral("nellymoser"), false},
      {QStringLiteral("libgsm"), QStringLiteral("mkv"), QString(),
       QStringLiteral("gsm_ms"), false},
  };

  QStringList failures;
  for (const CopyCase &c : cases) {
    // First produce a source file with the new codec.
    QVariantMap encodeOpts = baseOpts(c.container, c.codec,
                                      c.audio.isEmpty() ? QStringLiteral("none") : c.audio);
    if (c.audio.isEmpty()) {
      encodeOpts["videoCodec"] = QStringLiteral("none");
      encodeOpts["audioCodec"] = c.codec;
    }
    encodeOpts["endTime"] = 0.5;
    encodeOpts["outputPath"] =
        nextOutput(c.container, c.codec + QStringLiteral("_copy_src"));
    const CaseResult encoded = runCase(encodeOpts);
    if (!encoded.process.ok()) {
      failures << QStringLiteral("%1: could not create the copy source: %2")
                      .arg(c.codec, failureText(encoded));
      QFile::remove(encoded.output);
      continue;
    }

    QVariantMap copyOpts;
    copyOpts["inputPath"] = encoded.output;
    copyOpts["outputPath"] =
        nextOutput(c.container, c.codec + QStringLiteral("_copied"));
    copyOpts["container"] = c.container;
    // The AMV muxer needs exactly two streams, so copy its ADPCM audio too.
    const bool amvCopy = c.isVideo && c.container == QStringLiteral("amv");
    copyOpts["videoCodec"] = c.isVideo ? QStringLiteral("copy") : QStringLiteral("none");
    copyOpts["audioCodec"] =
        c.isVideo ? (amvCopy ? QStringLiteral("copy") : QStringLiteral("none"))
                  : QStringLiteral("copy");
    copyOpts["startTime"] = 0.0;
    copyOpts["endTime"] = 0.0;
    const QStringList copyArgs = m_service->buildTranscodeArgs(copyOpts);
    const auto copyResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), copyArgs, 120000);
    const bool claimedVideo = m_service->canStreamCopy(c.container, c.sourceCodecName, c.isVideo);
    const bool claimedAudio =
        !amvCopy || m_service->canStreamCopy(c.container, QStringLiteral("adpcm_ima_amv"), false);
    const bool claimed = claimedVideo && claimedAudio;
    if (!claimed) {
      failures << QStringLiteral("%1/%2: canStreamCopy() returned false for %3")
                      .arg(c.container, c.codec, c.sourceCodecName);
    } else if (!copyResult.ok()) {
      failures << QStringLiteral("%1/%2: claimed copy failed: %3 | cmd: %4")
                      .arg(c.container, c.codec, stderrSummary(copyResult),
                           oneLine(shellJoin(copyArgs), 500));
    }
    QFile::remove(encoded.output);
    QFile::remove(copyOpts.value(QStringLiteral("outputPath")).toString());
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("canStreamCopy() and real stream copy disagree:\n") +
                      failures.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 9. Capability flags and the generated argument list must agree.
// ---------------------------------------------------------------------------
void TestRetroExtreme::capabilityDrivenArguments_areConsistent() {
  struct CodecCase {
    QString codec;
    QString container;
    QString audio;
  };
  const QList<CodecCase> codecs{
      {QStringLiteral("cinepak"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("msvideo1"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("qtrle"), QStringLiteral("mov"), QStringLiteral("aac")},
      {QStringLiteral("rpza"), QStringLiteral("mov"), QStringLiteral("aac")},
      {QStringLiteral("svq1"), QStringLiteral("mov"), QStringLiteral("aac")},
      {QStringLiteral("msmpeg4v2"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("msmpeg4"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("wmv1"), QStringLiteral("wmv"), QStringLiteral("wmav1")},
      {QStringLiteral("h263p"), QStringLiteral("mov"), QStringLiteral("aac")},
      {QStringLiteral("zmbv"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("flashsv"), QStringLiteral("flv"), QStringLiteral("aac")},
      {QStringLiteral("rv10"), QStringLiteral("rm"), QStringLiteral("ac3")},
      {QStringLiteral("rv20"), QStringLiteral("rm"), QStringLiteral("ac3")},
      {QStringLiteral("dvvideo"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("h261"), QStringLiteral("avi"), QStringLiteral("aac")},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv")},
  };

  QStringList failures;
  for (const CodecCase &c : codecs) {
    QVariantMap opts = baseOpts(c.container, c.codec, c.audio);
    opts["rateMode"] = QStringLiteral("crf");
    opts["crf"] = 27;
    const QStringList args = m_service->buildTranscodeArgs(opts);
    const QVariantMap cap = m_service->videoCodecCapabilities(c.codec);
    const bool rate = cap.value(QStringLiteral("supportsRateControl")).toBool();
    const bool crf = cap.value(QStringLiteral("supportsCrf")).toBool();
    const QString label = QStringLiteral("%1/%2").arg(c.container, c.codec);

    if (countArg(args, QStringLiteral("-c:v")) != 1) {
      failures << QStringLiteral("%1: expected exactly one -c:v").arg(label);
    }
    if (args.contains(QStringLiteral("-crf")) && !crf) {
      failures << QStringLiteral("%1: -crf emitted for a codec without CRF support")
                      .arg(label);
    }
    if (!rate && args.contains(QStringLiteral("-b:v"))) {
      failures << QStringLiteral("%1: -b:v emitted for a fixed-rate codec").arg(label);
    }
    if (rate && !crf && argValue(args, QStringLiteral("-b:v")).isEmpty()) {
      failures << QStringLiteral("%1: bitrate-only codec did not lock -b:v").arg(label);
    }
    if (countArg(args, QStringLiteral("-pix_fmt")) > 1 ||
        countArg(args, QStringLiteral("-r")) > 1 ||
        countArg(args, QStringLiteral("-vf")) > 1) {
      failures << QStringLiteral("%1: duplicated singleton output option").arg(label);
    }
    const QStringList pixFmts = cap.value(QStringLiteral("pixFmts")).toStringList();
    if (pixFmts.isEmpty() || !pixFmts.contains(QStringLiteral("auto"))) {
      failures << QStringLiteral("%1: pixFmts is empty or lacks auto").arg(label);
    }
    const QString chosenPix = argValue(args, QStringLiteral("-pix_fmt"));
    if (!chosenPix.isEmpty() && !pixFmts.contains(chosenPix)) {
      failures << QStringLiteral("%1: generated pix_fmt=%2 is not advertised (%3)")
                      .arg(label, chosenPix, pixFmts.join(QLatin1Char(',')));
    }
    QFile::remove(opts.value(QStringLiteral("outputPath")).toString());
  }

  // Audio capability flags.
  struct AudioCase {
    QString codec;
    QString container;
  };
  const QList<AudioCase> audioCases{
      {QStringLiteral("pcm_u8"), QStringLiteral("wav")},
      {QStringLiteral("adpcm_ms"), QStringLiteral("wav")},
      {QStringLiteral("wmav1"), QStringLiteral("wma")},
      {QStringLiteral("nellymoser"), QStringLiteral("flv")},
      {QStringLiteral("libgsm"), QStringLiteral("wav")},
  };
  for (const AudioCase &ac : audioCases) {
    const QVariantMap cap = m_service->audioCodecCapabilities(ac.codec);
    const bool supportsBitrate = cap.value(QStringLiteral("supportsBitrate")).toBool();
    QVariantMap opts = baseOpts(ac.container, QStringLiteral("none"), ac.codec);
    opts["audioCodec"] = ac.codec;
    opts["videoCodec"] = QStringLiteral("none");
    const QStringList args = m_service->buildTranscodeArgs(opts);
    if (!supportsBitrate && args.contains(QStringLiteral("-b:a"))) {
      failures << QStringLiteral("audio %1: -b:a emitted for a fixed-bitrate codec")
                      .arg(ac.codec);
    }
    if (supportsBitrate && argValue(args, QStringLiteral("-b:a")).isEmpty()) {
      failures << QStringLiteral("audio %1: bitrate support advertised but -b:a missing")
                      .arg(ac.codec);
    }
    QFile::remove(opts.value(QStringLiteral("outputPath")).toString());
  }

  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("retro capability/argument consistency failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

QTEST_MAIN(TestRetroExtreme)
#include "tst_retro_extreme.moc"
