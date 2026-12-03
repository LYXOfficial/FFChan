// Hardware-encoder parameter matrix tests for FFmpegService.
//
// Focus: what happens to the normal encode parameters (rate control, preset,
// pix_fmt, scale/crop/rotate, EQ/blur/sharpen, fps, trim, reverse, audio
// rate/channel/EQ/loudnorm, metadata, extraArgs, stream copy, 10-bit/444
// sources, 1080p/4K sources, ultra-short sources) once the "hardware
// acceleration" toggle is enabled (VA-API on this machine), and how the
// hardware result differs from libx264/libx265 with the same numbers.
//
// Every case builds the command line through the real
// FFmpegService::buildTranscodeArgs(), executes the real ffmpeg binary,
// probes the output with ffprobe (codec / pix_fmt / size / duration / fps /
// audio layout) and finally runs a full decode (`ffmpeg -v error -i out -f
// null -`) to prove the file is not merely present but decodable.
//
// The AMF / QSV / NVENC / VideoToolbox branches cannot run on this machine
// (AMD VA-API only); their argument construction is verified statically and
// explicitly marked "not executed" in the report (.agents/findings-hw-params.md).
//
// All media outputs go to QTemporaryDir directories; QSettings are redirected
// to a temporary config so the developer's real configuration is untouched.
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
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <cstring>
#include <memory>

using namespace FFChan;

namespace {

constexpr int kEncodeTimeoutMs = 180000;

const QString kRenderNode = QStringLiteral("/dev/dri/renderD128");
const QString kSoftH264 = QStringLiteral("libx264");
const QString kSoftHevc = QStringLiteral("libx265");

QString argValue(const QStringList &args, const QString &key) {
  const int i = args.indexOf(key);
  return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
}

bool hasPair(const QStringList &args, const QString &key, const QString &value) {
  for (int i = 0; i + 1 < args.size(); ++i) {
    if (args.at(i) == key && args.at(i + 1) == value) return true;
  }
  return false;
}

QString shellJoin(const QStringList &args) {
  QStringList parts;
  parts.reserve(args.size());
  for (const QString &arg : args) {
    if (arg.isEmpty() || arg.contains(QLatin1Char(' ')) || arg.contains(QLatin1Char(','))) {
      parts << QStringLiteral("'") + QString(arg).replace(QLatin1Char('\''), QStringLiteral("'\\''")) +
                   QStringLiteral("'");
    } else {
      parts << arg;
    }
  }
  return parts.join(QLatin1Char(' '));
}

QString errorLines(const QString &text, int maxLines) {
  const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  QStringList picked;
  for (const QString &raw : lines) {
    const QString line = raw.trimmed();
    const QString low = line.toLower();
    if (low.contains(QStringLiteral("error")) || low.contains(QStringLiteral("failed")) ||
        low.contains(QStringLiteral("invalid")) || low.contains(QStringLiteral("not supported")) ||
        low.contains(QStringLiteral("unsupported")) || low.contains(QStringLiteral("could not")) ||
        low.contains(QStringLiteral("does not support")) ||
        low.contains(QStringLiteral("unable")) || low.contains(QStringLiteral("no such"))) {
      picked << line;
      if (picked.size() >= maxLines) break;
    }
  }
  if (picked.isEmpty()) {
    return lines.isEmpty() ? QStringLiteral("<no stderr>") : lines.last().trimmed();
  }
  return picked.join(QStringLiteral(" | "));
}

struct MediaInfo {
  bool parsed = false;
  QJsonObject format;
  QJsonObject video;
  QJsonObject audio;

  QString vcodec() const { return video.value(QStringLiteral("codec_name")).toString(); }
  QString acodec() const { return audio.value(QStringLiteral("codec_name")).toString(); }
  QString pixFmt() const { return video.value(QStringLiteral("pix_fmt")).toString(); }
  int width() const { return video.value(QStringLiteral("width")).toInt(); }
  int height() const { return video.value(QStringLiteral("height")).toInt(); }

  static double rational(const QString &value) {
    const QStringList parts = value.split(QLatin1Char('/'));
    if (parts.size() == 2) {
      const double num = parts.at(0).toDouble();
      const double den = parts.at(1).toDouble();
      if (den > 0.0) return num / den;
    }
    return value.toDouble();
  }

  double fps() const {
    double value = rational(video.value(QStringLiteral("r_frame_rate")).toString());
    if (value <= 0.0) value = rational(video.value(QStringLiteral("avg_frame_rate")).toString());
    return value;
  }

  double duration() const {
    double value = format.value(QStringLiteral("duration")).toString().toDouble();
    if (value <= 0.0) value = video.value(QStringLiteral("duration")).toString().toDouble();
    if (value <= 0.0) value = audio.value(QStringLiteral("duration")).toString().toDouble();
    return value;
  }

  int sampleRate() const { return audio.value(QStringLiteral("sample_rate")).toString().toInt(); }
  int channels() const { return audio.value(QStringLiteral("channels")).toInt(); }

  QJsonObject tags() const { return format.value(QStringLiteral("tags")).toObject(); }
};

MediaInfo parseProbe(const QString &file) {
  MediaInfo info;
  const QByteArray json = FFChanTest::probeJson(file);
  if (json.isEmpty()) return info;
  const QJsonObject root = QJsonDocument::fromJson(json).object();
  if (root.isEmpty()) return info;
  info.parsed = true;
  info.format = root.value(QStringLiteral("format")).toObject();
  const QJsonArray streams = root.value(QStringLiteral("streams")).toArray();
  for (const QJsonValue &value : streams) {
    const QJsonObject stream = value.toObject();
    const QString type = stream.value(QStringLiteral("codec_type")).toString();
    if (type == QStringLiteral("video") && info.video.isEmpty()) info.video = stream;
    else if (type == QStringLiteral("audio") && info.audio.isEmpty()) info.audio = stream;
  }
  return info;
}

bool decodesClean(const QString &file, QString *error = nullptr) {
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-i"), file, QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")},
      60000);
  if (result.ok()) return true;
  if (error) *error = errorLines(result.stderrText(), 2);
  return false;
}

// Mean luma of the first decoded frame (0-255). Used to prove which part of a
// two-tone clip actually landed at the head of the output.
double meanLumaOfFirstFrame(const QString &file) {
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-i"), file, QStringLiteral("-frames:v"), QStringLiteral("1"),
       QStringLiteral("-f"), QStringLiteral("rawvideo"), QStringLiteral("-pix_fmt"),
       QStringLiteral("gray"), QStringLiteral("-")},
      60000);
  if (!result.ok() || result.out.isEmpty()) return -1.0;
  qint64 sum = 0;
  for (char raw : result.out) sum += static_cast<unsigned char>(raw);
  return static_cast<double>(sum) / static_cast<double>(result.out.size());
}

// Zero-crossing rate of the first second of decoded mono audio. A 440 Hz tone
// measures ~0.11 at 8 kHz, an 880 Hz tone ~0.22.
double zeroCrossingRate(const QString &file) {
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-i"), file, QStringLiteral("-t"), QStringLiteral("1"),
       QStringLiteral("-f"), QStringLiteral("s16le"), QStringLiteral("-ac"), QStringLiteral("1"),
       QStringLiteral("-ar"), QStringLiteral("8000"), QStringLiteral("-")},
      60000);
  if (!result.ok() || result.out.size() < 8) return -1.0;
  const int samples = static_cast<int>(result.out.size() / 2);
  qint16 previous = 0;
  std::memcpy(&previous, result.out.constData(), 2);
  int crossings = 0;
  for (int i = 1; i < samples; ++i) {
    qint16 current = 0;
    std::memcpy(&current, result.out.constData() + 2 * i, 2);
    if ((previous < 0 && current >= 0) || (previous >= 0 && current < 0)) ++crossings;
    previous = current;
  }
  return static_cast<double>(crossings) / static_cast<double>(samples);
}

double psnrYAgainst(const QString &encoded, const QString &reference) {
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-i"), encoded, QStringLiteral("-i"),
       reference, QStringLiteral("-lavfi"), QStringLiteral("[0:v][1:v]psnr"),
       QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")},
      120000);
  static const QRegularExpression re(QStringLiteral("PSNR y:([0-9.]+)"));
  const QRegularExpressionMatch match = re.match(result.stderrText());
  return match.hasMatch() ? match.captured(1).toDouble() : -1.0;
}

QStringList moovMdatOrder(const QString &file) {
  QFile f(file);
  if (!f.open(QIODevice::ReadOnly)) return {};
  const QByteArray data = f.readAll();
  return {QString::number(data.indexOf("moov")), QString::number(data.indexOf("mdat"))};
}

}  // namespace

class TestHwParams : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  // Broad "run it for real" matrix: rate control, pix_fmt, scaling, rotate/
  // flip, color filters, fps, reverse, audio, 10-bit/444 sources, 1080p/4K,
  // 0.1 s input, hwaccel-decode + software encode, stream copy.
  void hwMatrix_data();
  void hwMatrix();

  // Pure argument construction for the VA-API family: `-qp` vs `-b:v`,
  // "preset/pix_fmt silently dropped", device setting plumbing.
  void vaapiArgConstruction();

  // `-ss/-t` semantics with and without reverse.
  void trimSemantics_data();
  void trimSemantics();
  void reverseWithTrimProducesWrongSegment();

  // libx264/libx265 vs VA-API at the same numeric quality: spec, duration,
  // size and PSNR.
  void softVsHardComparison();

  // Prove -qp and -b:v actually change the output (they are not silently
  // ignored like -preset/-pix_fmt).
  void vaapiRateControlIsEffective();

  // AMF / QSV / NVENC / VideoToolbox: argument construction only (not executed).
  void staticHardwareEncoderArgs();

  // faststart / stripMetadata / extraArgs quoting.
  void metadataFaststartAndExtraArgs();

  // `-c:v copy` must bypass every hardware/filter argument.
  void copyModeIgnoresHardwarePlumbing();

private:
  QString outPath(const QString &id, const QString &ext) const {
    return QDir(m_outDir->path()).filePath(id + QLatin1Char('.') + ext);
  }
  QString mediaPath(const QString &name) const {
    return QDir(m_mediaDir->path()).filePath(name);
  }
  QStringList argsFor(const QVariantMap &opts) const {
    return m_service->buildTranscodeArgs(opts);
  }
  bool generateClip(const QString &path, const QStringList &args);
  QVariantMap videoOpts(const QString &input, const QString &container = QStringLiteral("mp4")) const;

  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<QTemporaryDir> m_mediaDir;
  std::unique_ptr<QTemporaryDir> m_outDir;
  std::unique_ptr<FFmpegService> m_service;
  bool m_vaapiAvailable = false;
  QString m_metaInput;
};

// ---------------------------------------------------------------------------
// Lifecycle & fixtures
// ---------------------------------------------------------------------------

void TestHwParams::initTestCase() {
  QVERIFY2(QFileInfo::exists(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           qPrintable(QStringLiteral("Missing fixtures at %1 — run ctest -R fixtures_setup")
                          .arg(FFChanTest::fixturesDir())));
  QVERIFY2(!QStandardPaths::findExecutable(FFChanTest::ffmpegBin()).isEmpty() ||
               QFileInfo(FFChanTest::ffmpegBin()).isExecutable(),
           qPrintable(QStringLiteral("ffmpeg not runnable: %1").arg(FFChanTest::ffmpegBin())));

  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  m_mediaDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_mediaDir->isValid());
  m_outDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_outDir->isValid());

  // Isolate QSettings from the developer's real ~/.config.
  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("HwParamsTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
  setSetting(QStringLiteral("ffmpeg/hwaccel"), QStringLiteral("vaapi"));
  setSetting(QStringLiteral("ffmpeg/vaapi-device"), kRenderNode);

  m_service = std::make_unique<FFmpegService>();
  m_service->refreshVersion();
  QVERIFY2(!m_service->ffmpegVersion().isEmpty(), "refreshVersion() did not parse ffmpeg -version");
  m_vaapiAvailable = QFileInfo::exists(kRenderNode) &&
                     m_service->hwEncoders().contains(QStringLiteral("h264_vaapi"));
  if (!m_vaapiAvailable) {
    qWarning().noquote()
        << "VA-API h264_vaapi is not available; the hardware matrix will be skipped.";
  }

  // Dedicated lavfi sources so the matrix does not depend on fixture durations.
  const QString twoSec = mediaPath(QStringLiteral("clip_2s.mp4"));
  QVERIFY2(generateClip(twoSec, {QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                                 QStringLiteral("testsrc2=size=640x360:rate=30:duration=2"),
                                 QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                                 QStringLiteral("sine=frequency=440:sample_rate=48000:duration=2"),
                                 QStringLiteral("-c:v"), QStringLiteral("libx264"),
                                 QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                                 QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                                 QStringLiteral("-c:a"), QStringLiteral("aac"),
                                 QStringLiteral("-shortest")}),
           "failed to generate clip_2s.mp4");

  const QString shortClip = mediaPath(QStringLiteral("clip_short.mp4"));
  QVERIFY2(generateClip(shortClip, {QStringLiteral("-f"), QStringLiteral("lavfi"),
                                    QStringLiteral("-i"),
                                    QStringLiteral("testsrc2=size=320x240:rate=30:duration=0.1"),
                                    QStringLiteral("-f"), QStringLiteral("lavfi"),
                                    QStringLiteral("-i"),
                                    QStringLiteral("sine=frequency=440:sample_rate=48000:duration=0.1"),
                                    QStringLiteral("-c:v"), QStringLiteral("libx264"),
                                    QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                                    QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                                    QStringLiteral("-c:a"), QStringLiteral("aac"),
                                    QStringLiteral("-shortest")}),
           "failed to generate clip_short.mp4");

  const QString clip1080 = mediaPath(QStringLiteral("clip_1080p.mp4"));
  QVERIFY2(generateClip(clip1080, {QStringLiteral("-f"), QStringLiteral("lavfi"),
                                   QStringLiteral("-i"),
                                   QStringLiteral("testsrc2=size=1920x1080:rate=30:duration=0.4"),
                                   QStringLiteral("-f"), QStringLiteral("lavfi"),
                                   QStringLiteral("-i"),
                                   QStringLiteral("sine=frequency=440:sample_rate=48000:duration=0.4"),
                                   QStringLiteral("-c:v"), QStringLiteral("libx264"),
                                   QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                                   QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                                   QStringLiteral("-c:a"), QStringLiteral("aac"),
                                   QStringLiteral("-shortest")}),
           "failed to generate clip_1080p.mp4");

  const QString clip4k = mediaPath(QStringLiteral("clip_4k.mp4"));
  QVERIFY2(generateClip(clip4k, {QStringLiteral("-f"), QStringLiteral("lavfi"),
                                 QStringLiteral("-i"),
                                 QStringLiteral("testsrc2=size=3840x2160:rate=30:duration=0.25"),
                                 QStringLiteral("-f"), QStringLiteral("lavfi"),
                                 QStringLiteral("-i"),
                                 QStringLiteral("sine=frequency=440:sample_rate=48000:duration=0.25"),
                                 QStringLiteral("-c:v"), QStringLiteral("libx264"),
                                 QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                                 QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                                 QStringLiteral("-c:a"), QStringLiteral("aac"),
                                 QStringLiteral("-shortest")}),
           "failed to generate clip_4k.mp4");

  // Two-tone 4 s clip: [0,2) black, [2,4) white (video) / 440 Hz then 880 Hz (audio).
  const QString tones = mediaPath(QStringLiteral("tones.mp4"));
  QVERIFY2(generateClip(tones, {QStringLiteral("-f"), QStringLiteral("lavfi"),
                                QStringLiteral("-i"), QStringLiteral("color=c=black:s=320x240:r=30:d=2"),
                                QStringLiteral("-f"), QStringLiteral("lavfi"),
                                QStringLiteral("-i"), QStringLiteral("color=c=white:s=320x240:r=30:d=2"),
                                QStringLiteral("-filter_complex"),
                                QStringLiteral("[0:v][1:v]concat=n=2:v=1:a=0"),
                                QStringLiteral("-c:v"), QStringLiteral("libx264"),
                                QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                                QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p")}),
           "failed to generate tones.mp4");

  const QString tonesWav = mediaPath(QStringLiteral("tones.wav"));
  QVERIFY2(generateClip(tonesWav,
                        {QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                         QStringLiteral("sine=frequency=440:sample_rate=48000:duration=2"),
                         QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                         QStringLiteral("sine=frequency=880:sample_rate=48000:duration=2"),
                         QStringLiteral("-filter_complex"),
                         QStringLiteral("[0:a][1:a]concat=n=2:v=0:a=1")}),
           "failed to generate tones.wav");

  m_metaInput = mediaPath(QStringLiteral("meta_input.mp4"));
  QVERIFY2(generateClip(m_metaInput, {QStringLiteral("-i"),
                                      FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                      QStringLiteral("-c"), QStringLiteral("copy"),
                                      QStringLiteral("-metadata"), QStringLiteral("title=Secret")}),
           "failed to generate meta_input.mp4");
  QVERIFY(parseProbe(m_metaInput).tags().contains(QStringLiteral("title")));
}

bool TestHwParams::generateClip(const QString &path, const QStringList &args) {
  QStringList full{QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
                   QStringLiteral("-y")};
  full << args << path;
  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), full, kEncodeTimeoutMs);
  return result.ok() && QFileInfo::exists(path) && QFileInfo(path).size() > 0;
}

void TestHwParams::cleanupTestCase() {
  m_service.reset();
  m_outDir.reset();
  m_mediaDir.reset();
  m_settingsDir.reset();
}

QVariantMap TestHwParams::videoOpts(const QString &input, const QString &container) const {
  QVariantMap opts;
  opts[QStringLiteral("inputPath")] = input;
  opts[QStringLiteral("container")] = container;
  opts[QStringLiteral("videoCodec")] = kSoftH264;
  opts[QStringLiteral("audioCodec")] = QStringLiteral("aac");
  return opts;
}

// ---------------------------------------------------------------------------
// Broad matrix
// ---------------------------------------------------------------------------

void TestHwParams::hwMatrix_data() {
  QTest::addColumn<QString>("id");
  QTest::addColumn<QVariantMap>("opts");
  QTest::addColumn<QVariantMap>("expect");
  QTest::addColumn<QString>("note");

  const QString h264 = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  const QString tenBit = FFChanTest::fixturePath(QStringLiteral("sample_10bit.mkv"));
  const QString yuv444 = FFChanTest::fixturePath(QStringLiteral("sample_yuv444.mkv"));
  const QString wmv = FFChanTest::fixturePath(QStringLiteral("sample_wmv.wmv"));

  auto add = [&](const QString &id, QVariantMap opts, QVariantMap expect, const QString &note) {
    QTest::newRow(qPrintable(id)) << id << opts << expect << note;
  };

  auto hw = [&](const QString &id, const QString &input, const QString &container,
                const QString &codec, QVariantMap expect, const QString &note) {
    QVariantMap opts = videoOpts(input, container);
    opts[QStringLiteral("videoCodec")] = codec;
    opts[QStringLiteral("useHwAccel")] = true;
    add(id, opts, expect, note);
  };

  // --- Rate control: crf vs bitrate, H.264 + HEVC -------------------------
  {
    QVariantMap e;
    e[QStringLiteral("codec")] = QStringLiteral("h264");
    e[QStringLiteral("pixfmt")] = QStringLiteral("yuv420p");
    e[QStringLiteral("width")] = 640;
    e[QStringLiteral("height")] = 360;
    e[QStringLiteral("dur")] = 4.0;
    hw(QStringLiteral("h264_vaapi_crf23"), h264, QStringLiteral("mp4"), kSoftH264, e,
       QStringLiteral("VA-API CRF 模式：-qp 23"));
    QVariantMap h264Br = videoOpts(h264);
    h264Br[QStringLiteral("useHwAccel")] = true;
    h264Br[QStringLiteral("rateMode")] = QStringLiteral("bitrate");
    h264Br[QStringLiteral("videoBitrateKbps")] = 2000;
    add(QStringLiteral("h264_vaapi_bitrate2000"), h264Br,
        QVariantMap{{QStringLiteral("codec"), QStringLiteral("h264")},
                    {QStringLiteral("width"), 640},
                    {QStringLiteral("height"), 360},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("VA-API 码率模式：-b:v 2000k"));
  }
  {
    QVariantMap e;
    e[QStringLiteral("codec")] = QStringLiteral("hevc");
    e[QStringLiteral("pixfmt")] = QStringLiteral("yuv420p");
    e[QStringLiteral("width")] = 640;
    e[QStringLiteral("height")] = 360;
    e[QStringLiteral("dur")] = 4.0;
    QVariantMap hevc = videoOpts(h264);
    hevc[QStringLiteral("videoCodec")] = kSoftHevc;
    hevc[QStringLiteral("useHwAccel")] = true;
    hevc[QStringLiteral("rateMode")] = QStringLiteral("bitrate");
    hevc[QStringLiteral("videoBitrateKbps")] = 2000;
    add(QStringLiteral("hevc_vaapi_bitrate2000"), hevc, e,
        QStringLiteral("HEVC VA-API 码率模式"));
    QVariantMap hevcCrf = videoOpts(h264);
    hevcCrf[QStringLiteral("videoCodec")] = kSoftHevc;
    hevcCrf[QStringLiteral("useHwAccel")] = true;
    add(QStringLiteral("hevc_vaapi_crf23"), hevcCrf, e, QStringLiteral("HEVC VA-API CRF 模式"));
  }

  // --- pix_fmt requests (documented as dropped for *_vaapi) ---------------
  for (const QString &pix : {QStringLiteral("auto"), QStringLiteral("yuv420p"),
                             QStringLiteral("yuv420p10le"), QStringLiteral("yuv444p")}) {
    QVariantMap opts = videoOpts(h264);
    opts[QStringLiteral("useHwAccel")] = true;
    opts[QStringLiteral("pixFmt")] = pix;
    QVariantMap e;
    e[QStringLiteral("codec")] = QStringLiteral("h264");
    e[QStringLiteral("pixfmt")] = QStringLiteral("yuv420p");
    e[QStringLiteral("dur")] = 4.0;
    add(QStringLiteral("h264_pix_") + pix, opts, e,
        QStringLiteral("请求 pixFmt=%1；VA-API 路径丢弃 -pix_fmt，输出 8-bit 4:2:0").arg(pix));
  }
  for (const QString &pix : {QStringLiteral("yuv420p10le"), QStringLiteral("yuv444p")}) {
    QVariantMap opts = videoOpts(h264);
    opts[QStringLiteral("videoCodec")] = kSoftHevc;
    opts[QStringLiteral("useHwAccel")] = true;
    opts[QStringLiteral("pixFmt")] = pix;
    QVariantMap e;
    e[QStringLiteral("codec")] = QStringLiteral("hevc");
    e[QStringLiteral("pixfmt")] = QStringLiteral("yuv420p");
    e[QStringLiteral("dur")] = 4.0;
    add(QStringLiteral("hevc_pix_") + pix, opts, e,
        QStringLiteral("HEVC 请求 %1；仍被强制 nv12，10-bit/444 不可达").arg(pix));
  }

  // --- Scaling / aspect / odd / zero dimensions ---------------------------
  {
    QVariantMap stretch = videoOpts(h264);
    stretch[QStringLiteral("useHwAccel")] = true;
    stretch[QStringLiteral("width")] = 1280;
    stretch[QStringLiteral("height")] = 720;
    add(QStringLiteral("scale_stretch_1280x720"), stretch,
        QVariantMap{{QStringLiteral("width"), 1280}, {QStringLiteral("height"), 720},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("stretch 1280x720"));

    QVariantMap pad = videoOpts(h264);
    pad[QStringLiteral("useHwAccel")] = true;
    pad[QStringLiteral("width")] = 1000;
    pad[QStringLiteral("height")] = 1000;
    pad[QStringLiteral("aspectMode")] = QStringLiteral("pad");
    pad[QStringLiteral("padColor")] = QStringLiteral("#000000");
    add(QStringLiteral("scale_pad_1000x1000"), pad,
        QVariantMap{{QStringLiteral("width"), 1000}, {QStringLiteral("height"), 1000},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("pad 1:1 黑边"));

    QVariantMap crop = videoOpts(h264);
    crop[QStringLiteral("useHwAccel")] = true;
    crop[QStringLiteral("width")] = 400;
    crop[QStringLiteral("height")] = 400;
    crop[QStringLiteral("aspectMode")] = QStringLiteral("crop");
    add(QStringLiteral("scale_crop_400x400"), crop,
        QVariantMap{{QStringLiteral("width"), 400}, {QStringLiteral("height"), 400},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("scale+crop 居中裁切"));

    QVariantMap manualCrop = videoOpts(h264);
    manualCrop[QStringLiteral("useHwAccel")] = true;
    manualCrop[QStringLiteral("cropW")] = 200;
    manualCrop[QStringLiteral("cropH")] = 140;
    manualCrop[QStringLiteral("cropX")] = 10;
    manualCrop[QStringLiteral("cropY")] = 10;
    add(QStringLiteral("crop_manual_200x140"), manualCrop,
        QVariantMap{{QStringLiteral("width"), 200}, {QStringLiteral("height"), 140},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("纯 crop 滤镜 200x140"));

    QVariantMap smallCrop = manualCrop;
    smallCrop[QStringLiteral("cropH")] = 100;
    add(QStringLiteral("crop_manual_200x100"), smallCrop,
        QVariantMap{{QStringLiteral("width"), 200}, {QStringLiteral("height"), 100},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("VA-API 最小高度 128：小于 128 时自动回退软编成功"));

    QVariantMap odd = videoOpts(h264);
    odd[QStringLiteral("useHwAccel")] = true;
    odd[QStringLiteral("width")] = 101;
    odd[QStringLiteral("height")] = 101;
    add(QStringLiteral("scale_odd_101x101"), odd,
        QVariantMap{{QStringLiteral("width"), 100}, {QStringLiteral("height"), 100},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("VA-API 最小 128：101x101 自动回退软编并对齐偶数尺寸"));

    QVariantMap odd641 = videoOpts(h264);
    odd641[QStringLiteral("useHwAccel")] = true;
    odd641[QStringLiteral("width")] = 641;
    odd641[QStringLiteral("height")] = 361;
    add(QStringLiteral("scale_odd_641x361"), odd641,
        QVariantMap{{QStringLiteral("width"), 641}, {QStringLiteral("height"), 361},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("大于 128 的奇数尺寸：VA-API 内部对齐+裁剪后仍输出 641x361"));

    QVariantMap zero = videoOpts(h264);
    zero[QStringLiteral("useHwAccel")] = true;
    zero[QStringLiteral("width")] = 0;
    zero[QStringLiteral("height")] = 0;
    add(QStringLiteral("size_zero_zero"), zero,
        QVariantMap{{QStringLiteral("width"), 640}, {QStringLiteral("height"), 360},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("0x0 = 保持原分辨率"));

    QVariantMap zeroH = videoOpts(h264);
    zeroH[QStringLiteral("useHwAccel")] = true;
    zeroH[QStringLiteral("width")] = 0;
    zeroH[QStringLiteral("height")] = 720;
    add(QStringLiteral("size_zero_720"), zeroH,
        QVariantMap{{QStringLiteral("width"), 1280}, {QStringLiteral("height"), 720},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("宽 0 + 高 720 → scale=-2:720"));

    QVariantMap algo = videoOpts(h264);
    algo[QStringLiteral("useHwAccel")] = true;
    algo[QStringLiteral("width")] = 320;
    algo[QStringLiteral("height")] = 240;
    algo[QStringLiteral("scaleAlgo")] = QStringLiteral("box_average");
    add(QStringLiteral("scale_algo_box_average"), algo,
        QVariantMap{{QStringLiteral("width"), 320}, {QStringLiteral("height"), 240},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("box_average 映射为 area"));
  }

  // --- Rotate / flip ------------------------------------------------------
  {
    auto rot = [&](const QString &id, int deg, int w, int h) {
      QVariantMap opts = videoOpts(h264);
      opts[QStringLiteral("useHwAccel")] = true;
      opts[QStringLiteral("rotateDeg")] = deg;
      add(id, opts,
          QVariantMap{{QStringLiteral("width"), w}, {QStringLiteral("height"), h},
                      {QStringLiteral("dur"), 4.0}},
          QStringLiteral("rotate %1°").arg(deg));
    };
    rot(QStringLiteral("rotate90"), 90, 360, 640);
    rot(QStringLiteral("rotate_minus90"), -90, 360, 640);
    rot(QStringLiteral("rotate180"), 180, 640, 360);

    QVariantMap flipH = videoOpts(h264);
    flipH[QStringLiteral("useHwAccel")] = true;
    flipH[QStringLiteral("flipH")] = true;
    add(QStringLiteral("flip_h"), flipH,
        QVariantMap{{QStringLiteral("width"), 640}, {QStringLiteral("height"), 360},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("水平翻转"));

    QVariantMap flipV = videoOpts(h264);
    flipV[QStringLiteral("useHwAccel")] = true;
    flipV[QStringLiteral("flipV")] = true;
    add(QStringLiteral("flip_v"), flipV,
        QVariantMap{{QStringLiteral("width"), 640}, {QStringLiteral("height"), 360},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("垂直翻转"));
  }

  // --- Color / blur / sharpen / presets ----------------------------------
  {
    auto videoFx = [&](const QString &id, QVariantMap extra, const QString &note) {
      QVariantMap opts = videoOpts(h264);
      opts[QStringLiteral("useHwAccel")] = true;
      for (auto it = extra.begin(); it != extra.end(); ++it) opts[it.key()] = it.value();
      add(id, opts,
          QVariantMap{{QStringLiteral("width"), 640}, {QStringLiteral("height"), 360},
                      {QStringLiteral("dur"), 4.0}},
          note);
    };
    videoFx(QStringLiteral("eq_plus100"),
            QVariantMap{{QStringLiteral("brightness"), 100},
                        {QStringLiteral("contrast"), 100},
                        {QStringLiteral("saturation"), 100}},
            QStringLiteral("EQ 上限：brightness=1.0 contrast=2.0 saturation=2.0"));
    videoFx(QStringLiteral("eq_minus100"),
            QVariantMap{{QStringLiteral("brightness"), -100},
                        {QStringLiteral("contrast"), -100},
                        {QStringLiteral("saturation"), -100}},
            QStringLiteral("EQ 下限：brightness=-1.0 contrast=0.1 saturation=0.0"));
    videoFx(QStringLiteral("gblur_1"),
            QVariantMap{{QStringLiteral("blurRadius"), 1}}, QStringLiteral("gblur sigma=1"));
    videoFx(QStringLiteral("gblur_20"),
            QVariantMap{{QStringLiteral("blurRadius"), 20}}, QStringLiteral("gblur sigma=20"));
    videoFx(QStringLiteral("unsharp_100"),
            QVariantMap{{QStringLiteral("sharpen"), 100}},
            QStringLiteral("unsharp 强度 2.0"));
    videoFx(QStringLiteral("filter_grayscale"),
            QVariantMap{{QStringLiteral("filterPreset"), QStringLiteral("grayscale")}},
            QStringLiteral("hue=s=0"));
    videoFx(QStringLiteral("filter_sepia"),
            QVariantMap{{QStringLiteral("filterPreset"), QStringLiteral("sepia")}},
            QStringLiteral("colorchannelmixer sepia"));
    videoFx(QStringLiteral("filter_invert"),
            QVariantMap{{QStringLiteral("filterPreset"), QStringLiteral("invert")}},
            QStringLiteral("negate"));
  }

  // --- Frame rate ---------------------------------------------------------
  {
    auto fpsRow = [&](const QString &id, double fps) {
      QVariantMap opts = videoOpts(mediaPath(QStringLiteral("clip_2s.mp4")));
      opts[QStringLiteral("useHwAccel")] = true;
      opts[QStringLiteral("fps")] = fps;
      add(id, opts,
          QVariantMap{{QStringLiteral("fps"), fps}, {QStringLiteral("dur"), 2.0},
                      {QStringLiteral("tol"), 0.2}},
          QStringLiteral("输出帧率 %1").arg(fps));
    };
    fpsRow(QStringLiteral("fps_23_976"), 23.976);
    fpsRow(QStringLiteral("fps_60"), 60.0);
    fpsRow(QStringLiteral("fps_120"), 120.0);
  }

  // --- Reverse (without trim) --------------------------------------------
  {
    auto reverseRow = [&](const QString &id, bool video, bool audio) {
      QVariantMap opts = videoOpts(mediaPath(QStringLiteral("clip_2s.mp4")));
      opts[QStringLiteral("useHwAccel")] = true;
      opts[QStringLiteral("reverseVideo")] = video;
      opts[QStringLiteral("reverseAudio")] = audio;
      add(id, opts,
          QVariantMap{{QStringLiteral("dur"), 2.0}, {QStringLiteral("tol"), 0.2}},
          QStringLiteral("reverse video=%1 audio=%2（无裁剪）").arg(video).arg(audio));
    };
    reverseRow(QStringLiteral("reverse_video"), true, false);
    reverseRow(QStringLiteral("reverse_audio"), false, true);
    reverseRow(QStringLiteral("reverse_both"), true, true);
  }

  // --- Audio options ------------------------------------------------------
  {
    auto audioRow = [&](const QString &id, QVariantMap extra, QVariantMap expect,
                        const QString &note) {
      QVariantMap opts = videoOpts(mediaPath(QStringLiteral("clip_2s.mp4")));
      opts[QStringLiteral("useHwAccel")] = true;
      for (auto it = extra.begin(); it != extra.end(); ++it) opts[it.key()] = it.value();
      add(id, opts, expect, note);
    };
    audioRow(QStringLiteral("audio_eq_extremes"),
             QVariantMap{{QStringLiteral("eqBands"),
                          QVariantList{12.0, -12.0, 12.0, -12.0, 12.0}}},
             QVariantMap{{QStringLiteral("dur"), 2.0}},
             QStringLiteral("5 段 EQ 极值 ±12 dB"));
    audioRow(QStringLiteral("audio_8000"),
             QVariantMap{{QStringLiteral("sampleRate"), 8000}},
             QVariantMap{{QStringLiteral("sr"), 8000}, {QStringLiteral("dur"), 2.0}},
             QStringLiteral("AAC 8000 Hz"));
    audioRow(QStringLiteral("audio_192000_aac"),
             QVariantMap{{QStringLiteral("sampleRate"), 192000}},
             QVariantMap{{QStringLiteral("sr"), 96000}, {QStringLiteral("dur"), 2.0}},
             QStringLiteral("AAC 最高 96000 Hz，超限时自动钳位到 96000 Hz"));
    audioRow(QStringLiteral("audio_192000_flac"),
             QVariantMap{{QStringLiteral("container"), QStringLiteral("mkv")},
                         {QStringLiteral("audioCodec"), QStringLiteral("flac")},
                         {QStringLiteral("sampleRate"), 192000}},
             QVariantMap{{QStringLiteral("codec"), QStringLiteral("h264")},
                         {QStringLiteral("sr"), 192000}},
             QStringLiteral("FLAC 192000 Hz 可用（对照）"));
    audioRow(QStringLiteral("audio_ch1"), QVariantMap{{QStringLiteral("channels"), 1}},
             QVariantMap{{QStringLiteral("ch"), 1}, {QStringLiteral("dur"), 2.0}},
             QStringLiteral("单声道"));
    audioRow(QStringLiteral("audio_ch6"), QVariantMap{{QStringLiteral("channels"), 6}},
             QVariantMap{{QStringLiteral("ch"), 6}, {QStringLiteral("dur"), 2.0}},
             QStringLiteral("5.1 六声道"));
    audioRow(QStringLiteral("audio_loudnorm"),
             QVariantMap{{QStringLiteral("loudnormEnabled"), true},
                         {QStringLiteral("loudnormI"), -14.0}},
             QVariantMap{{QStringLiteral("srMin"), 48000}, {QStringLiteral("dur"), 2.0}},
             QStringLiteral("loudnorm 会把输出采样率升到 AAC 上限 96 kHz"));
  }

  // --- Source formats / sizes --------------------------------------------
  {
    QVariantMap tenH264 = videoOpts(tenBit);
    tenH264[QStringLiteral("useHwAccel")] = true;
    tenH264[QStringLiteral("audioCodec")] = QStringLiteral("none");
    add(QStringLiteral("input_10bit_h264_vaapi"), tenH264,
        QVariantMap{{QStringLiteral("codec"), QStringLiteral("h264")},
                    {QStringLiteral("pixfmt"), QStringLiteral("yuv420p")},
                    {QStringLiteral("width"), 160},
                    {QStringLiteral("height"), 120},
                    {QStringLiteral("dur"), 2.0}},
        QStringLiteral("10-bit 输入 + h264_vaapi → 8-bit（静默降级）"));

    QVariantMap tenHevc = videoOpts(tenBit);
    tenHevc[QStringLiteral("videoCodec")] = kSoftHevc;
    tenHevc[QStringLiteral("useHwAccel")] = true;
    tenHevc[QStringLiteral("audioCodec")] = QStringLiteral("none");
    add(QStringLiteral("input_10bit_hevc_vaapi"), tenHevc,
        QVariantMap{{QStringLiteral("codec"), QStringLiteral("hevc")},
                    {QStringLiteral("pixfmt"), QStringLiteral("yuv420p")},
                    {QStringLiteral("width"), 160},
                    {QStringLiteral("height"), 120},
                    {QStringLiteral("dur"), 2.0}},
        QStringLiteral("10-bit 输入 + hevc_vaapi → 8-bit（本可支持 main10）"));

    QVariantMap y444 = videoOpts(yuv444);
    y444[QStringLiteral("useHwAccel")] = true;
    y444[QStringLiteral("audioCodec")] = QStringLiteral("none");
    add(QStringLiteral("input_yuv444_h264_vaapi"), y444,
        QVariantMap{{QStringLiteral("codec"), QStringLiteral("h264")},
                    {QStringLiteral("pixfmt"), QStringLiteral("yuv420p")},
                    {QStringLiteral("width"), 320},
                    {QStringLiteral("height"), 240},
                    {QStringLiteral("dur"), 2.0}},
        QStringLiteral("yuv444p 输入 + h264_vaapi → yuv420p（色度静默丢失）"));

    QVariantMap in1080 = videoOpts(mediaPath(QStringLiteral("clip_1080p.mp4")));
    in1080[QStringLiteral("useHwAccel")] = true;
    add(QStringLiteral("input_1080p"), in1080,
        QVariantMap{{QStringLiteral("width"), 1920}, {QStringLiteral("height"), 1080},
                    {QStringLiteral("dur"), 0.4}, {QStringLiteral("tol"), 0.1}},
        QStringLiteral("1080p 输入不缩放直编"));

    QVariantMap in4k = videoOpts(mediaPath(QStringLiteral("clip_4k.mp4")));
    in4k[QStringLiteral("useHwAccel")] = true;
    add(QStringLiteral("input_4k"), in4k,
        QVariantMap{{QStringLiteral("width"), 3840}, {QStringLiteral("height"), 2160},
                    {QStringLiteral("dur"), 0.25}, {QStringLiteral("tol"), 0.1}},
        QStringLiteral("4K 输入不缩放直编"));

    QVariantMap shortClip = videoOpts(mediaPath(QStringLiteral("clip_short.mp4")));
    shortClip[QStringLiteral("useHwAccel")] = true;
    add(QStringLiteral("input_0_1s"), shortClip,
        QVariantMap{{QStringLiteral("dur"), 0.1}, {QStringLiteral("tol"), 0.05}},
        QStringLiteral("0.1 s 超短输入"));
  }

  // --- -hwaccel vaapi decode + software encoder --------------------------
  {
    auto hwdec = [&](const QString &id, const QString &input, const QString &container,
                     const QString &codec, QVariantMap expect, const QString &note) {
      QVariantMap opts = videoOpts(input, container);
      opts[QStringLiteral("videoCodec")] = codec;
      opts[QStringLiteral("useHwAccel")] = true;
      add(id, opts, expect, note);
    };
    hwdec(QStringLiteral("hwdec_vaapi_av1"), h264, QStringLiteral("mp4"),
          QStringLiteral("libsvtav1"),
          QVariantMap{{QStringLiteral("codec"), QStringLiteral("av1")},
                      {QStringLiteral("dur"), 4.0}},
          QStringLiteral("libsvtav1 无法映射到 VA-API → 加 -hwaccel vaapi 解码 + 软编"));
    hwdec(QStringLiteral("hwdec_vaapi_vp9"), h264, QStringLiteral("mkv"),
          QStringLiteral("libvpx-vp9"),
          QVariantMap{{QStringLiteral("codec"), QStringLiteral("vp9")}},
          QStringLiteral("VP9 软编 + VA-API 解码"));
    hwdec(QStringLiteral("hwdec_vaapi_mpeg4"), h264, QStringLiteral("mp4"),
          QStringLiteral("mpeg4"),
          QVariantMap{{QStringLiteral("codec"), QStringLiteral("mpeg4")},
                      {QStringLiteral("dur"), 4.0}},
          QStringLiteral("MPEG-4 软编 + VA-API 解码"));
    hwdec(QStringLiteral("hwdec_vaapi_prores"), h264, QStringLiteral("mov"),
          QStringLiteral("prores_ks"),
          QVariantMap{{QStringLiteral("codec"), QStringLiteral("prores")},
                      {QStringLiteral("pixfmt"), QStringLiteral("yuv422p10le")},
                      {QStringLiteral("dur"), 4.0}},
          QStringLiteral("ProRes 软编 + VA-API 解码"));
    hwdec(QStringLiteral("hwdec_vaapi_wmv_source"), wmv, QStringLiteral("mp4"),
          QStringLiteral("libsvtav1"),
          QVariantMap{{QStringLiteral("codec"), QStringLiteral("av1")},
                      {QStringLiteral("dur"), 2.0},
                      {QStringLiteral("tol"), 0.2}},
          QStringLiteral("WMV 源 + -hwaccel vaapi（不可硬解时应回退软解）"));
    // 10-bit source + hardware *decode* (libsvtav1 has no VA-API mapping, so
    // the command keeps -hwaccel vaapi + a software encoder).
    hwdec(QStringLiteral("hwdec_vaapi_10bit_av1"), tenBit, QStringLiteral("mp4"),
          QStringLiteral("libsvtav1"),
          QVariantMap{{QStringLiteral("codec"), QStringLiteral("av1")},
                      {QStringLiteral("pixfmt"), QStringLiteral("yuv420p10le")},
                      {QStringLiteral("dur"), 2.0}},
          QStringLiteral("10-bit 源 + -hwaccel vaapi 解码 + libsvtav1 软编（解码路径保留 10-bit）"));
    hwdec(QStringLiteral("hwdec_vaapi_444_prores"), yuv444, QStringLiteral("mov"),
          QStringLiteral("prores_ks"),
          QVariantMap{{QStringLiteral("codec"), QStringLiteral("prores")},
                      {QStringLiteral("pixfmt"), QStringLiteral("yuv444p12le")},
                      {QStringLiteral("dur"), 2.0}},
          QStringLiteral("yuv444 源 + -hwaccel vaapi 解码 + ProRes 软编（444 高比特保留）"));

    // Software controls for the same sources: prove the loss above is caused
    // by turning the hardware toggle on, not by the source file.
    QVariantMap sw10 = videoOpts(tenBit);
    sw10[QStringLiteral("videoCodec")] = kSoftHevc;
    sw10[QStringLiteral("audioCodec")] = QStringLiteral("none");
    add(QStringLiteral("swdec_10bit_x265"), sw10,
        QVariantMap{{QStringLiteral("codec"), QStringLiteral("hevc")},
                    {QStringLiteral("pixfmt"), QStringLiteral("yuv420p10le")},
                    {QStringLiteral("dur"), 2.0}},
        QStringLiteral("对照：软件解码 + libx265 保留 10-bit"));
    QVariantMap sw444 = videoOpts(yuv444);
    sw444[QStringLiteral("audioCodec")] = QStringLiteral("none");
    add(QStringLiteral("swdec_444_x264"), sw444,
        QVariantMap{{QStringLiteral("codec"), QStringLiteral("h264")},
                    {QStringLiteral("pixfmt"), QStringLiteral("yuv444p")},
                    {QStringLiteral("dur"), 2.0}},
        QStringLiteral("对照：软件解码 + libx264 保留 4:4:4"));
  }

  // --- Stream copy + enable hw accel toggle ------------------------------
  {
    QVariantMap copy = videoOpts(h264);
    copy[QStringLiteral("videoCodec")] = QStringLiteral("copy");
    copy[QStringLiteral("useHwAccel")] = true;
    copy[QStringLiteral("width")] = 320;
    copy[QStringLiteral("height")] = 180;
    add(QStringLiteral("copy_with_hwaccel"), copy,
        QVariantMap{{QStringLiteral("codec"), QStringLiteral("h264")},
                    {QStringLiteral("width"), 640},
                    {QStringLiteral("height"), 360},
                    {QStringLiteral("dur"), 4.0}},
        QStringLiteral("copy 忽略硬件 plumbing，也忽略宽高"));
  }
}

void TestHwParams::hwMatrix() {
  QFETCH(QString, id);
  QFETCH(QVariantMap, opts);
  QFETCH(QVariantMap, expect);
  QFETCH(QString, note);

  if (!m_vaapiAvailable) QSKIP("VA-API hardware encoders are not available on this machine");

  const QString container = opts.value(QStringLiteral("container"), QStringLiteral("mp4"))
                                .toString();
  const QString out = outPath(id, container);
  QVariantMap actualOpts = opts;
  actualOpts[QStringLiteral("outputPath")] = out;

  const QStringList args = argsFor(actualOpts);
  QVERIFY2(!args.isEmpty(), qPrintable(id + QStringLiteral(": buildTranscodeArgs() returned empty")));
  qInfo().noquote() << QStringLiteral("HWCMD|%1|%2 %3").arg(id, FFChanTest::ffmpegBin(),
                                                            shellJoin(args));

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, kEncodeTimeoutMs);
  const bool fileOk = QFileInfo::exists(out) && QFileInfo(out).size() > 0;

  MediaInfo info;
  bool decoded = false;
  QString decodeErr;
  if (result.ok() && fileOk) {
    info = parseProbe(out);
    decoded = decodesClean(out, &decodeErr);
  }
  const QString err = errorLines(result.stderrText(), 3);

  const QStringList logFields{
      QStringLiteral("HWMATRIX"),
      id,
      QStringLiteral("exit=%1").arg(result.finished ? result.exitCode : -999),
      QStringLiteral("dec=%1").arg(decoded ? 1 : 0),
      QStringLiteral("codec=%1").arg(info.vcodec()),
      QStringLiteral("pix=%1").arg(info.pixFmt()),
      QStringLiteral("%1x%2").arg(info.width()).arg(info.height()),
      QStringLiteral("fps=%1").arg(info.fps(), 0, 'g', 6),
      QStringLiteral("dur=%1").arg(info.duration(), 0, 'f', 3),
      QStringLiteral("sr=%1").arg(info.sampleRate()),
      QStringLiteral("ch=%1").arg(info.channels()),
      QStringLiteral("size=%1").arg(QFileInfo(out).size()),
      QStringLiteral("err=%1").arg(err)};
  qInfo().noquote() << logFields.join(QLatin1Char('|'));

  QStringList problems;
  const bool expectedOk = expect.value(QStringLiteral("ok"), true).toBool();
  if (expectedOk) {
    if (!result.finished) {
      problems << QStringLiteral("ffmpeg timed out");
    } else if (result.exitCode != 0) {
      problems << QStringLiteral("exit=%1").arg(result.exitCode);
    }
    if (result.ok()) {
      if (!fileOk) {
        problems << QStringLiteral("output missing or empty");
      } else {
        if (!decoded) problems << QStringLiteral("full decode failed: %1").arg(decodeErr);
        const QString codec = expect.value(QStringLiteral("codec")).toString();
        if (!codec.isEmpty() && info.vcodec() != codec) {
          problems << QStringLiteral("codec=%1 expected %2").arg(info.vcodec(), codec);
        }
        const QString pix = expect.value(QStringLiteral("pixfmt")).toString();
        if (!pix.isEmpty() && info.pixFmt() != pix) {
          problems << QStringLiteral("pix_fmt=%1 expected %2").arg(info.pixFmt(), pix);
        }
        const int w = expect.value(QStringLiteral("width"), 0).toInt();
        if (w > 0 && info.width() != w) {
          problems << QStringLiteral("width=%1 expected %2").arg(info.width()).arg(w);
        }
        const int h = expect.value(QStringLiteral("height"), 0).toInt();
        if (h > 0 && info.height() != h) {
          problems << QStringLiteral("height=%1 expected %2").arg(info.height()).arg(h);
        }
        const double dur = expect.value(QStringLiteral("dur"), -1.0).toDouble();
        const double tol = expect.value(QStringLiteral("tol"), 0.15).toDouble();
        if (dur >= 0.0 && std::abs(info.duration() - dur) > tol) {
          problems << QStringLiteral("duration=%1 expected %2±%3")
                          .arg(info.duration(), 0, 'f', 3)
                          .arg(dur)
                          .arg(tol);
        }
        const double fps = expect.value(QStringLiteral("fps"), -1.0).toDouble();
        if (fps > 0.0 && std::abs(info.fps() - fps) > 0.05) {
          problems << QStringLiteral("fps=%1 expected %2")
                          .arg(info.fps(), 0, 'f', 3)
                          .arg(fps);
        }
        const int sr = expect.value(QStringLiteral("sr"), 0).toInt();
        if (sr > 0 && info.sampleRate() != sr) {
          problems << QStringLiteral("sample_rate=%1 expected %2").arg(info.sampleRate()).arg(sr);
        }
        const int srMin = expect.value(QStringLiteral("srMin"), 0).toInt();
        if (srMin > 0 && info.sampleRate() < srMin) {
          problems << QStringLiteral("sample_rate=%1 below %2").arg(info.sampleRate()).arg(srMin);
        }
        const int ch = expect.value(QStringLiteral("ch"), 0).toInt();
        if (ch > 0 && info.channels() != ch) {
          problems << QStringLiteral("channels=%1 expected %2").arg(info.channels()).arg(ch);
        }
      }
    }
  } else {
    if (result.ok() && fileOk) problems << QStringLiteral("expected failure but ffmpeg succeeded");
    const QString wantErr = expect.value(QStringLiteral("stderr")).toString();
    if (!wantErr.isEmpty() && !result.stderrText().contains(wantErr)) {
      problems << QStringLiteral("stderr does not contain '%1'").arg(wantErr);
    }
  }

  if (!problems.isEmpty()) {
    if (expect.value(QStringLiteral("xfail"), false).toBool()) {
      QTest::qExpectFail(qPrintable(id), qPrintable(note), QTest::Continue, __FILE__, __LINE__);
    }
    QVERIFY2(problems.isEmpty(),
             qPrintable(QStringLiteral("%1: %2 | %3 %4 | stderr: %5 | note: %6")
                            .arg(id, problems.join(QStringLiteral("; ")),
                                 FFChanTest::ffmpegBin(), shellJoin(args), err, note)));
  }
}

// ---------------------------------------------------------------------------
// VA-API argument construction
// ---------------------------------------------------------------------------

void TestHwParams::vaapiArgConstruction() {
  if (!m_vaapiAvailable) QSKIP("VA-API hardware encoders are not available on this machine");

  auto opts = [](const QString &codec) {
    return QVariantMap{{QStringLiteral("inputPath"), QStringLiteral("in.mp4")},
                       {QStringLiteral("outputPath"), QStringLiteral("out.mp4")},
                       {QStringLiteral("container"), QStringLiteral("mp4")},
                       {QStringLiteral("videoCodec"), codec},
                       {QStringLiteral("audioCodec"), QStringLiteral("aac")},
                       {QStringLiteral("useHwAccel"), true}};
  };

  // CRF mode maps to -qp; no -crf / -preset / -pix_fmt is emitted.
  // The UI's default rate-control mode is target bitrate (see AGENTS.md), so
  // CRF has to be requested explicitly.
  for (const QString &codec : {kSoftH264, kSoftHevc}) {
    QVariantMap base = opts(codec);
    base[QStringLiteral("rateMode")] = QStringLiteral("crf");
    base[QStringLiteral("crf")] = 23;
    const QStringList args = argsFor(base);
    const QString hwEnc = codec == kSoftH264 ? QStringLiteral("h264_vaapi")
                                             : QStringLiteral("hevc_vaapi");
    QCOMPARE(argValue(args, QStringLiteral("-c:v")), hwEnc);
    QCOMPARE(argValue(args, QStringLiteral("-qp")), QStringLiteral("23"));
    QVERIFY(!args.contains(QStringLiteral("-crf")));
    QVERIFY(!args.contains(QStringLiteral("-hwaccel")));
    QVERIFY(args.indexOf(QStringLiteral("-vaapi_device")) < args.indexOf(QStringLiteral("-i")));
    QCOMPARE(argValue(args, QStringLiteral("-vaapi_device")), kRenderNode);
    QVERIFY(!args.contains(QStringLiteral("-preset")));
    QVERIFY(!args.contains(QStringLiteral("-pix_fmt")));
  }

  // Bitrate mode maps to -b:v only (no -qp).
  {
    QVariantMap base = opts(kSoftH264);
    base[QStringLiteral("rateMode")] = QStringLiteral("bitrate");
    base[QStringLiteral("videoBitrateKbps")] = 2500;
    const QStringList args = argsFor(base);
    QCOMPARE(argValue(args, QStringLiteral("-b:v")), QStringLiteral("2500k"));
    QVERIFY(!args.contains(QStringLiteral("-qp")));
    QVERIFY(!args.contains(QStringLiteral("-crf")));
  }

  // Every UI preset is silently dropped for *_vaapi.
  const QStringList presets{QStringLiteral("ultrafast"), QStringLiteral("veryfast"),
                            QStringLiteral("fast"),      QStringLiteral("medium"),
                            QStringLiteral("slow"),      QStringLiteral("veryslow")};
  for (const QString &preset : presets) {
    QVariantMap base = opts(kSoftH264);
    base[QStringLiteral("preset")] = preset;
    QVERIFY2(!argsFor(base).contains(QStringLiteral("-preset")),
             qPrintable(QStringLiteral("VA-API must not emit -preset (%1)").arg(preset)));
  }

  // Every UI pix_fmt is silently dropped for *_vaapi (no -pix_fmt).
  for (const QString &pix : {QStringLiteral("yuv420p"), QStringLiteral("yuv420p10le"),
                             QStringLiteral("yuv444p")}) {
    QVariantMap base = opts(kSoftH264);
    base[QStringLiteral("pixFmt")] = pix;
    const QStringList args = argsFor(base);
    QVERIFY2(!args.contains(QStringLiteral("-pix_fmt")),
             qPrintable(QStringLiteral("VA-API must not emit -pix_fmt (%1)").arg(pix)));
    QCOMPARE(argValue(args, QStringLiteral("-vf")), QStringLiteral("format=nv12,hwupload"));
  }

  // Software controls emit both options (proves the drop above is VA-API specific).
  {
    QVariantMap base = videoOpts(QStringLiteral("in.mp4"));
    base[QStringLiteral("outputPath")] = QStringLiteral("out.mp4");
    base[QStringLiteral("preset")] = QStringLiteral("veryslow");
    base[QStringLiteral("pixFmt")] = QStringLiteral("yuv444p");
    const QStringList args = argsFor(base);
    QCOMPARE(argValue(args, QStringLiteral("-preset")), QStringLiteral("veryslow"));
    QCOMPARE(argValue(args, QStringLiteral("-pix_fmt")), QStringLiteral("yuv444p"));
    QVERIFY(!args.contains(QStringLiteral("-vaapi_device")));
  }

  // ffmpeg/vaapi-device setting is honoured; empty value falls back to renderD128.
  {
    setSetting(QStringLiteral("ffmpeg/vaapi-device"), QStringLiteral("/dev/dri/renderD999"));
    QVariantMap base = opts(kSoftH264);
    QCOMPARE(argValue(argsFor(base), QStringLiteral("-vaapi_device")),
             QStringLiteral("/dev/dri/renderD999"));
    setSetting(QStringLiteral("ffmpeg/vaapi-device"), QString());
    QCOMPARE(argValue(argsFor(base), QStringLiteral("-vaapi_device")), kRenderNode);
    setSetting(QStringLiteral("ffmpeg/vaapi-device"), kRenderNode);
  }

  // Unmappable codec (AV1) keeps software encoder but gets -hwaccel vaapi,
  // and must NOT get the VA-API *encoder* plumbing.
  {
    QVariantMap base = videoOpts(QStringLiteral("in.mp4"));
    base[QStringLiteral("outputPath")] = QStringLiteral("out.mp4");
    base[QStringLiteral("videoCodec")] = QStringLiteral("libsvtav1");
    base[QStringLiteral("useHwAccel")] = true;
    // Explicit CRF: the app default is target bitrate, so the assertion below
    // has to request the rate-control mode it checks.
    base[QStringLiteral("rateMode")] = QStringLiteral("crf");
    base[QStringLiteral("crf")] = 23;
    const QStringList args = argsFor(base);
    QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("libsvtav1"));
    QCOMPARE(argValue(args, QStringLiteral("-hwaccel")), QStringLiteral("vaapi"));
    QVERIFY(!args.contains(QStringLiteral("-vaapi_device")));
    QVERIFY(!args.contains(QStringLiteral("-vf")));
    QCOMPARE(argValue(args, QStringLiteral("-crf")), QStringLiteral("23"));
  }
}

// ---------------------------------------------------------------------------
// -ss/-t semantics
// ---------------------------------------------------------------------------

void TestHwParams::trimSemantics_data() {
  QTest::addColumn<QString>("id");
  QTest::addColumn<double>("start");
  QTest::addColumn<double>("end");
  QTest::addColumn<double>("expectDur");
  QTest::addColumn<bool>("expectHasT");
  QTest::addColumn<bool>("expectHasSs");
  QTest::addColumn<QString>("note");

  QTest::newRow("trim_1_2") << QStringLiteral("trim_1_2") << 1.0 << 2.0 << 1.0 << true << true
                            << QStringLiteral("正常区间 -ss 1 -t 1");
  QTest::newRow("trim_start_gt_end")
      << QStringLiteral("trim_start_gt_end") << 3.0 << 1.0 << 1.0 << false << true
      << QStringLiteral("start>end：不发 -t，静默变成 3s→文件尾（QML effectiveDuration 也按此计算）");
  QTest::newRow("trim_negative_start")
      << QStringLiteral("trim_negative_start") << -1.0 << 2.0 << 2.0 << true << false
      << QStringLiteral("负 start 钳位为 0：不产生 -ss，-t=2.0s");
  QTest::newRow("trim_end_zero") << QStringLiteral("trim_end_zero") << 1.0 << 0.0 << 3.0 << false
                                 << true << QStringLiteral("end=0 表示到文件尾");
  QTest::newRow("trim_start_equals_end")
      << QStringLiteral("trim_start_equals_end") << 2.0 << 2.0 << 2.0 << false << true
      << QStringLiteral("start==end：不发 -t，从 2s 到文件尾");
}

void TestHwParams::trimSemantics() {
  QFETCH(QString, id);
  QFETCH(double, start);
  QFETCH(double, end);
  QFETCH(double, expectDur);
  QFETCH(bool, expectHasT);
  QFETCH(bool, expectHasSs);
  QFETCH(QString, note);

  if (!m_vaapiAvailable) QSKIP("VA-API hardware encoders are not available on this machine");

  QVariantMap opts = videoOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")));
  opts[QStringLiteral("useHwAccel")] = true;
  opts[QStringLiteral("startTime")] = start;
  opts[QStringLiteral("endTime")] = end;
  const QString out = outPath(id, QStringLiteral("mp4"));
  opts[QStringLiteral("outputPath")] = out;

  const QStringList args = argsFor(opts);
  QCOMPARE(args.contains(QStringLiteral("-t")), expectHasT);
  QCOMPARE(args.contains(QStringLiteral("-ss")), expectHasSs);

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, kEncodeTimeoutMs);
  QVERIFY2(result.ok(), qPrintable(QStringLiteral("%1 failed: %2")
                                       .arg(id, errorLines(result.stderrText(), 3))));
  const MediaInfo info = parseProbe(out);
  QVERIFY2(info.parsed, qPrintable(id + QStringLiteral(": ffprobe failed")));
  qInfo().noquote() << QStringLiteral("HWTRIM|%1|start=%2|end=%3|dur=%4|expected=%5|%6")
                           .arg(id)
                           .arg(start)
                           .arg(end)
                           .arg(info.duration(), 0, 'f', 3)
                           .arg(expectDur, 0, 'f', 3)
                           .arg(note);
  QVERIFY2(std::abs(info.duration() - expectDur) <= 0.15,
           qPrintable(QStringLiteral("%1: duration=%2 expected %3 | %4")
                          .arg(id)
                          .arg(info.duration(), 0, 'f', 3)
                          .arg(expectDur, 0, 'f', 3)
                          .arg(note)));
}

void TestHwParams::reverseWithTrimProducesWrongSegment() {
  if (!m_vaapiAvailable) QSKIP("VA-API hardware encoders are not available on this machine");

  const QString tones = mediaPath(QStringLiteral("tones.mp4"));
  const QString tonesWav = mediaPath(QStringLiteral("tones.wav"));

  // Control 1: plain trim of [0.5, 1.5) must land on the black first half.
  {
    QVariantMap opts = videoOpts(tones);
    opts[QStringLiteral("useHwAccel")] = true;
    opts[QStringLiteral("startTime")] = 0.5;
    opts[QStringLiteral("endTime")] = 1.5;
    opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
    const QString out = outPath(QStringLiteral("reverse_control_trim"), QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = out;
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), argsFor(opts),
                                               kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
    const double luma = meanLumaOfFirstFrame(out);
    qInfo().noquote() << QStringLiteral("HWREVTRIM|plain_trim|first_frame_luma=%1 (expect ~16)")
                             .arg(luma, 0, 'f', 1);
    QVERIFY2(luma >= 0.0 && luma < 60.0,
             qPrintable(QStringLiteral("plain trim should start on the black half, luma=%1")
                            .arg(luma, 0, 'f', 1)));
  }

  // Control 2: reverse without trim must start on the white last frame.
  {
    QVariantMap opts = videoOpts(tones);
    opts[QStringLiteral("useHwAccel")] = true;
    opts[QStringLiteral("reverseVideo")] = true;
    opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
    const QString out = outPath(QStringLiteral("reverse_control_full"), QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = out;
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), argsFor(opts),
                                               kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
    const double luma = meanLumaOfFirstFrame(out);
    qInfo().noquote() << QStringLiteral("HWREVTRIM|reverse_full|first_frame_luma=%1 (expect ~235)")
                             .arg(luma, 0, 'f', 1);
    QVERIFY2(luma > 180.0,
             qPrintable(QStringLiteral("reverse of the full clip should start on the white half, "
                                       "luma=%1")
                            .arg(luma, 0, 'f', 1)));
  }

  // Bug: reverse + trim of [0.5, 1.5) must output the reversed black half.
  // `-t` is an *output* option, so `reverse` buffers [0.5, EOF) and the first
  // 1 s of that reversed stream is [3,4) = white. See findings HW-01.
  {
    QVariantMap opts = videoOpts(tones);
    opts[QStringLiteral("useHwAccel")] = true;
    opts[QStringLiteral("startTime")] = 0.5;
    opts[QStringLiteral("endTime")] = 1.5;
    opts[QStringLiteral("reverseVideo")] = true;
    opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
    const QString out = outPath(QStringLiteral("reverse_trim_video"), QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = out;
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), argsFor(opts),
                                               kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
    const MediaInfo info = parseProbe(out);
    QVERIFY(info.parsed);
    const double luma = meanLumaOfFirstFrame(out);
    qInfo().noquote()
        << QStringLiteral("HWREVTRIM|reverse_trim_video|dur=%1|first_frame_luma=%2 "
                          "(expected ~16, bug ~235)")
               .arg(info.duration(), 0, 'f', 3)
               .arg(luma, 0, 'f', 1);
    QVERIFY2(std::abs(info.duration() - 1.0) <= 0.15, "trim duration must still be 1 s");
    QVERIFY2(luma >= 0.0 && luma < 60.0,
             qPrintable(QStringLiteral("reverse+trim should start on the reversed black half, "
                                       "but first-frame luma=%1")
                            .arg(luma, 0, 'f', 1)));
  }

  // Audio is broken the same way: areverse buffers [0.5, EOF), so the first
  // second is 880 Hz instead of the 440 Hz inside the selected range.
  {
    QVariantMap opts = videoOpts(tonesWav, QStringLiteral("m4a"));
    opts[QStringLiteral("startTime")] = 0.5;
    opts[QStringLiteral("endTime")] = 1.5;
    opts[QStringLiteral("reverseAudio")] = true;
    opts[QStringLiteral("audioCodec")] = QStringLiteral("aac");
    const QString out = outPath(QStringLiteral("reverse_trim_audio"), QStringLiteral("m4a"));
    opts[QStringLiteral("outputPath")] = out;
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), argsFor(opts),
                                               kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
    const MediaInfo info = parseProbe(out);
    QVERIFY(info.parsed);
    const double rate = zeroCrossingRate(out);
    qInfo().noquote()
        << QStringLiteral("HWREVTRIM|reverse_trim_audio|dur=%1|zcr=%2 (440Hz ~0.11, 880Hz ~0.22)")
               .arg(info.duration(), 0, 'f', 3)
               .arg(rate, 0, 'f', 3);
    QVERIFY2(std::abs(info.duration() - 1.0) <= 0.2, "trim duration must still be 1 s");
    QVERIFY2(rate >= 0.08 && rate <= 0.15,
             qPrintable(QStringLiteral("reverse+trim audio should be 440 Hz (zcr ~0.11), got "
                                       "zcr=%1")
                            .arg(rate, 0, 'f', 3)));
  }
}

// ---------------------------------------------------------------------------
// Soft vs hard comparison
// ---------------------------------------------------------------------------

void TestHwParams::softVsHardComparison() {
  if (!m_vaapiAvailable) QSKIP("VA-API hardware encoders are not available on this machine");

  const QString source = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  struct Run {
    QString id;
    QString codec;
    bool hw = false;
  };
  const QList<Run> runs{{QStringLiteral("soft_h264_crf23"), kSoftH264, false},
                        {QStringLiteral("hard_h264_qp23"), kSoftH264, true},
                        {QStringLiteral("soft_hevc_crf23"), kSoftHevc, false},
                        {QStringLiteral("hard_hevc_qp23"), kSoftHevc, true}};

  QList<double> psnrs;
  for (const Run &run : runs) {
    QVariantMap opts = videoOpts(source);
    opts[QStringLiteral("videoCodec")] = run.codec;
    opts[QStringLiteral("useHwAccel")] = run.hw;
    opts[QStringLiteral("crf")] = 23;
    const QString out = outPath(run.id, QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = out;
    const QStringList args = argsFor(opts);
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(QStringLiteral("%1: %2")
                                         .arg(run.id, errorLines(result.stderrText(), 3))));
    const MediaInfo info = parseProbe(out);
    QVERIFY2(info.parsed, qPrintable(run.id + QStringLiteral(": ffprobe failed")));
    QString decodeErr;
    QVERIFY2(decodesClean(out, &decodeErr),
             qPrintable(QStringLiteral("%1 decode failed: %2").arg(run.id, decodeErr)));
    QCOMPARE(info.pixFmt(), QStringLiteral("yuv420p"));
    QVERIFY2(std::abs(info.duration() - 4.0) <= 0.2,
             qPrintable(QStringLiteral("%1 duration=%2").arg(run.id).arg(info.duration())));
    const double psnr = psnrYAgainst(out, source);
    psnrs << psnr;
    qInfo().noquote()
        << QStringLiteral("HWCOMPARE|%1|codec=%2|pix=%3|dur=%4|size=%5|psnr_y=%6|cmd=%7")
               .arg(run.id, info.vcodec(), info.pixFmt())
               .arg(info.duration(), 0, 'f', 3)
               .arg(QFileInfo(out).size())
               .arg(psnr, 0, 'f', 2)
               .arg(shellJoin(args));
    QVERIFY2(psnr > 30.0,
             qPrintable(QStringLiteral("%1: unexpectedly low PSNR %2").arg(run.id).arg(psnr)));
  }

  // Same numeric value, different meaning: VA-API uses QP (no CRF/psy), so it
  // trades noticeably more bits for a higher PSNR at "23". Documented in the
  // report; only a sanity assertion here.
  QCOMPARE(psnrs.size(), 4);
  qInfo().noquote() << QStringLiteral(
                           "HWCOMPARE|summary|soft_h264_psnr=%1|hard_h264_psnr=%2|"
                           "soft_hevc_psnr=%3|hard_hevc_psnr=%4")
                           .arg(psnrs.at(0), 0, 'f', 2)
                           .arg(psnrs.at(1), 0, 'f', 2)
                           .arg(psnrs.at(2), 0, 'f', 2)
                           .arg(psnrs.at(3), 0, 'f', 2);
}

void TestHwParams::vaapiRateControlIsEffective() {
  if (!m_vaapiAvailable) QSKIP("VA-API hardware encoders are not available on this machine");

  const QString source = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  struct Case {
    QString id;
    QString mode;
    int value;
  };
  const QList<Case> cases{{QStringLiteral("crf14"), QStringLiteral("crf"), 14},
                          {QStringLiteral("crf35"), QStringLiteral("crf"), 35},
                          {QStringLiteral("br500"), QStringLiteral("bitrate"), 500},
                          {QStringLiteral("br4000"), QStringLiteral("bitrate"), 4000}};
  QHash<QString, qint64> sizes;
  for (const Case &c : cases) {
    QVariantMap opts = videoOpts(source);
    opts[QStringLiteral("useHwAccel")] = true;
    opts[QStringLiteral("rateMode")] = c.mode;
    if (c.mode == QStringLiteral("bitrate")) {
      opts[QStringLiteral("videoBitrateKbps")] = c.value;
    } else {
      opts[QStringLiteral("crf")] = c.value;
    }
    const QString out = outPath(QStringLiteral("rate_") + c.id, QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = out;
    const QStringList args = argsFor(opts);
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(QStringLiteral("%1: %2")
                                         .arg(c.id, errorLines(result.stderrText(), 3))));
    QString decodeErr;
    QVERIFY2(decodesClean(out, &decodeErr),
             qPrintable(QStringLiteral("%1 decode failed: %2").arg(c.id, decodeErr)));
    sizes[c.id] = QFileInfo(out).size();
    qInfo().noquote() << QStringLiteral("HWRATE|%1|mode=%2|value=%3|size=%4")
                             .arg(c.id, c.mode)
                             .arg(c.value)
                             .arg(sizes.value(c.id));
  }
  QVERIFY2(sizes.value(QStringLiteral("crf14")) >
               sizes.value(QStringLiteral("crf35")) * 3 / 2,
           "VA-API -qp must change the size (CRF 14 vs 35)");
  QVERIFY2(sizes.value(QStringLiteral("br4000")) >
               sizes.value(QStringLiteral("br500")) * 3 / 2,
           "VA-API -b:v must change the size (500k vs 4000k)");
}

// ---------------------------------------------------------------------------
// Static argument review: AMF / QSV / NVENC / VideoToolbox (not executed)
// ---------------------------------------------------------------------------

void TestHwParams::staticHardwareEncoderArgs() {
  // These encoders do not exist on this machine (AMD + VA-API only), so only
  // the generated option strings are checked. "not executed" is recorded in
  // the findings report.
  auto optFor = [&](const QString &codec, const QString &preset = QString(),
                    const QString &rateMode = QStringLiteral("crf"), int value = 23) {
    QVariantMap o{{QStringLiteral("inputPath"), QStringLiteral("in.mp4")},
                  {QStringLiteral("outputPath"), QStringLiteral("out.mp4")},
                  {QStringLiteral("container"), QStringLiteral("mp4")},
                  {QStringLiteral("videoCodec"), codec},
                  {QStringLiteral("audioCodec"), QStringLiteral("aac")},
                  {QStringLiteral("useHwAccel"), false},
                  {QStringLiteral("rateMode"), rateMode},
                  {QStringLiteral("crf"), value},
                  {QStringLiteral("videoBitrateKbps"), value},
                  {QStringLiteral("pixFmt"), QStringLiteral("yuv420p")}};
    if (!preset.isEmpty()) o[QStringLiteral("preset")] = preset;
    return o;
  };

  // --- AMF ---------------------------------------------------------------
  {
    const QStringList args = argsFor(optFor(QStringLiteral("h264_amf"), QStringLiteral("slow")));
    QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("h264_amf"));
    QCOMPARE(argValue(args, QStringLiteral("-rc")), QStringLiteral("cqp"));
    QCOMPARE(argValue(args, QStringLiteral("-qp_i")), QStringLiteral("23"));
    QCOMPARE(argValue(args, QStringLiteral("-qp_p")), QStringLiteral("23"));
    QCOMPARE(argValue(args, QStringLiteral("-qp_b")), QStringLiteral("23"));
    QCOMPARE(argValue(args, QStringLiteral("-quality")), QStringLiteral("quality"));
    qInfo().noquote() << QStringLiteral("HWSTATIC|h264_amf|preset=slow|quality=quality|only_i_p_qp");

    QCOMPARE(argValue(argsFor(optFor(QStringLiteral("h264_amf"), QStringLiteral("ultrafast"))),
                      QStringLiteral("-quality")),
             QStringLiteral("speed"));
    QCOMPARE(argValue(argsFor(optFor(QStringLiteral("hevc_amf"), QStringLiteral("medium"))),
                      QStringLiteral("-quality")),
             QStringLiteral("balanced"));
    QCOMPARE(argValue(argsFor(optFor(QStringLiteral("hevc_amf"), QStringLiteral("veryslow"))),
                      QStringLiteral("-quality")),
             QStringLiteral("quality"));

    const QStringList av1 = argsFor(optFor(QStringLiteral("av1_amf")));
    QCOMPARE(argValue(av1, QStringLiteral("-rc")), QStringLiteral("qvbr"));
    QCOMPARE(argValue(av1, QStringLiteral("-qvbr_quality_level")), QStringLiteral("23"));

    // Bitrate mode passes only -b:v and relies on the encoder default RC.
    const QStringList amfBr =
        argsFor(optFor(QStringLiteral("h264_amf"), QString(), QStringLiteral("bitrate"), 2500));
    QCOMPARE(argValue(amfBr, QStringLiteral("-b:v")), QStringLiteral("2500k"));
    QVERIFY(!amfBr.contains(QStringLiteral("-rc")));
    qInfo().noquote()
        << QStringLiteral("HWSTATIC|h264_amf|bitrate_mode|only_b:v_no_rc (未实测：默认 RC 未知)");
  }

  // --- QSV ---------------------------------------------------------------
  {
    const QStringList args = argsFor(optFor(QStringLiteral("h264_qsv"), QStringLiteral("slow")));
    QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("h264_qsv"));
    QCOMPARE(argValue(args, QStringLiteral("-global_quality")), QStringLiteral("23"));
    QCOMPARE(argValue(args, QStringLiteral("-preset")), QStringLiteral("slow"));
    QCOMPARE(argValue(args, QStringLiteral("-pix_fmt")), QStringLiteral("yuv420p"));
    qInfo().noquote() << QStringLiteral("HWSTATIC|h264_qsv|global_quality=23|preset_dropped");

    const QStringList hevc = argsFor(optFor(QStringLiteral("hevc_qsv")));
    QCOMPARE(argValue(hevc, QStringLiteral("-c:v")), QStringLiteral("hevc_qsv"));
    QCOMPARE(argValue(hevc, QStringLiteral("-global_quality")), QStringLiteral("23"));

    const QStringList br =
        argsFor(optFor(QStringLiteral("h264_qsv"), QString(), QStringLiteral("bitrate"), 2500));
    QCOMPARE(argValue(br, QStringLiteral("-b:v")), QStringLiteral("2500k"));
    QVERIFY(!br.contains(QStringLiteral("-global_quality")));
  }

  // --- NVENC -------------------------------------------------------------
  {
    const QStringList args = argsFor(optFor(QStringLiteral("h264_nvenc"), QStringLiteral("slow")));
    QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("h264_nvenc"));
    QCOMPARE(argValue(args, QStringLiteral("-rc")), QStringLiteral("vbr"));
    QCOMPARE(argValue(args, QStringLiteral("-cq")), QStringLiteral("23"));
    QCOMPARE(argValue(args, QStringLiteral("-b:v")), QStringLiteral("0"));
    QCOMPARE(argValue(args, QStringLiteral("-preset")), QStringLiteral("p6"));

    const QMap<QString, QString> expected{{QStringLiteral("ultrafast"), QStringLiteral("p1")},
                                          {QStringLiteral("veryfast"), QStringLiteral("p2")},
                                          {QStringLiteral("fast"), QStringLiteral("p3")},
                                          {QStringLiteral("medium"), QStringLiteral("p4")},
                                          {QStringLiteral("slow"), QStringLiteral("p6")},
                                          {QStringLiteral("veryslow"), QStringLiteral("p7")}};
    for (auto it = expected.begin(); it != expected.end(); ++it) {
      const QStringList mapped = argsFor(optFor(QStringLiteral("h264_nvenc"), it.key()));
      QCOMPARE(argValue(mapped, QStringLiteral("-preset")), it.value());
    }
    const QStringList hevc = argsFor(optFor(QStringLiteral("hevc_nvenc")));
    QCOMPARE(argValue(hevc, QStringLiteral("-c:v")), QStringLiteral("hevc_nvenc"));
    QCOMPARE(argValue(hevc, QStringLiteral("-cq")), QStringLiteral("23"));

    const QStringList br =
        argsFor(optFor(QStringLiteral("h264_nvenc"), QString(), QStringLiteral("bitrate"), 2500));
    QCOMPARE(argValue(br, QStringLiteral("-b:v")), QStringLiteral("2500k"));
    QVERIFY(!br.contains(QStringLiteral("-cq")));
  }

  // --- VideoToolbox ------------------------------------------------------
  {
    const QStringList args =
        argsFor(optFor(QStringLiteral("h264_videotoolbox"), QString(), QStringLiteral("crf"), 23));
    QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("h264_videotoolbox"));
    QCOMPARE(argValue(args, QStringLiteral("-q:v")), QStringLiteral("54"));  // 100 - 2*23
    QVERIFY(!args.contains(QStringLiteral("-crf")));
    qInfo().noquote()
        << QStringLiteral("HWSTATIC|h264_videotoolbox|q:v=54 (macOS, 未实测)");
  }

  // --- prores_ks must not receive -crf (prores_ks has no crf option) --
  {
    QVariantMap o = optFor(QStringLiteral("prores_ks"));
    o[QStringLiteral("container")] = QStringLiteral("mov");
    const QStringList args = argsFor(o);
    QVERIFY(!args.contains(QStringLiteral("-crf")));
  }
}

// ---------------------------------------------------------------------------
// Metadata / faststart / extraArgs
// ---------------------------------------------------------------------------

void TestHwParams::metadataFaststartAndExtraArgs() {
  if (!m_vaapiAvailable) QSKIP("VA-API hardware encoders are not available on this machine");

  // stripMetadata removes the global title tag.
  {
    QVariantMap opts = videoOpts(m_metaInput);
    opts[QStringLiteral("useHwAccel")] = true;
    opts[QStringLiteral("stripMetadata")] = true;
    const QString out = outPath(QStringLiteral("strip_metadata"), QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = out;
    const QStringList args = argsFor(opts);
    QCOMPARE(argValue(args, QStringLiteral("-map_metadata")), QStringLiteral("-1"));
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
    const MediaInfo info = parseProbe(out);
    QVERIFY(info.parsed);
    QVERIFY2(!info.tags().contains(QStringLiteral("title")),
             "stripMetadata must remove the title tag");
    qInfo().noquote() << QStringLiteral("HWMETA|strip_metadata|title_removed=1");
  }

  // faststart places moov before mdat; disabling it leaves moov at the end.
  {
    QVariantMap opts = videoOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")));
    opts[QStringLiteral("useHwAccel")] = true;
    const QString fastOut = outPath(QStringLiteral("faststart_on"), QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = fastOut;
    const QStringList fastArgs = argsFor(opts);
    QCOMPARE(argValue(fastArgs, QStringLiteral("-movflags")), QStringLiteral("+faststart"));
    auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), fastArgs, kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
    const QStringList order = moovMdatOrder(fastOut);
    QCOMPARE(order.size(), 2);
    const int moov = order.at(0).toInt();
    const int mdat = order.at(1).toInt();
    QVERIFY2(moov >= 0 && mdat >= 0 && moov < mdat,
             qPrintable(QStringLiteral("faststart: moov=%1 mdat=%2").arg(moov).arg(mdat)));

    opts[QStringLiteral("faststart")] = false;
    const QString slowOut = outPath(QStringLiteral("faststart_off"), QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = slowOut;
    const QStringList slowArgs = argsFor(opts);
    QVERIFY(!slowArgs.contains(QStringLiteral("-movflags")));
    result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), slowArgs, kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
    const QStringList slowOrder = moovMdatOrder(slowOut);
    QCOMPARE(slowOrder.size(), 2);
    QVERIFY2(slowOrder.at(0).toInt() > slowOrder.at(1).toInt(),
             "without faststart moov is expected after mdat");
    qInfo().noquote() << QStringLiteral("HWMETA|faststart|on=%1,%2|off=%3,%4")
                             .arg(moov)
                             .arg(mdat)
                             .arg(slowOrder.at(0))
                             .arg(slowOrder.at(1));
  }

  // extraArgs are split like a shell (quoted metadata value keeps its space)
  // and appended immediately before the output path.
  {
    QVariantMap opts = videoOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")));
    opts[QStringLiteral("useHwAccel")] = true;
    opts[QStringLiteral("extraArgs")] =
        QStringLiteral("-metadata \"title=Hello World\" -max_muxing_queue_size 128");
    const QString out = outPath(QStringLiteral("extra_args"), QStringLiteral("mp4"));
    opts[QStringLiteral("outputPath")] = out;
    const QStringList args = argsFor(opts);
    QVERIFY(args.contains(QStringLiteral("title=Hello World")));
    QVERIFY(args.contains(QStringLiteral("-max_muxing_queue_size")));
    QCOMPARE(args.last(), out);
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, kEncodeTimeoutMs);
    QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
    const MediaInfo info = parseProbe(out);
    QVERIFY(info.parsed);
    QCOMPARE(info.tags().value(QStringLiteral("title")).toString(),
             QStringLiteral("Hello World"));
    qInfo().noquote() << QStringLiteral("HWMETA|extra_args|title=Hello World");
  }
}

// ---------------------------------------------------------------------------
// Stream copy with hardware toggle on
// ---------------------------------------------------------------------------

void TestHwParams::copyModeIgnoresHardwarePlumbing() {
  if (!m_vaapiAvailable) QSKIP("VA-API hardware encoders are not available on this machine");

  QVariantMap opts = videoOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")));
  opts[QStringLiteral("videoCodec")] = QStringLiteral("copy");
  opts[QStringLiteral("useHwAccel")] = true;
  opts[QStringLiteral("width")] = 320;
  opts[QStringLiteral("height")] = 180;
  const QString out = outPath(QStringLiteral("copy_hw"), QStringLiteral("mp4"));
  opts[QStringLiteral("outputPath")] = out;
  const QStringList args = argsFor(opts);

  QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("copy"));
  QVERIFY(!args.contains(QStringLiteral("-vaapi_device")));
  QVERIFY(!args.contains(QStringLiteral("-hwaccel")));
  QVERIFY(!args.contains(QStringLiteral("-vf")));
  QVERIFY(!args.contains(QStringLiteral("-pix_fmt")));
  QVERIFY(!args.contains(QStringLiteral("-b:v")));
  QVERIFY(!args.contains(QStringLiteral("-qp")));

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, kEncodeTimeoutMs);
  QVERIFY2(result.ok(), qPrintable(errorLines(result.stderrText(), 3)));
  const MediaInfo info = parseProbe(out);
  QVERIFY(info.parsed);
  QCOMPARE(info.vcodec(), QStringLiteral("h264"));
  QCOMPARE(info.width(), 640);
  QCOMPARE(info.height(), 360);
  qInfo().noquote() << QStringLiteral("HWCOPY|copy_with_hw_toggle|codec=%1|%2x%3")
                           .arg(info.vcodec())
                           .arg(info.width())
                           .arg(info.height());
}

QTEST_MAIN(TestHwParams)
#include "tst_hw_params.moc"
