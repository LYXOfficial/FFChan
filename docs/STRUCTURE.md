# 仓库目录结构

> **职责**：告诉你「要改的东西大概在哪」，以及本仓库的目录组织约定。
> **什么时候读**：接到任务先扫一眼本文，再去 [`ARCHITECTURE.md`](ARCHITECTURE.md) 看整体设计，最后按模块读 [`arch/`](arch/README.md)。
> 文件数量会随开发变化，本文只保证目录与关键入口正确。

## 1. 先记住两条组织约定

1. **门面 + 同名子目录**：大的服务类只保留一个薄门面（facade），实现放在同名子目录里。例如 `src/services/FFmpegService.cpp` 只做转发，真正实现在 `src/services/ffmpeg/`。**改功能先看子目录**，只读门面会找不到代码。
2. **QML 只做界面，C++ 做能力**：页面（`qml/pages/`）通过 `Loader.cpp` 注册的 context property 调服务；不要在 QML 里拼 FFmpeg 命令或读写配置文件。

## 2. 顶层目录

| 目录 / 文件 | 作用 |
|---|---|
| `src/` | C++ 源码：`app/`（启动、常驻、设置）、`core/`（队列、配置、系统集成）、`services/`（媒体 / 图片 / 代码截图 / 文档 / FFmpeg 安装）、`shell/`（Win11 右键菜单 DLL） |
| `qml/` | 界面：`pages/<模块>/`、`components/`、`wizard/` |
| `tests/` | `unit/`（5 个纯逻辑单测）、`support/`、`fixtures/` |
| `docs/` | 开发文档（本目录）：`ARCHITECTURE.md`、`STRUCTURE.md`、`BUILD_AND_CI.md`、`arch/`（模块避坑） |
| `packaging/` | AppImage、deb/rpm/pacman、Windows 便携包与 NSIS 安装器 |
| `tools/` | lint、测试启动器、演示素材、设置页截图、i18n 辅助、版本号 |
| `translations/` | 界面 `en.json` / `zh_CN.json`；服务层 `services_en.json` |
| `shaders/` | `video_fx.frag`（统一 GPU 视频特效着色器） |
| `third_party/` | vendored 依赖：`miniz`（ZIP）、`qsourcehighlite`（语法高亮） |
| `.agents/` | agent 运行台账：`OPEN_ISSUES.md`、`TEST_METHODOLOGY.md`（不进发布包） |
| `.github/workflows/` | `ci.yml`、`nightly.yml`、`packages.yml` |
| 根目录 `*.md` | **用户文档**：`README` / `MANUAL` / `CODECS` / `DOCUMENTS` / `CONFIG` / `BUILDING`；外加 `AGENTS.md`（agent 协作）与 `LICENSE.md` |
| `CMakeLists.txt` / `CMakePresets.json` / `Makefile` / `Makefile.win` | 构建入口 |

## 3. 目录树

```text
FFChan/
├── CMakeLists.txt                # 根 CMake（C++23、Qt6、ZLIB / yaml-cpp / QtAwesome；Qt6::Test 可选）
├── CMakePresets.json             # Windows 预设：windows-msvc / mingw / clang-mingw / clang-cl
├── Makefile / Makefile.win       # GNU Make 封装（JOBS=4）/ Windows MSVC NMake 封装
├── README.md / README.en.md      # 项目入口（中 / 英）
├── MANUAL.md                     # 用户：使用手册
├── CODECS.md / DOCUMENTS.md      # 用户：音视频 / 办公文档格式说明
├── CONFIG.md                     # 用户：配置文件位置、手动修改与找回
├── BUILDING.md                   # 用户：从源码构建
├── AGENTS.md                     # coding agent 协作规则（每次会话自动加载）
├── docs/                         # 开发文档
│   ├── README.md                 # 开发文档入口 / 按任务导航
│   ├── ARCHITECTURE.md           # 架构总览（先读这篇）
│   ├── STRUCTURE.md              # 本文：目录结构
│   ├── BUILD_AND_CI.md           # 构建、测试、lint、CI 与发布
│   └── arch/                     # 模块级避坑：media / pictures / codeshot / documents / textcodec / queue / shell / settings / wizard / qml-pitfalls / packaging
├── .agents/                      # OPEN_ISSUES.md、TEST_METHODOLOGY.md；_work/ 为本地临时目录（gitignore）
├── .github/workflows/
│   ├── ci.yml                    # push/PR：Linux 构建 + 全量 ctest + lint；Windows 构建 + 核心单测 + 安装器冒烟
│   ├── nightly.yml               # quality 质检门 + Win/Linux × x64/ARM64 矩阵 + 正式 release
│   └── packages.yml              # Debian/Fedora/Arch 容器 → deb/rpm/pacman + 安装冒烟
├── shaders/
│   └── video_fx.frag             # 统一 GPU 视频特效着色器（qt_add_shaders → .qsb）
├── translations/
│   ├── zh_CN.json / en.json      # 界面文案（键集合必须完全一致）
│   └── services_en.json          # 服务层消息英文目录（中文为源语言，故无 zh 文件）
├── packaging/
│   ├── ffchan.desktop / FFMPEG_BUNDLE.md
│   ├── linux/                    # build-appimage.sh、build-packages.sh、nfpm.yaml、sign-artifacts.sh、README.md
│   └── windows/                  # package.ps1、installer.nsi、build-installer.*、assets、preview、README.md
├── third_party/
│   ├── miniz/                    # vendored MIT ZIP/deflate（ZipMini 后端）
│   └── qsourcehighlite/          # vendored MIT 语法高亮（CodeShot 主要 token 源）
├── qml/                          # 当前 174 个 .qml + 18 个 .js
│   ├── MainWindow.qml            # 主壳装配（页面栈 / 拖放路由 / 队列按钮）
│   ├── SingleInstanceDialog.qml  # 「FFChan 已在运行」提示（带文件投递成功时不弹）
│   ├── Wizard.qml                # 首次启动向导外壳，6 步正文在 wizard/
│   ├── wizard/                   # WizardStep{Welcome,Theme,Ffmpeg,Docs,Hw,Ready} + StepIndicator
│   ├── components/               # 通用控件与浮层
│   │   ├── App* / Card / PillButton / FaIcon / HelpTip / ConfirmDialog / …
│   │   ├── AnimatedTabContainer / SidebarRail / QueueTriggerButton / MainWindowDropRouter
│   │   ├── QueueFlyout.qml       # 悬浮队列面板；任务行在 queue/QueueTaskRow.qml
│   │   ├── Floating{DropWidget,WidgetOrb,WidgetPanel,WidgetMenu}.qml / DashedFrame.qml
│   │   ├── docengine/ ffmpegdl/ queue/   # 文档引擎卡片、FFmpeg 下载、队列行组件
│   │   └── HwAccelLabels.js / UncommonReason.js / ScaleAlgoLabels.js / FloatingWidgetLogic.js
│   └── pages/
│       ├── HomePage.qml          # 欢迎页与拖放区
│       ├── ConvertPage.qml       # 媒体工作台外壳，实现见 convert/（41 .qml）
│       ├── PicturesPage.qml      # 图片工坊外壳，实现见 pictures/（28 .qml）
│       ├── DocumentsPage.qml     # 文档页外壳，实现见 documents/（10 .qml）
│       ├── CodeShotPage.qml      # 代码截图外壳，实现见 codeshot/（7 .qml）
│       ├── TextCodecPage.qml     # 文字编码页外壳，实现见 textcodec/（6 .qml）
│       └── SettingsPage.qml      # 设置页外壳，实现见 settings/（16 .qml）
├── src/
│   ├── CMakeLists.txt            # ffchan_core 静态库 + FFChan + ffchan_shell(.dll) + shaders/LTO/strip/dxgi
│   ├── qml.qrc                   # 196 条：QML/JS、icon.png、三份翻译 JSON
│   ├── icon.rc / main.cpp        # Windows 图标；入口（单实例锁 + ShellCli 解析 + 启动引擎）
│   ├── app/
│   │   ├── Loader.cpp/.h         # QML 引擎初始化、context property 注册、单实例激活服务
│   │   ├── AppShell.cpp/.h       # 常驻：托盘、关闭到托盘、悬浮控件、开机自启、启动请求路由
│   │   ├── AppShellWidget.cpp/.h # 悬浮控件窗口（LayerShell / 置顶几何）
│   │   ├── AppShellLayerWidget.cpp # 悬浮控件 LayerShell 拖拽、跨屏迁移
│   │   ├── AppShellWidgetInternal.h # 两份 Widget 实现共享的 kWidgetSize / widgetScreen
│   │   ├── WindowShadow.cpp/.h   # 无边框窗口阴影（可选 KF6WindowSystem）
│   │   ├── Settings.cpp/.h       # 内存设置门面（SettingsStore + SettingsManager）
│   │   ├── settings/             # SettingsStore.h / SettingsYaml.cpp（YAML 键白名单）/ SettingsInternals.h
│   │   └── SettingsBridge.cpp/.h # 设置页 QML 桥接（`settings`）
│   ├── core/
│   │   ├── AppPaths.cpp/.h       # 便携配置目录解析与旧格式清理
│   │   ├── Localization.cpp/.h   # 服务层消息目录（services_<lang>.json）
│   │   ├── ShellIntegration.cpp/.h # 右键菜单 / 开机自启的 QML 门面（`appShell.shell`）
│   │   ├── shell/                # ShellCli / ShellRegistry / LinuxContextMenu / LinuxMenuFiles
│   │   ├── Sysfetch.cpp/.h       # 文件/系统/路径门面（`sysfetch`）
│   │   ├── sysfetch/             # FFmpegDiscovery / OutputNaming / SystemAppearance
│   │   ├── TaskQueueManager.cpp/.h # 任务队列门面（`taskQueue`）
│   │   ├── queue/                # QueueApi / QueueJobs / QueueHistory / QueueOutput / QueueLimits.h
│   │   └── ThemeManager / Translator / ToolOutputCleanup.h / ZipMini.h
│   ├── shell/                    # FFChanShell.cpp / .def + *Guids.h / *Interfaces.h：Win11 右键菜单 COM 处理器
│   └── services/
│       ├── FFmpegService.cpp/.h  # 媒体门面（`ffmpeg`）；实现在 ffmpeg/（24 个）
│       ├── AudioPreviewEngine.cpp/.h # 实时 FFmpeg PCM 管道直连 QAudioSink
│       ├── ImageService.cpp/.h   # 图片门面（`imageService`）；实现在 image/（12 个）
│       ├── CodeShotService.cpp/.h # 代码截图门面（`codeShot`）；实现在 codeshot/（11 个）
│       ├── TextCodecService.cpp/.h # 文字编码门面（`textCodec`）；实现在 textcodec/（12 个）
│       ├── DocumentService.cpp/.h # 文档门面（`docService`）；实现在 document/（21 个，含 ofd/ 13 个）
│       ├── LinuxFFmpegSetup.cpp/.h # Linux FFmpeg 安装门面（`linuxFFmpegSetup`）
│       └── linuxsetup/           # 8 个：SetupDetect / Distro / Sources / Download{Linux,Windows} / Winget / Install
├── tests/
│   ├── CMakeLists.txt            # glob 自动发现 unit/gui/e2e；当前只有 unit
│   ├── unit/                     # 5 个纯逻辑单测
│   ├── fixtures/generate_fixtures.sh
│   └── support/                  # ffchan_test.h / quiet-audio.env / alsa-null.conf
└── tools/
    ├── lint/run_lint.py          # qmllint / i18n / qrc / shell / 行数 / C++ 告警 / clang-tidy
    ├── test/                     # build_tests.sh / run_test.sh / run-isolated.sh
    ├── demo/                     # 演示素材脚本（如 subtitle_demo.sh）
    ├── settings-ui/              # 设置页样张与截图脚本
    ├── i18n_add.py               # 向两份界面翻译目录写键
    ├── version.sh                # vYY.MM.DD.N 版本号
    └── clean-config-artifacts.sh # 清理配置残留（打包 / 发布辅助）
```

## 4. 按任务找位置

| 要做的事 | 先看 |
|---|---|
| 改转码 / 预览 / 字幕 / 硬编 | `qml/pages/convert/`、`src/services/ffmpeg/`、[`arch/media.md`](arch/media.md) |
| 改图片编辑 / 导出 / 抠图 | `qml/pages/pictures/`、`src/services/image/`、[`arch/pictures.md`](arch/pictures.md) |
| 改代码高亮 / 分页 / 字体 | `qml/pages/codeshot/`、`src/services/codeshot/`、[`arch/codeshot.md`](arch/codeshot.md) |
| 改办公文档 / PDF / OFD / 引擎 | `src/services/document/`、[`arch/documents.md`](arch/documents.md) |
| 改文字编码 / Base / 字符集 / 摘要 | `qml/pages/textcodec/`、`src/services/textcodec/`、[`arch/textcodec.md`](arch/textcodec.md) |
| 改队列 / 并发 / 历史 / 单实例 | `src/core/queue/`、`TaskQueueManager`、[`arch/queue.md`](arch/queue.md) |
| 改托盘 / 悬浮控件 / 右键菜单 | `src/app/AppShell.*`、`src/core/shell/`、`src/shell/`、[`arch/shell.md`](arch/shell.md) |
| 加设置项 / 改主题 / 改配置键 | `qml/pages/settings/`、`src/app/settings/`、[`arch/settings.md`](arch/settings.md) |
| 改首次向导 / FFmpeg 安装 | `qml/wizard/`、`src/services/linuxsetup/`、[`arch/wizard.md`](arch/wizard.md) |
| 改打包 / 安装器 | `packaging/`、[`arch/packaging.md`](arch/packaging.md) |
| 改构建 / 测试 / CI | [`BUILD_AND_CI.md`](BUILD_AND_CI.md) |

## 5. 不在仓库里的东西

`build/`、`build-tests/`、`build-lint/`、`build-win/`、`dist/`、`.agents/_work/`、`ffchan_config.yaml`、`ffchan_history.json` 都是本地产物，已 gitignore，不要提交。
