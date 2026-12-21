#pragma once

#include "core/ShellIntegration.h"

#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class QAction;
class QMenu;
class QQmlApplicationEngine;
class QQuickWindow;
class QScreen;
class QSystemTrayIcon;
class SettingsBridge; // global namespace, see app/SettingsBridge.h

namespace FFChan {

class TaskQueueManager;
class TaskbarProgress;
class Translator;
class WindowShadowController;

// Background residency: the system-tray icon and its menu, "close hides the
// window instead of quitting", the always-on floating drop widget and the
// "open these files" routing used by the Windows context menu, the autostart
// entry and second-instance launches.
class AppShell : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool trayAvailable READ trayAvailable CONSTANT)
  Q_PROPERTY(bool trayEnabled READ trayEnabled NOTIFY stateChanged)
  Q_PROPERTY(bool closeToTray READ closeToTray NOTIFY stateChanged)
  Q_PROPERTY(bool closePrompted READ closePrompted NOTIFY stateChanged)
  Q_PROPERTY(bool startMinimized READ startMinimized NOTIFY stateChanged)
  Q_PROPERTY(bool widgetEnabled READ widgetEnabled NOTIFY stateChanged)
  // True on Wayland sessions, where clients may neither position nor stack
  // their own windows: the widget has to be moved by the compositor and the
  // "stay above / no taskbar entry" rules are applied through KWin (or LayerShellQt).
  Q_PROPERTY(bool waylandSession READ waylandSession CONSTANT)
  Q_PROPERTY(bool layerShellActive READ layerShellActive CONSTANT)
  Q_PROPERTY(bool compositorShadowSupported READ compositorShadowSupported CONSTANT)
  Q_PROPERTY(bool layerSwitchingScreen READ layerSwitchingScreen NOTIFY layerSwitchingScreenChanged)
  Q_PROPERTY(int screenCount READ screenCount NOTIFY screensChanged)
  Q_PROPERTY(int layerX READ layerX NOTIFY layerGeometryChanged)
  Q_PROPERTY(int layerY READ layerY NOTIFY layerGeometryChanged)
  Q_PROPERTY(QVariantList recentFiles READ recentFiles NOTIFY recentFilesChanged)
  Q_PROPERTY(ShellIntegration *shell READ shell CONSTANT)
public:
  explicit AppShell(Translator *translator, QObject *parent = nullptr);
  ~AppShell() override;

  // Files / quick action / hidden start requested on the command line. Must be
  // called before the QML is loaded so MainWindow can consume it on attach.
  void setStartupRequest(const QStringList &paths, const QString &action, bool hidden);
  // Wires the shell to the running engine; call once before loading QML.
  void start(QQmlApplicationEngine &engine, SettingsBridge *settings, TaskQueueManager *taskQueue = nullptr);
  // Destroys QML-owned shell windows (floating widget, drag ghost, tray menu)
  // while both AppShell and the QML engine are still alive.
  void shutdown();

  bool trayAvailable() const { return m_trayAvailable; }
  bool trayEnabled() const { return m_trayEnabled; }
  // Effective value: hiding the window is only possible with a usable tray.
  bool closeToTray() const;
  bool closePrompted() const { return m_closePrompted; }
  bool startMinimized() const { return m_startMinimized; }
  bool widgetEnabled() const { return m_widgetEnabled; }
  bool waylandSession() const { return m_wayland; }
  bool layerShellActive() const { return m_layerShellActive; }
  bool compositorShadowSupported() const;
  bool layerSwitchingScreen() const { return m_layerSwitchingScreen; }
  int screenCount() const;
  int layerX() const { return m_layerX; }
  int layerY() const { return m_layerY; }
  QVariantList recentFiles() const { return m_recentFiles; }
  ShellIntegration *shell() const { return m_shell; }

  Q_INVOKABLE void attachMainWindow(QObject *window);
  Q_INVOKABLE void showMainWindow();
  Q_INVOKABLE void openSettings();
  Q_INVOKABLE void openFiles(const QStringList &paths, const QString &action = QString());
  Q_INVOKABLE void recordRecentFiles(const QStringList &paths);
  Q_INVOKABLE void setWidgetEnabled(bool enabled);
  Q_INVOKABLE void saveWidgetPosition(int x, int y);
  Q_INVOKABLE QPoint cursorPos() const;
  Q_INVOKABLE QPoint clampWidgetPos(int x, int y, int w, int h, bool dragging = false) const;
  Q_INVOKABLE QVariantMap widgetScreenBounds() const;
  // Layer-shell drag. The widget is moved through a temporary fullscreen drag
  // surface so drag coordinates are screen coordinates; the surface geometry is
  // only changed in steps that keep the buffer size and the margins in the same
  // commit (otherwise the compositor briefly shows the old buffer at the new
  // place, which is the corner flash / giant-shadow bug).
  Q_INVOKABLE void beginLayerDrag();
  Q_INVOKABLE void beginLayerExpand(int w, int h);
  Q_INVOKABLE void beginLayerCollapse();
  Q_INVOKABLE void enterLayerDragSurface();
  Q_INVOKABLE bool updateLayerDragPreview(int orbX, int orbY, bool expanded, int panelX, int panelY, int panelW,
                                          int panelH, int pointerX, int pointerY);
  Q_INVOKABLE bool endLayerDrag(int orbX, int orbY, bool expanded, int panelX, int panelY, int panelW, int panelH,
                                int pointerX = 0, int pointerY = 0, bool allowScreenSwitch = false);
  Q_INVOKABLE void finishLayerDrag();
  Q_INVOKABLE void cancelLayerDrag();
  Q_INVOKABLE void moveWidgetToNextScreen();
  Q_INVOKABLE void setLayerWidgetRect(int x, int y, int w, int h);
  Q_INVOKABLE void setLayerInteractive(bool interactive);
  Q_INVOKABLE void setWidgetGeometry(int x, int y, int w, int h);
  Q_INVOKABLE void setWidgetInteractive(bool interactive);
  Q_INVOKABLE void showTrayContextMenu(const QPoint &globalPos);
  Q_INVOKABLE void updateWindowShadow(QObject *window, int radius, int innerMargin, bool enabled);
  Q_INVOKABLE void confirmCloseToTray(bool remember);
  Q_INVOKABLE void confirmCloseQuit();
  Q_INVOKABLE void quit();

signals:
  void stateChanged();
  void recentFilesChanged();
  void layerGeometryChanged();
  void layerSwitchingScreenChanged();
  void layerSurfaceRelocated(int surfaceX, int surfaceY, bool expanded, int panelX, int panelY);
  void screensChanged();

protected:
  bool eventFilter(QObject *watched, QEvent *event) override;

private:
  void reloadSettings();
  void applySetting(const QString &key);
  void updateTray();
  void rebuildTrayMenu();
  // macOS status item: 0 show, 1 widget toggle, 2 settings, 3 quit.
  void handleTrayAction(int id);
  void syncQuitOnLastWindowClosed();
  void updateWidget();
  void ensureWidget();
  void ensureDragGhost();
  void hideDragGhost();
  void ensureTrayMenuWindow();
  void placeWidget();
  bool relocateLayerWidgetToScreen(QScreen *target, int orbX, int orbY, bool expanded, int panelX, int panelY,
                                   int panelW, int panelH);
  void scheduleWindowRules();
  void applyWidgetWindowRules();
  void flushPending();
  void routeToMainWindow(const QStringList &paths, const QString &action);
  void hideMainWindowToTray();
  void showTrayNotification(const QString &title, const QString &body, int msecs = 5000);
  void onTaskCompleted(int id, bool success, const QString &outputPath, const QString &message);
  void flushBatchNotificationIfDrained();
  // Mirror the queue's live progress onto the taskbar button (best effort).
  void updateTaskbarProgress();
  bool trayUsable() const { return m_trayAvailable && m_trayEnabled; }
  bool hasActiveTasks() const;
  QString translate(const char *key, const char *fallback) const;

  Translator *m_translator = nullptr;
  SettingsBridge *m_settings = nullptr;
  TaskQueueManager *m_taskQueue = nullptr;
  QQmlApplicationEngine *m_engine = nullptr;
  ShellIntegration *m_shell = nullptr;
  WindowShadowController *m_shadowController = nullptr;
  TaskbarProgress *m_taskbar = nullptr;
  QPointer<QQuickWindow> m_mainWindow;
  QPointer<QQuickWindow> m_widget;
  QPointer<QQuickWindow> m_dragGhost;
  QPointer<QScreen> m_dragGhostScreen;
  QPointer<QQuickWindow> m_trayMenuWin;
  QSystemTrayIcon *m_tray = nullptr;
  QMenu *m_trayMenu = nullptr;
  QAction *m_widgetAction = nullptr;
  bool m_trayAvailable = false;
  bool m_trayEnabled = true;
  bool m_macTrayInstalled = false;
  bool m_closeToTray = false;
  bool m_closePrompted = false;
  bool m_startMinimized = false;
  bool m_notifyTaskComplete = true;
  bool m_notifyHide = true;
  bool m_widgetEnabled = false;
  int m_batchSucceeded = 0;
  int m_batchFailed = 0;
  QString m_lastBatchTitle;
  QString m_lastBatchOutput;
  QString m_lastBatchMessage;
  bool m_wayland = false;
  bool m_layerShellActive = false;
  bool m_kdeSession = false;
  int m_layerX = -1;
  int m_layerY = -1;
  bool m_layerDragging = false;
  bool m_layerGrowInFlight = false;
  bool m_layerSwitchingScreen = false;
  int m_layerDragWidth = 0;
  int m_layerDragHeight = 0;
  bool m_layerDropPending = false;
  int m_layerDropOrbX = 0;
  int m_layerDropOrbY = 0;
  bool m_layerDropExpanded = false;
  int m_layerDropPanelX = 0;
  int m_layerDropPanelY = 0;
  int m_layerDropPanelW = 0;
  int m_layerDropPanelH = 0;
  bool m_kwinRulesApplied = false;
  bool m_kwinRulesWarned = false;
  bool m_quitting = false;
  bool m_hiddenStart = false;
  QStringList m_pendingFiles;
  QString m_pendingAction;
  QVariantList m_recentFiles;
};

} // namespace FFChan
