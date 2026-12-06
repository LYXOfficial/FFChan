#pragma once

#include "core/shell/ShellRegistry.h"

#include <QString>
#include <QStringList>
#include <QVector>

namespace FFChan {

// Per-user desktop integration for the common Linux file managers. Unlike
// Windows there is no registry: every backend is a small configuration file
// (KDE service menu, Nemo action, Thunar custom action, or Nautilus/Caja
// script) written under the user's XDG directories. Everything works for both
// a distro-installed FFChan and a portable copy / AppImage, because the menu
// always points at the absolute executable path.
namespace LinuxContextMenu {

enum class Backend {
  Kde,    // Dolphin / Konqueror service menu (Plasma 5.85+ and Plasma 6)
  Gnome,  // GNOME Files (Nautilus) scripts
  Nemo,   // Cinnamon Nemo actions
  Thunar,  // Xfce Thunar custom actions
  Caja,    // MATE Caja scripts
  Pcmanfm, // PCManFM / PCManFM-Qt DES-EMA action (highly experimental, untested)
};

struct BackendInfo {
  Backend backend = Backend::Kde;
  QString key; // stable id for QML: "kde", "gnome", "nemo", "thunar", "caja", "pcmanfm"
  bool detected = false;
  bool installed = false;
};

bool supported();

QString backendKey(Backend backend);
QVector<Backend> allBackends();
// Backends whose file manager / desktop session was detected.
QVector<Backend> detectedBackends();
// Backends that should carry the menu: every detected file manager, or every
// backend when none could be detected (unknown / headless desktop).
QVector<Backend> targets();
QVector<BackendInfo> backends(const QString &exePath, const ShellMenuLabels &labels);

// Installs (or refreshes) every target backend. Returns true when at least one
// backend is installed afterwards; |error| aggregates per-backend failures.
bool install(const QString &exePath, const ShellMenuLabels &labels, QString *error);
bool installBackend(Backend backend, const QString &exePath, const ShellMenuLabels &labels, QString *error);
// Removes everything this module ever wrote (all backends, not only targets).
bool uninstall(QString *error);
// True when at least one target backend is installed (drives the settings switch).
bool anyInstalled(const QString &exePath, const ShellMenuLabels &labels);
// True when every target still points at |exePath| with the current labels.
bool installedFor(const QString &exePath, const ShellMenuLabels &labels);

// Icon written to the user icon theme so KDE/Nemo/Thunar can show the FFChan
// logo even for a portable copy that never installed a system icon.
QString iconPath();
QString menuIcon();
bool ensureIcon(QString *error = nullptr);
void removeIcon();

// Content builders (pure) - also used by the unit tests. Every file manager
// gets exactly one entry: "Open with FFChan".
QString kdeServiceMenuContent(const QString &exePath, const ShellMenuLabels &labels, const QString &icon);
QString nemoActionContent(const QString &exePath, const ShellMenuLabels &labels, const QString &icon);
QString thunarActionBlock(const QString &exePath, const ShellMenuLabels &labels, const QString &icon);
QString pcmanfmActionContent(const QString &exePath, const ShellMenuLabels &labels, const QString &icon);
QString scriptContent(const QString &exePath);
// File name of the generated Nautilus/Caja script (the localized "open" label).
QString scriptFileName(const ShellMenuLabels &labels);

} // namespace LinuxContextMenu
} // namespace FFChan
