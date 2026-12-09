#pragma once

#include <QObject>
#include <QPointer>

#include <QtGlobal>

class QWindow;

namespace FFChan {

// Mirrors the queue's live progress onto the main window's taskbar button.
//
// Windows: ITaskbarList3 (SetProgressState / SetProgressValue); paused jobs
// turn the bar yellow.
// Linux: the Ubuntu Launcher API signal that KDE Plasma's task manager and
// Unity's launcher implement (the same one Chromium uses). Other desktops have
// no taskbar progress API, so the class stays inert there.
// macOS: the Dock has no progress bar, so the badge shows the rounded
// percentage while a job runs (QGuiApplication::setBadgeNumber, no native code).
//
// Purely cosmetic: every platform path degrades to a no-op when the native
// service is missing, and failures never disturb task execution.
class TaskbarProgress : public QObject {
  Q_OBJECT
public:
  explicit TaskbarProgress(QObject *parent = nullptr);
  ~TaskbarProgress() override;

  // Native window that owns the taskbar button. Ownership stays with the
  // caller; nullptr detaches and clears the bar.
  void setWindow(QWindow *window);

  // |progress| is clamped to [0, 1]. |paused| is only visible on Windows.
  void update(double progress, bool paused);
  void clear();

private:
  void apply();
  void dropWindow();
#if defined(Q_OS_WIN)
  bool ensureTaskbar();
#endif

  QPointer<QWindow> m_window;
  bool m_active = false;
  double m_progress = 0.0;
  bool m_paused = false;

#if defined(Q_OS_WIN)
  void *m_taskbar = nullptr; // ITaskbarList3, created on first use
  bool m_comInitialized = false;
  bool m_taskbarUnavailable = false;
  quintptr m_appliedWindow = 0;
  int m_appliedState = -1;
  double m_appliedProgress = -1.0;
#endif
#if defined(FFCHAN_HAVE_DBUS)
  bool m_launcherEntry = false;
  bool m_launcherShown = false;
  double m_launcherProgress = -1.0;
#endif
#if defined(Q_OS_MAC)
  int m_badgePercent = -1; // -1 = no badge; only re-sent when the value changes
#endif
};

} // namespace FFChan
