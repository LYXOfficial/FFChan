#include "core/ThemeManager.h"
#ifndef FFCHAN_MOBILE
#include "core/Sysfetch.h"
#endif

#include <QGuiApplication>
#include <QPalette>
#include <QStyleHints>
#include <QtGlobal>

namespace FFChan {

namespace {

double relativeLuminance(const QColor &c) { return (0.299 * c.redF()) + (0.587 * c.greenF()) + (0.114 * c.blueF()); }

} // namespace

ThemeManager::ThemeManager(QObject *parent) : QObject(parent) {
  // Capture true system appearance BEFORE we ever override QGuiApplication::palette()
#ifndef FFCHAN_MOBILE
  Sysfetch::captureInitialSystemAppearance();
#endif
  m_systemDark = detectSystemDark();
}

void ThemeManager::setColor(const QColor &c) {
  if (!c.isValid() || c == m_color)
    return;
  m_color = c;
  emit colorChanged(m_color);
  applyTheme();
}

void ThemeManager::setMode(const QString &m) {
  const QString normalized = (m == "light" || m == "dark" || m == "auto") ? m : QStringLiteral("auto");
  if (normalized == m_mode)
    return;
  m_mode = normalized;
  emit modeChanged(m_mode);
  applyTheme();
}

QColor ThemeManager::canvasColor() const { return m_dark ? QColor("#16171C") : QColor("#F6F7FB"); }

QColor ThemeManager::sidebarColor() const { return m_dark ? QColor("#1D1F26") : QColor("#EFF1F7"); }

QColor ThemeManager::sidebarHoverColor() const { return m_dark ? QColor("#272A35") : QColor("#E4E8F2"); }

QColor ThemeManager::surfaceColor() const { return m_dark ? QColor("#22252F") : QColor("#FFFFFF"); }

QColor ThemeManager::surfaceHoverColor() const { return m_dark ? QColor("#2B2F3C") : QColor("#F1F4FA"); }

QColor ThemeManager::inputColor() const { return m_dark ? QColor("#1B1D25") : QColor("#FAFBFD"); }

QColor ThemeManager::subtleColor() const { return m_dark ? QColor("#292D39") : QColor("#EAEEF6"); }

QColor ThemeManager::borderColor() const { return m_dark ? QColor("#343848") : QColor("#DCE1EC"); }

QColor ThemeManager::textColor() const { return m_dark ? QColor("#F1F3F8") : QColor("#1A1D26"); }

QColor ThemeManager::mutedTextColor() const { return m_dark ? QColor("#969FB3") : QColor("#60687B"); }

QColor ThemeManager::accentTextColor() const {
  // Guarantee crisp contrast for text/icons on soft tinted surfaces
  float h = 0.0f, s = 0.0f, l = 0.0f, a = 1.0f;
  m_color.getHslF(&h, &s, &l, &a);
  if (m_dark) {
    // On dark surfaces, ensure accent ink is bright enough
    l = qMax(l, 0.68f);
    s = qMin(s * 1.05f, 0.92f);
  } else {
    // On light surfaces, darken pastel accents (e.g. #f5b1c3 -> deep rose) for high readability
    l = qMin(l, 0.42f);
    s = qMin(qMax(s, 0.45f), 0.85f);
  }
  return QColor::fromHslF(h < 0 ? 0.0f : h, s, l, 1.0f);
}

QColor ThemeManager::accentSoftColor() const {
  QColor c = m_color;
  c.setAlphaF(m_dark ? 0.18 : 0.15);
  return c;
}

QColor ThemeManager::accentBorderColor() const {
  QColor c = accentTextColor();
  c.setAlphaF(m_dark ? 0.48 : 0.35);
  return c;
}

QColor ThemeManager::onAccentColor() const { return contrastOn(m_color); }

QColor ThemeManager::contrastOn(const QColor &c) const {
  const QColor valid = c.isValid() ? c : m_color;
  return relativeLuminance(valid) > 0.60 ? QColor("#1A1D26") : QColor("#FFFFFF");
}

QString ThemeManager::hexNoHash(const QColor &c) const {
  const QColor valid = c.isValid() ? c : textColor();
  return valid.name(QColor::HexRgb).mid(1);
}

QString ThemeManager::nextMode() const {
  if (m_mode == "auto")
    return QStringLiteral("light");
  if (m_mode == "light")
    return QStringLiteral("dark");
  return QStringLiteral("auto");
}

bool ThemeManager::detectSystemDark() const {
  if (QGuiApplication::instance()) {
    if (QStyleHints *hints = QGuiApplication::styleHints()) {
      const Qt::ColorScheme scheme = hints->colorScheme();
      if (scheme == Qt::ColorScheme::Dark)
        return true;
      if (scheme == Qt::ColorScheme::Light)
        return false;
    }
  }
  // colorScheme unknown (no portal / platform theme): DE-specific fallbacks, then palette heuristic
#ifdef FFCHAN_MOBILE
  // Mobile has no desktop portal / theme file to inspect; report light when the
  // platform does not tell us. The settings page still allows an explicit mode.
  return false;
#else
  return Sysfetch().getSystemThemeMode() == QStringLiteral("dark");
#endif
}

bool ThemeManager::resolveEffectiveDark() const {
  if (m_mode == "dark")
    return true;
  if (m_mode == "light")
    return false;

  if (QGuiApplication::instance()) {
    if (QStyleHints *hints = QGuiApplication::styleHints()) {
      const Qt::ColorScheme scheme = hints->colorScheme();
      if (scheme == Qt::ColorScheme::Dark)
        return true;
      if (scheme == Qt::ColorScheme::Light)
        return false;
    }
  }
  return m_systemDark;
}

void ThemeManager::applyPalette(bool dark) const {
  QPalette pal;

  const QColor windowBg = dark ? QColor("#16171C") : QColor("#F6F7FB");
  const QColor baseBg = dark ? QColor("#22252F") : QColor("#FFFFFF");
  const QColor altBase = dark ? QColor("#1D1F26") : QColor("#EFF1F7");
  const QColor buttonBg = dark ? QColor("#292D39") : QColor("#FFFFFF");
  const QColor text = dark ? QColor("#F1F3F8") : QColor("#1A1D26");
  const QColor muted = dark ? QColor("#969FB3") : QColor("#60687B");
  const QColor disabledText = dark ? QColor("#62697B") : QColor("#A2A8B6");
  const QColor mid = dark ? QColor("#3A3E4F") : QColor("#CFD5E2");
  const QColor light = dark ? QColor("#454A5E") : QColor("#FFFFFF");
  const QColor darkShade = dark ? QColor("#101115") : QColor("#BFC6D6");
  const QColor accent = m_color.isValid() ? m_color : QColor("#f5b1c3");
  const QColor onAccent = onAccentColor();

  for (QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive}) {
    pal.setColor(group, QPalette::Window, windowBg);
    pal.setColor(group, QPalette::WindowText, text);
    pal.setColor(group, QPalette::Base, baseBg);
    pal.setColor(group, QPalette::AlternateBase, altBase);
    pal.setColor(group, QPalette::ToolTipBase, baseBg);
    pal.setColor(group, QPalette::ToolTipText, text);
    pal.setColor(group, QPalette::Text, text);
    pal.setColor(group, QPalette::PlaceholderText, muted);
    pal.setColor(group, QPalette::Button, buttonBg);
    pal.setColor(group, QPalette::ButtonText, text);
    pal.setColor(group, QPalette::BrightText, onAccent);
    pal.setColor(group, QPalette::Light, light);
    pal.setColor(group, QPalette::Midlight, altBase);
    pal.setColor(group, QPalette::Mid, mid);
    pal.setColor(group, QPalette::Dark, darkShade);
    pal.setColor(group, QPalette::Shadow, darkShade);
    pal.setColor(group, QPalette::Highlight, accent);
    pal.setColor(group, QPalette::HighlightedText, onAccent);
    pal.setColor(group, QPalette::Link, accentTextColor());
    pal.setColor(group, QPalette::LinkVisited, accentTextColor().darker(115));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    pal.setColor(group, QPalette::Accent, accent);
#endif
  }

  pal.setColor(QPalette::Disabled, QPalette::Window, windowBg);
  pal.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
  pal.setColor(QPalette::Disabled, QPalette::Base, altBase);
  pal.setColor(QPalette::Disabled, QPalette::AlternateBase, altBase);
  pal.setColor(QPalette::Disabled, QPalette::Text, disabledText);
  pal.setColor(QPalette::Disabled, QPalette::PlaceholderText, disabledText);
  pal.setColor(QPalette::Disabled, QPalette::Button, altBase);
  pal.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
  pal.setColor(QPalette::Disabled, QPalette::Highlight, mid);
  pal.setColor(QPalette::Disabled, QPalette::HighlightedText, disabledText);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
  pal.setColor(QPalette::Disabled, QPalette::Accent, mid);
#endif

  QGuiApplication::setPalette(pal);
}

void ThemeManager::applyTheme() {
  if (!QGuiApplication::instance())
    return;
  if (m_applying)
    return;
  m_applying = true;

  QStyleHints *hints = QGuiApplication::styleHints();
  if (hints && !m_listeningToSystemScheme) {
    m_listeningToSystemScheme = true;
    QObject::connect(hints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme scheme) {
      if (scheme == Qt::ColorScheme::Dark) {
        m_systemDark = true;
      } else if (scheme == Qt::ColorScheme::Light) {
        m_systemDark = false;
      }
      if (m_mode == "auto" && !m_applying) {
        applyTheme();
      }
    });
  }

  if (hints && m_mode != m_appliedMode) {
    m_appliedMode = m_mode;
    if (m_mode == "dark") {
      hints->setColorScheme(Qt::ColorScheme::Dark);
    } else if (m_mode == "light") {
      hints->setColorScheme(Qt::ColorScheme::Light);
    } else {
      hints->unsetColorScheme();
      const Qt::ColorScheme osScheme = hints->colorScheme();
      if (osScheme == Qt::ColorScheme::Dark)
        m_systemDark = true;
      else if (osScheme == Qt::ColorScheme::Light)
        m_systemDark = false;
    }
  }

  const bool effectiveDark = resolveEffectiveDark();
  const bool darkChangedFlag = (effectiveDark != m_dark);
  m_dark = effectiveDark;

  if (!m_paletteApplied || m_dark != m_appliedPaletteDark || m_color != m_appliedPaletteColor) {
    m_paletteApplied = true;
    m_appliedPaletteDark = m_dark;
    m_appliedPaletteColor = m_color;
    applyPalette(m_dark);
  }

  m_applying = false;

  if (darkChangedFlag) {
    emit darkChanged(m_dark);
  }
  emit themeChanged();
}

} // namespace FFChan
