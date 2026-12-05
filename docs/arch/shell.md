# 常驻、托盘、悬浮控件与系统右键菜单

范围：`src/app/AppShell.{h,cpp}`、`src/core/shell/`、`src/shell/`、`qml/components/Floating*.qml`、`qml/pages/settings/SettingsResidentCards.qml`。
Windows 走注册表 + `FFChanShell.dll`；Linux 走用户级原生菜单文件（KDE / GNOME / Nemo / Thunar / Caja）。

## 进程常驻 / 托盘 / 悬浮控件 / 右键菜单（总览）

- **总控**：`src/app/AppShell.{h,cpp}` 负责系统托盘图标与菜单、「关闭到托盘」（必须走 `QCloseEvent`，不要先 `hide()` 再 `quit()`）、`--tray` 隐藏启动、开机自启、最近拖入列表，以及把命令行/第二实例的「打开文件 + 快捷动作」请求路由给主窗口（`appShell.openFiles(paths, action)`）。
- **设置键**：`tray/{enabled,close-to-tray,close-prompted,start-minimized,autostart}`、`widget/{enabled,x,y}`、`shell/context-menu`；卡片在 `qml/pages/settings/SettingsResidentCards.qml`，Windows 显示经典/Win11 两行，Linux 显示每个文件管理器的启用状态芯片。
- **悬浮控件**：`qml/components/FloatingDropWidget.qml`（92 px 圆形 orb → 展开 `FloatingWidgetPanel.qml`，右键 `FloatingWidgetMenu.qml`，虚线框 `DashedFrame.qml`），窗口用 `Qt.Tool | FramelessWindowHint | WindowStaysOnTopHint | WindowDoesNotAcceptFocus`，标题固定 `FFChanWidget`。
  - **LayerShell 几何纪律（KDE Wayland 拖拽/展开/收起）**：窗口只能通过 `LayerShellQt::Window` 的 margins + desiredSize 摆放，而合成器把「buffer 尺寸 + margins」当成一次提交。**绝不能在提交里同时换 margins 和旧尺寸的 buffer**，否则会看到控件在屏幕左上角闪一下（拖动开始）、松手后先变成一整屏再缩小、收起动画像做了两遍。所以拖动用临时的全屏 drag surface：`beginLayerDrag()` 先在原地把 surface 放大（margins 不动），configure 到了再 `enterLayerDragSurface()` 把 margins 置 0（此时局部坐标就是屏幕坐标，QML 里直接算绝对位置）；松手先 `endLayerDrag()` 原地缩回，configure 后再 `finishLayerDrag()` 把 margins 落到目标矩形。展开同理：`beginLayerExpand()` 原地放大 → `finishPendingExpand()` 再移到面板位置；收起时面板内容已经透明，直接把 surface 钉到 orb 位置再缩尺寸。drag surface 期间不能用合成器阴影（会铺满整块屏），orb 由 QML `MultiEffect` 自绘阴影，其余状态仍用 `KWindowShadow`，且阴影尺寸必须跟 surface 实际尺寸一致（`panelSurface` 按真实宽高而不是 `panelShown` 判断）。**Wayland 下客户端不能自己定位/置顶/去任务栏**：只有 KDE 会由 `AppShell` 把 KWin 规则脚本写到 `$TMPDIR/ffchan-kwin-window-rules.js` 并用 `qdbus` 注入（按窗口标题匹配）；`widget/x|y` 在 Wayland 下不读不写，不要指望在 QML 里设 `x/y` 生效。
- **命令行**：`src/core/shell/ShellCli.{h,cpp}` 解析 `--action <preset>`（`mp4_h264` / `mkv_h265` / `audio_mp3` / `extract_frame`）、`--tray`、文件与目录（目录展开一层，上限 500）。
- **菜单与快捷动作分离**：右键菜单只有「用 FFChan 打开」（`ShellRegistry` / `LinuxContextMenu`），实现里没有动作表；转 MP4 / HEVC / 提取音频 / 抽取一帧等 preset id 仍由 `ShellCli`、`AppShell::openFiles`、`FloatingWidgetPanel` 共用，新增快捷动作不需要改右键菜单。
- **Windows 系统集成**：`ShellRegistry` 只写 HKCU——经典文件动词（`…\shell\FFChan`，直接一个「用 FFChan 打开」）+ Win11 `IExplorerCommand` COM 处理器（`FFChanShell.dll`，直接一个顶层命令，无子菜单；即 `src/CMakeLists.txt` 的 `ffchan_shell` MODULE 目标，`-fno-exceptions -fno-rtti`）+ 开机自启（`HKCU\…\Run`）。该 DLL 缺失时只有 Win11 菜单不可用，其他功能不受影响。Windows 侧只能真机手工验证（已无 Wine 自动化）。
- **右键菜单只有一项**：Windows 与 Linux 都只注册「用 FFChan 打开」，不再生成转 MP4 / 转 HEVC / 提取音频 / 抽取一帧等快捷动作（这些快捷动作仍在悬浮控件与 `--action` 命令行里）。Linux 的 `LinuxContextMenu.{h,cpp}` + `LinuxMenuFiles.{h,cpp}` 共用同一个 `shell/context-menu` 开关，按检测到的文件管理器写入用户级原生菜单：
  - KDE：`~/.local/share/kio/servicemenus/ffchan.desktop` 顶层单条 ServiceMenu（`Type=Service`、`ServiceTypes=KonqPopupMenu/Plugin`、`Actions=ffchan-open;` 只列这一条；**不要**写 `X-KDE-Submenu`，否则 Dolphin 会多套一层子菜单）。KF5 5.85+ / KF6 都读这里，不要再写 `kservices5/ServiceMenus`。
  - GNOME：`~/.local/share/nautilus/scripts/<本地化菜单名>` 一个可执行脚本，GNOME Files 显示在「Scripts」子菜单里；原生脚本无法进入顶层，也不在文件夹背景菜单出现。脚本不能直接信任 argv：Nautilus/Caja 以「当前视图目录」为工作目录，argv 可能是相对路径（第二个 FFChan 实例转发后会在自己的 cwd 解析错），所以脚本优先从 `NAUTILUS_SCRIPT_SELECTED_FILE_PATHS` / `CAJA_SCRIPT_SELECTED_FILE_PATHS`（换行分隔、绝对路径）重建参数。
  - Cinnamon：`~/.local/share/nemo/actions/ffchan-open.nemo_action` 单条 action，`Name` 就是本地化的「用 FFChan 打开」；`Extensions=any;` 必须单独成项，`%F` 靠 `Quote=double` 逐个加引号。
  - Xfce：`~/.config/Thunar/uca.xml` 单条 `<unique-id>ffchan-open</unique-id>`（**无** `<submenu>`），按 unique-id 前缀增删，用户自己的动作原样保留；**修改后必须重启 Thunar**（`thunar -q` 再打开），且用户在 Thunar 里编辑自定义动作会用内存态覆盖整个文件，FFChan 下次启动时由 `syncWithSettings()` 补回。Thunar 会自己转义 `%F`，命令里不能再加引号。
  - MATE：`~/.config/caja/scripts/<本地化菜单名>`（注意是 `XDG_CONFIG_HOME`，不是 `data`），选区与文件夹背景菜单都会出现。
  - 旧版本留下的多动作布局（Nemo `ffchan-*.nemo_action`、脚本 `FFChan/` 子目录、Thunar 多个 `ffchan-*` 动作）在重新启用时会被清掉，不会和新菜单并存。
  - 未检测到任何已知文件管理器时写入全部后端；检测同时看 `XDG_CURRENT_DESKTOP`/`XDG_SESSION_DESKTOP`/`DESKTOP_SESSION` 与可执行文件（`dolphin`/`plasmashell`、`nautilus`、`nemo`、`thunar`、`caja`）。
- **安装版与便携版/AppImage**：菜单 Exec 一律用绝对路径（AppImage 取 `$APPIMAGE`，见 `ShellIntegration::executablePath()`），不依赖 PATH 或系统级 `.desktop`；可执行文件移动、界面语言切换、后装文件管理器都会在启动/切语言时由 `syncWithSettings()` 检测并重写菜单；关闭开关会删除所有本项目写入的菜单文件与图标。图标从 qrc `:/icon.png` 写到 `~/.local/share/icons/hicolor/256x256/apps/ffchan.png`（写不进时退回 `video-x-generic`）。Exec/命令里的路径用单引号引用（KShell / `g_shell_parse_argv` / `/bin/sh` 都认），字段里的字面 `%` 写成 `%%`。
- **菜单验证**：Linux 在目标 DE 手工确认（KDE / Nemo / Thunar / Nautilus），Windows 真机确认经典菜单与 Win11 新菜单；没有自动化用例。
