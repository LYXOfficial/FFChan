#include "core/Sysfetch.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QMutex>
#include <QPalette>
#include <QProcessEnvironment>
#include <QProcess>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QLocale>
#include <QDirIterator>
#include <QDebug>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStyleHints>
#include <QFileDialog>
#include <QClipboard>
#include <QDesktopServices>
#include <QUrl>

namespace FFChan {

namespace {

// Strict filter for ffmpeg candidates: must be a regular executable file whose
// basename is exactly ffmpeg / ffmpeg.exe (case-insensitive on Windows). This
// keeps directories such as <app>/ffmpeg out of the wizard's path list.
bool isFfmpegExecutable(const QString &path) {
  const QFileInfo info(path);
  if (!info.exists() || !info.isFile() || !info.isExecutable())
    return false;
#if defined(Q_OS_WIN)
  return info.fileName().compare(QLatin1String("ffmpeg"), Qt::CaseInsensitive) == 0 ||
         info.fileName().compare(QLatin1String("ffmpeg.exe"), Qt::CaseInsensitive) == 0;
#else
  return info.fileName() == QLatin1String("ffmpeg");
#endif
}

} // namespace
QStringList Sysfetch::getFFmpegPath() const {
  QStringList results;
  // 0) FFmpeg shipped inside the application directory (portable builds).
#if defined(Q_OS_WIN)
  const QString ffName = QStringLiteral("ffmpeg.exe");
#else
  const QString ffName = QStringLiteral("ffmpeg");
#endif
  const QString appDir = QCoreApplication::applicationDirPath();
  QStringList bundledDirs{
      QDir(appDir).filePath(QStringLiteral("ffmpeg")),
      appDir,
      QDir(appDir).filePath(QStringLiteral("bin")),
      QDir(appDir).filePath(QStringLiteral("ffmpeg/bin")),
  };
#if defined(Q_OS_MAC)
  // Inside a .app bundle applicationDirPath() is Contents/MacOS, so a copy that
  // ships next to the bundle's resources (Contents/Resources/ffmpeg) has to be
  // addressed through .. and is preferred over anything found on PATH.
  bundledDirs << QDir(appDir).filePath(QStringLiteral("../Resources/ffmpeg"))
              << QDir(appDir).filePath(QStringLiteral("../Resources"));
#endif
  const QString appImageDir = AppPaths::appImageDirectory();
  if (!appImageDir.isEmpty()) {
    bundledDirs << QDir(appImageDir).filePath(QStringLiteral("ffmpeg")) << appImageDir;
  }
  for (const QString &dir : bundledDirs) {
    const QString candidate = QDir(dir).filePath(ffName);
    // A *directory* named "ffmpeg" (e.g. <app>/ffmpeg) must never be listed as
    // an executable, and only the exact ffmpeg/ffmpeg.exe basename qualifies.
    if (isFfmpegExecutable(candidate))
      results << candidate;
  }

  // 1) Use which/where to find candidates
#if defined(Q_OS_WIN)
  QProcess p;
  p.start("where", QStringList() << "ffmpeg");
  if (p.waitForFinished(500)) {
    QByteArray out = p.readAllStandardOutput();
    for (const QByteArray &line : out.split('\n')) {
      QString path = QString::fromLocal8Bit(line).trimmed();
      if (!path.isEmpty() && isFfmpegExecutable(path))
        results << path;
    }
  }
#else
  QProcess p;
  p.start("which", QStringList() << "-a" << "ffmpeg");
  if (p.waitForFinished(500)) {
    QByteArray out = p.readAllStandardOutput();
    for (const QByteArray &line : out.split('\n')) {
      QString path = QString::fromUtf8(line).trimmed();
      if (!path.isEmpty() && isFfmpegExecutable(path))
        results << path;
    }
  }
#endif

  // 2) Scan PATH directories
  QByteArray pathEnv = qgetenv("PATH");
#if defined(Q_OS_WIN)
  char sep = ';';
#else
  char sep = ':';
#endif
  QStringList paths = QString::fromUtf8(pathEnv).split(sep, Qt::SkipEmptyParts);
  for (const QString &dir : paths) {
    QFileInfo fi(dir);
    if (!fi.isDir())
      continue;
    QString ff = QDir(dir).filePath(ffName);
    if (isFfmpegExecutable(ff))
      results << ff;
  }

  // 3) Common locations
#if defined(Q_OS_WIN)
  QStringList commonWin = {QDir::fromNativeSeparators("C:/Program Files/ffmpeg/bin/ffmpeg.exe"),
                           QDir::fromNativeSeparators("C:/Program Files (x86)/ffmpeg/bin/ffmpeg.exe")};
  for (const QString &pth : commonWin)
    if (isFfmpegExecutable(pth))
      results << pth;
#else
  QStringList common = {"/usr/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/snap/bin/ffmpeg", "/opt/homebrew/bin/ffmpeg"};
  for (const QString &pth : common)
    if (isFfmpegExecutable(pth))
      results << pth;
#endif

  // Deduplicate by canonical path (falls back to the absolute path) while
  // preserving the bundled-first ordering.
  QStringList unique;
  QSet<QString> seen;
  for (const QString &r : results) {
    const QFileInfo info(r);
    QString key = info.canonicalFilePath();
    if (key.isEmpty())
      key = QDir::cleanPath(info.absoluteFilePath());
#if defined(Q_OS_WIN)
    key = key.toLower();
#endif
    if (key.isEmpty() || seen.contains(key))
      continue;
    seen.insert(key);
    unique << QDir::fromNativeSeparators(info.absoluteFilePath());
  }

  return unique;
}

bool Sysfetch::verifyFFmpeg(const QString &path) const {
  if (path.isEmpty())
    return false;

  QFileInfo fi(path);
  if (!fi.exists() || !fi.isFile())
    return false;

  // Cache by path + size + mtime: the settings page evaluates this binding on
  // every render and ffmpeg -version takes up to 2.5 s.
  struct CacheEntry {
    qint64 size = -1;
    qint64 mtime = -1;
    bool ok = false;
  };
  static QHash<QString, CacheEntry> cache;
  static QMutex cacheMutex;
  const QString cacheKey = fi.absoluteFilePath();
  const qint64 size = fi.size();
  const qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
  {
    QMutexLocker locker(&cacheMutex);
    const auto it = cache.constFind(cacheKey);
    if (it != cache.constEnd() && it->size == size && it->mtime == mtime) {
      return it->ok;
    }
  }

  QProcess p;
  // Ask ffmpeg to print its version info
  p.start(path, QStringList() << "-version");
  bool ok = false;
  if (p.waitForStarted(500) && p.waitForFinished(2000)) {
    const QByteArray out = p.readAllStandardOutput() + p.readAllStandardError();
    const QString s = QString::fromUtf8(out).toLower();
    // Basic heuristic: output contains "ffmpeg" or "ffmpeg version"
    ok = s.contains("ffmpeg");
  }
  {
    QMutexLocker locker(&cacheMutex);
    if (cache.size() > 64)
      cache.clear();
    cache.insert(cacheKey, CacheEntry{size, mtime, ok});
  }
  return ok;
}

} // namespace FFChan
