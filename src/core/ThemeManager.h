#pragma once

#include <QColor>
#include <QObject>
#include <QString>

namespace FFChan {

class ThemeManager : public QObject {
  Q_OBJECT
  Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
  Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
  Q_PROPERTY(bool dark READ isDark NOTIFY themeChanged)

  // Semantic surfaces & ink tokens
  Q_PROPERTY(QColor canvasColor READ canvasColor NOTIFY themeChanged)
  Q_PROPERTY(QColor sidebarColor READ sidebarColor NOTIFY themeChanged)
  Q_PROPERTY(QColor sidebarHoverColor READ sidebarHoverColor NOTIFY themeChanged)
  Q_PROPERTY(QColor surfaceColor READ surfaceColor NOTIFY themeChanged)
  Q_PROPERTY(QColor surfaceHoverColor READ surfaceHoverColor NOTIFY themeChanged)
  Q_PROPERTY(QColor inputColor READ inputColor NOTIFY themeChanged)
  Q_PROPERTY(QColor subtleColor READ subtleColor NOTIFY themeChanged)
  Q_PROPERTY(QColor borderColor READ borderColor NOTIFY themeChanged)
  Q_PROPERTY(QColor textColor READ textColor NOTIFY themeChanged)
  Q_PROPERTY(QColor mutedTextColor READ mutedTextColor NOTIFY themeChanged)
  Q_PROPERTY(QColor accentTextColor READ accentTextColor NOTIFY themeChanged)
  Q_PROPERTY(QColor accentSoftColor READ accentSoftColor NOTIFY themeChanged)
  Q_PROPERTY(QColor accentBorderColor READ accentBorderColor NOTIFY themeChanged)
  Q_PROPERTY(QColor onAccentColor READ onAccentColor NOTIFY themeChanged)

public:
  explicit ThemeManager(QObject *parent = nullptr);

  QColor color() const { return m_color; }
  Q_INVOKABLE void setColor(const QColor &c);

  QString mode() const { return m_mode; }
  Q_INVOKABLE void setMode(const QString &m);

  bool isDark() const { return m_dark; }

  QColor canvasColor() const;
  QColor sidebarColor() const;
  QColor sidebarHoverColor() const;
  QColor surfaceColor() const;
  QColor surfaceHoverColor() const;
  QColor inputColor() const;
  QColor subtleColor() const;
  QColor borderColor() const;
  QColor textColor() const;
  QColor mutedTextColor() const;
  QColor accentTextColor() const;
  QColor accentSoftColor() const;
  QColor accentBorderColor() const;
  QColor onAccentColor() const;

  Q_INVOKABLE QString hexNoHash(const QColor &c) const;
  Q_INVOKABLE QColor contrastOn(const QColor &c) const;
  Q_INVOKABLE QString nextMode() const;

  void applyTheme();

signals:
  void colorChanged(const QColor &color);
  void modeChanged(const QString &mode);
  void darkChanged(bool dark);
  void themeChanged();

private:
  bool detectSystemDark() const;
  bool resolveEffectiveDark() const;
  void applyPalette(bool dark) const;

  QColor m_color = QColor("#f5b1c3");
  QString m_mode = QStringLiteral("auto");
  QString m_appliedMode;
  bool m_paletteApplied = false;
  bool m_appliedPaletteDark = false;
  QColor m_appliedPaletteColor;
  bool m_dark = false;
  bool m_systemDark = false;
  bool m_listeningToSystemScheme = false;
  bool m_applying = false;
};

} // namespace FFChan
