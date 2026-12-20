#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>
#include <cmath>

namespace FFChan {

using namespace ffmpeg;

QStringList FFmpegService::buildExtractFrameArgs(const QString &inputPath, const QString &outputPath,
                                                 double timestampSec, int width, int height, const QString &scaleAlgo,
                                                 int quality) const {
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};
  QStringList args;
  args << QStringLiteral("-y");
  if (timestampSec > 0.0) {
    args << QStringLiteral("-ss") << QString::number(timestampSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath << QStringLiteral("-frames:v") << QStringLiteral("1");

  if (width > 0 || height > 0) {
    const QString algo = sanitizeScaleAlgo(scaleAlgo);
    const int w = width > 0 ? width : -1;
    const int h = height > 0 ? height : -1;
    args << QStringLiteral("-vf") << QStringLiteral("scale=%1:%2:flags=%3").arg(w).arg(h).arg(algo);
  }

  const QString ext = QFileInfo(outputPath).suffix().toLower();
  if (ext == "webp") {
    args << QStringLiteral("-quality") << QString::number(qBound(1, quality, 100));
  } else if (ext == "jpg" || ext == "jpeg" || ext == "jfif") {
    int qscale = qBound(2, 31 - (qBound(1, quality, 100) * 29) / 100, 31);
    args << QStringLiteral("-q:v") << QString::number(qscale);
  }

  args << outputPath;
  return args;
}

QStringList FFmpegService::buildBatchFramesArgs(const QString &inputPath, const QString &outputDir,
                                                const QString &prefix, const QString &format, double fps,
                                                double startSec, double endSec, int width, int height,
                                                const QString &scaleAlgo) const {
  if (inputPath.isEmpty() || outputDir.isEmpty())
    return {};
  if (endSec > 0.0 && endSec <= startSec)
    return {};
  QStringList args;
  args << QStringLiteral("-y");
  if (startSec > 0.0) {
    args << QStringLiteral("-ss") << QString::number(startSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath;
  if (endSec > startSec && endSec > 0.0) {
    args << QStringLiteral("-t") << QString::number(endSec - startSec, 'f', 3);
  }

  QStringList vfilters;
  if (fps > 0.0) {
    vfilters << QStringLiteral("fps=%1").arg(fps, 0, 'f', 3);
  }
  if (width > 0 || height > 0) {
    const QString algo = sanitizeScaleAlgo(scaleAlgo);
    const int w = width > 0 ? width : -1;
    const int h = height > 0 ? height : -1;
    vfilters << QStringLiteral("scale=%1:%2:flags=%3").arg(w).arg(h).arg(algo);
  }
  if (!vfilters.isEmpty()) {
    args << QStringLiteral("-vf") << vfilters.join(',');
  }

  QString cleanExt = format.isEmpty() ? QStringLiteral("png") : format.toLower();
  cleanExt.remove(QRegularExpression(QStringLiteral("[^a-z0-9]")));
  if (cleanExt.isEmpty())
    cleanExt = QStringLiteral("png");
  // The prefix becomes an image2 output template: `%` is a printf directive and
  // separators/`..` could write outside outputDir.  Fold everything unsafe to
  // `_` and verify the resolved template really stays inside outputDir.
  const QString cleanPrefix = sanitizeBatchPrefix(prefix);
  const QString outputDirPath = QDir(outputDir).absolutePath();
  QString pattern = QDir(outputDirPath).filePath(QStringLiteral("%1_%04d.%2").arg(cleanPrefix, cleanExt));
  if (!QDir::cleanPath(pattern).startsWith(QDir::cleanPath(outputDirPath) + QLatin1Char('/'))) {
    pattern = QDir(outputDirPath).filePath(QStringLiteral("frame_%04d.%1").arg(cleanExt));
  }
  args << pattern;
  return args;
}

QStringList FFmpegService::buildGifArgs(const QString &inputPath, const QString &outputPath, double startSec,
                                        double endSec, int fps, int width, const QString &scaleAlgo) const {
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};
  if (endSec > 0.0 && endSec <= startSec)
    return {};
  QStringList args;
  args << QStringLiteral("-y");
  if (startSec > 0.0) {
    args << QStringLiteral("-ss") << QString::number(startSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath;
  if (endSec > startSec && endSec > 0.0) {
    args << QStringLiteral("-t") << QString::number(endSec - startSec, 'f', 3);
  }

  const int safeFps = qBound(1, fps, 60);
  const QString algo = sanitizeScaleAlgo(scaleAlgo);
  QString chain = QStringLiteral("fps=%1").arg(safeFps);
  if (width > 0) {
    chain += QStringLiteral(",scale=%1:-1:flags=%2").arg(width).arg(algo);
  }
  const QString filterComplex =
      QStringLiteral("%1,split[s0][s1];[s0]palettegen=stats_mode=diff[p];[s1][p]paletteuse=dither=bayer:bayer_scale=3")
          .arg(chain);

  args << QStringLiteral("-vf") << filterComplex << outputPath;
  return args;
}

QString FFmpegService::formatCommand(const QStringList &arguments) const {
  QStringList parts;
  parts << shellQuoteArgument(ffmpegPath());
  for (const QString &arg : arguments) {
    // The encode itself always goes through QProcess with an argument list, so
    // this text is only for display/copy — it must still be safe to paste into
    // a shell (quotes, `$(...)`, backticks and `scale='…'` graphs included).
    parts << shellQuoteArgument(arg);
  }
  return parts.join(QLatin1Char(' '));
}

QString FFmpegService::suggestOutputPath(const QString &inputPath, const QString &extension,
                                         const QString &suffix) const {
  if (inputPath.isEmpty())
    return QString();
  QFileInfo info(inputPath);
  QString cleanExt = extension.startsWith('.') ? extension.mid(1) : extension;
  return info.dir().filePath(QStringLiteral("%1%2.%3").arg(info.completeBaseName(), suffix, cleanExt));
}

QString FFmpegService::formatTime(double seconds) const {
  if (!std::isfinite(seconds) || seconds < 0.0)
    seconds = 0.0;
  seconds = qMin(seconds, 35999999.0);
  const qint64 totalMs = qRound64(seconds * 1000.0);
  const qint64 hrs = totalMs / 3600000;
  const qint64 mins = (totalMs % 3600000) / 60000;
  const qint64 secs = (totalMs % 60000) / 1000;
  const qint64 tenths = (totalMs % 1000) / 100;
  if (hrs > 0) {
    return QStringLiteral("%1:%2:%3.%4")
        .arg(hrs, 2, 10, QLatin1Char('0'))
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'))
        .arg(tenths);
  }
  return QStringLiteral("%1:%2.%3").arg(mins, 2, 10, QLatin1Char('0')).arg(secs, 2, 10, QLatin1Char('0')).arg(tenths);
}

} // namespace FFChan
