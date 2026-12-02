# AGENTS.md — FFChan 项目协作指南

本文档为在 `/media/Coding/FFChan` 仓库中工作的编码 Agent 与开发者提供项目结构、核心架构、构建测试命令及开发约定。

---

## 1. 项目概况

**FFChan**（「媒体小工坊！」，Alckan 的继任者）是一款跨平台（**Linux & Windows**，x64 & ARM64）本地媒体、图片与办公文档处理桌面软件，基于 **C++23**、**Qt 6**（`Quick`、`QuickControls2`、`Qml`、`Widgets`、`Multimedia`、`ShaderTools`，可选 `Pdf`）和 **FFmpeg / FFprobe** 开发。

最终编译产物为单文件可执行程序 **`FFChan`**（Windows 下为 `FFChan.exe`，`MinSizeRel` + LTO + strip 体积约 1.5 MB）。

---

## 2. 仓库目录结构

```text
FFChan/
├── CMakeLists.txt                # 根 CMake（C++23、Qt6、ZLIB / yaml-cpp / QtAwesome）
├── Makefile                      # GNU Make 封装（Linux + Windows MSYS2 / Git Bash）
├── Makefile.win                  # Windows 原生 MSVC NMake 封装
├── BUILDING.md                   # Linux / Windows（x64 & ARM64）构建指南
├── .github/workflows/nightly.yml # 每日构建矩阵：Windows/Linux × x64/ARM64 + 滚动 nightly 发布
├── shaders/
│   └── video_fx.frag             # 统一 GPU 视频特效片段着色器（qt_add_shaders 编译为 .qsb）
├── translations/
│   ├── zh_CN.json                # 简体中文文案（必须与 en.json 保持 100% 键一致）
│   └── en.json                   # 英文文案
├── packaging/
│   ├── ffchan.desktop            # Linux 桌面入口（Exec=FFChan）
│   ├── FFMPEG_BUNDLE.md          # Windows/Linux 内置 FFmpeg 与运行时打包说明
│   ├── linux/build-appimage.sh   # 自包含 AppImage（Qt 运行时 + FFmpeg）构建脚本
│   └── windows/package.ps1       # Windows 便携包：windeployqt + 本地 VC 运行时 + 双 ZIP
├── qml/
│   ├── MainWindow.qml            # 主壳、侧边栏导航、全局拖拽浮层、右上角悬浮队列按钮
│   ├── components/
│   │   ├── AnimatedTabContainer.qml  # 零闪烁 WinUI 3 Fluent 上滑切页容器
│   │   ├── AppComboBox.qml / AppProgressBar.qml / AppSlider.qml / AppSwitch.qml / AppTextField.qml
│   │   ├── Card.qml / PillButton.qml / FaIcon.qml / ConfirmDialog.qml / ColorPickerPopup.qml
│   │   └── QueueFlyout.qml       # 悬浮任务队列面板（与高频进度刷新解耦）
│   └── pages/
│       ├── HomePage.qml          # 欢迎页、快捷拖放区与预设入口
│       ├── ConvertPage.qml       # 媒体工作台（转码 / 抽帧 / GIF，实时 GPU 画面 + 实时混音预览）
│       ├── PicturesPage.qml      # 图片工坊（1:1 缩放平移、并排对照、裁剪、抠图、动图多帧、ICO）
│       ├── DocumentsPage.qml     # 办公文档 / PDF / Markdown 互转与逐页导图
│       └── SettingsPage.qml      # 主题、强调色、语言、FFmpeg 路径、硬件加速 API、VA-API 设备
└── src/
    ├── CMakeLists.txt            # FFChan 目标、qt_add_shaders、LTO/strip 体积优化、WIN32 链接 dxgi
    ├── qml.qrc                   # 内嵌 QML、icon.png 与翻译 JSON
    ├── icon.rc                   # Windows 内嵌程序图标
    ├── main.cpp                  # 程序入口
    ├── app/
    │   ├── Loader.cpp/.h         # QML 引擎初始化与上下文属性注册
    │   ├── Settings.cpp/.h       # YAML 持久化配置（ffchan_config.yaml）
    │   └── SettingsBridge.cpp/.h # 设置页 QML 桥接（`settings`）
    ├── core/
    │   ├── Sysfetch.cpp/.h       # 文件对话框、系统辅助、路径/URL 工具（`sysfetch`）
    │   ├── TaskQueueManager.cpp/.h  # 后台任务队列，支持暂停/继续/取消与日志（`taskQueue`）
    │   ├── ThemeManager.cpp/.h   # 浅色/深色/跟随系统主题与强调色混色（`theme`）
    │   ├── Translator.cpp/.h     # JSON 多语言加载器（`i18n`）
    │   └── ZipMini.h             # 基于 ZLIB 的轻量 OOXML 解压/打包工具
    └── services/
        ├── FFmpegService.cpp/.h  # 媒体探测、真机 GPU/硬编探测、转码参数拼接、小众格式兼容代理（`ffmpeg`）
        ├── AudioPreviewEngine.cpp/.h # 实时 FFmpeg `-re` PCM 管道直连 Qt6 `QAudioSink`
        ├── ImageService.cpp/.h   # 多帧动图编辑、区域抠图、自定义 ICO、各格式精细参数导出（`imageService`）
        └── DocumentService.cpp/.h # 原生 ZLIB+XML+Qt6::Pdf 文档转换 + LibreOffice/Pandoc 回退（`docService`）
```

---

## 3. 构建、冒烟测试与校验命令

### 本地构建（支持离线环境）
无网络环境下复用 `build/_deps/qtawesome-src` 缓存时，必须加 `-DFETCHCONTENT_UPDATES_DISCONNECTED=ON`（或 `OFFLINE=1`）：

```bash
# 通过 Makefile
make OFFLINE=1

# 或直接调用 CMake
cmake -B build -DCMAKE_BUILD_TYPE=MinSizeRel -DFFCHAN_ENABLE_LTO=ON -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
cmake --build build -j4
```

### 无头启动冒烟测试
每次修改 QML、着色器或 C++ 导出属性后都应执行一次，确保无 QML 编译错误、着色器加载异常或缺失图标：

```bash
QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan 2>&1; echo "EXIT=$?"
```
- 正常结果：`EXIT=124`（进程平稳运行至超时），无 QML / `ShaderEffect` / FontAwesome 警告。

### 翻译键一致性检查
确认 `translations/zh_CN.json`、`translations/en.json` 与所有 `qml/` 中的 `i18n.tr("...")` 调用完全一致：

```bash
python3 -c '
import json, glob, re
zh = json.load(open("translations/zh_CN.json"))
en = json.load(open("translations/en.json"))
used = set()
for p in glob.glob("qml/**/*.qml", recursive=True):
    used.update(re.findall(r"i18n\.tr\(\"([^\"]+)\"\)", open(p).read()))
assert set(zh) == set(en) and not (used - set(zh)), (set(zh)-set(en), set(en)-set(zh), used-set(zh))
print("i18n OK:", len(zh), "keys")
'
```

### 自动化测试与 lint 体系
仓库已内置可重复、离线可用的测试与静态检查，入口都在 `Makefile`：

```bash
make test          # 配置 + 编译 build-tests/，运行完整 ctest（unit + gui + e2e）
make fixtures      # 只生成 tests/fixtures 里的确定性音视频/图片/文档素材
make lint          # 严格 lint：QML / i18n / qrc / shell / C++ 编译告警 + clang-tidy
make lint-report   # 同上但发现缺陷也返回 0，适合本地巡检或基线记录
make check         # lint + test
```

- **测试目录**（CMake 自动发现，新增文件无需改 CMake）：
  - `tests/unit/tst_*.cpp`：Qt Test，链接 `ffchan_core` 静态库（应用真实代码，不含 main）。
  - `tests/gui/tst_*.cpp`：Qt Test + 真实 QML 引擎（链接 `src/qml.qrc` 与 shaders），离屏渲染并截图到 `.agents/screenshots/`。
  - `tests/e2e/test_*.sh`：真实 ffmpeg 端到端脚本（仅 Linux/CTest 启用）。
  - `tests/fixtures/generate_fixtures.sh`：用 lavfi 本地生成 sample_h264/hevc/mpeg2/wmv/vp9、10-bit、yuv444、旋转元数据、音频、GIF/WebP、文档等素材。
  - `tests/support/ffchan_test.h`：`fixturePath` / `runProcess` / `probeJson` / `generateTestClip` 等公共辅助。
- **构建产物**：`build-tests/`（Debug、ccache、离线复用 `build/_deps/qtawesome-src`）。并发构建请用 `tools/test/build_tests.sh`（内部 `flock`），单测运行可用 `tools/test/run_test.sh <正则>`。
- **Windows 无 MSVC**：`CMakePresets.json` 提供 `windows-mingw`（GCC x64）、`windows-clang-mingw`（LLVM-MinGW x64）、`windows-clang-cl`（MSVC ABI x64/ARM64）；`QT_DIR` 指向对应 Qt kit。GNU Make 也支持 `make CC=gcc CXX=g++ ...`，MinGW 打包加 `DEPLOY_RUNTIME=1`。GCC/LLVM-MinGW 不能链接 MSVC Qt。
- **版本号**：本地默认 `v.dev`；部署/打包用 `-DFFCHAN_VERSION=vYY.MM.DD.N` 或 `make VERSION=...`；`tools/version.sh` 按 HEAD 日期和当天第 n 次提交生成，nightly 自动传入。
- **Nightly 发布**：每次有代码更新时，以 `vYY.MM.DD.N` 为 tag 创建**正式 release**（非 prerelease、latest），release 资产文件名带版本号；Windows 提供无后缀（不带 FFmpeg）与 `_with_ffmpeg` 两种 ZIP，release 推荐后者；正文包含 commit hash 与 commit message；没有新提交则跳过；手动 Run 可勾选 `force`。
- **CMake 开关**：`-DFFCHAN_BUILD_TESTS=ON`（测试树）、`-DFFCHAN_STRICT_WARNINGS=ON`（`-Wall -Wextra -Wpedantic`）、`-DFFCHAN_BUNDLE_YAMLCPP=ON/OFF`（默认 ON：静态构建 yaml-cpp，保证 Linux 便携包不依赖发行版 libyaml-cpp soname；OFF 用系统包）。应用代码已拆成 `ffchan_core` 静态库（除 `main.cpp` 外的全部组件），可执行文件与所有测试链接同一份代码；测试目标由 `tests/CMakeLists.txt` 的 glob 自动发现。
- **当前基线（7d89ffa）**：第一轮 `.agents/ISSUES.md` 已全部修复，基线 10/10 测试 + lint 7/7 全绿。第二轮 `tst_round2_features` 因 `.agents/ISSUES_ROUND2.md` 中 2 个真实缺陷（反向预览、1×1 GIF）保持失败，修复后应变绿；新增 feature/回归用例请放 `tests/unit/tst_*.cpp`。
- **lint 组成**（`tools/lint/run_lint.py`，详见 `.clang-tidy`）：
  - `qmllint` + `qmlformat` 解析全部 QML；`i18n` 校验 en/zh_CN 键集合、动态前缀与 QML 引用；`qml.qrc` 资源覆盖；shell `bash -n`。
  - C++：基于 `compile_commands.json` 的 `g++ -Wall -Wextra -Wpedantic -fsyntax-only` 告警 + `clang-tidy`（bugprone/clang-analyzer/performance）。`clang-format` 漂移仅报告，`--strict-format` 才阻断。
- **注意事项**：
  - **测试绝不能从真实扬声器发声**：GUI/手动/音频相关测试必须先 `source tests/support/quiet-audio.env`（ctest 已自动注入 `PULSE_SERVER`/`PIPEWIRE_REMOTE`/`ALSA_CONFIG_PATH`，已验证 Qt 默认音频设备为 null）。
  - 全局 shell 可能预设 `QT_QPA_PLATFORM=wayland`；ctest 已为测试设置 `offscreen` + `QT_QUICK_BACKEND=software` + `QT_FORCE_STDERR_LOGGING=1`。直接运行测试二进制时请显式覆盖。
  - GUI 手动/截图测试必须使用**自建 Xvfb**（如 `Xvfb :97 -screen 0 1600x1000x24`，`DISPLAY=:97 QT_QPA_PLATFORM=xcb`）；同时清空 `DBUS_SESSION_BUS_ADDRESS`、`WAYLAND_DISPLAY`、`XDG_CURRENT_DESKTOP` 并设 `QT_QPA_PLATFORMTHEME=none`，否则 `QFileDialog` 会经 xdg-desktop-portal 弹到用户真实桌面。
  - 视频预览需要 OpenGL/RHI，`QT_QUICK_BACKEND=software` 下 `VideoOutput` 会一直黑屏，只能用于无视频的 QML 冒烟/截图。
  - CI：`.github/workflows/ci.yml`（Linux 测试 + lint，Windows 构建 + unit）。测试失败/告警的修复记录统一写到 `.agents/`（见 `.agents/ISSUES.md`、`.agents/ISSUES_ROUND2.md`；方法论见 `.agents/TEST_METHODOLOGY.md`）。

---

## 4. 核心架构设计与避坑要点

### 音视频预览管线（`ConvertPage.qml` + `FFmpegService` + `AudioPreviewEngine` + `video_fx.frag`）
- **严禁把主 `MediaPlayer.source` 替换成短临时片段来预览混音或滤镜**：主 `mediaPlayer` 始终绑定完整原文件（或小众格式的完整兼容代理 `compatProxyPath`），保证时间轴、总时长、裁剪区和任意定位始终稳定。
- **实时 GPU 画面特效**：`VideoOutput` 常驻开启有界离屏层（长边 `≤ 1920px`，避免 4K / 800% 缩放爆 FBO 显存），配合预编译着色器 `qrc:/shaders/video_fx.frag.qsb` 实时渲染亮度/对比度/饱和度/滤镜（含反色）/模糊/锐化。缩放与屏幕空间翻转放在外层 `videoStage`，旋转放在内层 `videoInner`（与 FFmpeg `crop -> transpose -> hflip/vflip` 顺序一致）。由于 `layer.enabled` 保持常开，暂停状态下拖动滑块也会即时刷新。
- **实时混音试听**：当 5 段 EQ、多级 `aecho` 混响、压缩器、限制器、响度标准化开启并播放时，静音 `mediaPlayer.audioOutput`，由 `AudioPreviewEngine` 拉起 `ffmpeg -re -ss <pos> -i <input> -vn -af <filters> -f s16le -ar 48000 -ac 2 pipe:1` 直输 `QAudioSink`，画面与完整时间轴完全不中断。
- **小众格式兼容预览**：`FFmpegService::needsCompatProxy()` 识别 Qt `MediaPlayer` 易失败的冷门容器/编码/像素格式（如 `.rmvb`、`.mxf`、`.vob`、`.ts`、`.wmv`、`.flv`、`.wv`、`.ape`、`.dts`、`.ac3`、10-bit / `yuv444` 等），先在 `<120ms` 内抽首帧展示，同时后台生成可定位代理（已是 H.264/yuv420p 时直接 `-c:v copy` 快速重封装，否则 `ultrafast` 960p 转码）。`MediaPlayer.onErrorOccurred` 与 2.2 秒无帧超时也会自动触发该回退。最终导出始终直读原始 `inputPath`。
- **原视频切换**：`showOriginalVideo` 一键临时旁路全部画面特效、旋转翻转、裁剪遮罩与实时混音，不做分屏对照。

### FFmpeg 路径解析（内置优先）
- 查找顺序：`<app-dir>/ffmpeg/`（或 `<app-dir>` / `bin/`）的内置 `ffmpeg(.exe)` → 设置里的 `ffmpeg-path` → 系统 `PATH`。
- 默认 `ffmpeg/use-bundled=true`；设置页可关闭“优先使用内置 FFmpeg”。手动选择路径会自动关闭该开关。
- Windows nightly 会打包固定版本的 BtbN FFmpeg n8.1.3 GPL shared（`ffmpeg/` 子目录，含 DLL 与许可证）；见 `packaging/FFMPEG_BUNDLE.md`。
- 内置 FFmpeg 是独立进程，不链接进 MIT 的 FFChan；分发时须遵守 GPL 并提供对应源码。

### 便携配置路径（`AppPaths`）
- 自身文件统一带 `ffchan_` 前缀：`ffchan_config.yaml`、`ffchan_history.json`；旧版 `config.yaml` / `history.json` 会在首次启动时自动改名迁移。
- 目录解析顺序（`src/core/AppPaths.cpp`）：`FFCHAN_CONFIG_DIR` 环境变量 → `.AppImage` 所在目录 → 可执行文件目录 → 当前工作目录 → `QStandardPaths::AppConfigLocation`；优先选择已存在配置文件的目录，其次选择第一个可写目录。
- AppImage 从任意工作目录启动时，配置读写都发生在 `.AppImage` 同目录；解压式便携包则发生在 `FFChan` 可执行文件同目录，因此「当前路径」始终是可预期的。

### 编解码能力过滤（`FFmpegService.cpp`）
- `refreshVersion()` 缓存 `ffmpeg -encoders` / `-decoders`；UI 的容器 codec 列表必须经过 `filterAvailableCodecs()`，不得提供本机 FFmpeg 未编译的编码器。
- AMR：缺少 `libopencore_amrnb` 时隐藏 3GP AMR 与 **整个 AMR 输出容器**，不要用 `copy` 伪造可选项。
- APV：仅当存在 `apv` 解码器时允许 `.apv`/容器内 APV 输入；仅当 `apv_vulkan` 编码器存在且实际探测成功时开放 raw `apv` 与 MP4/MKV/MOV 的 APV 输出；命令需 `-init_hw_device vulkan` + `format=nv12,hwupload`。

### 硬件加速（`FFmpegService.cpp`）
- 硬件加速 API 仅在**设置页**（`SettingsPage.qml`）选择，转码页（`ConvertPage.qml`）只保留单一开关并展示实际解析到的硬编器名称。
- 原生识别本机显卡厂商（Linux 读取 `/sys/class/drm/card*/device/vendor`，Windows 调用 DXGI `CreateDXGIFactory1` 并过滤软件渲染器，macOS 识别 Apple），并对候选硬编器做真实空编码探测（AMF/QSV/NVENC 传 `-pix_fmt nv12`，VA-API 传 `-vaapi_device` + `format=nv12,hwupload`）。不要在纯 AMD 机器上暴露 NVIDIA CUDA / NVENC。
- Windows AMF 注意：`av1_amf` 使用 `-rc qvbr -qvbr_quality_level <crf>`，而 `h264_amf` / `hevc_amf` 使用 `-rc cqp -qp_i <crf> -qp_p <crf>`。

### 图片工坊（`PicturesPage.qml` + `ImageService.cpp`）
- 通过 `QImageReader` 支持 GIF / WebP 多帧动图预览、逐帧滑块、动态多帧 / 静态单帧导出切换，以及各格式细分编码参数（GIF 调色板策略、最大颜色数、抖动算法、Bayer 强度、透明保留、循环次数；PNG 位深与压缩；WebP 无损与编码力度；JPG 色度抽样与渐进式；AVIF 速度与色深；TIFF/TGA/JP2/EXR/ICO）。
- 抠图「标记保留」必须恢复原像素透明度 `origAlpha[idx]`（绝不能把原本透明的区域涂黑）；动图自动禁用抠图；「标记保留 / 标记删除」画笔按钮只在区域抠图选项卡下显示。

### 首次启动向导（`Wizard.qml`）
- 仅在可写目录下不存在 `ffchan_config.yaml` 时由 `Loader.cpp` 加载，共 5 步：欢迎与语言 → 主题（明暗模式 + 主题色）→ FFmpeg 路径 → 硬件加速 → 完成。
- 向导结束后用 `Qt.createComponent(...).createObject(null)` 创建主窗口，**必须**把对象保存在 `mainWin` 属性里，否则会被 QML 垃圾回收导致闪退或主窗口不弹出；不要把主窗口设为向导的子对象（向导关闭时会被一并隐藏）。
- 没有检测到硬件编码器时，隐藏「硬件加速接口」下拉框，只显示「未检测到可用硬件编码器」；Linux 的 VA-API 设备输入框保留。

### 主题色与明暗识别（`Sysfetch.cpp` + `ThemeManager.cpp` + `main.cpp`）
- 色板第一个圆点是**系统色**（`sysfetch.getSystemThemeColor()`），与预设色重复时会从预设里去重，避免出现两个勾；首次启动默认主题色取系统色，默认语言为 `zh_CN`。
- `main.cpp` 在创建 `QApplication` 前，若 `QT_QPA_PLATFORMTHEME` 为空，则 KDE 设为 `kde`，其余桌面设为 `xdgdesktopportal`，否则读到的是 Qt 默认蓝 `#308cc6`。
- Linux 取色顺序：`kdeglobals` 的 `AccentColor`（注意 QSettings 中 `[General]` 段的键不带 `General/` 前缀）→ `QPalette::Accent`（排除 Qt 默认蓝）→ GNOME `gsettings accent-color` → `~/.config/gtk-{4,3}.0/gtk.css` 的 `@define-color` → `Colors:Selection/BackgroundNormal` → `Highlight`。
- Windows 取色顺序：`QPalette::Accent` → `Explorer\Accent\AccentColorMenu`（`0xAABBGGRR`）→ `DWM\ColorizationColor`（`0xAARRGGBB`，仅旧系统）→ `Highlight`。
- 明暗识别：优先 `QStyleHints::colorScheme()`；未知时依次尝试 GNOME `color-scheme`、`GTK_THEME`、各 DE 的 `gtk-theme` gsettings、`gtk-*/settings.ini`，最后才按窗口背景亮度推断。
- 已保存的 `theme/color` 不会被系统色覆盖：调试系统色时需删除 `ffchan_config.yaml` 与 `~/.config/FFChan/`。
- `Settings.cpp` 的 `loadYaml` / `saveYaml` 对键做了白名单，新增设置项必须同时在两处登记。

### 任务队列：删除、历史与重试（`TaskQueueManager` + `QueueFlyout.qml`）
- 已完成且输出文件仍存在的任务显示垃圾桶按钮，经 `globalConfirm` 二次确认后，`sysfetch.deleteFile()` 优先移入回收站（`QFile::moveToTrash`），再从列表移除。
- 历史记录默认关闭（设置页开关，`history/enabled`），单独存为 `ffchan_history.json`（与 `ffchan_config.yaml` 同目录，原子写入 `QSaveFile`，任务变化后 400 ms 防抖保存，退出时再存一次）；关闭开关会删除该文件。
- 启动时按 `initHistory()` 读回，未完成（排队、运行中、暂停）的任务一律转为 `cancelled`（「已中断」），不自动重跑；历史只保存日志末尾 8 KB。
- 失败 / 已取消的任务显示「重试」按钮（`rerunTask(id)`），按原参数重新排队，本次运行内的失败任务同样可用。
- **并发执行**：设置页「并行任务数」（`queue/concurrency`，默认 2，范围 1..8）决定同时运行的 FFmpeg 任务数；`TaskQueueManager` 用 `Job` 槽位管理多个 `QProcess`，`runningTaskId` 指向最早启动的任务，其余并发行由 `QueueFlyout` 通过 `taskProgress()/taskStats()/taskEta()` 轮询刷新（不触发 `tasksChanged()` 重建委托）。图像/文档任务仍在主线程同步执行，不可暂停或取消。

### Qt 6 / QML 已知坑点
- **QML 语法**：不要在对象绑定块后紧跟分号再写属性（如 `validator: IntValidator { ... }; onTextEdited: ...` 会直接报语法错误，应去掉 `;`）。
- **Fluent 切页动画（`AnimatedTabContainer.qml`）**：不要对 `anchors.fill: parent` 的元素直接做 `y` 属性动画（应使用 `transform: Translate { y: ... }`）；不要同时声明式绑定 `opacity: active ? 1 : 0` 并用 `enterAnim` 驱动透明度（会导致切换前闪 1 帧）。
- **任务队列防抽搐（`TaskQueueManager`）**：高频进度与日志更新必须发轻量的 `runningProgressChanged()` / `logRevisionChanged()`，避免频繁发 `tasksChanged()` 导致 QML `Repeater` 重建委托。
- **右上角悬浮队列按钮避让**：右侧参数栏顶部（`PicturesPage`、`DocumentsPage`、`HomePage` 及 `ConvertPage` 顶栏）需保留顶部/右侧安全边距，防止选项卡与悬浮「队列」按钮重叠。

---

## 5. 仓库约定与约束

- **禁止读取或修改 `.vscode/`**。
- **跨平台一致性**：所有功能、进程暂停/恢复（Unix `SIGSTOP`/`SIGCONT` 与 Windows `SuspendThread`/`ResumeThread`）、路径处理、硬编探测与着色器均须同时兼容 **Linux** 与 **Windows**（x64 & ARM64）。
- **界面文案**：中英文标签保持简洁直接，避免在界面文案里写多余的括号解释；品牌标语为「媒体小工坊！」；FFChan 图标保持无边框展示。
- **产物体积**：不要重新引入未使用的 `qt_add_qml_module` 动态库或多余的 QtQuick Controls 样式。
