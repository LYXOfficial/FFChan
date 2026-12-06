// Shared between AppShellWidget.cpp and AppShellLayerWidget.cpp.
//
// The floating-widget layer-shell drag/relocate machine lives in its own
// translation unit to stay inside the file-length budget; these helpers and
// the widget-size constant are used from both sides.
#pragma once

#include <QGuiApplication>
#include <QPoint>
#include <QQuickWindow>
#include <QScreen>

namespace FFChan {

// Must stay in sync with FloatingDropWidget.orbSize (50 + 2 * orbMargin).
inline constexpr int kWidgetSize = 78;

inline QScreen *widgetScreen(const QQuickWindow *widget) {
  if (widget && widget->screen())
    return widget->screen();
  return QGuiApplication::primaryScreen();
}

} // namespace FFChan
