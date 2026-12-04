#include "app/SettingsBridge.h"
#include "app/Settings.h"
#include <QDebug>

SettingsBridge::SettingsBridge(QObject *parent) : QObject(parent) {}

QString SettingsBridge::get(const QString &key, const QString &defaultValue) {
  return FFChan::getSetting(key, defaultValue);
}

void SettingsBridge::set(const QString &key, const QVariant &value) {
  FFChan::setSetting(key, value);
  emit settingChanged(key, value);
}

namespace {

QColor readCheckerColor(const char *key, const char *fallback) {
  const QColor color = QColor::fromString(FFChan::getSetting(QString::fromLatin1(key), QString::fromLatin1(fallback)));
  return color.isValid() ? color : QColor(QString::fromLatin1(fallback));
}

} // namespace

QColor SettingsBridge::checkerLightBase() const { return readCheckerColor("checker/light-base", "#FFFFFF"); }
QColor SettingsBridge::checkerLightAlt() const { return readCheckerColor("checker/light-alt", "#E8ECF4"); }
QColor SettingsBridge::checkerDarkBase() const { return readCheckerColor("checker/dark-base", "#2A2D36"); }
QColor SettingsBridge::checkerDarkAlt() const { return readCheckerColor("checker/dark-alt", "#333743"); }

void SettingsBridge::setCheckerLightBase(const QColor &color) {
  FFChan::setSetting(QStringLiteral("checker/light-base"), color.name(QColor::HexRgb));
  emit checkerColorsChanged();
}

void SettingsBridge::setCheckerLightAlt(const QColor &color) {
  FFChan::setSetting(QStringLiteral("checker/light-alt"), color.name(QColor::HexRgb));
  emit checkerColorsChanged();
}

void SettingsBridge::setCheckerDarkBase(const QColor &color) {
  FFChan::setSetting(QStringLiteral("checker/dark-base"), color.name(QColor::HexRgb));
  emit checkerColorsChanged();
}

void SettingsBridge::setCheckerDarkAlt(const QColor &color) {
  FFChan::setSetting(QStringLiteral("checker/dark-alt"), color.name(QColor::HexRgb));
  emit checkerColorsChanged();
}
