# 交接文档：进程常驻 / 托盘 / 悬浮控件 / Windows 右键菜单

> 状态（2026-12-05 晚，第二轮）：**悬浮控件已重做（无 logo、可拖入、可展开、可移动、置顶、不进任务栏），构建通过，两个受影响测试通过；lint / 全量 ctest / 真实桌面验证尚未跑。**
> 本文件记录已完成内容、已验证内容、剩余步骤与关键取舍，token 用完时可据此直接接手。
> 所有改动都在工作区，**未提交 git**。

## 0. 用户需求（按时间）

第一轮：进程常驻 + 设置选项 + 托盘图标/右键菜单 + 常驻拖拽/唤起控件 + Windows 右键菜单（经典 + Win11，设置页注册）+ 开机自动后台启动；测试交给别的模型，可用 Wine 测右键菜单。

第二轮（本轮，**优先级最高**）：

1. **悬浮控件重做样式**：不显示软件 logo；必须能**拖入文件**、能**展开**、**始终置顶**、**可移动**；**不要出现在任务栏**；名称由「悬浮拖拽窗」改为「**悬浮控件**」。
2. 设置卡片标题风格与原有设置页统一（原来是 15px Bold，与其他卡片的 14px DemiBold 不一致）。
3. **Linux 上不显示「Windows 右键菜单」卡片**。
4. **不要再跑 Wine 测试**，先解决用户实际问题（Wine 侧只保留了子 agent 报告的一个真实缺陷修复，见 §4）。
5. 随时保持交接文档可用。

## 1. 本轮改动（文件清单）

### QML

| 文件 | 内容 |
|---|---|
| `qml/components/FloatingDropWidget.qml`（重写，326 行） | 悬浮控件宿主窗口：`Qt.Tool | FramelessWindowHint | WindowStaysOnTopHint | WindowDoesNotAcceptFocus`，`title: "FFChanWidget"`（KWin 规则按标题匹配）。**折叠态**=92px 圆形「拖入文件」orb（虚线环缓慢旋转、图标 `download`、文案「拖入文件」；拖入时变实线 + `cloud-upload-alt` + 「松开即可」）；左键点击=展开；按住拖动=移动；右键=菜单（显示 FFChan / 展开·收起 / 设置 / 隐藏悬浮控件 / 退出）。**展开态**=`FloatingWidgetPanel`。窗口尺寸随状态切换，非 Wayland 下展开时钳制进屏幕、收起时回到原 orb 位置。**不再使用 `qrc:/icon.png`** |
| `qml/components/FloatingWidgetPanel.qml`（新增，204 行） | 展开面板：左上角移动手柄（`grip-vertical`，按下 → `startSystemMove()`）、标题、收起按钮；虚线拖放区（图标 + 「把文件拖到这里」+「视频 / 图片 / 文档都可以」）；「最近拖入」列表（最多 5 条，路径去重）；快捷动作按钮（显示 FFChan / 转 MP4 / 转 HEVC / 抽音频 / 抽帧，调用 `appShell.openFiles(paths, action)`，action id 与 `ShellCli` 一致：`mp4_h264` / `mkv_h265` / `audio_mp3` / `extract_frame`）；底部移动提示。右键 → `menuRequested()` |
| `qml/components/DashedFrame.qml`（新增，56 行） | Canvas 画的虚线/实线圆角框（可旋转），orb 与拖放区共用 |
| `qml/pages/settings/SettingsResidentCards.qml` | 三张卡片标题由 15px Bold 改为 **14px DemiBold**（与其余设置卡片一致）；「Windows 右键菜单」卡片加 `visible: Qt.platform.os === "windows"`（**Linux 完全不显示**） |
| `src/qml.qrc` | 登记 `DashedFrame.qml`、`FloatingWidgetPanel.qml` |

### C++

| 文件 | 内容 |
|---|---|
| `src/app/AppShell.{h,cpp}` | 新增 `Q_PROPERTY(bool waylandSession)`（`QGuiApplication::platformName()` 含 "wayland"）。Wayland 下 `placeWidget()`/`saveWidgetPosition()` 直接返回（合成器决定位置，Qt 拿不到真实坐标）。新增 `scheduleWindowRules()` / `applyWidgetWindowRules()`：Wayland + KDE 时把一段 JS 写到 `$TMPDIR/ffchan-kwin-window-rules.js`，用 `qdbus`（或 `qdbus6`）调 `org.kde.KWin /Scripting org.kde.kwin.Scripting.{isScriptLoaded,loadScript,start}`，插件名 `ffchan_window_rules`；脚本对标题含 `FFChanWidget` 的窗口设 `keepAbove = true` + `skipTaskbar = true`，并监听 `workspace.windowAdded`（`clientAdded` 兜底）。`ensureWidget()` 里显式 `setTitle("FFChanWidget")`。`kWidgetSize` 64 → 92 |
| `src/shell/FFChanShellInterfaces.h` | **修复子 agent 报告的真实缺陷**：`ECS_ENABLED` 2 → **0**（原值等于 `ECS_HIDDEN`，菜单项会全部隐藏）、`ECF_HASSUBCOMMANDS` 2 → **1**（原值等于 `ECF_HASSPLITBUTTON`，根命令不会级联）、`kIID_IExplorerCommand` → `{A08CE4D0-FA25-44AB-B57C-C7B1C323E0B9}`、`kIID_IEnumExplorerCommand` → `{A88826F8-186F-4987-AADE-EA0CEF8FBFE8}`。原 IID 会让 Explorer `QI`/`CreateInstance` 返回 `E_NOINTERFACE`，**Win11 新菜单在真实 Windows 上完全无法工作** |

### 文案

`translations/{en,zh_CN}.json` 经 `tools/i18n_add.py` 更新/新增（现 **1027 键**）：`tray.widget`/`settings.widgetTitle` → 「悬浮控件 / Floating widget」；`widget.menu.hide`、`settings.widgetEnabledTitle/Desc`、`widget.hint` 改写；新增 `widget.{menu.expand,collapse,dropHint,dropRelease,dropTitle,dropSubtitle,recentTitle,recentEmpty,actionMp4,actionHevc,actionAudio,actionFrame,moveHint}`。

## 2. 已验证

- `cmake --build build -j4`（MinSizeRel + LTO）通过。
- `JOBS=4 tools/test/build_tests.sh tst_shell_integration tst_qml_smoke` → 两个测试均 **Passed**（`tst_qml_smoke` 67s）。
- 新 QML 三个文件 `qmllint` 无输出（无告警）；`qmlformat -n` 可解析（lint 只把 qmlformat 当第二解析器，**格式漂移不阻断**）。
- 第一轮在自建 Xvfb（xcb）下验证过的行为仍然有效：关闭到托盘、`--tray` 隐藏启动、带文件的第二实例转发、无参数第二实例弹窗、位置持久化。

## 3. 剩余步骤（按顺序）

1. **lint（本轮改动尚未跑）**
   ```bash
   python3 tools/lint/run_lint.py --all --jobs 4
   ```
   重点：QML、qrc 覆盖、i18n 键、文件行数（.qml ≤ 400、.cpp/.h ≤ 600；当前 326/204/56/426/110 均合规）、C++ `-Wall -Wextra -Wpedantic` 与 clang-tidy（新增 `QProcess`/`QSaveFile`/`QStandardPaths`/`QTimer`）。
2. **全量测试**：`JOBS=4 tools/test/build_tests.sh && ctest --test-dir build-tests --output-on-failure`（串行）。
3. **离屏冒烟**：`QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan > /tmp/ffchan-smoke.log 2>&1; echo "EXIT=$?"`（期望 124）。
4. **真实桌面验证（用户是 KDE Plasma + Wayland，x11 只有 XWayland）**：
   - 启动 `build/src/FFChan --tray`（或设置里打开悬浮控件），确认：控件出现且**不在任务栏**、**在其他窗口之上**、点击可**展开**、按住可**移动**（`startSystemMove()`）、把文件从文件管理器拖上去能进主窗口。
   - 验证 KWin 脚本是否生效：`journalctl --user -n 200 | grep ffchan`（脚本会 `print("ffchan: floating widget rules applied")`）；`/tmp/ffchan-kwin-window-rules.js` 是否生成；必要时 `qdbus org.kde.KWin /Scripting org.kde.kwin.Scripting.isScriptLoaded ffchan_window_rules`。
   - 若脚本 API 不匹配（KWin 6 用 `workspace.windowList()` / `windowAdded`；KWin 5 用 `clientList()` / `clientAdded`），按实际报错改 `kKwinRuleScript`。
   - 桌面截图可用 `cua_driver_native__get_desktop_state`；**不要**用 Xvfb 代替（Wayland 行为与 xcb 不同）。
5. **更新 `AGENTS.md`**：新增「后台常驻 / 托盘 / 悬浮控件 / Windows 右键菜单」小节（设置键与默认值、CLI 协议、注册表布局、控件 `popupType: Popup.Window` 坑、关闭必须走 `QCloseEvent`、Wayland 下用 KWin 脚本置顶/去任务栏），并改写「单实例」条目（**带文件的第二次启动不再弹「已在运行」**）。
6. 交付说明里注明构建目录/类型、冒烟结果与下面「未验证项」。

## 4. 子 agent（Wine 测试）结论

- 子 agent `82a34809-cc1b-4278-91ff-7dce73a904ed`（`ciraos/deepseek-flash`）已完成，**用户要求不再跑 Wine 测试**：保留其产物与结论即可。
- 产物：`tests/win/ShellHandlerHost.cpp`、`tests/win/StubFFChan.cpp`、`tests/win/shell_handler_test.sh`（**未接入 CMake/CTest**，需要 MinGW-w64 + Wine；Wine 前缀 `/media/Coding/.ffchan-tmp/wineprefix`）。
- 结果：`bash tests/win/shell_handler_test.sh` → 71 PASS / 5 FAIL，5 个失败全部来自 §1 的四个常量（已修）；修复后子 agent 在仓库外的副本上验证 **74/74 + 本地化 2/2 通过**。
- 已确认正确的部分：命令行引用（`--action mp4_h264 "C:\FFChan Test\a b.mp4"`）、`Titles` 注册表本地化读取、引用计数、`FFChan.exe` 缺失时返回 `0x80070002`、枚举器 `Next/Skip/Reset/Clone` 语义。
- Wine 无法渲染真实 Win11 新菜单，也无法验证 `ShellRegistry` 在真实 Windows 上的 `QSettings(NativeFormat)` 写入。

## 5. 未验证 / 已知限制

- **Wayland 置顶与去任务栏依赖 KWin 脚本**，尚未在真实桌面验证；非 KDE 合成器（GNOME/Sway）没有等价手段，只能退回 `Qt.WindowStaysOnTopHint`（Wayland 下无效）+ `Qt.Tool`。
- **Wayland 无法编程定位**：控件位置由合成器决定，`widget/x`、`widget/y` 在 Wayland 下不写入也不读取；展开面板若超出屏幕边缘不会自动翻转（无法得知真实坐标）。
- **拖文件到控件（XDND/Wayland DnD）仍未实测**；`DropArea → appShell.openFiles()` 的下游路由由 GUI 测试覆盖。
- 真实桌面托盘未验证（Xvfb 无托盘宿主，Qt 走 DBus StatusNotifier 回退）。
- Windows 注册表右键菜单（经典 + Win11）与自启动**未在真实 Windows 上跑过**。
- 控件拖动在 X11 下由 QML 自己改 `x/y` 并持久化；Wayland 下走 `startSystemMove()`（不持久化）。

## 6. 关键设计取舍（接手后请保持）

- 默认值保守：托盘图标默认开；关闭到托盘、隐藏启动、开机自启、悬浮控件、右键菜单默认全关。
- 隐藏启动只在命令行**没有文件**时生效。
- 控件在 `engine.load()` **之前**创建（`AppShell::start` 先于 load），因此在 `updateWidget()`/`attachMainWindow()`/`showMainWindow()` 里显式 `raise()`。
- 控件的 Menu / ToolTip 必须 `popupType: Popup.Window`（折叠窗口只有 92px，Item 型弹窗会被裁掉）。
- 激活通道协议：第一行 `activate` 或 `open <action>`，其后每行一个路径；服务端按连接缓冲，`disconnected` 或 1 秒空闲即处理。
- `--action` 只接受 `^[A-Za-z0-9_]{1,32}$`。
- 设置页里托盘三项走 `settings.set(...)`；悬浮控件/自启/右键菜单走 `appShell.setWidgetEnabled()` / `appShell.shell.*`，开关用 `onClicked` + 事后 `Qt.binding(...)` 重新绑定，注册失败时开关弹回真实状态。

## 7. 环境事实（接手必读）

- 用户桌面：**KDE Plasma + Wayland**（`kwin_wayland`），同时有 XWayland（`DISPLAY=:1`）；`loginctl` 显示 `XDG_SESSION_TYPE=wayland`。
- Qt 6.12.1 的 Wayland 插件**没有** layer-shell / keep-above / skip-taskbar 支持（`strings libQt6WaylandClient.so.6` 无相关符号），所以置顶与去任务栏只能靠 KWin 脚本。
- 本机有 `qdbus`（`/usr/bin/qdbus`）、`qdbus6`；KWin DBus：`org.kde.KWin /Scripting` 提供 `isScriptLoaded/loadScript/start/unloadScript`。
- 编译并发上限 `JOBS=4`，重型任务（编译 / ctest / lint）必须串行；`QT_FORCE_STDERR_LOGGING=1` 才能在终端看到 qWarning。
- `xdotool windowclose` 是销毁窗口（不发 `WM_DELETE_WINDOW`）；测「关闭到托盘」用 `/media/Coding/.ffchan-tmp/manual/wmclose.py`。
- 本机是 Arch（`pacman` + 免密 sudo），不要用 `apt`/`dpkg`。
