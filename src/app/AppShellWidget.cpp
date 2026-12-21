#include "app/AppShell.h"

#include "app/AppShellWidgetInternal.h"
#if defined(Q_OS_MAC)
#include "app/MacWindowTweaks.h"
#endif

#include "app/Settings.h"
#include "app/WindowShadow.h"

#include <QCursor>
#include <QDebug>
#include <QGuiApplication>
#include <QMetaObject>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTimer>
#include <QUrl>

#include <limits>

#ifdef FFCHAN_HAVE_LAYERSHELLQT
#include <LayerShellQt/Window>
#endif

namespace FFChan {

namespace {

constexpr auto kWidgetUrl = "qrc:/qml/components/FloatingDropWidget.qml";
constexpr auto kTrayMenuUrl = "qrc:/qml/components/TrayContextMenu.qml";
constexpr auto kWidgetCaption = "FFChanWidget";
constexpr auto kKwinService = "org.kde.KWin";
constexpr auto kKwinScriptingPath = "/Scripting";
constexpr auto kKwinScriptingInterface = "org.kde.kwin.Scripting";
constexpr auto kKwinPlugin = "ffchan_window_rules";

// Fallback KWin rules when LayerShellQt is not active (e.g. non-layer Wayland).
constexpr auto kKwinRuleScript = R"JS((function () {
  function log(m) { typeof print === "function" ? print(m) : console.log(m); }
  function applyTo(client) {
    try {
      if (!client || String(client.caption || "").indexOf("FFChanWidget") < 0)
        return;
      client.keepAbove = true;
      client.skipTaskbar = true;
      client.skipPager = true;
      client.skipSwitcher = true;
      if (!client._ffchanPlaced && client.width > 0 && client.width <= 140) {
        client._ffchanPlaced = true;
        if (typeof workspace !== "undefined" && workspace.clientArea) {
          var t = (typeof KWin !== "undefined" && KWin.MaximizeArea !== undefined) ? KWin.MaximizeArea : 2;
          var a = workspace.clientArea(t, client);
          if (a && a.width > client.width && a.height > client.height) {
            client.frameGeometry = {
              x: Math.round(a.x + a.width - client.width - 24), y: Math.round(a.y + 24),
              width: Math.round(client.width), height: Math.round(client.height)
            };
          }
        }
      }
      log("ffchan: floating widget rules applied");
    } catch (error) { log("ffchan: floating widget rules failed " + error); }
  }
  function watchClient(client) {
    if (!client)
      return;
    applyTo(client);
    if (!client._ffchanCaptionHooked && client.captionChanged && client.captionChanged.connect) {
      client._ffchanCaptionHooked = true;
      client.captionChanged.connect(function () { applyTo(client); });
    }
  }
  function windows() {
    if (typeof workspace === "undefined")
      return [];
    return workspace.windowList ? workspace.windowList()
         : (workspace.clientList ? workspace.clientList() : []);
  }
  var list = windows();
  for (var i = 0; i < list.length; i++)
    watchClient(list[i]);
  if (typeof workspace !== "undefined") {
    var added = workspace.windowAdded || workspace.clientAdded;
    if (added && added.connect)
      added.connect(watchClient);
  }
})();
)JS";

QScreen *nearestScreenForPoint(const QPoint &pt) {
  if (QScreen *exact = QGuiApplication::screenAt(pt))
    return exact;
  QScreen *best = nullptr;
  int bestDist = std::numeric_limits<int>::max();
  for (QScreen *candidate : QGuiApplication::screens()) {
    if (!candidate)
      continue;
    const QRect r = candidate->geometry();
    const int dx = pt.x() < r.left() ? (r.left() - pt.x()) : (pt.x() > r.right() ? (pt.x() - r.right()) : 0);
    const int dy = pt.y() < r.top() ? (r.top() - pt.y()) : (pt.y() > r.bottom() ? (pt.y() - r.bottom()) : 0);
    const int dist = dx + dy;
    if (dist < bestDist) {
      bestDist = dist;
      best = candidate;
    }
  }
  return best ? best : QGuiApplication::primaryScreen();
}

#ifdef FFCHAN_HAVE_LAYERSHELLQT
QScreen *findScreenByName(const QString &name) {
  if (name.isEmpty())
    return nullptr;
  for (QScreen *screen : QGuiApplication::screens()) {
    if (screen && screen->name() == name)
      return screen;
  }
  return nullptr;
}

#endif

} // namespace

int AppShell::screenCount() const { return QGuiApplication::screens().size(); }

void AppShell::updateWidget() {
  const bool hadWidget = static_cast<bool>(m_widget);
  if (m_widgetEnabled)
    ensureWidget();
  if (m_widget) {
    const bool show = m_widgetEnabled && !m_quitting;
    if (!show)
      hideDragGhost();
    if (show && hadWidget && !m_widget->isVisible() && m_layerShellActive)
      placeWidget();
    m_widget->setVisible(show);
    if (show) {
#if defined(Q_OS_MAC)
      mac::raiseFloatingWindow(m_widget);
#else
      m_widget->raise();
#endif
    } else {
#if defined(Q_OS_MAC)
      mac::setFloatingDismissMonitor(nullptr, {});
#endif
    }
  }
  if (m_widgetEnabled && !m_quitting)
    scheduleWindowRules();
}

void AppShell::scheduleWindowRules() {
  if (m_layerShellActive || !m_kdeSession || m_kwinRulesApplied || !m_widget)
    return;
  QTimer::singleShot(250, this, &AppShell::applyWidgetWindowRules);
}

void AppShell::applyWidgetWindowRules() {
  if (m_layerShellActive || !m_kdeSession || m_kwinRulesApplied)
    return;
  QString tool = QStandardPaths::findExecutable(QStringLiteral("qdbus6"));
  if (tool.isEmpty())
    tool = QStandardPaths::findExecutable(QStringLiteral("qdbus"));
  if (tool.isEmpty()) {
    if (!m_kwinRulesWarned) {
      m_kwinRulesWarned = true;
      qWarning() << "AppShell: qdbus is missing, the floating widget cannot be kept above other windows";
    }
    return;
  }
  const QString path =
      QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QLatin1String("/ffchan-kwin-window-rules.js");
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    return;
  file.write(kKwinRuleScript);
  if (!file.commit())
    return;

  const auto call = [&tool](const QStringList &arguments) {
    QProcess process;
    process.start(tool, arguments);
    if (!process.waitForFinished(3000))
      return QString();
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
  };
  call({QLatin1String(kKwinService), QLatin1String(kKwinScriptingPath), QLatin1String(kKwinScriptingInterface),
        QStringLiteral("unloadScript"), QLatin1String(kKwinPlugin)});
  const QString idText =
      call({QLatin1String(kKwinService), QLatin1String(kKwinScriptingPath), QLatin1String(kKwinScriptingInterface),
            QStringLiteral("loadScript"), path, QLatin1String(kKwinPlugin)});
  bool ok = false;
  const int scriptId = idText.toInt(&ok);
  if (ok && scriptId >= 0) {
    call({QLatin1String(kKwinService), QStringLiteral("/Scripting/Script%1").arg(scriptId),
          QStringLiteral("org.kde.kwin.Script"), QStringLiteral("run")});
    call({QLatin1String(kKwinService), QStringLiteral("/%1").arg(scriptId), QStringLiteral("org.kde.kwin.Script"),
          QStringLiteral("run")});
  }
  call({QLatin1String(kKwinService), QLatin1String(kKwinScriptingPath), QLatin1String(kKwinScriptingInterface),
        QStringLiteral("start")});
  m_kwinRulesApplied = true;
}

void AppShell::ensureWidget() {
  if (m_widget || !m_engine)
    return;
#if defined(Q_OS_MAC)
  // Must be set before the window is created: it makes Qt request an alpha
  // channel for the floating widget surface, which is what lets the orb and
  // panel float without a window-coloured plate behind them.
  QQuickWindow::setDefaultAlphaBuffer(true);
#endif
  QQmlComponent component(m_engine, QUrl(QLatin1String(kWidgetUrl)));
  if (component.isError()) {
    qWarning() << "AppShell: cannot load the floating widget" << component.errorString();
    return;
  }
  QObject *object = component.create();
  auto *window = qobject_cast<QQuickWindow *>(object);
  if (!window) {
    qWarning() << "AppShell: floating widget is not a window";
    delete object;
    return;
  }
  // QObject parent (not QWindow::setParent, which would make it transient):
  // the widget is destroyed together with the shell, before the QML engine.
  window->QObject::setParent(this);
  window->setTitle(QLatin1String(kWidgetCaption)); // matched by the KWin window rules
#if defined(Q_OS_MAC)
  // The QML surface declares color:transparent, but AppKit keeps the window
  // opaque unless the surface format carries an alpha channel. Without this
  // the NSWindow background (a light grey rounded plate) shows around the orb
  // and along the panel shadow padding.
  QSurfaceFormat widgetFormat = window->format();
  widgetFormat.setAlphaBufferSize(8);
  window->setFormat(widgetFormat);
  window->setColor(Qt::transparent);
  // Qt has no API for an opaque NSWindow or for a native window level, so the
  // AppKit bridge does both here (transparent background + float above other
  // applications on every Space).
  mac::prepareFloatingWindow(window);
#endif
  m_widget = window;
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (m_layerShellActive) {
    if (auto *layerWin = LayerShellQt::Window::get(window)) {
      layerWin->setLayer(LayerShellQt::Window::LayerOverlay);
      layerWin->setAnchors(
          LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorLeft));
      layerWin->setExclusiveZone(-1);
      layerWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
      layerWin->setActivateOnShow(false);
      // KWin maps unknown layer-shell scopes to WindowType::Normal, which makes
      // compositor geometry/window effects (geometry-change, scale, corner shaders)
      // animate every surface resize between fullscreen drag / panel / orb.
      // "dock" classifies the overlay as a special dock surface (no struts since
      // exclusiveZone == -1, still LayerOverlay and OnDemand focus when expanded).
      layerWin->setScope(QStringLiteral("dock"));
      // Choose an explicit target output when known; otherwise ask the
      // compositor for the active screen instead of pinning to Qt's arbitrary
      // first wl_output (which is often a secondary monitor on Wayland).
      QScreen *initialScreen = findScreenByName(getSetting(QStringLiteral("widget/screen")));
      if (!initialScreen && m_mainWindow && m_mainWindow->screen())
        initialScreen = m_mainWindow->screen();
      if (initialScreen) {
        window->setScreen(initialScreen);
        layerWin->setScreen(initialScreen);
      } else {
        layerWin->setWantsToBeOnActiveScreen(true);
      }
    }
    connect(window, &QWindow::screenChanged, this, [this](QScreen *screen) {
      if (!screen || !m_widget || m_layerDragging || m_layerDropPending || m_layerSwitchingScreen)
        return;
      if (m_widget->property("expanded").toBool() || m_widget->property("panelShown").toBool())
        return;
      placeWidget();
    });
  }
#endif
  placeWidget();
}

void AppShell::placeWidget() {
  if (!m_widget)
    return;
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (m_layerShellActive) {
    const QScreen *screen = widgetScreen(m_widget);
    const QRect full = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
    const QRect avail = screen ? screen->availableGeometry() : full;
    int x = getSettingInt(QStringLiteral("widget/x"), -1, -1, 100000);
    int y = getSettingInt(QStringLiteral("widget/y"), -1, -1, 100000);
    if (x < 0 || y < 0) {
      x = (avail.x() - full.x()) + avail.width() - kWidgetSize - 24;
      y = qMax(24, (avail.y() - full.y()) + 24);
    }
    m_layerX = qBound(8, x, qMax(8, full.width() - kWidgetSize - 8));
    m_layerY = qBound(8, y, qMax(8, full.height() - kWidgetSize - 8));
    m_widget->resize(kWidgetSize, kWidgetSize);
    if (auto *layerWin = LayerShellQt::Window::get(m_widget)) {
      layerWin->setDesiredSize(QSize(kWidgetSize, kWidgetSize));
      layerWin->setMargins(QMargins(m_layerX, m_layerY, 0, 0));
    }
    m_widget->update();
    emit layerGeometryChanged();
    return;
  }
#endif
  if (m_wayland)
    return;
  const int width = m_widget->width() > 0 ? m_widget->width() : kWidgetSize;
  const int height = m_widget->height() > 0 ? m_widget->height() : kWidgetSize;
  // Windows and X11 virtual desktops use negative coordinates for monitors
  // placed left of or above the primary display, so check key presence instead
  // of treating x/y < 0 as unset.
  const QString rawX = getSetting(QStringLiteral("widget/x"));
  const QString rawY = getSetting(QStringLiteral("widget/y"));
  bool hasX = false;
  bool hasY = false;
  int x = rawX.toInt(&hasX);
  int y = rawY.toInt(&hasY);
  const bool hasSavedPos = hasX && hasY && !(x == -1 && y == -1);
  QScreen *screen = hasSavedPos ? QGuiApplication::screenAt(QPoint(x + width / 2, y + height / 2)) : nullptr;
  if (!screen) {
    screen = (m_mainWindow && m_mainWindow->screen()) ? m_mainWindow->screen() : QGuiApplication::primaryScreen();
    if (!screen)
      return;
    const QRect area = screen->availableGeometry();
    x = area.x() + area.width() - width - 24;
    y = area.y() + 24;
  }
  const QRect area = screen->availableGeometry();
  x = qBound(area.left(), x, qMax(area.left(), area.right() - width + 1));
  y = qBound(area.top(), y, qMax(area.top(), area.bottom() - height + 1));
  m_widget->setPosition(x, y);
}

void AppShell::saveWidgetPosition(int x, int y) {
  if (m_wayland && !m_layerShellActive)
    return;
  setSetting(QStringLiteral("widget/x"), x);
  setSetting(QStringLiteral("widget/y"), y);
}

QPoint AppShell::cursorPos() const { return QCursor::pos(); }

QPoint AppShell::clampWidgetPos(int x, int y, int w, int h, bool dragging) const {
  const QPoint center(x + w / 2, y + h / 2);
  QScreen *screen = QGuiApplication::screenAt(center);
  if (!screen && dragging)
    screen = QGuiApplication::screenAt(QCursor::pos());
  if (!screen)
    screen = nearestScreenForPoint(center);
  if (!screen)
    return QPoint(x, y);

  const QRect area = screen->availableGeometry();
  const int maxX = qMax(area.left(), area.right() - w + 1);
  const int maxY = qMax(area.top(), area.bottom() - h + 1);
  if (!dragging || QGuiApplication::screens().size() <= 1)
    return QPoint(qBound(area.left(), x, maxX), qBound(area.top(), y, maxY));

  // During a multi-monitor drag, only clamp edges that face the outer boundary
  // of the virtual desktop; internal seams stay open so the widget slides
  // smoothly across monitors (with a small tolerance for Windows mixed-DPI
  // logical coordinate rounding between adjacent displays).
  const QRect geom = screen->geometry();
  const int probeY = qBound(geom.top(), center.y(), geom.bottom());
  const int probeX = qBound(geom.left(), center.x(), geom.right());
  const auto hasNeighbor = [](int px, int py) {
    return QGuiApplication::screenAt(QPoint(px, py)) != nullptr;
  };
  const bool hasLeft = hasNeighbor(geom.left() - 1, probeY) || hasNeighbor(geom.left() - 6, probeY);
  const bool hasRight = hasNeighbor(geom.right() + 1, probeY) || hasNeighbor(geom.right() + 6, probeY);
  const bool hasTop = hasNeighbor(probeX, geom.top() - 1) || hasNeighbor(probeX, geom.top() - 6);
  const bool hasBottom = hasNeighbor(probeX, geom.bottom() + 1) || hasNeighbor(probeX, geom.bottom() + 6);

  int cx = x;
  int cy = y;
  if (!hasLeft && cx < area.left())
    cx = area.left();
  if (!hasRight && cx > maxX)
    cx = maxX;
  if (!hasTop && cy < area.top())
    cy = area.top();
  if (!hasBottom && cy > maxY)
    cy = maxY;
  return QPoint(cx, cy);
}

void AppShell::moveWidgetToNextScreen() {
  if (!m_widget)
    return;
  const QList<QScreen *> screens = QGuiApplication::screens();
  if (screens.size() < 2)
    return;
  const auto scaleCoord = [](int pos, int curMin, int curSpan, int dstMin, int dstSpan, int size) {
    const int curMax = qMax(1, curSpan - size);
    const int dstMax = qMax(1, dstSpan - size);
    const qreal ratio = qBound(0.0, static_cast<qreal>(pos - curMin) / static_cast<qreal>(curMax), 1.0);
    return dstMin + qRound(ratio * static_cast<qreal>(dstMax));
  };

#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (m_layerShellActive) {
    const QScreen *current = widgetScreen(m_widget);
    const int idx = current ? screens.indexOf(const_cast<QScreen *>(current)) : -1;
    QScreen *next = screens.at((idx + 1) % screens.size());
    if (!next || next == current)
      return;

    const QRect curRect = current ? current->geometry() : QRect(0, 0, 1920, 1080);
    const QRect dstRect = next->geometry();
    const bool expanded = m_widget->property("panelShown").toBool();
    if (expanded) {
      const int panelW = qMax(kWidgetSize, m_widget->width());
      const int panelH = qMax(kWidgetSize, m_widget->height());
      const int curPx = m_widget->property("panelPosX").toInt();
      const int curPy = m_widget->property("panelPosY").toInt();
      const int anchorX = m_widget->property("anchorX").toInt();
      const int anchorY = m_widget->property("anchorY").toInt();
      const int dstPx = scaleCoord(curPx, 8, curRect.width() - 16, 8, dstRect.width() - 16, panelW);
      const int dstPy = scaleCoord(curPy, 8, curRect.height() - 16, 8, dstRect.height() - 16, panelH);
      relocateLayerWidgetToScreen(next, dstPx + anchorX, dstPy + anchorY, true, dstPx, dstPy, panelW, panelH);
    } else {
      const int dstX = scaleCoord(m_layerX, 8, curRect.width() - 16, 8, dstRect.width() - 16, kWidgetSize);
      const int dstY = scaleCoord(m_layerY, 8, curRect.height() - 16, 8, dstRect.height() - 16, kWidgetSize);
      relocateLayerWidgetToScreen(next, dstX, dstY, false, dstX, dstY, kWidgetSize, kWidgetSize);
    }
    return;
  }
#endif
  if (m_wayland)
    return;
  QScreen *current = QGuiApplication::screenAt(m_widget->geometry().center());
  if (!current)
    current = widgetScreen(m_widget);
  const int idx = current ? screens.indexOf(current) : -1;
  QScreen *next = screens.at((idx + 1) % screens.size());
  if (!next || next == current)
    return;

  const QRect curArea = current ? current->availableGeometry() : QRect(0, 0, 1920, 1080);
  const QRect dstArea = next->availableGeometry();
  const bool separatePanel = m_widget->property("separatePanelWindow").toBool();
  const int w = qMax(kWidgetSize, m_widget->width());
  const int h = qMax(kWidgetSize, m_widget->height());
  const int dstX = scaleCoord(m_widget->x(), curArea.x(), curArea.width(), dstArea.x(), dstArea.width(), w);
  const int dstY = scaleCoord(m_widget->y(), curArea.y(), curArea.height(), dstArea.y(), dstArea.height(), h);
  m_widget->setPosition(dstX, dstY);
  const bool expanded = m_widget->property("panelShown").toBool();
  const int orbX = (!separatePanel && expanded) ? dstX + m_widget->property("anchorX").toInt() : dstX;
  const int orbY = (!separatePanel && expanded) ? dstY + m_widget->property("anchorY").toInt() : dstY;
  m_widget->setProperty("orbX", orbX);
  m_widget->setProperty("orbY", orbY);
  if (separatePanel && expanded)
    QMetaObject::invokeMethod(m_widget, "syncPanelToOrb", Qt::DirectConnection);
  saveWidgetPosition(orbX, orbY);
}

void AppShell::setLayerWidgetRect(int x, int y, int w, int h) {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget || m_layerDragging)
    return;
  const QScreen *screen = widgetScreen(m_widget);
  const QRect full = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
  const int cx = qBound(8, x, qMax(8, full.width() - w - 8));
  const int cy = qBound(8, y, qMax(8, full.height() - h - 8));
  if (auto *layerWin = LayerShellQt::Window::get(m_widget)) {
    layerWin->setMargins(QMargins(cx, cy, 0, 0));
    layerWin->setDesiredSize(QSize(w, h));
  }
  m_widget->update();
#else
  Q_UNUSED(x)
  Q_UNUSED(y)
  Q_UNUSED(w)
  Q_UNUSED(h)
#endif
}

void AppShell::setLayerInteractive(bool interactive) {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget)
    return;
  if (auto *layerWin = LayerShellQt::Window::get(m_widget)) {
    layerWin->setKeyboardInteractivity(interactive ? LayerShellQt::Window::KeyboardInteractivityOnDemand
                                                   : LayerShellQt::Window::KeyboardInteractivityNone);
  }
  m_widget->update();
  if (interactive)
    m_widget->requestActivate();
#else
  Q_UNUSED(interactive)
#endif
}

void AppShell::setWidgetGeometry(int x, int y, int w, int h) {
  if (!m_widget || m_wayland || m_layerShellActive)
    return;
  m_widget->setGeometry(x, y, qMax(kWidgetSize, w), qMax(kWidgetSize, h));
}

void AppShell::setWidgetInteractive(bool interactive) {
  if (!m_widget)
    return;
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (m_layerShellActive) {
    setLayerInteractive(interactive);
    return;
  }
#endif
#if !defined(Q_OS_MAC)
  // On macOS every setFlag() on a visible window rebuilds the native window,
  // which drops the floating level installed for WindowStaysOnTopHint and can
  // leave the widget behind other applications. QML limits interaction through
  // interactionEnabled, so keep the flags stable there.
  m_widget->setFlag(Qt::WindowDoesNotAcceptFocus, !interactive);
#endif
  if (interactive) {
#if defined(Q_OS_MAC)
    // Order the non-activating panel forward without requestActivate(), which
    // on Cocoa activates NSApp and pulls the main window above other apps.
    mac::raiseFloatingWindow(m_widget);
    QPointer<QQuickWindow> widgetPtr(m_widget);
    mac::setFloatingDismissMonitor(m_widget, [widgetPtr] {
      if (widgetPtr)
        QMetaObject::invokeMethod(widgetPtr, "collapseIfUnpinned", Qt::QueuedConnection);
    });
#else
    m_widget->raise();
    m_widget->requestActivate();
#endif
  } else {
#if defined(Q_OS_MAC)
    mac::setFloatingDismissMonitor(nullptr, {});
#endif
  }
}

void AppShell::ensureTrayMenuWindow() {
  if (m_trayMenuWin || !m_engine)
    return;
  QQmlComponent component(m_engine, QUrl(QLatin1String(kTrayMenuUrl)));
  if (component.isError()) {
    qWarning() << "AppShell: cannot load tray menu" << component.errorString();
    return;
  }
  QObject *object = component.create();
  auto *window = qobject_cast<QQuickWindow *>(object);
  if (!window) {
    qWarning() << "AppShell: tray menu is not a window";
    delete object;
    return;
  }
  window->QObject::setParent(this);
  m_trayMenuWin = window;
}

void AppShell::showTrayContextMenu(const QPoint &globalPos) {
  ensureTrayMenuWindow();
  if (!m_trayMenuWin)
    return;
  QScreen *screen = QGuiApplication::screenAt(globalPos);
  if (!screen)
    screen = QGuiApplication::primaryScreen();
  const QRect bounds = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
  const int pad = m_trayMenuWin->property("pad").toInt();
  const int cardW = qMax(160, m_trayMenuWin->width() - pad * 2);
  const int cardH = qMax(120, m_trayMenuWin->height() - pad * 2);
  int x = globalPos.x();
  if (x + cardW > bounds.right() - 8)
    x = globalPos.x() - cardW;
  x = qBound(bounds.left() + 8, x, qMax(bounds.left() + 8, bounds.right() - cardW - 8));
  int y = globalPos.y() - cardH - 6;
  if (y < bounds.top() + 8)
    y = globalPos.y() + 6;
  y = qBound(bounds.top() + 8, y, qMax(bounds.top() + 8, bounds.bottom() - cardH - 8));
  QMetaObject::invokeMethod(m_trayMenuWin, "openAt", Qt::DirectConnection, Q_ARG(QVariant, x), Q_ARG(QVariant, y));
}

} // namespace FFChan
