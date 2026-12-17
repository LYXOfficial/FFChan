// lint:allow-long-file: tray / floating-widget / single-instance / native-window
// shell glue shares one lifecycle, and the macOS window tweaks stay in this unit.
#include "app/AppShell.h"

#include "app/Settings.h"
#include "app/SettingsBridge.h"
#include "app/TaskbarProgress.h"
#include "app/WindowShadow.h"
#include "core/ShellIntegration.h"
#include "core/TaskQueueManager.h"
#include "core/Translator.h"
#include "core/shell/ShellCli.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QFileInfo>
#include <QGuiApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QIcon>
#include <QMenu>
#if defined(Q_OS_MAC)
#include "app/MacTrayIcon.h"
#include "app/MacWindowTweaks.h"
#endif
#include <QMimeData>
#include <QMetaObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalBlocker>
#include <QSystemTrayIcon>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace FFChan {

namespace {

void writeShellBool(SettingsBridge *settings, const QString &key, bool value) {
  if (settings)
    settings->set(key, value ? QStringLiteral("true") : QStringLiteral("false"));
  else
    setSetting(key, value);
}

#ifdef FFCHAN_HAVE_LAYERSHELLQT
bool desktopLacksLayerShell(bool kdeSession) {
  if (kdeSession || qEnvironmentVariableIsSet("SWAYSOCK") ||
      qEnvironmentVariableIsSet("HYPRLAND_INSTANCE_SIGNATURE")) {
    return false;
  }
  const QString desktops = (qEnvironmentVariable("XDG_CURRENT_DESKTOP") + QLatin1Char(';') +
                            qEnvironmentVariable("XDG_SESSION_DESKTOP") + QLatin1Char(';') +
                            qEnvironmentVariable("DESKTOP_SESSION"))
                               .toUpper();
  for (const char *name : {"GNOME", "UBUNTU", "UNITY", "BUDGIE", "PANTHEON", "CINNAMON", "WESTON"}) {
    if (desktops.contains(QLatin1String(name)))
      return true;
  }
  return false;
}
#endif

} // namespace

AppShell::AppShell(Translator *translator, QObject *parent)
    : QObject(parent), m_translator(translator), m_shell(new ShellIntegration(translator, this)),
      m_shadowController(new WindowShadowController(this)), m_taskbar(new TaskbarProgress(this)) {
  if (qGuiApp)
    m_wayland = QGuiApplication::platformName().contains(QLatin1String("wayland"), Qt::CaseInsensitive);
  m_kdeSession = !qEnvironmentVariableIsEmpty("KDE_FULL_SESSION") ||
                 qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"), Qt::CaseInsensitive);
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  m_layerShellActive = m_wayland && !desktopLacksLayerShell(m_kdeSession);
#endif
}

AppShell::~AppShell() { shutdown(); }

void AppShell::shutdown() {
  m_quitting = true;
  if (qApp)
    qApp->removeEventFilter(this);
  if (m_tray) {
    m_tray->hide();
    delete m_tray;
    m_tray = nullptr;
  }
#if defined(Q_OS_MAC)
  mac::setFloatingDismissMonitor(nullptr, {});
  if (m_macTrayInstalled) {
    mac::trayRemove();
    m_macTrayInstalled = false;
  }
#endif
  delete m_trayMenu;
  m_trayMenu = nullptr;
  m_widgetAction = nullptr;
  delete m_trayMenuWin.data();
  m_trayMenuWin.clear();
  delete m_dragGhost.data();
  m_dragGhost.clear();
  delete m_widget.data();
  m_widget.clear();
  m_engine = nullptr;
}

void AppShell::setStartupRequest(const QStringList &paths, const QString &action, bool hidden) {
  m_pendingFiles = ShellCli::expandRequestPaths(paths);
  m_pendingAction = action;
  // Files on the command line always mean "show me the window"; a hidden start
  // is only for plain launches (autostart, "start minimized" setting).
  m_hiddenStart = (hidden || getSettingBool(QStringLiteral("tray/start-minimized"), false)) && m_pendingFiles.isEmpty();
}

void AppShell::start(QQmlApplicationEngine &engine, SettingsBridge *settings, TaskQueueManager *taskQueue) {
  m_engine = &engine;
  m_settings = settings;
  m_taskQueue = taskQueue;
  m_trayAvailable = QSystemTrayIcon::isSystemTrayAvailable();

  qApp->installEventFilter(this);
#if defined(Q_OS_MAC)
  // QML popups (the floating widget's right-click Menu, dialogs that use
  // popupType Window) are separate NSWindows. Qt creates them opaque, so the
  // rounded card sat on a white rectangle. Re-apply the clear background
  // periodically; the window list is short and the call is idempotent.
  auto *popupPolish = new QTimer(this);
  popupPolish->setInterval(400);
  connect(popupPolish, &QTimer::timeout, this, [this] {
    // winId() is an NSView only on the cocoa platform. Under offscreen / minimal
    // (headless smoke runs, CI) it is an arbitrary handle, and sending
    // isKindOfClass: to it segfaults inside objc_opt_isKindOfClass.
    if (QGuiApplication::platformName() != QLatin1String("cocoa"))
      return;
    const QWindowList windows = QGuiApplication::allWindows();
    for (QWindow *window : windows) {
      // Popups only. Frameless was included before and that made the whole
      // main window translucent, because it is frameless as well.
      if (!window || !window->isVisible() || !(window->flags() & Qt::Popup))
        continue;
      if (m_widget && window->transientParent() == m_widget)
        mac::makeFloatingPopup(window);
      else
        mac::makeWindowClear(window);
    }
  });
  popupPolish->start();
#endif
  if (qGuiApp) {
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen *) { emit screensChanged(); });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen *) { emit screensChanged(); });
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow *focusWin) {
      if (!m_widget || !m_widget->isVisible() || !focusWin || focusWin == m_widget)
        return;
      if (focusWin->transientParent() == m_widget)
        return;
      QMetaObject::invokeMethod(m_widget, "collapseIfUnpinned", Qt::DirectConnection);
    });
  }
  if (m_settings) {
    connect(m_settings, &SettingsBridge::settingChanged, this, &AppShell::applySetting);
  }
  if (m_taskQueue) {
    // Progress ticks are lightweight (no tasksChanged()), so mirror both.
    connect(m_taskQueue, &TaskQueueManager::runningProgressChanged, this, &AppShell::updateTaskbarProgress);
    connect(m_taskQueue, &TaskQueueManager::tasksChanged, this, &AppShell::updateTaskbarProgress);
    connect(m_taskQueue, &TaskQueueManager::tasksChanged, this, &AppShell::flushBatchNotificationIfDrained,
            Qt::QueuedConnection);
    connect(m_taskQueue, &TaskQueueManager::taskCompleted, this, &AppShell::onTaskCompleted);
  }
  if (m_translator) {
    connect(m_translator, &Translator::localeChanged, this, [this]() {
      rebuildTrayMenu();
      m_shell->syncWithSettings(); // refresh the localized Explorer labels
    });
  }

  reloadSettings();
  m_shell->syncWithSettings();
  if (m_hiddenStart && m_mainWindow && trayUsable())
    m_mainWindow->hide();
}

void AppShell::reloadSettings() {
  m_trayEnabled = getSettingBool(QStringLiteral("tray/enabled"), true);
  m_closeToTray = getSettingBool(QStringLiteral("tray/close-to-tray"), false);
  m_closePrompted = getSettingBool(QStringLiteral("tray/close-prompted"), false);
  m_startMinimized = getSettingBool(QStringLiteral("tray/start-minimized"), false);
  m_notifyTaskComplete = getSettingBool(QStringLiteral("tray/notify-task-complete"), true);
  m_notifyHide = getSettingBool(QStringLiteral("tray/notify-hide"), true);
  m_widgetEnabled = getSettingBool(QStringLiteral("widget/enabled"), false);
  updateTray();
  updateWidget();
  emit stateChanged();
}

void AppShell::applySetting(const QString &key) {
  if (key == QLatin1String("tray/enabled") || key == QLatin1String("tray/close-to-tray") ||
      key == QLatin1String("tray/close-prompted") || key == QLatin1String("tray/start-minimized") ||
      key == QLatin1String("tray/notify-task-complete") || key == QLatin1String("tray/notify-hide") ||
      key == QLatin1String("widget/enabled")) {
    reloadSettings();
  }
}

bool AppShell::closeToTray() const { return m_closeToTray && trayUsable(); }

QString AppShell::translate(const char *key, const char *fallback) const {
  const QString name = QString::fromLatin1(key);
  if (!m_translator)
    return QString::fromLatin1(fallback);
  const QString text = m_translator->tr(name);
  return text == name ? QString::fromLatin1(fallback) : text;
}

void AppShell::syncQuitOnLastWindowClosed() {
  if (!qGuiApp)
    return;
  // Keep the app alive while resident in the tray so opening and closing the
  // custom tray context menu never terminates a hidden instance.
  QGuiApplication::setQuitOnLastWindowClosed(!(trayUsable() && m_mainWindow && !m_quitting));
}

void AppShell::handleTrayAction(int id) {
  switch (id) {
  case 0:
    showMainWindow();
    break;
  case 1:
    setWidgetEnabled(!m_widgetEnabled);
    break;
  case 2:
    openSettings();
    break;
  case 3:
    quit();
    break;
  default:
    break;
  }
}

void AppShell::updateTray() {
  const bool want = trayUsable() && !m_quitting;
#if defined(Q_OS_MAC)
  // QSystemTrayIcon cannot separate left from right click once a menu is
  // attached, and its popup is a Qt window instead of the system menu. The
  // status item is AppKit-owned (app/MacTrayIcon.mm): left click opens the
  // window, right click pops a real NSMenu.
  if (want && !m_macTrayInstalled) {
    // rebuildTrayMenu() bails out without a QMenu, and it was only created in
    // the (skipped) QSystemTrayIcon branch — which left the status item with an
    // empty NSMenu, so a right click showed nothing at all.
    if (!m_trayMenu)
      m_trayMenu = new QMenu();
    mac::trayInstall(QIcon(QStringLiteral(":/icon.png")), [this] { showMainWindow(); },
                     [this](int id) { handleTrayAction(id); });
    m_macTrayInstalled = true;
  } else if (!want && m_macTrayInstalled) {
    mac::trayRemove();
    m_macTrayInstalled = false;
  }
  rebuildTrayMenu();
  syncQuitOnLastWindowClosed();
  return;
#endif
  if (want && !m_tray) {
    m_tray = new QSystemTrayIcon(QIcon(QStringLiteral(":/icon.png")), this);
#if !defined(Q_OS_WIN)
    m_trayMenu = new QMenu();
#if !defined(Q_OS_MAC)
    m_tray->setContextMenu(m_trayMenu);
#endif
#endif
    // macOS: attaching the menu to the NSStatusItem makes it open on *any* click
    // and still reports Trigger, so left click both opened the window and showed
    // the menu. Keep the QMenu detached and pop it from the Context reason
    // instead — Qt renders a QMenu through the Cocoa platform menu, so right
    // click gets the native macOS menu while left click only opens the window.
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
      if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        showMainWindow();
      } else if (reason == QSystemTrayIcon::Context) {
#if defined(Q_OS_MAC)
        if (m_trayMenu)
          m_trayMenu->popup(QCursor::pos());
#else
        // Windows keeps the QML card menu (it matches the app's look); Linux
        // uses the native context menu attached above.
        showTrayContextMenu(QCursor::pos());
#endif
      }
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, &AppShell::showMainWindow);
    rebuildTrayMenu();
  }
  if (m_tray)
    m_tray->setVisible(want);
  syncQuitOnLastWindowClosed();
}

void AppShell::rebuildTrayMenu() {
  if (m_tray)
    m_tray->setToolTip(translate("tray.tooltip", "FFChan"));
  if (!m_trayMenu)
    return;
  m_trayMenu->clear(); // deletes the previous actions, including m_widgetAction
  QAction *show = m_trayMenu->addAction(translate("tray.show", "Show FFChan"));
  show->setData(0);
  connect(show, &QAction::triggered, this, &AppShell::showMainWindow);

  m_widgetAction = m_trayMenu->addAction(translate("tray.widget", "Floating drop widget"));
  m_widgetAction->setData(1);
  m_widgetAction->setCheckable(true);
  m_widgetAction->setChecked(m_widgetEnabled);
  connect(m_widgetAction, &QAction::toggled, this, &AppShell::setWidgetEnabled);

  m_trayMenu->addSeparator();
  QAction *settingsAction = m_trayMenu->addAction(translate("tray.settings", "Settings"));
  settingsAction->setData(2);
  connect(settingsAction, &QAction::triggered, this, &AppShell::openSettings);

  QAction *quitAction = m_trayMenu->addAction(translate("tray.quit", "Quit FFChan"));
  quitAction->setData(3);
  connect(quitAction, &QAction::triggered, this, &AppShell::quit);

#if defined(Q_OS_MAC)
  // Mirror the same rows into the AppKit status-item menu.
  QVector<mac::TrayEntry> entries;
  for (QAction *action : m_trayMenu->actions()) {
    if (action->isSeparator()) {
      entries.append({QString(), true, false, false, -1});
      continue;
    }
    entries.append({action->text(), false, action->isCheckable(), action->isChecked(), action->data().toInt()});
  }
  mac::trayUpdate(entries);
#endif
}

void AppShell::setWidgetEnabled(bool enabled) {
  if (m_widgetEnabled != enabled) {
    m_widgetEnabled = enabled;
    setSetting(QStringLiteral("widget/enabled"), enabled);
  }
  if (m_widgetAction && m_widgetAction->isChecked() != enabled) {
    const QSignalBlocker blocker(m_widgetAction);
    m_widgetAction->setChecked(enabled);
  }
  updateWidget();
  emit stateChanged();
}

bool AppShell::compositorShadowSupported() const {
#ifdef FFCHAN_HAVE_KWINDOWSHADOW
  return m_kdeSession;
#else
  return false;
#endif
}

void AppShell::updateWindowShadow(QObject *window, int radius, int innerMargin, bool enabled) {
  if (!m_shadowController || !compositorShadowSupported())
    return;
  m_shadowController->update(qobject_cast<QWindow *>(window), radius, innerMargin, enabled);
}

void AppShell::attachMainWindow(QObject *window) {
  auto *quickWindow = qobject_cast<QQuickWindow *>(window);
  if (!quickWindow)
    return;
  m_mainWindow = quickWindow;
  if (m_taskbar)
    m_taskbar->setWindow(quickWindow);
  updateTaskbarProgress();
  syncQuitOnLastWindowClosed();
  if (m_hiddenStart && trayUsable() && !m_quitting)
    quickWindow->hide();
  if (m_widget && m_widgetEnabled && !m_quitting) {
#if defined(Q_OS_MAC)
    mac::raiseFloatingWindow(m_widget);
#else
    m_widget->raise(); // stays above the freshly mapped main window
#endif
  }
  flushPending();
}

void AppShell::showMainWindow() {
  QQuickWindow *window = m_mainWindow;
  if (!window && m_engine) {
    // First-run wizard: the main window does not exist yet, so raise the wizard.
    for (QObject *root : m_engine->rootObjects()) {
      if (auto *candidate = qobject_cast<QQuickWindow *>(root)) {
        window = candidate;
        break;
      }
    }
  }
  if (!window)
    return;
  if (window->visibility() == QWindow::Minimized) {
    // Wayland xdg-shell has no unset_minimized request, so remapping is the
    // reliable way to bring a minimized window back to the desktop.
    if (m_wayland)
      window->hide();
    else
      window->showNormal();
  }
  if (!window->isVisible())
    window->show();
  window->raise();
  window->requestActivate();
#ifdef Q_OS_WIN
  if (const HWND hwnd = reinterpret_cast<HWND>(window->winId())) {
    if (IsIconic(hwnd))
      ShowWindow(hwnd, SW_RESTORE);
    else if (!IsWindowVisible(hwnd))
      ShowWindow(hwnd, SW_SHOW);
    if (!SetForegroundWindow(hwnd)) {
      // Windows blocks SetForegroundWindow when another process (e.g. Explorer
      // or SingleInstanceDialog) owns foreground; briefly toggle TOPMOST with
      // SWP_NOACTIVATE so the restored window surfaces cleanly.
      SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
      SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
  }
#endif
  if (m_widget && m_widgetEnabled && !m_quitting && window == m_mainWindow) {
#if defined(Q_OS_MAC)
    mac::raiseFloatingWindow(m_widget);
#else
    m_widget->raise(); // the widget must never end up under the window it summons
#endif
  }
}

void AppShell::openSettings() {
  showMainWindow();
  if (!m_mainWindow)
    return;
  QMetaObject::invokeMethod(m_mainWindow, "selectTab", Qt::QueuedConnection, Q_ARG(QVariant, QVariant(6)));
}

void AppShell::openFiles(const QStringList &paths, const QString &action) {
  const QStringList expanded = ShellCli::expandRequestPaths(paths);
  if (expanded.isEmpty()) {
    if (!paths.isEmpty())
      showMainWindow();
    return;
  }
  recordRecentFiles(expanded);
  if (!m_mainWindow) {
    // Wizard still open: hand the files over once the main window appears.
    m_pendingFiles = expanded;
    m_pendingAction = action;
    return;
  }
  routeToMainWindow(expanded, action);
}

void AppShell::recordRecentFiles(const QStringList &paths) {
  constexpr int kMaxRecent = 5;
  QVariantList next;
  QStringList seen;
  for (const QString &raw : paths) {
    const QString cleaned = raw.trimmed();
    if (cleaned.isEmpty() || seen.contains(cleaned))
      continue;
    seen.append(cleaned);
    QVariantMap entry;
    entry.insert(QStringLiteral("path"), cleaned);
    entry.insert(QStringLiteral("name"), QFileInfo(cleaned).fileName());
    next.append(entry);
    if (next.size() >= kMaxRecent)
      break;
  }
  for (const QVariant &item : m_recentFiles) {
    if (next.size() >= kMaxRecent)
      break;
    const QVariantMap map = item.toMap();
    const QString path = map.value(QStringLiteral("path")).toString();
    if (path.isEmpty() || seen.contains(path))
      continue;
    seen.append(path);
    next.append(map);
  }
  if (next == m_recentFiles)
    return;
  m_recentFiles = std::move(next);
  emit recentFilesChanged();
}

void AppShell::flushPending() {
  if (!m_mainWindow || m_pendingFiles.isEmpty())
    return;
  const QStringList files = m_pendingFiles;
  const QString action = m_pendingAction;
  m_pendingFiles.clear();
  m_pendingAction.clear();
  routeToMainWindow(files, action);
}

void AppShell::routeToMainWindow(const QStringList &paths, const QString &action) {
  if (!m_mainWindow || paths.isEmpty())
    return;
  showMainWindow();
  // Queued: the window may still be inside Component.onCompleted.
  QMetaObject::invokeMethod(m_mainWindow, "openExternalFiles", Qt::QueuedConnection,
                            Q_ARG(QVariant, QVariant::fromValue(paths)), Q_ARG(QVariant, action));
}

void AppShell::showTrayNotification(const QString &title, const QString &body, int msecs) {
  if (!m_tray || !m_tray->isVisible())
    return;
  // Pass the app QIcon explicitly instead of MessageIcon::Information so
  // KDE Plasma / Windows toasts display FFChan's icon rather than a generic
  // system placeholder when running uninstalled.
  const QIcon icon = m_tray->icon().isNull() ? QIcon(QStringLiteral(":/icon.png")) : m_tray->icon();
  m_tray->showMessage(title, body, icon, msecs);
}

void AppShell::hideMainWindowToTray() {
  if (!m_mainWindow || !trayUsable())
    return;
  const bool wasVisible = m_mainWindow->isVisible();
  m_mainWindow->hide();
  if (wasVisible && m_notifyHide) {
    showTrayNotification(translate("tray.notify.hiddenTitle", "FFChan minimized to tray"),
                         translate("tray.notify.hiddenBody", "Click the tray icon to reopen the window"), 4000);
  }
}

void AppShell::onTaskCompleted(int id, bool success, const QString &outputPath, const QString &message) {
  if (!m_taskQueue)
    return;
  if (m_taskQueue->taskStatus(id) == QLatin1String("cancelled")) {
    flushBatchNotificationIfDrained();
    return;
  }
  if (!m_notifyTaskComplete || !trayUsable() || !m_tray || !m_tray->isVisible()) {
    if (m_taskQueue->activeCount() == 0) {
      m_batchSucceeded = 0;
      m_batchFailed = 0;
    }
    return;
  }

  if (success)
    ++m_batchSucceeded;
  else
    ++m_batchFailed;

  const QString title = m_taskQueue->taskTitle(id);
  m_lastBatchTitle = title.isEmpty() ? translate("tray.notify.defaultTask", "Task") : title;
  m_lastBatchOutput = outputPath;
  m_lastBatchMessage = message;

  // Coalesce batch completions until the queue drains so multi-file exports
  // send a single summary notification instead of flooding the tray.
  flushBatchNotificationIfDrained();
}

void AppShell::flushBatchNotificationIfDrained() {
  if (!m_taskQueue || m_taskQueue->activeCount() > 0)
    return;

  const int succeeded = m_batchSucceeded;
  const int failed = m_batchFailed;
  m_batchSucceeded = 0;
  m_batchFailed = 0;

  if (!m_notifyTaskComplete || !trayUsable() || !m_tray || !m_tray->isVisible())
    return;
  const int total = succeeded + failed;
  if (total <= 0)
    return;

  if (total == 1) {
    if (succeeded == 1) {
      const QString outName = m_lastBatchOutput.isEmpty() ? QString() : QFileInfo(m_lastBatchOutput).fileName();
      const QString body = outName.isEmpty() || outName == m_lastBatchTitle
                               ? m_lastBatchTitle
                               : QStringLiteral("%1\n%2").arg(m_lastBatchTitle, outName);
      showTrayNotification(translate("tray.notify.taskDoneTitle", "Task completed"), body, 5000);
    } else {
      const QString summary = m_lastBatchMessage.section(QLatin1Char('\n'), 0, 0).trimmed();
      const QString body =
          summary.isEmpty() ? m_lastBatchTitle : QStringLiteral("%1: %2").arg(m_lastBatchTitle, summary);
      showTrayNotification(translate("tray.notify.taskFailTitle", "Task failed"), body, 5000);
    }
    return;
  }

  if (failed == 0) {
    showTrayNotification(translate("tray.notify.batchDoneTitle", "Queue completed"),
                         translate("tray.notify.batchDoneBody", "Completed %1 tasks").arg(succeeded), 5000);
  } else {
    showTrayNotification(translate("tray.notify.batchMixedTitle", "Queue finished with errors"),
                         translate("tray.notify.batchMixedBody", "%1 succeeded, %2 failed").arg(succeeded).arg(failed),
                         5000);
  }
}

void AppShell::confirmCloseToTray(bool remember) {
  writeShellBool(m_settings, QStringLiteral("tray/close-prompted"), true);
  if (remember)
    writeShellBool(m_settings, QStringLiteral("tray/close-to-tray"), true);
  if (!m_settings)
    reloadSettings();
  hideMainWindowToTray();
}

void AppShell::confirmCloseQuit() {
  writeShellBool(m_settings, QStringLiteral("tray/close-prompted"), true);
  writeShellBool(m_settings, QStringLiteral("tray/close-to-tray"), false);
  if (!m_settings)
    reloadSettings();
  quit();
}

void AppShell::quit() {
  if (m_quitting)
    return;
  m_quitting = true;
  if (m_trayMenuWin)
    m_trayMenuWin->setVisible(false);
  hideDragGhost();
  if (m_widget)
    m_widget->setVisible(false);
  if (m_tray)
    m_tray->setVisible(false);
  QCoreApplication::quit();
}

bool AppShell::hasActiveTasks() const { return m_taskQueue && m_taskQueue->activeCount() > 0; }

void AppShell::updateTaskbarProgress() {
  if (!m_taskbar)
    return;
  if (!m_taskQueue || !m_taskQueue->running()) {
    m_taskbar->clear();
    return;
  }
  m_taskbar->update(m_taskQueue->currentProgress(), m_taskQueue->paused());
}

bool AppShell::eventFilter(QObject *watched, QEvent *event) {
#if defined(Q_OS_MAC)
  // macOS drops files onto the window itself; the QML DropArea in MainWindow.qml
  // did not receive them (the window contents swallow the drag), so a file
  // dragged from Finder was silently ignored while the floating widget's own
  // DropArea worked. Handle the drop at the window level and hand the paths to
  // the same router the QML area uses, so routing stays identical.
  if (m_mainWindow && watched == m_mainWindow.data() &&
      (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove || event->type() == QEvent::Drop ||
       event->type() == QEvent::DragLeave)) {
    if (event->type() == QEvent::DragLeave) {
      QMetaObject::invokeMethod(m_mainWindow, "setExternalDragActive", Qt::DirectConnection, Q_ARG(QVariant, false));
      return false;
    }
    auto *dragEvent = static_cast<QDragMoveEvent *>(event);
    if (dragEvent->mimeData() && dragEvent->mimeData()->hasUrls()) {
      if (event->type() == QEvent::Drop) {
        QMetaObject::invokeMethod(m_mainWindow, "setExternalDragActive", Qt::DirectConnection, Q_ARG(QVariant, false));
        QStringList paths;
        const QList<QUrl> urls = dragEvent->mimeData()->urls();
        for (const QUrl &url : urls) {
          if (url.isLocalFile())
            paths << url.toLocalFile();
        }
        if (!paths.isEmpty()) {
          QMetaObject::invokeMethod(m_mainWindow, "routeDroppedFiles", Qt::DirectConnection,
                                    Q_ARG(QVariant, QVariant(paths)));
        }
      } else {
        QMetaObject::invokeMethod(m_mainWindow, "setExternalDragActive", Qt::DirectConnection, Q_ARG(QVariant, true));
      }
      // acceptProposedAction() keeps the system drag cursor; forcing
      // CopyAction turned it into a cross/plus badge over the window.
      dragEvent->acceptProposedAction();
      return true;
    }
  }
  if (event->type() == QEvent::Show) {
    if (auto *win = qobject_cast<QWindow *>(watched)) {
      if (win == m_widget)
        mac::keepWindowFloating(win);
      else if (win->flags() & Qt::Popup) {
        if (m_widget && win->transientParent() == m_widget)
          mac::makeFloatingPopup(win);
        else
          mac::makeWindowClear(win);
      }
    }
  }
#endif
  if (event->type() == QEvent::Close && watched == m_mainWindow && !m_quitting) {
    if (m_closePrompted) {
      if (closeToTray()) {
        // Residency: closing the window only hides it, queued tasks keep running.
        static_cast<QCloseEvent *>(event)->ignore();
        hideMainWindowToTray();
        return true;
      }
      if (!hasActiveTasks()) {
        // User opted out of minimize-to-tray and no tasks are running: exit cleanly.
        quit();
        return false;
      }
    }
    static_cast<QCloseEvent *>(event)->ignore();
    QMetaObject::invokeMethod(m_mainWindow, "requestCloseConfirmation", Qt::QueuedConnection);
    return true;
  }
  return QObject::eventFilter(watched, event);
}

} // namespace FFChan
