// Long-tail container/codec matrix + extreme parameter stacking tests for
// FFmpegService.
//
// The matrix test enumerates the exact option lists the QML front-end shows
// (availableContainers() x compatibleVideoCodecs() x compatibleAudioCodecs()),
// builds real ffmpeg commands with buildTranscodeArgs() and runs them against a
// 1-second input.  Every result is written to a TSV file so the audit report
// can quote command + stderr per row.  The Qt Test assertions themselves only
// cover the curated "these must work" combinations, because most of the
// long-tail failures are findings for the report rather than a single fix.
//
// A second group of tests stacks the most extreme options the UI can produce
// (odd crop + rotate + flips + pad + reverse + EQ/blur/sharpen + 5-band EQ +
// cathedral reverb + compressor + limiter + loudnorm + trim + fps + hardware
// encode + stripMetadata + extraArgs) and verifies the real output.
//
// Task-5 (hwparam-tests) owns the exhaustive hardware-encoder parameter matrix;
// this file only keeps two VA-API representative cases.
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
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QVector>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

using namespace FFChan;

namespace {

QVariantMap transcodeOpts(const QString &input, const QString &output,
                          const QString &container) {
  QVariantMap opts;
  opts["inputPath"] = input;
  opts["outputPath"] = output;
  opts["container"] = container;
  opts["videoCodec"] = QStringLiteral("libx264");
  opts["audioCodec"] = QStringLiteral("aac");
  return opts;
}

QStringList optionIds(const QVariantList &options) {
  QStringList ids;
  for (const QVariant &option : options) ids << option.toMap().value("id").toString();
  return ids;
}

QString argValue(const QStringList &args, const QString &key) {
  const int i = args.indexOf(key);
  return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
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

QString oneLine(const QString &text, int maxLength = 500) {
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
        line.contains(QStringLiteral("incompatible")) ||
        line.contains(QStringLiteral("Only 8000Hz")) ||
        line.contains(QStringLiteral("muxer supports only"))) {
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
};

MediaInfo parseProbe(const QString &file) {
  MediaInfo info;
  const QByteArray json = FFChanTest::probeJson(file);
  if (json.isEmpty()) return info;
  const QJsonObject root = QJsonDocument::fromJson(json).object();
  if (root.isEmpty()) return info;
  info.parsed = true;
  info.format = root.value("format").toObject();
  for (const QJsonValue &value : root.value("streams").toArray()) {
    const QJsonObject stream = value.toObject();
    const QString type = stream.value("codec_type").toString();
    if (type == QStringLiteral("video") && info.video.isEmpty()) info.video = stream;
    else if (type == QStringLiteral("audio") && info.audio.isEmpty()) info.audio = stream;
  }
  return info;
}

double formatDuration(const MediaInfo &info) {
  return info.format.value("duration").toString().toDouble();
}

bool decodesCleanly(const QString &file) {
  const auto result = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-hide_banner"), QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-i"), file, QStringLiteral("-f"), QStringLiteral("null"),
       QStringLiteral("-")});
  return result.ok();
}

bool executableExists(const QString &program) {
  if (program.contains(QLatin1Char('/'))) return QFileInfo(program).isExecutable();
  return !QStandardPaths::findExecutable(program).isEmpty();
}

// Extreme option set shared by the stacking tests.
QVariantMap extremeOpts(const QString &input, const QString &output,
                        const QString &container = QStringLiteral("mp4")) {
  QVariantMap opts = transcodeOpts(input, output, container);
  opts["videoCodec"] = QStringLiteral("libx264");
  opts["audioCodec"] = QStringLiteral("aac");
  opts["startTime"] = 0.5;
  opts["endTime"] = 1.5;
  opts["preset"] = QStringLiteral("ultrafast");
  opts["crf"] = 30;

  // Odd crop dimensions on purpose: the UI accepts any integer here.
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
  opts["blurRadius"] = 3;
  opts["sharpen"] = 30;
  opts["fps"] = 24.0;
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
  opts["faststart"] = true;
  opts["extraArgs"] = QStringLiteral("-metadata title=Extreme -metadata comment=FFChan");
  return opts;
}

// Counts occurrences of a singleton output option.
int countArg(const QStringList &args, const QString &key) {
  int count = 0;
  for (const QString &arg : args) {
    if (arg == key) ++count;
  }
  return count;
}

struct MatrixCase {
  QString container;
  QString video;
  QString audio;
  QString output;
  QStringList args;
  QString command;
};

struct MatrixResult {
  bool ok = false;
  int exitCode = -1;
  QString category;
  QString stderrLine;
};

}  // namespace

class TestCodecMatrix : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  // 1. Programmatic container x video x audio sweep with real ffmpeg.
  void matrix_traverseOfferedCombinations();
  void matrix_priorityCombinations();
  void matrix_copyOptionIsNotSourceAware();

  // 2. Filter presets changing the output pixel format.
  void presetFilters_keepYuv420p();

  // 3. Extreme option stacking.
  void extremeStack_softwareAllFeatures();
  void extremeStack_vaapiAllFeatures();
  void extremeStack_vaapiOddCropWithoutScale();

private:
  QString matrixTsvPath() const;
  QStringList matrixContainers() const;

  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<FFmpegService> m_service;
};

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void TestCodecMatrix::initTestCase() {
  QVERIFY2(QFileInfo::exists(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"))),
           qPrintable(QStringLiteral("Missing fixtures at %1").arg(FFChanTest::fixturesDir())));
  QVERIFY2(executableExists(FFChanTest::ffmpegBin()),
           qPrintable(QStringLiteral("ffmpeg not runnable: %1").arg(FFChanTest::ffmpegBin())));

  // Keep the developer's real ~/.config untouched (same pattern as
  // tst_ffmpeg_service.cpp).
  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("CodecMatrixTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));

  m_service = std::make_unique<FFmpegService>();
  m_service->refreshVersion();
}

void TestCodecMatrix::cleanupTestCase() {
  m_service.reset();
  m_settingsDir.reset();
}

QString TestCodecMatrix::matrixTsvPath() const {
  const QString env = qEnvironmentVariable("FFCHAN_MATRIX_TSV");
  if (!env.isEmpty()) return env;
  return QDir(QDir::tempPath()).filePath(QStringLiteral("ffchan-codec-matrix.tsv"));
}

// ---------------------------------------------------------------------------
// 1. Matrix sweep
// ---------------------------------------------------------------------------

void TestCodecMatrix::matrix_traverseOfferedCombinations() {
  const QString input = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  QTemporaryDir outDir;
  QVERIFY(outDir.isValid());

  // Build every case + its exact ffmpeg argv on the main thread first, then run
  // the processes on a small worker pool: QProcess is fine per-thread and this
  // keeps the 500+ case sweep inside the CTest 300 s budget.
  QVector<MatrixCase> cases;
  int index = 0;
  for (const QString &container : m_service->availableContainers()) {
    const QStringList videos = optionIds(m_service->compatibleVideoCodecs(container));
    const QStringList audios = optionIds(m_service->compatibleAudioCodecs(container));
    QVERIFY2(!videos.isEmpty(), qPrintable(QStringLiteral("%1: empty video list").arg(container)));
    QVERIFY2(!audios.isEmpty(), qPrintable(QStringLiteral("%1: empty audio list").arg(container)));
    for (const QString &video : videos) {
      for (const QString &audio : audios) {
        MatrixCase c;
        c.container = container;
        c.video = video;
        c.audio = audio;
        c.output = outDir.filePath(
            QStringLiteral("case_%1.%2").arg(index).arg(container));
        QVariantMap opts;
        opts["inputPath"] = input;
        opts["outputPath"] = c.output;
        opts["container"] = container;
        opts["videoCodec"] = video;
        opts["audioCodec"] = audio;
        opts["startTime"] = 0.0;
        opts["endTime"] = 1.0;
        opts["preset"] = QStringLiteral("ultrafast");
        opts["crf"] = 30;
        opts["audioBitrateKbps"] = 96;
        c.args = m_service->buildTranscodeArgs(opts);
        c.command = shellJoin(c.args);
        ++index;
        cases.append(c);
      }
    }
  }
  QVERIFY2(cases.size() >= 300,
           qPrintable(QStringLiteral("matrix unexpectedly small: %1 cases").arg(cases.size())));
  qInfo().noquote() << QStringLiteral("codec-matrix: %1 cases across %2 containers")
                           .arg(cases.size())
                           .arg(m_service->availableContainers().size());

  std::vector<MatrixResult> results(static_cast<size_t>(cases.size()));
  std::atomic<int> next{0};
  const int workerCount = qBound(2, QThread::idealThreadCount() - 2, 6);
  std::vector<std::thread> workers;
  workers.reserve(static_cast<size_t>(workerCount));
  for (int w = 0; w < workerCount; ++w) {
    workers.emplace_back([&cases, &results, &next]() {
      while (true) {
        const int i = next.fetch_add(1);
        if (i >= static_cast<int>(cases.size())) break;
        const MatrixCase &c = cases.at(i);
        MatrixResult &r = results[static_cast<size_t>(i)];
        if (c.args.isEmpty()) {
          r.category = QStringLiteral("constructor-empty");
          r.stderrLine = QStringLiteral("buildTranscodeArgs() returned []");
          continue;
        }
        const auto proc = FFChanTest::runProcess(FFChanTest::ffmpegBin(), c.args, 60000);
        r.ok = proc.ok();
        r.exitCode = proc.exitCode;
        if (c.video == QStringLiteral("none") && c.audio == QStringLiteral("none")) {
          r.category = QStringLiteral("both-none");
        } else if (c.video == QStringLiteral("copy") || c.audio == QStringLiteral("copy")) {
          r.category = QStringLiteral("copy-source-dependent");
        } else if (!r.ok) {
          r.category = QStringLiteral("failed");
        } else {
          r.category = QStringLiteral("ok");
        }
        if (!r.ok) r.stderrLine = stderrSummary(proc);
        // Keep /tmp small: ProRes and friends can be tens of MB per case.
        QFile::remove(c.output);
      }
    });
  }
  for (std::thread &worker : workers) worker.join();

  // Write the full audit trail so the report can quote each command + stderr.
  QHash<QString, int> categoryCounts;
  QHash<QString, int> failedPerContainer;
  int failed = 0;
  int copyDependent = 0;
  int bothNone = 0;
  const QString tsvPath = matrixTsvPath();
  QFile tsv(tsvPath);
  QVERIFY2(tsv.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text),
           qPrintable(QStringLiteral("cannot write matrix TSV: %1").arg(tsvPath)));
  QTextStream stream(&tsv);
  stream << "container\tvideo\taudio\tok\texit\tcategory\tstderr\tcommand\n";
  for (int i = 0; i < cases.size(); ++i) {
    const MatrixCase &c = cases.at(i);
    const MatrixResult &r = results[static_cast<size_t>(i)];
    categoryCounts[r.category]++;
    if (r.category == QStringLiteral("failed")) {
      ++failed;
      failedPerContainer[c.container]++;
    } else if (r.category == QStringLiteral("copy-source-dependent")) {
      ++copyDependent;
    } else if (r.category == QStringLiteral("both-none")) {
      ++bothNone;
    }
    stream << c.container << '\t' << c.video << '\t' << c.audio << '\t'
           << (r.ok ? 1 : 0) << '\t' << r.exitCode << '\t' << r.category << '\t'
           << oneLine(r.stderrLine) << '\t' << oneLine(c.command, 2000) << '\n';
  }
  stream.flush();
  tsv.close();
  QVERIFY2(QFileInfo(tsvPath).size() > 0, qPrintable(tsvPath));

  QStringList failedContainers;
  for (auto it = failedPerContainer.constBegin(); it != failedPerContainer.constEnd(); ++it) {
    failedContainers << QStringLiteral("%1=%2").arg(it.key()).arg(it.value());
  }
  std::sort(failedContainers.begin(), failedContainers.end());
  qInfo().noquote() << QStringLiteral(
                           "codec-matrix summary: ok=%1 failed=%2 copy-dependent=%3 "
                           "both-none=%4 invalid-empty=%5 | failed by container: %6")
                           .arg(categoryCounts.value(QStringLiteral("ok")))
                           .arg(failed)
                           .arg(copyDependent)
                           .arg(bothNone)
                           .arg(categoryCounts.value(QStringLiteral("constructor-empty")))
                           .arg(failedContainers.join(QStringLiteral(", ")));
  qInfo().noquote() << QStringLiteral("codec-matrix TSV: %1").arg(tsvPath);

  // The TSV itself is the deliverable of the sweep; no assertion that every
  // long-tail combo works (that is precisely what the findings report covers).
  QVERIFY(stream.status() == QTextStream::Ok);
}

void TestCodecMatrix::matrix_priorityCombinations() {
  struct Priority {
    QString container;
    QString video;
    QString audio;
  };
  QList<Priority> priorities{
      {QStringLiteral("mp4"), QStringLiteral("libx264"), QStringLiteral("flac")},
      {QStringLiteral("mp4"), QStringLiteral("libx264"), QStringLiteral("pcm_s16le")},
      {QStringLiteral("mp4"), QStringLiteral("libx264"), QStringLiteral("libopus")},
      {QStringLiteral("mp4"), QStringLiteral("libvpx-vp9"), QStringLiteral("aac")},
      {QStringLiteral("mp4"), QStringLiteral("libsvtav1"), QStringLiteral("aac")},
      {QStringLiteral("mxf"), QStringLiteral("libx264"), QStringLiteral("pcm_s16le")},
      {QStringLiteral("wmv"), QStringLiteral("libx264"), QStringLiteral("wmav2")},
      {QStringLiteral("asf"), QStringLiteral("mpeg4"), QStringLiteral("wmav2")},
      {QStringLiteral("ts"), QStringLiteral("mpeg2video"), QStringLiteral("aac")},
      {QStringLiteral("webm"), QStringLiteral("libvpx"), QStringLiteral("libopus")},
      {QStringLiteral("webm"), QStringLiteral("libvpx-vp9"), QStringLiteral("libopus")},
      {QStringLiteral("webm"), QStringLiteral("libaom-av1"), QStringLiteral("libopus")},
      {QStringLiteral("m4a"), QStringLiteral("none"), QStringLiteral("alac")},
      {QStringLiteral("wav"), QStringLiteral("none"), QStringLiteral("pcm_f32le")},
      {QStringLiteral("ogv"), QStringLiteral("libtheora"), QStringLiteral("flac")},
      {QStringLiteral("mkv"), QStringLiteral("libx264"), QStringLiteral("flac")},
  };
  if (m_service->hwEncoders().contains(QStringLiteral("h264_vaapi")))
    priorities << Priority{QStringLiteral("mkv"), QStringLiteral("h264_vaapi"),
                           QStringLiteral("aac")};
  if (m_service->hwEncoders().contains(QStringLiteral("hevc_vaapi")))
    priorities << Priority{QStringLiteral("mp4"), QStringLiteral("hevc_vaapi"),
                           QStringLiteral("aac")};

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QStringList failures;
  for (const Priority &p : priorities) {
    const QStringList videos = optionIds(m_service->compatibleVideoCodecs(p.container));
    const QStringList audios = optionIds(m_service->compatibleAudioCodecs(p.container));
    if (!videos.contains(p.video) || !audios.contains(p.audio)) {
      failures << QStringLiteral("%1/%2/%3: not offered by the service lists")
                      .arg(p.container, p.video, p.audio);
      continue;
    }
    QVariantMap opts;
    opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
    opts["outputPath"] = dir.filePath(QStringLiteral("priority_%1_%2.%3")
                                          .arg(p.container, p.video, p.container));
    opts["container"] = p.container;
    opts["videoCodec"] = p.video;
    opts["audioCodec"] = p.audio;
    opts["startTime"] = 0.0;
    opts["endTime"] = 1.0;
    opts["preset"] = QStringLiteral("ultrafast");
    opts["crf"] = 30;
    opts["audioBitrateKbps"] = 96;
    const QStringList args = m_service->buildTranscodeArgs(opts);
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
    if (!result.ok()) {
      failures << QStringLiteral("%1/%2/%3: %4 | cmd: %5")
                      .arg(p.container, p.video, p.audio, stderrSummary(result),
                           oneLine(shellJoin(args), 400));
    }
    QFile::remove(opts.value("outputPath").toString());
  }
  QVERIFY2(failures.isEmpty(),
           qPrintable(QStringLiteral(
                          "curated mainstream combinations that the UI offers failed:\n") +
                      failures.join(QStringLiteral("\n"))));
}

void TestCodecMatrix::matrix_copyOptionIsNotSourceAware() {
  // The video/audio lists always expose "copy"; only the container-switch path
  // consults canStreamCopy().  A user can therefore leave "copy" selected for a
  // WebM target with an H.264 source and the task fails at header time.
  QVERIFY(optionIds(m_service->compatibleVideoCodecs(QStringLiteral("webm")))
              .contains(QStringLiteral("copy")));
  QVERIFY(!m_service->canStreamCopy(QStringLiteral("webm"), QStringLiteral("h264"), true));

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap opts;
  opts["inputPath"] = FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4"));
  opts["outputPath"] = dir.filePath(QStringLiteral("copy.webm"));
  opts["container"] = QStringLiteral("webm");
  opts["videoCodec"] = QStringLiteral("copy");
  opts["audioCodec"] = QStringLiteral("copy");
  opts["startTime"] = 0.0;
  opts["endTime"] = 1.0;
  const QStringList args = m_service->buildTranscodeArgs(opts);
  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 60000);

  QVERIFY2(!result.ok(),
           "expected the source-dependent WebM copy to fail; report needs an update");
  qInfo().noquote() << QStringLiteral("webm+h264 copy failure: %1").arg(stderrSummary(result));
}

// ---------------------------------------------------------------------------
// 2. Filter presets that change the output pixel format
// ---------------------------------------------------------------------------

void TestCodecMatrix::presetFilters_keepYuv420p() {
  // The default pixFmt is "auto".  A plain transcode produces yuv420p, but some
  // colour-channel filters negotiate yuv444p, making the exported H.264 file
  // 4:4:4 (less compatible + it will itself be flagged by needsCompatProxy()).
  struct PresetCase {
    QString preset;
    bool expectYuv420p;
  };
  const QList<PresetCase> presets{
      {QStringLiteral("warm"), true},
      {QStringLiteral("cool"), true},
      {QStringLiteral("sepia"), true},
      {QStringLiteral("grayscale"), true},
      {QStringLiteral("invert"), true},
  };

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QStringList mismatches;
  for (const PresetCase &p : presets) {
    QVariantMap opts = transcodeOpts(
        FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
        dir.filePath(QStringLiteral("preset_%1.mp4").arg(p.preset)),
        QStringLiteral("mp4"));
    opts["filterPreset"] = p.preset;
    opts["startTime"] = 0.0;
    opts["endTime"] = 0.5;
    opts["preset"] = QStringLiteral("ultrafast");
    opts["crf"] = 30;
    const QStringList args = m_service->buildTranscodeArgs(opts);
    const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 60000);
    QVERIFY2(result.ok(), qPrintable(QStringLiteral("%1: %2")
                                         .arg(p.preset, stderrSummary(result))));
    const MediaInfo info = parseProbe(opts.value("outputPath").toString());
    QVERIFY(info.parsed);
    const QString pixFmt = info.video.value("pix_fmt").toString();
    if (p.expectYuv420p && pixFmt != QStringLiteral("yuv420p")) {
      mismatches << QStringLiteral("filterPreset=%1 -> pix_fmt=%2 (expected yuv420p) | cmd: %3")
                        .arg(p.preset, pixFmt, oneLine(shellJoin(args), 300));
    }
    QFile::remove(opts.value("outputPath").toString());
  }

  // Explicit pixFmt=yuv420p is the documented workaround; it must stay clean.
  QVariantMap fixed = transcodeOpts(
      FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
      dir.filePath(QStringLiteral("preset_fixed.mp4")), QStringLiteral("mp4"));
  fixed["filterPreset"] = QStringLiteral("sepia");
  fixed["pixFmt"] = QStringLiteral("yuv420p");
  fixed["startTime"] = 0.0;
  fixed["endTime"] = 0.5;
  fixed["preset"] = QStringLiteral("ultrafast");
  fixed["crf"] = 30;
  const auto fixedResult = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(), m_service->buildTranscodeArgs(fixed), 60000);
  QVERIFY2(fixedResult.ok(), qPrintable(stderrSummary(fixedResult)));
  const MediaInfo fixedInfo = parseProbe(fixed.value("outputPath").toString());
  QCOMPARE(fixedInfo.video.value("pix_fmt").toString(), QStringLiteral("yuv420p"));
  QFile::remove(fixed.value("outputPath").toString());

  QVERIFY2(mismatches.isEmpty(),
           qPrintable(QStringLiteral(
                          "filter presets silently changed the exported pixel format "
                          "with pixFmt=auto:\n") +
                      mismatches.join(QStringLiteral("\n"))));
}

// ---------------------------------------------------------------------------
// 3. Extreme option stacking
// ---------------------------------------------------------------------------

void TestCodecMatrix::extremeStack_softwareAllFeatures() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap opts = extremeOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 dir.filePath(QStringLiteral("extreme_soft.mp4")));
  const QStringList args = m_service->buildTranscodeArgs(opts);
  QVERIFY(args.contains(QStringLiteral("-vf")));
  QVERIFY(args.contains(QStringLiteral("-af")));

  // No duplicated singleton output options are allowed.
  for (const QString &key : {QStringLiteral("-c:v"), QStringLiteral("-c:a"),
                             QStringLiteral("-vf"), QStringLiteral("-af"),
                             QStringLiteral("-ss"), QStringLiteral("-t"),
                             QStringLiteral("-r"), QStringLiteral("-pix_fmt"),
                             QStringLiteral("-movflags"), QStringLiteral("-map_metadata")}) {
    QVERIFY2(countArg(args, key) <= 1,
             qPrintable(QStringLiteral("duplicate option %1 in: %2")
                            .arg(key, oneLine(shellJoin(args), 600))));
  }

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
  QVERIFY2(result.ok(), qPrintable(QStringLiteral("extreme software stack failed: %1\ncmd: %2")
                                       .arg(stderrSummary(result),
                                            oneLine(shellJoin(args), 800))));
  const QString output = opts.value("outputPath").toString();
  QVERIFY(QFileInfo(output).size() > 0);
  const MediaInfo info = parseProbe(output);
  QVERIFY2(info.parsed, "ffprobe could not parse the extreme software output");
  QCOMPARE(info.video.value("width").toInt(), 320);
  QCOMPARE(info.video.value("height").toInt(), 320);
  QCOMPARE(info.audio.value("codec_name").toString(), QStringLiteral("aac"));
  const double duration = formatDuration(info);
  QVERIFY2(duration > 0.8 && duration < 1.3,
           qPrintable(QStringLiteral("trimmed duration should be ~1s, got %1").arg(duration)));
  QCOMPARE(info.format.value("tags").toObject().value("title").toString(),
           QStringLiteral("Extreme"));
  QVERIFY2(decodesCleanly(output), "extreme software output contains decode errors");
  qInfo().noquote() << QStringLiteral("extreme software output pix_fmt=%1")
                           .arg(info.video.value("pix_fmt").toString());
}

void TestCodecMatrix::extremeStack_vaapiAllFeatures() {
  if (!m_service->hwEncoders().contains(QStringLiteral("h264_vaapi")))
    QSKIP("No usable VA-API H.264 encoder");

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap opts = extremeOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 dir.filePath(QStringLiteral("extreme_vaapi.mp4")));
  opts["useHwAccel"] = true;
  // The UI exposes these for hardware encoding as well; verify they are either
  // applied or (as the report notes) silently dropped.
  opts["preset"] = QStringLiteral("fast");
  opts["pixFmt"] = QStringLiteral("yuv420p10le");

  const QStringList args = m_service->buildTranscodeArgs(opts);
  QCOMPARE(argValue(args, QStringLiteral("-c:v")), QStringLiteral("h264_vaapi"));
  QVERIFY2(!args.contains(QStringLiteral("-preset")),
           "VA-API unexpectedly started using -preset; report needs an update");
  QVERIFY2(!args.contains(QStringLiteral("-pix_fmt")),
           "VA-API unexpectedly started using -pix_fmt; report needs an update");

  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
  QVERIFY2(result.ok(), qPrintable(QStringLiteral("extreme VA-API stack failed: %1\ncmd: %2")
                                       .arg(stderrSummary(result),
                                            oneLine(shellJoin(args), 800))));
  const QString output = opts.value("outputPath").toString();
  const MediaInfo info = parseProbe(output);
  QVERIFY(info.parsed);
  QCOMPARE(info.video.value("codec_name").toString(), QStringLiteral("h264"));
  QCOMPARE(info.video.value("pix_fmt").toString(), QStringLiteral("yuv420p"));
  QCOMPARE(info.video.value("width").toInt(), 320);
  QCOMPARE(info.video.value("height").toInt(), 320);
  QCOMPARE(info.audio.value("codec_name").toString(), QStringLiteral("aac"));
  QCOMPARE(info.format.value("tags").toObject().value("title").toString(),
           QStringLiteral("Extreme"));
  QVERIFY2(decodesCleanly(output), "extreme VA-API output contains decode errors");
}

void TestCodecMatrix::extremeStack_vaapiOddCropWithoutScale() {
  if (!m_service->hwEncoders().contains(QStringLiteral("h264_vaapi")))
    QSKIP("No usable VA-API H.264 encoder");

  // Same extreme stack, but the odd crop is *not* followed by scale/pad.  The
  // UI allows arbitrary crop sizes; h264_vaapi has a 128x128 minimum and pads
  // odd sizes to 16-pixel alignment, so this must either be rejected up-front
  // or fall back to software instead of failing the task.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap opts = extremeOpts(FFChanTest::fixturePath(QStringLiteral("sample_h264.mp4")),
                                 dir.filePath(QStringLiteral("extreme_odd.mp4")));
  opts["useHwAccel"] = true;
  opts.remove(QStringLiteral("width"));
  opts.remove(QStringLiteral("height"));
  opts.remove(QStringLiteral("aspectMode"));
  opts.remove(QStringLiteral("padColor"));
  opts["cropW"] = 101;
  opts["cropH"] = 101;

  const QStringList args = m_service->buildTranscodeArgs(opts);
  const auto result = FFChanTest::runProcess(FFChanTest::ffmpegBin(), args, 120000);
  QVERIFY2(result.ok(),
           qPrintable(QStringLiteral(
                          "extreme stack with a 101x101 crop failed on h264_vaapi. "
                          "UI crop accepts any integer (qml/pages/ConvertPage.qml:2123-2124) "
                          "and hardware encoding is on by default. stderr: %1\ncmd: %2")
                          .arg(stderrSummary(result), oneLine(shellJoin(args), 800))));
}

QTEST_MAIN(TestCodecMatrix)
#include "tst_codec_matrix.moc"
