#include "app/WindowShadow.h"

#include <QColor>
#include <QEvent>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QWindow>

#ifdef FFCHAN_HAVE_KWINDOWSHADOW
#include <KWindowShadow>
#endif

#include <algorithm>
#include <memory>
#include <unordered_map>
#include <vector>

namespace FFChan {

namespace {

#ifdef FFCHAN_HAVE_KWINDOWSHADOW
struct ShadowTiles {
  KWindowShadowTile::Ptr topLeft;
  KWindowShadowTile::Ptr top;
  KWindowShadowTile::Ptr topRight;
  KWindowShadowTile::Ptr right;
  KWindowShadowTile::Ptr bottomRight;
  KWindowShadowTile::Ptr bottom;
  KWindowShadowTile::Ptr bottomLeft;
  KWindowShadowTile::Ptr left;
};

void boxBlurAlpha(QImage &img, int radius) {
  const int w = img.width();
  const int h = img.height();
  if (w <= 0 || h <= 0 || radius <= 0)
    return;
  const int diameter = radius * 2 + 1;
  std::vector<quint8> tmp(static_cast<size_t>(w) * static_cast<size_t>(h), 0);

  for (int y = 0; y < h; ++y) {
    const auto *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
    int sum = 0;
    for (int i = -radius; i <= radius; ++i) {
      const int x = std::clamp(i, 0, w - 1);
      sum += qAlpha(row[x]);
    }
    for (int x = 0; x < w; ++x) {
      tmp[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] =
          static_cast<quint8>(sum / diameter);
      const int removeX = std::clamp(x - radius, 0, w - 1);
      const int addX = std::clamp(x + radius + 1, 0, w - 1);
      sum += qAlpha(row[addX]) - qAlpha(row[removeX]);
    }
  }

  for (int x = 0; x < w; ++x) {
    int sum = 0;
    for (int i = -radius; i <= radius; ++i) {
      const int y = std::clamp(i, 0, h - 1);
      sum += tmp[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
    }
    for (int y = 0; y < h; ++y) {
      auto *row = reinterpret_cast<QRgb *>(img.scanLine(y));
      const int a = sum / diameter;
      row[x] = qRgba(0, 0, 0, a);
      const int removeY = std::clamp(y - radius, 0, h - 1);
      const int addY = std::clamp(y + radius + 1, 0, h - 1);
      sum += tmp[static_cast<size_t>(addY) * static_cast<size_t>(w) + static_cast<size_t>(x)] -
             tmp[static_cast<size_t>(removeY) * static_cast<size_t>(w) + static_cast<size_t>(x)];
    }
  }
}

KWindowShadowTile::Ptr makeTile(const QImage &src, int x, int y, int w, int h) {
  auto tile = KWindowShadowTile::Ptr::create();
  tile->setImage(src.copy(x, y, w, h));
  return tile;
}

const ShadowTiles &cachedTiles(int radius) {
  static QHash<int, ShadowTiles> cache;
  auto it = cache.find(radius);
  if (it != cache.end())
    return it.value();

  constexpr int kSpread = 16;
  constexpr int kOffsetY = 3;
  constexpr int kStrip = 4;
  const int cornerX = kSpread + radius;
  const int cornerTop = (kSpread - kOffsetY) + radius;
  const int cornerBottom = (kSpread + kOffsetY) + radius;
  const int boxW = cornerX * 2 + kStrip;
  const int boxH = cornerTop + cornerBottom + kStrip;

  const QRectF shapeRect(cornerX - radius, cornerTop - radius, radius * 2 + kStrip, radius * 2 + kStrip);

  QImage img(boxW, boxH, QImage::Format_ARGB32_Premultiplied);
  img.fill(Qt::transparent);
  {
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 82));
    p.drawRoundedRect(shapeRect.translated(0.0, static_cast<qreal>(kOffsetY)), radius, radius);
  }
  boxBlurAlpha(img, 5);
  boxBlurAlpha(img, 4);
  boxBlurAlpha(img, 4);

  {
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::transparent);
    p.drawRoundedRect(shapeRect, radius, radius);
  }

  ShadowTiles tiles;
  tiles.topLeft = makeTile(img, 0, 0, cornerX, cornerTop);
  tiles.top = makeTile(img, cornerX, 0, kStrip, cornerTop);
  tiles.topRight = makeTile(img, boxW - cornerX, 0, cornerX, cornerTop);
  tiles.right = makeTile(img, boxW - cornerX, cornerTop, cornerX, kStrip);
  tiles.bottomRight = makeTile(img, boxW - cornerX, boxH - cornerBottom, cornerX, cornerBottom);
  tiles.bottom = makeTile(img, cornerX, boxH - cornerBottom, kStrip, cornerBottom);
  tiles.bottomLeft = makeTile(img, 0, boxH - cornerBottom, cornerX, cornerBottom);
  tiles.left = makeTile(img, 0, cornerTop, cornerX, kStrip);

  return cache.insert(radius, tiles).value();
}
#endif

struct Entry {
  QPointer<QWindow> window;
  int radius = 16;
  int innerMargin = 0;
  bool enabled = false;
#ifdef FFCHAN_HAVE_KWINDOWSHADOW
  std::unique_ptr<KWindowShadow> shadow;
#endif
};

} // namespace

struct WindowShadowController::Impl {
  std::unordered_map<QWindow *, Entry> entries;
};

WindowShadowController::WindowShadowController(QObject *parent) : QObject(parent), m_impl(new Impl) {}

WindowShadowController::~WindowShadowController() {
#ifdef FFCHAN_HAVE_KWINDOWSHADOW
  for (auto &[win, entry] : m_impl->entries) {
    Q_UNUSED(win)
    if (entry.shadow)
      entry.shadow->destroy();
  }
#endif
  delete m_impl;
  m_impl = nullptr;
}

void WindowShadowController::update(QWindow *window, int radius, int innerMargin, bool enabled) {
  if (!window)
    return;
#ifndef FFCHAN_HAVE_KWINDOWSHADOW
  Q_UNUSED(radius)
  Q_UNUSED(innerMargin)
  Q_UNUSED(enabled)
  return;
#else
  auto it = m_impl->entries.find(window);
  if (it == m_impl->entries.end()) {
    Entry fresh;
    fresh.window = window;
    it = m_impl->entries.emplace(window, std::move(fresh)).first;
    window->installEventFilter(this);
    connect(window, &QObject::destroyed, this, [this, window]() { m_impl->entries.erase(window); });
  }

  Entry &entry = it->second;
  const int safeRadius = std::max(0, radius);
  const int safeMargin = std::max(0, innerMargin);
  if (entry.enabled == enabled && entry.radius == safeRadius && entry.innerMargin == safeMargin &&
      (!enabled || (entry.shadow && entry.shadow->isCreated()))) {
    return;
  }

  entry.radius = safeRadius;
  entry.innerMargin = safeMargin;
  entry.enabled = enabled;

  if (entry.shadow) {
    entry.shadow->destroy();
    entry.shadow.reset();
  }

  if (!enabled || !window->isVisible() || !window->isExposed())
    return;

  constexpr int kSpread = 16;
  constexpr int kOffsetY = 3;
  const int padX = std::max(0, kSpread - safeMargin);
  const int padTop = std::max(0, (kSpread - kOffsetY) - safeMargin);
  const int padBottom = std::max(0, (kSpread + kOffsetY) - safeMargin);

  const ShadowTiles &tiles = cachedTiles(safeRadius);
  auto shadow = std::make_unique<KWindowShadow>(this);
  shadow->setWindow(window);
  shadow->setPadding(QMargins(padX, padTop, padX, padBottom));
  shadow->setTopLeftTile(tiles.topLeft);
  shadow->setTopTile(tiles.top);
  shadow->setTopRightTile(tiles.topRight);
  shadow->setRightTile(tiles.right);
  shadow->setBottomRightTile(tiles.bottomRight);
  shadow->setBottomTile(tiles.bottom);
  shadow->setBottomLeftTile(tiles.bottomLeft);
  shadow->setLeftTile(tiles.left);
  if (shadow->create())
    entry.shadow = std::move(shadow);
#endif
}

bool WindowShadowController::eventFilter(QObject *watched, QEvent *event) {
#ifdef FFCHAN_HAVE_KWINDOWSHADOW
  auto *window = qobject_cast<QWindow *>(watched);
  if (window && (event->type() == QEvent::Expose || event->type() == QEvent::Show || event->type() == QEvent::Hide)) {
    auto it = m_impl->entries.find(window);
    if (it != m_impl->entries.end()) {
      if (event->type() == QEvent::Hide) {
        if (it->second.shadow)
          it->second.shadow->destroy();
        it->second.shadow.reset();
      } else if (it->second.enabled && window->isVisible() && window->isExposed()) {
        update(window, it->second.radius, it->second.innerMargin, true);
      }
    }
  }
#endif
  return QObject::eventFilter(watched, event);
}

} // namespace FFChan
