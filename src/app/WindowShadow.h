#pragma once

#include <QObject>

class QWindow;

namespace FFChan {

// Attaches native compositor drop shadows on Linux (via KWindowShadow:
// org_kde_kwin_shadow on Wayland, _KDE_NET_WM_SHADOW on X11). Windows draws
// its own drop shadow in QML via MultiEffect.
class WindowShadowController : public QObject {
  Q_OBJECT
public:
  explicit WindowShadowController(QObject *parent = nullptr);
  ~WindowShadowController() override;

  void update(QWindow *window, int radius, int innerMargin, bool enabled);

protected:
  bool eventFilter(QObject *watched, QEvent *event) override;

private:
  struct Impl;
  Impl *m_impl = nullptr;
};

} // namespace FFChan
