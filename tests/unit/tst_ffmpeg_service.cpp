// FFmpegService unit + real-media integration tests.
//
// The suite deliberately executes the real ffmpeg/ffprobe binaries shipped on
// the machine instead of only comparing argument strings: several hidden
// defects (encoder option mismatches, container/codec mismatches, duplicate
// completion signals, 10-bit compatibility proxy detection) only show up when
// the generated command line is actually run.
//
// Fixtures are produced by tests/fixtures/generate_fixtures.sh and exposed via
// FFCHAN_TEST_FIXTURES (see tests/support/ffchan_test.h).
#include "support/ffchan_test.h"

#include "app/Settings.h"
#include "services/AudioPreviewEngine.h"
#include "services/FFmpegService.h"

#include <QAudioDevice>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMediaDevices>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <csignal>
#include <limits>
#include <cstring>
#include <memory>
#include <utility>

#if defined(Q_OS_LINUX)
#include <sys/types.h>
#endif

using namespace FFChan;

namespace {

constexpr int kTaskTimeoutMs = 180000;

// ---------------------------------------------------------------------------
// Small helpers shared by the test slots
// ---------------------------------------------------------------------------

QString argValue(const QStringList &args, const QString &key) {
  const int i = args.indexOf(key);
  return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
}

QStringList argValues(const QStringList &args, const QString &key) {
  QStringList values;
  for (int i = 0; i + 1 < args.size(); ++i) {
    if (args.at(i) == key)
      values << args.at(i + 1);
  }
  return values;
}

QStringList optionIds(const QVariantList &options) {
  QStringList ids;
  for (const QVariant &option : options)
    ids << option.toMap().value("id").toString();
  return ids;
}

QVariantMap transcodeOpts(const QString &input, const QString &output,
                          const QString &container = QStringLiteral("mp4")) {
  QVariantMap opts;
  opts["inputPath"] = input;
  opts["outputPath"] = output;
  opts["container"] = container;
  opts["videoCodec"] = QStringLiteral("libx264");
  opts["audioCodec"] = QStringLiteral("aac");
  return opts;
}

struct MediaInfo {
  bool parsed = false;
  QJsonObject format;
  QJsonObject video;
  QJsonObject audio;
};

MediaInfo parseProbe(const QString &file) {
  MediaInfo info;
  const QByteArray json = FFChanTest::probeJson(file);
  if (json.isEmpty())
    return info;
  const QJsonObject root = QJsonDocument::fromJson(json).object();
  if (root.isEmpty())
    return info;
  info.parsed = true;
  info.format = root.value("format").toObject();
  const QJsonArray streams = root.value("streams").toArray();
  for (const QJsonValue &value : streams) {
    const QJsonObject stream = value.toObject();
    const QString type = stream.value("codec_type").toString();
    if (type == QStringLiteral("video") && info.video.isEmpty())
      info.video = stream;
    else if (type == QStringLiteral("audio") && info.audio.isEmpty())
      info.audio = stream;
  }
  return info;
}

double formatDuration(const MediaInfo &info) { return info.format.value("duration").toString().toDouble(); }

bool decodesCleanly(const QString &file) {
  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(),
                                             {QStringLiteral("-hide_banner"), QStringLiteral("-v"),
                                              QStringLiteral("error"), QStringLiteral("-i"), file, QStringLiteral("-f"),
                                              QStringLiteral("null"), QStringLiteral("-")});
  return result.ok();
}

// Mean luma of the first decoded frame (0-255), used to prove that a
// synthesized picture track really is black instead of, say, green.
double meanLumaOfFirstFrame(const QString &file) {
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"), file,
       QStringLiteral("-frames:v"), QStringLiteral("1"), QStringLiteral("-f"), QStringLiteral("rawvideo"),
       QStringLiteral("-pix_fmt"), QStringLiteral("gray"), QStringLiteral("-")},
      60000);
  if (!result.ok() || result.out.isEmpty())
    return -1.0;
  qint64 sum = 0;
  for (char raw : result.out)
    sum += static_cast<unsigned char>(raw);
  return static_cast<double>(sum) / static_cast<double>(result.out.size());
}

// Peak sample level reported by ffmpeg's volumedetect filter (-999 dB = -inf).
double peakVolumeDb(const QString &file) {
  const auto result =
      FFChanTest::runProcess(FFChanTest::ffmpegBin(),
                             {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("info"),
                              QStringLiteral("-i"), file, QStringLiteral("-af"), QStringLiteral("volumedetect"),
                              QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")},
                             60000);
  for (const QString &line : result.stderrText().split('\n')) {
    if (!line.contains(QStringLiteral("max_volume:")))
      continue;
    const QString value = line.section(QLatin1Char(':'), 1).trimmed();
    if (value.contains(QStringLiteral("inf")))
      return -999.0;
    return value.section(QLatin1Char(' '), 0, 0).toDouble();
  }
  return std::numeric_limits<double>::quiet_NaN();
}

QString stderrSummary(const FFChanTest::ProcessResult &result, int maxLines = 2) {
  const QStringList lines = result.stderrText().split('\n', Qt::SkipEmptyParts);
  QStringList picked;
  for (const QString &raw : lines) {
    const QString line = raw.trimmed();
    if (line.contains(QStringLiteral("rror")) || line.contains(QStringLiteral("Could not")) ||
        line.contains(QStringLiteral("Invalid")) || line.contains(QStringLiteral("not supported")) ||
        line.contains(QStringLiteral("unsupported")) || line.contains(QStringLiteral("ailed")) ||
        line.contains(QStringLiteral("not supported in container"))) {
      picked << line;
      if (picked.size() >= maxLines)
        break;
    }
  }
  if (picked.isEmpty()) {
    return lines.isEmpty() ? QStringLiteral("<no stderr>") : lines.last().trimmed();
  }
  return picked.join(QStringLiteral(" | "));
}

QStringList cancelledStatuses(const QSignalSpy &spy) {
  QStringList statuses;
  for (int i = 0; i < spy.count(); ++i)
    statuses << spy.at(i).at(1).toString();
  return statuses;
}

QStringList localGpuVendors() {
  QStringList vendors;
#if defined(Q_OS_LINUX)
  const QDir drm(QStringLiteral("/sys/class/drm"));
  const QStringList cards = drm.entryList(QStringList{QStringLiteral("card*")}, QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QString &card : cards) {
    if (card.contains(QLatin1Char('-')))
      continue; // skip connector entries
    QFile vendorFile(drm.filePath(card + QStringLiteral("/device/vendor")));
    if (!vendorFile.open(QIODevice::ReadOnly))
      continue;
    const QString hex = QString::fromUtf8(vendorFile.readAll()).trimmed().toLower();
    if (hex == QStringLiteral("0x1002") && !vendors.contains(QStringLiteral("AMD")))
      vendors << QStringLiteral("AMD");
    else if (hex == QStringLiteral("0x10de") && !vendors.contains(QStringLiteral("NVIDIA")))
      vendors << QStringLiteral("NVIDIA");
    else if (hex == QStringLiteral("0x8086") && !vendors.contains(QStringLiteral("Intel")))
      vendors << QStringLiteral("Intel");
  }
#else
  Q_UNUSED(vendors);
#endif
  return vendors;
}

bool vaapiEncoderUsable(const QString &encoder, const QString &device = QStringLiteral("/dev/dri/renderD128")) {
#if defined(Q_OS_LINUX)
  if (!QFileInfo::exists(device))
    return false;
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-vaapi_device"),
       device, QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("color=black:s=256x256:d=0.05"), QStringLiteral("-vf"), QStringLiteral("format=nv12,hwupload"),
       QStringLiteral("-c:v"), encoder, QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")});
  return result.ok();
#else
  Q_UNUSED(encoder);
  Q_UNUSED(device);
  return false;
#endif
}

// Matroska stores the optional SegmentInfo Duration as a float64 in
// milliseconds.  Zeroing it lets us exercise probeMedia()'s fallback to the
// per-stream DURATION tag without forging an invalid container.
bool zeroMatroskaSegmentDuration(const QString &source, const QString &dest) {
  QFile in(source);
  if (!in.open(QIODevice::ReadOnly))
    return false;
  QByteArray data = in.readAll();
  in.close();

  const QByteArray needle = QByteArray::fromHex("448988");
  bool patched = false;
  int from = 0;
  while (true) {
    const int pos = data.indexOf(needle, from);
    if (pos < 0 || pos + 11 > data.size())
      break;
    quint64 bits = 0;
    for (int i = 0; i < 8; ++i) {
      bits = (bits << 8) | static_cast<quint8>(static_cast<unsigned char>(data.at(pos + 3 + i)));
    }
    double value = 0.0;
    std::memcpy(&value, &bits, sizeof(double));
    if (value > 0.1 && value < 1.0e7) {
      for (int i = 0; i < 8; ++i)
        data[pos + 3 + i] = '\0';
      patched = true;
      break;
    }
    from = pos + 3;
  }
  if (!patched)
    return false;

  QFile out(dest);
  if (!out.open(QIODevice::WriteOnly))
    return false;
  return out.write(data) == data.size();
}

bool executableExists(const QString &program) {
  if (program.contains(QLatin1Char('/')))
    return QFileInfo(program).isExecutable();
  return !QStandardPaths::findExecutable(program).isEmpty();
}

#if defined(Q_OS_LINUX)
// Locates the ffmpeg child by a unique argument (the temporary output path).
// Used to inject a hard SIGKILL, i.e. what the OOM killer does to a runaway
// encoder, so the crash-completion path can be exercised deterministically.
qint64 findFfmpegPidForArgument(const QString &needle) {
  const QDir proc(QStringLiteral("/proc"));
  const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QString &entry : entries) {
    bool isPid = false;
    const qint64 pid = entry.toLongLong(&isPid);
    if (!isPid)
      continue;
    QFile cmdline(proc.filePath(entry + QStringLiteral("/cmdline")));
    if (!cmdline.open(QIODevice::ReadOnly))
      continue;
    const QByteArray data = cmdline.readAll();
    if (!data.contains(needle.toUtf8()))
      continue;
    if (!data.contains("ffmpeg"))
      continue;
    return pid;
  }
  return -1;
}
#endif

// Restores a global setting even when a QVERIFY inside the test bails out, so
// one failing regression cannot poison the following slots.
class SettingRestorer {
public:
  explicit SettingRestorer(QString key) : m_key(std::move(key)), m_value(getSetting(m_key)) {}
  ~SettingRestorer() { setSetting(m_key, m_value); }
  SettingRestorer(const SettingRestorer &) = delete;
  SettingRestorer &operator=(const SettingRestorer &) = delete;

private:
  QString m_key;
  QString m_value;
};

QString writeTextFile(const QString &path, const QString &text) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    return QString();
  file.write(text.toUtf8());
  file.close();
  return path;
}

// Filename token from a `subtitles=filename='…'` filter.
QString subtitlesFilterFilename(const QString &vfilter) {
  const QString marker = QStringLiteral("filename='");
  const int start = vfilter.indexOf(marker);
  if (start < 0)
    return QString();
  const int from = start + marker.size();
  const int end = vfilter.indexOf(QLatin1Char('\''), from);
  if (end < 0)
    return QString();
  return vfilter.mid(from, end - from);
}

// Peak luma of the frame at `sec` (255 means white subtitle text is present,
// 0 means a pure-black picture with no text).
int maxLumaAt(const QString &file, double sec) {
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-ss"),
       QString::number(sec, 'f', 3), QStringLiteral("-i"), file, QStringLiteral("-frames:v"), QStringLiteral("1"),
       QStringLiteral("-f"), QStringLiteral("rawvideo"), QStringLiteral("-pix_fmt"), QStringLiteral("gray"),
       QStringLiteral("-")},
      60000);
  if (!result.ok() || result.out.isEmpty())
    return -1;
  int peak = 0;
  for (const char raw : result.out) {
    peak = qMax(peak, static_cast<int>(static_cast<unsigned char>(raw)));
  }
  return peak;
}

QStringList subtitlePacketPts(const QString &file) {
  const auto result =
      FFChanTest::runProcess(FFChanTest::ffprobeBin(),
                             {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-select_streams"),
                              QStringLiteral("s"), QStringLiteral("-show_entries"), QStringLiteral("packet=pts_time"),
                              QStringLiteral("-of"), QStringLiteral("csv=p=0"), file},
                             30000);
  QStringList out;
  const QStringList lines = result.stdoutText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  for (const QString &line : lines) {
    const QString value = line.section(QLatin1Char(','), 0, 0).trimmed();
    if (!value.isEmpty())
      out << value;
  }
  return out;
}

// Every value following `key` (e.g. all `-metadata:s:s:0` entries), so a test
// can prove that language and title are both written for the same stream.
QStringList keyedValues(const QStringList &args, const QString &key) {
  QStringList values;
  for (int i = 0; i + 1 < args.size(); ++i) {
    if (args.at(i) == key)
      values << args.at(i + 1);
  }
  return values;
}

// `force_style='…'` bodies from one -vf graph, in filter order.
QStringList forceStyleBodies(const QString &vfilter) {
  QStringList styles;
  const QRegularExpression re(QStringLiteral("force_style='([^']*)'"));
  auto it = re.globalMatch(vfilter);
  while (it.hasNext())
    styles << it.next().captured(1);
  return styles;
}

// Two embedded subtitle tracks (chi default / eng forced) inside a Matroska
// clip, used by the probe, cue-parse and embedded burn/soft tests.
bool generateEmbeddedSubtitleClip(const QString &outPath, const QString &chiSrt, const QString &engSrt,
                                  double seconds = 1.5) {
  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(),
                                             {QStringLiteral("-y"),
                                              QStringLiteral("-hide_banner"),
                                              QStringLiteral("-v"),
                                              QStringLiteral("error"),
                                              QStringLiteral("-f"),
                                              QStringLiteral("lavfi"),
                                              QStringLiteral("-i"),
                                              QStringLiteral("color=c=black:s=320x240:r=25:d=%1").arg(seconds),
                                              QStringLiteral("-f"),
                                              QStringLiteral("lavfi"),
                                              QStringLiteral("-i"),
                                              QStringLiteral("sine=r=48000:duration=%1").arg(seconds),
                                              QStringLiteral("-i"),
                                              chiSrt,
                                              QStringLiteral("-i"),
                                              engSrt,
                                              QStringLiteral("-map"),
                                              QStringLiteral("0:v"),
                                              QStringLiteral("-map"),
                                              QStringLiteral("1:a"),
                                              QStringLiteral("-map"),
                                              QStringLiteral("2:s"),
                                              QStringLiteral("-map"),
                                              QStringLiteral("3:s"),
                                              QStringLiteral("-c:v"),
                                              QStringLiteral("libx264"),
                                              QStringLiteral("-preset"),
                                              QStringLiteral("ultrafast"),
                                              QStringLiteral("-pix_fmt"),
                                              QStringLiteral("yuv420p"),
                                              QStringLiteral("-c:a"),
                                              QStringLiteral("aac"),
                                              QStringLiteral("-c:s"),
                                              QStringLiteral("srt"),
                                              QStringLiteral("-metadata:s:s:0"),
                                              QStringLiteral("language=chi"),
                                              QStringLiteral("-metadata:s:s:0"),
                                              QStringLiteral("title=Chinese"),
                                              QStringLiteral("-metadata:s:s:1"),
                                              QStringLiteral("language=eng"),
                                              QStringLiteral("-metadata:s:s:1"),
                                              QStringLiteral("title=English"),
                                              QStringLiteral("-disposition:s:0"),
                                              QStringLiteral("default"),
                                              QStringLiteral("-disposition:s:1"),
                                              QStringLiteral("forced"),
                                              outPath},
                                             60000);
  return result.ok() && QFileInfo::exists(outPath);
}

bool hasSubtitleStream(const QString &file) {
  const QByteArray json = FFChanTest::probeJson(file);
  // `-print_format json` pretty-prints, so the value is separated by a space.
  return json.contains("\"codec_type\": \"subtitle\"") || json.contains("\"codec_type\":\"subtitle\"");
}

// Solid-black clip with a tone: burn-in offset tests measure the frame luma, so
// the source must not contain any bright picture content of its own.
bool generateBlackClip(const QString &outPath, double seconds = 3.0, int width = 320, int height = 240, int fps = 25) {
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-y"),
       QStringLiteral("-hide_banner"),
       QStringLiteral("-v"),
       QStringLiteral("error"),
       QStringLiteral("-f"),
       QStringLiteral("lavfi"),
       QStringLiteral("-i"),
       QStringLiteral("color=c=black:s=%1x%2:r=%3:d=%4").arg(width).arg(height).arg(fps).arg(seconds),
       QStringLiteral("-f"),
       QStringLiteral("lavfi"),
       QStringLiteral("-i"),
       QStringLiteral("sine=r=48000:duration=%1").arg(seconds),
       QStringLiteral("-c:v"),
       QStringLiteral("libx264"),
       QStringLiteral("-preset"),
       QStringLiteral("ultrafast"),
       QStringLiteral("-pix_fmt"),
       QStringLiteral("yuv420p"),
       QStringLiteral("-c:a"),
       QStringLiteral("aac"),
       QStringLiteral("-shortest"),
       outPath},
      60000);
  return result.ok() && QFileInfo::exists(outPath);
}

// Tiny fake FFmpeg: answers the capability probes, optionally fails `-version`
// once a marker file exists (used to prove refreshVersion() clears the cache),
// and echoes its arguments otherwise (used by the shell round-trip test).
QString writeFakeFfmpeg(const QString &dir, const QString &name, const QString &breakMarker = QString(),
                        bool subtitlesFilter = true) {
  const QString path = QDir(dir).filePath(name);
  QString body = QStringLiteral(R"SH(#!/usr/bin/env bash
if [[ -n "__BREAK_MARKER__" && -f "__BREAK_MARKER__" ]]; then exit 1; fi
case "${1:-}" in
  -version)
    echo "ffmpeg version fake-media-regression"
    exit 0
    ;;
esac
case "$*" in
  *-encoders*)
    printf 'Encoders:\n'
    printf ' V..... = Video\n'
    printf ' A..... = Audio\n'
    printf ' ------\n'
    printf ' V..... libx264\n'
    printf ' A..... aac\n'
    exit 0
    ;;
esac
case "$*" in
  *-decoders*)
    printf 'Decoders:\n'
    printf ' V..... h264\n'
    exit 0
    ;;
esac
case "$*" in
  *-hwaccels*)
    printf 'Hardware acceleration methods:\n'
    exit 0
    ;;
esac
case "$*" in
  *-filters*)
    printf 'Filters:\n'
__SUBTITLES_FILTER_LINE__
    exit 0
    ;;
esac
for a in "$@"; do printf '%s\n' "$a"; done
exit 0
)SH");
  body.replace(QStringLiteral("__BREAK_MARKER__"), breakMarker);
  body.replace(QStringLiteral("__SUBTITLES_FILTER_LINE__"),
               subtitlesFilter ? QStringLiteral("    printf ' T.. subtitles V->V Render text subtitles\\n'")
                               : QString());
  if (writeTextFile(path, body).isEmpty())
    return QString();
  QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup |
                                  QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
  return path;
}

// Runs `sh -c <command>` and returns its stdout lines.
QStringList runShellCapture(const QString &command) {
  QProcess sh;
  sh.start(QStringLiteral("sh"), {QStringLiteral("-c"), command});
  if (!sh.waitForFinished(30000)) {
    sh.kill();
    sh.waitForFinished(1000);
    return {};
  }
  return QString::fromUtf8(sh.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

} // namespace

class TestFFmpegService : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  // 1. Version / hardware detection
  void refreshVersion_reportsVersionAndProbePaths();
  void refreshVersion_detectsGpuVendorsFromSysfs();
  void refreshVersion_detectsUsableVaapiEncoders();
  void hwAccelModes_andActiveApi();
  void resolveHwEncoder_mapsFamilies();
  void activeHwApi_honorsSettingPreference();

  // 2. buildTranscodeArgs()
  void buildTranscodeArgs_rejectsMissingPaths();
  void buildTranscodeArgs_basicTranscode();
  void buildTranscodeArgs_startEndTrimming();
  void buildTranscodeArgs_audioOnlyContainer();
  void buildTranscodeArgs_copyMode();
  void buildTranscodeArgs_scaleModes_data();
  void buildTranscodeArgs_scaleModes();
  void buildTranscodeArgs_videoFilterChain();
  void buildTranscodeArgs_audioFilterChain();
  void buildTranscodeArgs_masterVolumeBottomStopIsMute();
  void buildTranscodeArgs_syntheticVideoForAudioOnlyInput();
  void buildTranscodeArgs_vaapiFlags();
  void buildTranscodeArgs_containerAndMetadataFlags();
  void buildTranscodeArgs_rateModePresetPixFmtAndExtraArgs();

  // 3. Real transcodes through startTask()
  void transcode_libx264_outputIsDecodable();
  void transcode_fullFilterChain_outputIsDecodable();
  void transcode_audioOnlyInputBecomesBlackVideo();
  void transcode_masterVolumeMuteProducesSilence();
  void transcode_vaapi_outputIsDecodable();
  void transcode_cancellationEmitsSingleFinishedSignal();
  void transcode_failureReportsFailed();
  void transcode_hardCrashEmitsSingleFinishedSignal();

  // 4. Frame extraction / batch frames / GIF
  void extractFrame_pngProducesImage();
  void extractFrame_qualityArguments_data();
  void extractFrame_qualityArguments();
  void batchFrames_writesRequestedFrames();
  void gif_exportProducesAnimatedGif();
  void gif_toVideoProducesDecodableMp4();

  // 5. probeMedia()
  void probeMedia_videoWithAudio();
  void probeMedia_missingAndAudioOnly();
  void probeMedia_readsRotationMetadata();
  void probeMedia_mkvDurationFallback();

  // 6. Compatibility proxy
  void needsCompatProxy_fixtureMatrix_data();
  void needsCompatProxy_fixtureMatrix();
  void needsCompatProxy_syntheticMatrix_data();
  void needsCompatProxy_syntheticMatrix();
  void needsCompatProxy_tenBitHevcPolicyNeedsDocAlignment();
  void prepareCompatProxy_transcodesYuv444ToSeekableH264();
  void prepareCompatProxy_exoticWmvWithAudio();
  void prepareCompatProxy_remuxesH264WithoutReencode();
  void prepareCompatProxy_invalidInputIsNoop();
  void prepareCompatProxy_unusableInfoReportsFailure();

  // 7. Preview clip / live mix
  void renderPreviewClip_videoWithFilters();
  void renderPreviewClip_audioOnly();
  void renderPreviewClip_invalidInputIsNoop();
  void liveMixAudio_invalidInputStaysInactive();
  void liveMixAudio_startsAndStopsWhenDeviceAvailable();

  // 8. Static matrices / helpers
  void canStreamCopy_matrix_data();
  void canStreamCopy_matrix();
  void canStreamCopy_falsePositivesAreReallyCopyable();
  void canStreamCopy_falseNegativesAreActuallyCopyable();
  void compatibleCodecMatrix_offeredCombinationsAreUsable();
  void codecLists_includeDetectedHwEncoders();
  void containers_areUniqueAndClassified();
  void formatTime_formats_data();
  void formatTime_formats();
  void suggestOutputPath_cases();
  void formatCommand_quotesSpaces();
  void mediaFileClassification_extensionAndProbeFallback();
  void staleTempFiles_cleanedOnStartup_butOwnPidPreserved();

  // 9. Round-3 P1/P2 regressions (subtitle burn, MXF, DNxHR, RV, paths, logs)
  void subtitleBurn_escapesHostileFilenames();
  void subtitleBurn_copyFallsBackToContainerCodec();
  void subtitleBurnAvailability_matchesFilterProbe();
  void subtitleTrim_offsetsBurnAndSoftPaths();
  // 9b. Subtitle overhaul: multi-track, embedded discovery, cues, constraints
  void subtitleTracks_softMultiTrackMappingAndMetadata();
  void subtitleTracks_legacyKeysMapIntoSingleTrack();
  void subtitleTracks_sidecarAndUnknownModeFallBackToNone();
  void subtitlePlan_reportsFallbacksAndLimits();
  void subtitleTracks_bilingualBurnFullStyle();
  void subtitleTracks_embeddedSoftAndBurnMapping();
  void probeSubtitleStreams_embeddedMkvTracks();
  void subtitleCues_parsesTextAndExtractsEmbeddedTracks();
  void codecSpecConstraints_matrix();
  void validateCombination_matrix();
  void apvOutput_isProbedAndAdvertised();
  void mxf_outputForces48k();
  void mxf_codecListExcludesVc2();
  void dnxhr_profileFollowsPixelFormat();
  void rv10_capsFrameSizeForHighBitrate();
  void activeHwApi_noneDisablesHardware();
  void filterAvailableCodecs_emptyCacheRejectsUnprobed();
  void refreshVersion_failureClearsCapabilityCache();
  void ffmpegPath_rejectsStaleCustomPath();
  void batchFramesPrefix_isSanitized();
  void formatCommand_isShellSafe();
  void appendLog_truncationKeepsUtf16Valid();
  void audioPreviewEngine_failedProcessReportsError();
  void cropValidation_clampsOversizeAndKeepsEvenDimensions();

private:
  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<FFmpegService> m_service;
};

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void TestFFmpegService::initTestCase() {
  QVERIFY2(QFileInfo::exists(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           qPrintable(
               QStringLiteral("Missing fixtures at %1 — run ctest -R fixtures_setup").arg(FFChanTest::fixturesDir())));
  QVERIFY2(executableExists(FFChanTest::ffmpegBin()),
           qPrintable(QStringLiteral("ffmpeg not runnable: %1").arg(FFChanTest::ffmpegBin())));

  // Isolate QSettings from the developer's real ~/.config so the tests are
  // deterministic and never mutate the user's configuration.
  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("FFmpegServiceTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));

  m_service = std::make_unique<FFmpegService>();
  m_service->refreshVersion();

  QVERIFY2(!m_service->ffmpegVersion().isEmpty(), "refreshVersion() did not parse `ffmpeg -version` output");
}

void TestFFmpegService::cleanupTestCase() {
  m_service.reset();
  m_settingsDir.reset();
}

// ---------------------------------------------------------------------------
// 1. Version / hardware detection
// ---------------------------------------------------------------------------

void TestFFmpegService::refreshVersion_reportsVersionAndProbePaths() {
  QVERIFY(m_service->ffmpegVersion().contains(QStringLiteral("ffmpeg version")));
  QVERIFY(!m_service->ffmpegPath().isEmpty());
  QVERIFY2(executableExists(m_service->ffmpegPath()),
           qPrintable(QStringLiteral("ffmpegPath() is not runnable: %1").arg(m_service->ffmpegPath())));
  QVERIFY(!m_service->ffprobePath().isEmpty());
  QVERIFY2(executableExists(m_service->ffprobePath()),
           qPrintable(QStringLiteral("ffprobePath() is not runnable: %1").arg(m_service->ffprobePath())));
}

void TestFFmpegService::refreshVersion_detectsGpuVendorsFromSysfs() {
  const QStringList expected = localGpuVendors();
  if (expected.isEmpty())
    QSKIP("No /sys/class/drm vendor information on this machine");

  QStringList actual = m_service->gpuVendors();
  QStringList sortedExpected = expected;
  std::sort(sortedExpected.begin(), sortedExpected.end());
  std::sort(actual.begin(), actual.end());
  QCOMPARE(actual, sortedExpected);
}

void TestFFmpegService::refreshVersion_detectsUsableVaapiEncoders() {
  if (!QFileInfo::exists(QStringLiteral("/dev/dri/renderD128")))
    QSKIP("No /dev/dri/renderD128 render node");

  const QStringList encoders{QStringLiteral("h264_vaapi"), QStringLiteral("hevc_vaapi")};
  bool anyUsable = false;
  for (const QString &encoder : encoders) {
    const bool usable = vaapiEncoderUsable(encoder);
    anyUsable = anyUsable || usable;
    QCOMPARE(m_service->hwEncoders().contains(encoder), usable);
  }
  if (!anyUsable)
    QSKIP("VA-API encoders are not usable on this machine");

  QVERIFY(m_service->hwAccelAvailable());
  QCOMPARE(m_service->activeHwApi(), QStringLiteral("vaapi"));
}

void TestFFmpegService::hwAccelModes_andActiveApi() {
  const QVariantList modes = m_service->hwAccelModes();
  QVERIFY(!modes.isEmpty());
  QCOMPARE(modes.first().toMap().value("id").toString(), QStringLiteral("auto"));
  for (const QVariant &mode : modes) {
    const QVariantMap option = mode.toMap();
    QVERIFY(!option.value("id").toString().isEmpty());
    QVERIFY(!option.value("label").toString().isEmpty());
  }
  const QStringList ids = optionIds(modes);
  QVERIFY(ids.contains(QStringLiteral("auto")));

  if (m_service->hwEncoders().contains(QStringLiteral("h264_vaapi"))) {
    QVERIFY(ids.contains(QStringLiteral("vaapi")));
    QCOMPARE(m_service->activeHwApi(), QStringLiteral("vaapi"));
  } else {
    QCOMPARE(m_service->activeHwApi(), QString());
  }
}

void TestFFmpegService::resolveHwEncoder_mapsFamilies() {
  QCOMPARE(m_service->resolveHwEncoder(QString()), QString());
  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("none")), QStringLiteral("none"));
  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("copy")), QStringLiteral("copy"));
  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("mpeg4")), QStringLiteral("mpeg4"));

  if (!m_service->hwEncoders().contains(QStringLiteral("h264_vaapi")))
    QSKIP("No usable VA-API H.264 encoder");

  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("libx264")), QStringLiteral("h264_vaapi"));
  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("h264")), QStringLiteral("h264_vaapi"));
  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("libx265")), QStringLiteral("hevc_vaapi"));
  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("hevc")), QStringLiteral("hevc_vaapi"));
  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("libx264"), QStringLiteral("vaapi")),
           QStringLiteral("h264_vaapi"));
  QVERIFY(!m_service->hwEncoders().contains(QStringLiteral("h264_nvenc")));
  QCOMPARE(m_service->resolveHwEncoder(QStringLiteral("libx264"), QStringLiteral("cuda")), QStringLiteral("libx264"));
}

void TestFFmpegService::activeHwApi_honorsSettingPreference() {
  if (!m_service->hwEncoders().contains(QStringLiteral("h264_vaapi")))
    QSKIP("No usable VA-API encoder");

  setSetting(QStringLiteral("ffmpeg/hwaccel"), QStringLiteral("vaapi"));
  QCOMPARE(m_service->activeHwApi(), QStringLiteral("vaapi"));

  // Unavailable API falls back to auto-selection instead of being returned.
  setSetting(QStringLiteral("ffmpeg/hwaccel"), QStringLiteral("cuda"));
  QCOMPARE(m_service->activeHwApi(), QStringLiteral("vaapi"));

  setSetting(QStringLiteral("ffmpeg/hwaccel"), QStringLiteral("auto"));
  QCOMPARE(m_service->activeHwApi(), QStringLiteral("vaapi"));
}

// ---------------------------------------------------------------------------
// 2. buildTranscodeArgs()
// ---------------------------------------------------------------------------

void TestFFmpegService::buildTranscodeArgs_rejectsMissingPaths() {
  QVERIFY(m_service->buildTranscodeArgs(QVariantMap{}).isEmpty());
  QVERIFY(m_service->buildTranscodeArgs(QVariantMap{{"inputPath", "in.mp4"}}).isEmpty());
  QVERIFY(m_service->buildTranscodeArgs(QVariantMap{{"outputPath", "out.mp4"}}).isEmpty());
}

void TestFFmpegService::buildTranscodeArgs_basicTranscode() {
  QVariantMap opts = transcodeOpts(QStringLiteral("/tmp/ffchan-in.mp4"), QStringLiteral("/tmp/ffchan-out.mp4"));
  opts["startTime"] = 1.25;
  opts["endTime"] = 4.75;
  opts["rateMode"] = QStringLiteral("crf");
  opts["crf"] = 20;
  opts["preset"] = QStringLiteral("medium");

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QCOMPARE(args.first(), QStringLiteral("-y"));
  QCOMPARE(argValue(args, QStringLiteral("-i")), QStringLiteral("/tmp/ffchan-in.mp4"));
  QCOMPARE(args.last(), QStringLiteral("/tmp/ffchan-out.mp4"));

  const int inputIdx = args.indexOf(QStringLiteral("-i"));
  const int ssIdx = args.indexOf(QStringLiteral("-ss"));
  const int tIdx = args.indexOf(QStringLiteral("-t"));
  QVERIFY(ssIdx >= 0);
  QVERIFY(ssIdx < inputIdx);
  QVERIFY(tIdx > inputIdx);
  QCOMPARE(argValue(args, QStringLiteral("-ss")), QStringLiteral("1.250"));
  QCOMPARE(argValue(args, QStringLiteral("-t")), QStringLiteral("3.500"));
  QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("libx264"));
  QCOMPARE(argValue(args, QStringLiteral("-crf")), QStringLiteral("20"));
  QCOMPARE(argValue(args, QStringLiteral("-preset")), QStringLiteral("medium"));
  QCOMPARE(argValue(args, QStringLiteral("-c:a")), QStringLiteral("aac"));
  QCOMPARE(argValue(args, QStringLiteral("-b:a")), QStringLiteral("192k"));
  QCOMPARE(argValue(args, QStringLiteral("-movflags")), QStringLiteral("+faststart"));
  QVERIFY(!args.contains(QStringLiteral("-vn")));
  QVERIFY(!args.contains(QStringLiteral("-an")));
}

void TestFFmpegService::buildTranscodeArgs_startEndTrimming() {
  QVariantMap noTrim = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  const QStringList full = m_service->buildTranscodeArgs(noTrim);
  QVERIFY(!full.contains(QStringLiteral("-ss")));
  QVERIFY(!full.contains(QStringLiteral("-t")));

  QVariantMap invalidTrim = noTrim;
  invalidTrim["startTime"] = 5.0;
  invalidTrim["endTime"] = 4.0; // end < start must not emit a negative -t
  const QStringList invalidArgs = m_service->buildTranscodeArgs(invalidTrim);
  QVERIFY(!invalidArgs.contains(QStringLiteral("-t")));
}

void TestFFmpegService::buildTranscodeArgs_audioOnlyContainer() {
  QVariantMap opts = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp3"), QStringLiteral("mp3"));
  opts["audioCodec"] = QStringLiteral("libmp3lame");
  opts["startTime"] = 0.5;
  opts["endTime"] = 2.5;

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QVERIFY(args.contains(QStringLiteral("-vn")));
  QVERIFY(!args.contains(QStringLiteral("-c:v")));
  QCOMPARE(argValue(args, QStringLiteral("-c:a")), QStringLiteral("libmp3lame"));
  QCOMPARE(argValue(args, QStringLiteral("-b:a")), QStringLiteral("192k"));
  QVERIFY(!args.contains(QStringLiteral("-vf")));
  QVERIFY(!args.contains(QStringLiteral("-pix_fmt")));
  QVERIFY(!args.contains(QStringLiteral("-movflags")));
  QCOMPARE(argValue(args, QStringLiteral("-t")), QStringLiteral("2.000"));
  QVERIFY(args.indexOf(QStringLiteral("-ss")) < args.indexOf(QStringLiteral("-i")));
}

void TestFFmpegService::buildTranscodeArgs_copyMode() {
  QVariantMap opts = transcodeOpts(QStringLiteral("in.mkv"), QStringLiteral("out.mkv"), QStringLiteral("mkv"));
  opts["videoCodec"] = QStringLiteral("copy");
  opts["audioCodec"] = QStringLiteral("copy");
  opts["useHwAccel"] = true;
  opts["crf"] = 10;
  opts["width"] = 320;
  opts["height"] = 180;
  opts["rotateDeg"] = 90;

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("copy"));
  QCOMPARE(argValue(args, QStringLiteral("-c:a")), QStringLiteral("copy"));
  QVERIFY(!args.contains(QStringLiteral("-crf")));
  QVERIFY(!args.contains(QStringLiteral("-b:a")));
  QVERIFY(!args.contains(QStringLiteral("-preset")));
  QVERIFY(!args.contains(QStringLiteral("-vf")));
  QVERIFY(!args.contains(QStringLiteral("-vaapi_device")));
  QVERIFY(!args.contains(QStringLiteral("-pix_fmt")));
  QVERIFY(!args.contains(QStringLiteral("-movflags")));
}

void TestFFmpegService::buildTranscodeArgs_scaleModes_data() {
  QTest::addColumn<QString>("aspectMode");
  QTest::addColumn<int>("width");
  QTest::addColumn<int>("height");
  QTest::addColumn<QString>("scaleAlgo");
  QTest::addColumn<QString>("padColor");
  QTest::addColumn<QString>("expectedFilter");

  QTest::newRow("stretch") << "stretch" << 640 << 360 << "lanczos" << ""
                           << "scale=640:360:flags=lanczos";
  QTest::newRow("crop") << "crop" << 640 << 360 << "bicubic" << ""
                        << "scale=640:360:force_original_aspect_ratio=increase:flags=bicubic,crop=640:360";
  QTest::newRow("pad-default") << "pad" << 640 << 360 << "lanczos" << "#000000"
                               << "scale=640:360:force_original_aspect_ratio=decrease:flags=lanczos,"
                                  "pad=640:360:(ow-iw)/2:(oh-ih)/2:color=0x000000";
  QTest::newRow("pad-red") << "pad" << 640 << 360 << "lanczos" << "#ff0000"
                           << "scale=640:360:force_original_aspect_ratio=decrease:flags=lanczos,"
                              "pad=640:360:(ow-iw)/2:(oh-ih)/2:color=0xff0000";
  QTest::newRow("width-only") << "stretch" << 480 << 0 << "lanczos" << ""
                              << "scale=480:-2:flags=lanczos";
  QTest::newRow("height-only") << "stretch" << 0 << 270 << "lanczos" << ""
                               << "scale=-2:270:flags=lanczos";
  QTest::newRow("single-pixel") << "stretch" << 320 << 180 << "single_pixel" << ""
                                << "scale=320:180:flags=neighbor";
  QTest::newRow("box-average") << "stretch" << 320 << 180 << "box_average" << ""
                               << "scale=320:180:flags=area";
  QTest::newRow("invalid-falls-back") << "stretch" << 320 << 180 << "definitely-not-an-algo" << ""
                                      << "scale=320:180:flags=lanczos";
}

void TestFFmpegService::buildTranscodeArgs_scaleModes() {
  QFETCH(QString, aspectMode);
  QFETCH(int, width);
  QFETCH(int, height);
  QFETCH(QString, scaleAlgo);
  QFETCH(QString, padColor);
  QFETCH(QString, expectedFilter);

  QVariantMap opts = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  opts["aspectMode"] = aspectMode;
  opts["width"] = width;
  opts["height"] = height;
  opts["scaleAlgo"] = scaleAlgo;
  if (!padColor.isEmpty())
    opts["padColor"] = padColor;

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QCOMPARE(argValue(args, QStringLiteral("-vf")), expectedFilter);
}

void TestFFmpegService::buildTranscodeArgs_videoFilterChain() {
  QVariantMap opts = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  opts["cropW"] = 320;
  opts["cropH"] = 180;
  opts["cropX"] = 10;
  opts["cropY"] = 20;
  opts["rotateDeg"] = 90;
  opts["flipH"] = true;
  opts["flipV"] = true;
  opts["width"] = 640;
  opts["height"] = 360;
  opts["aspectMode"] = QStringLiteral("stretch");
  opts["scaleAlgo"] = QStringLiteral("lanczos");
  opts["brightness"] = 10;
  opts["contrast"] = 20;
  opts["saturation"] = -10;
  opts["filterPreset"] = QStringLiteral("invert");
  opts["blurRadius"] = 5;
  opts["sharpen"] = 40;
  opts["reverseVideo"] = true;

  const QString expected = QStringLiteral("crop=320:180:10:20,transpose=1,hflip,vflip,scale=640:360:flags=lanczos,"
                                          "eq=brightness=0.10:contrast=1.20:saturation=0.90,negate,gblur=sigma=5,"
                                          "unsharp=5:5:0.80:5:5:0.0,reverse");
  const QStringList args = m_service->buildTranscodeArgs(opts);
  QCOMPARE(argValue(args, QStringLiteral("-vf")), expected);

  // Rotation + flip matrix
  struct RotCase {
    int deg;
    QString filter;
  };
  const QList<RotCase> cases{
      {180, QStringLiteral("hflip,vflip")},
      {-90, QStringLiteral("transpose=2")},
      {270, QStringLiteral("transpose=2")},
      {0, QString()},
      {45, QString()},
  };
  for (const RotCase &c : cases) {
    QVariantMap rotateOpts = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
    rotateOpts["rotateDeg"] = c.deg;
    const QString vf = argValue(m_service->buildTranscodeArgs(rotateOpts), QStringLiteral("-vf"));
    QCOMPARE(vf, c.filter);
  }
}

void TestFFmpegService::buildTranscodeArgs_audioFilterChain() {
  QVariantMap opts = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  opts["eqBands"] = QVariantList{3.0, -2.0, 0.0, 4.0, 5.0};
  opts["compEnabled"] = true;
  opts["compThresholdDb"] = -18.0;
  opts["compRatio"] = 4.0;
  opts["compAttackMs"] = 20.0;
  opts["compReleaseMs"] = 250.0;
  opts["compMakeupDb"] = 2.0;
  opts["reverbPreset"] = QStringLiteral("hall");
  opts["reverbWet"] = 35;
  opts["volumeDb"] = -3.0;
  opts["limiterEnabled"] = true;
  opts["limiterCeilingDb"] = -1.0;
  opts["loudnormEnabled"] = true;
  opts["loudnormI"] = -14.0;
  opts["reverseAudio"] = true;

  const QString af = argValue(m_service->buildTranscodeArgs(opts), QStringLiteral("-af"));
  QVERIFY2(!af.isEmpty(), "audio filter chain missing");
  QVERIFY(af.contains(QStringLiteral("bass=g=3.0:f=100:w=0.6")));
  QVERIFY(af.contains(QStringLiteral("equalizer=f=250:t=o:w=1.4:g=-2.0")));
  QVERIFY(!af.contains(QStringLiteral("f=1000"))); // zero-gain band must be skipped
  QVERIFY(af.contains(QStringLiteral("equalizer=f=3500:t=o:w=1.4:g=4.0")));
  QVERIFY(af.contains(QStringLiteral("treble=g=5.0:f=8000:w=0.6")));
  QVERIFY(af.contains(QStringLiteral("acompressor=threshold=0.1259:ratio=4.0:attack=20.0:release=250.0:makeup=1.259")));
  QVERIFY(af.contains(QStringLiteral("aecho=0.8:0.88:60|125|210|320:0.36|0.27|0.20|0.13")));
  QVERIFY(af.contains(QStringLiteral("aecho=0.8:0.86:45|95:0.25|0.15")));
  QVERIFY(af.contains(QStringLiteral("volume=-3.0dB")));
  QVERIFY(af.contains(QStringLiteral("alimiter=limit=0.8913:attack=5:release=50")));
  QVERIFY(af.contains(QStringLiteral("loudnorm=I=-14.0:TP=-1.5:LRA=11")));
  QVERIFY(af.endsWith(QStringLiteral("areverse")));

  // All-zero EQ bands must not emit any equalizer filter.
  QVariantMap flat = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  flat["eqBands"] = QVariantList{0.0, 0.0, 0.0, 0.0, 0.0};
  const QStringList flatArgs = m_service->buildTranscodeArgs(flat);
  QVERIFY(!flatArgs.contains(QStringLiteral("-af")));
}

void TestFFmpegService::buildTranscodeArgs_masterVolumeBottomStopIsMute() {
  QVariantMap opts = transcodeOpts(QStringLiteral("in.mp3"), QStringLiteral("out.mp3"), QStringLiteral("mp3"));
  opts["videoCodec"] = QStringLiteral("none");
  opts["audioCodec"] = QStringLiteral("libmp3lame");

  // The mixer slider's minimum (-60 dB) is a true mute, not a faint residue.
  opts["volumeDb"] = -60.0;
  QCOMPARE(argValue(m_service->buildTranscodeArgs(opts), QStringLiteral("-af")), QStringLiteral("volume=0"));

  // Anything above the bottom stop keeps its ordinary gain.
  opts["volumeDb"] = -6.0;
  QCOMPARE(argValue(m_service->buildTranscodeArgs(opts), QStringLiteral("-af")), QStringLiteral("volume=-6.0dB"));
}

void TestFFmpegService::buildTranscodeArgs_syntheticVideoForAudioOnlyInput() {
  QVariantMap opts = transcodeOpts(QStringLiteral("in.mp3"), QStringLiteral("out.mp4"), QStringLiteral("mp4"));
  opts["hasVideo"] = false;
  opts["width"] = 1280;
  opts["height"] = 720;
  opts["fps"] = 60.0;
  opts["durationSec"] = 4.5;

  const QStringList args = m_service->buildTranscodeArgs(opts);
  // Original audio + one synthetic lavfi picture input.
  QCOMPARE(argValues(args, QStringLiteral("-i")),
           QStringList({QStringLiteral("in.mp3"), QStringLiteral("color=c=black:s=1280x720:r=60:d=4.500")}));
  const int lavfiIdx = args.indexOf(QStringLiteral("lavfi"));
  QVERIFY(lavfiIdx > 0);
  QCOMPARE(args.at(lavfiIdx - 1), QStringLiteral("-f"));
  // Both streams are mapped explicitly, and the synthetic picture ends with the audio.
  QCOMPARE(argValues(args, QStringLiteral("-map")), QStringList({QStringLiteral("1:v:0"), QStringLiteral("0:a:0?")}));
  QVERIFY(args.contains(QStringLiteral("-shortest")));
  QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("libx264"));
  QCOMPARE(argValue(args, QStringLiteral("-c:a")), QStringLiteral("aac"));

  // No usable geometry/rate from the caller: 720p60 is the documented default.
  QVariantMap bare = opts;
  bare.remove("width");
  bare.remove("height");
  bare.remove("fps");
  bare.remove("durationSec");
  const QStringList bareArgs = m_service->buildTranscodeArgs(bare);
  QCOMPARE(argValues(bareArgs, QStringLiteral("-i")).at(1), QStringLiteral("color=c=black:s=1280x720:r=60"));

  // Video "copy" makes no sense without a picture: fall back to a real encoder.
  QVariantMap copyOpts = opts;
  copyOpts["videoCodec"] = QStringLiteral("copy");
  const QStringList copyArgs = m_service->buildTranscodeArgs(copyOpts);
  QCOMPARE(argValue(copyArgs, QStringLiteral("-c:v")), QStringLiteral("libx264"));

  // Real video sources must keep the plain single-input command line.
  QVariantMap video = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  video["hasVideo"] = true;
  const QStringList videoArgs = m_service->buildTranscodeArgs(video);
  QCOMPARE(argValues(videoArgs, QStringLiteral("-i")).size(), 1);
  QVERIFY(!videoArgs.contains(QStringLiteral("-map")));
  QVERIFY(!videoArgs.contains(QStringLiteral("-shortest")));
}

void TestFFmpegService::buildTranscodeArgs_vaapiFlags() {
  if (!m_service->hwEncoders().contains(QStringLiteral("h264_vaapi")))
    QSKIP("No usable VA-API H.264 encoder");

  QVariantMap opts = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  opts["useHwAccel"] = true;
  opts["rateMode"] = QStringLiteral("crf");
  opts["crf"] = 23;
  opts["pixFmt"] = QStringLiteral("yuv420p"); // must be ignored for VA-API

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("h264_vaapi"));
  QCOMPARE(argValue(args, QStringLiteral("-vaapi_device")), QStringLiteral("/dev/dri/renderD128"));
  QVERIFY(args.indexOf(QStringLiteral("-vaapi_device")) < args.indexOf(QStringLiteral("-i")));
  QCOMPARE(argValue(args, QStringLiteral("-qp")), QStringLiteral("23"));
  QCOMPARE(argValue(args, QStringLiteral("-vf")), QStringLiteral("format=nv12,hwupload"));
  QVERIFY(!args.contains(QStringLiteral("-crf")));
  QVERIFY(!args.contains(QStringLiteral("-pix_fmt")));

  // HEVC family mapping
  QVariantMap hevc = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  hevc["useHwAccel"] = true;
  hevc["videoCodec"] = QStringLiteral("libx265");
  hevc["rateMode"] = QStringLiteral("crf");
  if (m_service->hwEncoders().contains(QStringLiteral("hevc_vaapi"))) {
    const QStringList hevcArgs = m_service->buildTranscodeArgs(hevc);
    QCOMPARE(argValue(hevcArgs, QStringLiteral("-c:v")), QStringLiteral("hevc_vaapi"));
    QCOMPARE(argValue(hevcArgs, QStringLiteral("-qp")), QStringLiteral("23"));
  }

  // Selecting a hardware encoder directly (without the global toggle) must
  // still emit the device/upload plumbing.
  QVariantMap direct = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  direct["videoCodec"] = QStringLiteral("h264_vaapi");
  direct["useHwAccel"] = false;
  direct["rateMode"] = QStringLiteral("crf");
  const QStringList directArgs = m_service->buildTranscodeArgs(direct);
  QCOMPARE(argValue(directArgs, QStringLiteral("-c:v")), QStringLiteral("h264_vaapi"));
  QCOMPARE(argValue(directArgs, QStringLiteral("-vaapi_device")), QStringLiteral("/dev/dri/renderD128"));
  QCOMPARE(argValue(directArgs, QStringLiteral("-vf")), QStringLiteral("format=nv12,hwupload"));
  QCOMPARE(argValue(directArgs, QStringLiteral("-qp")), QStringLiteral("23"));
}

void TestFFmpegService::buildTranscodeArgs_containerAndMetadataFlags() {
  QVariantMap mp4 = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  QCOMPARE(argValue(m_service->buildTranscodeArgs(mp4), QStringLiteral("-movflags")), QStringLiteral("+faststart"));

  mp4["faststart"] = false;
  QVERIFY(!m_service->buildTranscodeArgs(mp4).contains(QStringLiteral("-movflags")));

  QVariantMap mkv = transcodeOpts(QStringLiteral("in.mkv"), QStringLiteral("out.mkv"), QStringLiteral("mkv"));
  QVERIFY(!m_service->buildTranscodeArgs(mkv).contains(QStringLiteral("-movflags")));

  QVariantMap m4a = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.m4a"), QStringLiteral("m4a"));
  const QStringList m4aArgs = m_service->buildTranscodeArgs(m4a);
  QVERIFY(m4aArgs.contains(QStringLiteral("-vn")));
  QVERIFY(!m4aArgs.contains(QStringLiteral("-c:v")));
  QCOMPARE(argValue(m4aArgs, QStringLiteral("-movflags")), QStringLiteral("+faststart"));

  QVariantMap strip = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  strip["stripMetadata"] = true;
  const QStringList stripArgs = m_service->buildTranscodeArgs(strip);
  QCOMPARE(argValue(stripArgs, QStringLiteral("-map_metadata")), QStringLiteral("-1"));

  QVariantMap noAudio = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  noAudio["audioCodec"] = QStringLiteral("none");
  const QStringList noAudioArgs = m_service->buildTranscodeArgs(noAudio);
  QVERIFY(noAudioArgs.contains(QStringLiteral("-an")));
  QVERIFY(!noAudioArgs.contains(QStringLiteral("-c:a")));

  QVariantMap noVideo = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  noVideo["videoCodec"] = QStringLiteral("none");
  const QStringList noVideoArgs = m_service->buildTranscodeArgs(noVideo);
  QVERIFY(noVideoArgs.contains(QStringLiteral("-vn")));
  QVERIFY(!noVideoArgs.contains(QStringLiteral("-c:v")));
}

void TestFFmpegService::buildTranscodeArgs_rateModePresetPixFmtAndExtraArgs() {
  QVariantMap bitrate = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  bitrate["rateMode"] = QStringLiteral("bitrate");
  bitrate["videoBitrateKbps"] = 2500;
  const QStringList bitrateArgs = m_service->buildTranscodeArgs(bitrate);
  QCOMPARE(argValue(bitrateArgs, QStringLiteral("-b:v")), QStringLiteral("2500k"));
  QVERIFY(!bitrateArgs.contains(QStringLiteral("-crf")));

  QVariantMap crf = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  crf["rateMode"] = QStringLiteral("crf");
  crf["crf"] = 18;
  crf["preset"] = QStringLiteral("slow");
  const QStringList crfArgs = m_service->buildTranscodeArgs(crf);
  QCOMPARE(argValue(crfArgs, QStringLiteral("-crf")), QStringLiteral("18"));
  QCOMPARE(argValue(crfArgs, QStringLiteral("-preset")), QStringLiteral("slow"));

  QVariantMap autoPreset = crf;
  autoPreset["preset"] = QStringLiteral("auto");
  QVERIFY(!m_service->buildTranscodeArgs(autoPreset).contains(QStringLiteral("-preset")));

  QVariantMap extras = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  extras["fps"] = 24.0;
  extras["pixFmt"] = QStringLiteral("yuv420p");
  extras["extraArgs"] = QStringLiteral("-tune animation -metadata title=Demo");
  const QStringList extraArgs = m_service->buildTranscodeArgs(extras);
  QCOMPARE(argValue(extraArgs, QStringLiteral("-r")), QStringLiteral("24"));
  QCOMPARE(argValue(extraArgs, QStringLiteral("-pix_fmt")), QStringLiteral("yuv420p"));
  QVERIFY(extraArgs.contains(QStringLiteral("-tune")));
  QVERIFY(extraArgs.contains(QStringLiteral("animation")));
  QVERIFY(extraArgs.contains(QStringLiteral("-metadata")));
  QVERIFY(extraArgs.contains(QStringLiteral("title=Demo")));
  QVERIFY(extraArgs.indexOf(QStringLiteral("-tune")) < extraArgs.size() - 1);
  QCOMPARE(extraArgs.last(), QStringLiteral("out.mp4"));

  QVariantMap autoPix = transcodeOpts(QStringLiteral("in.mp4"), QStringLiteral("out.mp4"));
  autoPix["pixFmt"] = QStringLiteral("auto");
  QVERIFY(!m_service->buildTranscodeArgs(autoPix).contains(QStringLiteral("-pix_fmt")));
}

// ---------------------------------------------------------------------------
// 3. Real transcodes through startTask()
// ---------------------------------------------------------------------------

void TestFFmpegService::transcode_libx264_outputIsDecodable() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("x264.mp4"));

  QVariantMap opts = transcodeOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output);
  opts["startTime"] = 1.0;
  opts["endTime"] = 3.0;
  opts["preset"] = QStringLiteral("ultrafast");
  opts["crf"] = 28;

  FFmpegService service;
  QSignalSpy finished(&service, &FFmpegService::taskFinished);
  QVariantList progressValues;
  connect(&service, &FFmpegService::progressChanged, this,
          [&service, &progressValues]() { progressValues << service.progress(); });

  const QStringList args = service.buildTranscodeArgs(opts);
  QVERIFY(service.startTask(args, 2.0));
  QVERIFY(service.running());
  QVERIFY(service.status() == QStringLiteral("running"));

  QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, kTaskTimeoutMs);
  QCOMPARE(finished.count(), 1);
  QCOMPARE(finished.at(0).at(0).toBool(), true);
  QCOMPARE(finished.at(0).at(1).toString(), QStringLiteral("completed"));
  QVERIFY(!service.running());
  QCOMPARE(service.progress(), 1.0);

  QVERIFY(QFileInfo(output).size() > 0);
  const MediaInfo info = parseProbe(output);
  QVERIFY2(info.parsed, "ffprobe could not parse the transcoded MP4");
  QCOMPARE(info.video.value("codec_name").toString(), QStringLiteral("h264"));
  QVERIFY(!info.audio.isEmpty());
  QCOMPARE(info.audio.value("codec_name").toString(), QStringLiteral("aac"));
  const double duration = formatDuration(info);
  QVERIFY2(duration > 1.5 && duration < 2.6,
           qPrintable(QStringLiteral("trimmed duration should be ~2s, ffprobe says %1").arg(duration)));
  QVERIFY2(decodesCleanly(output), "ffmpeg -v error -i out -f null - reported decode errors");

  QVERIFY2(!progressValues.isEmpty(), "task emitted no progressChanged signal");
  double previous = 0.0;
  for (const QVariant &value : progressValues) {
    const double p = value.toDouble();
    QVERIFY(p >= 0.0 && p <= 1.0);
    QVERIFY2(p + 1e-9 >= previous, "progress moved backwards");
    previous = p;
  }
  QCOMPARE(progressValues.last().toDouble(), 1.0);
}

void TestFFmpegService::transcode_fullFilterChain_outputIsDecodable() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("full-fx.mp4"));

  QVariantMap opts = transcodeOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output);
  opts["startTime"] = 0.0;
  opts["endTime"] = 1.0;
  opts["preset"] = QStringLiteral("ultrafast");
  opts["crf"] = 28;
  // Video chain: crop -> transpose -> hflip -> scale/pad -> EQ -> preset -> blur -> sharpen
  opts["cropW"] = 320;
  opts["cropH"] = 180;
  opts["cropX"] = 0;
  opts["cropY"] = 0;
  opts["rotateDeg"] = 90;
  opts["flipH"] = true;
  opts["width"] = 320;
  opts["height"] = 320;
  opts["aspectMode"] = QStringLiteral("pad");
  opts["padColor"] = QStringLiteral("#000000");
  opts["brightness"] = 10;
  opts["contrast"] = 20;
  opts["saturation"] = -10;
  opts["filterPreset"] = QStringLiteral("sepia");
  opts["blurRadius"] = 2;
  opts["sharpen"] = 20;
  opts["fps"] = 24.0;
  // Audio chain: 5-band EQ -> compressor -> reverb -> volume -> limiter -> loudnorm
  opts["eqBands"] = QVariantList{3.0, -2.0, 0.0, 4.0, 5.0};
  opts["compEnabled"] = true;
  opts["reverbPreset"] = QStringLiteral("room");
  opts["volumeDb"] = -3.0;
  opts["limiterEnabled"] = true;
  opts["loudnormEnabled"] = true;

  FFmpegService service;
  QSignalSpy finished(&service, &FFmpegService::taskFinished);
  const QStringList args = service.buildTranscodeArgs(opts);
  QVERIFY2(args.contains(QStringLiteral("-vf")), "video filter chain missing");
  QVERIFY2(args.contains(QStringLiteral("-af")), "audio filter chain missing");
  QVERIFY(service.startTask(args, 1.0));
  QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, kTaskTimeoutMs);
  QCOMPARE(finished.count(), 1);
  QCOMPARE(finished.at(0).at(0).toBool(), true);
  QCOMPARE(finished.at(0).at(1).toString(), QStringLiteral("completed"));

  QVERIFY(QFileInfo(output).size() > 0);
  const MediaInfo info = parseProbe(output);
  QVERIFY2(info.parsed, "ffprobe could not parse the filtered MP4");
  QCOMPARE(info.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(info.video.value("width").toInt(), 320);
  QCOMPARE(info.video.value("height").toInt(), 320);
  QVERIFY(!info.audio.isEmpty());
  QCOMPARE(info.audio.value("codec_name").toString(), QStringLiteral("aac"));
  QVERIFY2(decodesCleanly(output), "filtered output contains decode errors");
}

void TestFFmpegService::transcode_audioOnlyInputBecomesBlackVideo() {
  const QString input = FFChanTest::fixturePath(QStringLiteral("sample_audio.mp3"));
  QVERIFY2(QFileInfo::exists(input), qPrintable("missing fixture " + input));
  QVERIFY(qAbs(FFChanTest::mediaDuration(input) - 3.0) < 0.3);

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("black.mp4"));

  QVariantMap opts = transcodeOpts(input, output, QStringLiteral("mp4"));
  opts["hasVideo"] = false;
  opts["durationSec"] = 3.0;
  opts["videoCodec"] = QStringLiteral("libx264");
  opts["audioCodec"] = QStringLiteral("aac");
  opts["preset"] = QStringLiteral("ultrafast");
  opts["crf"] = 30;
  opts["width"] = 640;
  opts["height"] = 360;
  opts["fps"] = 30.0;
  opts["audioBitrateKbps"] = 128;

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service->buildTranscodeArgs(opts), 180000);
  QVERIFY2(result.ok(), qPrintable(QStringLiteral("synthetic-video transcode failed: ") + stderrSummary(result, 3)));
  QVERIFY(QFileInfo(output).size() > 0);

  const MediaInfo info = parseProbe(output);
  QVERIFY2(info.parsed, "ffprobe could not parse the synthetic-video MP4");
  QCOMPARE(info.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(info.video.value("width").toInt(), 640);
  QCOMPARE(info.video.value("height").toInt(), 360);
  const QString rate = info.video.value("avg_frame_rate").toString();
  QVERIFY2(rate.section(QLatin1Char('/'), 0, 0).toInt() == 30,
           qPrintable(QStringLiteral("expected 30 fps picture, ffprobe says %1").arg(rate)));
  QVERIFY2(!info.audio.isEmpty(), "synthetic-video output lost the audio stream");
  QCOMPARE(info.audio.value("codec_name").toString(), QStringLiteral("aac"));
  const double duration = formatDuration(info);
  QVERIFY2(duration > 2.5 && duration < 3.6,
           qPrintable(QStringLiteral("synthetic-video duration should be ~3s, ffprobe says %1").arg(duration)));
  QVERIFY2(decodesCleanly(output), "synthetic-video output contains decode errors");
  const double luma = meanLumaOfFirstFrame(output);
  QVERIFY2(luma >= 0.0 && luma < 20.0,
           qPrintable(QStringLiteral("expected a black picture track, mean luma=%1").arg(luma, 0, 'f', 1)));

  // Even without an explicit duration the -shortest guard must end the encode.
  QVariantMap unbounded = opts;
  unbounded.remove("durationSec");
  const QString second = dir.filePath(QStringLiteral("black-shortest.mp4"));
  unbounded["outputPath"] = second;
  const auto bounded =
      FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service->buildTranscodeArgs(unbounded), 180000);
  QVERIFY2(bounded.ok(), qPrintable(QStringLiteral("duration-less synthetic transcode did not terminate: ") +
                                    stderrSummary(bounded, 3)));
  const double boundedDuration = FFChanTest::mediaDuration(second);
  QVERIFY2(boundedDuration > 2.5 && boundedDuration < 3.6,
           qPrintable(QStringLiteral("-shortest did not bound the picture, got %1s").arg(boundedDuration)));
}

void TestFFmpegService::transcode_masterVolumeMuteProducesSilence() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("muted.mp3"));

  QVariantMap opts =
      transcodeOpts(FFChanTest::fixturePath(QStringLiteral("sample_audio.mp3")), output, QStringLiteral("mp3"));
  opts["videoCodec"] = QStringLiteral("none");
  opts["audioCodec"] = QStringLiteral("libmp3lame");
  opts["volumeDb"] = -60.0;

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service->buildTranscodeArgs(opts), 120000);
  QVERIFY2(result.ok(), qPrintable("muted transcode failed: " + stderrSummary(result, 3)));
  const double peak = peakVolumeDb(output);
  QVERIFY2(
      peak < -80.0,
      qPrintable(QStringLiteral("master volume at the bottom stop is not silent: peak=%1 dB").arg(peak, 0, 'f', 1)));
}

void TestFFmpegService::transcode_vaapi_outputIsDecodable() {
  if (!m_service->hwEncoders().contains(QStringLiteral("h264_vaapi")))
    QSKIP("No usable VA-API H.264 encoder");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("vaapi.mp4"));

  QVariantMap opts = transcodeOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output);
  opts["useHwAccel"] = true;
  opts["startTime"] = 1.0;
  opts["endTime"] = 3.0;
  opts["width"] = 320;
  opts["height"] = 180;
  opts["crf"] = 26;

  FFmpegService service;
  service.refreshVersion();
  QSignalSpy finished(&service, &FFmpegService::taskFinished);
  const QStringList args = service.buildTranscodeArgs(opts);
  QVERIFY2(args.contains(QStringLiteral("h264_vaapi")), "hardware toggle did not resolve to a VA-API encoder");
  QVERIFY(service.startTask(args, 2.0));
  QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, kTaskTimeoutMs);
  QCOMPARE(finished.count(), 1);
  QCOMPARE(finished.at(0).at(0).toBool(), true);
  QCOMPARE(finished.at(0).at(1).toString(), QStringLiteral("completed"));

  QVERIFY(QFileInfo(output).size() > 0);
  const MediaInfo info = parseProbe(output);
  QVERIFY2(info.parsed, "ffprobe could not parse the VA-API output");
  QCOMPARE(info.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(info.video.value("pix_fmt").toString(), QStringLiteral("yuv420p"));
  QCOMPARE(info.video.value("width").toInt(), 320);
  QCOMPARE(info.video.value("height").toInt(), 180);
  const double duration = formatDuration(info);
  QVERIFY2(duration > 1.5 && duration < 2.6,
           qPrintable(QStringLiteral("VA-API duration should be ~2s, ffprobe says %1").arg(duration)));
  QVERIFY2(decodesCleanly(output), "VA-API output contains decode errors / empty frames");
}

void TestFFmpegService::transcode_cancellationEmitsSingleFinishedSignal() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("cancelled.mp4"));

  FFmpegService service;
  QSignalSpy finished(&service, &FFmpegService::taskFinished);
  const QStringList args{QStringLiteral("-y"),
                         QStringLiteral("-f"),
                         QStringLiteral("lavfi"),
                         QStringLiteral("-i"),
                         QStringLiteral("testsrc2=size=1280x720:rate=30:duration=20"),
                         QStringLiteral("-c:v"),
                         QStringLiteral("libx264"),
                         QStringLiteral("-preset"),
                         QStringLiteral("veryslow"),
                         output};

  QVERIFY(service.startTask(args, 20.0));
  QTest::qWait(400);
  QVERIFY2(service.running(), "encoder finished before the cancellation window");
  service.cancelTask();

  QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, 60000);
  QTest::qWait(400); // give a duplicate completion signal time to arrive
  const QStringList statuses = cancelledStatuses(finished);
  QVERIFY2(finished.count() == 1,
           qPrintable(QStringLiteral("cancelTask() must emit exactly one taskFinished, got %1 signals: %2")
                          .arg(finished.count())
                          .arg(statuses.join(QStringLiteral(", ")))));
  QCOMPARE(statuses.value(0), QStringLiteral("cancelled"));
  QVERIFY(!service.running());
  QCOMPARE(service.status(), QStringLiteral("cancelled"));
}

void TestFFmpegService::transcode_failureReportsFailed() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("missing.mp4"));

  FFmpegService service;
  QSignalSpy finished(&service, &FFmpegService::taskFinished);
  const QStringList args{
      QStringLiteral("-y"),   QStringLiteral("-i"),      dir.filePath(QStringLiteral("does-not-exist.mp4")),
      QStringLiteral("-c:v"), QStringLiteral("libx264"), output};
  QVERIFY(service.startTask(args, 1.0));
  QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, 60000);
  QCOMPARE(finished.count(), 1);
  QCOMPARE(finished.at(0).at(0).toBool(), false);
  QCOMPARE(finished.at(0).at(1).toString(), QStringLiteral("failed"));
  QVERIFY(!service.running());
  QVERIFY(!QFileInfo::exists(output));
}

void TestFFmpegService::transcode_hardCrashEmitsSingleFinishedSignal() {
#if defined(Q_OS_LINUX)
  // Fault injection: run a real ffmpeg encode and SIGKILL it, which is what
  // the OOM killer (or a driver crash) does. QProcess then reports CrashExit
  // and emits errorOccurred() before finished(), driving both completion slots.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("crash-target.mp4"));
  const QStringList args{QStringLiteral("-y"),
                         QStringLiteral("-f"),
                         QStringLiteral("lavfi"),
                         QStringLiteral("-i"),
                         QStringLiteral("testsrc2=size=1280x720:rate=30:duration=30"),
                         QStringLiteral("-c:v"),
                         QStringLiteral("libx264"),
                         QStringLiteral("-preset"),
                         QStringLiteral("veryslow"),
                         output};

  FFmpegService service;
  QSignalSpy finished(&service, &FFmpegService::taskFinished);
  QVERIFY(service.startTask(args, 30.0));
  QVERIFY(service.running());
  QTest::qWait(700);

  const qint64 pid = findFfmpegPidForArgument(output);
  QVERIFY2(pid > 0, "could not locate the real ffmpeg child process");
  QCOMPARE(::kill(static_cast<pid_t>(pid), SIGKILL), 0);

  QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, 30000);
  QTest::qWait(400); // allow the second (duplicate) completion signal to arrive
  const QStringList statuses = cancelledStatuses(finished);
  QVERIFY2(finished.count() == 1,
           qPrintable(QStringLiteral("a hard-killed ffmpeg must emit exactly one taskFinished, got %1 signals: %2")
                          .arg(finished.count())
                          .arg(statuses.join(QStringLiteral(", ")))));
  QCOMPARE(statuses.value(0), QStringLiteral("failed"));
  QVERIFY(!service.running());
#else
  QSKIP("The crash-injection helper relies on /proc on Linux");
#endif
}

// ---------------------------------------------------------------------------
// 4. Frame extraction / batch frames / GIF
// ---------------------------------------------------------------------------

void TestFFmpegService::extractFrame_pngProducesImage() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("frame.png"));

  const QStringList args = m_service->buildExtractFrameArgs(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                                            output, 1.0, 160, 90, QStringLiteral("area"), 90);
  const int inputIdx = args.indexOf(QStringLiteral("-i"));
  QVERIFY(args.indexOf(QStringLiteral("-ss")) < inputIdx);
  QVERIFY(args.contains(QStringLiteral("-frames:v")));
  QCOMPARE(args.last(), output);

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args);
  QVERIFY2(result.ok(), qPrintable(result.stderrText()));
  QVERIFY(QFileInfo(output).size() > 0);

  const MediaInfo info = parseProbe(output);
  QVERIFY(info.parsed);
  QCOMPARE(info.video.value("codec_name").toString(), QStringLiteral("png"));
  QCOMPARE(info.video.value("width").toInt(), 160);
  QCOMPARE(info.video.value("height").toInt(), 90);
}

void TestFFmpegService::extractFrame_qualityArguments_data() {
  QTest::addColumn<QString>("extension");
  QTest::addColumn<int>("quality");
  QTest::addColumn<QString>("expectedKey");
  QTest::addColumn<QString>("expectedValue");

  QTest::newRow("png") << "png" << 50 << "" << "";
  QTest::newRow("jpg-90") << "jpg" << 90 << "-q:v" << "5";
  QTest::newRow("jpg-10") << "jpg" << 10 << "-q:v" << "29";
  QTest::newRow("jpeg-100") << "jpeg" << 100 << "-q:v" << "2";
  QTest::newRow("webp-80") << "webp" << 80 << "-quality" << "80";
  QTest::newRow("webp-0-clamps") << "webp" << 0 << "-quality" << "1";
}

void TestFFmpegService::extractFrame_qualityArguments() {
  QFETCH(QString, extension);
  QFETCH(int, quality);
  QFETCH(QString, expectedKey);
  QFETCH(QString, expectedValue);

  const QStringList args = m_service->buildExtractFrameArgs(
      QStringLiteral("in.mp4"), QStringLiteral("frame.") + extension, 1.0, 160, 90, QStringLiteral("lanczos"), quality);
  if (expectedKey.isEmpty()) {
    QVERIFY(!args.contains(QStringLiteral("-q:v")));
    QVERIFY(!args.contains(QStringLiteral("-quality")));
  } else {
    QCOMPARE(argValue(args, expectedKey), expectedValue);
  }
}

void TestFFmpegService::batchFrames_writesRequestedFrames() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QStringList args = m_service->buildBatchFramesArgs(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                                           dir.path(), QStringLiteral("frame"), QStringLiteral("png"),
                                                           2.0, 0.5, 1.5, 160, 90, QStringLiteral("area"));
  QVERIFY(args.last().endsWith(QStringLiteral("frame_%04d.png")));

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args);
  QVERIFY2(result.ok(), qPrintable(result.stderrText()));

  const QStringList files = QDir(dir.path()).entryList(QStringList{QStringLiteral("frame_*.png")}, QDir::Files);
  QVERIFY2(files.size() == 2,
           qPrintable(QStringLiteral("expected 2 frames for fps=2 over 1s, got %1").arg(files.size())));
  const QString first = dir.filePath(QStringLiteral("frame_0001.png"));
  QVERIFY(QFileInfo::exists(first));
  const MediaInfo info = parseProbe(first);
  QVERIFY(info.parsed);
  QCOMPARE(info.video.value("width").toInt(), 160);
  QCOMPARE(info.video.value("height").toInt(), 90);
}

void TestFFmpegService::gif_exportProducesAnimatedGif() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("clip.gif"));

  const QStringList args = m_service->buildGifArgs(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output,
                                                   0.0, 1.5, 10, 160, QStringLiteral("lanczos"));
  QVERIFY(args.contains(QStringLiteral("-vf")));
  QVERIFY(argValue(args, QStringLiteral("-vf")).contains(QStringLiteral("palettegen")));
  QVERIFY(argValue(args, QStringLiteral("-vf")).contains(QStringLiteral("paletteuse")));

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args);
  QVERIFY2(result.ok(), qPrintable(result.stderrText()));
  QVERIFY(QFileInfo(output).size() > 0);

  const MediaInfo info = parseProbe(output);
  QVERIFY(info.parsed);
  QVERIFY(info.format.value("format_name").toString().contains(QStringLiteral("gif")));
  QCOMPARE(info.video.value("codec_name").toString(), QStringLiteral("gif"));
  QCOMPARE(info.video.value("width").toInt(), 160);
  const int frames = info.video.value("nb_frames").toString().toInt();
  QVERIFY2(frames >= 10 && frames <= 20, qPrintable(QStringLiteral("expected ~15 GIF frames, got %1").arg(frames)));
  QVERIFY2(decodesCleanly(output), "GIF output failed a full decode pass");
}

void TestFFmpegService::gif_toVideoProducesDecodableMp4() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString gifInput = FFChanTest::fixturePath(QStringLiteral("sample_anim.gif"));
  const QString output = dir.filePath(QStringLiteral("from_gif.mp4"));

  QVariantMap opts;
  opts["inputPath"] = gifInput;
  opts["outputPath"] = output;
  opts["container"] = QStringLiteral("mp4");
  opts["videoCodec"] = QStringLiteral("libx264");
  opts["audioCodec"] = QStringLiteral("none");
  opts["preset"] = QStringLiteral("ultrafast");
  opts["crf"] = 24;
  opts["loopCount"] = 3;

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QVERIFY(!args.isEmpty());
  QCOMPARE(argValue(args, QStringLiteral("-stream_loop")), QStringLiteral("2"));
  QVERIFY(args.indexOf(QStringLiteral("-stream_loop")) < args.indexOf(QStringLiteral("-i")));
  QCOMPARE(argValue(args, QStringLiteral("-pix_fmt")), QStringLiteral("yuv420p"));

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args);
  QVERIFY2(result.ok(), qPrintable(stderrSummary(result)));
  QVERIFY(QFileInfo(output).size() > 0);

  const MediaInfo srcInfo = parseProbe(gifInput);
  const MediaInfo outInfo = parseProbe(output);
  QVERIFY(outInfo.parsed);
  QCOMPARE(outInfo.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(outInfo.video.value("pix_fmt").toString(), QStringLiteral("yuv420p"));
  QVERIFY(outInfo.audio.isEmpty());
  if (srcInfo.parsed && formatDuration(srcInfo) > 0.1) {
    const double expectedDur = formatDuration(srcInfo) * 3.0;
    QVERIFY2(formatDuration(outInfo) >= expectedDur * 0.75,
             qPrintable(QStringLiteral("looped GIF video duration too short: got %1, expected ~%2")
                            .arg(formatDuration(outInfo))
                            .arg(expectedDur)));
  }
  QVERIFY2(decodesCleanly(output), "GIF-to-MP4 output failed a full decode pass");
}

// ---------------------------------------------------------------------------
// 5. probeMedia()
// ---------------------------------------------------------------------------

void TestFFmpegService::probeMedia_videoWithAudio() {
  const QVariantMap info = m_service->probeMedia(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")));
  QVERIFY(info.value("valid").toBool());
  QVERIFY(info.value("hasVideo").toBool());
  QVERIFY(info.value("hasAudio").toBool());
  QCOMPARE(info.value("videoCodec").toString(), QStringLiteral("h264"));
  QCOMPARE(info.value("audioCodec").toString(), QStringLiteral("aac"));
  QCOMPARE(info.value("width").toInt(), 640);
  QCOMPARE(info.value("height").toInt(), 360);
  QCOMPARE(info.value("displayWidth").toInt(), 640);
  QCOMPARE(info.value("displayHeight").toInt(), 360);
  QCOMPARE(info.value("displayRotation").toInt(), 0);
  QCOMPARE(info.value("sampleRate").toInt(), 48000);
  QCOMPARE(info.value("channels").toInt(), 1); // fixture sine source is mono
  const double duration = info.value("duration").toDouble();
  QVERIFY2(qAbs(duration - 4.0) < 0.2, qPrintable(QStringLiteral("duration should be ~4s, got %1").arg(duration)));
  const double fps = info.value("fps").toDouble();
  QVERIFY2(qAbs(fps - 30.0) < 0.5, qPrintable(QStringLiteral("fps should be ~30, got %1").arg(fps)));
  QVERIFY(info.value("size").toLongLong() > 0);
  QVERIFY(info.value("bitRate").toLongLong() > 0);
  QVERIFY(info.value("formatName").toString().contains(QStringLiteral("mp4")));
}

void TestFFmpegService::probeMedia_missingAndAudioOnly() {
  const QVariantMap missing = m_service->probeMedia(QStringLiteral("/definitely/not/a/real/file-12345.mp4"));
  QVERIFY(!missing.value("valid").toBool());
  QVERIFY(!missing.value("hasVideo").toBool());
  QVERIFY(!missing.value("hasAudio").toBool());
  QCOMPARE(missing.value("duration").toDouble(), 0.0);

  QVERIFY(!m_service->probeMedia(QString()).value("valid").toBool());

  const QVariantMap videoOnly =
      m_service->probeMedia(FFChanTest::fixturePath(QStringLiteral("sample_h264_noaudio.mp4")));
  QVERIFY(videoOnly.value("valid").toBool());
  QVERIFY(videoOnly.value("hasVideo").toBool());
  QVERIFY(!videoOnly.value("hasAudio").toBool());
  QVERIFY(qAbs(videoOnly.value("duration").toDouble() - 2.0) < 0.2);

  const QVariantMap audioOnly = m_service->probeMedia(FFChanTest::fixturePath(QStringLiteral("sample_audio.mp3")));
  QVERIFY(audioOnly.value("valid").toBool());
  QVERIFY(!audioOnly.value("hasVideo").toBool());
  QVERIFY(audioOnly.value("hasAudio").toBool());
  QCOMPARE(audioOnly.value("audioCodec").toString(), QStringLiteral("mp3"));
  QVERIFY(qAbs(audioOnly.value("duration").toDouble() - 3.0) < 0.2);
}

void TestFFmpegService::probeMedia_readsRotationMetadata() {
  const QVariantMap info = m_service->probeMedia(FFChanTest::fixturePath(QStringLiteral("sample_rotate.mp4")));
  QVERIFY(info.value("valid").toBool());
  QVERIFY(info.value("hasVideo").toBool());
  QCOMPARE(info.value("width").toInt(), 320);
  QCOMPARE(info.value("height").toInt(), 240);
  const int rotation = info.value("displayRotation").toInt();
  QVERIFY2(qAbs(rotation) == 90,
           qPrintable(QStringLiteral("expected a 90-degree display matrix, got %1").arg(rotation)));
  QCOMPARE(info.value("displayWidth").toInt(), 240);
  QCOMPARE(info.value("displayHeight").toInt(), 320);
}

void TestFFmpegService::probeMedia_mkvDurationFallback() {
  const QString normal = FFChanTest::fixturePath(QStringLiteral("sample_hevc.mkv"));
  const QVariantMap normalInfo = m_service->probeMedia(normal);
  QVERIFY(normalInfo.value("valid").toBool());
  QVERIFY(qAbs(normalInfo.value("duration").toDouble() - 2.02) < 0.25);

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString patched = dir.filePath(QStringLiteral("no-segment-duration.mkv"));
  QVERIFY2(zeroMatroskaSegmentDuration(normal, patched),
           "could not neutralize the Matroska SegmentInfo Duration element");

  // The ffprobe JSON must really lack format.duration; otherwise the fallback
  // path in probeMedia() is not exercised.
  const QByteArray raw = FFChanTest::probeJson(patched);
  QVERIFY(!raw.isEmpty());
  const QJsonObject format = QJsonDocument::fromJson(raw).object().value("format").toObject();
  QVERIFY2(!format.contains(QStringLiteral("duration")), "patched MKV still reports a container duration");

  const QVariantMap info = m_service->probeMedia(patched);
  QVERIFY2(info.value("valid").toBool(), "probeMedia rejected the patched MKV");
  QVERIFY(info.value("hasVideo").toBool());
  const double duration = info.value("duration").toDouble();
  QVERIFY2(duration > 1.8 && duration < 2.2,
           qPrintable(QStringLiteral("DURATION tag fallback failed, got %1").arg(duration)));
}

// ---------------------------------------------------------------------------
// 6. Compatibility proxy
// ---------------------------------------------------------------------------

void TestFFmpegService::needsCompatProxy_fixtureMatrix_data() {
  QTest::addColumn<QString>("fixture");
  QTest::addColumn<bool>("expected");

  QTest::newRow("h264-mp4") << "sample_h264.mp4" << false;
  QTest::newRow("hevc8-mkv") << "sample_hevc.mkv" << false;
  QTest::newRow("vp9-webm") << "sample_vp9.webm" << false;
  QTest::newRow("mpeg2-mpg") << "sample_mpeg2.mpg" << true;
  QTest::newRow("wmv2-wmv") << "sample_wmv.wmv" << true;
  QTest::newRow("yuv444-mkv") << "sample_yuv444.mkv" << true;
  QTest::newRow("animated-gif") << "sample_anim.gif" << true;
  QTest::newRow("mp3-audio") << "sample_audio.mp3" << false;
}

void TestFFmpegService::needsCompatProxy_fixtureMatrix() {
  QFETCH(QString, fixture);
  QFETCH(bool, expected);

  const QString path = FFChanTest::fixturePath(fixture);
  const QVariantMap info = m_service->probeMedia(path);
  QVERIFY2(info.value("valid").toBool(), qPrintable(QStringLiteral("fixture invalid: %1").arg(path)));
  QCOMPARE(m_service->needsCompatProxy(path, info), expected);
}

void TestFFmpegService::needsCompatProxy_syntheticMatrix_data() {
  QTest::addColumn<QString>("path");
  QTest::addColumn<QString>("videoCodec");
  QTest::addColumn<QString>("pixFmt");
  QTest::addColumn<QString>("audioCodec");
  QTest::addColumn<bool>("valid");
  QTest::addColumn<bool>("expected");

  QTest::newRow("mkv-h264-yuv444p") << "clip.mkv" << "h264" << "yuv444p" << "" << true << true;
  QTest::newRow("mkv-hevc-yuv420p") << "clip.mkv" << "hevc" << "yuv420p" << "" << true << false;
  QTest::newRow("mkv-av1-yuv420p") << "clip.mkv" << "av1" << "yuv420p" << "" << true << false;
  QTest::newRow("mkv-dts-audio") << "clip.mka" << "" << "" << "dts" << true << true;
  QTest::newRow("invalid-info") << "clip.mkv" << "hevc" << "yuv444p" << "" << false << false;
}

void TestFFmpegService::needsCompatProxy_syntheticMatrix() {
  QFETCH(QString, path);
  QFETCH(QString, videoCodec);
  QFETCH(QString, pixFmt);
  QFETCH(QString, audioCodec);
  QFETCH(bool, valid);
  QFETCH(bool, expected);

  QVariantMap info;
  info["valid"] = valid;
  info["hasVideo"] = !videoCodec.isEmpty();
  info["videoCodec"] = videoCodec;
  info["pixFmt"] = pixFmt;
  info["hasAudio"] = !audioCodec.isEmpty();
  info["audioCodec"] = audioCodec;
  info["duration"] = 2.0;
  QCOMPARE(m_service->needsCompatProxy(path, info), expected);
}

// 2026-12-02 follow-up: the Lead verified with the real GUI + Qt MediaPlayer on
// this machine that sample_10bit.mkv plays correctly (no compat banner, normal
// picture).  yuv420p10le being whitelisted is therefore treated as an
// intentional compatibility policy, not a defect.  The remaining mismatch is
// documentation (AGENTS.md still lists 10-bit as needing a proxy) and is
// tracked as observation OBS-01 in .agents/findings-ffmpeg.md.
void TestFFmpegService::needsCompatProxy_tenBitHevcPolicyNeedsDocAlignment() {
  const QString path = FFChanTest::fixturePath(QStringLiteral("sample_10bit.mkv"));
  const QVariantMap info = m_service->probeMedia(path);
  QVERIFY(info.value("valid").toBool());
  QCOMPARE(info.value("videoCodec").toString(), QStringLiteral("hevc"));
  QCOMPARE(info.value("pixFmt").toString(), QStringLiteral("yuv420p10le"));
  QCOMPARE(m_service->needsCompatProxy(path, info), false);
}

void TestFFmpegService::prepareCompatProxy_transcodesYuv444ToSeekableH264() {
  const QString source = FFChanTest::fixturePath(QStringLiteral("sample_yuv444.mkv"));
  const QVariantMap info = m_service->probeMedia(source);
  QVERIFY(info.value("valid").toBool());
  QVERIFY(info.value("hasVideo").toBool());

  QSignalSpy ready(m_service.get(), &FFmpegService::compatProxyReady);
  QSignalSpy posterReady(m_service.get(), &FFmpegService::compatProxyPosterReady);
  QSignalSpy busyChanged(m_service.get(), &FFmpegService::compatProxyBusyChanged);

  m_service->prepareCompatProxy(source, info);
  QVERIFY2(m_service->compatProxyBusy(), "prepareCompatProxy did not report busy");

  QTRY_VERIFY_WITH_TIMEOUT(ready.count() >= 1, kTaskTimeoutMs);
  QCOMPARE(ready.count(), 1);
  QCOMPARE(ready.at(0).at(1).toBool(), true);
  QCOMPARE(ready.at(0).at(2).toString(), QString());

  const QString proxy = ready.at(0).at(0).toString();
  QVERIFY2(QFileInfo(proxy).exists(), qPrintable(QStringLiteral("proxy missing: %1").arg(proxy)));
  QVERIFY(proxy.endsWith(QStringLiteral(".mp4")));
  QVERIFY(!m_service->compatProxyBusy());
  QCOMPARE(m_service->compatProxyProgress(), 1.0);
  QVERIFY(busyChanged.count() >= 2);

  QTRY_VERIFY_WITH_TIMEOUT(posterReady.count() >= 1, 60000);
  const QString poster = posterReady.at(0).at(0).toString();
  QVERIFY2(QFileInfo(poster).exists(), qPrintable(QStringLiteral("poster missing: %1").arg(poster)));
  QVERIFY(poster.endsWith(QStringLiteral(".jpg")));

  const MediaInfo proxyInfo = parseProbe(proxy);
  QVERIFY(proxyInfo.parsed);
  QCOMPARE(proxyInfo.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(proxyInfo.video.value("pix_fmt").toString(), QStringLiteral("yuv420p"));
  QVERIFY(proxyInfo.audio.isEmpty()); // fixture has no audio track
  const double duration = formatDuration(proxyInfo);
  QVERIFY2(duration > 1.5 && duration < 2.5,
           qPrintable(QStringLiteral("proxy duration should be ~2s, got %1").arg(duration)));
  QVERIFY2(decodesCleanly(proxy), "compat proxy contains decode errors");

  // The proxy must be seekable, which is the entire point of the remux.
  const auto seek = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-ss"),
       QStringLiteral("1.0"), QStringLiteral("-i"), proxy, QStringLiteral("-frames:v"), QStringLiteral("1"),
       QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")});
  QVERIFY2(seek.ok(), "compat proxy cannot be seeked");

  QFile::remove(proxy);
  QFile::remove(poster);
}

void TestFFmpegService::prepareCompatProxy_exoticWmvWithAudio() {
  const QString source = FFChanTest::fixturePath(QStringLiteral("sample_wmv.wmv"));
  const QVariantMap info = m_service->probeMedia(source);
  QVERIFY(info.value("valid").toBool());
  QCOMPARE(info.value("videoCodec").toString(), QStringLiteral("wmv2"));
  QCOMPARE(info.value("audioCodec").toString(), QStringLiteral("wmav2"));

  QSignalSpy ready(m_service.get(), &FFmpegService::compatProxyReady);
  m_service->prepareCompatProxy(source, info);
  QTRY_VERIFY_WITH_TIMEOUT(ready.count() >= 1, kTaskTimeoutMs);
  QCOMPARE(ready.count(), 1);
  QCOMPARE(ready.at(0).at(1).toBool(), true);

  const QString proxy = ready.at(0).at(0).toString();
  QVERIFY(QFileInfo(proxy).exists());
  const MediaInfo proxyInfo = parseProbe(proxy);
  QVERIFY(proxyInfo.parsed);
  QCOMPARE(proxyInfo.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(proxyInfo.video.value("pix_fmt").toString(), QStringLiteral("yuv420p"));
  QCOMPARE(proxyInfo.audio.value("codec_name").toString(), QStringLiteral("aac"));
  const double duration = formatDuration(proxyInfo);
  QVERIFY2(duration > 1.8 && duration < 2.4,
           qPrintable(QStringLiteral("proxy duration should be ~2.09s, got %1").arg(duration)));
  QVERIFY2(decodesCleanly(proxy), "WMV compat proxy contains decode errors");

  QFile::remove(proxy);
}

void TestFFmpegService::prepareCompatProxy_remuxesH264WithoutReencode() {
  // Already H.264/yuv420p sources must take the fast remux path (no re-encode)
  // while still producing a seekable MP4 that MediaPlayer can use.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString source = dir.filePath(QStringLiteral("source.mkv"));
  const auto remux = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(), {QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
                                QStringLiteral("-i"), FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                QStringLiteral("-c"), QStringLiteral("copy"), source});
  QVERIFY2(remux.ok(), qPrintable(remux.stderrText()));

  const QVariantMap info = m_service->probeMedia(source);
  QVERIFY(info.value("valid").toBool());
  QCOMPARE(info.value("videoCodec").toString(), QStringLiteral("h264"));
  QCOMPARE(info.value("pixFmt").toString(), QStringLiteral("yuv420p"));

  QSignalSpy ready(m_service.get(), &FFmpegService::compatProxyReady);
  m_service->prepareCompatProxy(source, info);
  QTRY_VERIFY_WITH_TIMEOUT(ready.count() >= 1, kTaskTimeoutMs);
  QCOMPARE(ready.count(), 1);
  QCOMPARE(ready.at(0).at(1).toBool(), true);

  const QString proxy = ready.at(0).at(0).toString();
  QVERIFY(QFileInfo(proxy).exists());
  const MediaInfo proxyInfo = parseProbe(proxy);
  QVERIFY(proxyInfo.parsed);
  QCOMPARE(proxyInfo.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(proxyInfo.video.value("pix_fmt").toString(), QStringLiteral("yuv420p"));
  QCOMPARE(proxyInfo.audio.value("codec_name").toString(), QStringLiteral("aac"));
  const double duration = formatDuration(proxyInfo);
  QVERIFY2(duration > 3.5 && duration < 4.5,
           qPrintable(QStringLiteral("remuxed proxy duration should be ~4s, got %1").arg(duration)));
  QVERIFY2(decodesCleanly(proxy), "remuxed compat proxy contains decode errors");
  QFile::remove(proxy);
}

void TestFFmpegService::prepareCompatProxy_invalidInputIsNoop() {
  QSignalSpy ready(m_service.get(), &FFmpegService::compatProxyReady);
  m_service->prepareCompatProxy(QStringLiteral("/definitely/not/a/real/file.wmv"), QVariantMap{});
  QTest::qWait(300);
  QCOMPARE(ready.count(), 0);
  QVERIFY(!m_service->compatProxyBusy());
}

void TestFFmpegService::prepareCompatProxy_unusableInfoReportsFailure() {
  // A valid file but an empty probe map means no audio and no video: ffmpeg
  // cannot produce any output stream, so the service must report a clean
  // failure instead of a bogus success path.
  QSignalSpy ready(m_service.get(), &FFmpegService::compatProxyReady);
  m_service->prepareCompatProxy(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), QVariantMap{});
  QTRY_VERIFY_WITH_TIMEOUT(ready.count() >= 1, 60000);
  QCOMPARE(ready.count(), 1);
  QCOMPARE(ready.at(0).at(1).toBool(), false);
  QVERIFY(!ready.at(0).at(2).toString().isEmpty());
  QVERIFY(!m_service->compatProxyBusy());
}

// ---------------------------------------------------------------------------
// 7. Preview clip / live mix
// ---------------------------------------------------------------------------

void TestFFmpegService::renderPreviewClip_videoWithFilters() {
  QVariantMap opts;
  opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  opts["previewStartSec"] = 1.0;
  opts["previewDurationSec"] = 2.0;
  opts["hasVideo"] = true;
  opts["hasAudio"] = true;
  opts["rotateDeg"] = 90;
  opts["eqBands"] = QVariantList{0.0, 0.0, 3.0, 0.0, 0.0};
  opts["volumeDb"] = -2.0;

  FFmpegService service;
  QSignalSpy ready(&service, &FFmpegService::previewReady);
  QSignalSpy busyChanged(&service, &FFmpegService::previewBusyChanged);
  service.renderPreviewClip(opts);
  QVERIFY2(service.previewBusy(), "renderPreviewClip did not report busy");

  QTRY_VERIFY_WITH_TIMEOUT(ready.count() >= 1, kTaskTimeoutMs);
  QCOMPARE(ready.count(), 1);
  QCOMPARE(ready.at(0).at(1).toBool(), true);
  QVERIFY(!service.previewBusy());
  QVERIFY(busyChanged.count() >= 2);

  const QString clip = ready.at(0).at(0).toString();
  QVERIFY2(QFileInfo(clip).exists(), qPrintable(clip));
  const MediaInfo info = parseProbe(clip);
  QVERIFY(info.parsed);
  QCOMPARE(info.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(info.video.value("width").toInt(), 360); // 640x360 rotated 90 degrees
  QCOMPARE(info.video.value("height").toInt(), 640);
  QVERIFY(!info.audio.isEmpty());
  const double duration = formatDuration(info);
  QVERIFY2(duration > 1.5 && duration < 2.5,
           qPrintable(QStringLiteral("preview clip duration should be ~2s, got %1").arg(duration)));
  QVERIFY2(decodesCleanly(clip), "preview clip contains decode errors");
  QFile::remove(clip);
}

void TestFFmpegService::renderPreviewClip_audioOnly() {
  QVariantMap opts;
  opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  opts["previewStartSec"] = 0.5;
  opts["previewDurationSec"] = 1.5;
  opts["audioOnlyPreview"] = true;
  opts["hasVideo"] = true; // ignored when audioOnlyPreview is set
  opts["hasAudio"] = true;

  FFmpegService service;
  QSignalSpy ready(&service, &FFmpegService::previewReady);
  service.renderPreviewClip(opts);
  QTRY_VERIFY_WITH_TIMEOUT(ready.count() >= 1, kTaskTimeoutMs);
  QCOMPARE(ready.count(), 1);
  QCOMPARE(ready.at(0).at(1).toBool(), true);

  const QString clip = ready.at(0).at(0).toString();
  QVERIFY(clip.endsWith(QStringLiteral(".wav")));
  QVERIFY(QFileInfo(clip).exists());
  const MediaInfo info = parseProbe(clip);
  QVERIFY(info.parsed);
  QVERIFY(info.video.isEmpty());
  QCOMPARE(info.audio.value("codec_name").toString(), QStringLiteral("pcm_s16le"));
  const double duration = formatDuration(info);
  QVERIFY2(duration > 1.0 && duration < 2.2,
           qPrintable(QStringLiteral("audio preview duration should be ~1.5s, got %1").arg(duration)));
  QVERIFY2(decodesCleanly(clip), "audio preview failed a decode pass");
  QFile::remove(clip);
}

void TestFFmpegService::renderPreviewClip_invalidInputIsNoop() {
  FFmpegService service;
  QSignalSpy ready(&service, &FFmpegService::previewReady);
  service.renderPreviewClip(QVariantMap{{"inputPath", "/definitely/not/here.mp4"}});
  QTest::qWait(300);
  QCOMPARE(ready.count(), 0);
  QVERIFY(!service.previewBusy());
}

void TestFFmpegService::liveMixAudio_invalidInputStaysInactive() {
  FFmpegService service;
  service.startLiveMixAudio(QVariantMap{{"inputPath", "/definitely/not/here.flac"}}, 0.0, 0.5);
  QVERIFY2(!service.liveMixActive(), "startLiveMixAudio must stay inactive for a missing input file");
  service.stopLiveMixAudio();
  QVERIFY(!service.liveMixActive());
}

void TestFFmpegService::liveMixAudio_startsAndStopsWhenDeviceAvailable() {
  const QAudioDevice device = QMediaDevices::defaultAudioOutput();
  if (device.isNull())
    QSKIP("No audio output device in this environment");

  QVariantMap opts;
  opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_audio.wav"));
  opts["eqBands"] = QVariantList{2.0, 0.0, -1.0, 0.0, 1.0};
  opts["compEnabled"] = true;

  FFmpegService service;
  QSignalSpy activeChanged(&service, &FFmpegService::liveMixActiveChanged);
  service.startLiveMixAudio(opts, 0.5, 0.0);
  QVERIFY2(service.liveMixActive(), "live mix did not become active with a valid audio device");
  QTest::qWait(300);
  service.stopLiveMixAudio();
  QVERIFY(!service.liveMixActive());
  QVERIFY(activeChanged.count() >= 2);
}

// ---------------------------------------------------------------------------
// 8. Static matrices / helpers
// ---------------------------------------------------------------------------

void TestFFmpegService::canStreamCopy_matrix_data() {
  QTest::addColumn<QString>("container");
  QTest::addColumn<QString>("codec");
  QTest::addColumn<bool>("isVideo");
  QTest::addColumn<bool>("expected");

  // Matroska family is universal.
  QTest::newRow("mkv-video-any") << "mkv" << "h264" << true << true;
  QTest::newRow("mkv-audio-any") << "mkv" << "flac" << false << true;
  QTest::newRow("nut-wmv3") << "nut" << "wmv3" << true << true;
  QTest::newRow("mka-h264") << "mka" << "h264" << true << true;

  // Video matrix
  QTest::newRow("mp4-h264") << "mp4" << "h264" << true << true;
  QTest::newRow("mp4-hevc") << "mp4" << "hevc" << true << true;
  QTest::newRow("webm-vp9") << "webm" << "vp9" << true << true;
  QTest::newRow("webm-h264-rejected") << "webm" << "h264" << true << false;
  QTest::newRow("flv-h264") << "flv" << "h264" << true << true;
  QTest::newRow("flv-vp9-rejected") << "flv" << "vp9" << true << false;
  QTest::newRow("ts-hevc") << "ts" << "hevc" << true << true;
  QTest::newRow("ts-vp9-rejected") << "ts" << "vp9" << true << false;
  QTest::newRow("wmv-wmv2") << "wmv" << "wmv2" << true << true;
  QTest::newRow("mpg-mpeg2") << "mpg" << "mpeg2video" << true << true;
  QTest::newRow("3gp-h264") << "3gp" << "h264" << true << true;
  QTest::newRow("mxf-h264") << "mxf" << "h264" << true << true;
  QTest::newRow("avi-mjpeg") << "avi" << "mjpeg" << true << true;
  QTest::newRow("unknown-container") << "definitely-not-a-container" << "h264" << true << false;
  QTest::newRow("empty-codec") << "mp4" << "" << true << false;

  // Audio matrix
  QTest::newRow("webm-opus") << "webm" << "opus" << false << true;
  QTest::newRow("webm-aac-rejected") << "webm" << "aac" << false << false;
  QTest::newRow("mp4-aac") << "mp4" << "aac" << false << true;
  QTest::newRow("mp3-mp3") << "mp3" << "mp3" << false << true;
  QTest::newRow("flac-flac") << "flac" << "flac" << false << true;
  QTest::newRow("ogg-vorbis") << "ogg" << "vorbis" << false << true;
  QTest::newRow("opus-opus") << "opus" << "opus" << false << true;
  QTest::newRow("ac3-ac3") << "ac3" << "ac3" << false << true;
  QTest::newRow("wma-wmav2") << "wma" << "wmav2" << false << true;
  QTest::newRow("wav-pcm") << "wav" << "pcm_s16le" << false << true;
  QTest::newRow("mxf-pcm") << "mxf" << "pcm_s24le" << false << true;
  QTest::newRow("unknown-audio") << "definitely-not-a-container" << "aac" << false << false;
}

void TestFFmpegService::canStreamCopy_matrix() {
  QFETCH(QString, container);
  QFETCH(QString, codec);
  QFETCH(bool, isVideo);
  QFETCH(bool, expected);
  QCOMPARE(m_service->canStreamCopy(container, codec, isVideo), expected);
}

void TestFFmpegService::canStreamCopy_falsePositivesAreReallyCopyable() {
  // canStreamCopy() promises that `-c:v copy` into the container works.  ProRes
  // is accepted for mp4/m4v but those muxers have no ProRes codec tag.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString proresMov = dir.filePath(QStringLiteral("source.mov"));
  const auto encode =
      FFChanTest::runProcess(FFChanTest::ffmpegBin(),
                             {QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"),
                              FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), QStringLiteral("-t"),
                              QStringLiteral("1"), QStringLiteral("-c:v"), QStringLiteral("prores_ks"),
                              QStringLiteral("-profile:v"), QStringLiteral("0"), QStringLiteral("-an"), proresMov});
  QVERIFY2(encode.ok(), qPrintable(QStringLiteral("could not build a ProRes fixture: %1").arg(encode.stderrText())));
  QCOMPARE(parseProbe(proresMov).video.value("codec_name").toString(), QStringLiteral("prores"));

  for (const QString &container : {QStringLiteral("mp4"), QStringLiteral("m4v")}) {
    QVERIFY2(!m_service->canStreamCopy(container, QStringLiteral("prores"), true),
             qPrintable(QStringLiteral("%1 must not claim ProRes is stream-copyable").arg(container)));
  }
  QVERIFY(m_service->canStreamCopy(QStringLiteral("mov"), QStringLiteral("prores"), true));
}

void TestFFmpegService::canStreamCopy_falseNegativesAreActuallyCopyable() {
  // These copies are supported by ffmpeg but canStreamCopy() rejects them.
  struct Case {
    QString container;
    QString codec;
    QString fixture;
  };
  const QList<Case> cases{
      {QStringLiteral("avi"), QStringLiteral("mp3"), QStringLiteral("sample_audio.mp3")},
      {QStringLiteral("mp4"), QStringLiteral("flac"), QStringLiteral("sample_audio.flac")},
  };

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QStringList failures;
  for (const Case &c : cases) {
    if (m_service->canStreamCopy(c.container, c.codec, false))
      continue; // no defect here
    const QString output = dir.filePath(QStringLiteral("copy.") + c.container);
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(),
                                               {QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
                                                QStringLiteral("-i"), FFChanTest::fixturePath(c.fixture),
                                                QStringLiteral("-c:a"), QStringLiteral("copy"), output});
    if (result.ok()) {
      failures
          << QStringLiteral("%1/%2: canStreamCopy() returned false but stream copy succeeds").arg(c.container, c.codec);
    }
  }

  QVERIFY2(failures.isEmpty(), qPrintable(QStringLiteral("canStreamCopy() rejects supported audio stream copies:\n") +
                                          failures.join(QStringLiteral("\n"))));
}

void TestFFmpegService::compatibleCodecMatrix_offeredCombinationsAreUsable() {
  // Every codec the UI offers for a container must be muxable by ffmpeg.
  struct Case {
    QString container;
    QString kind; // "video" or "audio"
    QString codec;
  };
  const QList<Case> cases{
      {QStringLiteral("mp4"), QStringLiteral("video"), QStringLiteral("prores_ks")},
      {QStringLiteral("m4v"), QStringLiteral("video"), QStringLiteral("prores_ks")},
      {QStringLiteral("3gp"), QStringLiteral("video"), QStringLiteral("h263p")},
      {QStringLiteral("caf"), QStringLiteral("audio"), QStringLiteral("aac")},
      {QStringLiteral("caf"), QStringLiteral("audio"), QStringLiteral("libopus")},
      {QStringLiteral("avi"), QStringLiteral("audio"), QStringLiteral("libopus")},
      {QStringLiteral("3gp"), QStringLiteral("audio"), QStringLiteral("libopencore_amrnb")},
  };

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QStringList failures;

  for (const Case &c : cases) {
    const QStringList offered = c.kind == QStringLiteral("video")
                                    ? optionIds(m_service->compatibleVideoCodecs(c.container))
                                    : optionIds(m_service->compatibleAudioCodecs(c.container));
    if (!offered.contains(c.codec)) {
      // Incompatible combinations removed from the offered list pass by construction.
      continue;
    }

    QVariantMap opts;
    opts["inputPath"] = input;
    opts["outputPath"] = dir.filePath(QStringLiteral("out.") + c.container);
    opts["container"] = c.container;
    opts["startTime"] = 0.0;
    opts["endTime"] = 1.0;
    opts["preset"] = QStringLiteral("ultrafast");
    opts["crf"] = 28;
    opts["audioBitrateKbps"] = 128;

    const bool audioOnly = m_service->isAudioOnlyContainer(c.container);
    if (c.kind == QStringLiteral("video")) {
      opts["videoCodec"] = c.codec;
      opts["audioCodec"] = QStringLiteral("aac");
    } else {
      opts["videoCodec"] = audioOnly ? QStringLiteral("none") : QStringLiteral("libx264");
      opts["audioCodec"] = c.codec;
    }

    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service->buildTranscodeArgs(opts));
    if (!result.ok()) {
      failures
          << QStringLiteral("%1/%2/%3: mux/encode failed: %4").arg(c.container, c.kind, c.codec, stderrSummary(result));
    }
  }

  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral("codec lists advertise container/codec combinations ffmpeg cannot mux:\n") +
                      failures.join(QStringLiteral("\n"))));
}

void TestFFmpegService::codecLists_includeDetectedHwEncoders() {
  const QStringList mp4Video = optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mp4")));
  QVERIFY(mp4Video.contains(QStringLiteral("libx264")));
  QVERIFY(mp4Video.contains(QStringLiteral("libx265")));
  QVERIFY(mp4Video.contains(QStringLiteral("copy")));
  QVERIFY(mp4Video.contains(QStringLiteral("none")));

  const QStringList mp3Video = optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mp3")));
  QCOMPARE(mp3Video, QStringList{QStringLiteral("none")});

  const QStringList webmVideo = optionIds(m_service->compatibleVideoCodecs(QStringLiteral("webm")));
  QVERIFY(webmVideo.contains(QStringLiteral("libvpx-vp9")));
  QVERIFY(!webmVideo.contains(QStringLiteral("libx264")));

  if (m_service->hwEncoders().contains(QStringLiteral("h264_vaapi"))) {
    QVERIFY2(optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mkv"))).contains(QStringLiteral("h264_vaapi")),
             "detected h264_vaapi encoder is missing from the MKV codec list");
  }

  const QStringList wavAudio = optionIds(m_service->compatibleAudioCodecs(QStringLiteral("wav")));
  QVERIFY(wavAudio.contains(QStringLiteral("pcm_s16le")));
  QVERIFY(wavAudio.contains(QStringLiteral("pcm_s24le")));
  QVERIFY(wavAudio.contains(QStringLiteral("pcm_f32le")));
}

void TestFFmpegService::containers_areUniqueAndClassified() {
  const QStringList containers = m_service->availableContainers();
  QVERIFY(!containers.isEmpty());
  QCOMPARE(QSet<QString>(containers.cbegin(), containers.cend()).size(), containers.size());
  for (const QString &container : containers) {
    QCOMPARE(container, container.toLower());
    QVERIFY(!m_service->compatibleVideoCodecs(container).isEmpty());
    QVERIFY(!m_service->compatibleAudioCodecs(container).isEmpty());
  }
  for (const QString &required : {QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("webm"),
                                  QStringLiteral("mp3"), QStringLiteral("flac")}) {
    QVERIFY2(containers.contains(required), qPrintable(required));
  }

  const QStringList audioOnly{QStringLiteral("mp3"), QStringLiteral("m4a"), QStringLiteral("flac"),
                              QStringLiteral("wav"), QStringLiteral("ogg"), QStringLiteral("opus"),
                              QStringLiteral("aac"), QStringLiteral("ac3"), QStringLiteral("aiff"),
                              QStringLiteral("wma"), QStringLiteral("amr"), QStringLiteral("wv"),
                              QStringLiteral("mka"), QStringLiteral("caf"), QStringLiteral("au")};
  for (const QString &container : audioOnly) {
    QVERIFY2(m_service->isAudioOnlyContainer(container), qPrintable(container));
  }
  QVERIFY(m_service->isAudioOnlyContainer(QStringLiteral("MP3"))); // case insensitive
  for (const QString &container : {QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("webm"),
                                   QStringLiteral("mov"), QStringLiteral("avi"), QStringLiteral("ts"),
                                   QStringLiteral("wmv"), QStringLiteral("mpg"), QStringLiteral("mxf")}) {
    QVERIFY2(!m_service->isAudioOnlyContainer(container), qPrintable(container));
  }
}

void TestFFmpegService::formatTime_formats_data() {
  QTest::addColumn<double>("seconds");
  QTest::addColumn<QString>("expected");

  QTest::newRow("zero") << 0.0 << "00:00.0";
  QTest::newRow("negative") << -5.0 << "00:00.0";
  QTest::newRow("five") << 5.0 << "00:05.0";
  QTest::newRow("61.2") << 61.2 << "01:01.2";
  QTest::newRow("3599.9") << 3599.9 << "59:59.9";
  QTest::newRow("3600") << 3600.0 << "01:00:00.0";
  QTest::newRow("3661.25") << 3661.25 << "01:01:01.2";
  QTest::newRow("0.149") << 0.149 << "00:00.1";
}

void TestFFmpegService::formatTime_formats() {
  QFETCH(double, seconds);
  QFETCH(QString, expected);
  QCOMPARE(m_service->formatTime(seconds), expected);
}

void TestFFmpegService::suggestOutputPath_cases() {
  QCOMPARE(m_service->suggestOutputPath(QStringLiteral("/tmp/clip.final.mp4"), QStringLiteral("webm"),
                                        QStringLiteral("_out")),
           QStringLiteral("/tmp/clip.final_out.webm"));
  QCOMPARE(
      m_service->suggestOutputPath(QStringLiteral("/tmp/clip.mp4"), QStringLiteral(".mkv"), QStringLiteral("_preview")),
      QStringLiteral("/tmp/clip_preview.mkv"));
  QCOMPARE(m_service->suggestOutputPath(QStringLiteral("/tmp/clip.mp4"), QStringLiteral("gif"), QString()),
           QStringLiteral("/tmp/clip.gif"));
  QVERIFY(m_service->suggestOutputPath(QString(), QStringLiteral("mp4")).isEmpty());
}

void TestFFmpegService::formatCommand_quotesSpaces() {
  const QString command = m_service->formatCommand(
      {QStringLiteral("-i"), QStringLiteral("/tmp/a b.mp4"), QStringLiteral("-vf"), QStringLiteral("scale=1:1")});
  QVERIFY(command.startsWith(m_service->ffmpegPath() + QLatin1Char(' ')));
#if defined(Q_OS_WIN)
  QVERIFY2(command.contains(QStringLiteral("\"/tmp/a b.mp4\"")),
           qPrintable(QStringLiteral("space-containing argument was not quoted: %1").arg(command)));
#else
  QVERIFY2(command.contains(QStringLiteral("'/tmp/a b.mp4'")),
           qPrintable(QStringLiteral("space-containing argument was not quoted: %1").arg(command)));
#endif
  QVERIFY(command.contains(QStringLiteral("-vf scale=1:1")));

  const QString plain = m_service->formatCommand({QStringLiteral("-i"), QStringLiteral("/tmp/a.mp4")});
  QVERIFY(plain.contains(QStringLiteral("-i /tmp/a.mp4")));
  QVERIFY(!plain.contains(QStringLiteral("\"/tmp/a.mp4\"")));
  QVERIFY(!plain.contains(QStringLiteral("'/tmp/a.mp4'")));
}

void TestFFmpegService::mediaFileClassification_extensionAndProbeFallback() {
  QVERIFY(m_service->isMediaFile(QStringLiteral("clip.mp4")));
  QVERIFY(m_service->isMediaFile(QStringLiteral("clip.mkv")));
  QVERIFY(m_service->isMediaFile(QStringLiteral("clip.mp3")));
  QVERIFY(m_service->isMediaFile(QStringLiteral("clip.gif")));
  QVERIFY(!m_service->isMediaFile(QStringLiteral("image.png")));
  QVERIFY(!m_service->isMediaFile(QStringLiteral("image.webp")));
  QVERIFY(!m_service->isMediaFile(QStringLiteral("doc.docx")));
  QVERIFY(!m_service->isMediaFile(QStringLiteral("doc.md")));

  QVERIFY(m_service->isImageFile(QStringLiteral("image.png")));
  QVERIFY(m_service->isImageFile(QStringLiteral("image.JPG")));
  QVERIFY(m_service->isImageFile(QStringLiteral("anim.webp")));
  QVERIFY(!m_service->isImageFile(QStringLiteral("clip.mp4")));

  QVERIFY(m_service->isDocumentFile(QStringLiteral("a.pdf")));
  QVERIFY(m_service->isDocumentFile(QStringLiteral("a.docx")));
  QVERIFY(m_service->isDocumentFile(QStringLiteral("a.md")));
  QVERIFY(m_service->isDocumentFile(QStringLiteral("a.json")));
  QVERIFY(!m_service->isDocumentFile(QStringLiteral("clip.mp4")));

  // Standalone subtitle files are their own category: neither media nor documents.
  QVERIFY(m_service->isSubtitleFile(QStringLiteral("movie.srt")));
  QVERIFY(m_service->isSubtitleFile(QStringLiteral("movie.ASS")));
  QVERIFY(m_service->isSubtitleFile(QStringLiteral("movie.vtt")));
  QVERIFY(m_service->isSubtitleFile(QStringLiteral("movie.ssa")));
  QVERIFY(m_service->isSubtitleFile(QStringLiteral("movie.sub")));
  QVERIFY(!m_service->isSubtitleFile(QStringLiteral("clip.mp4")));
  QVERIFY(!m_service->isSubtitleFile(QStringLiteral("image.png")));
  QVERIFY2(!m_service->isMediaFile(QStringLiteral("movie.srt")),
           "a dropped subtitle must never be loaded as the video itself");
  QVERIFY2(!m_service->isMediaFile(QStringLiteral("movie.ass")),
           "a dropped subtitle must never be loaded as the video itself");

  // Unknown extension falls back to an actual ffprobe of the file content.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString mediaCopy = dir.filePath(QStringLiteral("clip.weird"));
  QVERIFY(QFile::copy(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), mediaCopy));
  QVERIFY2(m_service->isMediaFile(mediaCopy), "probe fallback failed for a valid media file with an unknown extension");

  const QString imageCopy = dir.filePath(QStringLiteral("picture.weird"));
  QVERIFY(QFile::copy(FFChanTest::fixturePath(QStringLiteral("sample_image.png")), imageCopy));
  QVERIFY2(!m_service->isMediaFile(imageCopy),
           "a still image with an unknown extension must not be classified as media");
}

void TestFFmpegService::staleTempFiles_cleanedOnStartup_butOwnPidPreserved() {
  const QDir tempDir = QDir::temp();
  const qint64 selfPid = QCoreApplication::applicationPid();
  const QString deadFile = tempDir.filePath(QStringLiteral("ffchan_compat_99999999_1.mp4"));
  const QString deadPoster = tempDir.filePath(QStringLiteral("ffchan_poster_99999999_2.jpg"));
  const QString ownFile = tempDir.filePath(QStringLiteral("ffchan_compat_%1_99.mp4").arg(selfPid));

  auto touch = [](const QString &p) {
    QFile f(p);
    if (!f.open(QIODevice::WriteOnly))
      return false;
    f.write("x");
    return true;
  };
  QVERIFY(touch(deadFile));
  QVERIFY(touch(deadPoster));
  QVERIFY(touch(ownFile));

  FFmpegService svc;
  QVERIFY(!QFileInfo::exists(deadFile));
  QVERIFY(!QFileInfo::exists(deadPoster));
  QVERIFY(QFileInfo::exists(ownFile));

  QFile::remove(ownFile);
}

// ---------------------------------------------------------------------------
// 9. Round-3 P1/P2 regressions
// ---------------------------------------------------------------------------

void TestFFmpegService::subtitleBurn_escapesHostileFilenames() {
  if (!m_service->subtitleBurnAvailable())
    QSKIP("Local FFmpeg has no libass-backed `subtitles` filter");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("black.mp4"));
  QVERIFY2(generateBlackClip(input, 1.5), "could not generate the burn-in source clip");

  struct Case {
    QString fileName;
    bool staged;
  };
  QList<Case> cases{{QStringLiteral("Bob's.srt"), true}};
#if !defined(Q_OS_WIN)
  // ':' cannot appear in a Windows file name, so the drive-letter escaping is
  // only constructible on POSIX (the generated filter text is identical).
  cases.append({QStringLiteral("win:drive.srt"), false});
#endif
  cases.append({QStringLiteral("字幕, 空格.srt"), false});

  int index = 0;
  for (const Case &testCase : cases) {
    const QString subtitlePath = dir.filePath(testCase.fileName);
    QVERIFY(!writeTextFile(subtitlePath, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nFFChan burn\n")).isEmpty());

    const QString output = dir.filePath(QStringLiteral("burn_%1.mp4").arg(index++));
    QVariantMap opts = transcodeOpts(input, output);
    opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
    opts[QStringLiteral("crf")] = 30;
    opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
    opts[QStringLiteral("subtitlePath")] = subtitlePath;
    opts[QStringLiteral("subtitleMode")] = QStringLiteral("burn");
    opts[QStringLiteral("subtitleFont")] = QStringLiteral("DejaVu Sans");
    opts[QStringLiteral("subtitleFontSize")] = 32;

    const QStringList args = m_service->buildTranscodeArgs(opts);
    const QString vf = argValue(args, QStringLiteral("-vf"));
    QVERIFY2(vf.contains(QStringLiteral("subtitles=filename=")),
             qPrintable(QStringLiteral("%1: burn filter missing (%2)").arg(testCase.fileName, vf)));
    const QString filterPath = subtitlesFilterFilename(vf);
    QVERIFY(!filterPath.isEmpty());

    if (testCase.staged) {
      QVERIFY2(filterPath.contains(QStringLiteral("ffchan_sub_")),
               qPrintable(QStringLiteral("an apostrophe name must be staged, got %1").arg(filterPath)));
      QVERIFY2(QFileInfo::exists(filterPath), qPrintable("staged subtitle missing: " + filterPath));
      QFile staged(filterPath);
      QVERIFY(staged.open(QIODevice::ReadOnly));
      QVERIFY(staged.readAll().contains("FFChan burn"));
    } else {
      QVERIFY2(!filterPath.contains(QStringLiteral("ffchan_sub_")),
               qPrintable(QStringLiteral("escapable name must not be staged: %1").arg(filterPath)));
    }

    if (testCase.fileName.contains(QLatin1Char(':'))) {
      QVERIFY2(vf.contains(QStringLiteral("win\\:drive.srt")),
               qPrintable(QStringLiteral("drive-letter colon was not escaped: %1").arg(vf)));
    }
    if (testCase.fileName.contains(QStringLiteral("字幕"))) {
      QVERIFY2(filterPath.contains(QStringLiteral("字幕")),
               qPrintable(QStringLiteral("CJK name mangled: %1").arg(filterPath)));
    }

    // The whole point of the escaping is that FFmpeg actually opens the file.
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
    QVERIFY2(result.ok(),
             qPrintable(QStringLiteral("%1 burn failed: %2").arg(testCase.fileName, stderrSummary(result, 3))));
    const MediaInfo info = parseProbe(output);
    QVERIFY(info.parsed);
    QVERIFY2(!FFChanTest::probeJson(output).contains("\"codec_type\":\"subtitle\""),
             "burn-in must not create a subtitle stream");
    QVERIFY2(decodesCleanly(output), "burn-in output contains decode errors");
    if (testCase.fileName.contains(QStringLiteral("字幕"))) {
      QVERIFY2(maxLumaAt(output, 0.4) > 100, "the burned subtitle text is missing from the rendered picture");
    }
  }
}

void TestFFmpegService::subtitleBurn_copyFallsBackToContainerCodec() {
  if (!m_service->subtitleBurnAvailable())
    QSKIP("Local FFmpeg has no libass-backed `subtitles` filter");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("in.mp4"));
  QVERIFY(generateBlackClip(input, 1.0));
  const QString subtitlePath = dir.filePath(QStringLiteral("sub.srt"));
  QVERIFY(!writeTextFile(subtitlePath, QStringLiteral("1\n00:00:00,000 --> 00:00:00,800\nCopy fallback\n")).isEmpty());

  auto burnCopyArgs = [&](const QString &container, const QString &ext, const QString &audioCodec) {
    QVariantMap opts = transcodeOpts(input, dir.filePath(QStringLiteral("out.") + ext), container);
    opts[QStringLiteral("videoCodec")] = QStringLiteral("copy");
    opts[QStringLiteral("audioCodec")] = audioCodec;
    opts[QStringLiteral("subtitlePath")] = subtitlePath;
    opts[QStringLiteral("subtitleMode")] = QStringLiteral("burn");
    opts[QStringLiteral("subtitleFont")] = QStringLiteral("DejaVu Sans");
    opts[QStringLiteral("subtitleFontSize")] = 28;
    opts[QStringLiteral("videoBitrateKbps")] = 500;
    return opts;
  };

  struct Case {
    QString container;
    QString extension;
    QString audioCodec;
    QString expectedVideoCodec;
  };
  const QList<Case> cases{
      {QStringLiteral("webm"), QStringLiteral("webm"), QStringLiteral("libopus"), QStringLiteral("libvpx-vp9")},
      {QStringLiteral("ogv"), QStringLiteral("ogv"), QStringLiteral("libvorbis"), QStringLiteral("libtheora")},
      {QStringLiteral("m1v"), QStringLiteral("m1v"), QStringLiteral("none"), QStringLiteral("mpeg1video")},
      {QStringLiteral("amv"), QStringLiteral("amv"), QStringLiteral("adpcm_ima_amv"), QStringLiteral("amv")},
  };
  for (const Case &testCase : cases) {
    const QStringList args =
        m_service->buildTranscodeArgs(burnCopyArgs(testCase.container, testCase.extension, testCase.audioCodec));
    const QString codec = argValue(args, QStringLiteral("-c:v"));
    QVERIFY2(codec == testCase.expectedVideoCodec,
             qPrintable(QStringLiteral("%1 + copy + burn picked %2 instead of %3")
                            .arg(testCase.container, codec, testCase.expectedVideoCodec)));
    QVERIFY2(codec != QStringLiteral("copy"), "burn-in must always re-encode");
  }

  // Real WebM encode: VP9 is the only legal burn-in fallback for that muxer.
  const QVariantMap webmOpts = burnCopyArgs(QStringLiteral("webm"), QStringLiteral("webm"), QStringLiteral("libopus"));
  const QString webmOut = webmOpts.value(QStringLiteral("outputPath")).toString();
  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service->buildTranscodeArgs(webmOpts), 120000);
  QVERIFY2(result.ok(), qPrintable("WebM burn-in + copy failed: " + stderrSummary(result, 3)));
  const MediaInfo info = parseProbe(webmOut);
  QVERIFY(info.parsed);
  QCOMPARE(info.video.value(QStringLiteral("codec_name")).toString(), QStringLiteral("vp9"));
  QVERIFY2(!FFChanTest::probeJson(webmOut).contains("\"codec_type\":\"subtitle\""),
           "burn-in must not create a subtitle stream");
}

void TestFFmpegService::subtitleBurnAvailability_matchesFilterProbe() {
  const auto filters = FFChanTest::runProcess(FFChanTest::ffmpegBin(),
                                              {QStringLiteral("-hide_banner"), QStringLiteral("-filters")}, 30000);
  QVERIFY(filters.ok());
  bool hasSubtitles = false;
  for (const QString &line : filters.stdoutText().split(QLatin1Char('\n'))) {
    const QStringList parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() >= 2 && parts.at(1) == QStringLiteral("subtitles")) {
      hasSubtitles = true;
      break;
    }
  }
  QCOMPARE(m_service->subtitleBurnAvailable(), hasSubtitles);
}

void TestFFmpegService::subtitleTrim_offsetsBurnAndSoftPaths() {
  if (!m_service->subtitleBurnAvailable())
    QSKIP("Local FFmpeg has no libass-backed `subtitles` filter");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("black.mp4"));
  QVERIFY(generateBlackClip(input, 3.0));

  const QString earlySrt = dir.filePath(QStringLiteral("early.srt"));
  QVERIFY(!writeTextFile(earlySrt, QStringLiteral("1\n00:00:00,000 --> 00:00:00,800\nEARLY\n")).isEmpty());
  const QString lateSrt = dir.filePath(QStringLiteral("late.srt"));
  QVERIFY(!writeTextFile(lateSrt, QStringLiteral("1\n00:00:02,200 --> 00:00:02,900\nLATE\n")).isEmpty());

  auto burnArgs = [&](const QString &subtitle, const QString &name, double startTime) {
    QVariantMap opts = transcodeOpts(input, dir.filePath(name));
    opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
    opts[QStringLiteral("crf")] = 25;
    opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
    opts[QStringLiteral("startTime")] = startTime;
    opts[QStringLiteral("endTime")] = 3.0;
    opts[QStringLiteral("subtitlePath")] = subtitle;
    opts[QStringLiteral("subtitleMode")] = QStringLiteral("burn");
    opts[QStringLiteral("subtitleFont")] = QStringLiteral("DejaVu Sans");
    opts[QStringLiteral("subtitleFontSize")] = 40;
    return m_service->buildTranscodeArgs(opts);
  };

  // Late line (source 2.2 s) must land at output ~0.2 s after a -ss 2 trim.
  const QStringList lateArgs = burnArgs(lateSrt, QStringLiteral("late.mp4"), 2.0);
  const auto lateResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), lateArgs, 120000);
  QVERIFY2(lateResult.ok(), qPrintable("trim + burn (late) failed: " + stderrSummary(lateResult, 3)));
  QVERIFY2(maxLumaAt(lateArgs.last(), 0.5) > 100,
           "trim + burn dropped a subtitle that belongs at the start of the clip");

  // Early line (source 0-0.8 s) is outside the trim window: nothing may render.
  const QStringList earlyArgs = burnArgs(earlySrt, QStringLiteral("early.mp4"), 2.0);
  const auto earlyResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), earlyArgs, 120000);
  QVERIFY2(earlyResult.ok(), qPrintable("trim + burn (early) failed: " + stderrSummary(earlyResult, 3)));
  QCOMPARE(maxLumaAt(earlyArgs.last(), 0.5), 0);

  // Control: the same early line does render when the clip is not trimmed.
  const QStringList controlArgs = burnArgs(earlySrt, QStringLiteral("control.mp4"), 0.0);
  const auto controlResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), controlArgs, 120000);
  QVERIFY2(controlResult.ok(), qPrintable("burn control failed: " + stderrSummary(controlResult, 3)));
  QVERIFY(maxLumaAt(controlArgs.last(), 0.5) > 100);

  // Soft subtitles: the subtitle input must be seeked by the same -ss, so the
  // late event starts at ~0.2 s instead of 2.2 s in the trimmed output.
  QVariantMap softOpts = transcodeOpts(input, dir.filePath(QStringLiteral("soft.mkv")), QStringLiteral("mkv"));
  softOpts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
  softOpts[QStringLiteral("crf")] = 25;
  softOpts[QStringLiteral("startTime")] = 2.0;
  softOpts[QStringLiteral("endTime")] = 3.0;
  softOpts[QStringLiteral("subtitlePath")] = lateSrt;
  softOpts[QStringLiteral("subtitleMode")] = QStringLiteral("soft");
  const QStringList softArgs = m_service->buildTranscodeArgs(softOpts);
  QVERIFY2(argValues(softArgs, QStringLiteral("-ss")).size() == 2,
           "the main input and the subtitle input must both be seeked by startTime");
  const auto softResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), softArgs, 120000);
  QVERIFY2(softResult.ok(), qPrintable("soft subtitle trim failed: " + stderrSummary(softResult, 3)));
  const QStringList pts = subtitlePacketPts(softOpts.value(QStringLiteral("outputPath")).toString());
  QVERIFY2(!pts.isEmpty(), "trimmed soft-subtitle output lost every subtitle packet");
  for (const QString &value : pts) {
    QVERIFY2(value.toDouble() < 1.0,
             qPrintable(QStringLiteral("subtitle packet still uses the un-shifted timeline: %1s").arg(value)));
  }
  QVERIFY2(qAbs(pts.first().toDouble() - 0.2) < 0.2,
           qPrintable(QStringLiteral("expected the 2.2 s line at ~0.2 s, got %1").arg(pts.first())));
}

// ---------------------------------------------------------------------------
// 9b. Subtitle overhaul: multi-track soft subs, bilingual burn, embedded
//     discovery, cue preview, remove-sidecar and codec-constraint metadata.
// ---------------------------------------------------------------------------

void TestFFmpegService::subtitleTracks_softMultiTrackMappingAndMetadata() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString chi = dir.filePath(QStringLiteral("chi.srt"));
  const QString eng = dir.filePath(QStringLiteral("eng.srt"));
  QVERIFY(!writeTextFile(chi, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\n简体中文\n")).isEmpty());
  QVERIFY(!writeTextFile(eng, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nEnglish line\n")).isEmpty());

  const QString output = dir.filePath(QStringLiteral("multi.mkv"));
  QVariantMap opts = transcodeOpts(input, output, QStringLiteral("mkv"));
  opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
  opts[QStringLiteral("crf")] = 32;
  QVariantMap chinese;
  chinese[QStringLiteral("source")] = QStringLiteral("external");
  chinese[QStringLiteral("path")] = chi;
  chinese[QStringLiteral("language")] = QStringLiteral("chi");
  chinese[QStringLiteral("title")] = QStringLiteral("简体中文");
  chinese[QStringLiteral("default")] = true;
  chinese[QStringLiteral("forced")] = false;
  chinese[QStringLiteral("mode")] = QStringLiteral("soft");
  QVariantMap english = chinese;
  english[QStringLiteral("path")] = eng;
  english[QStringLiteral("language")] = QStringLiteral("eng");
  english[QStringLiteral("title")] = QStringLiteral("English");
  english[QStringLiteral("default")] = false;
  english[QStringLiteral("forced")] = true;
  opts[QStringLiteral("subtitleTracks")] = QVariantList{chinese, english};

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QVERIFY(!args.isEmpty());
  QCOMPARE(argValue(args, QStringLiteral("-c:s")), QStringLiteral("srt"));
  QCOMPARE(argValues(args, QStringLiteral("-map")), (QStringList{QStringLiteral("0:v:0"), QStringLiteral("0:a:0?"),
                                                                 QStringLiteral("1:s:0"), QStringLiteral("2:s:0")}));
  QCOMPARE(keyedValues(args, QStringLiteral("-metadata:s:s:0")),
           (QStringList{QStringLiteral("language=chi"), QStringLiteral("title=简体中文")}));
  QCOMPARE(keyedValues(args, QStringLiteral("-metadata:s:s:1")),
           (QStringList{QStringLiteral("language=eng"), QStringLiteral("title=English")}));
  QCOMPARE(argValue(args, QStringLiteral("-disposition:s:0")), QStringLiteral("default"));
  QCOMPARE(argValue(args, QStringLiteral("-disposition:s:1")), QStringLiteral("forced"));
  QVERIFY2(!args.contains(QStringLiteral("-sn")), "soft tracks must not be disabled by -sn");

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
  QVERIFY2(result.ok(), qPrintable("multi-track soft encode failed: " + stderrSummary(result, 3)));
  QVERIFY(hasSubtitleStream(output));
  const QByteArray json = FFChanTest::probeJson(output);
  QCOMPARE(json.count("\"codec_name\": \"subrip\""), 2);
  QVERIFY2(json.contains("\"language\": \"chi\""), "first soft track lost its language metadata");
  QVERIFY2(json.contains("\"language\": \"eng\""), "second soft track lost its language metadata");
  QVERIFY2(json.contains("\"title\": \"简体中文\""), "first soft track lost its title metadata");
  QVERIFY2(json.contains("\"title\": \"English\""), "second soft track lost its title metadata");
  QVERIFY2(json.contains("\"forced\": 1"), "forced disposition was not written");
  QVERIFY2(decodesCleanly(output), "multi-track soft output has decode errors");
}

void TestFFmpegService::subtitleTracks_legacyKeysMapIntoSingleTrack() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString subtitle = dir.filePath(QStringLiteral("legacy.srt"));
  QVERIFY(!writeTextFile(subtitle, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nLegacy\n")).isEmpty());

  QVariantMap softOpts = transcodeOpts(input, dir.filePath(QStringLiteral("legacy.mkv")), QStringLiteral("mkv"));
  softOpts[QStringLiteral("subtitlePath")] = subtitle;
  softOpts[QStringLiteral("subtitleMode")] = QStringLiteral("soft");
  softOpts[QStringLiteral("subtitleLanguage")] = QStringLiteral("chi");
  softOpts[QStringLiteral("subtitleTitle")] = QStringLiteral("Legacy title");
  const QStringList softArgs = m_service->buildTranscodeArgs(softOpts);
  QCOMPARE(argValue(softArgs, QStringLiteral("-c:s")), QStringLiteral("srt"));
  QCOMPARE(keyedValues(softArgs, QStringLiteral("-metadata:s:s:0")),
           (QStringList{QStringLiteral("language=chi"), QStringLiteral("title=Legacy title")}));
  QCOMPARE(argValue(softArgs, QStringLiteral("-disposition:s:0")), QStringLiteral("0"));
  QCOMPARE(argValues(softArgs, QStringLiteral("-map")),
           (QStringList{QStringLiteral("0:v:0"), QStringLiteral("0:a:0?"), QStringLiteral("1:s:0")}));

  // The legacy font/size keys must still drive the burn-in style.
  QVariantMap burnOpts = transcodeOpts(input, dir.filePath(QStringLiteral("legacy_burn.mp4")));
  burnOpts[QStringLiteral("audioCodec")] = QStringLiteral("none");
  burnOpts[QStringLiteral("subtitlePath")] = subtitle;
  burnOpts[QStringLiteral("subtitleMode")] = QStringLiteral("burn");
  burnOpts[QStringLiteral("subtitleFont")] = QStringLiteral("DejaVu Sans");
  burnOpts[QStringLiteral("subtitleFontSize")] = 30;
  const QStringList burnArgs = m_service->buildTranscodeArgs(burnOpts);
  const QString vf = argValue(burnArgs, QStringLiteral("-vf"));
  QVERIFY(vf.contains(QStringLiteral("subtitles=filename=")));
  const QStringList styles = forceStyleBodies(vf);
  QCOMPARE(styles.size(), 1);
  QVERIFY2(styles.first().contains(QStringLiteral("FontName=DejaVu Sans")), qPrintable(styles.first()));
  QVERIFY2(styles.first().contains(QStringLiteral("FontSize=30")), qPrintable(styles.first()));
}

void TestFFmpegService::subtitleTracks_sidecarAndUnknownModeFallBackToNone() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString subtitle = dir.filePath(QStringLiteral("sub.srt"));
  QVERIFY(!writeTextFile(subtitle, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nSidecar\n")).isEmpty());

  for (const QString &mode : {QStringLiteral("sidecar"), QStringLiteral("bogus-mode")}) {
    QVariantMap opts = transcodeOpts(input, dir.filePath(QStringLiteral("out.mp4")));
    opts[QStringLiteral("subtitlePath")] = subtitle;
    opts[QStringLiteral("subtitleMode")] = mode;
    const QStringList args = m_service->buildTranscodeArgs(opts);
    QVERIFY2(!args.contains(QStringLiteral("-c:s")), qPrintable("removed mode leaked -c:s: " + mode));
    QVERIFY2(!args.join(QLatin1Char(' ')).contains(QStringLiteral("subtitles=")),
             qPrintable("removed mode leaked a burn filter: " + mode));
    QVERIFY2(!args.contains(subtitle), qPrintable("removed mode still added the subtitle input: " + mode));
    QVERIFY2(args.contains(QStringLiteral("-sn")), "no-subtitle outputs must disable subtitle streams");
  }

  // Explicit tracks with a removed/unknown mode are reported by the plan and
  // encoded as "none" instead of failing the whole transcode.
  QVariantMap track;
  track[QStringLiteral("source")] = QStringLiteral("external");
  track[QStringLiteral("path")] = subtitle;
  track[QStringLiteral("mode")] = QStringLiteral("sidecar");
  QVariantMap planOpts = transcodeOpts(input, dir.filePath(QStringLiteral("plan.mkv")), QStringLiteral("mkv"));
  planOpts[QStringLiteral("subtitleTracks")] = QVariantList{track};
  const QVariantList plan = m_service->resolveSubtitlePlan(planOpts).value(QStringLiteral("tracks")).toList();
  QCOMPARE(plan.size(), 1);
  QCOMPARE(plan.first().toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("none"));
  QVERIFY2(plan.first().toMap().value(QStringLiteral("reason")).toString().contains(QStringLiteral("unknown-mode")),
           "removed subtitle modes must be reported as unknown-mode");
  const QStringList args = m_service->buildTranscodeArgs(planOpts);
  QVERIFY(!args.contains(QStringLiteral("-c:s")));
  QVERIFY(!args.join(QLatin1Char(' ')).contains(QStringLiteral("subtitles=")));
}

void TestFFmpegService::subtitlePlan_reportsFallbacksAndLimits() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString subtitle = dir.filePath(QStringLiteral("ok.srt"));
  QVERIFY(!writeTextFile(subtitle, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nPlan\n")).isEmpty());

  auto externalTrack = [&](const QString &path, const QString &mode) {
    QVariantMap track;
    track[QStringLiteral("source")] = QStringLiteral("external");
    track[QStringLiteral("path")] = path;
    track[QStringLiteral("mode")] = mode;
    return track;
  };

  // AVI has no soft-subtitle codec -> burn-in fallback (libass is present on
  // this machine; the availability test above proves the probe is truthful).
  if (m_service->subtitleBurnAvailable()) {
    QVariantMap aviOpts = transcodeOpts(input, dir.filePath(QStringLiteral("plan.avi")), QStringLiteral("avi"));
    aviOpts[QStringLiteral("videoCodec")] = QStringLiteral("mpeg4");
    aviOpts[QStringLiteral("audioCodec")] = QStringLiteral("libmp3lame");
    aviOpts[QStringLiteral("subtitleTracks")] = QVariantList{externalTrack(subtitle, QStringLiteral("soft"))};
    const QVariantMap aviPlanResult = m_service->resolveSubtitlePlan(aviOpts);
    QVERIFY(aviPlanResult.value(QStringLiteral("reasons"))
                .toStringList()
                .contains(QStringLiteral("no-soft-subtitle-codec")));
    const QVariantList aviPlan = aviPlanResult.value(QStringLiteral("tracks")).toList();
    QCOMPARE(aviPlan.size(), 1);
    QCOMPARE(aviPlan.first().toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("burnMain"));
    QVERIFY(aviPlan.first()
                .toMap()
                .value(QStringLiteral("reason"))
                .toString()
                .contains(QStringLiteral("no-soft-subtitle-codec")));
    const QStringList args = m_service->buildTranscodeArgs(aviOpts);
    QVERIFY(args.join(QLatin1Char(' ')).contains(QStringLiteral("subtitles=filename=")));
    QVERIFY(!args.contains(QStringLiteral("-c:s")));
  }

  // Missing external file and a placeholder embedded index are explicit drops.
  QVariantMap missingOpts = transcodeOpts(input, dir.filePath(QStringLiteral("missing.mkv")), QStringLiteral("mkv"));
  missingOpts[QStringLiteral("subtitleTracks")] =
      QVariantList{externalTrack(dir.filePath(QStringLiteral("nope.srt")), QStringLiteral("soft"))};
  const QVariantList missingPlan = m_service->resolveSubtitlePlan(missingOpts).value(QStringLiteral("tracks")).toList();
  QCOMPARE(missingPlan.first().toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("none"));
  QVERIFY(missingPlan.first()
              .toMap()
              .value(QStringLiteral("reason"))
              .toString()
              .contains(QStringLiteral("subtitle-file-missing")));

  QVariantMap embedded;
  embedded[QStringLiteral("source")] = QStringLiteral("embedded");
  embedded[QStringLiteral("streamIndex")] = -1;
  embedded[QStringLiteral("mode")] = QStringLiteral("soft");
  QVariantMap badIndexOpts = transcodeOpts(input, dir.filePath(QStringLiteral("bad.mkv")), QStringLiteral("mkv"));
  badIndexOpts[QStringLiteral("subtitleTracks")] = QVariantList{embedded};
  const QVariantList badIndexPlan =
      m_service->resolveSubtitlePlan(badIndexOpts).value(QStringLiteral("tracks")).toList();
  QVERIFY(badIndexPlan.first()
              .toMap()
              .value(QStringLiteral("reason"))
              .toString()
              .contains(QStringLiteral("invalid-stream-index")));

  // Only the first two burn-in tracks are applied; extras are reported/dropped.
  const QString burnMainSrt = dir.filePath(QStringLiteral("burn_main.srt"));
  const QString burnSubSrt = dir.filePath(QStringLiteral("burn_sub.srt"));
  const QString burnExtraSrt = dir.filePath(QStringLiteral("burn_extra.srt"));
  QVERIFY(!writeTextFile(burnMainSrt, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nMain\n")).isEmpty());
  QVERIFY(!writeTextFile(burnSubSrt, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nSub\n")).isEmpty());
  QVERIFY(!writeTextFile(burnExtraSrt, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nExtra\n")).isEmpty());
  QVariantMap threeBurnOpts = transcodeOpts(input, dir.filePath(QStringLiteral("three.mp4")));
  threeBurnOpts[QStringLiteral("subtitleTracks")] = QVariantList{
      externalTrack(burnMainSrt, QStringLiteral("burnMain")), externalTrack(burnSubSrt, QStringLiteral("burnSub")),
      externalTrack(burnExtraSrt, QStringLiteral("burnMain"))};
  const QVariantList threePlan = m_service->resolveSubtitlePlan(threeBurnOpts).value(QStringLiteral("tracks")).toList();
  QCOMPARE(threePlan.size(), 3);
  QCOMPARE(threePlan.at(2).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("none"));
  QVERIFY(
      threePlan.at(2).toMap().value(QStringLiteral("reason")).toString().contains(QStringLiteral("burn-track-limit")));
  // Dropping an extra 3rd burn track is a fallback warning, not a hard blocker.
  QVERIFY2(m_service->validateCombination(threeBurnOpts).isEmpty(),
           qPrintable(m_service->validateCombination(threeBurnOpts)));

  // Two tracks both set to burnSub must both survive (promoted to main + sub),
  // never falsely triggering the 2-track limit.
  QVariantMap twoSubOpts = transcodeOpts(input, dir.filePath(QStringLiteral("twosub.mp4")));
  twoSubOpts[QStringLiteral("subtitleTracks")] = QVariantList{
      externalTrack(burnMainSrt, QStringLiteral("burnSub")), externalTrack(burnSubSrt, QStringLiteral("burnSub"))};
  const QVariantMap twoSubResolved = m_service->resolveSubtitlePlan(twoSubOpts);
  const QVariantList twoSubPlan = twoSubResolved.value(QStringLiteral("tracks")).toList();
  QCOMPARE(twoSubPlan.size(), 2);
  QCOMPARE(twoSubPlan.at(0).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("burnMain"));
  QCOMPARE(twoSubPlan.at(1).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("burnSub"));
  QVERIFY(twoSubResolved.value(QStringLiteral("reasons")).toList().isEmpty());
  QVERIFY2(m_service->validateCombination(twoSubOpts).isEmpty(),
           qPrintable(m_service->validateCombination(twoSubOpts)));

  // HLS can only reference one soft-subtitle rendition per variant.
  QVariantMap hlsOpts = transcodeOpts(input, dir.filePath(QStringLiteral("stream.m3u8")), QStringLiteral("m3u8"));
  hlsOpts[QStringLiteral("subtitleTracks")] = QVariantList{externalTrack(burnMainSrt, QStringLiteral("soft")),
                                                           externalTrack(burnSubSrt, QStringLiteral("soft"))};
  const QVariantList hlsPlan = m_service->resolveSubtitlePlan(hlsOpts).value(QStringLiteral("tracks")).toList();
  QCOMPARE(hlsPlan.at(1).toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("none"));
  QVERIFY(hlsPlan.at(1)
              .toMap()
              .value(QStringLiteral("reason"))
              .toString()
              .contains(QStringLiteral("hls-multiple-subtitle-tracks-unsupported")));

  // Language normalization and filename-based subtitle language detection.
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("chi")), QStringLiteral("zho"));
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("zh-CN")), QStringLiteral("zho"));
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("en")), QStringLiteral("eng"));
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("fre")), QStringLiteral("fra"));
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("ger")), QStringLiteral("deu"));
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("cmn")), QStringLiteral("zho"));
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("mandarin")), QStringLiteral("zho"));
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("ja")), QStringLiteral("jpn"));
  QCOMPARE(m_service->normalizeSubtitleLanguageCode(QStringLiteral("EN")), QStringLiteral("eng"));
  QCOMPARE(m_service->detectSubtitleLanguageFromPath(QStringLiteral("/tmp/movie.zh-CN.srt")), QStringLiteral("zho"));
  QCOMPARE(m_service->detectSubtitleLanguageFromPath(QStringLiteral("/tmp/ep01[CHS].ass")), QStringLiteral("zho"));
  QCOMPARE(m_service->detectSubtitleLanguageFromPath(QStringLiteral("/tmp/show.en-US.vtt")), QStringLiteral("eng"));
  QCOMPARE(m_service->detectSubtitleLanguageFromPath(QStringLiteral("/tmp/anime_jp.ass")), QStringLiteral("jpn"));
  QCOMPARE(m_service->detectSubtitleLanguageFromPath(QStringLiteral("/tmp/It.2017.1080p.srt")), QString());
}

void TestFFmpegService::subtitleTracks_bilingualBurnFullStyle() {
  if (!m_service->subtitleBurnAvailable())
    QSKIP("Local FFmpeg has no libass-backed `subtitles` filter");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("black.mp4"));
  QVERIFY(generateBlackClip(input, 1.5));
  const QString primarySrt = dir.filePath(QStringLiteral("primary.srt"));
  const QString secondarySrt = dir.filePath(QStringLiteral("secondary.srt"));
  QVERIFY(!writeTextFile(primarySrt, QStringLiteral("1\n00:00:00,000 --> 00:00:01,200\nMAIN LINE\n")).isEmpty());
  QVERIFY(!writeTextFile(secondarySrt, QStringLiteral("1\n00:00:00,000 --> 00:00:01,200\nSUB LINE\n")).isEmpty());

  QVariantMap primaryStyle;
  primaryStyle[QStringLiteral("font")] = QStringLiteral("DejaVu Sans");
  primaryStyle[QStringLiteral("fontSize")] = 40;
  primaryStyle[QStringLiteral("color")] = QStringLiteral("#FFFF00");
  primaryStyle[QStringLiteral("outlineColor")] = QStringLiteral("#000000");
  primaryStyle[QStringLiteral("outlineWidth")] = 2;
  primaryStyle[QStringLiteral("shadow")] = 1;
  primaryStyle[QStringLiteral("marginH")] = 5;
  primaryStyle[QStringLiteral("marginV")] = 10;
  primaryStyle[QStringLiteral("alignment")] = 2;
  primaryStyle[QStringLiteral("bold")] = true;

  QVariantMap secondaryStyle;
  secondaryStyle[QStringLiteral("font")] = QStringLiteral("DejaVu Sans");
  secondaryStyle[QStringLiteral("fontSize")] = 28;
  secondaryStyle[QStringLiteral("color")] = QStringLiteral("#00FFFF");
  secondaryStyle[QStringLiteral("backColor")] = QStringLiteral("#80000000");
  secondaryStyle[QStringLiteral("marginH")] = 4;

  QVariantMap mainTrack;
  mainTrack[QStringLiteral("source")] = QStringLiteral("external");
  mainTrack[QStringLiteral("path")] = primarySrt;
  mainTrack[QStringLiteral("language")] = QStringLiteral("chi");
  mainTrack[QStringLiteral("mode")] = QStringLiteral("burnMain");
  mainTrack[QStringLiteral("style")] = primaryStyle;
  QVariantMap subTrack = mainTrack;
  subTrack[QStringLiteral("path")] = secondarySrt;
  subTrack[QStringLiteral("language")] = QStringLiteral("eng");
  subTrack[QStringLiteral("mode")] = QStringLiteral("burnSub");
  subTrack[QStringLiteral("style")] = secondaryStyle;

  const QString output = dir.filePath(QStringLiteral("bilingual.mp4"));
  QVariantMap opts = transcodeOpts(input, output);
  opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
  opts[QStringLiteral("crf")] = 28;
  opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
  opts[QStringLiteral("subtitleTracks")] = QVariantList{mainTrack, subTrack};

  const QStringList args = m_service->buildTranscodeArgs(opts);
  const QString vf = argValue(args, QStringLiteral("-vf"));
  QCOMPARE(vf.count(QStringLiteral("subtitles=filename=")), 2);
  const QStringList styles = forceStyleBodies(vf);
  QCOMPARE(styles.size(), 2);
  const QString &mainStyle = styles.at(0);
  const QString &subStyle = styles.at(1);
  QVERIFY2(mainStyle.contains(QStringLiteral("FontName=DejaVu Sans")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("FontSize=40")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("PrimaryColour=&H0000FFFF")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("OutlineColour=&H00000000")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("Outline=2.0")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("Shadow=1.0")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("MarginL=5")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("MarginR=5")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("MarginV=10")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("Alignment=2")), qPrintable(mainStyle));
  QVERIFY2(mainStyle.contains(QStringLiteral("Bold=-1")), qPrintable(mainStyle));

  QVERIFY2(subStyle.contains(QStringLiteral("FontSize=28")), qPrintable(subStyle));
  QVERIFY2(subStyle.contains(QStringLiteral("PrimaryColour=&H00FFFF00")), qPrintable(subStyle));
  QVERIFY2(subStyle.contains(QStringLiteral("BackColour=&H7F000000")), qPrintable(subStyle));
  QVERIFY2(subStyle.contains(QStringLiteral("BorderStyle=4")), qPrintable(subStyle));
  QVERIFY2(subStyle.contains(QStringLiteral("MarginL=4")), qPrintable(subStyle));
  // Secondary line stacked above the primary: marginV = primary margin + font + gap.
  QVERIFY2(subStyle.contains(QStringLiteral("MarginV=52")), qPrintable(subStyle));
  QVERIFY(!args.contains(QStringLiteral("-c:s")));
  QVERIFY(args.contains(QStringLiteral("-sn")));

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
  QVERIFY2(result.ok(), qPrintable("bilingual burn failed: " + stderrSummary(result, 3)));
  QVERIFY2(!hasSubtitleStream(output), "burn-in must not create a subtitle stream");
  QVERIFY2(decodesCleanly(output), "bilingual burn output has decode errors");
  QVERIFY2(maxLumaAt(output, 0.5) > 100, "the burned bilingual subtitle text is missing");

  // Trim + burn keeps the setpts window around both subtitle filters.
  QVariantMap trimmedOpts = opts;
  trimmedOpts[QStringLiteral("startTime")] = 0.5;
  trimmedOpts[QStringLiteral("endTime")] = 1.5;
  trimmedOpts[QStringLiteral("outputPath")] = dir.filePath(QStringLiteral("bilingual_trim.mp4"));
  const QString trimmedVf = argValue(m_service->buildTranscodeArgs(trimmedOpts), QStringLiteral("-vf"));
  QVERIFY2(trimmedVf.startsWith(QStringLiteral("setpts=PTS+0.500/TB")), qPrintable(trimmedVf));
  QVERIFY2(trimmedVf.endsWith(QStringLiteral("setpts=PTS-STARTPTS")), qPrintable(trimmedVf));
  QCOMPARE(trimmedVf.count(QStringLiteral("subtitles=filename=")), 2);
}

void TestFFmpegService::subtitleTracks_embeddedSoftAndBurnMapping() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString chi = dir.filePath(QStringLiteral("chi.srt"));
  const QString eng = dir.filePath(QStringLiteral("eng.srt"));
  QVERIFY(!writeTextFile(chi, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nEMBEDDED CHI\n")).isEmpty());
  QVERIFY(!writeTextFile(eng, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nEMBEDDED ENG\n")).isEmpty());
  const QString input = dir.filePath(QStringLiteral("embedded.mkv"));
  QVERIFY(generateEmbeddedSubtitleClip(input, chi, eng));

  QVariantMap embeddedTrack;
  embeddedTrack[QStringLiteral("source")] = QStringLiteral("embedded");
  embeddedTrack[QStringLiteral("streamIndex")] = 1;
  embeddedTrack[QStringLiteral("language")] = QStringLiteral("eng");
  embeddedTrack[QStringLiteral("title")] = QStringLiteral("English");
  embeddedTrack[QStringLiteral("forced")] = true;

  // Embedded soft subtitle: no extra input, mapped through 0:s:1.
  QVariantMap softTrack = embeddedTrack;
  softTrack[QStringLiteral("mode")] = QStringLiteral("soft");
  const QString softOutput = dir.filePath(QStringLiteral("embedded_soft.mkv"));
  QVariantMap softOpts = transcodeOpts(input, softOutput, QStringLiteral("mkv"));
  softOpts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
  softOpts[QStringLiteral("crf")] = 32;
  softOpts[QStringLiteral("subtitleTracks")] = QVariantList{softTrack};
  const QStringList softArgs = m_service->buildTranscodeArgs(softOpts);
  QCOMPARE(argValues(softArgs, QStringLiteral("-i")).size(), 1);
  QVERIFY2(argValues(softArgs, QStringLiteral("-map")).contains(QStringLiteral("0:s:1")),
           "embedded soft track must map 0:s:1");
  QCOMPARE(argValue(softArgs, QStringLiteral("-c:s")), QStringLiteral("srt"));
  QCOMPARE(keyedValues(softArgs, QStringLiteral("-metadata:s:s:0")),
           (QStringList{QStringLiteral("language=eng"), QStringLiteral("title=English")}));
  QCOMPARE(argValue(softArgs, QStringLiteral("-disposition:s:0")), QStringLiteral("forced"));
  const auto softResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), softArgs, 120000);
  QVERIFY2(softResult.ok(), qPrintable("embedded soft remux failed: " + stderrSummary(softResult, 3)));
  const QByteArray softJson = FFChanTest::probeJson(softOutput);
  QVERIFY(softJson.contains("\"codec_name\": \"subrip\""));
  QVERIFY(softJson.contains("\"language\": \"eng\""));

  // Embedded burn-in: the filter points at the main input with si=0.
  QVariantMap burnTrack = embeddedTrack;
  burnTrack[QStringLiteral("streamIndex")] = 0;
  burnTrack[QStringLiteral("language")] = QStringLiteral("chi");
  burnTrack[QStringLiteral("mode")] = QStringLiteral("burnMain");
  QVariantMap burnStyle;
  burnStyle[QStringLiteral("font")] = QStringLiteral("DejaVu Sans");
  burnStyle[QStringLiteral("fontSize")] = 36;
  burnTrack[QStringLiteral("style")] = burnStyle;
  const QString burnOutput = dir.filePath(QStringLiteral("embedded_burn.mp4"));
  QVariantMap burnOpts = transcodeOpts(input, burnOutput);
  burnOpts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
  burnOpts[QStringLiteral("crf")] = 28;
  burnOpts[QStringLiteral("audioCodec")] = QStringLiteral("none");
  burnOpts[QStringLiteral("subtitleTracks")] = QVariantList{burnTrack};
  if (!m_service->subtitleBurnAvailable())
    QSKIP("Local FFmpeg has no libass-backed `subtitles` filter");
  const QStringList burnArgs = m_service->buildTranscodeArgs(burnOpts);
  const QString burnVf = argValue(burnArgs, QStringLiteral("-vf"));
  QVERIFY2(burnVf.contains(QStringLiteral(":si=0")), qPrintable(burnVf));
  QCOMPARE(burnVf.count(QStringLiteral("subtitles=filename=")), 1);
  const auto burnResult = FFChanTest::runProcess(FFChanTest::ffmpegBin(), burnArgs, 120000);
  QVERIFY2(burnResult.ok(), qPrintable("embedded burn failed: " + stderrSummary(burnResult, 3)));
  QVERIFY2(!hasSubtitleStream(burnOutput), "burn-in must not create a subtitle stream");
  QVERIFY2(maxLumaAt(burnOutput, 0.4) > 100, "the embedded subtitle was not burned into the picture");
}

void TestFFmpegService::probeSubtitleStreams_embeddedMkvTracks() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString chi = dir.filePath(QStringLiteral("chi.srt"));
  const QString eng = dir.filePath(QStringLiteral("eng.srt"));
  QVERIFY(!writeTextFile(chi, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nCHI\n")).isEmpty());
  QVERIFY(!writeTextFile(eng, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nENG\n")).isEmpty());
  const QString input = dir.filePath(QStringLiteral("embedded.mkv"));
  QVERIFY(generateEmbeddedSubtitleClip(input, chi, eng));

  const QVariantList streams = m_service->probeSubtitleStreams(input);
  QCOMPARE(streams.size(), 2);
  const QVariantMap first = streams.at(0).toMap();
  QCOMPARE(first.value(QStringLiteral("index")).toInt(), 0);
  QCOMPARE(first.value(QStringLiteral("absoluteIndex")).toInt(), 2);
  QCOMPARE(first.value(QStringLiteral("codec")).toString(), QStringLiteral("subrip"));
  // The probe normalizes container spellings (chi / zh / zh-CN) to the canonical
  // ISO 639-2/T code the UI and the metadata writer use.
  QCOMPARE(first.value(QStringLiteral("language")).toString(), QStringLiteral("zho"));
  QCOMPARE(first.value(QStringLiteral("title")).toString(), QStringLiteral("Chinese"));
  QCOMPARE(first.value(QStringLiteral("default")).toBool(), true);
  QCOMPARE(first.value(QStringLiteral("forced")).toBool(), false);
  const QVariantMap second = streams.at(1).toMap();
  QCOMPARE(second.value(QStringLiteral("index")).toInt(), 1);
  QCOMPARE(second.value(QStringLiteral("absoluteIndex")).toInt(), 3);
  QCOMPARE(second.value(QStringLiteral("language")).toString(), QStringLiteral("eng"));
  QCOMPARE(second.value(QStringLiteral("forced")).toBool(), true);

  // A file without subtitles (and a missing path) reports nothing.
  QVERIFY(m_service->probeSubtitleStreams(FFChanTest::fixturePath(QStringLiteral("sample_hevc.mkv"))).isEmpty());
  QVERIFY(m_service->probeSubtitleStreams(dir.filePath(QStringLiteral("missing.mkv"))).isEmpty());
}

void TestFFmpegService::subtitleCues_parsesTextAndExtractsEmbeddedTracks() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString srt = dir.filePath(QStringLiteral("cues.srt"));
  QVERIFY(
      !writeTextFile(
           srt, QStringLiteral("1\r\n00:00:00,000 --> 00:00:01,500\r\n<i>Hello</i> {\\an8}world\r\nsecond line\r\n\r\n"
                               "2\r\n00:00:02,000 --> 00:00:03,000\r\nBye\r\n"))
           .isEmpty());
  const QVariantList srtCues = m_service->subtitleCues(srt);
  QCOMPARE(srtCues.size(), 2);
  const QVariantMap firstCue = srtCues.at(0).toMap();
  QCOMPARE(firstCue.value(QStringLiteral("start")).toDouble(), 0.0);
  QCOMPARE(firstCue.value(QStringLiteral("end")).toDouble(), 1.5);
  QCOMPARE(firstCue.value(QStringLiteral("text")).toString(), QStringLiteral("Hello world\nsecond line"));
  QCOMPARE(srtCues.at(1).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Bye"));
  QCOMPARE(m_service->subtitleCues(srt, -1, 1).size(), 1);

  const QString vtt = dir.filePath(QStringLiteral("cues.vtt"));
  QVERIFY(!writeTextFile(vtt, QStringLiteral("WEBVTT\n\nNOTE a comment\n\ncue-id\n"
                                             "00:00:01.000 --> 00:00:02.500 align:start position:10%\nVTT line\n\n"
                                             "00:03.000 --> 00:04.000\nshort form\n"))
               .isEmpty());
  const QVariantList vttCues = m_service->subtitleCues(vtt);
  QCOMPARE(vttCues.size(), 2);
  QCOMPARE(vttCues.at(0).toMap().value(QStringLiteral("start")).toDouble(), 1.0);
  QCOMPARE(vttCues.at(0).toMap().value(QStringLiteral("end")).toDouble(), 2.5);
  QCOMPARE(vttCues.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("VTT line"));
  QCOMPARE(vttCues.at(1).toMap().value(QStringLiteral("start")).toDouble(), 3.0);
  QCOMPARE(vttCues.at(1).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("short form"));

  // Embedded tracks are extracted through FFmpeg and parsed by the same code.
  const QString chi = dir.filePath(QStringLiteral("chi.srt"));
  const QString eng = dir.filePath(QStringLiteral("eng.srt"));
  QVERIFY(!writeTextFile(chi, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nEMBEDDED CHI\n")).isEmpty());
  QVERIFY(!writeTextFile(eng, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nEMBEDDED ENG\n")).isEmpty());
  const QString input = dir.filePath(QStringLiteral("embedded.mkv"));
  QVERIFY(generateEmbeddedSubtitleClip(input, chi, eng));
  const QVariantList embeddedFirst = m_service->subtitleCues(input);
  QCOMPARE(embeddedFirst.size(), 1);
  QCOMPARE(embeddedFirst.first().toMap().value(QStringLiteral("text")).toString(), QStringLiteral("EMBEDDED CHI"));
  const QVariantList embeddedSecond = m_service->subtitleCues(input, 1);
  QCOMPARE(embeddedSecond.size(), 1);
  QCOMPARE(embeddedSecond.first().toMap().value(QStringLiteral("text")).toString(), QStringLiteral("EMBEDDED ENG"));

  QVERIFY(m_service->subtitleCues(dir.filePath(QStringLiteral("nope.srt"))).isEmpty());
}

void TestFFmpegService::codecSpecConstraints_matrix() {
  QVERIFY2(m_service->codecSpecConstraints(QStringLiteral("mp4"), QStringLiteral("libx264")).isEmpty(),
           "mainstream codecs must stay unconstrained");

  const QVariantMap h261 = m_service->codecSpecConstraints(QStringLiteral("mov"), QStringLiteral("h261"));
  QCOMPARE(h261.value(QStringLiteral("maxWidth")).toInt(), 352);
  QCOMPARE(h261.value(QStringLiteral("maxHeight")).toInt(), 288);
  QVERIFY(!h261.value(QStringLiteral("hint")).toString().isEmpty());

  const QVariantMap h263 = m_service->codecSpecConstraints(QStringLiteral("3gp"), QStringLiteral("h263"));
  QCOMPARE(h263.value(QStringLiteral("maxWidth")).toInt(), 352);
  QCOMPARE(h263.value(QStringLiteral("maxHeight")).toInt(), 288);

  const QVariantMap h263p = m_service->codecSpecConstraints(QStringLiteral("avi"), QStringLiteral("h263p"));
  QCOMPARE(h263p.value(QStringLiteral("maxWidth")).toInt(), 2048);
  QCOMPARE(h263p.value(QStringLiteral("maxHeight")).toInt(), 1152);

  const QVariantMap dv = m_service->codecSpecConstraints(QStringLiteral("mov"), QStringLiteral("dvvideo"));
  QCOMPARE(dv.value(QStringLiteral("maxWidth")).toInt(), 720);
  QCOMPARE(dv.value(QStringLiteral("maxHeight")).toInt(), 576);
  QCOMPARE(dv.value(QStringLiteral("audioRate")).toInt(), 48000);
  QCOMPARE(dv.value(QStringLiteral("audioChannels")).toInt(), 2);

  const QVariantMap amv = m_service->codecSpecConstraints(QStringLiteral("amv"), QStringLiteral("amv"));
  QCOMPARE(amv.value(QStringLiteral("audioRate")).toInt(), 22050);
  QCOMPARE(amv.value(QStringLiteral("audioChannels")).toInt(), 1);
  QCOMPARE(amv.value(QStringLiteral("maxFps")).toDouble(), 25.0);

  const QVariantMap svq1 = m_service->codecSpecConstraints(QStringLiteral("mov"), QStringLiteral("svq1"));
  QCOMPARE(svq1.value(QStringLiteral("maxWidth")).toInt(), 2560);
  const QVariantMap svq3 = m_service->codecSpecConstraints(QStringLiteral("mov"), QStringLiteral("svq3"));
  QCOMPARE(svq3.value(QStringLiteral("maxWidth")).toInt(), 1920);
  const QVariantMap rv = m_service->codecSpecConstraints(QStringLiteral("rm"), QStringLiteral("rv10"));
  QCOMPARE(rv.value(QStringLiteral("maxWidth")).toInt(), 1280);
  const QVariantMap rv20 = m_service->codecSpecConstraints(QStringLiteral("rm"), QStringLiteral("rv20"));
  QCOMPARE(rv20.value(QStringLiteral("maxHeight")).toInt(), 720);

  const QVariantMap mpeg1 = m_service->codecSpecConstraints(QStringLiteral("mpg"), QStringLiteral("mpeg1video"));
  QCOMPARE(mpeg1.value(QStringLiteral("maxWidth")).toInt(), 720);
  const QVariantMap mpeg2 = m_service->codecSpecConstraints(QStringLiteral("mpg"), QStringLiteral("mpeg2video"));
  QCOMPARE(mpeg2.value(QStringLiteral("maxWidth")).toInt(), 1920);
  const QVariantMap dnx = m_service->codecSpecConstraints(QStringLiteral("mxf"), QStringLiteral("dnxhd"));
  QCOMPARE(dnx.value(QStringLiteral("audioRate")).toInt(), 48000);
  QVERIFY(dnx.value(QStringLiteral("hint")).toString().contains(QStringLiteral("DNxHR")));

  // MXF itself constrains audio even for a codec with no video spec.
  const QVariantMap mxf = m_service->codecSpecConstraints(QStringLiteral("mxf"), QStringLiteral("pcm_s16le"));
  QCOMPARE(mxf.value(QStringLiteral("audioRate")).toInt(), 48000);
}

void TestFFmpegService::validateCombination_matrix() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString subtitle = dir.filePath(QStringLiteral("validate.srt"));
  QVERIFY(!writeTextFile(subtitle, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nValidate\n")).isEmpty());

  // A mainstream combination is valid.
  QVERIFY(m_service->validateCombination(transcodeOpts(input, dir.filePath(QStringLiteral("ok.mp4")))).isEmpty());

  QVariantMap track;
  track[QStringLiteral("source")] = QStringLiteral("external");
  track[QStringLiteral("path")] = subtitle;
  track[QStringLiteral("mode")] = QStringLiteral("soft");

  QVariantMap aviOpts = transcodeOpts(input, dir.filePath(QStringLiteral("a.avi")), QStringLiteral("avi"));
  aviOpts[QStringLiteral("videoCodec")] = QStringLiteral("mpeg4");
  aviOpts[QStringLiteral("subtitleTracks")] = QVariantList{track};
  QVERIFY2(m_service->validateCombination(aviOpts).contains(QStringLiteral("soft-subtitle codec")),
           "AVI + soft subtitle must be rejected before enqueue");
  const QVariantList aviItems = m_service->validateCombinationItems(aviOpts);
  QVERIFY(!aviItems.isEmpty());
  QCOMPARE(aviItems.first().toMap().value(QStringLiteral("code")).toString(), QStringLiteral("subtitleNoSoft"));

  // MXF + VC-2 is not muxable.
  QVariantMap mxfOpts = transcodeOpts(input, dir.filePath(QStringLiteral("a.mxf")), QStringLiteral("mxf"));
  mxfOpts[QStringLiteral("videoCodec")] = QStringLiteral("vc2");
  mxfOpts[QStringLiteral("audioCodec")] = QStringLiteral("pcm_s16le");
  QVERIFY(m_service->validateCombination(mxfOpts).contains(QStringLiteral("VC-2")));

  // H.261/H.263 out-of-spec sizes and frame rates.
  QVariantMap h261Opts = transcodeOpts(input, dir.filePath(QStringLiteral("a.mov")), QStringLiteral("mov"));
  h261Opts[QStringLiteral("videoCodec")] = QStringLiteral("h261");
  h261Opts[QStringLiteral("width")] = 640;
  h261Opts[QStringLiteral("height")] = 480;
  QVERIFY(m_service->validateCombination(h261Opts).contains(QStringLiteral("H.261")));
  QVariantMap h263Opts = transcodeOpts(input, dir.filePath(QStringLiteral("a.3gp")), QStringLiteral("3gp"));
  h263Opts[QStringLiteral("videoCodec")] = QStringLiteral("h263");
  h263Opts[QStringLiteral("width")] = 640;
  h263Opts[QStringLiteral("height")] = 480;
  QVERIFY(m_service->validateCombination(h263Opts).contains(QStringLiteral("H.263")));
  h263Opts[QStringLiteral("width")] = 352;
  h263Opts[QStringLiteral("height")] = 288;
  h263Opts[QStringLiteral("fps")] = 60.0;
  QVERIFY(m_service->validateCombination(h263Opts).contains(QStringLiteral("30 fps")));

  // AMV audio + geometry constraints.
  QVariantMap amvOpts = transcodeOpts(input, dir.filePath(QStringLiteral("a.amv")), QStringLiteral("amv"));
  amvOpts[QStringLiteral("videoCodec")] = QStringLiteral("amv");
  amvOpts[QStringLiteral("audioCodec")] = QStringLiteral("aac");
  amvOpts[QStringLiteral("width")] = 640;
  amvOpts[QStringLiteral("height")] = 480;
  const QString amvReason = m_service->validateCombination(amvOpts);
  QVERIFY2(amvReason.contains(QStringLiteral("adpcm_ima_amv")), qPrintable(amvReason));
  QVERIFY2(amvReason.contains(QStringLiteral("320x240")), qPrintable(amvReason));

  // DNxHR pixel-format/profile mismatch.
  QVariantMap dnxOpts = transcodeOpts(input, dir.filePath(QStringLiteral("a.mkv")), QStringLiteral("mkv"));
  dnxOpts[QStringLiteral("videoCodec")] = QStringLiteral("dnxhd");
  dnxOpts[QStringLiteral("pixFmt")] = QStringLiteral("yuv420p");
  QVERIFY(m_service->validateCombination(dnxOpts).contains(QStringLiteral("DNxHD")));

  // Burn-in without libass: use a fake FFmpeg that has no `subtitles` filter.
#if !defined(Q_OS_WIN)
  QTemporaryDir fakeDir;
  QVERIFY(fakeDir.isValid());
  const QString fake = writeFakeFfmpeg(fakeDir.path(), QStringLiteral("ffmpeg-nolibass.sh"), QString(),
                                       /*subtitlesFilter=*/false);
  QVERIFY(!fake.isEmpty());
  {
    SettingRestorer bundled(QStringLiteral("ffmpeg/use-bundled"));
    SettingRestorer configured(QStringLiteral("ffmpeg-path"));
    setSetting(QStringLiteral("ffmpeg/use-bundled"), QStringLiteral("false"));
    setSetting(QStringLiteral("ffmpeg-path"), fake);
    FFmpegService noLibass;
    noLibass.refreshVersion();
    QVERIFY2(!noLibass.subtitleBurnAvailable(), "the fake FFmpeg was supposed to lack the subtitles filter");
    QVariantMap burnOnly = transcodeOpts(input, dir.filePath(QStringLiteral("b.mkv")), QStringLiteral("mkv"));
    QVariantMap burnTrack = track;
    burnTrack[QStringLiteral("mode")] = QStringLiteral("burnMain");
    burnOnly[QStringLiteral("subtitleTracks")] = QVariantList{burnTrack};
    const QString reason = noLibass.validateCombination(burnOnly);
    QVERIFY2(reason.contains(QStringLiteral("libass")), qPrintable(reason));
    // Without libass and with a soft-capable container the plan falls back to soft.
    const QVariantList plan = noLibass.resolveSubtitlePlan(burnOnly).value(QStringLiteral("tracks")).toList();
    QCOMPARE(plan.first().toMap().value(QStringLiteral("mode")).toString(), QStringLiteral("soft"));
    QVERIFY(
        plan.first().toMap().value(QStringLiteral("reason")).toString().contains(QStringLiteral("libass-unavailable")));
  }
#endif
}

void TestFFmpegService::apvOutput_isProbedAndAdvertised() {
  if (!m_service->apvOutputAvailable())
    QSKIP("No working apv_vulkan encoder/GPU on this machine");

  QVERIFY2(m_service->availableContainers().contains(QStringLiteral("apv")),
           "APV output must be offered once apvOutputAvailable is true");
  QVERIFY(optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mp4"))).contains(QStringLiteral("apv_vulkan")));
  QVERIFY(optionIds(m_service->compatibleVideoCodecs(QStringLiteral("apv"))).contains(QStringLiteral("apv_vulkan")));

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString output = dir.filePath(QStringLiteral("apv.mp4"));
  QVariantMap opts = transcodeOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")), output);
  opts[QStringLiteral("videoCodec")] = QStringLiteral("apv_vulkan");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
  opts[QStringLiteral("rateMode")] = QStringLiteral("crf");
  opts[QStringLiteral("crf")] = 23;
  opts[QStringLiteral("width")] = 128;
  opts[QStringLiteral("height")] = 128;
  opts[QStringLiteral("startTime")] = 0.0;
  opts[QStringLiteral("endTime")] = 0.4;
  const QStringList args = m_service->buildTranscodeArgs(opts);
  QCOMPARE(argValue(args, QStringLiteral("-init_hw_device")), QStringLiteral("vulkan"));
  QVERIFY2(argValue(args, QStringLiteral("-vf")).contains(QStringLiteral("format=yuv422p10le")),
           "APV must upload yuv422p10le frames, not nv12");
  QVERIFY(m_service->validateCombination(opts).isEmpty());

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
  QVERIFY2(result.ok(), qPrintable("APV encode failed: " + stderrSummary(result, 3)));
  QVERIFY2(FFChanTest::probeJson(output).contains("\"codec_name\": \"apv\""), "APV output lost its codec tag");
  QVERIFY2(FFChanTest::probeJson(output).contains("\"pix_fmt\": \"yuv422p10le\""), "APV output is not 4:2:2 10-bit");
}

void TestFFmpegService::mxf_outputForces48k() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("src441.mp4"));
  const auto generated = FFChanTest::runProcess(FFChanTest::ffmpegBin(),
                                                {QStringLiteral("-y"),
                                                 QStringLiteral("-hide_banner"),
                                                 QStringLiteral("-v"),
                                                 QStringLiteral("error"),
                                                 QStringLiteral("-f"),
                                                 QStringLiteral("lavfi"),
                                                 QStringLiteral("-i"),
                                                 QStringLiteral("testsrc2=size=320x240:rate=25:duration=1"),
                                                 QStringLiteral("-f"),
                                                 QStringLiteral("lavfi"),
                                                 QStringLiteral("-i"),
                                                 QStringLiteral("sine=r=44100:duration=1"),
                                                 QStringLiteral("-c:v"),
                                                 QStringLiteral("libx264"),
                                                 QStringLiteral("-preset"),
                                                 QStringLiteral("ultrafast"),
                                                 QStringLiteral("-pix_fmt"),
                                                 QStringLiteral("yuv420p"),
                                                 QStringLiteral("-c:a"),
                                                 QStringLiteral("aac"),
                                                 QStringLiteral("-ar"),
                                                 QStringLiteral("44100"),
                                                 input},
                                                60000);
  QVERIFY2(generated.ok(), "could not generate the 44.1 kHz source clip");
  QCOMPARE(parseProbe(input).audio.value(QStringLiteral("sample_rate")).toString(), QStringLiteral("44100"));

  QVariantMap opts = transcodeOpts(input, dir.filePath(QStringLiteral("out.mxf")), QStringLiteral("mxf"));
  opts[QStringLiteral("videoCodec")] = QStringLiteral("mpeg2video");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("pcm_s16le");
  opts[QStringLiteral("videoBitrateKbps")] = 2000;
  opts[QStringLiteral("sampleRate")] = 0; // UI default: keep source rate
  opts[QStringLiteral("fps")] = 25.0;

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QVERIFY2(argValue(args, QStringLiteral("-ar")) == QStringLiteral("48000"),
           "MXF output must pin the sample rate to 48 kHz");

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
  QVERIFY2(result.ok(), qPrintable("MXF transcode of a 44.1 kHz source failed: " + stderrSummary(result, 3)));
  const MediaInfo info = parseProbe(opts.value(QStringLiteral("outputPath")).toString());
  QVERIFY(info.parsed);
  QCOMPARE(info.audio.value(QStringLiteral("sample_rate")).toString(), QStringLiteral("48000"));
}

void TestFFmpegService::mxf_codecListExcludesVc2() {
  const QStringList mxf = optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mxf")));
  QVERIFY2(!mxf.contains(QStringLiteral("vc2")), "mxfenc has no VC-2 essence UL, so MXF must not offer VC-2");
  // MOV/MKV keep VC-2 when the local FFmpeg actually compiled the encoder.
  if (optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mkv"))).contains(QStringLiteral("vc2"))) {
    QVERIFY(optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mov"))).contains(QStringLiteral("vc2")));
  }
}

void TestFFmpegService::dnxhr_profileFollowsPixelFormat() {
  auto profileForPixFmt = [this](const QString &pixFmt) {
    QVariantMap opts = transcodeOpts(QStringLiteral("/tmp/ffchan-in.mp4"), QStringLiteral("/tmp/ffchan-out.mkv"),
                                     QStringLiteral("mkv"));
    opts[QStringLiteral("videoCodec")] = QStringLiteral("dnxhd");
    opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
    opts[QStringLiteral("pixFmt")] = pixFmt;
    return argValue(m_service->buildTranscodeArgs(opts), QStringLiteral("-profile:v"));
  };
  QCOMPARE(profileForPixFmt(QStringLiteral("auto")), QStringLiteral("dnxhr_hq"));
  QCOMPARE(profileForPixFmt(QStringLiteral("yuv422p")), QStringLiteral("dnxhr_hq"));
  QCOMPARE(profileForPixFmt(QStringLiteral("yuv422p10le")), QStringLiteral("dnxhr_hqx"));
  QCOMPARE(profileForPixFmt(QStringLiteral("yuv444p10le")), QStringLiteral("dnxhr_444"));

  // Prove the profile/pixel-format pair is actually encodable.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("src.mp4"));
  QVERIFY(FFChanTest::generateTestClip(input, 320, 240, 0.6, 25));
  QVariantMap opts = transcodeOpts(input, dir.filePath(QStringLiteral("dnx.mkv")), QStringLiteral("mkv"));
  opts[QStringLiteral("videoCodec")] = QStringLiteral("dnxhd");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
  opts[QStringLiteral("pixFmt")] = QStringLiteral("yuv444p10le");
  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), m_service->buildTranscodeArgs(opts), 120000);
  QVERIFY2(result.ok(), qPrintable("DNxHR 444 encode failed: " + stderrSummary(result, 3)));
  const MediaInfo info = parseProbe(opts.value(QStringLiteral("outputPath")).toString());
  QCOMPARE(info.video.value(QStringLiteral("pix_fmt")).toString(), QStringLiteral("yuv444p10le"));
}

void TestFFmpegService::rv10_capsFrameSizeForHighBitrate() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("src720.mp4"));
  QVERIFY(FFChanTest::generateTestClip(input, 1280, 720, 1.0, 25));

  QVariantMap opts = transcodeOpts(input, dir.filePath(QStringLiteral("out.rm")), QStringLiteral("rm"));
  opts[QStringLiteral("videoCodec")] = QStringLiteral("rv10");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("ac3");
  opts[QStringLiteral("videoBitrateKbps")] = 4000; // the default that used to fail

  const QStringList args = m_service->buildTranscodeArgs(opts);
  const QString vf = argValue(args, QStringLiteral("-vf"));
  QVERIFY2(vf.contains(QStringLiteral("960")) && vf.contains(QStringLiteral("544")),
           qPrintable(QStringLiteral("RealVideo must be capped at 960x544, filter=%1").arg(vf)));

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
  QVERIFY2(result.ok(), qPrintable("RV10 720p@4000k regression: " + stderrSummary(result, 3)));
  const MediaInfo info = parseProbe(opts.value(QStringLiteral("outputPath")).toString());
  QVERIFY(info.parsed);
  QCOMPARE(info.video.value(QStringLiteral("codec_name")).toString(), QStringLiteral("rv10"));
  QVERIFY(info.video.value(QStringLiteral("width")).toInt() <= 960);
  QVERIFY(info.video.value(QStringLiteral("height")).toInt() <= 544);
  QVERIFY2(decodesCleanly(opts.value(QStringLiteral("outputPath")).toString()), "RV10 output contains decode errors");
}

void TestFFmpegService::activeHwApi_noneDisablesHardware() {
  SettingRestorer restore(QStringLiteral("ffmpeg/hwaccel"));
  setSetting(QStringLiteral("ffmpeg/hwaccel"), QStringLiteral("none"));
  QVERIFY2(m_service->activeHwApi().isEmpty(), "hwaccel=none must disable hardware encoding, not fall back to auto");

  setSetting(QStringLiteral("ffmpeg/hwaccel"), QStringLiteral("auto"));
  if (m_service->hwEncoders().contains(QStringLiteral("h264_vaapi"))) {
    QCOMPARE(m_service->activeHwApi(), QStringLiteral("vaapi"));
  }
}

void TestFFmpegService::filterAvailableCodecs_emptyCacheRejectsUnprobed() {
  // A service that never probed the binary must not advertise encoders it has
  // not verified: only the container-neutral copy/none entries are safe.
  FFmpegService unprobed;
  QVERIFY2(unprobed.ffmpegVersion().isEmpty(), "a fresh service must not report a version");
  const QStringList video = optionIds(unprobed.compatibleVideoCodecs(QStringLiteral("mp4")));
  QVERIFY(video.contains(QStringLiteral("copy")));
  QVERIFY(video.contains(QStringLiteral("none")));
  QVERIFY2(!video.contains(QStringLiteral("libx264")), "unprobed capability cache must not allow unverified encoders");
  const QStringList audio = optionIds(unprobed.compatibleAudioCodecs(QStringLiteral("mp4")));
  QVERIFY(audio.contains(QStringLiteral("copy")));
  QVERIFY(audio.contains(QStringLiteral("none")));
  QVERIFY2(
      !audio.contains(QStringLiteral("aac")),
      qPrintable(QStringLiteral("unprobed audio list leaked real encoders: %1").arg(audio.join(QLatin1Char(',')))));
}

void TestFFmpegService::refreshVersion_failureClearsCapabilityCache() {
#if defined(Q_OS_WIN)
  QSKIP("The fake-FFmpeg capability probe uses a POSIX shell script");
#else
  QTemporaryDir fakeDir;
  QVERIFY(fakeDir.isValid());
  const QString marker = fakeDir.filePath(QStringLiteral("break.marker"));
  const QString fake = writeFakeFfmpeg(fakeDir.path(), QStringLiteral("ffmpeg-fake.sh"), marker);
  QVERIFY(!fake.isEmpty());

  SettingRestorer bundled(QStringLiteral("ffmpeg/use-bundled"));
  SettingRestorer configured(QStringLiteral("ffmpeg-path"));
  setSetting(QStringLiteral("ffmpeg/use-bundled"), QStringLiteral("false"));
  setSetting(QStringLiteral("ffmpeg-path"), fake);

  FFmpegService service;
  service.refreshVersion();
  QVERIFY2(!service.ffmpegVersion().isEmpty(), "fake ffmpeg -version was rejected");
  QVERIFY(optionIds(service.compatibleVideoCodecs(QStringLiteral("mp4"))).contains(QStringLiteral("libx264")));

  // Break the binary and re-probe: the stale capability cache must be dropped.
  QVERIFY(!writeTextFile(marker, QStringLiteral("broken")).isEmpty());
  service.refreshVersion();
  QVERIFY2(service.ffmpegVersion().isEmpty(), "failed -version must clear the version string");
  const QStringList video = optionIds(service.compatibleVideoCodecs(QStringLiteral("mp4")));
  QVERIFY2(!video.contains(QStringLiteral("libx264")), "failed refreshVersion() must clear the cached encoder list");
  QVERIFY(video.contains(QStringLiteral("copy")));
#endif
}

void TestFFmpegService::ffmpegPath_rejectsStaleCustomPath() {
  SettingRestorer bundled(QStringLiteral("ffmpeg/use-bundled"));
  SettingRestorer configured(QStringLiteral("ffmpeg-path"));
  setSetting(QStringLiteral("ffmpeg/use-bundled"), QStringLiteral("false"));

  const QString baseline = m_service->ffmpegPath();
  QVERIFY2(executableExists(baseline), qPrintable("baseline ffmpeg is not runnable: " + baseline));

  // Deleted / never-existing path -> fall back to a runnable FFmpeg.
  setSetting(QStringLiteral("ffmpeg-path"), QStringLiteral("/definitely/not/a/real/ffmpeg"));
  const QString fallback = m_service->ffmpegPath();
  QVERIFY2(fallback != QStringLiteral("/definitely/not/a/real/ffmpeg"), "a stale custom path must never be returned");
  QVERIFY2(executableExists(fallback),
           qPrintable(QStringLiteral("fallback is not a runnable ffmpeg: %1").arg(fallback)));

  // Existing but non-executable file -> fall back as well.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString notExecutable = dir.filePath(QStringLiteral("not-ffmpeg"));
  QVERIFY(!writeTextFile(notExecutable, QStringLiteral("#!/bin/sh\nexit 0\n")).isEmpty());
  QFile::setPermissions(notExecutable, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
  setSetting(QStringLiteral("ffmpeg-path"), notExecutable);
  const QString afterNonExecutable = m_service->ffmpegPath();
  QVERIFY2(QFileInfo(afterNonExecutable).canonicalFilePath() != QFileInfo(notExecutable).canonicalFilePath(),
           "a non-executable file must not be accepted as ffmpeg");
  QVERIFY2(executableExists(afterNonExecutable),
           qPrintable(QStringLiteral("fallback is not a runnable ffmpeg: %1").arg(afterNonExecutable)));

  // A real, runnable FFmpeg is still accepted verbatim.
  setSetting(QStringLiteral("ffmpeg-path"), baseline);
  QCOMPARE(QFileInfo(m_service->ffmpegPath()).canonicalFilePath(), QFileInfo(baseline).canonicalFilePath());
}

void TestFFmpegService::batchFramesPrefix_isSanitized() {
  const QString outputDir = QStringLiteral("/media/Coding/.ffchan-tmp/frames-out");
  auto patternFor = [&](const QString &prefix) {
    return m_service
        ->buildBatchFramesArgs(QStringLiteral("/tmp/in.mp4"), outputDir, prefix, QStringLiteral("png"), 1.0, 0.0, 0.0,
                               0, 0, QStringLiteral("lanczos"))
        .last();
  };

  const QString printfLike = patternFor(QStringLiteral("%02d"));
  QVERIFY2(!printfLike.contains(QStringLiteral("%02d")),
           qPrintable(QStringLiteral("`%%` leaked into the image2 template: %1").arg(printfLike)));
  QCOMPARE(printfLike.count(QLatin1Char('%')), 1); // only the intended %04d
  QVERIFY(printfLike.contains(QStringLiteral("%04d")));

  const QString traversal = patternFor(QStringLiteral("../evil"));
  QVERIFY2(!traversal.contains(QStringLiteral("..")),
           qPrintable(QStringLiteral("`..` escaped the output directory: %1").arg(traversal)));
  QCOMPARE(QFileInfo(traversal).absolutePath(), QDir(outputDir).absolutePath());

  const QString separator = patternFor(QStringLiteral("a/b"));
  QVERIFY2(separator.contains(QStringLiteral("a_b_%04d.png")),
           qPrintable(QStringLiteral("path separator was not folded: %1").arg(separator)));

  const QString empty = patternFor(QString());
  QVERIFY(empty.contains(QStringLiteral("frame_%04d.png")));
}

void TestFFmpegService::formatCommand_isShellSafe() {
#if defined(Q_OS_WIN)
  QSKIP("The shell round-trip uses POSIX sh");
#else
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString marker = dir.filePath(QStringLiteral("pwned"));
  const QString fake = writeFakeFfmpeg(dir.path(), QStringLiteral("ffmpeg-echo.sh"));
  QVERIFY(!fake.isEmpty());

  SettingRestorer bundled(QStringLiteral("ffmpeg/use-bundled"));
  SettingRestorer configured(QStringLiteral("ffmpeg-path"));
  setSetting(QStringLiteral("ffmpeg/use-bundled"), QStringLiteral("false"));
  setSetting(QStringLiteral("ffmpeg-path"), fake);

  const QStringList argv{QStringLiteral("-vf"),  QStringLiteral("scale=640:360:flags=lanczos"),
                         QStringLiteral("it's"), QStringLiteral("$(touch ") + marker + QLatin1Char(')'),
                         QStringLiteral("`id`"), QStringLiteral("中文 空 格.mp4"),
                         QStringLiteral("a\"b"), QStringLiteral("a;rm -rf nothing")};
  const QString command = m_service->formatCommand(argv);
  QVERIFY2(command.contains(QStringLiteral("'it'\\''s'")),
           qPrintable(QStringLiteral("apostrophe was not POSIX-escaped: %1").arg(command)));
  QVERIFY2(command.contains(QStringLiteral("'$(touch ")),
           qPrintable(QStringLiteral("command substitution was not quoted: %1").arg(command)));

  const QStringList echoed = runShellCapture(command);
  QCOMPARE(echoed, argv);
  QVERIFY2(!QFileInfo::exists(marker), "the copied command executed a command substitution instead of echoing it");
#endif
}

void TestFFmpegService::appendLog_truncationKeepsUtf16Valid() {
  FFmpegService service;
  QSignalSpy finished(&service, &FFmpegService::taskFinished);
  // > 64 Ki UTF-16 units, so appendLog() has to truncate.  Emoji are surrogate
  // pairs, which is exactly where a naive right() cut corrupts the log.
  const QString huge = QString::fromUtf8("😀").repeated(40000);
  QVERIFY(service.startTask(QStringList{huge}));
  QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, 30000);

  const QString logs = service.logs();
  // appendLog() caps the buffer at 64 Ki UTF-16 units and trims to 49152 when
  // crossed, so later appends may grow it again up to the cap.
  QVERIFY2(logs.size() <= 65536, qPrintable(QStringLiteral("log was not truncated: %1 units").arg(logs.size())));
  QVERIFY2(logs.size() < huge.size(), "the log buffer should be much smaller than the input");
  for (int i = 0; i < logs.size(); ++i) {
    const QChar unit = logs.at(i);
    if (unit.isHighSurrogate()) {
      QVERIFY2(i + 1 < logs.size() && logs.at(i + 1).isLowSurrogate(),
               "truncated log starts/ends with a lone high surrogate");
      ++i;
    } else {
      QVERIFY2(!unit.isLowSurrogate(), "truncated log contains a lone low surrogate");
    }
  }
}

void TestFFmpegService::audioPreviewEngine_failedProcessReportsError() {
  AudioPreviewEngine engine;
  QSignalSpy errors(&engine, &AudioPreviewEngine::errorOccurred);
  engine.start(QStringLiteral("/definitely/not/ffmpeg"), FFChanTest::fixturePath(QStringLiteral("sample_audio.wav")),
               {}, 0.0, 0.5);
  QTRY_VERIFY_WITH_TIMEOUT(errors.count() >= 1, 5000);
  // Either no audio device or a failed process: the engine must go inactive and
  // surface a reason instead of silently idling forever.
  QVERIFY(!engine.active());
  engine.stop();
}

void TestFFmpegService::cropValidation_clampsOversizeAndKeepsEvenDimensions() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString input = dir.filePath(QStringLiteral("src.mp4"));
  QVERIFY(FFChanTest::generateTestClip(input, 320, 240, 1.0, 25));

  // 4000x4000 crop on a 320x240 source used to abort with
  // "crop: Invalid too big or non positive size".
  {
    QVariantMap opts = transcodeOpts(input, dir.filePath(QStringLiteral("crop.mp4")));
    opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
    opts[QStringLiteral("crf")] = 30;
    opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
    opts[QStringLiteral("cropW")] = 4000;
    opts[QStringLiteral("cropH")] = 4000;
    opts[QStringLiteral("cropX")] = 0;
    opts[QStringLiteral("cropY")] = 0;
    opts[QStringLiteral("pixFmt")] = QStringLiteral("yuv420p");
    const QStringList args = m_service->buildTranscodeArgs(opts);
    const QString vf = argValue(args, QStringLiteral("-vf"));
    QVERIFY2(vf.contains(QStringLiteral("crop=320:240:0:0")),
             qPrintable(QStringLiteral("oversize crop was not clamped: %1").arg(vf)));
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
    QVERIFY2(result.ok(), qPrintable("clamped crop still failed: " + stderrSummary(result, 3)));
    const MediaInfo info = parseProbe(opts.value(QStringLiteral("outputPath")).toString());
    QCOMPARE(info.video.value(QStringLiteral("width")).toInt(), 320);
    QCOMPARE(info.video.value(QStringLiteral("height")).toInt(), 240);
  }

  // Odd target + explicit yuv420p used to fail with "width not divisible by 2".
  {
    QVariantMap opts = transcodeOpts(input, dir.filePath(QStringLiteral("odd.mp4")));
    opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
    opts[QStringLiteral("crf")] = 30;
    opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
    opts[QStringLiteral("width")] = 321;
    opts[QStringLiteral("height")] = 241;
    opts[QStringLiteral("pixFmt")] = QStringLiteral("yuv420p");
    const QStringList args = m_service->buildTranscodeArgs(opts);
    const QString vf = argValue(args, QStringLiteral("-vf"));
    QVERIFY2(vf.contains(QStringLiteral("trunc(iw/2)*2")),
             qPrintable(QStringLiteral("odd target was not even-aligned: %1").arg(vf)));
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
    QVERIFY2(result.ok(), qPrintable("odd target encode failed: " + stderrSummary(result, 3)));
    const MediaInfo info = parseProbe(opts.value(QStringLiteral("outputPath")).toString());
    QCOMPARE(info.video.value(QStringLiteral("width")).toInt(), 320);
    QCOMPARE(info.video.value(QStringLiteral("height")).toInt(), 240);
  }
}

QTEST_MAIN(TestFFmpegService)
#include "tst_ffmpeg_service.moc"
