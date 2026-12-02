// Shared helpers for FFChan's Qt Test binaries.
//
// Every test runs with FFCHAN_TEST_FIXTURES pointing at the generated media
// directory (see tests/fixtures/generate_fixtures.sh) and FFCHAN_SOURCE_DIR
// pointing at the repository root.
#pragma once

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

namespace FFChanTest {

inline QString sourceDir() {
  return QStringLiteral(FFCHAN_SOURCE_DIR);
}

inline QString fixturesDir() {
  const QString env = qEnvironmentVariable("FFCHAN_TEST_FIXTURES");
  if (!env.isEmpty()) return env;
  return QStringLiteral(FFCHAN_TEST_FIXTURES_DIR);
}

inline QString qmlDir() {
  return QStringLiteral(FFCHAN_TEST_QML_DIR);
}

inline QString fixturePath(const QString &name) {
  return QDir(fixturesDir()).filePath(name);
}

inline QString ffmpegBin() {
  const QString env = qEnvironmentVariable("FFCHAN_FFMPEG");
  if (!env.isEmpty()) return env;
  return QStringLiteral("ffmpeg");
}

inline QString ffprobeBin() {
  QString ff = ffmpegBin();
  if (ff.endsWith(QStringLiteral("ffmpeg"))) {
    return ff.left(ff.size() - 6) + QStringLiteral("ffprobe");
  }
  return QStringLiteral("ffprobe");
}

inline bool requireFixture(const QString &name) {
  const QString p = fixturePath(name);
  if (!QFileInfo::exists(p) || QFileInfo(p).size() == 0) {
    qWarning().noquote() << "Missing fixture:" << p
                         << "\nRun: make fixtures   (or ctest -R fixtures_setup)";
    return false;
  }
  return true;
}

struct ProcessResult {
  int exitCode = -1;
  bool finished = false;
  QByteArray out;
  QByteArray err;

  bool ok() const { return finished && exitCode == 0; }
  QString stderrText() const { return QString::fromUtf8(err); }
  QString stdoutText() const { return QString::fromUtf8(out); }
};

inline ProcessResult runProcess(const QString &program,
                                const QStringList &args,
                                int timeoutMs = 120000,
                                const QString &workingDir = QString()) {
  ProcessResult r;
  QProcess p;
  if (!workingDir.isEmpty()) p.setWorkingDirectory(workingDir);
  p.start(program, args);
  r.finished = p.waitForFinished(timeoutMs);
  if (!r.finished) {
    p.kill();
    p.waitForFinished(2000);
    return r;
  }
  r.exitCode = p.exitCode();
  r.out = p.readAllStandardOutput();
  r.err = p.readAllStandardError();
  return r;
}

// Runs ffprobe and returns its JSON output (empty on failure).
inline QByteArray probeJson(const QString &file, int timeoutMs = 30000) {
  const ProcessResult r = runProcess(
      ffprobeBin(),
      {QStringLiteral("-v"), QStringLiteral("error"),
       QStringLiteral("-print_format"), QStringLiteral("json"),
       QStringLiteral("-show_format"), QStringLiteral("-show_streams"), file},
      timeoutMs);
  return r.ok() ? r.out : QByteArray();
}

// A self-contained macOS-style "one video + one audio" source, generated with
// lavfi. Used by tests that must not depend on the checked-in fixtures.
inline bool generateTestClip(const QString &outPath,
                             int width = 320,
                             int height = 240,
                             double seconds = 2.0,
                             int fps = 30,
                             const QString &videoCodec = QStringLiteral("libx264"),
                             const QString &audioCodec = QStringLiteral("aac")) {
  const QString src =
      QStringLiteral("testsrc2=size=%1x%2:rate=%3:duration=%4")
          .arg(width)
          .arg(height)
          .arg(fps)
          .arg(seconds);
  const QString audio =
      QStringLiteral("sine=frequency=440:sample_rate=48000:duration=%1").arg(seconds);
  QStringList args{
      QStringLiteral("-y"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"),
      QStringLiteral("error"),
      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), src,
      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), audio,
      QStringLiteral("-c:v"), videoCodec};
  if (videoCodec == QStringLiteral("libx264"))
    args << QStringLiteral("-preset") << QStringLiteral("ultrafast");
  args << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
       << QStringLiteral("-c:a") << audioCodec
       << QStringLiteral("-shortest") << outPath;
  const ProcessResult r = runProcess(ffmpegBin(), args);
  return r.ok() && QFileInfo::exists(outPath) && QFileInfo(outPath).size() > 0;
}

// Duration (seconds) as reported by ffprobe, or -1 on failure.
inline double mediaDuration(const QString &file) {
  const QByteArray json = probeJson(file);
  if (json.isEmpty()) return -1.0;
  const int idx = json.indexOf("\"duration\"");
  if (idx < 0) return -1.0;
  int start = json.indexOf('"', idx + 10);
  int end = json.indexOf('"', start + 1);
  if (start < 0 || end < 0) return -1.0;
  return QString::fromUtf8(json.mid(start + 1, end - start - 1)).toDouble();
}

} // namespace FFChanTest
