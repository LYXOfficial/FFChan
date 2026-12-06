#include "app/AppShell.h"

#include "app/AppShellWidgetInternal.h"
#include "app/Settings.h"
#include "app/WindowShadow.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QUrl>

#include <limits>

#ifdef FFCHAN_HAVE_LAYERSHELLQT
#include <LayerShellQt/Window>
#endif

namespace FFChan {

namespace {

#ifdef FFCHAN_HAVE_LAYERSHELLQT
constexpr auto kDragGhostUrl = "qrc:/qml/components/FloatingDragGhost.qml";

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
  QTimer::singleShot(
      0, this,
      [this, target = QPointer<QScreen>(target), dstSurfaceX, dstSurfaceY, targetSize, expanded, wasVisible]() {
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

} // namespace FFChan
