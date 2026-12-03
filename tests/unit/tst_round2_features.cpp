// Round-2 feature & regression tests for FFChan (task-8, HEAD 7d89ffa).
//
// Scope:
//   A. New feature "GIF -> video" (loopCount / odd / transparent / single-frame
//      / uppercase .GIF / 1x1 / mp4+webm+mkv / no-audio input / argument
//      generation / illegal loopCount clamping).
//   B. Reverse + trim regression (two-tone video + two-tone audio, several
//      start/end ranges, reverse+VAAPI+scale+fps, and the reverse *preview*
//      first-frame contract).
//   C. VA-API minimum-size fallback (crop 101x101, explicit h264_vaapi, scale
//      boundary 101/127/128/129).
//   D. Other repaired regressions (AAC high sample-rate clamp, loudnorm 48 kHz,
//      MOV/M4V codec lists, canStreamCopy, PNG compression ladder, PDF->txt,
//      Markdown preview wiring).
//
// Every case that can execute media really runs ffmpeg/ffprobe and fully
// decodes the output. All outputs go to QTemporaryDir; QSettings are
// redirected to a temporary config so the developer's real configuration is
// untouched. Audio output is never opened (CTA/quiet-audio.env is applied by
// the harness), and no QML/desktop dialog is started.
#include "app/Settings.h"
#include "services/DocumentService.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"
#include "support/ffchan_test.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

#include <cmath>
#include <cstring>
#include <memory>

using namespace FFChan;

namespace {

constexpr int kEncodeTimeoutMs = 180000;
const QString kRenderNode = QStringLiteral("/dev/dri/renderD128");

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

QString fixture(const QString &name) { return FFChanTest::fixturePath(name); }

QString shellJoin(const QStringList &args) {
  QStringList parts;
  parts.reserve(args.size());
  for (const QString &arg : args) {
    if (arg.isEmpty() || arg.contains(QLatin1Char(' ')) || arg.contains(QLatin1Char(',')) ||
        arg.contains(QLatin1Char('\'')) || arg.contains(QLatin1Char(';'))) {
      QString quoted = arg;
      quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
      parts << QStringLiteral("'") + quoted + QStringLiteral("'");
    } else {
      parts << arg;
    }
  }
  return parts.join(QLatin1Char(' '));
}

QString argValue(const QStringList &args, const QString &key) {
  const int i = args.indexOf(key);
  return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
}

bool hasArg(const QStringList &args, const QString &key, const QString &value) {
  for (int i = 0; i + 1 < args.size(); ++i) {
    if (args.at(i) == key && args.at(i + 1) == value) return true;
  }
  return false;
}

QString commandOf(const QStringList &args) { return QStringLiteral("ffmpeg ") + shellJoin(args); }

QString stderrTail(const QString &text, int maxLines = 6) {
  const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  if (lines.isEmpty()) return QStringLiteral("<empty stderr>");
  QStringList picked;
  // Prefer diagnostic lines, fall back to the tail.
  for (const QString &raw : lines) {
    const QString low = raw.toLower();
    if (low.contains(QStringLiteral("error")) || low.contains(QStringLiteral("failed")) ||
        low.contains(QStringLiteral("invalid")) || low.contains(QStringLiteral("not supported")) ||
        low.contains(QStringLiteral("unsupported")) || low.contains(QStringLiteral("does not support")) ||
        low.contains(QStringLiteral("constraints:")) || low.contains(QStringLiteral("unable"))) {
      picked << raw.trimmed();
      if (picked.size() >= maxLines) break;
    }
  }
  if (picked.isEmpty()) picked = lines.mid(qMax(0, lines.size() - maxLines));
  return picked.join(QStringLiteral(" | "));
}

// One ffmpeg invocation. ok == exit 0 AND the output exists and is non-empty.
struct RunResult {
  bool ok = false;
  bool finished = false;
  int exitCode = -1;
  QString command;
  QString stderrText;
  QString output;
};

RunResult runFfmpeg(const QStringList &args, const QString &output, int timeoutMs = kEncodeTimeoutMs) {
  RunResult r;
  r.command = commandOf(args);
  r.output = output;
  const FFChanTest::ProcessResult p =
      FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, timeoutMs);
  r.finished = p.finished;
  r.exitCode = p.exitCode;
  r.stderrText = p.stderrText();
  r.ok = p.ok() && QFileInfo::exists(output) && QFileInfo(output).size() > 0;
  return r;
}

QString describeRun(const RunResult &r, const QString &expected, const QString &actual,
                    const QString &sourceLine, const QString &severity) {
  return QStringLiteral("期望: %1\n实际: %2\n  exit=%3 finished=%4 size=%5\n命令: %6\nstderr: %7\n源码: %8\n级别: %9")
      .arg(expected,
           actual)
      .arg(r.exitCode)
      .arg(r.finished ? QStringLiteral("true") : QStringLiteral("false"))
      .arg(QFileInfo::exists(r.output) ? QString::number(QFileInfo(r.output).size())
                                       : QStringLiteral("missing"))
      .arg(r.command, stderrTail(r.stderrText), sourceLine, severity);
}

QString describeArgs(const QStringList &args, const QString &expected, const QString &actual,
                     const QString &sourceLine, const QString &severity) {
  return QStringLiteral("期望: %1\n实际: %2\n完整参数: %3\n源码: %4\n级别: %5")
      .arg(expected, actual, commandOf(args), sourceLine, severity);
}

struct ProbeInfo {
  bool parsed = false;
  QJsonObject format;
  QJsonObject video;
  QJsonObject audio;

  QString vcodec() const { return video.value(QStringLiteral("codec_name")).toString(); }
  QString acodec() const { return audio.value(QStringLiteral("codec_name")).toString(); }
  QString pixFmt() const { return video.value(QStringLiteral("pix_fmt")).toString(); }
  int width() const { return video.value(QStringLiteral("width")).toInt(); }
  int height() const { return video.value(QStringLiteral("height")).toInt(); }
  int sampleRate() const { return audio.value(QStringLiteral("sample_rate")).toString().toInt(); }
  int channels() const { return audio.value(QStringLiteral("channels")).toInt(); }
  QString formatName() const { return format.value(QStringLiteral("format_name")).toString(); }

  double duration() const {
    double value = format.value(QStringLiteral("duration")).toString().toDouble();
    if (value <= 0.0) value = video.value(QStringLiteral("duration")).toString().toDouble();
    if (value <= 0.0) value = audio.value(QStringLiteral("duration")).toString().toDouble();
    return value;
  }

  double fps() const {
    const QString rate = video.value(QStringLiteral("avg_frame_rate")).toString();
    const QStringList parts = rate.split(QLatin1Char('/'));
    if (parts.size() == 2 && parts.at(1).toDouble() > 0.0) {
      return parts.at(0).toDouble() / parts.at(1).toDouble();
    }
    return video.value(QStringLiteral("r_frame_rate")).toString().split(QLatin1Char('/')).value(0).toDouble();
  }
};

ProbeInfo probeFile(const QString &file) {
  ProbeInfo info;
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
  const FFChanTest::ProcessResult r = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-i"), file, QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")},
      120000);
  if (r.ok()) return true;
  if (error) *error = stderrTail(r.stderrText(), 4);
  return false;
}

double meanLumaOfFirstFrame(const QString &file) {
  const FFChanTest::ProcessResult r = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-i"), file, QStringLiteral("-frames:v"), QStringLiteral("1"),
       QStringLiteral("-f"), QStringLiteral("rawvideo"), QStringLiteral("-pix_fmt"),
       QStringLiteral("gray"), QStringLiteral("-")},
      120000);
  if (!r.ok() || r.out.isEmpty()) return -1.0;
  qint64 sum = 0;
  for (char raw : r.out) sum += static_cast<unsigned char>(raw);
  return static_cast<double>(sum) / static_cast<double>(r.out.size());
}

// ZCR of the first second of decoded mono audio at 8 kHz.
double zeroCrossingRate(const QString &file) {
  const FFChanTest::ProcessResult r = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-i"), file, QStringLiteral("-t"), QStringLiteral("1"),
       QStringLiteral("-f"), QStringLiteral("s16le"), QStringLiteral("-ac"), QStringLiteral("1"),
       QStringLiteral("-ar"), QStringLiteral("8000"), QStringLiteral("-")},
      120000);
  if (!r.ok() || r.out.size() < 8) return -1.0;
  const int samples = static_cast<int>(r.out.size() / 2);
  qint16 previous = 0;
  std::memcpy(&previous, r.out.constData(), 2);
  int crossings = 0;
  for (int i = 1; i < samples; ++i) {
    qint16 current = 0;
    std::memcpy(&current, r.out.constData() + 2 * i, 2);
    if ((previous < 0 && current >= 0) || (previous >= 0 && current < 0)) ++crossings;
    previous = current;
  }
  return static_cast<double>(crossings) / static_cast<double>(samples);
}

QStringList optionIds(const QVariantList &options) {
  QStringList ids;
  for (const QVariant &value : options) ids << value.toMap().value(QStringLiteral("id")).toString();
  return ids;
}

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

// GIF encoding options as emitted by ConvertPage.qml for the gif_to_video preset.
QVariantMap gifOpts(const QString &input, const QString &output, const QString &container,
                    const QString &videoCodec, int loopCount,
                    const QString &audioCodec = QStringLiteral("none")) {
  QVariantMap opts;
  opts[QStringLiteral("inputPath")] = input;
  opts[QStringLiteral("outputPath")] = output;
  opts[QStringLiteral("container")] = container;
  opts[QStringLiteral("videoCodec")] = videoCodec;
  opts[QStringLiteral("audioCodec")] = audioCodec;
  opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
  opts[QStringLiteral("crf")] = 26;
  opts[QStringLiteral("loopCount")] = loopCount;
  return opts;
}

QVariantMap transcodeOpts(const QString &input, const QString &output) {
  QVariantMap opts;
  opts[QStringLiteral("inputPath")] = input;
  opts[QStringLiteral("outputPath")] = output;
  opts[QStringLiteral("container")] = QStringLiteral("mp4");
  opts[QStringLiteral("videoCodec")] = QStringLiteral("libx264");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("none");
  opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
  opts[QStringLiteral("crf")] = 23;
  return opts;
}

}  // namespace

// ---------------------------------------------------------------------------
// Test class
// ---------------------------------------------------------------------------

class TestRound2Features : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  // --- A. GIF -> video (new feature) -------------------------------------
  void gifLoopCountDurations_data();
  void gifLoopCountDurations();
  void gifEdgeInputs_data();
  void gifEdgeInputs();
  void gifOneByOneInput();
  void gifContainersAndAudioModes_data();
  void gifContainersAndAudioModes();
  void gifArgConstructionAndLoopClamp_data();
  void gifArgConstructionAndLoopClamp();

  // --- B. reverse + trim regression --------------------------------------
  void reverseTrimVideo_data();
  void reverseTrimVideo();
  void reverseTrimAudio_data();
  void reverseTrimAudio();
  void reverseTrimVaapiScaleFps();
  void reversePreviewFirstFrameMatchesTrimRange();

  // --- C. VA-API small dimensions ----------------------------------------
  void vaapiSmallCropFallsBackToSoftware();
  void vaapiExplicitSmallCropClearErrorOrFallback();
  void vaapiScaleBoundary_data();
  void vaapiScaleBoundary();

  // --- D. other repaired regressions -------------------------------------
  void aacHighSampleRateClamped_data();
  void aacHighSampleRateClamped();
  void loudnormDefaultsTo48k();
  void movM4vCodecListsHaveNoInvalidCombos();
  void canStreamCopyRegressions();
  void pngCompressionLevelsDecreaseSize();
  void pdfToTextKeepsWordsTogether();
  void markdownPreviewConfiguration();

private:
  QString outPath(const QString &name) const { return QDir(m_outDir->path()).filePath(name); }
  QString mediaPath(const QString &name) const { return QDir(m_mediaDir->path()).filePath(name); }
  QStringList argsFor(const QVariantMap &opts) const { return m_service->buildTranscodeArgs(opts); }

  // Create a file with ffmpeg; returns an error string (empty on success).
  QString generate(const QStringList &args, const QString &output, const QString &what) {
    QStringList full{QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"),
                     QStringLiteral("error"), QStringLiteral("-y")};
    full << args << output;
    const FFChanTest::ProcessResult r =
        FFChanTest::runProcess(FFChanTest::ffmpegBin(), full, kEncodeTimeoutMs);
    if (r.ok() && QFileInfo::exists(output) && QFileInfo(output).size() > 0) return {};
    return QStringLiteral("生成 %1 失败\n命令: %2\nstderr: %3")
        .arg(what, commandOf(full), stderrTail(r.stderrText()));
  }

  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<QTemporaryDir> m_mediaDir;
  std::unique_ptr<QTemporaryDir> m_outDir;
  std::unique_ptr<FFmpegService> m_service;
  bool m_vaapi = false;

  QString m_tones;      // 4 s: video black [0,2) white [2,4); audio 440 Hz then 880 Hz
  QString m_gifAnim;    // fixture sample_anim.gif, 160x120 @10 fps, 1.0 s
  QString m_gifOdd;     // 101x99
  QString m_gifTrans;   // transparent 64x64
  QString m_gifSingle;  // single frame 32x32
  QString m_gifOne;     // 1x1
  QString m_gifUpper;   // uppercase .GIF copy of the fixture
};

// ---------------------------------------------------------------------------
// Lifecycle & fixtures
// ---------------------------------------------------------------------------

void TestRound2Features::initTestCase() {
  QVERIFY2(QFileInfo::exists(fixture(QStringLiteral("sample_anim.gif"))),
           qPrintable(QStringLiteral("缺少 fixture: %1 — 先运行 make fixtures")
                          .arg(fixture(QStringLiteral("sample_anim.gif")))));
  QVERIFY2(QFileInfo::exists(fixture(QStringLiteral("sample_h264_noaudio.mp4"))),
           qPrintable(QStringLiteral("缺少 fixture: %1").arg(fixture(QStringLiteral("sample_h264_noaudio.mp4")))));
  QVERIFY2(!QStandardPaths::findExecutable(FFChanTest::ffmpegBin()).isEmpty() ||
               QFileInfo(FFChanTest::ffmpegBin()).isExecutable(),
           qPrintable(QStringLiteral("ffmpeg 不可执行: %1").arg(FFChanTest::ffmpegBin())));

  m_settingsDir = std::make_unique<QTemporaryDir>();
  m_mediaDir = std::make_unique<QTemporaryDir>();
  m_outDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  QVERIFY(m_mediaDir->isValid());
  QVERIFY(m_outDir->isValid());

  // Isolate QSettings from the developer's real ~/.config.
  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("Round2FeaturesTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
  FFChan::setSetting(QStringLiteral("ffmpeg/hwaccel"), QStringLiteral("vaapi"));
  FFChan::setSetting(QStringLiteral("ffmpeg/vaapi-device"), kRenderNode);

  m_service = std::make_unique<FFmpegService>();
  m_service->refreshVersion();
  QVERIFY2(!m_service->ffmpegVersion().isEmpty(), "refreshVersion() 未解析到 ffmpeg -version");
  m_vaapi = QFileInfo::exists(kRenderNode) &&
            m_service->hwEncoders().contains(QStringLiteral("h264_vaapi"));
  qInfo().noquote() << QStringLiteral("R2|env|ffmpeg=%1|vaapi=%2|hwEncoders=%3")
                           .arg(FFChanTest::ffmpegBin(),
                                m_vaapi ? QStringLiteral("yes") : QStringLiteral("no"),
                                m_service->hwEncoders().join(QLatin1Char(',')));

  // Two-tone A/V source: 0-2 s black + 440 Hz, 2-4 s white + 880 Hz.
  m_tones = mediaPath(QStringLiteral("tones.mp4"));
  QString err = generate(
      {QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("color=c=black:s=320x240:r=30:d=2"),
       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("color=c=white:s=320x240:r=30:d=2"),
       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("sine=frequency=440:sample_rate=48000:duration=2"),
       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("sine=frequency=880:sample_rate=48000:duration=2"),
       QStringLiteral("-filter_complex"),
       QStringLiteral("[0:v][1:v]concat=n=2:v=1:a=0,format=yuv420p[v];"
                      "[2:a][3:a]concat=n=2:v=0:a=1[a]"),
       QStringLiteral("-map"), QStringLiteral("[v]"), QStringLiteral("-map"),
       QStringLiteral("[a]"), QStringLiteral("-c:v"), QStringLiteral("libx264"),
       QStringLiteral("-preset"), QStringLiteral("ultrafast"), QStringLiteral("-pix_fmt"),
       QStringLiteral("yuv420p"), QStringLiteral("-c:a"), QStringLiteral("aac"),
       QStringLiteral("-shortest")},
      m_tones, QStringLiteral("tones.mp4"));
  QVERIFY2(err.isEmpty(), qPrintable(err));
  const ProbeInfo tones = probeFile(m_tones);
  QVERIFY2(tones.parsed && std::abs(tones.duration() - 4.0) < 0.2,
           qPrintable(QStringLiteral("tones.mp4 时长异常: %1").arg(tones.duration())));

  m_gifAnim = fixture(QStringLiteral("sample_anim.gif"));
  const ProbeInfo gifInfo = probeFile(m_gifAnim);
  QVERIFY2(gifInfo.parsed && gifInfo.width() == 160 && gifInfo.height() == 120,
           "sample_anim.gif 尺寸不是 160x120");
  QVERIFY2(std::abs(gifInfo.duration() - 1.0) < 0.05,
           qPrintable(QStringLiteral("sample_anim.gif 时长不是 1.0 s: %1").arg(gifInfo.duration())));

  // 101x99 palette GIF. `color`/`testsrc2` round to even on FFmpeg 6.1;
  // nullsrc keeps the odd size and works on both 6.1 and 9.x.
  m_gifOdd = mediaPath(QStringLiteral("odd_101x99.gif"));
  err = generate({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                  QStringLiteral("nullsrc=s=101x99:d=1"), QStringLiteral("-vf"),
                  QStringLiteral("drawbox=x=0:y=0:w=51:h=50:color=red:t=fill,format=rgb24"),
                  QStringLiteral("-f"), QStringLiteral("gif")},
                 m_gifOdd, QStringLiteral("odd_101x99.gif"));
  QVERIFY2(err.isEmpty(), qPrintable(err));
  const ProbeInfo oddInfo = probeFile(m_gifOdd);
  QVERIFY2(oddInfo.width() == 101 && oddInfo.height() == 99,
           qPrintable(QStringLiteral("奇数 GIF 尺寸应为 101x99，实际 %1x%2")
                          .arg(oddInfo.width())
                          .arg(oddInfo.height())));

  // Transparent GIF (palette with reserved transparent index).
  m_gifTrans = mediaPath(QStringLiteral("transparent.gif"));
  err = generate({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                  QStringLiteral("color=c=blue@0.5:s=64x64:rate=10:duration=1"),
                  QStringLiteral("-vf"),
                  QStringLiteral("split[a][b];[a]palettegen=reserve_transparent=1[p];"
                                 "[b][p]paletteuse=alpha_threshold=128")},
                 m_gifTrans, QStringLiteral("transparent.gif"));
  QVERIFY2(err.isEmpty(), qPrintable(err));
  QVERIFY2(probeFile(m_gifTrans).parsed, "透明 GIF ffprobe 失败");

  // Single-frame GIF.
  m_gifSingle = mediaPath(QStringLiteral("single_frame.gif"));
  err = generate({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                  QStringLiteral("testsrc2=size=32x32:rate=10:duration=0.1"),
                  QStringLiteral("-frames:v"), QStringLiteral("1")},
                 m_gifSingle, QStringLiteral("single_frame.gif"));
  QVERIFY2(err.isEmpty(), qPrintable(err));
  const ProbeInfo singleInfo = probeFile(m_gifSingle);
  QVERIFY2(singleInfo.parsed, "单帧 GIF ffprobe 失败");
  QVERIFY2(singleInfo.video.value(QStringLiteral("nb_frames")).toString() == QStringLiteral("1") ||
               singleInfo.video.value(QStringLiteral("nb_frames")).toInt() == 1,
           "单帧 GIF 应只有 1 帧");

  // 1x1 GIF (degenerate but valid).
  m_gifOne = mediaPath(QStringLiteral("one_1x1.gif"));
  err = generate({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                  QStringLiteral("nullsrc=s=1x1:d=1"), QStringLiteral("-frames:v"),
                  QStringLiteral("1"), QStringLiteral("-f"), QStringLiteral("gif")},
                 m_gifOne, QStringLiteral("one_1x1.gif"));
  QVERIFY2(err.isEmpty(), qPrintable(err));
  const ProbeInfo oneInfo = probeFile(m_gifOne);
  QVERIFY2(oneInfo.width() == 1 && oneInfo.height() == 1,
           qPrintable(QStringLiteral("1x1 GIF 尺寸异常: %1x%2")
                          .arg(oneInfo.width())
                          .arg(oneInfo.height())));

  // Uppercase .GIF (extension case must not change the GIF detection).
  m_gifUpper = mediaPath(QStringLiteral("UPPER_FIXTURE.GIF"));
  QVERIFY2(QFile::copy(m_gifAnim, m_gifUpper), "复制大写 .GIF 失败");
}

void TestRound2Features::cleanupTestCase() {
  m_service.reset();
  m_outDir.reset();
  m_mediaDir.reset();
  m_settingsDir.reset();
}

// ---------------------------------------------------------------------------
// A. GIF -> video
// ---------------------------------------------------------------------------

void TestRound2Features::gifLoopCountDurations_data() {
  QTest::addColumn<int>("loopCount");
  QTest::addColumn<double>("expectedDuration");

  QTest::newRow("loop_1x") << 1 << 1.0;
  QTest::newRow("loop_3x") << 3 << 3.0;
  QTest::newRow("loop_10x") << 10 << 10.0;
}

void TestRound2Features::gifLoopCountDurations() {
  QFETCH(int, loopCount);
  QFETCH(double, expectedDuration);

  const QString out = outPath(QStringLiteral("gif_loop_%1.mp4").arg(loopCount));
  const QVariantMap opts = gifOpts(m_gifAnim, out, QStringLiteral("mp4"),
                                   QStringLiteral("libx264"), loopCount);
  const QStringList args = argsFor(opts);
  QVERIFY2(!args.isEmpty(), "GIF 转视频参数为空");

  if (loopCount > 1) {
    QVERIFY2(args.contains(QStringLiteral("-stream_loop")),
             qPrintable(describeArgs(args, QStringLiteral("LoopCount>1 时必须包含 -stream_loop"),
                                     QStringLiteral("未包含 -stream_loop"),
                                     QStringLiteral("FFmpegService.cpp:1091-1096"), QStringLiteral("P2"))));
    QCOMPARE(argValue(args, QStringLiteral("-stream_loop")), QString::number(loopCount - 1));
    QVERIFY2(args.indexOf(QStringLiteral("-stream_loop")) < args.indexOf(QStringLiteral("-i")),
             qPrintable(describeArgs(args,
                                     QStringLiteral("-stream_loop 必须出现在 -i 之前（输入选项）"),
                                     QStringLiteral("-stream_loop 位于 -i 之后"),
                                     QStringLiteral("FFmpegService.cpp:1093-1097"),
                                     QStringLiteral("P2"))));
  } else {
    QVERIFY2(!args.contains(QStringLiteral("-stream_loop")),
             qPrintable(describeArgs(args, QStringLiteral("LoopCount=1 不应循环输入"),
                                     QStringLiteral("仍输出 -stream_loop"),
                                     QStringLiteral("FFmpegService.cpp:1093-1097"),
                                     QStringLiteral("P2"))));
  }

  QCOMPARE(argValue(args, QStringLiteral("-pix_fmt")), QStringLiteral("yuv420p"));
  QVERIFY2(argValue(args, QStringLiteral("-vf")).contains(QStringLiteral("trunc(iw/2)*2")) &&
               argValue(args, QStringLiteral("-vf")).contains(QStringLiteral("trunc(ih/2)*2")),
           qPrintable(describeArgs(args,
                                   QStringLiteral("GIF 输入必须自动对齐偶数尺寸"),
                                   QStringLiteral("-vf 缺少偶数对齐 scale"),
                                   QStringLiteral("FFmpegService.cpp:1189-1206"),
                                   QStringLiteral("P2"))));

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("GIF loopCount=%1 编码成功").arg(loopCount),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1088-1097"),
                                          QStringLiteral("P1"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, qPrintable(QStringLiteral("ffprobe 失败: %1").arg(out)));
  QCOMPARE(info.vcodec(), QStringLiteral("h264"));
  QCOMPARE(info.pixFmt(), QStringLiteral("yuv420p"));
  QVERIFY2(std::abs(info.duration() - expectedDuration) <= 0.3,
           qPrintable(QStringLiteral("loopCount=%1：输出时长=%2 s，期望≈%3 s（GIF 1.0 s × N）\n"
                                     "命令: %4\n源码: FFmpegService.cpp:1091-1097\n级别: P1")
                          .arg(loopCount)
                          .arg(info.duration(), 0, 'f', 3)
                          .arg(expectedDuration, 0, 'f', 1)
                          .arg(run.command)));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("loopCount=%1 输出无法完整解码: %2\n命令: %3\n级别: P1")
                          .arg(loopCount)
                          .arg(decodeErr, run.command)));
  qInfo().noquote() << QStringLiteral("R2|gif_loop|loop=%1|dur=%2|expected=%3|ok")
                           .arg(loopCount)
                           .arg(info.duration(), 0, 'f', 3)
                           .arg(expectedDuration, 0, 'f', 1);
}

void TestRound2Features::gifEdgeInputs_data() {
  QTest::addColumn<QString>("id");
  QTest::addColumn<QString>("input");
  QTest::addColumn<int>("expectedW");
  QTest::addColumn<int>("expectedH");
  QTest::addColumn<double>("minDuration");
  QTest::addColumn<double>("maxDuration");
  QTest::addColumn<QString>("note");

  QTest::newRow("odd_101x99")
      << QStringLiteral("odd_101x99") << QStringLiteral("@gif_odd") << 100 << 98 << 0.7 << 1.3
      << QStringLiteral("奇数 101x99 → 偶数 100x98");
  QTest::newRow("uppercase_GIF")
      << QStringLiteral("uppercase_GIF") << QStringLiteral("@gif_upper") << 160 << 120 << 0.7 << 1.3
      << QStringLiteral("大写 .GIF 仍走 GIF 路径");
  QTest::newRow("transparent")
      << QStringLiteral("transparent") << QStringLiteral("@gif_trans") << 64 << 64 << 0.7 << 1.3
      << QStringLiteral("透明 GIF 应压平为 yuv420p 并成功");
  QTest::newRow("single_frame")
      << QStringLiteral("single_frame") << QStringLiteral("@gif_single") << 32 << 32 << 0.03 << 0.3
      << QStringLiteral("单帧 GIF 也应产出合法视频");
}

void TestRound2Features::gifEdgeInputs() {
  QFETCH(QString, id);
  QFETCH(QString, input);
  QFETCH(int, expectedW);
  QFETCH(int, expectedH);
  QFETCH(double, minDuration);
  QFETCH(double, maxDuration);
  QFETCH(QString, note);

  QString resolved = input;
  if (input == QStringLiteral("@gif_odd")) resolved = m_gifOdd;
  else if (input == QStringLiteral("@gif_upper")) resolved = m_gifUpper;
  else if (input == QStringLiteral("@gif_trans")) resolved = m_gifTrans;
  else if (input == QStringLiteral("@gif_single")) resolved = m_gifSingle;

  const QString out = outPath(QStringLiteral("gif_edge_%1.mp4").arg(id));
  const QVariantMap opts = gifOpts(resolved, out, QStringLiteral("mp4"),
                                   QStringLiteral("libx264"), 1);
  const QStringList args = argsFor(opts);
  QVERIFY2(!args.isEmpty(), "GIF 参数为空");
  QCOMPARE(argValue(args, QStringLiteral("-pix_fmt")), QStringLiteral("yuv420p"));

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("%1（%2）编码成功").arg(id, note),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1189-1222"),
                                          QStringLiteral("P2"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, qPrintable(QStringLiteral("ffprobe 失败: %1").arg(out)));
  QCOMPARE(info.vcodec(), QStringLiteral("h264"));
  QCOMPARE(info.pixFmt(), QStringLiteral("yuv420p"));
  QCOMPARE(info.width() % 2, 0);
  QCOMPARE(info.height() % 2, 0);
  QVERIFY2(info.width() == expectedW && info.height() == expectedH,
           qPrintable(QStringLiteral("%1：输出尺寸 %2x%3，期望 %4x%5\n命令: %6\n"
                                     "源码: FFmpegService.cpp:1189-1206\n级别: P2")
                          .arg(id)
                          .arg(info.width())
                          .arg(info.height())
                          .arg(expectedW)
                          .arg(expectedH)
                          .arg(run.command)));
  QVERIFY2(info.duration() >= minDuration && info.duration() <= maxDuration,
           qPrintable(QStringLiteral("%1：时长 %2 s 不在 [%3, %4]\n命令: %5\n级别: P2")
                          .arg(id)
                          .arg(info.duration(), 0, 'f', 3)
                          .arg(minDuration)
                          .arg(maxDuration)
                          .arg(run.command)));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("%1 输出无法完整解码: %2\n级别: P2").arg(id, decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|gif_edge|%1|size=%2x%3|dur=%4|ok")
                           .arg(id)
                           .arg(info.width())
                           .arg(info.height())
                           .arg(info.duration(), 0, 'f', 3);
}

void TestRound2Features::gifOneByOneInput() {
  const QString out = outPath(QStringLiteral("gif_edge_1x1.mp4"));
  const QVariantMap opts = gifOpts(m_gifOne, out, QStringLiteral("mp4"),
                                   QStringLiteral("libx264"), 1);
  const QStringList args = argsFor(opts);
  QVERIFY2(!args.isEmpty(), "1x1 GIF 参数为空");
  QCOMPARE(argValue(args, QStringLiteral("-pix_fmt")), QStringLiteral("yuv420p"));

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(
                       run,
                       QStringLiteral("1x1 GIF 应被自动对齐到可编码的最小偶数尺寸并产出合法视频"),
                       QStringLiteral("1x1 GIF 编码失败（-vf 的 scale=trunc(iw/2)*2 得到 0x0，"
                                      "libx264 拒绝奇数 1x1 帧），属功能缺陷"),
                       QStringLiteral("FFmpegService.cpp:1189-1206"),
                       QStringLiteral("P3"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, "1x1 GIF 输出 ffprobe 失败");
  QCOMPARE(info.width() % 2, 0);
  QCOMPARE(info.height() % 2, 0);
  QVERIFY2(info.width() >= 2 && info.height() >= 2,
           qPrintable(QStringLiteral("1x1 GIF 输出尺寸 %1x%2，最小偶数尺寸应为 2x2")
                          .arg(info.width())
                          .arg(info.height())));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("1x1 GIF 输出无法解码: %1").arg(decodeErr)));
}

void TestRound2Features::gifContainersAndAudioModes_data() {
  QTest::addColumn<QString>("id");
  QTest::addColumn<QString>("container");
  QTest::addColumn<QString>("videoCodec");
  QTest::addColumn<QString>("audioCodec");
  QTest::addColumn<QString>("expectedVcodec");
  QTest::addColumn<QString>("expectedFormatPart");
  QTest::addColumn<QString>("note");

  QTest::newRow("mp4_libx264")
      << QStringLiteral("mp4_libx264") << QStringLiteral("mp4") << QStringLiteral("libx264")
      << QStringLiteral("none") << QStringLiteral("h264") << QStringLiteral("mp4")
      << QStringLiteral("GIF→MP4/H.264");
  QTest::newRow("webm_libvpx_vp9")
      << QStringLiteral("webm_libvpx_vp9") << QStringLiteral("webm")
      << QStringLiteral("libvpx-vp9") << QStringLiteral("none") << QStringLiteral("vp9")
      << QStringLiteral("webm") << QStringLiteral("GIF→WebM/VP9");
  QTest::newRow("mkv_libx264")
      << QStringLiteral("mkv_libx264") << QStringLiteral("mkv") << QStringLiteral("libx264")
      << QStringLiteral("none") << QStringLiteral("h264") << QStringLiteral("matroska")
      << QStringLiteral("GIF→MKV/H.264");
  QTest::newRow("mp4_aac_requested_without_audio_input")
      << QStringLiteral("mp4_aac_requested_without_audio_input") << QStringLiteral("mp4")
      << QStringLiteral("libx264") << QStringLiteral("aac") << QStringLiteral("h264")
      << QStringLiteral("mp4")
      << QStringLiteral("无音频输入时 audioCodec=aac 仍应产出合法视频（不含音轨）");
}

void TestRound2Features::gifContainersAndAudioModes() {
  QFETCH(QString, id);
  QFETCH(QString, container);
  QFETCH(QString, videoCodec);
  QFETCH(QString, audioCodec);
  QFETCH(QString, expectedVcodec);
  QFETCH(QString, expectedFormatPart);
  QFETCH(QString, note);

  const QString out = outPath(QStringLiteral("gif_%1.%2").arg(id, container));
  const QVariantMap opts = gifOpts(m_gifAnim, out, container, videoCodec, 1, audioCodec);
  const QStringList args = argsFor(opts);
  QVERIFY2(!args.isEmpty(), "GIF 参数为空");
  QCOMPARE(argValue(args, QStringLiteral("-pix_fmt")), QStringLiteral("yuv420p"));

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("%1：%2 编码成功").arg(id, note),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1088-1097,"
                                                         "1213-1222"),
                                          QStringLiteral("P1"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, qPrintable(QStringLiteral("ffprobe 失败: %1").arg(out)));
  QCOMPARE(info.vcodec(), expectedVcodec);
  QCOMPARE(info.pixFmt(), QStringLiteral("yuv420p"));
  QVERIFY2(info.formatName().contains(expectedFormatPart),
           qPrintable(QStringLiteral("%1：容器格式为 '%2'，期望包含 '%3'")
                          .arg(id, info.formatName(), expectedFormatPart)));
  QVERIFY2(info.audio.isEmpty(),
           qPrintable(QStringLiteral("%1：GIF 无音频输入，输出不应包含音轨（%2）\n"
                                     "实际音频流: %3")
                          .arg(id, note, info.acodec())));
  QVERIFY2(std::abs(info.duration() - 1.0) <= 0.3,
           qPrintable(QStringLiteral("%1：时长 %2 s，期望≈1 s").arg(id).arg(info.duration(), 0, 'f', 3)));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("%1 输出无法完整解码: %2\n命令: %3")
                          .arg(id, decodeErr, run.command)));
  qInfo().noquote() << QStringLiteral("R2|gif_container|%1|v=%2|fmt=%3|dur=%4|ok")
                           .arg(id, info.vcodec(), info.formatName())
                           .arg(info.duration(), 0, 'f', 3);
}

void TestRound2Features::gifArgConstructionAndLoopClamp_data() {
  QTest::addColumn<int>("loopCount");
  QTest::addColumn<QString>("expectedStreamLoop");
  QTest::addColumn<bool>("runIt");
  QTest::addColumn<double>("expectedDuration");

  QTest::newRow("legal_1") << 1 << QString() << false << 0.0;
  QTest::newRow("legal_3") << 3 << QStringLiteral("2") << false << 0.0;
  QTest::newRow("illegal_0_clamped_to_1") << 0 << QString() << true << 1.0;
  QTest::newRow("illegal_negative_clamped_to_1") << -5 << QString() << true << 1.0;
  QTest::newRow("illegal_101_clamped_to_100") << 101 << QStringLiteral("99") << true << 100.0;
  QTest::newRow("illegal_200_clamped_to_100") << 200 << QStringLiteral("99") << false << 0.0;
}

void TestRound2Features::gifArgConstructionAndLoopClamp() {
  QFETCH(int, loopCount);
  QFETCH(QString, expectedStreamLoop);
  QFETCH(bool, runIt);
  QFETCH(double, expectedDuration);

  const QString out = outPath(QStringLiteral("gif_clamp_%1.mp4").arg(loopCount));
  QVariantMap opts = gifOpts(m_gifAnim, out, QStringLiteral("mp4"),
                             QStringLiteral("libx264"), loopCount);
  opts[QStringLiteral("crf")] = 30;  // keep the 100 s clamp outputs small
  const QStringList args = argsFor(opts);
  QVERIFY2(!args.isEmpty(),
           qPrintable(QStringLiteral("非法 loopCount=%1 导致参数为空（崩溃/提前返回）\n"
                                     "源码: FFmpegService.cpp:1091\n级别: P2")
                          .arg(loopCount)));
  QVERIFY2(args.last() == out, "输出路径必须是最后一个参数");

  if (expectedStreamLoop.isEmpty()) {
    QVERIFY2(!args.contains(QStringLiteral("-stream_loop")),
             qPrintable(describeArgs(args,
                                     QStringLiteral("loopCount=%1 钳位为 1 后不应循环输入").arg(loopCount),
                                     QStringLiteral("仍输出 -stream_loop=%1")
                                         .arg(argValue(args, QStringLiteral("-stream_loop"))),
                                     QStringLiteral("FFmpegService.cpp:1091-1096"),
                                     QStringLiteral("P2"))));
  } else {
    QVERIFY2(hasArg(args, QStringLiteral("-stream_loop"), expectedStreamLoop),
             qPrintable(describeArgs(args,
                                     QStringLiteral("loopCount=%1 应钳位为 100 → -stream_loop 99")
                                         .arg(loopCount),
                                     QStringLiteral("-stream_loop=%1")
                                         .arg(argValue(args, QStringLiteral("-stream_loop"))),
                                     QStringLiteral("FFmpegService.cpp:1091-1096"),
                                     QStringLiteral("P2"))));
    QVERIFY2(args.indexOf(QStringLiteral("-stream_loop")) < args.indexOf(QStringLiteral("-i")),
             qPrintable(describeArgs(args, QStringLiteral("-stream_loop 必须在 -i 前"),
                                     QStringLiteral("顺序错误"),
                                     QStringLiteral("FFmpegService.cpp:1093-1097"),
                                     QStringLiteral("P2"))));
  }

  if (!runIt) return;

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("loopCount=%1 钳位后应能正常编码").arg(loopCount),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1091-1097"),
                                          QStringLiteral("P2"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, "钳位输出 ffprobe 失败");
  QVERIFY2(std::abs(info.duration() - expectedDuration) <= (expectedDuration > 10.0 ? 0.5 : 0.2),
           qPrintable(QStringLiteral("loopCount=%1：输出时长 %2 s，期望≈%3 s\n命令: %4\n"
                                     "源码: FFmpegService.cpp:1091-1097\n级别: P2")
                          .arg(loopCount)
                          .arg(info.duration(), 0, 'f', 3)
                          .arg(expectedDuration, 0, 'f', 1)
                          .arg(run.command)));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("loopCount=%1 钳位输出无法解码: %2").arg(loopCount).arg(decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|gif_clamp|loop=%1|dur=%2|expected=%3|ok")
                           .arg(loopCount)
                           .arg(info.duration(), 0, 'f', 3)
                           .arg(expectedDuration, 0, 'f', 1);
}

// ---------------------------------------------------------------------------
// B. Reverse + trim
// ---------------------------------------------------------------------------

void TestRound2Features::reverseTrimVideo_data() {
  QTest::addColumn<QString>("id");
  QTest::addColumn<double>("start");
  QTest::addColumn<double>("end");
  QTest::addColumn<double>("expectedDuration");
  QTest::addColumn<bool>("expectDark");
  QTest::addColumn<QString>("note");

  // Source: [0,2) black, [2,4) white.
  QTest::newRow("trim_0.5_1.5") << QStringLiteral("trim_0.5_1.5") << 0.5 << 1.5 << 1.0 << true
                                << QStringLiteral("裁剪 0.5–1.5 s 全黑，反向首帧应黑（修复前是文件尾白）");
  QTest::newRow("trim_0_1") << QStringLiteral("trim_0_1") << 0.0 << 1.0 << 1.0 << true
                            << QStringLiteral("裁剪 0–1 s 全黑");
  QTest::newRow("trim_2_4") << QStringLiteral("trim_2_4") << 2.0 << 4.0 << 2.0 << false
                            << QStringLiteral("裁剪 2–4 s 全白");
  QTest::newRow("no_trim") << QStringLiteral("no_trim") << 0.0 << 0.0 << 4.0 << false
                           << QStringLiteral("无裁剪反转全片，首帧=原片末帧（白）");
  QTest::newRow("start_gt_end") << QStringLiteral("start_gt_end") << 3.0 << 1.0 << 1.0 << false
                                << QStringLiteral("start>end 不产生 -t，从 3 s 到文件尾反向（白）");
}

void TestRound2Features::reverseTrimVideo() {
  QFETCH(QString, id);
  QFETCH(double, start);
  QFETCH(double, end);
  QFETCH(double, expectedDuration);
  QFETCH(bool, expectDark);
  QFETCH(QString, note);

  const QString out = outPath(QStringLiteral("reverse_video_%1.mp4").arg(id));
  QVariantMap opts = transcodeOpts(m_tones, out);
  opts[QStringLiteral("reverseVideo")] = true;
  opts[QStringLiteral("startTime")] = start;
  opts[QStringLiteral("endTime")] = end;
  const QStringList args = argsFor(opts);
  const QString vf = argValue(args, QStringLiteral("-vf"));
  const bool hasTrim = (end > start && end > 0.0);

  QVERIFY2(vf.contains(QStringLiteral("reverse")),
           qPrintable(describeArgs(args, QStringLiteral("reverseVideo 必须输出 reverse 滤镜"),
                                   QStringLiteral("-vf 缺少 reverse"),
                                   QStringLiteral("FFmpegService.cpp:905-912"),
                                   QStringLiteral("P1"))));
  if (hasTrim) {
    QVERIFY2(vf.contains(QStringLiteral("trim=duration=")) &&
                 vf.contains(QStringLiteral("setpts=PTS-STARTPTS")),
             qPrintable(describeArgs(args,
                                     QStringLiteral("反向+裁剪必须在 reverse 前 trim+setpts"),
                                     QStringLiteral("-vf 缺少 trim/setpts"),
                                     QStringLiteral("FFmpegService.cpp:905-912"),
                                     QStringLiteral("P1"))));
    const int iTrim = vf.indexOf(QStringLiteral("trim=duration="));
    const int iSetpts = vf.indexOf(QStringLiteral("setpts=PTS-STARTPTS"));
    const int iReverse = vf.indexOf(QStringLiteral("reverse"));
    QVERIFY2(iTrim >= 0 && iSetpts > iTrim && iReverse > iSetpts,
             qPrintable(describeArgs(args,
                                     QStringLiteral("滤镜顺序必须为 trim → setpts → reverse"),
                                     QStringLiteral("-vf 顺序为: %1").arg(vf),
                                     QStringLiteral("FFmpegService.cpp:905-912"),
                                     QStringLiteral("P1"))));
    QVERIFY2(hasArg(args, QStringLiteral("-t"), QString::number(end - start, 'f', 3)),
             qPrintable(describeArgs(args, QStringLiteral("-t 应为裁剪时长"),
                                     QStringLiteral("-t=%1").arg(argValue(args, QStringLiteral("-t"))),
                                     QStringLiteral("FFmpegService.cpp:1098-1103"),
                                     QStringLiteral("P1"))));
  } else {
    QVERIFY2(!vf.contains(QStringLiteral("trim=duration=")),
             qPrintable(describeArgs(args, QStringLiteral("无有效裁剪时不应插入 trim"),
                                     QStringLiteral("-vf 含 trim"),
                                     QStringLiteral("FFmpegService.cpp:908"),
                                     QStringLiteral("P2"))));
  }

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("reverse+trim 编码成功（%1）").arg(note),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:905-912"),
                                          QStringLiteral("P1"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, qPrintable(QStringLiteral("ffprobe 失败: %1").arg(out)));
  QVERIFY2(std::abs(info.duration() - expectedDuration) <= 0.2,
           qPrintable(QStringLiteral("%1：时长 %2 s，期望≈%3 s\n命令: %4\n"
                                     "源码: FFmpegService.cpp:905-912,1098-1103\n级别: P1")
                          .arg(id)
                          .arg(info.duration(), 0, 'f', 3)
                          .arg(expectedDuration, 0, 'f', 1)
                          .arg(run.command)));
  const double luma = meanLumaOfFirstFrame(out);
  QVERIFY2(luma >= 0.0,
           qPrintable(QStringLiteral("%1：首帧解码失败\n命令: %2").arg(id, run.command)));
  if (expectDark) {
    QVERIFY2(luma < 60.0,
             qPrintable(QStringLiteral("%1：反向+裁剪首帧 luma=%2（期望 ≈0–16 黑；≈235 表示取到了文件尾）\n"
                                       "命令: %3\n源码: FFmpegService.cpp:905-912\n级别: P1")
                            .arg(id)
                            .arg(luma, 0, 'f', 1)
                            .arg(run.command)));
  } else {
    QVERIFY2(luma > 180.0,
             qPrintable(QStringLiteral("%1：反向首帧 luma=%2（期望 ≈235 白）\n命令: %3\n"
                                       "源码: FFmpegService.cpp:905-912\n级别: P1")
                            .arg(id)
                            .arg(luma, 0, 'f', 1)
                            .arg(run.command)));
  }
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("%1 输出无法完整解码: %2\n级别: P1").arg(id, decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|reverse_video|%1|dur=%2|first_luma=%3|ok")
                           .arg(id)
                           .arg(info.duration(), 0, 'f', 3)
                           .arg(luma, 0, 'f', 1);
}

void TestRound2Features::reverseTrimAudio_data() {
  QTest::addColumn<QString>("id");
  QTest::addColumn<double>("start");
  QTest::addColumn<double>("end");
  QTest::addColumn<double>("expectedDuration");
  QTest::addColumn<double>("minZcr");
  QTest::addColumn<double>("maxZcr");
  QTest::addColumn<QString>("note");

  // Source: [0,2) 440 Hz, [2,4) 880 Hz.  ZCR @8 kHz: 440 Hz ≈ 0.11, 880 Hz ≈ 0.22.
  QTest::newRow("trim_0.5_1.5") << QStringLiteral("trim_0.5_1.5") << 0.5 << 1.5 << 1.0 << 0.08
                                << 0.15 << QStringLiteral("裁剪 0.5–1.5 s 应反向 440 Hz");
  QTest::newRow("trim_0_1") << QStringLiteral("trim_0_1") << 0.0 << 1.0 << 1.0 << 0.08 << 0.15
                            << QStringLiteral("裁剪 0–1 s 应反向 440 Hz");
  QTest::newRow("trim_2_4") << QStringLiteral("trim_2_4") << 2.0 << 4.0 << 2.0 << 0.18 << 0.26
                            << QStringLiteral("裁剪 2–4 s 应反向 880 Hz");
  QTest::newRow("no_trim") << QStringLiteral("no_trim") << 0.0 << 0.0 << 4.0 << 0.18 << 0.26
                           << QStringLiteral("无裁剪反转全片，首秒=880 Hz");
  QTest::newRow("start_gt_end") << QStringLiteral("start_gt_end") << 3.0 << 1.0 << 1.0 << 0.18
                                << 0.26 << QStringLiteral("start>end 从 3 s 到文件尾反向，880 Hz");
}

void TestRound2Features::reverseTrimAudio() {
  QFETCH(QString, id);
  QFETCH(double, start);
  QFETCH(double, end);
  QFETCH(double, expectedDuration);
  QFETCH(double, minZcr);
  QFETCH(double, maxZcr);
  QFETCH(QString, note);

  const QString out = outPath(QStringLiteral("reverse_audio_%1.m4a").arg(id));
  QVariantMap opts;
  opts[QStringLiteral("inputPath")] = m_tones;
  opts[QStringLiteral("outputPath")] = out;
  opts[QStringLiteral("container")] = QStringLiteral("m4a");
  opts[QStringLiteral("videoCodec")] = QStringLiteral("none");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("aac");
  opts[QStringLiteral("reverseAudio")] = true;
  opts[QStringLiteral("startTime")] = start;
  opts[QStringLiteral("endTime")] = end;
  const QStringList args = argsFor(opts);
  const QString af = argValue(args, QStringLiteral("-af"));
  const bool hasTrim = (end > start && end > 0.0);

  QVERIFY2(af.contains(QStringLiteral("areverse")),
           qPrintable(describeArgs(args, QStringLiteral("reverseAudio 必须输出 areverse 滤镜"),
                                   QStringLiteral("-af 缺少 areverse"),
                                   QStringLiteral("FFmpegService.cpp:1017-1024"),
                                   QStringLiteral("P1"))));
  if (hasTrim) {
    QVERIFY2(af.contains(QStringLiteral("atrim=duration=")) &&
                 af.contains(QStringLiteral("asetpts=PTS-STARTPTS")),
             qPrintable(describeArgs(args,
                                     QStringLiteral("反向音频+裁剪必须在 areverse 前 atrim+asetpts"),
                                     QStringLiteral("-af 缺少 atrim/asetpts"),
                                     QStringLiteral("FFmpegService.cpp:1017-1024"),
                                     QStringLiteral("P1"))));
    const int iTrim = af.indexOf(QStringLiteral("atrim=duration="));
    const int iSetpts = af.indexOf(QStringLiteral("asetpts=PTS-STARTPTS"));
    const int iReverse = af.indexOf(QStringLiteral("areverse"));
    QVERIFY2(iTrim >= 0 && iSetpts > iTrim && iReverse > iSetpts,
             qPrintable(describeArgs(args,
                                     QStringLiteral("滤镜顺序必须为 atrim → asetpts → areverse"),
                                     QStringLiteral("-af 顺序为: %1").arg(af),
                                     QStringLiteral("FFmpegService.cpp:1017-1024"),
                                     QStringLiteral("P1"))));
  } else {
    QVERIFY2(!af.contains(QStringLiteral("atrim=duration=")),
             qPrintable(describeArgs(args, QStringLiteral("无有效裁剪时不应插入 atrim"),
                                     QStringLiteral("-af 含 atrim"),
                                     QStringLiteral("FFmpegService.cpp:1020"),
                                     QStringLiteral("P2"))));
  }

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("reverse+trim 音频编码成功（%1）").arg(note),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1017-1024"),
                                          QStringLiteral("P1"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, qPrintable(QStringLiteral("ffprobe 失败: %1").arg(out)));
  QVERIFY2(std::abs(info.duration() - expectedDuration) <= 0.25,
           qPrintable(QStringLiteral("%1：时长 %2 s，期望≈%3 s\n命令: %4\n"
                                     "源码: FFmpegService.cpp:1017-1024\n级别: P1")
                          .arg(id)
                          .arg(info.duration(), 0, 'f', 3)
                          .arg(expectedDuration, 0, 'f', 1)
                          .arg(run.command)));
  const double zcr = zeroCrossingRate(out);
  QVERIFY2(zcr >= 0.0, qPrintable(QStringLiteral("%1：音频解码失败\n命令: %2").arg(id, run.command)));
  QVERIFY2(zcr >= minZcr && zcr <= maxZcr,
           qPrintable(QStringLiteral("%1：首秒过零率=%2，期望 [%3, %4]（440 Hz≈0.11，880 Hz≈0.22）\n"
                                     "命令: %5\n源码: FFmpegService.cpp:1017-1024\n级别: P1")
                          .arg(id)
                          .arg(zcr, 0, 'f', 3)
                          .arg(minZcr)
                          .arg(maxZcr)
                          .arg(run.command)));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("%1 输出无法完整解码: %2\n级别: P1").arg(id, decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|reverse_audio|%1|dur=%2|zcr=%3|ok")
                           .arg(id)
                           .arg(info.duration(), 0, 'f', 3)
                           .arg(zcr, 0, 'f', 3);
}

void TestRound2Features::reverseTrimVaapiScaleFps() {
  if (!m_vaapi) QSKIP("本机无可用 h264_vaapi，跳过 VA-API 反向+裁剪组合用例");

  const QString out = outPath(QStringLiteral("reverse_vaapi_scale_fps.mp4"));
  QVariantMap opts = transcodeOpts(m_tones, out);
  opts[QStringLiteral("useHwAccel")] = true;
  opts[QStringLiteral("reverseVideo")] = true;
  opts[QStringLiteral("reverseAudio")] = true;
  opts[QStringLiteral("startTime")] = 0.5;
  opts[QStringLiteral("endTime")] = 1.5;
  opts[QStringLiteral("width")] = 160;
  opts[QStringLiteral("height")] = 128;  // >=128 in both axes: stay on the VA-API path
  opts[QStringLiteral("fps")] = 24;
  opts[QStringLiteral("audioCodec")] = QStringLiteral("aac");
  const QStringList args = argsFor(opts);
  const QString vf = argValue(args, QStringLiteral("-vf"));
  const QString af = argValue(args, QStringLiteral("-af"));

  QVERIFY2(hasArg(args, QStringLiteral("-c:v"), QStringLiteral("h264_vaapi")),
           qPrintable(describeArgs(args, QStringLiteral("useHwAccel + VA-API 应解析为 h264_vaapi"),
                                   QStringLiteral("-c:v=%1").arg(argValue(args, QStringLiteral("-c:v"))),
                                   QStringLiteral("FFmpegService.cpp:1040-1067"),
                                   QStringLiteral("P1"))));
  QVERIFY2(args.indexOf(QStringLiteral("-vaapi_device")) >= 0 &&
               args.indexOf(QStringLiteral("-vaapi_device")) < args.indexOf(QStringLiteral("-i")),
           qPrintable(describeArgs(args, QStringLiteral("-vaapi_device 必须在 -i 前"),
                                   QStringLiteral("-vaapi_device 缺失或位置错误"),
                                   QStringLiteral("FFmpegService.cpp:1075-1081"),
                                   QStringLiteral("P1"))));
  QVERIFY2(vf.contains(QStringLiteral("scale=160:128")),
           qPrintable(describeArgs(args, QStringLiteral("显式 scale 160x128 应在 -vf 中"),
                                   QStringLiteral("-vf=%1").arg(vf),
                                   QStringLiteral("FFmpegService.cpp:859-867"),
                                   QStringLiteral("P1"))));
  QVERIFY2(vf.contains(QStringLiteral("trim=duration=1.000")) &&
               vf.contains(QStringLiteral("setpts=PTS-STARTPTS")) &&
               vf.contains(QStringLiteral("reverse")) &&
               vf.contains(QStringLiteral("format=nv12")) &&
               vf.contains(QStringLiteral("hwupload")),
           qPrintable(describeArgs(args, QStringLiteral("reverse+trim+VAAPI 滤镜链完整"),
                                   QStringLiteral("-vf=%1").arg(vf),
                                   QStringLiteral("FFmpegService.cpp:905-912,867-869"),
                                   QStringLiteral("P1"))));
  const int iTrim = vf.indexOf(QStringLiteral("trim=duration="));
  const int iReverse = vf.indexOf(QStringLiteral("reverse"));
  const int iUpload = vf.indexOf(QStringLiteral("hwupload"));
  QVERIFY2(iTrim >= 0 && iReverse > iTrim && iUpload > iReverse,
           qPrintable(describeArgs(args,
                                   QStringLiteral("VA-API 上传必须发生在 CPU reverse 之后"),
                                   QStringLiteral("-vf=%1").arg(vf),
                                   QStringLiteral("FFmpegService.cpp:867-869,905-912"),
                                   QStringLiteral("P1"))));
  QVERIFY2(af.contains(QStringLiteral("atrim=duration=1.000")) &&
               af.contains(QStringLiteral("areverse")),
           qPrintable(describeArgs(args, QStringLiteral("音频 atrim+areverse 链完整"),
                                   QStringLiteral("-af=%1").arg(af),
                                   QStringLiteral("FFmpegService.cpp:1017-1024"),
                                   QStringLiteral("P1"))));
  QVERIFY2(hasArg(args, QStringLiteral("-r"), QStringLiteral("24")),
           qPrintable(describeArgs(args, QStringLiteral("-r 24 应输出"),
                                   QStringLiteral("-r=%1").arg(argValue(args, QStringLiteral("-r"))),
                                   QStringLiteral("FFmpegService.cpp:1208-1211"),
                                   QStringLiteral("P1"))));

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("reverse+trim+VAAPI+scale+fps 编码成功"),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:905-912,1017-1024"),
                                          QStringLiteral("P1"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, "组合输出 ffprobe 失败");
  QCOMPARE(info.vcodec(), QStringLiteral("h264"));
  QCOMPARE(info.pixFmt(), QStringLiteral("yuv420p"));
  QCOMPARE(info.width(), 160);
  QCOMPARE(info.height(), 128);
  QVERIFY2(std::abs(info.duration() - 1.0) <= 0.15,
           qPrintable(QStringLiteral("组合输出时长 %1 s，期望≈1 s").arg(info.duration(), 0, 'f', 3)));
  QVERIFY2(std::abs(info.fps() - 24.0) <= 0.5,
           qPrintable(QStringLiteral("组合输出帧率 %1，期望 24").arg(info.fps(), 0, 'f', 2)));
  const double luma = meanLumaOfFirstFrame(out);
  QVERIFY2(luma >= 0.0 && luma < 60.0,
           qPrintable(QStringLiteral("VA-API 反向+裁剪首帧 luma=%1（期望黑 ~0–16）\n命令: %2\n"
                                     "源码: FFmpegService.cpp:905-912\n级别: P1")
                          .arg(luma, 0, 'f', 1)
                          .arg(run.command)));
  const double zcr = zeroCrossingRate(out);
  QVERIFY2(zcr >= 0.08 && zcr <= 0.15,
           qPrintable(QStringLiteral("VA-API 反向+裁剪首秒过零率=%1（期望 440 Hz ≈0.11）")
                          .arg(zcr, 0, 'f', 3)));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("组合输出无法完整解码: %1").arg(decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|reverse_vaapi|dur=%1|fps=%2|luma=%3|zcr=%4|ok")
                           .arg(info.duration(), 0, 'f', 3)
                           .arg(info.fps(), 0, 'f', 2)
                           .arg(luma, 0, 'f', 1)
                           .arg(zcr, 0, 'f', 3);
}

void TestRound2Features::reversePreviewFirstFrameMatchesTrimRange() {
  // Controls: preview (no reverse) at 0.5 s for 1 s must show the black [0.5,1.5] range.
  // Contract: preview with reverseVideo must show the *reversed* [0.5,1.5] range, i.e.
  // its first frame is the last frame of the trimmed range (still black here).
  auto renderPreview = [&](bool reverse, QString *pathOut, QString *errorOut, QString *messageOut) -> bool {
    QSignalSpy spy(m_service.get(), &FFmpegService::previewReady);
    QVariantMap opts;
    opts[QStringLiteral("inputPath")] = m_tones;
    opts[QStringLiteral("hasVideo")] = true;
    opts[QStringLiteral("hasAudio")] = false;
    opts[QStringLiteral("audioOnlyPreview")] = false;
    opts[QStringLiteral("previewStartSec")] = 0.5;
    opts[QStringLiteral("previewDurationSec")] = 1.0;
    opts[QStringLiteral("reverseVideo")] = reverse;
    m_service->renderPreviewClip(opts);
    if (spy.isEmpty() && !spy.wait(120000)) {
      *errorOut = QStringLiteral("等待 previewReady 超时（120 s）");
      return false;
    }
    const QList<QVariant> signal = spy.takeFirst();
    *pathOut = signal.at(0).toString();
    const bool ok = signal.at(1).toBool();
    *messageOut = signal.at(2).toString();
    *errorOut = messageOut->isEmpty() ? QStringLiteral("previewReady 无错误信息") : *messageOut;
    return ok;
  };

  QString controlPath;
  QString error;
  QString message;
  QVERIFY2(renderPreview(false, &controlPath, &error, &message),
           qPrintable(QStringLiteral("非反向预览渲染失败: %1").arg(error)));
  QVERIFY2(QFileInfo::exists(controlPath), qPrintable(QStringLiteral("预览文件不存在: %1").arg(controlPath)));
  const double controlLuma = meanLumaOfFirstFrame(controlPath);
  QVERIFY2(controlLuma >= 0.0 && controlLuma < 60.0,
           qPrintable(QStringLiteral("对照组：非反向预览 start=0.5 s 的首帧 luma=%1，"
                                     "期望黑（0–16）。若失败说明 -ss 定位也不对。")
                          .arg(controlLuma, 0, 'f', 1)));
  const ProbeInfo controlInfo = probeFile(controlPath);
  QVERIFY2(controlInfo.parsed && std::abs(controlInfo.duration() - 1.0) <= 0.2,
           qPrintable(QStringLiteral("对照组：预览时长 %1 s，期望≈1 s")
                          .arg(controlInfo.duration(), 0, 'f', 3)));

  // The reverse preview: renders `-ss 0.5 -i tones.mp4 -t 1.0 ... -vf reverse`.
  // FFmpeg's reverse filter buffers the whole [0.5, EOF) input before emitting,
  // so the *first* emitted frames come from the file tail [3,4) = white, not
  // from the selected [0.5,1.5] range. buildVideoFilters(forPreview=true) skips
  // the trim fix that the export path uses.
  QString reversePath;
  QVERIFY2(renderPreview(true, &reversePath, &error, &message),
           qPrintable(QStringLiteral("反向预览渲染失败: %1").arg(error)));
  QVERIFY2(QFileInfo::exists(reversePath),
           qPrintable(QStringLiteral("反向预览文件不存在: %1").arg(reversePath)));
  const ProbeInfo reverseInfo = probeFile(reversePath);
  QVERIFY2(reverseInfo.parsed, "反向预览 ffprobe 失败");
  QVERIFY2(std::abs(reverseInfo.duration() - 1.0) <= 0.2,
           qPrintable(QStringLiteral("反向预览时长 %1 s，期望≈1 s")
                          .arg(reverseInfo.duration(), 0, 'f', 3)));
  const double reverseLuma = meanLumaOfFirstFrame(reversePath);

  qInfo().noquote() << QStringLiteral(
                           "R2|reverse_preview|start=0.5|dur=1.0|control_luma=%1|reverse_luma=%2")
                           .arg(controlLuma, 0, 'f', 1)
                           .arg(reverseLuma, 0, 'f', 1);

  // DEFECT R2-REVPREVIEW-01 (P2): the first frame must belong to [0.5,1.5] (black,
  // luma ~0–16). Receiving ~235 proves the preview shows the file tail [3,4)
  // instead. The assertion is deliberately NOT relaxed: the preview must match
  // the exported reverse+trim result.
  QVERIFY2(reverseLuma >= 0.0 && reverseLuma < 60.0,
           qPrintable(QStringLiteral(
                          "DEFECT R2-REVPREVIEW-01（P2，静默错误内容）\n"
                          "场景: renderPreviewClip(previewStartSec=0.5, previewDurationSec=1.0, "
                          "reverseVideo=true)\n"
                          "期望: 首帧来自反向后的 [0.5,1.5] 区间 → 双色素材该区间全黑，luma≈0–16\n"
                          "实际: 首帧 luma=%1（≈235 白）→ 预览取到文件尾部 [3,4)，与导出的"
                          "反向+裁剪结果不一致\n"
                          "说明: 导出路径 buildVideoFilters(forPreview=false) 已在 reverse 前插入 "
                          "trim+setpts；预览路径 forPreview=true 跳过该 trim，而 -t 是输出选项，"
                          "reverse 先缓冲 [0.5,EOF) 再从尾部输出\n"
                          "命令: ffmpeg -y -hide_banner -loglevel error -ss 0.500 -i %2 -t 1.00 "
                          "-c:v libx264 -preset ultrafast -crf 26 -pix_fmt yuv420p -vf "
                          "\"scale='min(640,trunc(iw/2)*2)':-2:flags=bilinear,reverse\" "
                          "-an -movflags +faststart <preview.mp4>\n"
                          "源码: FFmpegService.cpp:1541-1601（-ss 1556-1561、-t 1561、"
                          "buildVideoFilters(opts,true) 1574）；trim 仅 forPreview=false 时插入的 "
                          "FFmpegService.cpp:908/1020\n"
                          "级别: P2（仅预览内容错误，导出内容正确；但预览不可信会让用户误判导出结果）")
                          .arg(reverseLuma, 0, 'f', 1)
                          .arg(m_tones)));
}

// ---------------------------------------------------------------------------
// C. VA-API minimum dimensions
// ---------------------------------------------------------------------------

void TestRound2Features::vaapiSmallCropFallsBackToSoftware() {
  if (!m_vaapi) QSKIP("本机无可用 h264_vaapi，跳过 VA-API 小尺寸回退用例");

  const QString input = fixture(QStringLiteral("sample_h264_noaudio.mp4"));
  const QString out = outPath(QStringLiteral("vaapi_crop101_fallback.mp4"));
  QVariantMap opts = transcodeOpts(input, out);
  opts[QStringLiteral("useHwAccel")] = true;  // libx264 would resolve to h264_vaapi
  opts[QStringLiteral("cropW")] = 101;
  opts[QStringLiteral("cropH")] = 101;
  opts[QStringLiteral("cropX")] = 0;
  opts[QStringLiteral("cropY")] = 0;
  const QStringList args = argsFor(opts);
  const QString vf = argValue(args, QStringLiteral("-vf"));

  QVERIFY2(!args.contains(QStringLiteral("-vaapi_device")),
           qPrintable(describeArgs(args,
                                   QStringLiteral("VA-API 最小尺寸 128：crop 101x101 必须回退软编，"
                                                  "不得输出 -vaapi_device"),
                                   QStringLiteral("仍包含 -vaapi_device"),
                                   QStringLiteral("FFmpegService.cpp:1043-1067"),
                                   QStringLiteral("P2"))));
  for (const QString &arg : args) {
    QVERIFY2(!arg.endsWith(QStringLiteral("_vaapi")),
             qPrintable(describeArgs(args,
                                     QStringLiteral("回退后参数中不得出现 *_vaapi 编码器"),
                                     QStringLiteral("发现 %1").arg(arg),
                                     QStringLiteral("FFmpegService.cpp:1043-1067"),
                                     QStringLiteral("P2"))));
  }
  QVERIFY2(hasArg(args, QStringLiteral("-c:v"), QStringLiteral("libx264")),
           qPrintable(describeArgs(args, QStringLiteral("回退后应使用 libx264"),
                                   QStringLiteral("-c:v=%1").arg(argValue(args, QStringLiteral("-c:v"))),
                                   QStringLiteral("FFmpegService.cpp:1043-1067"),
                                   QStringLiteral("P2"))));
  QVERIFY2(vf.contains(QStringLiteral("crop=101:101:0:0")),
           qPrintable(describeArgs(args, QStringLiteral("crop 101x101 应在 -vf 中"),
                                   QStringLiteral("-vf=%1").arg(vf),
                                   QStringLiteral("FFmpegService.cpp:828-834"),
                                   QStringLiteral("P2"))));
  QVERIFY2(vf.contains(QStringLiteral("trunc(iw/2)*2")) && vf.contains(QStringLiteral("trunc(ih/2)*2")),
           qPrintable(describeArgs(args, QStringLiteral("101 奇数裁剪尺寸应追加偶数对齐 scale"),
                                   QStringLiteral("-vf=%1").arg(vf),
                                   QStringLiteral("FFmpegService.cpp:1189-1206"),
                                   QStringLiteral("P2"))));

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("VA-API 小尺寸回退软编成功"),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1043-1067"),
                                          QStringLiteral("P2"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, "回退输出 ffprobe 失败");
  QCOMPARE(info.vcodec(), QStringLiteral("h264"));
  QCOMPARE(info.pixFmt(), QStringLiteral("yuv420p"));
  QCOMPARE(info.width() % 2, 0);
  QCOMPARE(info.height() % 2, 0);
  QVERIFY2(info.width() == 100 && info.height() == 100,
           qPrintable(QStringLiteral("crop 101x101 自动对齐后应为 100x100，实际 %1x%2")
                          .arg(info.width())
                          .arg(info.height())));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("回退输出无法完整解码: %1").arg(decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|vaapi_small_crop|fallback=libx264|size=%1x%2|ok")
                           .arg(info.width())
                           .arg(info.height());
}

void TestRound2Features::vaapiExplicitSmallCropClearErrorOrFallback() {
  if (!m_vaapi) QSKIP("本机无可用 h264_vaapi，跳过显式 h264_vaapi 小尺寸用例");

  const QString input = fixture(QStringLiteral("sample_h264_noaudio.mp4"));
  const QString out = outPath(QStringLiteral("vaapi_explicit_crop101.mp4"));
  QVariantMap opts = transcodeOpts(input, out);
  opts[QStringLiteral("useHwAccel")] = false;  // user explicitly selected h264_vaapi
  opts[QStringLiteral("videoCodec")] = QStringLiteral("h264_vaapi");
  opts[QStringLiteral("cropW")] = 101;
  opts[QStringLiteral("cropH")] = 101;
  opts[QStringLiteral("cropX")] = 0;
  opts[QStringLiteral("cropY")] = 0;
  const QStringList args = argsFor(opts);
  const QString vf = argValue(args, QStringLiteral("-vf"));

  QVERIFY2(vf.contains(QStringLiteral("crop=101:101:0:0")),
           qPrintable(describeArgs(args, QStringLiteral("crop 101x101 应在 -vf 中"),
                                   QStringLiteral("-vf=%1").arg(vf),
                                   QStringLiteral("FFmpegService.cpp:828-834"),
                                   QStringLiteral("P2"))));
  if (hasArg(args, QStringLiteral("-c:v"), QStringLiteral("h264_vaapi"))) {
    QVERIFY2(args.indexOf(QStringLiteral("-vaapi_device")) >= 0 &&
                 args.indexOf(QStringLiteral("-vaapi_device")) < args.indexOf(QStringLiteral("-i")),
             qPrintable(describeArgs(args, QStringLiteral("显式 VA-API 需要 -vaapi_device（在 -i 前）"),
                                     QStringLiteral("-vaapi_device 缺失/顺序错误"),
                                     QStringLiteral("FFmpegService.cpp:1075-1081"),
                                     QStringLiteral("P2"))));
  } else {
    QVERIFY2(hasArg(args, QStringLiteral("-c:v"), QStringLiteral("libx264")),
             qPrintable(describeArgs(args, QStringLiteral("小尺寸显式 h264_vaapi 回退后应使用 libx264"),
                                     QStringLiteral("-c:v=%1").arg(argValue(args, QStringLiteral("-c:v"))),
                                     QStringLiteral("FFmpegService.cpp:1040-1067"),
                                     QStringLiteral("P2"))));
  }

  const RunResult run = runFfmpeg(args, out, 60000);
  if (run.ok) {
    // If a future fix adds fallback, the output must still be valid.
    const ProbeInfo info = probeFile(out);
    QVERIFY2(info.parsed && info.width() % 2 == 0 && info.height() % 2 == 0,
             qPrintable(QStringLiteral("显式 h264_vaapi 小尺寸输出不合法: %1x%2")
                            .arg(info.width())
                            .arg(info.height())));
    QString decodeErr;
    QVERIFY2(decodesClean(out, &decodeErr),
             qPrintable(QStringLiteral("显式 h264_vaapi 小尺寸输出无法解码: %1").arg(decodeErr)));
    qInfo().noquote() << QStringLiteral(
                             "R2|vaapi_explicit_crop101|result=success|size=%1x%2")
                             .arg(info.width())
                             .arg(info.height());
    return;
  }

  // The task allows either an automatic fallback or a *clear* error. No silent
  // corruption / crash is acceptable.
  const QString stderrText = run.stderrText.toLower();
  const bool clearDimensionError =
      stderrText.contains(QStringLiteral("does not support encoding at size")) ||
      stderrText.contains(QStringLiteral("constraints: width 128")) ||
      stderrText.contains(QStringLiteral("width 128-4096")) ||
      (stderrText.contains(QStringLiteral("128")) &&
       stderrText.contains(QStringLiteral("width")));
  qInfo().noquote() << QStringLiteral(
                           "R2|vaapi_explicit_crop101|result=failure|exit=%1|clear_dimension_error=%2")
                           .arg(run.exitCode)
                           .arg(clearDimensionError ? QStringLiteral("yes") : QStringLiteral("no"));
  QVERIFY2(clearDimensionError,
           qPrintable(describeRun(
               run,
               QStringLiteral("显式 h264_vaapi + crop 101x101 应自动回退，或给出明确的最小尺寸报错"),
               QStringLiteral("失败但 stderr 未包含清晰的 128x128 尺寸约束说明（用户无法理解原因）"),
               QStringLiteral("FFmpegService.cpp:1043-1067（回退条件要求 rawVideoCodec != "
                              "videoCodec，显式选择时为 false）"),
               QStringLiteral("P3"))));
  qInfo().noquote()
      << QStringLiteral("R2|vaapi_explicit_crop101|defect=P3|显式 h264_vaapi 不会自动回退，"
                        "但 ffmpeg 给出了明确的最小尺寸约束错误（可接受但可改进）");
}

void TestRound2Features::vaapiScaleBoundary_data() {
  QTest::addColumn<int>("size");
  QTest::addColumn<bool>("expectSoftwareFallback");
  QTest::addColumn<int>("expectedOutSize");

  QTest::newRow("scale_101") << 101 << true << 100;
  QTest::newRow("scale_127") << 127 << true << 126;
  QTest::newRow("scale_128") << 128 << false << 128;
  QTest::newRow("scale_129") << 129 << false << 129;
}

void TestRound2Features::vaapiScaleBoundary() {
  if (!m_vaapi) QSKIP("本机无可用 h264_vaapi，跳过 VA-API 尺寸边界用例");

  QFETCH(int, size);
  QFETCH(bool, expectSoftwareFallback);
  QFETCH(int, expectedOutSize);

  const QString input = fixture(QStringLiteral("sample_h264_noaudio.mp4"));
  const QString out = outPath(QStringLiteral("vaapi_scale_%1.mp4").arg(size));
  QVariantMap opts = transcodeOpts(input, out);
  opts[QStringLiteral("useHwAccel")] = true;
  opts[QStringLiteral("width")] = size;
  opts[QStringLiteral("height")] = size;
  const QStringList args = argsFor(opts);
  const QString vf = argValue(args, QStringLiteral("-vf"));

  if (expectSoftwareFallback) {
    QVERIFY2(!args.contains(QStringLiteral("-vaapi_device")),
             qPrintable(describeArgs(args,
                                     QStringLiteral("scale %1 < 128 必须回退软编（无 -vaapi_device）").arg(size),
                                     QStringLiteral("仍包含 -vaapi_device"),
                                     QStringLiteral("FFmpegService.cpp:1043-1067"),
                                     QStringLiteral("P2"))));
    QVERIFY2(hasArg(args, QStringLiteral("-c:v"), QStringLiteral("libx264")),
             qPrintable(describeArgs(args, QStringLiteral("回退后使用 libx264"),
                                     QStringLiteral("-c:v=%1").arg(argValue(args, QStringLiteral("-c:v"))),
                                     QStringLiteral("FFmpegService.cpp:1043-1067"),
                                     QStringLiteral("P2"))));
  } else {
    QVERIFY2(hasArg(args, QStringLiteral("-c:v"), QStringLiteral("h264_vaapi")),
             qPrintable(describeArgs(args,
                                     QStringLiteral("scale %1 ≥ 128 应继续使用 h264_vaapi").arg(size),
                                     QStringLiteral("-c:v=%1").arg(argValue(args, QStringLiteral("-c:v"))),
                                     QStringLiteral("FFmpegService.cpp:1043-1067"),
                                     QStringLiteral("P2"))));
    QVERIFY2(args.contains(QStringLiteral("-vaapi_device")),
             qPrintable(describeArgs(args, QStringLiteral("VA-API 输出需要 -vaapi_device"),
                                     QStringLiteral("-vaapi_device 缺失"),
                                     QStringLiteral("FFmpegService.cpp:1075-1081"),
                                     QStringLiteral("P2"))));
  }
  QVERIFY2(vf.contains(QStringLiteral("scale=%1:%1").arg(size)),
           qPrintable(describeArgs(args, QStringLiteral("scale %1×%1 应在 -vf 中").arg(size),
                                   QStringLiteral("-vf=%1").arg(vf),
                                   QStringLiteral("FFmpegService.cpp:859-867"),
                                   QStringLiteral("P2"))));
  if (expectSoftwareFallback) {
    QVERIFY2(vf.contains(QStringLiteral("trunc(iw/2)*2")) && vf.contains(QStringLiteral("trunc(ih/2)*2")),
             qPrintable(describeArgs(args, QStringLiteral("回退软编的奇数尺寸必须追加偶数对齐 scale"),
                                     QStringLiteral("-vf=%1").arg(vf),
                                     QStringLiteral("FFmpegService.cpp:1189-1206"),
                                     QStringLiteral("P2"))));
  }

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("scale 边界 %1 编码成功").arg(size),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1043-1067,1189-1206"),
                                          QStringLiteral("P2"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, qPrintable(QStringLiteral("scale %1 输出 ffprobe 失败").arg(size)));
  QCOMPARE(info.pixFmt(), QStringLiteral("yuv420p"));
  if (expectSoftwareFallback) {
    QCOMPARE(info.width() % 2, 0);
    QCOMPARE(info.height() % 2, 0);
  }
  QVERIFY2(info.width() == expectedOutSize && info.height() == expectedOutSize,
           qPrintable(QStringLiteral("scale %1：输出 %2x%3，期望 %4x%4\n命令: %5\n"
                                     "源码: FFmpegService.cpp:1043-1067,1189-1206\n级别: P2")
                          .arg(size)
                          .arg(info.width())
                          .arg(info.height())
                          .arg(expectedOutSize)
                          .arg(run.command)));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("scale %1 输出无法完整解码: %2").arg(size).arg(decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|vaapi_scale|size=%1|fallback=%2|out=%3x%4|ok")
                           .arg(size)
                           .arg(expectSoftwareFallback ? QStringLiteral("soft") : QStringLiteral("vaapi"))
                           .arg(info.width())
                           .arg(info.height());
}

// ---------------------------------------------------------------------------
// D. Other repaired regressions
// ---------------------------------------------------------------------------

void TestRound2Features::aacHighSampleRateClamped_data() {
  QTest::addColumn<int>("requestedRate");
  QTest::addColumn<int>("expectedRate");

  QTest::newRow("176400_to_88200") << 176400 << 88200;
  QTest::newRow("192000_to_96000") << 192000 << 96000;
  QTest::newRow("48000_unchanged") << 48000 << 48000;
}

void TestRound2Features::aacHighSampleRateClamped() {
  QFETCH(int, requestedRate);
  QFETCH(int, expectedRate);

  const QString out = outPath(QStringLiteral("aac_rate_%1.m4a").arg(requestedRate));
  QVariantMap opts;
  opts[QStringLiteral("inputPath")] = m_tones;
  opts[QStringLiteral("outputPath")] = out;
  opts[QStringLiteral("container")] = QStringLiteral("m4a");
  opts[QStringLiteral("videoCodec")] = QStringLiteral("none");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("aac");
  opts[QStringLiteral("audioBitrateKbps")] = 192;
  opts[QStringLiteral("sampleRate")] = requestedRate;
  const QStringList args = argsFor(opts);

  QVERIFY2(hasArg(args, QStringLiteral("-ar"), QString::number(expectedRate)),
           qPrintable(describeArgs(
               args,
               QStringLiteral("AAC 请求 %1 Hz 时应钳位到 %2 Hz").arg(requestedRate).arg(expectedRate),
               QStringLiteral("-ar=%1（ffmpeg 对 AAC >96000 Hz 会直接失败）")
                   .arg(argValue(args, QStringLiteral("-ar"))),
               QStringLiteral("FFmpegService.cpp:1243-1249"),
               QStringLiteral("P2"))));

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("AAC %1 Hz（钳位后 %2 Hz）编码成功")
                                              .arg(requestedRate)
                                              .arg(expectedRate),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1243-1249"),
                                          QStringLiteral("P2"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, "AAC 输出 ffprobe 失败");
  QCOMPARE(info.acodec(), QStringLiteral("aac"));
  QVERIFY2(info.sampleRate() == expectedRate,
           qPrintable(QStringLiteral("请求 %1 Hz：输出采样率 %2 Hz，期望 %3 Hz\n命令: %4\n"
                                     "源码: FFmpegService.cpp:1243-1249\n级别: P2")
                          .arg(requestedRate)
                          .arg(info.sampleRate())
                          .arg(expectedRate)
                          .arg(run.command)));
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("AAC %1 Hz 输出无法解码: %2").arg(requestedRate).arg(decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|aac_rate|requested=%1|out=%2|ok")
                           .arg(requestedRate)
                           .arg(info.sampleRate());
}

void TestRound2Features::loudnormDefaultsTo48k() {
  const QString out = outPath(QStringLiteral("loudnorm_48k.m4a"));
  QVariantMap opts;
  opts[QStringLiteral("inputPath")] = m_tones;
  opts[QStringLiteral("outputPath")] = out;
  opts[QStringLiteral("container")] = QStringLiteral("m4a");
  opts[QStringLiteral("videoCodec")] = QStringLiteral("none");
  opts[QStringLiteral("audioCodec")] = QStringLiteral("aac");
  opts[QStringLiteral("loudnormEnabled")] = true;
  opts[QStringLiteral("loudnormI")] = -14.0;
  // sampleRate intentionally omitted (0): loudnorm internally upsamples to 192 kHz.
  const QStringList args = argsFor(opts);
  const QString af = argValue(args, QStringLiteral("-af"));

  QVERIFY2(af.contains(QStringLiteral("loudnorm=")),
           qPrintable(describeArgs(args, QStringLiteral("loudnormEnabled 应输出 loudnorm 滤镜"),
                                   QStringLiteral("-af=%1").arg(af),
                                   QStringLiteral("FFmpegService.cpp:1011-1015"),
                                   QStringLiteral("P2"))));
  QVERIFY2(hasArg(args, QStringLiteral("-ar"), QStringLiteral("48000")),
           qPrintable(describeArgs(args,
                                   QStringLiteral("loudnorm 且未指定采样率时默认输出 48 kHz"),
                                   QStringLiteral("-ar=%1（缺省时为 192 kHz）")
                                       .arg(argValue(args, QStringLiteral("-ar"))),
                                   QStringLiteral("FFmpegService.cpp:1246-1249"),
                                   QStringLiteral("P2"))));

  const RunResult run = runFfmpeg(args, out);
  QVERIFY2(run.ok, qPrintable(describeRun(run,
                                          QStringLiteral("loudnorm 编码成功"),
                                          QStringLiteral("编码失败"),
                                          QStringLiteral("FFmpegService.cpp:1246-1249"),
                                          QStringLiteral("P2"))));
  const ProbeInfo info = probeFile(out);
  QVERIFY2(info.parsed, "loudnorm 输出 ffprobe 失败");
  QCOMPARE(info.sampleRate(), 48000);
  QString decodeErr;
  QVERIFY2(decodesClean(out, &decodeErr),
           qPrintable(QStringLiteral("loudnorm 输出无法解码: %1").arg(decodeErr)));
  qInfo().noquote() << QStringLiteral("R2|loudnorm|out_rate=%1|ok").arg(info.sampleRate());
}

void TestRound2Features::movM4vCodecListsHaveNoInvalidCombos() {
  const QStringList movVideo = optionIds(m_service->compatibleVideoCodecs(QStringLiteral("mov")));
  const QStringList movAudio = optionIds(m_service->compatibleAudioCodecs(QStringLiteral("mov")));
  const QStringList m4vVideo = optionIds(m_service->compatibleVideoCodecs(QStringLiteral("m4v")));
  const QStringList m4vAudio = optionIds(m_service->compatibleAudioCodecs(QStringLiteral("m4v")));

  auto requireContains = [](const QStringList &list, const QStringList &expected,
                            const QString &what) {
    for (const QString &id : expected) {
      if (!list.contains(id)) {
        return QStringLiteral("%1 缺少 '%2'；实际列表: %3").arg(what, id, list.join(QLatin1Char(',')));
      }
    }
    return QString();
  };
  auto requireAbsent = [](const QStringList &list, const QStringList &forbidden,
                          const QString &what) {
    for (const QString &id : forbidden) {
      if (list.contains(id)) {
        return QStringLiteral("%1 含 muxer 不支持的 '%2'；实际列表: %3")
            .arg(what, id, list.join(QLatin1Char(',')));
      }
    }
    return QString();
  };

  QString error = requireContains(movVideo,
                                  {QStringLiteral("libx264"), QStringLiteral("libx265"),
                                   QStringLiteral("prores_ks"), QStringLiteral("copy"),
                                   QStringLiteral("none")},
                                  QStringLiteral("MOV 视频编码器列表"));
  if (error.isEmpty()) {
    error = requireAbsent(movVideo,
                          {QStringLiteral("libsvtav1"), QStringLiteral("libaom-av1"),
                           QStringLiteral("libvpx-vp9"), QStringLiteral("libvpx"),
                           QStringLiteral("libtheora"), QStringLiteral("flv"),
                           QStringLiteral("mpeg2video"), QStringLiteral("dnxhd")},
                          QStringLiteral("MOV 视频编码器列表"));
  }
  if (error.isEmpty()) {
    error = requireContains(movAudio,
                            {QStringLiteral("aac"), QStringLiteral("alac"),
                             QStringLiteral("libmp3lame"), QStringLiteral("ac3"),
                             QStringLiteral("pcm_s16le"), QStringLiteral("copy"),
                             QStringLiteral("none")},
                            QStringLiteral("MOV 音频编码器列表"));
  }
  if (error.isEmpty()) {
    error = requireAbsent(movAudio,
                          {QStringLiteral("libopus"), QStringLiteral("libvorbis"),
                           QStringLiteral("flac"), QStringLiteral("libopencore_amrnb")},
                          QStringLiteral("MOV 音频编码器列表"));
  }
  if (error.isEmpty()) {
    error = requireContains(m4vVideo,
                            {QStringLiteral("libx264"), QStringLiteral("copy"),
                             QStringLiteral("none")},
                            QStringLiteral("M4V 视频编码器列表"));
  }
  if (error.isEmpty()) {
    error = requireAbsent(m4vVideo,
                          {QStringLiteral("libx265"), QStringLiteral("hevc_vaapi"),
                           QStringLiteral("hevc_nvenc"), QStringLiteral("hevc_qsv"),
                           QStringLiteral("hevc_amf"), QStringLiteral("libsvtav1"),
                           QStringLiteral("libvpx-vp9"), QStringLiteral("prores_ks"),
                           QStringLiteral("av1_vaapi"), QStringLiteral("av1_nvenc"),
                           QStringLiteral("av1_qsv"), QStringLiteral("av1_amf")},
                          QStringLiteral("M4V 视频编码器列表"));
  }
  if (error.isEmpty()) {
    error = requireContains(m4vAudio,
                            {QStringLiteral("aac"), QStringLiteral("alac"),
                             QStringLiteral("ac3"), QStringLiteral("copy"),
                             QStringLiteral("none")},
                            QStringLiteral("M4V 音频编码器列表"));
  }
  if (error.isEmpty()) {
    error = requireAbsent(m4vAudio,
                          {QStringLiteral("libmp3lame"), QStringLiteral("flac"),
                           QStringLiteral("libopus"), QStringLiteral("libvorbis"),
                           QStringLiteral("pcm_s16le"), QStringLiteral("pcm_s24le")},
                          QStringLiteral("M4V 音频编码器列表"));
  }
  QVERIFY2(error.isEmpty(),
           qPrintable(QStringLiteral("%1\n源码: FFmpegService.cpp:613-645（视频列表）、"
                                     "720-745（音频列表）\n级别: P2")
                          .arg(error)));

  // Representative real encodes for the offered combinations: a list entry is
  // only trustworthy if the muxer accepts it.
  struct Combo {
    QString id;
    QString container;
    QString videoCodec;
    QString audioCodec;
    QString expectedVcodec;
    QString expectedAcodec;
  };
  const QList<Combo> combos{
      {QStringLiteral("mov_libx264_aac"), QStringLiteral("mov"), QStringLiteral("libx264"),
       QStringLiteral("aac"), QStringLiteral("h264"), QStringLiteral("aac")},
      {QStringLiteral("mov_prores_pcm"), QStringLiteral("mov"), QStringLiteral("prores_ks"),
       QStringLiteral("pcm_s16le"), QStringLiteral("prores"), QStringLiteral("pcm_s16le")},
      {QStringLiteral("m4v_libx264_aac"), QStringLiteral("m4v"), QStringLiteral("libx264"),
       QStringLiteral("aac"), QStringLiteral("h264"), QStringLiteral("aac")},
  };
  const QString input = fixture(QStringLiteral("sample_h264.mp4"));
  for (const Combo &combo : combos) {
    const QString out = outPath(QStringLiteral("%1.%2").arg(combo.id, combo.container));
    QVariantMap opts;
    opts[QStringLiteral("inputPath")] = input;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("container")] = combo.container;
    opts[QStringLiteral("videoCodec")] = combo.videoCodec;
    opts[QStringLiteral("audioCodec")] = combo.audioCodec;
    opts[QStringLiteral("preset")] = QStringLiteral("ultrafast");
    opts[QStringLiteral("crf")] = 23;
    opts[QStringLiteral("startTime")] = 0.0;
    opts[QStringLiteral("endTime")] = 1.0;
    const QStringList args = argsFor(opts);
    const RunResult run = runFfmpeg(args, out);
    QVERIFY2(run.ok, qPrintable(describeRun(
                         run,
                         QStringLiteral("%1：列表提供的组合应能被 muxer 接受").arg(combo.id),
                         QStringLiteral("编码失败（列表提供了无效组合）"),
                         QStringLiteral("FFmpegService.cpp:613-645,720-745"),
                         QStringLiteral("P2"))));
    const ProbeInfo info = probeFile(out);
    QVERIFY2(info.parsed, qPrintable(QStringLiteral("%1 ffprobe 失败").arg(combo.id)));
    QVERIFY2(info.vcodec() == combo.expectedVcodec && info.acodec() == combo.expectedAcodec,
             qPrintable(QStringLiteral("%1：输出 %2/%3，期望 %4/%5")
                            .arg(combo.id, info.vcodec(), info.acodec(), combo.expectedVcodec,
                                 combo.expectedAcodec)));
    QString decodeErr;
    QVERIFY2(decodesClean(out, &decodeErr),
             qPrintable(QStringLiteral("%1 输出无法解码: %2").arg(combo.id, decodeErr)));
    qInfo().noquote() << QStringLiteral("R2|mov_m4v|%1|v=%2|a=%3|ok")
                             .arg(combo.id, info.vcodec(), info.acodec());
  }
}

void TestRound2Features::canStreamCopyRegressions() {
  struct Case {
    QString container;
    QString codec;
    bool isVideo;
    bool expected;
    QString sourceLine;
  };
  const QList<Case> cases{
      // Repairs from round 1: mp4+FLAC and avi+MP3 must now be copyable.
      {QStringLiteral("mp4"), QStringLiteral("flac"), false, true, QStringLiteral("FFmpegService.cpp:788")},
      {QStringLiteral("avi"), QStringLiteral("mp3"), false, true, QStringLiteral("FFmpegService.cpp:798")},
      // No false positives: ProRes is MOV/MKV only, HEVC is not valid in M4V.
      {QStringLiteral("mp4"), QStringLiteral("prores"), true, false, QStringLiteral("FFmpegService.cpp:773")},
      {QStringLiteral("m4v"), QStringLiteral("hevc"), true, false, QStringLiteral("FFmpegService.cpp:775")},
      {QStringLiteral("m4v"), QStringLiteral("av1"), true, false, QStringLiteral("FFmpegService.cpp:775")},
      {QStringLiteral("mov"), QStringLiteral("prores"), true, true, QStringLiteral("FFmpegService.cpp:774")},
      {QStringLiteral("mov"), QStringLiteral("flac"), false, false, QStringLiteral("FFmpegService.cpp:789")},
      {QStringLiteral("m4v"), QStringLiteral("mp3"), false, false, QStringLiteral("FFmpegService.cpp:790")},
  };
  for (const Case &c : cases) {
    const bool actual = m_service->canStreamCopy(c.container, c.codec, c.isVideo);
    QVERIFY2(actual == c.expected,
             qPrintable(QStringLiteral("canStreamCopy(%1, %2, isVideo=%3) = %4，期望 %5\n"
                                       "源码: %6\n级别: P2")
                            .arg(c.container, c.codec)
                            .arg(c.isVideo)
                            .arg(actual)
                            .arg(c.expected)
                            .arg(c.sourceLine)));
  }
  qInfo() << "R2|can_stream_copy|all" << cases.size() << "cases|ok";
}

void TestRound2Features::pngCompressionLevelsDecreaseSize() {
  ImageService imageService;
  const QString source = fixture(QStringLiteral("sample_image_large.png"));
  QVERIFY2(imageService.loadImage(source),
           qPrintable(QStringLiteral("加载 %1 失败: %2").arg(source, imageService.lastMessage())));

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  auto exportPng = [&](int compression, QString *pathOut) -> bool {
    const QString out = QDir(dir.path()).filePath(QStringLiteral("comp_%1.png").arg(compression));
    QVariantMap opts;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("format")] = QStringLiteral("png");
    opts[QStringLiteral("pngCompression")] = compression;
    if (imageService.exportImage(opts)) {
      *pathOut = out;
      return true;
    }
    return false;
  };

  const QList<int> levels{0, 3, 6, 9};
  QHash<int, qint64> sizes;
  QHash<int, QString> paths;
  for (int level : levels) {
    QString path;
    QVERIFY2(exportPng(level, &path),
             qPrintable(QStringLiteral("pngCompression=%1 导出失败: %2")
                            .arg(level)
                            .arg(imageService.lastMessage())));
    const QImageReader reader(path);
    QVERIFY2(reader.canRead() && reader.size() == QSize(1920, 1080),
             qPrintable(QStringLiteral("pngCompression=%1 输出不是 1920x1080 PNG: %2")
                            .arg(level)
                            .arg(path)));
    sizes[level] = QFileInfo(path).size();
    paths[level] = path;
  }

  QString ladder;
  for (int level : levels) {
    ladder += QStringLiteral("%1=%2 B ").arg(level).arg(sizes.value(level));
  }
  qInfo().noquote() << QStringLiteral("R2|png_compression|%1").arg(ladder.trimmed());

  // Must be a real ladder: level 9 (max) noticeably smaller than level 0 (none),
  // and the compressed levels must not grow as compression increases.
  QVERIFY2(sizes.value(9) < sizes.value(0),
           qPrintable(QStringLiteral("PNG 压缩档位无效：pngCompression=0 与 9 体积相同/更大 "
                                     "(%1)\n源码: ImageService.cpp:1166-1178\n级别: P2")
                          .arg(ladder)));
  QVERIFY2(sizes.value(3) <= sizes.value(0) && sizes.value(6) <= sizes.value(3) &&
               sizes.value(9) <= sizes.value(6),
           qPrintable(QStringLiteral("PNG 压缩档位体积未随压缩级别单调下降：%1\n"
                                     "源码: ImageService.cpp:1166-1178\n级别: P2")
                          .arg(ladder)));
  QVERIFY2(sizes.value(9) * 10 <= sizes.value(0) * 9,
           qPrintable(QStringLiteral("PNG 最高压缩档位应至少比无压缩小 10%%：%1\n"
                                     "源码: ImageService.cpp:1166-1178\n级别: P2")
                          .arg(ladder)));
}

void TestRound2Features::pdfToTextKeepsWordsTogether() {
#ifdef FFCHAN_HAS_QT_PDF
  DocumentService docService;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  const QString sourceTxt = dir.filePath(QStringLiteral("extract_source.txt"));
  QByteArray lines;
  for (int i = 0; i < 120; ++i) {
    lines += QStringLiteral("Line %1 FFChan extraction probe text\n").arg(i).toUtf8();
  }
  QVERIFY2(writeFileBytes(sourceTxt, lines), "写入 PDF 源文本失败");

  const QString pdf = dir.filePath(QStringLiteral("extract_source.pdf"));
  const QVariantMap made = docService.convertDocument(sourceTxt, pdf);
  QVERIFY2(made.value(QStringLiteral("ok")).toBool(),
           qPrintable(QStringLiteral("txt→pdf 生成失败: %1")
                          .arg(made.value(QStringLiteral("message")).toString())));

  QPdfDocument sourcePdf;
  QVERIFY2(sourcePdf.load(pdf) == QPdfDocument::Error::None, "生成的 PDF 无法被 QPdfDocument 读取");
  QVERIFY2(sourcePdf.pageCount() >= 2,
           qPrintable(QStringLiteral("多页 PDF 才能暴露逐字符换行，实际页数=%1").arg(sourcePdf.pageCount())));

  const QString out = dir.filePath(QStringLiteral("extract_out.txt"));
  const QVariantMap res = docService.convertDocument(pdf, out);
  QVERIFY2(res.value(QStringLiteral("ok")).toBool(),
           qPrintable(QStringLiteral("pdf→txt 失败: %1")
                          .arg(res.value(QStringLiteral("message")).toString())));
  const QString raw = readFileText(out);
  QVERIFY2(!raw.isEmpty(), "pdf→txt 输出为空");

  const QStringList textLines = raw.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  int singleCharLines = 0;
  for (const QString &line : textLines) {
    if (line.trimmed().size() <= 1) ++singleCharLines;
  }
  QVERIFY2(singleCharLines * 2 < textLines.size(),
           qPrintable(QStringLiteral("pdf→txt 被拆成逐字符行：%1 行中 %2 行只含单个字符\n"
                                     "开头=%3\n源码: DocumentService.cpp:947-1003\n级别: P2")
                          .arg(textLines.size())
                          .arg(singleCharLines)
                          .arg(QString(raw.left(160)).replace(QLatin1Char('\n'),
                                                              QStringLiteral("\\n")))));
  QVERIFY2(raw.left(2000).contains(QStringLiteral("FFChan")),
           qPrintable(QStringLiteral("pdf→txt 丢失正文 'FFChan'：%1")
                          .arg(QString(raw.left(160)).replace(QLatin1Char('\n'),
                                                              QStringLiteral("\\n")))));
  qInfo() << "R2|pdf_txt|lines=" << textLines.size() << "single_char_lines=" << singleCharLines
          << "ok";
#else
  QSKIP("未链接 Qt6::Pdf，PDF→txt 不可测");
#endif
}

void TestRound2Features::markdownPreviewConfiguration() {
  // The Markdown rendering itself lives in QML; here we assert the wiring
  // (MarkdownText view + PlainText fallback) and that the service supplies raw
  // Markdown to the preview buffer.
  const QString qmlPath =
      QDir(FFChanTest::sourceDir()).filePath(QStringLiteral("qml/pages/DocumentsPage.qml"));
  QVERIFY2(QFileInfo::exists(qmlPath),
           qPrintable(QStringLiteral("DocumentsPage.qml 不存在: %1").arg(qmlPath)));
  const QString qml = readFileText(qmlPath);
  // Match the wiring symbol, not one exact formatting of the ternary binding:
  // the preview switches between MarkdownText and PlainText at runtime.
  QVERIFY2(qml.contains(QStringLiteral("TextEdit.MarkdownText")),
           "DocumentsPage.qml 未启用 TextEdit.MarkdownText 渲染 (qml/pages/DocumentsPage.qml)");
  QVERIFY2(qml.contains(QStringLiteral("TextEdit.PlainText")),
           "DocumentsPage.qml 缺少纯文本预览分支 (qml/pages/DocumentsPage.qml)");
  QVERIFY2(qml.contains(QStringLiteral("\"md\"")) ||
               qml.contains(QStringLiteral("\"markdown\"")),
           "DocumentsPage.qml 未按 .md/.markdown 扩展名分流 "
           "(qml/pages/DocumentsPage.qml:132-140)");

  const QString markdownFixture = fixture(QStringLiteral("sample.md"));
  if (!QFileInfo::exists(markdownFixture)) {
    QSKIP("缺少 sample.md fixture，仅完成 QML 静态检查");
  }
  DocumentService docService;
  const QString preview = docService.readTextPreview(markdownFixture, 4000);
  QVERIFY2(preview.contains(QStringLiteral("# FFChan Test Document")) &&
               preview.contains(QStringLiteral("**world**")),
           qPrintable(QStringLiteral("Markdown 预览缓冲应是原始 Markdown（供 MarkdownText 渲染），"
                                     "实际前 120 字符: %1")
                          .arg(preview.left(120).replace(QLatin1Char('\n'),
                                                         QStringLiteral("\\n")))));
  qInfo() << "R2|markdown_preview|qml_wiring=MarkdownText|preview_chars=" << preview.size()
          << "ok";
}

QTEST_MAIN(TestRound2Features)
#include "tst_round2_features.moc"
