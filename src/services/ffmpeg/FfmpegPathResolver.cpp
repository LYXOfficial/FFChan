#include "services/FFmpegService.h"
#ifndef FFCHAN_MOBILE
#include "app/Settings.h"
#include "core/AppPaths.h"
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace FFChan {

#ifdef FFCHAN_MOBILE
// Mobile has no PATH/system FFmpeg and no desktop settings. The platform entry
// point publishes the bundled executable locations here.
QString FFmpegService::bundledFfmpegPath() const {
  return qEnvironmentVariable("FFCHAN_MOBILE_FFMPEG");
}

QString FFmpegService::validatedConfiguredFfmpeg() const { return QString(); }

QString FFmpegService::ffmpegPath() const {
  const QString path = qEnvironmentVariable("FFCHAN_MOBILE_FFMPEG");
  return path.isEmpty() ? QStringLiteral("ffmpeg") : path;
}

QString FFmpegService::ffprobePath() const {
  const QString path = qEnvironmentVariable("FFCHAN_MOBILE_FFPROBE");
  return path.isEmpty() ? QStringLiteral("ffprobe") : path;
}
#else
QString FFmpegService::bundledFfmpegPath() const {
#if defined(Q_OS_WIN)
  const QString ffName = QStringLiteral("ffmpeg.exe");
#else
  const QString ffName = QStringLiteral("ffmpeg");
#endif
  const QString appDir = QCoreApplication::applicationDirPath();
  QStringList dirs{
      QDir(appDir).filePath(QStringLiteral("ffmpeg")),
      appDir,
      QDir(appDir).filePath(QStringLiteral("bin")),
      QDir(appDir).filePath(QStringLiteral("ffmpeg/bin")),
  };
  // Portable extras: an ffmpeg/ folder next to the .AppImage (or the AppImage
  // itself) lets users swap in their own build without repacking the image.
  const QString appImageDir = AppPaths::appImageDirectory();
  if (!appImageDir.isEmpty()) {
    dirs << QDir(appImageDir).filePath(QStringLiteral("ffmpeg")) << appImageDir;
  }
  for (const QString &dir : dirs) {
    const QString candidate = QDir(dir).filePath(ffName);
    const QFileInfo fi(candidate);
    if (fi.exists() && fi.isFile() &&
#if defined(Q_OS_WIN)
        true
#else
        fi.isExecutable()
#endif
    ) {
      return fi.absoluteFilePath();
    }
  }
  return QString();
}

QString FFmpegService::validatedConfiguredFfmpeg() const {
  const QString configured = getSetting(QStringLiteral("ffmpeg-path")).trimmed();
  if (configured.isEmpty())
    return QString();

  QString candidate = configured;
  // A bare command name is resolved through PATH, exactly like the OS would.
  if (!candidate.contains(QLatin1Char('/')) && !candidate.contains(QLatin1Char('\\'))) {
    candidate = QStandardPaths::findExecutable(candidate);
    if (candidate.isEmpty())
      return QString();
  }
  const QFileInfo info(candidate);
  if (!info.exists() || !info.isFile())
    return QString();
#if !defined(Q_OS_WIN)
  // On Windows executability is implied by the extension/writable ACL.
  if (!info.isExecutable())
    return QString();
#endif

  const QString canonical = info.canonicalFilePath();
  // `-version` is the canonical FFmpeg probe (`--version` is rejected with
  // exit code 8).  Cache the verdict by path+size+mtime so ffmpegPath() stays
  // cheap even though refreshVersion() consults it many times.
  const QString key = canonical + QLatin1Char('|') + QString::number(info.size()) + QLatin1Char('|') +
                      QString::number(info.lastModified().toMSecsSinceEpoch());
  if (key == m_configuredFfmpegProbeKey) {
    return m_configuredFfmpegProbeOk ? canonical : QString();
  }

  QProcess probe;
  probe.start(canonical, QStringList() << QStringLiteral("-version"));
  bool ok = probe.waitForFinished(1500) && probe.exitCode() == 0;
  if (ok) {
    ok = QString::fromUtf8(probe.readAllStandardOutput())
             .contains(QStringLiteral("ffmpeg version"), Qt::CaseInsensitive);
  }
  m_configuredFfmpegProbeKey = key;
  m_configuredFfmpegProbeOk = ok;
  return ok ? canonical : QString();
}

QString FFmpegService::ffmpegPath() const {
  // 1) An explicit user choice wins: picking a binary in the settings page (or
  //    installing one) is the single override for the bundled build — there is
  //    no separate "prefer bundled" switch anymore. A stale choice falls back
  //    instead of turning every probe and encode into a failure.
  if (getSetting(QStringLiteral("ffmpeg/user-choice"), QStringLiteral("false")) == QStringLiteral("true")) {
    const QString configured = validatedConfiguredFfmpeg();
    if (!configured.isEmpty())
      return configured;
  }
  // 2) The FFmpeg shipped with the app, when present.
  QString bundled = bundledFfmpegPath();
  if (!bundled.isEmpty())
    return bundled;
  // 3) Auto-detected / legacy configured path, then PATH.
  QString configured = validatedConfiguredFfmpeg();
  if (!configured.isEmpty())
    return configured;
  const QString found = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
  return found.isEmpty() ? QStringLiteral("ffmpeg") : found;
}

QString FFmpegService::ffprobePath() const {
  const QString ff = ffmpegPath();
  QFileInfo ffInfo(ff);
  if (ffInfo.isAbsolute()) {
    QString suffix = ffInfo.suffix();
    QString probeName = suffix.isEmpty() ? QStringLiteral("ffprobe") : QStringLiteral("ffprobe.%1").arg(suffix);
    QString candidate = ffInfo.dir().filePath(probeName);
    if (QFileInfo::exists(candidate)) {
      return candidate;
    }
  }
  // Bundled apps always ship ffprobe next to ffmpeg; use it even if the
  // configured path above is a bare command name.
  const QString bundled = bundledFfmpegPath();
  if (!bundled.isEmpty()) {
    const QFileInfo bi(bundled);
    const QString probeName =
        bi.suffix().isEmpty() ? QStringLiteral("ffprobe") : QStringLiteral("ffprobe.%1").arg(bi.suffix());
    const QString candidate = bi.dir().filePath(probeName);
    if (QFileInfo::exists(candidate))
      return candidate;
  }
  const QString found = QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
  return found.isEmpty() ? QStringLiteral("ffprobe") : found;
}
#endif

} // namespace FFChan
