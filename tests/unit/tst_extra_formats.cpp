// Extra legacy / broadcast format coverage: RMVB, H.263, Speex, DTS,
// MPEG-1 Part 2 (raw m1v) and HLS playlists (m3u/m3u8).
//
// These formats share the same failure modes as the retro video codecs: the
// UI can offer them, but the muxer/encoder has hard constraints (H.263 fixed
// picture sizes, DTS bitrate tiers, Speex sample rates, RealMedia's missing
// .rmvb extension mapping, HLS segment naming).  Each case here really encodes,
// probes and fully decodes the result.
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

struct ProbeData {
  bool parsed = false;
  QJsonObject format;
  QJsonObject video;
  QJsonObject audio;
  QJsonObject subtitle;
};

QStringList optionIds(const QVariantList &options) {
  QStringList ids;
  for (const QVariant &option : options) ids << option.toMap().value(QStringLiteral("id")).toString();
  return ids;
}

QString argValue(const QStringList &args, const QString &key) {
  const int i = args.indexOf(key);
  return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
}

QString oneLine(const QString &text, int maxLength = 600) {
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
        line.contains(QStringLiteral("not supported")) ||
        line.contains(QStringLiteral("not allowed")) ||
        line.contains(QStringLiteral("ailed")) ||
        line.contains(QStringLiteral("Nothing was written"))) {
      picked << line;
      if (picked.size() >= 2) break;
    }
  }
  if (picked.isEmpty()) return lines.isEmpty() ? QStringLiteral("<no stderr>") : lines.last().trimmed();
  return picked.join(QStringLiteral(" | "));
}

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
    else if (type == QStringLiteral("subtitle") && data.subtitle.isEmpty()) data.subtitle = stream;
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

QString videoCodec(const ProbeData &data) {
  return data.video.value(QStringLiteral("codec_name")).toString();
}

QString audioCodec(const ProbeData &data) {
  return data.audio.value(QStringLiteral("codec_name")).toString();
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
      .arg(oneLine(result.args.join(QLatin1Char(' '))));
}

}  // namespace

class TestExtraFormats : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  void listsAndCapabilities();
  void rmvbRealEncode();
  void h263RealEncode();
  void speexRealEncode();
  void dtsRealEncode();
  void m1vRealEncode();
  void expandedRetroMuxing();
  void mp4LegacyCodecs();
  void hlsRealEncode();
  void hlsSegmentOptions();
  void subtitleSupport();
  void hlsInputIsRecognized();
  void hlsExtremes();

private:
  QVariantMap baseOpts(const QString &container, const QString &video, const QString &audio);
  RunResult runCase(const QVariantMap &opts);
  QString nextOutput(const QString &container, const QString &tag);

  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<QTemporaryDir> m_outDir;
  std::unique_ptr<FFmpegService> m_service;
  int m_caseIndex = 0;
};

void TestExtraFormats::initTestCase() {
  QVERIFY2(QFileInfo::exists(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           qPrintable(QStringLiteral("Missing fixtures at %1").arg(FFChanTest::fixturesDir())));
  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  m_outDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_outDir->isValid());

  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("ExtraFormatsTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
  FFChan::setSetting(QStringLiteral("ffmpeg-path"), FFChanTest::ffmpegBin());

  m_service = std::make_unique<FFmpegService>();
  m_service->refreshVersion();
  QVERIFY2(!m_service->ffmpegVersion().isEmpty(), "ffmpeg version probe failed");
}

void TestExtraFormats::hlsExtremes() {
  // 1) A 6 s source with 1 s segments must produce more than one segment.
  QVariantMap opts = baseOpts(QStringLiteral("m3u8"), QStringLiteral("libx264"),
                              QStringLiteral("aac"));
  opts["endTime"] = 6.0;
  opts["hlsTime"] = 1;
  const QString playlist = m_outDir->filePath(QStringLiteral("hls_many.m3u8"));
  opts["outputPath"] = playlist;
  RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  {
    QFile file(playlist);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(file.readAll());
    QVERIFY2(text.count(QStringLiteral("#EXTINF")) >= 3,
             "hlsTime=1 did not produce multiple segments");
    QVERIFY2(text.contains(QStringLiteral("#EXT-X-ENDLIST")), "VOD ENDLIST missing");
  }
  const QFileInfo fi(playlist);
  const QStringList segs =
      fi.dir().entryList({fi.completeBaseName() + QStringLiteral("_*.ts")}, QDir::Files);
  QVERIFY2(segs.size() >= 3, "hlsTime=1 generated too few segment files");
  QVERIFY2(decodesCleanly(playlist), "multi-segment HLS decode errors");
  for (const QString &name : segs) QFile::remove(fi.dir().filePath(name));
  QFile::remove(playlist);

  // 2) Stream copy into HLS.
  QVariantMap copy;
  copy["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString copyOut = m_outDir->filePath(QStringLiteral("hls_copy.m3u8"));
  copy["outputPath"] = copyOut;
  copy["container"] = QStringLiteral("m3u8");
  copy["videoCodec"] = QStringLiteral("copy");
  copy["audioCodec"] = QStringLiteral("copy");
  copy["startTime"] = 0.0;
  copy["endTime"] = 2.0;
  const QStringList copyArgs = m_service->buildTranscodeArgs(copy);
  QVERIFY2(!copyArgs.contains(QStringLiteral("-force_key_frames")),
           "copy mode cannot force keyframes");
  auto copyResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), copyArgs, 120000);
  QVERIFY2(copyResult.ok(), qPrintable(stderrSummary(copyResult)));
  {
    const ProbeData info = probeFile(copyOut);
    QVERIFY(info.parsed);
    QCOMPARE(videoCodec(info), QStringLiteral("h264"));
    QCOMPARE(audioCodec(info), QStringLiteral("aac"));
  }
  QFile::remove(copyOut);
  for (const QString &name : QFileInfo(copyOut).dir().entryList(
           {QFileInfo(copyOut).completeBaseName() + QStringLiteral("_*.ts")}, QDir::Files)) {
    QFile::remove(QFileInfo(copyOut).dir().filePath(name));
  }

  // 3) Audio-only HLS.
  QVariantMap audioOnly = baseOpts(QStringLiteral("m3u8"), QStringLiteral("none"),
                                   QStringLiteral("aac"));
  audioOnly["endTime"] = 2.0;
  const QString audioOut = m_outDir->filePath(QStringLiteral("hls_audio.m3u8"));
  audioOnly["outputPath"] = audioOut;
  result = runCase(audioOnly);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  {
    const ProbeData info = probeFile(audioOut);
    QVERIFY(info.parsed);
    QCOMPARE(audioCodec(info), QStringLiteral("aac"));
    QVERIFY(info.video.isEmpty());
  }
  QFile::remove(audioOut);
  for (const QString &name : QFileInfo(audioOut).dir().entryList(
           {QFileInfo(audioOut).completeBaseName() + QStringLiteral("_*.ts")}, QDir::Files)) {
    QFile::remove(QFileInfo(audioOut).dir().filePath(name));
  }

  // 4) Burn-in subtitle into the TS segments.
  const QString subtitle = m_outDir->filePath(QStringLiteral("hls_burn.srt"));
  {
    QFile file(subtitle);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("1\n00:00:00,000 --> 00:00:02,000\nHLS burn\n");
  }
  QVariantMap burn = baseOpts(QStringLiteral("m3u8"), QStringLiteral("libx264"),
                              QStringLiteral("aac"));
  burn["endTime"] = 2.0;
  burn["subtitlePath"] = subtitle;
  burn["subtitleMode"] = QStringLiteral("burn");
  burn["subtitleFont"] = QStringLiteral("DejaVu Sans");
  burn["subtitleFontSize"] = 28;
  const QString burnOut = m_outDir->filePath(QStringLiteral("hls_burn.m3u8"));
  burn["outputPath"] = burnOut;
  result = runCase(burn);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QVERIFY2(result.args.join(QLatin1Char(' ')).contains(QStringLiteral("subtitles=filename=")),
           "HLS burn-in filter missing");
  QVERIFY2(decodesCleanly(burnOut), "burned HLS decode errors");
  QFile::remove(burnOut);
  for (const QString &name : QFileInfo(burnOut).dir().entryList(
           {QFileInfo(burnOut).completeBaseName() + QStringLiteral("_*.ts")}, QDir::Files)) {
    QFile::remove(QFileInfo(burnOut).dir().filePath(name));
  }
  QFile::remove(subtitle);
}

void TestExtraFormats::cleanupTestCase() {
  m_service.reset();
  m_outDir.reset();
  m_settingsDir.reset();
}

QVariantMap TestExtraFormats::baseOpts(const QString &container, const QString &video,
                                       const QString &audio) {
  QVariantMap opts;
  opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  opts["outputPath"] = m_outDir->filePath(
      QStringLiteral("fmt_%1.%2").arg(++m_caseIndex).arg(container));
  opts["container"] = container;
  opts["videoCodec"] = video;
  opts["audioCodec"] = audio;
  opts["startTime"] = 0.0;
  opts["endTime"] = 0.5;
  opts["audioBitrateKbps"] = 192;
  return opts;
}

QString TestExtraFormats::nextOutput(const QString &container, const QString &tag) {
  return m_outDir->filePath(
      QStringLiteral("fmt_%1_%2.%3").arg(++m_caseIndex).arg(tag, container));
}

RunResult TestExtraFormats::runCase(const QVariantMap &opts) {
  RunResult result;
  result.output = opts.value(QStringLiteral("outputPath")).toString();
  result.args = m_service->buildTranscodeArgs(opts);
  result.process = FFChanTest::runProcess(FFChanTest::ffmpegBin(), result.args, 120000);
  return result;
}

void TestExtraFormats::listsAndCapabilities() {
  const QStringList containers = m_service->availableContainers();
  for (const QString &container :
       {QStringLiteral("rmvb"), QStringLiteral("m1v"), QStringLiteral("m3u8"),
        QStringLiteral("m3u"), QStringLiteral("spx"), QStringLiteral("dts")}) {
    QVERIFY2(containers.contains(container), qPrintable(container));
  }

  // RMVB shares RealMedia's codec set.
  QCOMPARE(optionIds(m_service->compatibleVideoCodecs(QStringLiteral("rmvb"))),
           optionIds(m_service->compatibleVideoCodecs(QStringLiteral("rm"))));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("rmvb"), QStringLiteral("rv20"), true));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("rmvb"), QStringLiteral("ac3"), false));

  const auto optionById = [](const QVariantList &options, const QString &id) {
    for (const QVariant &value : options) {
      const QVariantMap map = value.toMap();
      if (map.value(QStringLiteral("id")).toString() == id) return map;
    }
    return QVariantMap();
  };
  // Previously uncovered but muxer-valid combinations.
  const QVariantList aviVideo = m_service->compatibleVideoCodecs(QStringLiteral("avi"));
  QVERIFY(optionById(aviVideo, QStringLiteral("rpza")).value(QStringLiteral("uncommon")).toBool());
  QVERIFY(optionById(aviVideo, QStringLiteral("svq1")).value(QStringLiteral("uncommon")).toBool());
  const QVariantList mkvVideo = m_service->compatibleVideoCodecs(QStringLiteral("mkv"));
  QVERIFY(!optionById(mkvVideo, QStringLiteral("cinepak")).isEmpty());
  QVERIFY(!optionById(mkvVideo, QStringLiteral("msvideo1")).isEmpty());
  QVERIFY(optionById(mkvVideo, QStringLiteral("cinepak")).value(QStringLiteral("uncommon")).toBool());
  QVERIFY(!optionById(mkvVideo, QStringLiteral("libx264")).value(QStringLiteral("uncommon")).toBool());
  QVERIFY(!optionById(m_service->compatibleVideoCodecs(QStringLiteral("mxf")),
                      QStringLiteral("dvvideo")).isEmpty());
  QVERIFY(optionById(m_service->compatibleAudioCodecs(QStringLiteral("wav")),
                     QStringLiteral("mp2")).value(QStringLiteral("uncommon")).toBool());
  QCOMPARE(optionById(m_service->compatibleAudioCodecs(QStringLiteral("mpg")),
                      QStringLiteral("mp2")).value(QStringLiteral("uncommon")).toBool(),
           false);
  const QVariantList mp4Audio = m_service->compatibleAudioCodecs(QStringLiteral("mp4"));
  QVERIFY(optionById(mp4Audio, QStringLiteral("libopus")).value(QStringLiteral("uncommon")).toBool());
  QVERIFY(optionById(mp4Audio, QStringLiteral("libmp3lame")).value(QStringLiteral("uncommon")).toBool());
  QVERIFY(optionById(mp4Audio, QStringLiteral("pcm_s16le")).value(QStringLiteral("uncommon")).toBool());
  QVERIFY(!optionById(mp4Audio, QStringLiteral("aac")).value(QStringLiteral("uncommon")).toBool());
  QVERIFY(m_service->isUncommonContainer(QStringLiteral("rmvb")));
  QVERIFY(m_service->isUncommonContainer(QStringLiteral("mp2")));
  QVERIFY(!m_service->isUncommonContainer(QStringLiteral("mp4")));
  QVERIFY(!m_service->isUncommonContainer(QStringLiteral("mkv")));
  QVERIFY(!m_service->isUncommonContainer(QStringLiteral("m3u8")));
  QVERIFY(!m_service->isUncommonContainer(QStringLiteral("m3u")));
  for (const QString &container :
       {QStringLiteral("ac3"), QStringLiteral("aiff"), QStringLiteral("mka"),
        QStringLiteral("wma")}) {
    QVERIFY2(m_service->isUncommonContainer(container), qPrintable(container));
  }
  {
    QVariantMap defaultRate = baseOpts(QStringLiteral("mp4"), QStringLiteral("libx264"),
                                       QStringLiteral("aac"));
    const QStringList args = m_service->buildTranscodeArgs(defaultRate);
    QVERIFY2(args.contains(QStringLiteral("-b:v")), "default must use target bitrate");
    QVERIFY2(!args.contains(QStringLiteral("-crf")), "default must not use CRF");
  }

  // H.263 baseline in the containers whose muxers accept it.
  for (const QString &container :
       {QStringLiteral("3gp"), QStringLiteral("avi"), QStringLiteral("mov"),
        QStringLiteral("mkv")}) {
    QVERIFY2(optionIds(m_service->compatibleVideoCodecs(container))
                 .contains(QStringLiteral("h263")),
             qPrintable(container));
  }
  const QVariantMap h263Cap = m_service->videoCodecCapabilities(QStringLiteral("h263"));
  QCOMPARE(h263Cap.value(QStringLiteral("supportsRateControl")).toBool(), true);
  QCOMPARE(h263Cap.value(QStringLiteral("supportsCrf")).toBool(), false);
  QVERIFY(h263Cap.value(QStringLiteral("pixFmts")).toStringList().contains(
      QStringLiteral("yuv420p")));

  // Speex / DTS raw audio containers.
  QVERIFY(optionIds(m_service->compatibleAudioCodecs(QStringLiteral("spx")))
              .contains(QStringLiteral("libspeex")));
  QVERIFY(optionIds(m_service->compatibleAudioCodecs(QStringLiteral("dts")))
              .contains(QStringLiteral("dca")));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("spx"), QStringLiteral("speex"), false));
  QVERIFY(m_service->canStreamCopy(QStringLiteral("dts"), QStringLiteral("dts"), false));

  // Raw MPEG-1 Part 2 video.
  QVERIFY(optionIds(m_service->compatibleVideoCodecs(QStringLiteral("m1v")))
              .contains(QStringLiteral("mpeg1video")));
  QCOMPARE(optionIds(m_service->compatibleAudioCodecs(QStringLiteral("m1v"))),
           QStringList{QStringLiteral("none")});
  QVERIFY(m_service->canStreamCopy(QStringLiteral("m1v"),
                                   QStringLiteral("mpeg1video"), true));

  // HLS containers.
  for (const QString &container : {QStringLiteral("m3u8"), QStringLiteral("m3u")}) {
    QVERIFY(optionIds(m_service->compatibleVideoCodecs(container))
                .contains(QStringLiteral("libx264")));
    QVERIFY(optionIds(m_service->compatibleAudioCodecs(container))
                .contains(QStringLiteral("aac")));
    QVERIFY(m_service->canStreamCopy(container, QStringLiteral("h264"), true));
    QVERIFY(m_service->canStreamCopy(container, QStringLiteral("aac"), false));
  }
}

void TestExtraFormats::rmvbRealEncode() {
  QVariantMap opts = baseOpts(QStringLiteral("rmvb"), QStringLiteral("rv20"),
                              QStringLiteral("ac3"));
  opts["outputPath"] = nextOutput(QStringLiteral("rmvb"), QStringLiteral("rv20"));
  const RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QVERIFY2(result.args.contains(QStringLiteral("-f")) &&
               result.args.contains(QStringLiteral("rm")),
           "RMVB output must force the RealMedia muxer (-f rm)");
  const ProbeData info = probeFile(result.output);
  QVERIFY(info.parsed);
  QCOMPARE(videoCodec(info), QStringLiteral("rv20"));
  QCOMPARE(audioCodec(info), QStringLiteral("ac3"));
  QVERIFY2(info.format.value(QStringLiteral("format_name")).toString().contains(
               QStringLiteral("rm")),
           qPrintable(info.format.value(QStringLiteral("format_name")).toString()));
  QVERIFY2(decodesCleanly(result.output), "RMVB output contains decode errors");
  QFile::remove(result.output);
}

void TestExtraFormats::h263RealEncode() {
  struct Case {
    QString container;
    QString video;
    QString audio;
    int width;
    int height;
  };
  const QList<Case> cases{
      {QStringLiteral("3gp"), QStringLiteral("h263"), QStringLiteral("aac"), 322, 242},
      {QStringLiteral("mov"), QStringLiteral("h263"), QStringLiteral("aac"), 0, 0},
      {QStringLiteral("avi"), QStringLiteral("h263"), QStringLiteral("aac"), 0, 0},
      {QStringLiteral("mkv"), QStringLiteral("h263"), QStringLiteral("aac"), 0, 0},
  };
  QStringList failures;
  for (const Case &c : cases) {
    QVariantMap opts = baseOpts(c.container, c.video, c.audio);
    if (c.width > 0) opts["width"] = c.width;
    if (c.height > 0) opts["height"] = c.height;
    opts["outputPath"] = nextOutput(c.container, QStringLiteral("h263"));
    const RunResult result = runCase(opts);
    const QString label = QStringLiteral("%1/h263").arg(c.container);
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: %2").arg(label, failureText(result));
      QFile::remove(result.output);
      continue;
    }
    const ProbeData info = probeFile(result.output);
    if (!info.parsed || videoCodec(info) != QStringLiteral("h263")) {
      failures << QStringLiteral("%1: codec_name=%2 expected h263")
                      .arg(label, videoCodec(info));
    } else if (info.video.value(QStringLiteral("width")).toInt() != 352 ||
               info.video.value(QStringLiteral("height")).toInt() != 288) {
      failures << QStringLiteral("%1: %2x%3 expected CIF 352x288")
                      .arg(label)
                      .arg(info.video.value(QStringLiteral("width")).toInt())
                      .arg(info.video.value(QStringLiteral("height")).toInt());
    } else if (!decodesCleanly(result.output)) {
      failures << QStringLiteral("%1: decode errors").arg(label);
    }
    QFile::remove(result.output);
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("H.263 encodes failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

void TestExtraFormats::speexRealEncode() {
  QVariantMap opts = baseOpts(QStringLiteral("spx"), QStringLiteral("none"),
                              QStringLiteral("libspeex"));
  opts["sampleRate"] = 48000;
  opts["channels"] = 6;
  opts["outputPath"] = nextOutput(QStringLiteral("spx"), QStringLiteral("wide"));
  const RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  {
    const ProbeData info = probeFile(result.output);
    QVERIFY(info.parsed);
    QCOMPARE(audioCodec(info), QStringLiteral("speex"));
    QCOMPARE(info.audio.value(QStringLiteral("sample_rate")).toString(),
             QStringLiteral("32000"));
    QCOMPARE(info.audio.value(QStringLiteral("channels")).toInt(), 2);
    QVERIFY2(decodesCleanly(result.output), "Speex output contains decode errors");
  }
  QFile::remove(result.output);
}

void TestExtraFormats::dtsRealEncode() {
  QVariantMap opts = baseOpts(QStringLiteral("dts"), QStringLiteral("none"),
                              QStringLiteral("dca"));
  opts["audioBitrateKbps"] = 192;   // mapped to the 384k DTS tier
  opts["sampleRate"] = 96000;       // mapped to 48000
  opts["channels"] = 8;             // mapped to 5.1
  opts["outputPath"] = nextOutput(QStringLiteral("dts"), QStringLiteral("dca"));
  const RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QCOMPARE(argValue(result.args, QStringLiteral("-b:a")), QStringLiteral("768k"));
  QVERIFY(result.args.contains(QStringLiteral("-strict")));
  {
    const ProbeData info = probeFile(result.output);
    QVERIFY(info.parsed);
    QCOMPARE(audioCodec(info), QStringLiteral("dts"));
    QCOMPARE(info.audio.value(QStringLiteral("sample_rate")).toString(),
             QStringLiteral("48000"));
    QCOMPARE(info.audio.value(QStringLiteral("channels")).toInt(), 6);
    QVERIFY2(decodesCleanly(result.output), "DTS output contains decode errors");
  }
  QFile::remove(result.output);
}

void TestExtraFormats::m1vRealEncode() {
  QVariantMap opts = baseOpts(QStringLiteral("m1v"), QStringLiteral("mpeg1video"),
                              QStringLiteral("none"));
  opts["outputPath"] = nextOutput(QStringLiteral("m1v"), QStringLiteral("mpeg1"));
  const RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  const ProbeData info = probeFile(result.output);
  QVERIFY(info.parsed);
  QCOMPARE(videoCodec(info), QStringLiteral("mpeg1video"));
  QVERIFY2(info.audio.isEmpty(), "raw m1v must not contain audio");
  QVERIFY2(decodesCleanly(result.output), "MPEG-1 output contains decode errors");
  QFile::remove(result.output);
}

void TestExtraFormats::expandedRetroMuxing() {
  struct Case {
    QString container;
    QString video;
    QString audio;
  };
  const QList<Case> cases{
      {QStringLiteral("avi"), QStringLiteral("rpza"), QStringLiteral("aac")},
      {QStringLiteral("avi"), QStringLiteral("svq1"), QStringLiteral("aac")},
      {QStringLiteral("mkv"), QStringLiteral("cinepak"), QStringLiteral("aac")},
      {QStringLiteral("mkv"), QStringLiteral("msvideo1"), QStringLiteral("aac")},
      {QStringLiteral("mkv"), QStringLiteral("rpza"), QStringLiteral("aac")},
      {QStringLiteral("mkv"), QStringLiteral("svq1"), QStringLiteral("aac")},
      {QStringLiteral("mxf"), QStringLiteral("dvvideo"), QStringLiteral("pcm_s16le")},
  };
  QStringList failures;
  for (const Case &c : cases) {
    QVariantMap opts = baseOpts(c.container, c.video, c.audio);
    opts["outputPath"] = nextOutput(c.container, c.video);
    const RunResult result = runCase(opts);
    const QString label = QStringLiteral("%1/%2").arg(c.container, c.video);
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: %2").arg(label, failureText(result));
      QFile::remove(result.output);
      continue;
    }
    const ProbeData info = probeFile(result.output);
    if (!info.parsed || videoCodec(info) != c.video) {
      failures << QStringLiteral("%1: codec_name=%2 expected %3")
                      .arg(label, videoCodec(info), c.video);
    } else if (!decodesCleanly(result.output)) {
      failures << QStringLiteral("%1: decode errors").arg(label);
    }
    QFile::remove(result.output);
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("expanded retro muxing failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

void TestExtraFormats::mp4LegacyCodecs() {
  struct Case {
    QString video;
    QString audio;
  };
  const QList<Case> cases{
      {QStringLiteral("mpeg1video"), QStringLiteral("aac")},
      {QStringLiteral("mpeg2video"), QStringLiteral("aac")},
      {QStringLiteral("mjpeg"), QStringLiteral("aac")},
      {QStringLiteral("libx264"), QStringLiteral("libvorbis")},
      {QStringLiteral("libx264"), QStringLiteral("dca")},
      {QStringLiteral("libx264"), QStringLiteral("pcm_s24le")},
  };
  QStringList failures;
  for (const Case &c : cases) {
    QVariantMap opts = baseOpts(QStringLiteral("mp4"), c.video, c.audio);
    opts["outputPath"] = nextOutput(QStringLiteral("mp4"),
                                    c.video + QStringLiteral("_") + c.audio);
    if (c.audio == QStringLiteral("dca")) opts["audioBitrateKbps"] = 768;
    const RunResult result = runCase(opts);
    const QString label = QStringLiteral("mp4/%1+%2").arg(c.video, c.audio);
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: %2").arg(label, failureText(result));
      QFile::remove(result.output);
      continue;
    }
    const ProbeData info = probeFile(result.output);
    const QString expectedVideo =
        c.video == QStringLiteral("libx264") ? QStringLiteral("h264") : c.video;
    const QString expectedAudio =
        c.audio == QStringLiteral("dca") ? QStringLiteral("dts")
        : c.audio == QStringLiteral("libvorbis") ? QStringLiteral("vorbis")
                                                 : c.audio;
    if (!info.parsed || videoCodec(info) != expectedVideo ||
        audioCodec(info) != expectedAudio) {
      failures << QStringLiteral("%1: got %2/%3 expected %4/%5")
                      .arg(label, videoCodec(info), audioCodec(info), expectedVideo,
                           expectedAudio);
    } else if (!decodesCleanly(result.output)) {
      failures << QStringLiteral("%1: decode errors").arg(label);
    }
    QFile::remove(result.output);
  }

  const QVariantList mp4Video = m_service->compatibleVideoCodecs(QStringLiteral("mp4"));
  const auto hasUncommon = [](const QVariantList &options, const QString &id) {
    for (const QVariant &value : options) {
      const QVariantMap map = value.toMap();
      if (map.value(QStringLiteral("id")).toString() == id) {
        return map.value(QStringLiteral("uncommon")).toBool();
      }
    }
    return false;
  };
  QVERIFY(hasUncommon(mp4Video, QStringLiteral("mpeg1video")));
  QVERIFY(hasUncommon(mp4Video, QStringLiteral("mpeg2video")));
  QVERIFY(hasUncommon(mp4Video, QStringLiteral("mjpeg")));
  QVERIFY(hasUncommon(m_service->compatibleAudioCodecs(QStringLiteral("mp4")),
                      QStringLiteral("libvorbis")));
  // The MP3 elementary-stream muxer only accepts a single MP3 stream.
  QVERIFY(!optionIds(m_service->compatibleAudioCodecs(QStringLiteral("mp3")))
               .contains(QStringLiteral("mp2")));
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("MP4 legacy codecs failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

void TestExtraFormats::hlsRealEncode() {
  struct Case {
    QString container;
  };
  const QList<Case> cases{{QStringLiteral("m3u8")}, {QStringLiteral("m3u")}};
  QStringList failures;
  for (const Case &c : cases) {
    QVariantMap opts = baseOpts(c.container, QStringLiteral("libx264"),
                                QStringLiteral("aac"));
    opts["endTime"] = 1.5;
    const QString stem = m_outDir->filePath(
        QStringLiteral("hls_%1.%2").arg(++m_caseIndex).arg(c.container));
    opts["outputPath"] = stem;
    const RunResult result = runCase(opts);
    const QString label = c.container;
    if (!result.process.ok()) {
      failures << QStringLiteral("%1: %2").arg(label, failureText(result));
      continue;
    }
    if (argValue(result.args, QStringLiteral("-f")) != QStringLiteral("hls")) {
      failures << QStringLiteral("%1: missing -f hls").arg(label);
    }
    if (argValue(result.args, QStringLiteral("-hls_segment_filename")).isEmpty()) {
      failures << QStringLiteral("%1: missing segment template").arg(label);
    }
    if (!QFileInfo::exists(stem) || QFileInfo(stem).size() == 0) {
      failures << QStringLiteral("%1: playlist was not written").arg(label);
    }
    const ProbeData info = probeFile(stem);
    if (!info.parsed || videoCodec(info) != QStringLiteral("h264") ||
        audioCodec(info) != QStringLiteral("aac")) {
      failures << QStringLiteral("%1: playlist probe did not report h264/aac").arg(label);
    } else if (!decodesCleanly(stem)) {
      failures << QStringLiteral("%1: HLS playlist/segments contain decode errors")
                      .arg(label);
    }
    // Remove playlist + generated segments.
    const QFileInfo fi(stem);
    const QDir dir = fi.dir();
    for (const QString &name :
         dir.entryList({fi.completeBaseName() + QStringLiteral("_*.ts")}, QDir::Files)) {
      QFile::remove(dir.filePath(name));
    }
    QFile::remove(stem);
  }

  // Stream copy into HLS must work for an H.264/AAC source.
  QVariantMap copyOpts;
  copyOpts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString copyOut = m_outDir->filePath(QStringLiteral("hls_copy.m3u8"));
  copyOpts["outputPath"] = copyOut;
  copyOpts["container"] = QStringLiteral("m3u8");
  copyOpts["videoCodec"] = QStringLiteral("copy");
  copyOpts["audioCodec"] = QStringLiteral("copy");
  copyOpts["startTime"] = 0.0;
  copyOpts["endTime"] = 1.5;
  const QStringList copyArgs = m_service->buildTranscodeArgs(copyOpts);
  const auto copyResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), copyArgs, 120000);
  if (!copyResult.ok()) {
    failures << QStringLiteral("m3u8 copy: %1").arg(stderrSummary(copyResult));
  }
  const QFileInfo copyFi(copyOut);
  for (const QString &name : copyFi.dir().entryList(
           {copyFi.completeBaseName() + QStringLiteral("_*.ts")}, QDir::Files)) {
    QFile::remove(copyFi.dir().filePath(name));
  }
  QFile::remove(copyOut);

  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("HLS encodes failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

void TestExtraFormats::hlsSegmentOptions() {
  QVariantMap opts = baseOpts(QStringLiteral("m3u8"), QStringLiteral("libx264"),
                              QStringLiteral("aac"));
  opts["endTime"] = 4.0;
  opts["hlsTime"] = 1;
  opts["hlsListSize"] = 2;
  opts["hlsSegmentType"] = QStringLiteral("fmp4");
  const QString playlist = m_outDir->filePath(QStringLiteral("hls_opts.m3u8"));
  opts["outputPath"] = playlist;
  const RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QCOMPARE(argValue(result.args, QStringLiteral("-hls_time")), QStringLiteral("1"));
  QCOMPARE(argValue(result.args, QStringLiteral("-hls_list_size")), QStringLiteral("2"));
  QCOMPARE(argValue(result.args, QStringLiteral("-hls_segment_type")), QStringLiteral("fmp4"));
  QVERIFY2(result.args.contains(QStringLiteral("-force_key_frames")),
           "HLS should force keyframes at segment boundaries");
  QVERIFY(QFileInfo::exists(playlist));
  const QFileInfo fi(playlist);
  const QDir dir = fi.dir();
  const QStringList segments =
      dir.entryList({fi.completeBaseName() + QStringLiteral("_*.m4s")}, QDir::Files);
  QVERIFY2(!segments.isEmpty(), "fMP4 HLS should emit .m4s segments");
  QVERIFY2(QFileInfo::exists(dir.filePath(fi.completeBaseName() +
                                          QStringLiteral("_init.mp4"))),
           "fMP4 HLS should emit an init segment");
  QVERIFY2(decodesCleanly(playlist), "HLS playlist should decode cleanly");

  for (const QString &name :
       dir.entryList({fi.completeBaseName() + QStringLiteral("_*")}, QDir::Files)) {
    QFile::remove(dir.filePath(name));
  }
  QFile::remove(playlist);
}

void TestExtraFormats::subtitleSupport() {
  const QString subtitle = m_outDir->filePath(QStringLiteral("字幕 test.srt"));
  {
    QFile file(subtitle);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("1\n00:00:00,000 --> 00:00:01,500\nFFChan subtitle\n");
  }
  QVERIFY(m_service->softSubtitleSupported(QStringLiteral("mp4")));
  QVERIFY(m_service->softSubtitleSupported(QStringLiteral("mkv")));
  QVERIFY(m_service->softSubtitleSupported(QStringLiteral("webm")));
  QVERIFY(!m_service->softSubtitleSupported(QStringLiteral("avi")));
  QVERIFY(!m_service->softSubtitleSupported(QStringLiteral("ts")));

  // Soft subtitle: MP4 mov_text + language metadata.
  QVariantMap opts = baseOpts(QStringLiteral("mp4"), QStringLiteral("libx264"),
                              QStringLiteral("aac"));
  opts["subtitlePath"] = subtitle;
  opts["subtitleMode"] = QStringLiteral("soft");
  opts["subtitleLanguage"] = QStringLiteral("chi");
  opts["outputPath"] = m_outDir->filePath(QStringLiteral("sub_soft.mp4"));
  RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QCOMPARE(argValue(result.args, QStringLiteral("-c:s")), QStringLiteral("mov_text"));
  QCOMPARE(argValue(result.args, QStringLiteral("-metadata:s:s:0")),
           QStringLiteral("language=chi"));
  {
    const ProbeData info = probeFile(result.output);
    QVERIFY(info.parsed);
    QCOMPARE(info.subtitle.value(QStringLiteral("codec_name")).toString(),
             QStringLiteral("mov_text"));
    QCOMPARE(info.subtitle.value(QStringLiteral("tags")).toObject()
                 .value(QStringLiteral("language")).toString(),
             QStringLiteral("chi"));
    QVERIFY2(decodesCleanly(result.output), "soft-subtitle MP4 has decode errors");
  }
  QFile::remove(result.output);

  // Soft subtitle: MKV srt.
  opts = baseOpts(QStringLiteral("mkv"), QStringLiteral("libx264"), QStringLiteral("aac"));
  opts["subtitlePath"] = subtitle;
  opts["subtitleMode"] = QStringLiteral("soft");
  opts["outputPath"] = m_outDir->filePath(QStringLiteral("sub_soft.mkv"));
  result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  {
    const ProbeData info = probeFile(result.output);
    QCOMPARE(info.subtitle.value(QStringLiteral("codec_name")).toString(),
             QStringLiteral("subrip"));
  }
  QFile::remove(result.output);

  // Burn-in: font/size style is rendered into the picture; no subtitle stream.
  opts = baseOpts(QStringLiteral("mp4"), QStringLiteral("libx264"),
                  QStringLiteral("aac"));
  opts["subtitlePath"] = subtitle;
  opts["subtitleMode"] = QStringLiteral("burn");
  opts["subtitleFont"] = QStringLiteral("DejaVu Sans");
  opts["subtitleFontSize"] = 32;
  opts["outputPath"] = m_outDir->filePath(QStringLiteral("sub_burn.mp4"));
  result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QVERIFY2(result.args.join(QLatin1Char(' ')).contains(QStringLiteral("subtitles=filename=")),
           "burn-in filter missing");
  QVERIFY2(result.args.join(QLatin1Char(' ')).contains(
               QStringLiteral("FontName=DejaVu Sans,FontSize=32")),
           "burn-in font/size style missing");
  {
    const ProbeData info = probeFile(result.output);
    QVERIFY(info.parsed);
    QVERIFY2(info.subtitle.isEmpty(), "burn-in must not create a subtitle stream");
    QVERIFY2(decodesCleanly(result.output), "burn-in MP4 has decode errors");
  }
  QFile::remove(result.output);

  // Sidecar: copy the subtitle next to the output, no muxing/burning.
  {
    const QString sidecarOutput = m_outDir->filePath(QStringLiteral("sidecar.mp4"));
    QVERIFY(m_service->writeSubtitleSidecar(sidecarOutput, subtitle, QStringLiteral("chi")));
    const QString sidecarFile = m_outDir->filePath(QStringLiteral("sidecar.chi.srt"));
    QVERIFY2(QFileInfo::exists(sidecarFile), "sidecar subtitle was not created");
    QFile sidecar(sidecarFile);
    QVERIFY(sidecar.open(QIODevice::ReadOnly));
    QVERIFY(QString::fromUtf8(sidecar.readAll()).contains(QStringLiteral("FFChan subtitle")));
    sidecar.close();
    QFile::remove(sidecarFile);
    opts["subtitlePath"] = subtitle;
    opts["subtitleMode"] = QStringLiteral("sidecar");
    opts["outputPath"] = sidecarOutput;
    const QStringList sidecarArgs = m_service->buildTranscodeArgs(opts);
    QVERIFY(!sidecarArgs.contains(QStringLiteral("-c:s")));
    QVERIFY(!sidecarArgs.join(QLatin1Char(' ')).contains(QStringLiteral("subtitles=")));
    QVERIFY(!sidecarArgs.contains(subtitle));
  }

  // Empty font + language selects a sensible CJK/Latin fallback.
  opts["subtitleFont"] = QString();
  opts["subtitleLanguage"] = QStringLiteral("chi");
  opts["subtitleMode"] = QStringLiteral("burn");
  opts["outputPath"] = m_outDir->filePath(QStringLiteral("sub_burn_font.mp4"));
  {
    const QStringList args = m_service->buildTranscodeArgs(opts);
    QVERIFY2(args.join(QLatin1Char(' ')).contains(
                 QStringLiteral("FontName=Noto Sans CJK SC")),
             "language fallback font missing");
  }

  // Soft subtitle on a container without a portable subtitle codec falls back
  // to burn-in instead of silently dropping the file.
  opts = baseOpts(QStringLiteral("avi"), QStringLiteral("mpeg4"),
                  QStringLiteral("libmp3lame"));
  opts["subtitlePath"] = subtitle;
  opts["subtitleMode"] = QStringLiteral("soft");
  opts["outputPath"] = m_outDir->filePath(QStringLiteral("sub_fallback.avi"));
  result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QVERIFY(result.args.join(QLatin1Char(' ')).contains(QStringLiteral("subtitles=filename=")));
  QVERIFY(!result.args.contains(QStringLiteral("-c:s")));
  QFile::remove(result.output);

  // HLS soft subtitle: master playlist must reference the WebVTT rendition.
  opts = baseOpts(QStringLiteral("m3u8"), QStringLiteral("libx264"),
                  QStringLiteral("aac"));
  opts["subtitlePath"] = subtitle;
  opts["subtitleMode"] = QStringLiteral("soft");
  opts["subtitleLanguage"] = QStringLiteral("chi");
  opts["endTime"] = 3.0;
  const QString master = m_outDir->filePath(QStringLiteral("sub_hls.m3u8"));
  opts["outputPath"] = master;
  result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QVERIFY2(result.args.contains(QStringLiteral("-master_pl_name")),
           "HLS soft subtitle master playlist missing");
  QVERIFY2(result.args.contains(QStringLiteral("-var_stream_map")),
           "HLS soft subtitle var_stream_map missing");
  QVERIFY(QFileInfo::exists(master));
  {
    QFile file(master);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString playlist = QString::fromUtf8(file.readAll());
    QVERIFY2(playlist.contains(QStringLiteral("#EXT-X-MEDIA:TYPE=SUBTITLES")),
             "master playlist has no subtitle rendition");
    QVERIFY2(playlist.contains(QStringLiteral("SUBTITLES=\"subs\"")),
             "master playlist has no SUBTITLES group reference");
    QVERIFY2(playlist.contains(QStringLiteral("#EXT-X-STREAM-INF")),
             "master playlist has no variant stream");
  }
  {
    const QFileInfo fi(master);
    const QDir dir = fi.dir();
    QVERIFY(!dir.entryList({fi.completeBaseName() + QStringLiteral("_*.m3u8")},
                           QDir::Files)
                 .isEmpty());
    QVERIFY(!dir.entryList({fi.completeBaseName() + QStringLiteral("_*.vtt")},
                           QDir::Files)
                 .isEmpty());
    for (const QString &name :
         dir.entryList({fi.completeBaseName() + QStringLiteral("_*")}, QDir::Files)) {
      QFile::remove(dir.filePath(name));
    }
  }
  QFile::remove(master);
  QFile::remove(subtitle);
}

void TestExtraFormats::hlsInputIsRecognized() {
  // Produce a tiny HLS playlist, then verify the input-side recognition.
  QVariantMap opts = baseOpts(QStringLiteral("m3u8"), QStringLiteral("libx264"),
                              QStringLiteral("aac"));
  opts["endTime"] = 1.0;
  const QString playlist = m_outDir->filePath(QStringLiteral("input_hls.m3u8"));
  opts["outputPath"] = playlist;
  const RunResult result = runCase(opts);
  QVERIFY2(result.process.ok(), qPrintable(failureText(result)));
  QVERIFY2(m_service->isMediaFile(playlist), "HLS .m3u8 must be recognized as media");
  const QVariantMap info = m_service->probeMedia(playlist);
  QCOMPARE(info.value(QStringLiteral("valid")).toBool(), true);
  QCOMPARE(info.value(QStringLiteral("hasVideo")).toBool(), true);
  QCOMPARE(info.value(QStringLiteral("videoCodec")).toString(), QStringLiteral("h264"));
  QVERIFY2(m_service->needsCompatProxy(playlist, info),
           "HLS should use the compatible-preview proxy");

  const QFileInfo fi(playlist);
  for (const QString &name : fi.dir().entryList(
           {fi.completeBaseName() + QStringLiteral("_*.ts")}, QDir::Files)) {
    QFile::remove(fi.dir().filePath(name));
  }
  QFile::remove(playlist);
}

QTEST_MAIN(TestExtraFormats)
#include "tst_extra_formats.moc"
