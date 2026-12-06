// Internal helpers shared by the Settings translation units. Not part of the
// public API: only Settings.cpp and settings/SettingsYaml.cpp include this.
#pragma once

#include "app/settings/SettingsStore.h"

#include <QString>

namespace YAML {
class Node;
}

namespace FFChan {

// Transparency checkerboard palettes for the picture workbench: one pair of
// colours per light/dark theme. Stored as #rrggbb strings.
struct CheckerColorDefault {
  const char *key;
  const char *value;
};
inline constexpr CheckerColorDefault kCheckerColorDefaults[]{
    {"checker/light-base", "#FFFFFF"},
    {"checker/light-alt", "#E8ECF4"},
    {"checker/dark-base", "#2A2D36"},
    {"checker/dark-alt", "#333743"},
};

QString normalizedCheckerColor(const QString &raw, const char *fallback);
// Floating-widget coordinates: clamped to [-100000, 100000] so monitors placed
// left of or above the primary display on Windows/X11 keep their negative
// coordinates; anything unparsable becomes -1 ("not placed yet").
QString normalizedWidgetPosition(const QString &raw);
QString sanitizedYamlScalar(const YAML::Node &node);
void writeBoolSetting(SettingsStore &settings, const QString &key, const QString &raw, bool defaultValue);

} // namespace FFChan
