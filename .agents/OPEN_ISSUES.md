# 待修问题

## macOS：offscreen 平台下 popupPolish 定时器段错误（已兜底，根因待查）

- **现象**：`QT_QPA_PLATFORM=offscreen` 启动约 3 秒后，主线程在 `objc_opt_isKindOfClass` 里 `EXC_BAD_ACCESS / address=0x1e` 崩溃，栈为 `QTimer::timeout → AppShell::start 的 lambda → mac::makeWindowClear → nsWindowFor`。cocoa 平台（真机）未复现。
- **原因**：非 cocoa 平台下 `QWindow::winId()` 不是 `NSView`，值可能是 0 或内部句柄；`nsWindowFor()` 的 `isKindOfClass:` 对这类指针属于未定义行为。
- **已做**：`AppShell::start` 的 popup 打磨定时器在非 cocoa 平台直接返回（`src/app/AppShell.cpp`），CI 冒烟不再崩。这层部署前的根因（winId 生命周期）没有深挖。
- **验证**：`packaging/macos/smoke-launch.sh <app>/Contents/MacOS/FFChan 8` 连续 3 次通过。

## macOS：popupPolish 循环里的 `return` 应该是 `continue`

- `src/app/AppShell.cpp` 的 `for (QWindow *window : windows)` 里，遇到第一个非 Popup 窗口就 `return` 整轮退出。主窗口永远排在最前且不是 Popup，所以「把 QML Popup 的 NSWindow 背景清成透明」这件事实际上几乎不生效——与注释里「Popups only」的意图不符。
- 没改：改成 `continue` 会让这段 macOS 专有路径真正跑起来，属于未实测的行为变化（macOS 是尽力而为支持），要改先在真机上开一轮 popup 视觉确认。
