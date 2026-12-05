# 仓库目录结构（完整树）

> 由 [`AGENTS.md`](../AGENTS.md) §2 拆出。改代码前先用 [`docs/arch/README.md`](arch/README.md) 定位模块文档。
> 大文件都是「门面 + 子目录」：`ConvertPage.qml` / `ImageService.cpp` / `FFmpegService.cpp` / `CodeShotService.cpp` / `DocumentService.cpp` / `TaskQueueManager.cpp` 只剩门面（200–460 行），实现都在同名子目录里。

> 2026-12 重构后，**大文件都是「门面 + 子目录」**：`ConvertPage.qml` / `ImageService.cpp` / `FFmpegService.cpp` / `CodeShotService.cpp` / `DocumentService.cpp` / `TaskQueueManager.cpp` 只剩门面（200–460 行），真正实现在同名子目录里。**改功能先看子目录**，只读门面会找不到代码。

```text
FFChan/
├── CMakeLists.txt                # 根 CMake（C++23、Qt6、ZLIB / yaml-cpp / QtAwesome；Qt6::Test 可选）
├── CMakePresets.json             # Windows 预设：windows-msvc / mingw / clang-mingw / clang-cl
├── Makefile / Makefile.win       # GNU Make 封装（JOBS=4）/ Windows MSVC NMake 封装
├── BUILDING.md / BUILDING.en.md  # Linux / Windows（x64 & ARM64）构建指南（中 / 英）
├── README.md / README.en.md      # 项目说明（中 / 英）· MANUAL.md 使用手册 · CODECS.md 格式说明 · AGENTS.md 本文件
├── docs/
│   ├── CONFIG.md                 # 配置键段、便携目录解析、损坏备份与旧格式清理（配置权威说明）
│   ├── BUILD_AND_CI.md           # 测试/lint 体系、CI/nightly/packages 发布门、CMake 开关与版本号
│   └── arch/                     # 模块级避坑要点：media / pictures / codeshot / documents / queue / shell / settings / wizard / qml-pitfalls / packaging
├── .github/workflows/
│   ├── ci.yml                    # Linux 全量 ctest + lint；Windows 构建 + tst_core_utils
│   ├── nightly.yml               # quality 质检门 + Win/Linux × x64/ARM64 矩阵 + 正式 release
│   └── packages.yml              # Linux 发行版包：Debian/Fedora/Arch 容器 → deb/rpm/pacman + 安装冒烟
├── shaders/
│   └── video_fx.frag             # 统一 GPU 视频特效着色器（qt_add_shaders → .qsb）
├── translations/
│   ├── zh_CN.json                # 界面文案中文（键集合必须与 en.json 完全一致）
│   ├── en.json                   # 界面文案英文
│   └── services_en.json          # 服务层消息英文目录（Localization；中文为源语言，故无 zh 文件）
├── packaging/
│   ├── ffchan.desktop / FFMPEG_BUNDLE.md
│   ├── linux/
│   │   ├── build-appimage.sh     # 自包含 AppImage（Qt 运行时 + FFmpeg）
│   │   ├── build-packages.sh     # 原生 deb / rpm / pacman 包（nFPM，从 cmake --install 取内容）
│   │   ├── nfpm.yaml             # 三种格式的元数据与各发行版依赖
│   │   └── README.md             # 发行版包说明、依赖策略与已知限制
│   └── windows/                  # 便携包 + NSIS 安装程序（installer.nsi / build-installer.* / assets / README）
├── third_party/
│   ├── miniz/                    # vendored MIT ZIP/deflate（ZipMini 后端，内存 API，静态编入）
│   └── qsourcehighlite/          # vendored MIT 语法高亮（CodeShot 主要 token 源）
├── qml/                          # 约 160 个 .qml + 14 个 .js（页面与组件都已拆分，文件数持续增长）
│   ├── MainWindow.qml            # 主壳装配（页面栈 / 拖放路由 / 队列按钮），侧栏在 components/
│   ├── SingleInstanceDialog.qml  # 「FFChan 已在运行」提示（带文件投递成功时不弹）
│   ├── Wizard.qml                # 首次启动向导外壳，6 步正文在 wizard/
│   ├── wizard/                   # WizardStep{Welcome,Theme,Ffmpeg,Docs,Hw,Ready} + StepIndicator
│   ├── components/               # 通用控件（App*/Card/PillButton/FaIcon/HelpTip/ConfirmDialog…）
│   │   ├── AnimatedTabContainer / SidebarRail / QueueTriggerButton / MainWindowDropRouter
│   │   ├── QueueFlyout.qml       # 悬浮队列面板；任务行在 queue/QueueTaskRow.qml
│   │   ├── FloatingDropWidget / FloatingWidgetPanel / FloatingWidgetMenu / DashedFrame  # 悬浮控件
│   │   ├── queue/ ffmpegdl/ linuxffmpeg/ docengine/   # 队列行 / 下载 / Linux 安装 / 文档引擎组件
│   │   └── HwAccelLabels.js / UncommonReason.js / ScaleAlgoLabels.js
│   └── pages/
│       ├── HomePage.qml          # 欢迎页与拖放区
│       ├── ConvertPage.qml       # 媒体工作台外壳（约 280 行），实现见 convert/
│       ├── convert/              # 41 .qml + 5 .js：VideoStage/Playback/Inspector*/各 Section/Glue
│       ├── PicturesPage.qml      # 图片工坊外壳（约 390 行），实现见 pictures/
│       ├── pictures/             # 28 .qml + 3 .js：Canvas/Inspector/PanZoom/CropOverlay/Tab*
│       ├── CodeShotPage.qml      # 代码截图外壳（约 400 行），实现见 codeshot/
│       ├── codeshot/             # 7 .qml：Editor/Preview/Canvas/Font/Options/Footer/Lightbox
│       ├── DocumentsPage.qml     # 文档页外壳（约 400 行），实现见 documents/
│       ├── documents/            # 10 .qml + 2 .js：预览/导出/格式卡片
│       ├── SettingsPage.qml      # 设置页外壳（约 200 行），实现见 settings/
│       └── settings/             # 设置分区卡片（外观/行为/FFmpeg/硬编/文档引擎/命名/常驻托盘）
├── src/
│   ├── CMakeLists.txt            # ffchan_core 静态库 + FFChan + ffchan_shell(.dll) + shaders/LTO/strip/dxgi
│   ├── qml.qrc                   # 168 条：QML/JS、icon.png、三份翻译 JSON
│   ├── icon.rc / main.cpp        # Windows 图标；入口（单实例锁 + ShellCli 解析 + 启动引擎）
│   ├── app/
│   │   ├── Loader.cpp/.h         # QML 引擎初始化、上下文属性注册、单实例激活服务
│   │   ├── AppShell.cpp/.h       # 常驻：托盘、关闭到托盘、悬浮控件、开机自启、启动请求路由
│   │   ├── WindowShadow.cpp/.h   # 无边框窗口阴影（可选 KF6WindowSystem）
│   │   ├── Settings.cpp/.h       # 内存设置门面（SettingsStore + SettingsManager）
│   │   ├── settings/             # SettingsStore.h / SettingsYaml.cpp（YAML 键白名单）/ SettingsInternals.h
│   │   └── SettingsBridge.cpp/.h # 设置页 QML 桥接（`settings`）
│   ├── core/
│   │   ├── AppPaths.cpp/.h       # 便携配置目录解析与旧格式清理
│   │   ├── Localization.cpp/.h   # 服务层消息目录（services_<lang>.json）
│   │   ├── ShellIntegration.cpp/.h # 右键菜单 / 开机自启的 QML 门面（`appShell.shell`）
│   │   ├── shell/                # ShellCli（--action/--tray/文件参数）+ ShellRegistry（HKCU 动词、自启）+ LinuxContextMenu/LinuxMenuFiles（Linux 原生右键菜单）
│   │   ├── Sysfetch.cpp/.h       # 文件/系统/路径门面（`sysfetch`）
│   │   ├── sysfetch/             # FFmpegDiscovery / OutputNaming / SystemAppearance（取色与明暗）
│   │   ├── TaskQueueManager.cpp/.h # 任务队列门面（`taskQueue`）
│   │   ├── queue/                # QueueApi / QueueJobs / QueueHistory / QueueOutput / QueueLimits.h
│   │   └── ThemeManager / Translator / ToolOutputCleanup.h / ZipMini.h
│   ├── shell/                    # FFChanShell.cpp + *Guids.h/*Interfaces.h：Win11 右键菜单 COM 处理器
│   └── services/
│       ├── FFmpegService.cpp/.h  # 媒体门面（`ffmpeg`，约 290 行）；实现在 ffmpeg/
│       ├── ffmpeg/               # 24 个：PathResolver/Capabilities/CodecMatrix/HwAccel/MuxArgs/Subtitles/…
│       ├── AudioPreviewEngine.cpp/.h # 实时 FFmpeg PCM 管道直连 QAudioSink
│       ├── ImageService.cpp/.h   # 图片门面（`imageService`）；实现在 image/
│       ├── image/                # 12 个：Decode/ExportPlan/Export/Ico/Matting/Transform/Resize/…
│       ├── CodeShotService.cpp/.h # 代码截图门面（`codeShot`）；实现在 codeshot/
│       ├── codeshot/             # 11 个：Language/Lexer/HighlightLibrary/Fonts/Layout/Render/Paging
│       ├── DocumentService.cpp/.h # 文档门面（`docService`）；实现在 document/
│       ├── document/             # 20 个：Convert/Pdf/Ooxml*/OdfEpub/Native/Engines*/Staging/…
│       ├── document/ofd/         # 13 个：OfdPackage*/TextExtractor/Renderer/Writer/Export
│       ├── LinuxFFmpegSetup.cpp/.h # Linux FFmpeg 安装门面（`linuxFFmpegSetup`）
│       └── linuxsetup/           # 8 个：SetupDetect/Distro/Sources/Download{Linux,Windows}/Winget/Install
├── tests/                        # CTest：fixtures + unit + gui + e2e（CMake glob 自动发现）
│   ├── unit/ gui/ e2e/ fixtures/ support/   # 见 §3
│   └── win/                      # Windows 右键菜单处理器宿主（MinGW + Wine，不进 CTest）
└── tools/                        # lint/ test/ demo/ · i18n_add.py · version.sh
```
