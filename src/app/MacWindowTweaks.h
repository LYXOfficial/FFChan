#pragma once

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

// Clears the AppKit background of a transient window (QML Popup / Menu with
// popupType Window, dialogs). Qt popups are real NSWindows, so the panel's
// rounded corners otherwise sit on an opaque rectangle.
void makeWindowClear(QWindow *window);

} // namespace mac
} // namespace FFChan
