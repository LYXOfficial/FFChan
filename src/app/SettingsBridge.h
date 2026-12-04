#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QVariant>

class SettingsBridge : public QObject {
  Q_OBJECT
  // Transparency checkerboard palette behind transparent pictures: one pair of
  // colours per light/dark theme (editable in Settings).
  Q_PROPERTY(QColor checkerLightBase READ checkerLightBase WRITE setCheckerLightBase NOTIFY checkerColorsChanged)
  Q_PROPERTY(QColor checkerLightAlt READ checkerLightAlt WRITE setCheckerLightAlt NOTIFY checkerColorsChanged)
  Q_PROPERTY(QColor checkerDarkBase READ checkerDarkBase WRITE setCheckerDarkBase NOTIFY checkerColorsChanged)
  Q_PROPERTY(QColor checkerDarkAlt READ checkerDarkAlt WRITE setCheckerDarkAlt NOTIFY checkerColorsChanged)
public:
  explicit SettingsBridge(QObject *parent = nullptr);

  Q_INVOKABLE QString get(const QString &key, const QString &defaultValue = QString());
  Q_INVOKABLE void set(const QString &key, const QVariant &value);

  QColor checkerLightBase() const;
  void setCheckerLightBase(const QColor &color);
  QColor checkerLightAlt() const;
  void setCheckerLightAlt(const QColor &color);
  QColor checkerDarkBase() const;
  void setCheckerDarkBase(const QColor &color);
  QColor checkerDarkAlt() const;
  void setCheckerDarkAlt(const QColor &color);

signals:
  void settingChanged(const QString &key, const QVariant &value);
  void checkerColorsChanged();
};
