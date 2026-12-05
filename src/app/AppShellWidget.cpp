#include "app/AppShell.h"

#include "app/Settings.h"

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

#ifdef FFCHAN_HAVE_LAYERSHELLQT
#include <LayerShellQt/Window>
#endif

namespace FFChan {

namespace {

constexpr auto kWidgetUrl = "qrc:/qml/components/FloatingDropWidget.qml";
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

} // namespace

void AppShell::updateWidget() {
  if (m_widgetEnabled)
    ensureWidget();
  if (m_widget) {
    m_widget->setVisible(m_widgetEnabled && !m_quitting);
    if (m_widgetEnabled && !m_quitting)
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
      layerWin->setScope(QStringLiteral("ffchan-widget"));
    }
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
  int x = getSettingInt(QStringLiteral("widget/x"), -1, -1, 100000);
  int y = getSettingInt(QStringLiteral("widget/y"), -1, -1, 100000);
  QScreen *screen = x >= 0 && y >= 0 ? QGuiApplication::screenAt(QPoint(x + width / 2, y + height / 2)) : nullptr;
  if (!screen) {
    screen = QGuiApplication::primaryScreen();
    if (!screen)
      return;
    const QRect area = screen->availableGeometry();
    x = area.x() + area.width() - width - 24;
    y = area.y() + 24;
  }
  const QRect area = screen->availableGeometry();
  x = qBound(area.left() - width + 24, x, area.right() - 24);
  y = qBound(area.top() - height + 24, y, area.bottom() - 24);
  m_widget->setPosition(x, y);
}

void AppShell::saveWidgetPosition(int x, int y) {
  if (m_wayland && !m_layerShellActive)
    return;
  setSetting(QStringLiteral("widget/x"), x);
  setSetting(QStringLiteral("widget/y"), y);
}

QPoint AppShell::cursorPos() const { return QCursor::pos(); }

QVariantMap AppShell::widgetScreenBounds() const {
  const QScreen *screen = widgetScreen(m_widget);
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

void AppShell::enterLayerDragSurface() {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget)
    return;
  if (auto *layerWin = LayerShellQt::Window::get(m_widget)) {
    layerWin->setMargins(QMargins(0, 0, 0, 0));
    layerWin->setDesiredSize(QSize(m_layerDragWidth, m_layerDragHeight));
  }
  // The next commit carries the new margins together with a fullscreen buffer,
  // so the widget never renders at the old size in the new place.
  m_widget->update();
#endif
}

void AppShell::endLayerDrag(int orbX, int orbY, bool expanded, int panelX, int panelY, int panelW, int panelH) {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerShellActive || !m_widget)
    return;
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
  if (m_widget->size() == target)
    finishLayerDrag(); // nothing for the compositor to resize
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
#endif
}

void AppShell::finishLayerDrag() {
#ifdef FFCHAN_HAVE_LAYERSHELLQT
  if (!m_layerDropPending || !m_layerShellActive || !m_widget) {
    m_layerDragging = false;
    return;
  }
  m_layerDropPending = false;
  m_layerDragging = false;
  const QScreen *screen = widgetScreen(m_widget);
  const QRect full = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
  m_layerX = qBound(8, m_layerDropOrbX, qMax(8, full.width() - kWidgetSize - 8));
  m_layerY = qBound(8, m_layerDropOrbY, qMax(8, full.height() - kWidgetSize - 8));
  saveWidgetPosition(m_layerX, m_layerY);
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
  m_layerDropPending = false;
#endif
}

void AppShell::cancelLayerDrag() {
  m_layerDragging = false;
  m_layerDropPending = false;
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
