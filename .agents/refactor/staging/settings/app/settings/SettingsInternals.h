// Internal helpers shared by the Settings translation units. Not part of the
// public API: only Settings.cpp and settings/SettingsYaml.cpp include this.
#pragma once

#include <QString>

class QSettings;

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
QString sanitizedYamlScalar(const YAML::Node &node);
void writeBoolSetting(QSettings &settings, const QString &key, const QString &raw, bool defaultValue);

} // namespace FFChan
