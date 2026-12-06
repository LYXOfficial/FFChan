#include "app/AppShell.h"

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
#include <QTimer>
#include <QUrl>

#include <limits>

#ifdef FFCHAN_HAVE_LAYERSHELLQT
#include <LayerShellQt/Window>
#endif

namespace FFChan {

namespace {

constexpr auto kWidgetUrl = "qrc:/qml/components/FloatingDropWidget.qml";
#ifdef FFCHAN_HAVE_LAYERSHELLQT
constexpr auto kDragGhostUrl = "qrc:/qml/components/FloatingDragGhost.qml";
#endif
constexpr auto kTrayMenuUrl = "qrc:/qml/components/TrayContextMenu.qml";
// Must stay in sync with FloatingDropWidget.orbSize (50 + 2 * orbMargin).
constexpr int kWidgetSize = 78;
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

QScreen *widgetScreen(const QQuickWindow *widget) {
  if (widget && widget->screen())
    return widget->screen();
  return QGuiApplication::primaryScreen();
}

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

QScreen *resolveCrossScreenTarget(const QScreen *currentScreen, const QPoint &globalPointer) {
  if (!currentScreen || QGuiApplication::screens().size() <= 1)
    return nullptr;
  const QRect src = currentScreen->geometry();
  if (src.contains(globalPointer))
    return nullptr;
  if (QScreen *exact = QGuiApplication::screenAt(globalPointer))
    return exact != currentScreen ? exact : nullptr;

  // Adjacent monitors may differ in height or vertical offset, leaving a dead
  // zone past the shared edge where screenAt() returns null. Look for the
  // closest other screen lying in the direction the pointer exited src.
  const bool exitedLeft = globalPointer.x() < src.left();
  const bool exitedRight = globalPointer.x() > src.right();
  const bool exitedTop = globalPointer.y() < src.top();
  const bool exitedBottom = globalPointer.y() > src.bottom();
  QScreen *best = nullptr;
  int bestDist = std::numeric_limits<int>::max();
  for (QScreen *candidate : QGuiApplication::screens()) {
    if (!candidate || candidate == currentScreen)
      continue;
    const QRect r = candidate->geometry();
    const bool matchesDirection = (exitedRight && r.left() >= src.right()) || (exitedLeft && r.right() <= src.left()) ||
                                  (exitedBottom && r.top() >= src.bottom()) || (exitedTop && r.bottom() <= src.top());
    if (!matchesDirection)
      continue;
    const int dx = globalPointer.x() < r.left() ? (r.left() - globalPointer.x())
                                                : (globalPointer.x() > r.right() ? (globalPointer.x() - r.right()) : 0);
    const int dy = globalPointer.y() < r.top()
                       ? (r.top() - globalPointer.y())
                       : (globalPointer.y() > r.bottom() ? (globalPointer.y() - r.bottom()) : 0);
    const int dist = dx + dy;
    if (dist < bestDist) {
      bestDist = dist;
      best = candidate;
    }
  }
  return best;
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
    if (show)
      m_widget->raise();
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

QVariantMap AppShell::widgetScreenBounds() const {
  const QScreen *screen = nullptr;
  if (!m_layerShellActive && !m_wayland && m_widget)
    screen = QGuiApplication::screenAt(m_widget->geometry().center());
  if (!screen)
    screen = widgetScreen(m_widget);
  const QRect full = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
  const QRect avail = screen ? screen->availableGeometry() : full;
  QVariantMap out;
  if (m_layerShellActive) {
    out.insert(QStringLiteral("x"), 0);
    out.insert(QStringLiteral("y"), 0);
    out.insert(QStringLiteral("width"), full.width());
    out.insert(QStringLiteral("height"), full.height());
    out.insert(QStringLiteral("availX"), avail.x() - full.x());
    out.insert(QStringLiteral("availY"), avail.y() - full.y());
    out.insert(QStringLiteral("availWidth"), avail.width());
    out.insert(QStringLiteral("availHeight"), avail.height());
  } else {
    out.insert(QStringLiteral("x"), full.x());
    out.insert(QStringLiteral("y"), full.y());
    out.insert(QStringLiteral("width"), full.width());
    out.insert(QStringLiteral("height"), full.height());
    out.insert(QStringLiteral("availX"), avail.x());
    out.insert(QStringLiteral("availY"), avail.y());
    out.insert(QStringLiteral("availWidth"), avail.width());
    out.insert(QStringLiteral("availHeight"), avail.height());
  }
  return out;
}

void AppShell::beginLayerDrag() {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget)
    return;
  const QScreen *screen = widgetScreen(m_widget);
  const QRect full = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
  m_layerDragging = true;
  m_layerGrowInFlight = true;
  m_layerDragWidth = full.width();
  m_layerDragHeight = full.height();
  // Grow the surface where it stands. Margins are deliberately left alone here:
  // moving them in the same commit as the old 60px buffer is what made the orb
  // flash in the screen corner when a drag started.
  if (auto *layerWin = LayerShellQt::Window::get(m_widget))
    layerWin->setDesiredSize(full.size());
  m_widget->update();
#endif
}

void AppShell::beginLayerExpand(int w, int h) {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget)
    return;
  // Resize where the orb currently is; setLayerWidgetRect() moves the surface
  // to the panel rect only once the panel-sized buffer exists.
  if (auto *layerWin = LayerShellQt::Window::get(m_widget))
    layerWin->setDesiredSize(QSize(w, h));
  m_widget->update();
#else
  Q_UNUSED(w)
  Q_UNUSED(h)
#endif
}

void AppShell::beginLayerCollapse() {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget || m_layerDragging)
    return;
  // Shrink the surface in place first; once the orb-sized configure arrives,
  // setLayerWidgetRect() moves the margins onto the orb in the same commit as
  // the small buffer so the compositor never sees a panel-sized buffer moved
  // past the screen edge.
  if (auto *layerWin = LayerShellQt::Window::get(m_widget))
    layerWin->setDesiredSize(QSize(kWidgetSize, kWidgetSize));
  m_widget->update();
#endif
}

void AppShell::enterLayerDragSurface() {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget)
    return;
  m_layerGrowInFlight = false;
  if (auto *layerWin = LayerShellQt::Window::get(m_widget)) {
    layerWin->setMargins(QMargins(0, 0, 0, 0));
    layerWin->setDesiredSize(QSize(m_layerDragWidth, m_layerDragHeight));
  }
  // The next commit carries the new margins together with a fullscreen buffer,
  // so the widget never renders at the old size in the new place.
  m_widget->update();
#endif
}

void AppShell::ensureDragGhost() {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (m_dragGhost || !m_layerShellActive || !m_engine)
    return;
  QQmlComponent component(m_engine, QUrl(QLatin1String(kDragGhostUrl)));
  if (component.isError()) {
    qWarning() << "AppShell: cannot load drag ghost" << component.errorString();
    return;
  }
  QObject *object = component.create();
  auto *window = qobject_cast<QQuickWindow *>(object);
  if (!window) {
    delete object;
    return;
  }
  window->QObject::setParent(this);
  m_dragGhost = window;
  if (auto *layerWin = LayerShellQt::Window::get(window)) {
    layerWin->setLayer(LayerShellQt::Window::LayerOverlay);
    layerWin->setAnchors(
        LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorLeft));
    layerWin->setExclusiveZone(-1);
    layerWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layerWin->setActivateOnShow(false);
    layerWin->setScope(QStringLiteral("dock"));
  }
#endif
}

void AppShell::hideDragGhost() {
  m_dragGhostScreen = nullptr;
  if (m_dragGhost && m_dragGhost->isVisible())
    m_dragGhost->setVisible(false);
}

bool AppShell::updateLayerDragPreview(int orbX, int orbY, bool expanded, int panelX, int panelY, int panelW, int panelH,
                                      int pointerX, int pointerY) {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget || !m_layerDragging) {
    hideDragGhost();
    return false;
  }
  const QScreen *currentScreen = widgetScreen(m_widget);
  if (!currentScreen || QGuiApplication::screens().size() <= 1) {
    hideDragGhost();
    return false;
  }
  const QRect srcRect = currentScreen->geometry();
  const QPoint globalPointer = srcRect.topLeft() + QPoint(pointerX, pointerY);
  QScreen *targetScreen = resolveCrossScreenTarget(currentScreen, globalPointer);
  if (!targetScreen) {
    hideDragGhost();
    return false;
  }

  ensureDragGhost();
  if (!m_dragGhost)
    return false;

  const QRect dstRect = targetScreen->geometry();
  const int ghostW = expanded ? qMax(kWidgetSize, panelW) : kWidgetSize;
  const int ghostH = expanded ? qMax(kWidgetSize, panelH) : kWidgetSize;
  const int rawX = expanded ? panelX : orbX;
  const int rawY = expanded ? panelY : orbY;
  const int dstX = qBound(8, srcRect.x() + rawX - dstRect.x(), qMax(8, dstRect.width() - ghostW - 8));
  const int dstY = qBound(8, srcRect.y() + rawY - dstRect.y(), qMax(8, dstRect.height() - ghostH - 8));
  const QSize ghostSize(ghostW, ghostH);

  m_dragGhost->setProperty("expandedPreview", expanded);
  const bool needRemap = !m_dragGhost->isVisible() || m_dragGhostScreen != targetScreen;
  if (needRemap) {
    if (m_dragGhost->isVisible())
      m_dragGhost->setVisible(false);
    m_dragGhost->destroy();
    m_dragGhost->setScreen(targetScreen);
    if (auto *layerWin = LayerShellQt::Window::get(m_dragGhost)) {
      layerWin->setScreen(targetScreen);
      layerWin->setDesiredSize(ghostSize);
      layerWin->setMargins(QMargins(dstX, dstY, 0, 0));
    }
    m_dragGhost->resize(ghostSize);
    m_dragGhost->setVisible(true);
    m_dragGhostScreen = targetScreen;
  } else {
    if (auto *layerWin = LayerShellQt::Window::get(m_dragGhost)) {
      if (m_dragGhost->size() != ghostSize) {
        layerWin->setDesiredSize(ghostSize);
        m_dragGhost->resize(ghostSize);
      }
      layerWin->setMargins(QMargins(dstX, dstY, 0, 0));
    }
    m_dragGhost->update();
  }
  return true;
#else
  Q_UNUSED(orbX)
  Q_UNUSED(orbY)
  Q_UNUSED(expanded)
  Q_UNUSED(panelX)
  Q_UNUSED(panelY)
  Q_UNUSED(panelW)
  Q_UNUSED(panelH)
  Q_UNUSED(pointerX)
  Q_UNUSED(pointerY)
  return false;
#endif
}

bool AppShell::relocateLayerWidgetToScreen(QScreen *target, int orbX, int orbY, bool expanded, int panelX, int panelY,
                                           int panelW, int panelH) {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget || !target)
    return false;
  const QRect dst = target->geometry();
  const int dstPanelW = expanded ? qMax(kWidgetSize, panelW) : kWidgetSize;
  const int dstPanelH = expanded ? qMax(kWidgetSize, panelH) : kWidgetSize;
  const int dstPanelX = expanded ? qBound(8, panelX, qMax(8, dst.width() - dstPanelW - 8)) : 0;
  const int dstPanelY = expanded ? qBound(8, panelY, qMax(8, dst.height() - dstPanelH - 8)) : 0;
  const int anchorX = orbX - panelX;
  const int anchorY = orbY - panelY;
  const int dstOrbX = expanded ? qBound(8, dstPanelX + anchorX, qMax(8, dst.width() - kWidgetSize - 8))
                               : qBound(8, orbX, qMax(8, dst.width() - kWidgetSize - 8));
  const int dstOrbY = expanded ? qBound(8, dstPanelY + anchorY, qMax(8, dst.height() - kWidgetSize - 8))
                               : qBound(8, orbY, qMax(8, dst.height() - kWidgetSize - 8));
  const int dstSurfaceX = expanded ? dstPanelX : dstOrbX;
  const int dstSurfaceY = expanded ? dstPanelY : dstOrbY;
  const QSize targetSize(dstPanelW, dstPanelH);

  m_layerDropPending = false;
  m_layerDragging = false;
  m_layerGrowInFlight = false;
  m_layerX = dstOrbX;
  m_layerY = dstOrbY;
  saveWidgetPosition(m_layerX, m_layerY);
  setSetting(QStringLiteral("widget/screen"), target->name());

  const bool wasVisible = m_widget->isVisible();
  m_layerSwitchingScreen = true;
  emit layerSwitchingScreenChanged();
  if (m_shadowController)
    m_shadowController->update(m_widget, 16, 0, false);
  if (wasVisible)
    m_widget->setVisible(false);

  // Sync QML geometry and drag flags before mapping on the new output so the
  // very first frame on the target screen renders in the exact local rect.
  emit layerSurfaceRelocated(dstSurfaceX, dstSurfaceY, expanded, dstPanelX, dstPanelY);

  // Defer platform surface teardown and re-creation onto the next event-loop
  // turn so an active MouseArea::onReleased handler unwinds cleanly first, and
  // keep the drag ghost visible on the target screen until the real surface is
  // mapped so the drop has zero blink.
  QTimer::singleShot(0, this, [this, target = QPointer<QScreen>(target), dstSurfaceX, dstSurfaceY, targetSize, expanded,
                               wasVisible]() {
    if (!m_widget || !target) {
      hideDragGhost();
      m_layerSwitchingScreen = false;
      emit layerSwitchingScreenChanged();
      return;
    }
    m_widget->destroy();
    m_widget->setScreen(target);
    if (auto *layerWin = LayerShellQt::Window::get(m_widget)) {
      layerWin->setScreen(target);
      layerWin->setDesiredSize(targetSize);
      layerWin->setMargins(QMargins(dstSurfaceX, dstSurfaceY, 0, 0));
    }
    m_widget->resize(targetSize);
    if (wasVisible && m_widgetEnabled && !m_quitting) {
      m_widget->setVisible(true);
      m_widget->raise();
      if (expanded)
        setLayerInteractive(true);
    }
    hideDragGhost();
    m_layerSwitchingScreen = false;
    emit layerSwitchingScreenChanged();
    m_widget->update();
    emit layerGeometryChanged();
  });
  return true;
#else
  Q_UNUSED(target)
  Q_UNUSED(orbX)
  Q_UNUSED(orbY)
  Q_UNUSED(expanded)
  Q_UNUSED(panelX)
  Q_UNUSED(panelY)
  Q_UNUSED(panelW)
  Q_UNUSED(panelH)
  return false;
#endif
}

bool AppShell::endLayerDrag(int orbX, int orbY, bool expanded, int panelX, int panelY, int panelW, int panelH,
                            int pointerX, int pointerY, bool allowScreenSwitch) {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget)
    return false;
  if (allowScreenSwitch) {
    const QScreen *currentScreen = widgetScreen(m_widget);
    if (currentScreen && QGuiApplication::screens().size() > 1) {
      const QRect srcRect = currentScreen->geometry();
      const QPoint globalPointer = srcRect.topLeft() + QPoint(pointerX, pointerY);
      if (QScreen *targetScreen = resolveCrossScreenTarget(currentScreen, globalPointer)) {
        const QRect dstRect = targetScreen->geometry();
        const int dstOrbX = srcRect.x() + orbX - dstRect.x();
        const int dstOrbY = srcRect.y() + orbY - dstRect.y();
        const int dstPanelX = srcRect.x() + panelX - dstRect.x();
        const int dstPanelY = srcRect.y() + panelY - dstRect.y();
        return relocateLayerWidgetToScreen(targetScreen, dstOrbX, dstOrbY, expanded, dstPanelX, dstPanelY, panelW,
                                             panelH);
      }
    }
  }
  hideDragGhost();
  const bool growInFlight = m_layerGrowInFlight;
  m_layerGrowInFlight = false;
  m_layerDropPending = true;
  m_layerDropOrbX = orbX;
  m_layerDropOrbY = orbY;
  m_layerDropExpanded = expanded;
  m_layerDropPanelX = panelX;
  m_layerDropPanelY = panelY;
  m_layerDropPanelW = panelW;
  m_layerDropPanelH = panelH;
  const QSize target = expanded ? QSize(panelW, panelH) : QSize(kWidgetSize, kWidgetSize);
  if (auto *layerWin = LayerShellQt::Window::get(m_widget))
    layerWin->setDesiredSize(target);
  m_widget->update();
  if (!growInFlight && m_widget->size() == target)
    finishLayerDrag(); // nothing for the compositor to resize
  return false;
#else
  // Without LayerShellQt the platform window is positioned directly, so the
  // drag geometry arguments have no consumer here.
  Q_UNUSED(orbX)
  Q_UNUSED(orbY)
  Q_UNUSED(expanded)
  Q_UNUSED(panelX)
  Q_UNUSED(panelY)
  Q_UNUSED(panelW)
  Q_UNUSED(panelH)
  Q_UNUSED(pointerX)
  Q_UNUSED(pointerY)
  Q_UNUSED(allowScreenSwitch)
  return false;
#endif
}

void AppShell::finishLayerDrag() {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerDropPending || !m_layerShellActive || !m_widget) {
    m_layerDragging = false;
    m_layerGrowInFlight = false;
    return;
  }
  m_layerDropPending = false;
  m_layerDragging = false;
  m_layerGrowInFlight = false;
  const QScreen *screen = widgetScreen(m_widget);
  const QRect full = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
  m_layerX = qBound(8, m_layerDropOrbX, qMax(8, full.width() - kWidgetSize - 8));
  m_layerY = qBound(8, m_layerDropOrbY, qMax(8, full.height() - kWidgetSize - 8));
  saveWidgetPosition(m_layerX, m_layerY);
  if (screen)
    setSetting(QStringLiteral("widget/screen"), screen->name());
  if (auto *layerWin = LayerShellQt::Window::get(m_widget)) {
    if (m_layerDropExpanded) {
      const int clampedPx = qBound(8, m_layerDropPanelX, qMax(8, full.width() - m_layerDropPanelW - 8));
      const int clampedPy = qBound(8, m_layerDropPanelY, qMax(8, full.height() - m_layerDropPanelH - 8));
      layerWin->setMargins(QMargins(clampedPx, clampedPy, 0, 0));
      layerWin->setDesiredSize(QSize(m_layerDropPanelW, m_layerDropPanelH));
    } else {
      layerWin->setMargins(QMargins(m_layerX, m_layerY, 0, 0));
      layerWin->setDesiredSize(QSize(kWidgetSize, kWidgetSize));
    }
  }
  m_widget->update();
  emit layerGeometryChanged();
#else
  m_layerDragging = false;
  m_layerGrowInFlight = false;
  m_layerDropPending = false;
#endif
}

void AppShell::cancelLayerDrag() {
  hideDragGhost();
  m_layerDragging = false;
  m_layerGrowInFlight = false;
  m_layerDropPending = false;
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
  const int w = qMax(kWidgetSize, m_widget->width());
  const int h = qMax(kWidgetSize, m_widget->height());
  const int dstX = scaleCoord(m_widget->x(), curArea.x(), curArea.width(), dstArea.x(), dstArea.width(), w);
  const int dstY = scaleCoord(m_widget->y(), curArea.y(), curArea.height(), dstArea.y(), dstArea.height(), h);
  m_widget->setPosition(dstX, dstY);
  const bool expanded = m_widget->property("panelShown").toBool();
  const int orbX = expanded ? dstX + m_widget->property("anchorX").toInt() : dstX;
  const int orbY = expanded ? dstY + m_widget->property("anchorY").toInt() : dstY;
  m_widget->setProperty("orbX", orbX);
  m_widget->setProperty("orbY", orbY);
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

void AppShell::setWidgetInteractive(bool interactive) {
  if (!m_widget)
    return;
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (m_layerShellActive) {
    setLayerInteractive(interactive);
    return;
  }
#endif
  m_widget->setFlag(Qt::WindowDoesNotAcceptFocus, !interactive);
  if (interactive) {
    m_widget->raise();
    m_widget->requestActivate();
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
