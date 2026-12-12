#include "app/TaskbarProgress.h"

#include <QGuiApplication>
#include <QWindow>

#include <cmath>

#if defined(FFCHAN_HAVE_DBUS)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QList>
#include <QVariantMap>
#endif

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#endif

namespace FFChan {

namespace {

#if defined(FFCHAN_HAVE_DBUS)
// KDE Plasma's task manager and Unity's launcher are the desktop environments
// that implement the Ubuntu Launcher API (Chromium uses the same signal for its
// download progress). Everything else has no taskbar progress API at all.
bool launcherEntrySupported() {
  const QString desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP") + QLatin1Char(':') +
                           qEnvironmentVariable("XDG_SESSION_DESKTOP") + QLatin1Char(':') +
                           qEnvironmentVariable("DESKTOP_SESSION");
  return desktops.contains(QLatin1String("kde"), Qt::CaseInsensitive) ||
         desktops.contains(QLatin1String("plasma"), Qt::CaseInsensitive) ||
         desktops.contains(QLatin1String("unity"), Qt::CaseInsensitive);
}

QString launcherEntryUri() {
  QString desktopFile = QGuiApplication::desktopFileName();
  if (desktopFile.isEmpty())
    desktopFile = QStringLiteral("ffchan");
  if (!desktopFile.endsWith(QLatin1String(".desktop")))
    desktopFile += QLatin1String(".desktop");
  return QStringLiteral("application://") + desktopFile;
}
#endif

} // namespace

TaskbarProgress::TaskbarProgress(QObject *parent) : QObject(parent) {
#if defined(FFCHAN_HAVE_DBUS)
  m_launcherEntry = launcherEntrySupported() && QDBusConnection::sessionBus().isConnected();
#endif
}

TaskbarProgress::~TaskbarProgress() {
  clear();
#if defined(Q_OS_WIN)
  if (m_taskbar) {
    static_cast<ITaskbarList3 *>(m_taskbar)->Release();
    m_taskbar = nullptr;
  }
  if (m_comInitialized)
    CoUninitialize();
#endif
}

void TaskbarProgress::setWindow(QWindow *window) {
  if (m_window == window) {
    apply();
    return;
  }
  // The bar belongs to a specific taskbar button; do not leave it behind on the
  // previous window when the main window is recreated.
  dropWindow();
  if (m_window)
    disconnect(m_window, nullptr, this, nullptr);
  m_window = window;
  if (m_window) {
    // Explorer recreates taskbar buttons (and tray hide/show remaps the window),
    // so re-apply the last known value whenever visibility changes.
    connect(m_window, &QWindow::visibleChanged, this, [this](bool) { apply(); });
  }
  apply();
}

void TaskbarProgress::update(double progress, bool paused) {
  m_active = true;
  m_progress = qBound(0.0, progress, 1.0);
  m_paused = paused;
  apply();
}

void TaskbarProgress::clear() {
  m_active = false;
  m_progress = 0.0;
  m_paused = false;
  apply();
}

void TaskbarProgress::dropWindow() {
#if defined(Q_OS_WIN)
  if (m_taskbar && m_appliedWindow) {
    static_cast<ITaskbarList3 *>(m_taskbar)->SetProgressState(reinterpret_cast<HWND>(m_appliedWindow), TBPF_NOPROGRESS);
  }
  m_appliedWindow = 0;
  m_appliedState = -1;
  m_appliedProgress = -1.0;
#endif
#if defined(FFCHAN_HAVE_DBUS)
  if (m_launcherShown) {
    QDBusMessage message =
        QDBusMessage::createSignal(QStringLiteral("/com/canonical/unity/launcherentry/ffchan"),
                                   QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
    QVariantMap properties;
    properties.insert(QStringLiteral("progress"), 0.0);
    properties.insert(QStringLiteral("progress-visible"), false);
    QList<QVariant> arguments;
    arguments << launcherEntryUri() << properties;
    message.setArguments(arguments);
    QDBusConnection::sessionBus().send(message);
  }
  m_launcherShown = false;
  m_launcherProgress = -1.0;
#endif
}

void TaskbarProgress::apply() {
#if defined(Q_OS_WIN)
  if (!m_active) {
    if (m_taskbar && m_appliedWindow) {
      static_cast<ITaskbarList3 *>(m_taskbar)->SetProgressState(reinterpret_cast<HWND>(m_appliedWindow),
                                                                TBPF_NOPROGRESS);
    }
    m_appliedWindow = 0;
    m_appliedState = -1;
    m_appliedProgress = -1.0;
    return;
  }
  const HWND hwnd = m_window ? reinterpret_cast<HWND>(m_window->winId()) : nullptr;
  if (!hwnd || !ensureTaskbar())
    return;
  auto *taskbar = static_cast<ITaskbarList3 *>(m_taskbar);
  if (m_appliedWindow != reinterpret_cast<quintptr>(hwnd)) {
    if (m_appliedWindow)
      taskbar->SetProgressState(reinterpret_cast<HWND>(m_appliedWindow), TBPF_NOPROGRESS);
    m_appliedWindow = reinterpret_cast<quintptr>(hwnd);
    m_appliedState = -1;
    m_appliedProgress = -1.0;
  }
  const TBPFLAG state = m_paused ? TBPF_PAUSED : TBPF_NORMAL;
  if (m_appliedState != static_cast<int>(state)) {
    taskbar->SetProgressState(hwnd, state);
    m_appliedState = static_cast<int>(state);
  }
  // 1/10000 keeps sub-percent movement visible without flooding the shell with
  // a different value on every progress tick.
  const double rounded = std::round(m_progress * 10000.0) / 10000.0;
  if (m_appliedProgress != rounded) {
    taskbar->SetProgressValue(hwnd, static_cast<ULONGLONG>(rounded * 10000.0 + 0.5), 10000);
    m_appliedProgress = rounded;
  }
#elif defined(Q_OS_MAC)
  // The Dock exposes no progress bar; the badge is the only per-app surface
  // reachable without Objective-C++. setBadgeNumber() is an application slot
  // (not a static). Clearing the badge needs 0: the Cocoa backend only maps a
  // *zero* value to an empty badgeLabel, so passing -1 rendered a literal "-1"
  // in the Dock instead of removing the badge.
  const int percent = m_active ? qBound(0, static_cast<int>(std::lround(m_progress * 100.0)), 100) : 0;
  if (percent == m_badgePercent)
    return;
  m_badgePercent = percent;
  if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
    app->setBadgeNumber(percent);
#elif defined(FFCHAN_HAVE_DBUS)
  if (!m_launcherEntry)
    return;
  const bool shown = m_active;
  const double progress = m_active ? m_progress : 0.0;
  if (shown == m_launcherShown && qFuzzyCompare(progress + 1.0, m_launcherProgress + 1.0))
    return;
  if (!shown && !m_launcherShown)
    return; // never announced: nothing to hide
  QDBusMessage message =
      QDBusMessage::createSignal(QStringLiteral("/com/canonical/unity/launcherentry/ffchan"),
                                 QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
  QVariantMap properties;
  properties.insert(QStringLiteral("progress"), progress);
  properties.insert(QStringLiteral("progress-visible"), shown);
  QList<QVariant> arguments;
  arguments << launcherEntryUri() << properties;
  message.setArguments(arguments);
  QDBusConnection::sessionBus().send(message);
  m_launcherShown = shown;
  m_launcherProgress = progress;
#endif
}

#if defined(Q_OS_WIN)
bool TaskbarProgress::ensureTaskbar() {
  if (m_taskbar)
    return true;
  if (m_taskbarUnavailable)
    return false;
  if (!m_comInitialized) {
    // S_FALSE means COM was already initialized with this apartment model and
    // still needs one balancing CoUninitialize() for this successful call.
    // RPC_E_CHANGED_MODE (another model already active) is fine: the shell
    // object is created on this thread either way.
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    m_comInitialized = SUCCEEDED(hr);
  }
  ITaskbarList3 *taskbar = nullptr;
  const HRESULT created = CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList3,
                                           reinterpret_cast<void **>(&taskbar));
  if (FAILED(created) || !taskbar || FAILED(taskbar->HrInit())) {
    if (taskbar)
      taskbar->Release();
    m_taskbarUnavailable = true;
    return false;
  }
  m_taskbar = taskbar;
  return true;
}
#endif

} // namespace FFChan
