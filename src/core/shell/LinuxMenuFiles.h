#pragma once

#include "core/shell/LinuxContextMenu.h"

namespace FFChan {
namespace LinuxContextMenu {
namespace LinuxMenuFiles {

// File-level backend operations. Called by LinuxContextMenu after the icon has
// been prepared; |icon| is either an absolute path or a theme icon name.
bool install(Backend backend, const QString &exePath, const ShellMenuLabels &labels, const QString &icon,
             QString *error);
bool remove(Backend backend, QString *error);
bool installed(Backend backend, const QString &exePath, const ShellMenuLabels &labels, const QString &icon);

} // namespace LinuxMenuFiles
} // namespace LinuxContextMenu
} // namespace FFChan
