#include "Sysfetch.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QMutex>
#include <QPalette>
#include <QSettings>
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

#if !defined(Q_OS_WIN) && !defined(Q_OS_MAC)
namespace {
QString runGsettings(const QStringList &args) {
  QProcess p;
  p.start("gsettings", args);
  if (!p.waitForFinished(300)) {
    p.kill();
    return QString();
  }
  QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
  out.remove('\'');
  return out;
}

// Read "@define-color <name> #rrggbb;" from the user's GTK css files.
QColor gtkDefinedColor(const QStringList &names) {
  const QString cfg = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  for (const QString &rel : {QStringLiteral("gtk-4.0/gtk.css"), QStringLiteral("gtk-3.0/gtk.css"),
                             QStringLiteral("gtk-4.0/colors.css"), QStringLiteral("gtk-3.0/colors.css")}) {
    QFile f(cfg + "/" + rel);
    if (!f.open(QIODevice::ReadOnly))
      continue;
    const QString text = QString::fromUtf8(f.readAll());
    for (const QString &name : names) {
      const QRegularExpression re("@define-color\\s+" + name + "\\s+(#[0-9a-fA-F]{6})");
      const QRegularExpressionMatch m = re.match(text);
      if (m.hasMatch())
        return QColor(m.captured(1));
    }
  }
  return QColor();
}

// "dark" / "light" / "" from GTK-based desktops (XFCE, Cinnamon, MATE, LXQt, Budgie...).
QString gtkThemeMode() {
  const QString env = qEnvironmentVariable("GTK_THEME");
  if (!env.isEmpty())
    return env.contains("dark", Qt::CaseInsensitive) ? "dark" : "light";

  for (const QStringList &a : {QStringList{"get", "org.gnome.desktop.interface", "gtk-theme"},
                               QStringList{"get", "org.cinnamon.desktop.interface", "gtk-theme"},
                               QStringList{"get", "org.mate.interface", "gtk-theme"}}) {
    const QString theme = runGsettings(a);
    if (!theme.isEmpty())
      return theme.contains("dark", Qt::CaseInsensitive) ? "dark" : "light";
  }

  const QString cfg = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  for (const QString &rel : {QStringLiteral("gtk-4.0/settings.ini"), QStringLiteral("gtk-3.0/settings.ini")}) {
    const QString path = cfg + "/" + rel;
    if (!QFile::exists(path))
      continue;
    QSettings ini(path, QSettings::IniFormat);
    const QVariant pref = ini.value("Settings/gtk-application-prefer-dark-theme");
    if (pref.isValid())
      return pref.toString() == "1" || pref.toString().toLower() == "true" ? "dark" : "light";
    const QString theme = ini.value("Settings/gtk-theme-name").toString();
    if (!theme.isEmpty())
      return theme.contains("dark", Qt::CaseInsensitive) ? "dark" : "light";
  }
  return QString();
}

QColor gnomeAccent() {
  static const QHash<QString, QString> map = {{"blue", "#3584e4"},   {"teal", "#2190a4"},   {"green", "#3a944a"},
                                              {"yellow", "#c88800"}, {"orange", "#ed5b00"}, {"red", "#e62d42"},
                                              {"pink", "#d56199"},   {"purple", "#9141ac"}, {"slate", "#6f8396"}};
  const QString name = runGsettings({"get", "org.gnome.desktop.interface", "accent-color"});
  return map.contains(name) ? QColor(map.value(name)) : QColor();
}
} // namespace
#endif

QColor Sysfetch::getSystemThemeColor() const {
#if defined(Q_OS_WIN)
  // Qt 6.6+ reads the real Windows accent color through the platform theme.
  if (QGuiApplication::instance()) {
    const QColor accent = QGuiApplication::palette().color(QPalette::Accent);
    if (accent.isValid())
      return accent;
  }
  // Registry fallback: AccentColorMenu is stored as 0xAABBGGRR.
  QSettings reg("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                QSettings::NativeFormat);
  QVariant v = reg.value("AccentColorMenu");
  if (v.isValid()) {
    const quint32 val = v.toUInt();
    return QColor(val & 0xFF, (val >> 8) & 0xFF, (val >> 16) & 0xFF);
  }
  // Older Windows (7/8): DWM frame color, stored as 0xAARRGGBB.
  QSettings dwm("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\DWM", QSettings::NativeFormat);
  v = dwm.value("ColorizationColor");
  if (v.isValid()) {
    const quint32 val = v.toUInt();
    return QColor((val >> 16) & 0xFF, (val >> 8) & 0xFF, val & 0xFF);
  }
  if (QGuiApplication::instance()) {
    return QGuiApplication::palette().color(QPalette::Highlight);
  }
#elif defined(Q_OS_MAC)
  // macOS: try to read accent color via `defaults` and map common values; otherwise use palette
  QProcess p;
  p.start("defaults", QStringList() << "read" << "-g" << "AppleAccentColor");
  if (p.waitForFinished(200)) {
    QByteArray out = p.readAllStandardOutput().trimmed();
    bool ok = false;
    int code = out.toInt(&ok);
    if (ok) {
      // map a few common accent codes to colors (best-effort)
      switch (code) {
      case 0:
        return QColor("#0A84FF"); // blue
      case 1:
        return QColor("#FF453A"); // red
      case 2:
        return QColor("#32D74B"); // green
      case 3:
        return QColor("#FFD60A"); // yellow
      case 4:
        return QColor("#BF5AF2"); // purple
      case 6:
        return QColor("#FF9F0A"); // orange
      default:
        break;
      }
    }
  }
  if (QGuiApplication::instance())
    return QGuiApplication::palette().color(QPalette::Highlight);
#else
  // Linux and others: kdeglobals AccentColor (Plasma) -> platform accent -> Selection color -> palette
  const auto readKde = [](const QString &key) -> QColor {
    const QString kde = QStandardPaths::locate(QStandardPaths::GenericConfigLocation, "kdeglobals");
    if (kde.isEmpty())
      return QColor();
    QSettings ini(kde, QSettings::IniFormat);
    const QStringList rgb = ini.value(key).toStringList();
    if (rgb.size() < 3)
      return QColor();
    return QColor(rgb[0].trimmed().toInt(), rgb[1].trimmed().toInt(), rgb[2].trimmed().toInt());
  };
  {
    const QColor c = readKde(QStringLiteral("AccentColor"));
    if (c.isValid())
      return c;
  }
  if (QGuiApplication::instance()) {
    const QColor accent = QGuiApplication::palette().color(QPalette::Accent);
    if (accent.isValid() && accent.name() != QLatin1String("#308cc6"))
      return accent;
  }
  {
    const QColor c = gnomeAccent();
    if (c.isValid())
      return c;
  }
  {
    const QColor c = gtkDefinedColor({QStringLiteral("accent_bg_color"), QStringLiteral("accent_color"),
                                      QStringLiteral("theme_selected_bg_color"), QStringLiteral("selected_bg_color")});
    if (c.isValid())
      return c;
  }
  {
    const QColor c = readKde(QStringLiteral("Colors:Selection/BackgroundNormal"));
    if (c.isValid())
      return c;
  }
  if (QGuiApplication::instance()) {
    return QGuiApplication::palette().color(QPalette::Highlight);
  }
#endif

  return QColor("#39c5bb"); // fallback
}

QString Sysfetch::getSystemLanguage() const {
  QStringList available;
  // gather translations available in resource :/translations
  QDir qresDir(":/translations");
  for (const QString &fname : qresDir.entryList(QStringList() << "*.json", QDir::Files)) {
    QString base = QFileInfo(fname).baseName();
    available << base;
  }

#if defined(Q_OS_LINUX)
  QByteArray langEnv = qgetenv("LANG");
  QString loc = QString::fromUtf8(langEnv).split('.').first();
  if (loc.isEmpty())
    loc = QLocale::system().name();
#else
  QString loc = QLocale::system().name();
#endif

  // Try exact match (e.g., zh_CN), then language-only (zh)
  if (available.contains(loc))
    return loc;
  QString langOnly = loc.split('_').first();
  for (const QString &a : available) {
    if (a.startsWith(langOnly))
      return a;
  }

  // fallback to en if present, otherwise first available or empty
  if (available.contains("en"))
    return QStringLiteral("en");
  if (!available.isEmpty())
    return available.first();
  return QStringLiteral("en");
}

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

QString Sysfetch::openFile(const QString &filter) const {
  QString start = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QFileDialog::getOpenFileName(nullptr, QString(), start, filter);
}

QString Sysfetch::openFile(const QString &filter, const QString &title) const {
  QString start = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QFileDialog::getOpenFileName(nullptr, title, start, filter);
}

QString Sysfetch::openFile(const QString &filter, const QString &title, const QString &defaultPath) const {
  QString start = defaultPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation) : defaultPath;
  return QFileDialog::getOpenFileName(nullptr, title, start, filter);
}

QStringList Sysfetch::openFiles(const QString &filter, const QString &title, const QString &defaultPath) const {
  QString start = defaultPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation) : defaultPath;
  return QFileDialog::getOpenFileNames(nullptr, title, start, filter);
}

QString Sysfetch::openFolder(const QString &filter) const {
  Q_UNUSED(filter);
  QString start = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QFileDialog::getExistingDirectory(nullptr, QString(), start);
}

QString Sysfetch::openFolder(const QString &filter, const QString &title) const {
  Q_UNUSED(filter);
  QString start = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QFileDialog::getExistingDirectory(nullptr, title, start);
}

QString Sysfetch::openFolder(const QString &filter, const QString &title, const QString &defaultPath) const {
  Q_UNUSED(filter);
  QString start = defaultPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation) : defaultPath;
  return QFileDialog::getExistingDirectory(nullptr, title, start);
}

QString Sysfetch::saveFile(const QString &filter, const QString &title, const QString &defaultPath) const {
  QString start = defaultPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation) : defaultPath;
  return QFileDialog::getSaveFileName(nullptr, title, start, filter);
}

QString Sysfetch::picturesDir() const {
  QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
  if (dir.isEmpty())
    dir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return dir;
}

QString Sysfetch::getSystemThemeMode() const {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
  if (QGuiApplication::instance() && QGuiApplication::styleHints()) {
    switch (QGuiApplication::styleHints()->colorScheme()) {
    case Qt::ColorScheme::Dark:
      return QStringLiteral("dark");
    case Qt::ColorScheme::Light:
      return QStringLiteral("light");
    case Qt::ColorScheme::Unknown:
      break;
    }
  }
#endif

#if defined(Q_OS_WIN)
  // Windows: read AppsUseLightTheme from Registry
  QSettings reg("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                QSettings::NativeFormat);
  QVariant v = reg.value("AppsUseLightTheme");
  if (v.isValid()) {
    bool isLight = v.toInt() != 0;
    return isLight ? QStringLiteral("light") : QStringLiteral("dark");
  }
#elif defined(Q_OS_MAC)
  // macOS: use `defaults read -g AppleInterfaceStyle`
  QProcess p;
  p.start("defaults", QStringList() << "read" << "-g" << "AppleInterfaceStyle");
  if (p.waitForFinished(200)) {
    QByteArray out = p.readAllStandardOutput().trimmed();
    if (out == "Dark")
      return QStringLiteral("dark");
    return QStringLiteral("light");
  }
  return QStringLiteral("light"); // fallback
#else
  // Linux: try GNOME setting first (best-effort)
  {
    QProcess p;
    p.start("gsettings", QStringList() << "get" << "org.gnome.desktop.interface" << "color-scheme");
    if (p.waitForFinished(200)) {
      const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
      if (out.contains("prefer-dark"))
        return QStringLiteral("dark");
      if (out.contains("default"))
        return QStringLiteral("light");
    }
  }

  // Other GTK-based desktops (XFCE, Cinnamon, MATE, ...)
  {
    const QString m = gtkThemeMode();
    if (!m.isEmpty())
      return m;
  }

  // Fallback: palette heuristic (may be wrong for some themes)
  if (QGuiApplication::instance()) {
    const QColor bg = QGuiApplication::palette().color(QPalette::Window);
    const int brightness = (bg.red() + bg.green() + bg.blue()) / 3;
    return (brightness < 128) ? QStringLiteral("dark") : QStringLiteral("light");
  }
#endif
  return QStringLiteral("auto"); // fallback
}

QString Sysfetch::urlToLocalPath(const QUrl &url) const {
  if (url.isLocalFile()) {
    return QDir::fromNativeSeparators(url.toLocalFile());
  }
  const QString s = url.toString();
  if (s.startsWith(QStringLiteral("file://"))) {
    return QDir::fromNativeSeparators(QUrl(s).toLocalFile());
  }
  return QDir::fromNativeSeparators(s);
}

QUrl Sysfetch::localPathToUrl(const QString &path) const {
  if (path.isEmpty())
    return QUrl();
  return QUrl::fromLocalFile(QDir::fromNativeSeparators(path));
}

QString Sysfetch::fileName(const QString &path) const { return QFileInfo(path).fileName(); }

QString Sysfetch::baseName(const QString &path) const { return QFileInfo(path).completeBaseName(); }

QString Sysfetch::dirPath(const QString &path) const {
  return QDir::fromNativeSeparators(QFileInfo(path).absolutePath());
}

QString Sysfetch::fileExtension(const QString &path) const { return QFileInfo(path).suffix().toLower(); }

QString Sysfetch::joinPath(const QString &dir, const QString &file) const {
  if (dir.isEmpty())
    return file;
  return QDir::fromNativeSeparators(QDir(dir).filePath(file));
}

bool Sysfetch::isValidRegex(const QString &pattern) const {
  if (pattern.isEmpty())
    return true;
  return QRegularExpression(pattern).isValid();
}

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

QString Sysfetch::suggestOutputPath(const QString &inputPath, const QString &extension,
                                    const QString &outputDir) const {
  if (inputPath.isEmpty())
    return QString();
  const QFileInfo fi(inputPath);
  const QString dir = outputDir.isEmpty() ? fi.absolutePath() : outputDir;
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

bool Sysfetch::deleteFile(const QString &path) const {
  if (path.isEmpty())
    return false;
  // Never move a whole directory (batch frame output, arbitrary user folder)
  // to the recycle bin: only individual files may be deleted here.
  const QFileInfo info(path);
  if (info.exists() && info.isDir()) {
    qWarning() << "Sysfetch: refusing to delete directory" << path;
    return false;
  }
  QFile f(path);
  if (f.exists()) {
    // Prefer the recycle bin so deletions are recoverable.
    if (QFile::moveToTrash(path))
      return true;
    return f.remove();
  }

  // Multi-page image export (<base>_p01.<ext>, <base>_p02.<ext>, ...): delete all pages together
  const QString ext = info.suffix();
  if (!ext.isEmpty() && info.dir().exists()) {
    const QString base = info.completeBaseName();
    const QString pattern = QStringLiteral("%1_p*.%2").arg(base, ext);
    const QStringList matches = info.dir().entryList(QStringList() << pattern, QDir::Files);
    static const QRegularExpression pageSuffixRe(QStringLiteral("_p\\d+$"));
    QStringList targets;
    for (const QString &name : matches) {
      const QFileInfo mi(info.dir().filePath(name));
      const QString stem = mi.completeBaseName();
      if (!stem.startsWith(base) || !pageSuffixRe.match(stem.mid(base.size())).hasMatch()) {
        continue;
      }
      targets << mi.absoluteFilePath();
    }
    // New shared sequence naming (<indexed stem>.<ext>, e.g. name_1.png, name_2.png).
    for (int n = 1; n <= 999; ++n) {
      const QString indexed = info.dir().filePath(QStringLiteral("%1.%2").arg(formatIndexedStem(base, n), ext));
      if (!QFileInfo::exists(indexed) || targets.contains(indexed))
        continue;
      targets << indexed;
    }
    if (targets.isEmpty())
      return true;
    bool allOk = true;
    for (const QString &fp : targets) {
      if (!QFile::moveToTrash(fp) && !QFile::remove(fp)) {
        allOk = false;
      }
    }
    return allOk;
  }
  return true;
}

bool Sysfetch::pathExists(const QString &path) const { return !path.isEmpty() && QFileInfo::exists(path); }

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

bool Sysfetch::openInDefaultApp(const QString &path) const {
  const QString resolved = resolveOutputPath(path);
  if (resolved.isEmpty())
    return false;
  return QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(resolved).absoluteFilePath()));
}

bool Sysfetch::copyToClipboard(const QString &text) const {
  QClipboard *clipboard = QGuiApplication::clipboard();
  if (!clipboard)
    return false;
  clipboard->setText(text);
  return true;
}

void Sysfetch::disableStyleTextContextMenu(QObject *editor) const {
  if (!editor)
    return;
  for (QObject *child : editor->children()) {
    const QByteArray className(child->metaObject()->className());
    if (!className.contains("QQuickContextMenu"))
      continue;
    child->setProperty("menu", QVariant::fromValue<QObject *>(nullptr));
  }
}

bool Sysfetch::revealInFileManager(const QString &path) const {
  if (path.isEmpty())
    return false;
  const QString resolved = resolveOutputPath(path);
  QFileInfo info(resolved.isEmpty() ? path : resolved);
  if (!info.exists()) {
    // Fallback: open parent directory if file doesn't exist yet
    if (info.dir().exists()) {
      return QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
    }
    return false;
  }

  const QString absPath = info.absoluteFilePath();
#if defined(Q_OS_WIN)
  const QString nativePath = QDir::toNativeSeparators(absPath);
  if (info.isDir()) {
    return QProcess::startDetached(QStringLiteral("explorer.exe"), QStringList() << nativePath);
  }
  return QProcess::startDetached(QStringLiteral("explorer.exe"), QStringList()
                                                                     << QStringLiteral("/select,") + nativePath);
#elif defined(Q_OS_MAC)
  if (info.isDir()) {
    return QProcess::startDetached(QStringLiteral("open"), QStringList() << absPath);
  }
  return QProcess::startDetached(QStringLiteral("open"), QStringList() << QStringLiteral("-R") << absPath);
#else
  if (!info.isDir()) {
    // Try FreeDesktop FileManager1 DBus interface to highlight exact file (Dolphin/Nautilus/Thunar)
    const QString fileUri = QUrl::fromLocalFile(absPath).toString();
    if (QProcess::startDetached(
            QStringLiteral("dbus-send"),
            QStringList() << QStringLiteral("--session") << QStringLiteral("--dest=org.freedesktop.FileManager1")
                          << QStringLiteral("--type=method_call") << QStringLiteral("/org/freedesktop/FileManager1")
                          << QStringLiteral("org.freedesktop.FileManager1.ShowItems")
                          << QStringLiteral("array:string:%1").arg(fileUri) << QStringLiteral("string:"))) {
      return true;
    }
  }
  return QDesktopServices::openUrl(QUrl::fromLocalFile(info.isDir() ? absPath : info.absolutePath()));
#endif
}

} // namespace FFChan
