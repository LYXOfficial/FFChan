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

// Replace the {n} / {n:03d} tokens with the (optionally zero-padded) index.
QString expandIndexToken(const QString &replacement, int index) {
  static const QRegularExpression tokenRe(QStringLiteral("\\{n(?::0([0-9]+)d)?\\}"));
  QString out;
  int last = 0;
  QRegularExpressionMatchIterator it = tokenRe.globalMatch(replacement);
  while (it.hasNext()) {
    const QRegularExpressionMatch m = it.next();
    out += replacement.mid(last, m.capturedStart() - last);
    if (m.captured(1).isEmpty()) {
      out += QString::number(index);
    } else {
      const int width = qBound(1, m.captured(1).toInt(), 12);
      out += QString::number(index).rightJustified(width, QLatin1Char('0'));
    }
    last = m.capturedEnd();
  }
  out += replacement.mid(last);
  return out;
}

} // namespace

QString Sysfetch::formatIndexedStem(const QString &stem, int index) const {
  const QString safeStem = stem.isEmpty() ? QStringLiteral("output") : stem;
  const int safeIndex = index > 0 ? index : 1;
  const QString suffix = QStringLiteral("_%1").arg(safeIndex);

  const QString savedPattern = getSetting(QStringLiteral("output/index-regex"));
  const QString savedReplace = getSetting(QStringLiteral("output/index-replace"));
  const QString pattern = savedPattern.isEmpty() ? QStringLiteral("(.+)") : savedPattern;
  const QString replacement = savedReplace.isEmpty() ? QStringLiteral("\\1_{n}") : savedReplace;

  QString out = safeStem;
  const QRegularExpression re(pattern);
  if (re.isValid()) {
    out.replace(re, expandIndexToken(replacement, safeIndex));
  } else {
    out = safeStem + suffix;
  }
  // Never let a replacement escape the target directory.
  out.remove(QLatin1Char('/'));
  out.remove(QLatin1Char('\\'));
  out = out.trimmed();
  return out.isEmpty() ? (safeStem + suffix) : out;
}

QString Sysfetch::previewIndexedStem(const QString &stem, int index) const { return formatIndexedStem(stem, index); }

QString Sysfetch::formatOutputStem(const QString &baseName, const QString &pattern, const QString &replacement) const {
  if (baseName.isEmpty())
    return QStringLiteral("output");
  const QString savedPat = getSetting("output/name-regex");
  const QString savedRep = getSetting("output/name-replace");
  const QString pat = !pattern.isEmpty() ? pattern : (savedPat.isEmpty() ? QStringLiteral("(.+)") : savedPat);
  const QString rep = !pattern.isEmpty() ? replacement : (savedRep.isEmpty() ? QStringLiteral("\\1_out") : savedRep);

  QString out = baseName;
  const QRegularExpression re(pat);
  if (re.isValid()) {
    out.replace(re, rep);
  } else {
    out = baseName + QStringLiteral("_out");
  }
  // Strip path separators so a bad replacement never escapes the target directory
  out.remove(QLatin1Char('/'));
  out.remove(QLatin1Char('\\'));
  out = out.trimmed();
  return out.isEmpty() ? (baseName + QStringLiteral("_out")) : out;
}

QString Sysfetch::defaultOutputDir(const QString &inputPath) const { return resolveOutputLocation(inputPath, true); }

QString Sysfetch::previewOutputDir(const QString &inputPath, const QString &locationOverride) const {
  return resolveOutputLocation(inputPath, false, locationOverride);
}

QString Sysfetch::resolveOutputLocation(const QString &inputPath, bool create,
                                         const QString &locationOverride) const {
  const QFileInfo fi(inputPath);
  const QString sourceDir = inputPath.isEmpty() ? QString() : fi.absolutePath();
  const QString raw = (locationOverride.isNull() ? getSetting(QStringLiteral("output/location"))
                                                 : locationOverride)
                          .trimmed();
  if (raw.isEmpty())
    return sourceDir;

  QString expanded = raw;
  if (expanded.startsWith(QLatin1Char('~')))
    expanded = QDir::homePath() + expanded.mid(1);

  const QString normalized = QDir::fromNativeSeparators(expanded);
#if defined(Q_OS_WIN)
  const bool absolute = normalized.startsWith(QLatin1Char('/')) || normalized.contains(QLatin1Char(':')) ||
                        QFileInfo(normalized).isAbsolute();
#else
  const bool absolute = normalized.startsWith(QLatin1Char('/'));
#endif
  if (absolute) {
    const QString dir = QDir::cleanPath(normalized);
    if (create)
      QDir().mkpath(dir);
    return dir;
  }

  if (sourceDir.isEmpty())
    return sourceDir;
  QStringList parts;
  for (const QString &part : normalized.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
    if (part == QLatin1String("."))
      continue;
    if (part == QLatin1String(".."))
      return sourceDir; // never climb out of the source folder
    parts << part;
  }
  if (parts.isEmpty())
    return sourceDir;
  const QString dir = QDir(sourceDir).filePath(parts.join(QLatin1Char('/')));
  if (create)
    QDir().mkpath(dir);
  return QDir::cleanPath(dir);
}

QString Sysfetch::suggestOutputPath(const QString &inputPath, const QString &extension,
                                    const QString &outputDir) const {
  if (inputPath.isEmpty())
    return QString();
  const QFileInfo fi(inputPath);
  const QString dir = outputDir.isEmpty() ? defaultOutputDir(inputPath) : outputDir;
  const QString ext = extension.startsWith(QLatin1Char('.')) ? extension.mid(1).toLower() : extension.toLower();
  QString stem = formatOutputStem(fi.completeBaseName());
  QString candidate =
      QDir::fromNativeSeparators(QDir(dir).filePath(ext.isEmpty() ? stem : (stem + QLatin1Char('.') + ext)));
  if (QString::compare(candidate, QDir::fromNativeSeparators(fi.absoluteFilePath()), Qt::CaseInsensitive) == 0) {
    stem += QStringLiteral("_out");
    candidate = QDir::fromNativeSeparators(QDir(dir).filePath(ext.isEmpty() ? stem : (stem + QLatin1Char('.') + ext)));
  }
  return candidate;
}
QString Sysfetch::resolveOutputPath(const QString &path) const {
  if (path.isEmpty())
    return QString();
  if (QFileInfo::exists(path))
    return path;
  const QFileInfo info(path);
  const QString ext = info.suffix();
  if (!ext.isEmpty()) {
    const QString base = info.completeBaseName();
    QString page01 = info.dir().filePath(QStringLiteral("%1_p01.%2").arg(base, ext));
    if (QFileInfo::exists(page01))
      return page01;
    // Shared sequence naming for multi-page exports.
    QString indexed01 = info.dir().filePath(QStringLiteral("%1.%2").arg(formatIndexedStem(base, 1), ext));
    if (QFileInfo::exists(indexed01))
      return indexed01;
  }
  return QString();
}

} // namespace FFChan
