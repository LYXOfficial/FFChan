#include "core/Sysfetch.h"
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

bool g_initialPaletteCaptured = false;
QColor g_initialSystemAccent;
QColor g_initialSystemHighlight;

#if !defined(Q_OS_MAC)
QColor readInitialSystemAccent() {
  if (g_initialPaletteCaptured)
    return g_initialSystemAccent;
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
  if (QGuiApplication::instance())
    return QGuiApplication::palette().color(QPalette::Accent);
#endif
  return QColor();
}
#endif

QColor readInitialSystemHighlight() {
  if (g_initialPaletteCaptured)
    return g_initialSystemHighlight;
  if (QGuiApplication::instance())
    return QGuiApplication::palette().color(QPalette::Highlight);
  return QColor();
}

} // namespace

void Sysfetch::captureInitialSystemAppearance() {
  if (g_initialPaletteCaptured || !QGuiApplication::instance())
    return;
  const QPalette pal = QGuiApplication::palette();
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
  g_initialSystemAccent = pal.color(QPalette::Accent);
#endif
  g_initialSystemHighlight = pal.color(QPalette::Highlight);
  g_initialPaletteCaptured = true;
}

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
  // Read the live Windows accent color from HKCU first. Reading
  // QGuiApplication::palette().color(QPalette::Accent) after ThemeManager calls
  // QGuiApplication::setPalette() returns the app's own saved theme color
  // (e.g. pink) instead of the OS accent color.
  {
    // Windows 10/11 Explorer accent: stored as 0xAABBGGRR.
    QSettings reg("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                  QSettings::NativeFormat);
    const QVariant v = reg.value("AccentColorMenu");
    if (v.isValid()) {
      const quint32 val = v.toUInt();
      return QColor(val & 0xFF, (val >> 8) & 0xFF, (val >> 16) & 0xFF);
    }
  }
  {
    // Windows 10/11 DWM AccentColor is 0xAABBGGRR; legacy ColorizationColor is 0xAARRGGBB.
    QSettings dwm("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\DWM", QSettings::NativeFormat);
    const QVariant accentVal = dwm.value("AccentColor");
    if (accentVal.isValid()) {
      const quint32 val = accentVal.toUInt();
      return QColor(val & 0xFF, (val >> 8) & 0xFF, (val >> 16) & 0xFF);
    }
    const QVariant colorVal = dwm.value("ColorizationColor");
    if (colorVal.isValid()) {
      const quint32 val = colorVal.toUInt();
      return QColor((val >> 16) & 0xFF, (val >> 8) & 0xFF, val & 0xFF);
    }
  }
  if (const QColor accent = readInitialSystemAccent(); accent.isValid())
    return accent;
  if (const QColor hl = readInitialSystemHighlight(); hl.isValid())
    return hl;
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
  if (const QColor hl = readInitialSystemHighlight(); hl.isValid())
    return hl;
#else
  // Linux and others: Plasma reads kdeglobals first; non-KDE desktops skip
  // stale kdeglobals files so GNOME / GTK accent colors win cleanly.
  const bool kdeSession = !qEnvironmentVariableIsEmpty("KDE_FULL_SESSION") ||
                          qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"), Qt::CaseInsensitive);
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
  if (kdeSession) {
    const QColor c = readKde(QStringLiteral("AccentColor"));
    if (c.isValid())
      return c;
  }
  if (const QColor accent = readInitialSystemAccent();
      accent.isValid() && accent.name() != QLatin1String("#308cc6")) {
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
  if (!kdeSession) {
    const QColor c = readKde(QStringLiteral("AccentColor"));
    if (c.isValid())
      return c;
  }
  {
    const QColor c = readKde(QStringLiteral("Colors:Selection/BackgroundNormal"));
    if (c.isValid())
      return c;
  }
  if (const QColor hl = readInitialSystemHighlight(); hl.isValid())
    return hl;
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

} // namespace FFChan
