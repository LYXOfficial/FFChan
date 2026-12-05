#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVariant>

namespace FFChan {

// In-memory settings store. YAML (ffchan_config.yaml) is the single persistent
// source of truth; this class only mirrors the loaded keys while the app runs.
//
// It replaces the old QSettings backend, which used to write a redundant
// FFChan.ini (IniFormat) or FFChan.conf (legacy NativeFormat on Linux) next to
// the user config, and could leave HKCU\Software\FFChan registry values behind
// on Windows. Nothing in this class ever touches the filesystem.
//
// Mirrors the small QSettings API subset the codebase relied on:
//   value(key, default), setValue(key, value), contains(key), clear().
// As with QSettings, setValue(key, QVariant()) removes the key.
class SettingsStore {
public:
  SettingsStore() = default;

  QVariant value(const QString &key, const QVariant &defaultValue = QVariant()) const {
    const auto it = m_values.constFind(key);
    return it == m_values.constEnd() ? defaultValue : it.value();
  }

  void setValue(const QString &key, const QVariant &value) {
    if (!value.isValid()) {
      m_values.remove(key);
      return;
    }
    m_values.insert(key, value);
  }

  bool contains(const QString &key) const { return m_values.contains(key); }

  QStringList allKeys() const {
    QStringList keys = m_values.keys();
    keys.sort();
    return keys;
  }

  void remove(const QString &key) { m_values.remove(key); }

  void clear() { m_values.clear(); }

  bool isEmpty() const { return m_values.isEmpty(); }

private:
  QHash<QString, QVariant> m_values;
};

} // namespace FFChan
