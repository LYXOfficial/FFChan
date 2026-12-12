#pragma once

#include <QIcon>
#include <QString>
#include <QVector>
#include <functional>

namespace FFChan {
namespace mac {

// One row of the macOS status-bar menu. Qt renders QMenu popups on macOS as
// Qt windows, which look nothing like the system menu; the status item gets a
// real NSMenu instead. `id` is handed back to the action callback.
struct TrayEntry {
  QString title;
  bool separator = false;
  bool checkable = false;
  bool checked = false;
  int id = -1;
};

// Installs an NSStatusItem. Left click opens the window (primary callback),
// right click pops the native NSMenu, which is the look the attached Qt menu
// used to have without stealing the left click.
void trayInstall(const QIcon &icon, std::function<void()> primaryClick, std::function<void(int)> action);
void trayUpdate(const QVector<TrayEntry> &entries);
void trayRemove();

} // namespace mac
} // namespace FFChan
