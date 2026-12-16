#include "app/MacWindowTweaks.h"

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include <QWindow>

namespace {

using ReopenIMP = BOOL (*)(id, SEL, NSApplication *, BOOL);
ReopenIMP gOriginalReopen = nullptr;
std::function<void()> gReopenHandler;

BOOL ffchanHandleReopen(id self, SEL _cmd, NSApplication *application, BOOL hasVisibleWindows) {
  const BOOL result =
      gOriginalReopen ? gOriginalReopen(self, _cmd, application, hasVisibleWindows) : YES;
  if (gReopenHandler)
    gReopenHandler();
  return result;
}

static void clearLayers(CALayer *layer) {
  if (!layer)
    return;
  // Qt renders Quick content into a CAMetalLayer/CAOpenGLLayer that is opaque
  // by default; clearing only the backing NSView leaves that sublayer painting
  // the window background, which is what keeps a white plate behind the card.
  layer.opaque = NO;
  layer.backgroundColor = [NSColor clearColor].CGColor;
  for (CALayer *sub in [layer.sublayers copy])
    clearLayers(sub);
}

NSWindow *nsWindowFor(QWindow *window) {
  if (!window)
    return nil;
  @try {
    // On macOS QWindow::winId() is the NSView backing the platform window, but
    // during creation/teardown it can point at something else (or at an object
    // that is already gone), so both hops are type-checked.
    id view = reinterpret_cast<id>(window->winId());
    if (!view || ![view isKindOfClass:[NSView class]])
      return nil;
    id candidate = [view window];
    if (!candidate || ![candidate isKindOfClass:[NSWindow class]])
      return nil;
    return candidate;
  } @catch (NSException *exception) {
    return nil;
  }
}

} // namespace

namespace FFChan {
namespace mac {

void prepareFloatingWindow(QWindow *window) {
  NSWindow *nsw = nsWindowFor(window);
  if (!nsw)
    return;

  // A QQuickWindow with color:"transparent" is still an opaque NSWindow unless
  // AppKit is told otherwise, which is what painted the grey plate around the
  // orb and along the panel's shadow padding.
  [nsw setOpaque:NO];
  [nsw setBackgroundColor:[NSColor clearColor]];
  // Qt marks Qt::Tool windows as hiding on deactivate, which made the whole
  // widget vanish as soon as another application took focus.
  [nsw setHidesOnDeactivate:NO];
  if (NSView *content = [nsw contentView]) {
    [content setWantsLayer:YES];
    clearLayers(content.layer);
  }

  // The widget keeps its own QML shadow, so the system one would only add a
  // rectangular halo around the transparent surface.
  [nsw setHasShadow:NO];
  keepWindowFloating(window);
}

void makeWindowClear(QWindow *window) {
  NSWindow *nsw = nsWindowFor(window);
  if (!nsw)
    return;
  [nsw setOpaque:NO];
  [nsw setBackgroundColor:[NSColor clearColor]];
  if (NSView *content = [nsw contentView]) {
    [content setWantsLayer:YES];
    clearLayers(content.layer);
  }
}

void installReopenHandler(std::function<void()> handler) {
  gReopenHandler = std::move(handler);
  if (gOriginalReopen || !NSApp)
    return;
  // Swizzle the instance method of whatever object is currently NSApp's
  // delegate (Qt's QCocoaApplicationDelegate). Wrapping the live delegate
  // avoids depending on Qt's private class name and still calls Qt's own
  // implementation first so application activation keeps working.
  id delegate = [NSApp delegate];
  if (!delegate)
    return;
  Class cls = object_getClass(delegate);
  SEL selector = @selector(applicationShouldHandleReopen:hasVisibleWindows:);
  Method method = class_getInstanceMethod(cls, selector);
  if (!method)
    return;
  IMP previous = method_setImplementation(method, reinterpret_cast<IMP>(&ffchanHandleReopen));
  gOriginalReopen = reinterpret_cast<ReopenIMP>(previous);
}

void keepWindowFloating(QWindow *window) {
  NSWindow *nsw = nsWindowFor(window);
  if (!nsw)
    return;
  // Re-asserted on every show: Qt re-creates parts of the window when it is
  // mapped again, and losing these three properties turns the rounded panel
  // into a white rectangle with opaque corners.
  [nsw setHidesOnDeactivate:NO];
  [nsw setOpaque:NO];
  [nsw setBackgroundColor:[NSColor clearColor]];
  if (NSView *content = [nsw contentView]) {
    [content setWantsLayer:YES];
    clearLayers(content.layer);
  }
  // Qt maps WindowStaysOnTopHint to a floating level while it owns the window,
  // but every re-show rebuilds the level; setting it here makes the "above
  // other applications" behaviour explicit and keeps it on every Space.
  [nsw setLevel:NSFloatingWindowLevel];
  [nsw setCollectionBehavior:(NSWindowCollectionBehaviorCanJoinAllSpaces |
                               NSWindowCollectionBehaviorStationary |
                               NSWindowCollectionBehaviorFullScreenAuxiliary)];
}

} // namespace mac
} // namespace FFChan
