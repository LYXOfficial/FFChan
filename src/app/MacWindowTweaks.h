#pragma once

#include <functional>

class QWindow;

namespace FFChan {
namespace mac {

// AppKit-only window tweaks Qt cannot express: a genuinely transparent NSWindow
// (the floating widget otherwise paints its window background as a grey plate)
// and the native window level that keeps the widget above other applications.
// Call after the QQuickWindow exists; it is safe to call more than once.
void prepareFloatingWindow(QWindow *window);

// Re-applies the level/space behaviour after Qt touched the window (for example
// when it is re-shown); cheap and idempotent.
void keepWindowFloating(QWindow *window);

// Orders the floating panel to the front without activating FFChan's main
// application or raising the main window above other apps.
void raiseFloatingWindow(QWindow *window);

// Applies non-activating panel behavior and transparency to a popup window
// owned by the floating widget (e.g. its right-click Menu).
void makeFloatingPopup(QWindow *window);

// Installs or clears a Cocoa event monitor that runs |onOutsideClick| when a
// mouse press lands outside |floatingWindow| and its popups while expanded.
void setFloatingDismissMonitor(QWindow *floatingWindow, std::function<void()> onOutsideClick);

// Clears the AppKit background of a transient window (QML Popup / Menu with
// popupType Window, dialogs). Qt popups are real NSWindows, so the panel's
// rounded corners otherwise sit on an opaque rectangle.
void makeWindowClear(QWindow *window);

// Installs a handler for the AppKit "reopen" event. LaunchServices never spawns
// a second process for an already running bundle; relaunching it (Finder double
// click, Dock activation, `open`) only invokes applicationShouldHandleReopen:
// on the existing NSApplicationDelegate. Qt's delegate only activates the app,
// so wrap it to run |handler| as well (passing true when the current Apple
// Event came from the Dock icon, false for Finder / LaunchServices launches).
// Pass an empty function to detach.
// Only valid once Qt's cocoa platform plugin has installed NSApp's delegate.
void installReopenHandler(std::function<void(bool fromDock)> handler);

} // namespace mac
} // namespace FFChan
