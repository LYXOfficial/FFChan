#pragma once

#include "app/settings/SettingsStore.h"

#include <QString>
#include <QVariant>

namespace FFChan {

class SettingsManager {
public:
  SettingsManager() = default;

  // Reads |path| with QFile + YAML::Load (NOT YAML::LoadFile) so non-ASCII
  // Windows paths work, and writes atomically with QSaveFile. Both return false
  // on I/O or parse errors instead of throwing.
  bool loadYaml(const QString &path, SettingsStore &store);
  bool saveYaml(const QString &path, const SettingsStore &store);
};

// Legacy config/history detection used by AppPaths: a foreign config.yaml or
// history.json must never be renamed to the ffchan_* names.
bool isLegacyFFChanConfig(const QString &path);
bool isLegacyFFChanHistory(const QString &path);

// Global settings helpers. The store is purely in-memory; every mutation is
// persisted to ffchan_config.yaml immediately, and nothing else is written.
void initializeSettings(const QString &configPath);
SettingsStore &globalSettings();
QString getSetting(const QString &key, const QString &defaultValue = QString());
// Typed reads: malformed values fall back to |defaultValue| (and are clamped to
// [min,max] for integers) instead of silently collapsing to 0/false.
bool getSettingBool(const QString &key, bool defaultValue = false);
int getSettingInt(const QString &key, int defaultValue, int min, int max);
void setSetting(const QString &key, const QVariant &value);

} // namespace FFChan
