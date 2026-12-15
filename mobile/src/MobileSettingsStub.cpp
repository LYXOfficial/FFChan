// FFChan Mobile — GPL-3.0-or-later
//
// The desktop settings store is YAML-backed and desktop-specific. Shared
// services only need a few read helpers; mobile intentionally has no editable
// FFmpeg/config settings yet, so return defaults. Keep this file small so the
// services remain usable on iOS/OHOS as well.
#include "app/Settings.h"

namespace FFChan {

QString getSetting(const QString &, const QString &defaultValue) { return defaultValue; }
bool getSettingBool(const QString &, bool defaultValue) { return defaultValue; }
int getSettingInt(const QString &, int defaultValue, int, int) { return defaultValue; }
void setSetting(const QString &, const QVariant &) {}
void initializeSettings(const QString &) {}
SettingsStore &globalSettings() {
  static SettingsStore store;
  return store;
}

} // namespace FFChan
