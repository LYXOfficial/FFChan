# 常驻、托盘、悬浮控件与系统右键菜单（shell）

> **职责**：让 FFChan 关窗后继续常驻（托盘 / 悬浮控件）、在系统菜单里提供「用 FFChan 打开」，并把命令行、托盘、悬浮控件和第二实例的请求路由给主窗口。
> **什么时候读**：改托盘、悬浮控件几何、开机自启、Windows 注册表或 Linux 原生菜单时。
> **代码入口**：`src/app/AppShell.{h,cpp}`、`src/app/AppShellWidget.cpp`、`src/app/AppShellLayerWidget.cpp`、`src/core/shell/`、`src/shell/`、`qml/components/Floating*.qml`。
> **权威说明**：相关配置键见 [CONFIG.md](../../CONFIG.md)，用户行为见 [MANUAL.md](../../MANUAL.md)。

## 1. 它在整体里的位置

`AppShell` 是常驻与系统集成的总控：持有托盘、悬浮控件窗口、KWin 规则、最近文件列表，并把外部打开请求交给主窗口。`src/core/shell/` 放纯逻辑（命令行、注册表、Linux 菜单文件），`src/shell/` 是 Win11 菜单 DLL。

- 上游：托盘菜单、悬浮控件、Explorer / 文件管理器右键菜单、macOS `QFileOpenEvent`、`--action` 命令行、第二实例投递。
- 下游：`AppShell::openFiles(paths, action)` → 主窗口 `openExternalFiles()` → 对应页面。
- 平台：Windows 走 HKCU 注册表 + `FFChanShell.dll`；Linux 走用户级原生菜单文件（KDE / GNOME / Nemo / Thunar / Caja / PCManFM·PCManFM-Qt）；macOS 无 Finder 菜单，开机自启写 LaunchAgent，文件经 `QFileOpenEvent` 投递，见 §3.11。

最小数据流：

1. 请求进 `AppShell::openFiles(paths, action)`（或 `recordRecentFiles` 记最近拖入）。
2. 主窗口已存在 → `routeToMainWindow()` 打开文件；`action` 非空 → ConvertPage 套用对应 preset。
3. 关闭主窗口 → `QCloseEvent` 过滤器决定「隐藏到托盘」还是「退出」。
4. 设置变化 / 语言切换 → `ShellIntegration::syncWithSettings()` 重写菜单与自启。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| 托盘、关闭到托盘、最近文件、请求路由 | `src/app/AppShell.cpp` |
| 任务栏进度（Windows / KDE / Unity / macOS Dock 徽标） | `src/app/TaskbarProgress.{h,cpp}` |
| macOS 文件打开事件（Finder 双击 / 打开方式） | `src/main.cpp`（`FFChanApplication`）、`src/app/Loader.{h,cpp}`（`dispatchFileOpen` / `setFileOpenHandler`） |
| 悬浮控件窗口、LayerShell 几何、KWin 规则 | `src/app/AppShellWidget.cpp`（窗口/规则）、`src/app/AppShellLayerWidget.cpp`（LayerShell 拖拽与跨屏几何） |
| 命令行解析、目录展开 | `src/core/shell/ShellCli.cpp` |
| Windows 注册表（经典动词 / Win11 / 自启） | `src/core/shell/ShellRegistry.cpp`、`Win11ShellPackage.cpp` |
| 系统「打开方式」与桌面快捷方式 | `src/core/shell/OpenWithRegistry.{h,cpp}`、`DesktopShortcut.cpp`、`packaging/ffchan.desktop` |
| Linux 菜单后端与文件写入 | `src/core/shell/LinuxContextMenu.cpp`、`LinuxMenuFiles.cpp` |
| 开关、重写、图标、AppImage 路径 | `src/core/ShellIntegration.cpp` |
| Win11 COM 处理器 DLL | `src/shell/FFChanShell.cpp`、`src/CMakeLists.txt` 的 `ffchan_shell` |
| 悬浮控件 QML | `qml/components/FloatingDropWidget.qml`、`FloatingDragGhost.qml`、`FloatingWidgetPanel.qml`、`FloatingWidgetMenu.qml`、`DashedFrame.qml` |
| 设置卡片 | `qml/pages/settings/SettingsResidentCards.qml` |

## 3. 关键设计

### 3.1 AppShell 总控

- 系统托盘图标与菜单、「关闭到托盘」、`--tray` 隐藏启动、开机自启、最近拖入列表。
- **托盘（macOS）**：`QSystemTrayIcon` 无法区分左右键（attach 菜单后左键也弹菜单），它弹出的 `QMenu` 还是 Qt 自绘窗口而不是系统菜单。因此 macOS 完全走 AppKit：`src/app/MacTrayIcon.mm` 建 `NSStatusItem`，左键回调 `showMainWindow()`，右键 `popUpStatusItemMenu:` 弹真正的 `NSMenu`；菜单项由 `AppShell::rebuildTrayMenu()` 通过 `mac::trayUpdate()` 同步（id 0=显示 1=悬浮控件 2=设置 3=退出）。Windows 仍用 QML `TrayContextMenu`，Linux 仍用 attach 的原生 `QMenu`。
- 「关闭到托盘」必须走 `QCloseEvent`：过滤器里 `ignore()` 再 `hide()`，不能先 `hide()` 再 `quit()`。
- 命令行 / 第二实例的「打开文件 + 快捷动作」统一进 `appShell.openFiles(paths, action)`。

### 3.2 设置键与卡片

- 键：`tray/{enabled,close-to-tray,close-prompted,start-minimized,notify-task-complete,notify-hide,autostart}`、`widget/{enabled,x,y,screen}`、`shell/{context-menu,open-with}`。
- 托盘通知：`tray/notify-task-complete` 与 `tray/notify-hide` 默认均为 `true`，通过 `QSystemTrayIcon::showMessage` 发送系统通知（点击通知唤醒主窗口）；批处理队列在全部活跃任务结束后汇总为一条通知，已取消任务不提示。
- 卡片在 `qml/pages/settings/SettingsResidentCards.qml`：Windows 显示经典 / Win11 两行，Linux 显示每个文件管理器的启用状态芯片。

### 3.3 悬浮控件

- `FloatingDropWidget.qml`：78 px 窗口（50 px 圆形 orb + 两侧各 14 px 阴影留白）→ 点击展开 `FloatingWidgetPanel.qml`，右键 `FloatingWidgetMenu.qml`，拖放虚线框 `DashedFrame.qml`。
- Windows / X11（`separatePanelWindow: !layerShell && !wayland && !macHost`）下，展开面板托管在独立的 `Window`（`FFChanWidgetPanel`，自带焦点能力、预留 20 px 阴影留白），78 px 的 orb 窗口永不改尺寸、不移位、不切换 `WindowDoesNotAcceptFocus`，从而彻底消除 Win32 DWM 在展开/收起瞬间把旧 78 px 帧闪现到面板左上角或因 `setFlag` 闪烁的问题；macOS 保持单窗口 `NSPanel` 路径并通过 `AppShell::setWidgetGeometry()` 原子更新几何，Wayland / LayerShell 保持原有四步状态机。
- QML `MultiEffect` 阴影（`FloatingWidgetOrb`、`FloatingDropWidget` 面板、`FloatingWidgetMenu`、`TrayContextMenu`）一律启用 `autoPaddingEnabled: true` 并显式设 `blurMax`（orb / 菜单 `12` 配 14 px 留白，面板 `16` 配 20 px 留白），避免 `autoPaddingEnabled: false` 把阴影硬裁在源矩形边界内。
- 窗口标题固定 `FFChanWidget`；非 LayerShell 时用 `Qt.Tool | FramelessWindowHint | WindowStaysOnTopHint | WindowDoesNotAcceptFocus`，LayerShell 时只保留 `FramelessWindowHint`，摆放完全交给合成器。GNOME / Cinnamon / Budgie / Weston 等不支持 `zwlr_layer_shell_v1` 的 Wayland 桌面即使编译了 `LayerShellQt`，`m_layerShellActive` 也会保持 `false` 退回常规窗口模式，避免卡死在 LayerShell 配置状态机里；非 KDE 桌面或未启用 `KWindowShadow` 时通过 `compositorShadowSupported` 自动退回 QML `MultiEffect` 阴影。

### 3.4 LayerShell 几何纪律（KDE Wayland 拖拽 / 展开 / 收起）

- **LayerShell `scope` 必须是 `"dock"`**：KWin 的 `LayerShellV1Window::scopeToType()` 会把未知 scope（例如自定义名字）回退成 `WindowType::Normal`，导致 KWin 的几何变换 / 窗口缩放 / 圆角等特效把悬浮控件当成普通应用窗口来动画化——松手时把 78 px 的球从整屏缩下来、收起时从面板尺寸缩下来。配合 `LayerOverlay` + `exclusiveZone(-1)` + 按需 `KeyboardInteractivity`，`"dock"` 既不会占工作区，又能跳过所有普通窗口 / 几何变化特效并保持置顶与展开时聚焦。
- 窗口只能通过 `LayerShellQt::Window` 的 margins + desiredSize 摆放；合成器把「buffer 尺寸 + margins」当成一次提交（KWin 的 `LayerShellV1Window::moveResizeInternal()` 会在收到新 margins 时立刻同步移位，而尺寸则等到客户端 ack configure + 提交新 buffer）。
- **绝不能在提交里同时换 margins 和旧尺寸的 buffer**，否则会看到：
  - 拖动开始时控件在屏幕左上角闪一下；
  - 松手或收起时旧尺寸 buffer 先被移位或溢出屏幕边缘。
- 拖动用临时的全屏 drag surface：
  1. `beginLayerDrag()` 原地放大 surface（margins 不动）；
  2. configure 到了再 `enterLayerDragSurface()` 把 margins 置 0（此时局部坐标就是屏幕坐标，QML 里直接算绝对位置，并用 `dragOriginShiftPending` 消化合成器切坐标前在途的旧坐标系 `wl_pointer.motion`）；
  3. 松手先 `endLayerDrag()` 原地缩回（若放大 configure 仍在途，不提前结束）；
  4. configure 后再 `finishLayerDrag()` 把 margins 落到目标矩形。
- 展开与收起同理：展开走 `beginLayerExpand()` 原地放大 → `finishPendingExpand()` 再移到面板位置；收起等面板内容完全透明后走 `beginLayerCollapse()` 原地缩到 orb 尺寸 → `finishPendingCollapse()` 再把 margins 落到 orb 位置。
- drag surface 期间不能用合成器阴影（会铺满整块屏）；orb 由 QML `MultiEffect` 自绘阴影，其余状态仍用 `KWindowShadow`。
- 阴影尺寸必须跟 surface 实际尺寸一致：`panelSurface` 按真实宽高判断，而不是按 `panelShown`。
- **多屏支持**：
  - **Wayland LayerShell**：单个 `zwlr_layer_surface_v1` 绑定到单块 `wl_output`。启动时优先恢复 `widget/screen`，否则跟随主窗口屏幕或 `setWantsToBeOnActiveScreen(true)`（不依赖 Qt 默认首屏）。拖拽跨过屏幕边缘时，源屏 surface 继续持有 Wayland 隐式指针抓取，同时在目标屏实时显示可点击穿透的 `FloatingDragGhost.qml` 跟随光标；松手（或右键点「移至下一屏幕」）后通过 `destroy()` + 下一拍重新映射迁移到目标屏并保存 `widget/screen`。
  - **Windows / X11**：虚拟桌面中位于主屏左侧或上方的副屏坐标为负数，因此恢复 `widget/x|y` 按键是否存在判断而非 `>= 0`；拖拽时通过 `AppShell::clampWidgetPos()` 仅夹紧外边界、放开相邻屏幕接缝，松手后落入所在屏的 `availableGeometry()`，右键菜单同样支持「移至下一屏幕」。
- **Wayland 下客户端不能自己定位 / 置顶 / 去任务栏**：只有 KDE 会由 `AppShell` 把 KWin 规则脚本写到 `$TMPDIR/ffchan-kwin-window-rules.js` 并用 `qdbus` 注入（按窗口标题匹配）。
- `widget/x|y` 在 Wayland 下不读不写，不要指望在 QML 里设 `x/y` 生效。

### 3.5 命令行

- `ShellCli` 解析 `--action <preset>`（`mp4_h264` / `mkv_h265` / `audio_mp3` / `extract_frame`）、`--tray`（`--hidden` / `--minimized` 同义）以及文件与目录；目录只展开一层，上限 500 个。传入的文件参数会在解析时把 `file://` URI 解码为本地路径，并将相对路径按调用方工作目录规范化为绝对路径，确保通过 `.desktop` `%U`、拖放到桌面图标/可执行文件或单实例转发时都能正确定位。

### 3.6 菜单与快捷动作分离

- 右键菜单只有「用 FFChan 打开」（`ShellRegistry` / `LinuxContextMenu`），实现里没有动作表。
- 转 MP4 / HEVC / 提取音频 / 抽取一帧等 preset id 仍由 `ShellCli`、`AppShell::openFiles`、`FloatingWidgetPanel` 共用。
- 新增快捷动作不需要改右键菜单。

### 3.7 Windows 系统集成

- `ShellRegistry` 写入 HKCU：经典文件动词（`…\shell\FFChan`，直接一个「用 FFChan 打开」），以及供 `FFChanShell.dll` 读取的本地化标题（`HKCU\Software\FFChan\Shell`）。
- 经典动词的命令里 `%1` / `%V` **必须自带引号**（`"exe" "%1"`）：Explorer 原样替换占位符、不会补引号，漏了引号时带空格的路径会被拆成多个参数。
- 注册表里的可执行路径**必须是原生反斜杠**：`ShellIntegration::executablePath()` 来自 `QCoreApplication::applicationFilePath()`，是 `D:/Program Files/FFChan/FFChan.exe` 这种正斜杠形式；Explorer 通过 shell 执行动词、不会像命令行那样把 `/` 当分隔符转换，结果是右键任何文件/文件夹都弹「Windows 无法访问指定设备、路径或文件」，而在 PowerShell 里手敲同一条命令却正常。所以 `ShellRegistry::nativeExePath()` 是唯一出口，经典动词、`Icon` 与 `Run` 自启值都过它；`contextMenuRegisteredFor()` 也用它比对，旧的正斜杠条目会被 `syncWithSettings()` 判为过期并自动重写。
- Win11 新菜单（compact menu）**只有带包标识的应用能进**：`packaging/windows/package.ps1` 用 `AppxManifest.xml.in` + `makepri.exe`（生成 `resources.pri`，含 unplated 44x44 图标）+ `makeappx` + 自签证书打出 `FFChanShell.msix` 与 `FFChanShell.cer`，通过 `desktop4:FileExplorerContextMenus` + `<com:SurrogateServer>` 指向同目录的 `FFChanShell.dll`。
- `FFChanShell.dll`（`src/CMakeLists.txt` 的 `ffchan_shell` MODULE 目标，`-fno-exceptions -fno-rtti`，实现 `IExplorerCommand` + `IObjectWithSite`）：以 COM surrogate 进程外加载；右键文件夹空白处（`Directory\Background`）时若 Win11 传入空 `IShellItemArray`，通过 `IObjectWithSite` → `IServiceProvider` → `IShellBrowser` → `IFolderView::GetFolder` 获取当前目录路径。拉起 `FFChan.exe` 时通过 `CreateProcessW` + `PROC_THREAD_ATTRIBUTE_DESKTOP_APP_POLICY`（仅用 `BREAKAWAY_ENABLE_PROCESS_TREE = 0x01`，不要混入 `BREAKAWAY_OVERRIDE = 0x04`，后者会把直接子进程强行留在包容器内）脱离 Sparse 包身份，避免继承包身份导致任务栏图标灰块；第二实例转发前在 Windows 调用 `AllowSetForegroundWindow(ASFW_ANY)`，`AppShell::showMainWindow()` 通过 `ShowWindow` + `SetForegroundWindow`（被拦截时以 `HWND_TOPMOST`/`HWND_NOTOPMOST` + `SWP_NOACTIVATE` 置顶回落）确保已有窗口在无参重复启动弹窗或带文件激活时都能正确还原并浮到前景，且 `SingleInstanceDialog` 保持置顶不被反遮挡。
- 注册与状态检测：设置页点击开关时在后台线程执行 `Add-AppxPackage` / `Remove-AppxPackage`（不阻塞 UI），通过 `-OutputFormat Text`、`$ProgressPreference = 'SilentlyContinue'`、`[Console]::OutputEncoding = UTF8` 以及 UTF-8/OEM 双重解码避免 `#< CLIXML` 与中文 Windows GBK 乱码，并把实际执行的 PowerShell / `certutil` 命令与回显展示在向导同款终端框里；便携版遇证书未信任且用户触发（`allowElevation=true`）时才弹 UAC `certutil -addstore -f TrustedPeople`。`win11MenuRegisteredFor()` 通过 `kernel32!FindPackagesByPackageFamily` 实时探测 `FFChan.Shell_dbs0z9zcc9sga`，不在启动时起子进程。
- Windows「打开方式」与桌面快捷方式（`OpenWithRegistry.cpp`）：桌面快捷方式探测与去重同时检查当前用户桌面与公共桌面（`CSIDL_COMMON_DESKTOPDIRECTORY`，安装程序默认写入位置）；若安装程序已在 `HKLM` 写入「打开方式」或公共桌面快捷方式，设置页仍允许关闭（按需 UAC 提权清理，Linux 发行版包管理的 `/usr/share/applications/ffchan.desktop` 仍保持锁定）。
- 文件管理器定位（`Sysfetch::revealInFileManager`）：Windows 下通过 `SHParseDisplayName` + `SHOpenFolderAndSelectItems` 直接打开所在目录并高亮目标文件，避免 `explorer.exe /select,` 因路径空格或命令行解析异常回退打开 `Documents`。
- 语言切换只更新 `HKCU\Software\FFChan\Shell`（`open`）与经典动词，不需要重新部署 `.msix`。
- 开机自启写 `HKCU\…\Run`。
- `FFChanShell.dll` / `FFChanShell.msix` 缺失时只影响 Win11 新菜单，经典菜单与其余功能不受影响。
- Windows 侧只能真机手工验证（已无 Wine 自动化）。

### 3.8 Linux 原生菜单

Windows 与 Linux 都只注册「用 FFChan 打开」，不再生成转 MP4 / 转 HEVC / 提取音频 / 抽取一帧等快捷动作（这些快捷动作仍在悬浮控件与 `--action` 命令行里）。

Linux 的 `LinuxContextMenu.{h,cpp}` + `LinuxMenuFiles.{h,cpp}` 共用同一个 `shell/context-menu` 开关，按检测到的文件管理器写入用户级原生菜单（**当前仅 KDE + Dolphin 经过实机验证，其余非 KDE + Dolphin 环境均未测试**）：

- **KDE**：`~/.local/share/kio/servicemenus/ffchan.desktop` 单条 ServiceMenu。
  - 命令必须**同时**写在 `[Desktop Entry]` 的 `Exec=` 和 `[Desktop Action ffchan-open]` 的 `Exec=` 里：菜单项来自 action，但 KIO 实际执行的是服务本身；服务没有命令时它会退化成执行被右键的那个文件，报「您没有此文件的执行权限」（KIO: "You are not authorized to execute this file."）。
  - 文件本身**必须带执行位**（`chmod +x`）：Plasma 6 起不认非可执行的服务菜单，点了只会报「您没有此文件的执行权限」（Dolphin 24.02 的行为变化），`writeTextFile(..., true, ...)` 负责这一点。
  - **不要**写 `X-KDE-Priority=TopLevel`（顶层条目更容易走服务而非 action），也**不要**写 `X-KDE-Submenu`；保持在 Dolphin 的「操作」子菜单里。
  - KF5 5.85+ / KF6 都读这里，不要再写 `kservices5/ServiceMenus`。
- **GNOME**：`~/.local/share/nautilus/scripts/<本地化菜单名>` 一个可执行脚本；GNOME Files 显示在「Scripts」子菜单里，原生脚本无法进入顶层，也不在文件夹背景菜单出现。
  - 脚本不能直接信任 argv：Nautilus/Caja 以「当前视图目录」为工作目录，argv 可能是相对路径；第二个 FFChan 实例转发后会在自己的 cwd 解析错。
  - 所以脚本优先从 `NAUTILUS_SCRIPT_SELECTED_FILE_PATHS` / `CAJA_SCRIPT_SELECTED_FILE_PATHS`（换行分隔、绝对路径）重建参数；文件夹背景无选区时再回退到 `NAUTILUS_SCRIPT_CURRENT_URI` / `CAJA_SCRIPT_CURRENT_URI`。
- **Cinnamon**：`~/.local/share/nemo/actions/ffchan-open.nemo_action` 单条 action，`Name` 就是本地化的「用 FFChan 打开」。
  - `Extensions=any;` 必须单独成项；`%F` 靠 `Quote=double` 逐个加引号。
- **Xfce**：`~/.config/Thunar/uca.xml` 单条 `<unique-id>ffchan-open</unique-id>`（**无** `<submenu>`），按 unique-id 前缀增删，用户自己的动作原样保留。
  - 空文件或自闭合 `<actions/>` 会先规范化再合并，不会误判为异常配置。
  - **修改后必须重启 Thunar**（`thunar -q` 再打开）。
  - 用户在 Thunar 里编辑自定义动作会用内存态覆盖整个文件，FFChan 下次启动时由 `syncWithSettings()` 补回。
  - Thunar 会自己转义 `%F`，命令里不能再加引号。
- **MATE**：`~/.config/caja/scripts/<本地化菜单名>`（注意是 `XDG_CONFIG_HOME`，不是 `data`），选区与文件夹背景菜单都会出现。
- **LXDE / LXQt（PCManFM / PCManFM-Qt，高度实验性 · 未测试）**：`~/.local/share/file-manager/actions/ffchan-open.desktop`（DES-EMA 规范，`Type=Action` + `[X-Action-Profile profile-zero]` + `MimeTypes=all/all;all/allfiles;inode/directory;` + `SelectionCount=>0`）。该后端按 DES-EMA 规范编写，**高度实验性且尚未在真实 LXDE / LXQt 环境实测**。
- 旧版本留下的多动作布局（Nemo `ffchan-*.nemo_action`、脚本 `FFChan/` 子目录、Thunar 多个 `ffchan-*` 动作）在重新启用时会被清掉，不会和新菜单并存。
- 未检测到任何已知文件管理器时写入全部后端。
  - 检测依据：`XDG_CURRENT_DESKTOP` / `XDG_SESSION_DESKTOP` / `DESKTOP_SESSION`，加上可执行文件（`dolphin` / `plasmashell`、`nautilus`、`nemo`、`thunar`、`caja`、`pcmanfm-qt` / `pcmanfm`）。

### 3.9 安装版、便携版与 AppImage

- 菜单 Exec 一律用绝对路径（AppImage 取 `$APPIMAGE`，见 `ShellIntegration::executablePath()`），不依赖 PATH 或系统级 `.desktop`。
- 可执行文件移动、界面语言切换、后装文件管理器，都会在启动 / 切语言时由 `syncWithSettings()` 检测并重写菜单；关闭开关会删除所有本项目写入的菜单文件与图标。
- 图标从 qrc `:/icon.png` 写到 `~/.local/share/icons/hicolor/256x256/apps/ffchan.png`（写不进时退回 `video-x-generic`）。
- Exec / 命令里的路径用单引号引用（KShell / `g_shell_parse_argv` / `/bin/sh` 都认），字段里的字面 `%` 写成 `%%`。

### 3.10 任务栏进度

- `TaskbarProgress` 把队列的实时进度镜像到主窗口的任务栏按钮；`AppShell` 在 `runningProgressChanged` / `tasksChanged` 时刷新，窗口在 `attachMainWindow()` 里绑定，窗口销毁或切换时自动清掉旧按钮的进度。
- 进度取主任务（`runningProgress`），与右上角队列按钮显示的百分比一致；没有运行中的任务时清除。
- **Windows**：`ITaskbarList3`（`CoCreateInstance(CLSID_TaskbarList)`）→ `SetProgressState` / `SetProgressValue`；暂停时用 `TBPF_PAUSED`（黄色），否则 `TBPF_NORMAL`，结束 `TBPF_NOPROGRESS`。COM 对象懒创建、失败只记一次不再重试；析构时清进度并 `CoUninitialize()`。链接 `ole32` / `uuid`。
- **Linux**：只有 KDE Plasma 与 Unity 的任务栏实现了 Ubuntu Launcher API（Chromium 的下载进度用的也是它）。检测 `XDG_CURRENT_DESKTOP` / `XDG_SESSION_DESKTOP` / `DESKTOP_SESSION` 含 `kde` / `plasma` / `unity`，且会话总线可用时，向 `com.canonical.Unity.LauncherEntry.Update` 发 `application://<desktop-file-id>.desktop` + `{progress, progress-visible}`；其余桌面保持静默。
- **macOS**：Dock 没有进度条接口，改用 `QGuiApplication::setBadgeNumber()` 显示取整百分比（无原生代码，纯 Qt），空闲时传 `-1` 清除；暂停状态在 Dock 上不可见。
- 纯装饰、尽力而为：原生接口缺失时静默降级，绝不影响任务执行；D-Bus 不可用时不发消息。
- 打包：Linux 链接 `Qt6::DBus`，deb 依赖 `libqt6dbus6`，AppImage 由 linuxdeploy 自动收集 `libQt6DBus`。

### 3.11 macOS 集成边界

- **重复启动提醒与 Dock 区分**：LaunchServices 不会为正在运行的 bundle 再起一个进程，Finder 双击 `.app` / `open` 与点击 Dock 图标都会向运行中的实例发送 `kAEReopenApplication` AppleEvent（Qt 的 `NSApplicationDelegate` 默认仅激活应用）。`MacWindowTweaks.mm` 的 `installReopenHandler()` 包装当前 `NSApp.delegate` 的 `applicationShouldHandleReopen:hasVisibleWindows:`，通过检查当前 AppleEvent 是否带有 Dock 私有 `'frnt'` 参数或 `keySenderPIDAttr` 来自 `com.apple.dock` 来区分来源：`Loader.cpp` 在下一个事件循环里先调 `AppShell::showMainWindow()`，仅当非 Dock 来源（如 Finder 再次打开 `.app`）时才在主引擎中加载 `SingleInstanceDialog.qml`（`standalone: false` 时按钮 / Esc / Return 只关闭自身，不会 `Qt.quit()` 主应用）；Dock 点击只唤起已有主窗口不弹窗。带文件打开走 `QFileOpenEvent`（`application:openURLs:`），不会触发 reopen 弹窗。
- **文件投递**：macOS 不走 argv。`main.cpp` 的 `FFChanApplication::event()` 收到 `QFileOpenEvent` 后调 `Loader::dispatchFileOpen()`；引擎起来前到达的路径排队，`initializeAndRunEngine()` 把它们并进启动请求，之后由 `setFileOpenHandler()` 直接交给 `appShell.openFiles()`，`FileOpenHandlerGuard` 保证在 `AppShell` 析构前摘掉回调。
- **开机自启**：`ShellRegistry::setAutostart()` 写 `~/Library/LaunchAgents/com.ffchan.FFChan.plist`（`ProgramArguments` = 可执行文件 + `--tray`，`RunAtLoad`），读回用 `QXmlStreamReader` 解析第一个 `ProgramArguments`，与 `autostartCommandFor()` 的 `路径 --tray` 字面量保持一致，避免每次启动重写。
- **右键菜单与默认程序**：`contextMenuSupported()` 在 macOS 返回 `false`（Finder 菜单需要 Quick Action / Finder Sync 扩展，是另一个带签名的 bundle）。「打开方式」在 macOS 上通过 LaunchServices 实现：`Info.plist.in` 不声明 `CFBundleDocumentTypes`，所以 FFChan 不会成为任何类型的默认程序；设置页的「打开方式」开关（`openWithSupported()` 在 macOS 返回 `true`，默认开启）调用 `lsregister -f` 把 bundle 登记为备选，关闭时先 `lsregister -u`、并在启动约 2 秒后再清理一次（macOS 每次启动都会自行登记运行中的 bundle）。系统已有的处理程序不会被替换。文件仍可通过拖拽到主窗口 / 悬浮控件 / Dock 图标，或 Finder 的「打开方式 → 其他…」进入（`QFileOpenEvent` 负责路由）。
- **窗口阴影**：无边框主窗口在 macOS 上没有系统阴影，属于 Qt 无边框窗口的通用限制，不额外处理。
- **悬浮控件**：Qt 没有「不透明 NSWindow」和原生窗口层级的接口，所以 macOS 走 `src/app/MacWindowTweaks.mm`（唯一的 ObjC++ 翻译单元，`if(APPLE)` 才编译）：`prepareFloatingWindow()` 把 `NSPanel` 设为 `NSWindowStyleMaskNonactivatingPanel` + `floatingPanel`、`opaque=NO` + 透明背景（否则窗口底色会在 orb 周围和面板阴影留白处显示成灰框）、`hasShadow=NO`（阴影由 QML 自绘），`keepWindowFloating()` 设 `NSFloatingWindowLevel` + `CanJoinAllSpaces`，并在每次重新显示后重新套用。QML 侧仍先 `QQuickWindow::setDefaultAlphaBuffer(true)`、表面加 `alphaBufferSize(8)`。`setWidgetInteractive()` 在 macOS 跳过 `setFlag()`（对可见窗口改标志会重建原生窗口丢置顶层）与 `requestActivate()`（避免激活整个 `NSApp` 把后台主窗口一并拉到最前），改用 `orderFrontRegardless` 抬起悬浮面板与非激活右键菜单（`makeFloatingPopup()`），并通过全局/局部鼠标按下监听（`setFloatingDismissMonitor()`）在点击窗口外部时自动收起。
- **主窗口拖放（macOS）**：`MainWindow.qml` 的全窗口 `DropArea` 在 macOS 上收不到 Finder 的文件拖放（窗口内容把 drag 事件吃掉了，悬浮控件自己的 `DropArea` 却正常）。`AppShell::eventFilter` 因此在窗口层截住 `DragEnter` / `DragMove` / `Drop`，把 `file://` URL 转成本地路径后调用 QML 的 `routeDroppedFiles()`，分流逻辑不变。
- **Dock 徽标**：`TaskbarProgress` 用 `setBadgeNumber(0)` 清除；负数不会被当成「无徽标」，Cocoa 后端会把 `-1` 原样显示在 Dock 上。
- **打包**：`packaging/macos/` 按架构分别出 `.dmg`（`build-bundle.sh` 部署 Qt、`build-dmg.sh` 造镜像，默认 ad-hoc 签名、无公证）。它和本节这些系统集成能力无关：菜单 / 自启 / 徽标都不参与打包逻辑。

## 4. 硬性规则（违反会坏）

- **关闭到托盘必须在 `QCloseEvent` 里 `ignore()` + `hide()`**：先 hide 再 quit 会跳过托盘状态，任务也可能被一起结束。
- **LayerShell `scope` 不要改回未知自定义名**：KWin 会回退为 `WindowType::Normal`，导致 KWin 几何 / 窗口特效对拖拽和收起时的 surface 缩放套动画。
- **LayerShell 不能在同一提交里换 margins + 旧尺寸 buffer**：拖拽、展开、收起都必须先原地改尺寸，等 configure 到了再落 margins。
- **drag surface 期间禁用合成器阴影**：合成器阴影按整块 surface 绘制，会铺满屏幕。
- **`panelSurface` 按真实宽高判断**：用 `panelShown` 会在合成器往返期间误判，阴影尺寸跟着跳。
- **Wayland 下不要在 QML 里设窗口 `x/y`**：客户端没有定位权；只有 KDE 的 KWin 规则能置顶 / 去任务栏。
- **右键菜单保持只有一项**：加回快捷动作会让菜单与悬浮控件 / `--action` 形成两套入口。
- **Windows 注册表里的路径必须过 `nativeExePath()`**：正斜杠的 exe 路径会让经典动词全线报「无法访问指定设备、路径或文件」，命令行里手敲却正常，极易误判成权限问题。
- **KDE 菜单不要写 `X-KDE-Submenu`**：Dolphin 会多套一层子菜单。
- **Xfce 改完 `uca.xml` 必须重启 Thunar**：否则读的是旧配置；用户在 Thunar 里编辑动作还会用内存态覆盖整个文件，靠下次 `syncWithSettings()` 补回。
- **Nautilus/Caja 脚本不要信任 argv 相对路径**：第二个实例的 cwd 不同，会解析错文件。
- **菜单 Exec 必须绝对路径**：依赖 PATH 或系统 `.desktop` 在便携版 / AppImage 上会找不到可执行文件。
- **字段里的 `%` 必须写成 `%%`**：否则会被当成菜单占位符吃掉。

## 5. 常见改动怎么做

1. **加快捷动作 preset**：`ShellCli` 接受新的安全 id → `AppShell::openFiles` 路由 → `FloatingWidgetPanel` 加入口 → ConvertPage 识别 preset；不需要动右键菜单。
2. **加一种 Linux 文件管理器**：`LinuxContextMenu.cpp` 的 `Backend` / 检测 / 安装 / 移除 / 状态 → `LinuxMenuFiles.cpp` 写文件 → `SettingsResidentCards` 芯片会自动出现。
3. **改悬浮控件尺寸**：`FloatingDropWidget.qml` 的 `orbSize` / `panelWidth` 与 `AppShellWidgetInternal.h` 的 `kWidgetSize` 必须一致，再检查 LayerShell 四步几何。
4. **改托盘行为**：`AppShell::eventFilter`（关闭）→ `reloadSettings` / `applySetting` → `SettingsResidentCards` 的开关与提示文案。

## 6. 验证

- 构建：`cmake --build build -j4`；冒烟（隔离环境）：`tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"`，期望 `EXIT=124`。
- Linux 在目标桌面手工确认菜单、打开方式与桌面图标：目前仅 **KDE + Dolphin** 已实机验证；GNOME（Nautilus）、Nemo、Thunar、Caja 以及高度实验性的 PCManFM / PCManFM-Qt 等非 KDE + Dolphin 环境均尚未实测。
- Windows 真机确认经典菜单与 Win11 新菜单；没有自动化用例，也不要用 Wine 代替。
- 悬浮控件：KDE Wayland 下拖拽、展开、收起各一次，重点看左上角闪烁、松手后尺寸、阴影是否铺满屏。
- 常驻：关窗应隐藏到托盘且任务继续；无托盘环境应给出可理解的提示；开机自启开关重启后仍生效。
- 任务栏进度：Windows 真机确认运行时按钮显示进度、暂停变黄、结束后消失；KDE Plasma / Unity 确认图标下进度跟随，GNOME 等桌面确认没有额外 D-Bus 流量。
- macOS：`macos.yml` 只做「构建 + 部署后离屏启动冒烟」，不跑任何 GUI 用例，所以以上菜单 / 自启 / 徽标行为仍以社区实测为准；改动 `QFileOpenEvent` 或 LaunchAgent 代码后至少要保证 Linux / Windows 构建与冒烟不受影响。
