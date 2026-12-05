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
├── third_party/
│   ├── miniz/                    # vendored MIT ZIP/deflate（ZipMini 后端，内存 API，静态编入 ffchan_core）
│   └── qsourcehighlite/          # vendored MIT 语法高亮（CodeShot 主要语言 token 源，词法器兜底）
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
│       ├── CodeShotPage.qml      # 代码截图工坊（字体/画布/边框/行号/配色，多语言高亮）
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
    │   └── ZipMini.h             # OOXML/ODF/EPUB 容器适配层（vendored miniz 后端 + 预算/原子写）
    └── services/
        ├── FFmpegService.cpp/.h  # 媒体探测、真机 GPU/硬编探测、转码参数拼接、小众格式兼容代理（`ffmpeg`）
        ├── AudioPreviewEngine.cpp/.h # 实时 FFmpeg `-re` PCM 管道直连 Qt6 `QAudioSink`
        ├── ImageService.cpp/.h   # 多帧动图编辑、区域抠图、自定义 ICO、各格式精细参数导出（`imageService`）
        ├── CodeShotService.cpp/.h # 零依赖 QPainter 代码截图渲染 + 轻量语法高亮（`codeShot`）
        └── DocumentService.cpp/.h # 原生 ZLIB+XML+Qt6::Pdf 文档转换 + LibreOffice/Pandoc 回退（`docService`）
```

---

## 3. 构建、冒烟测试与校验命令

### 资源占用与并发限制（本地必守）
为避免本机在编译、跑测试或静态检查时占满 CPU/内存导致桌面卡顿，所有本地命令和编码 Agent **必须严格控制并发度**：
- **默认并发上限 `JOBS=4`（或更低 `2`）**：调用 `make`、`cmake --build`、`tools/test/build_tests.sh`、`tools/lint/run_lint.py` 时，并发度不得超过 4（例如 `cmake --build build -j4`、`make lint JOBS=4`、`run_lint.py --all --jobs 4`）。**严禁**不限并发直接用 `cmake --build ... --parallel` 或 `nproc` 全核拉满编译 / `clang-tidy`。
- **禁止同时并发多个重型任务**：不要在同一时间把编译、`ctest` 测试、`make lint`（尤其是 `clang-tidy`）一起放到后台并发运行；必须**串行**执行（先构建 → 再运行测试 → 再运行 lint）。
- **日常优先局部构建与精准单测**：修改局部代码时优先只编目标靶点并跑对应测试（例如 `tools/test/build_tests.sh tst_image_service && tools/test/run_test.sh tst_image_service`），确认通过后再视改动范围决定是否跑更广的回归。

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
- **翻译编辑**：多 agent/并行开发时，新增或删除翻译键一律用 `python3 tools/i18n_add.py`（stdin JSON：`{"add":{"key":{"en":"...","zh_CN":"..."}},"remove":[...]}`）；它带文件锁并校验两份目录键集合一致，不要手改 JSON。
- **Windows 无 MSVC**：`CMakePresets.json` 提供 `windows-mingw`（GCC x64）、`windows-clang-mingw`（LLVM-MinGW x64）、`windows-clang-cl`（MSVC ABI x64/ARM64）；`QT_DIR` 指向对应 Qt kit。GNU Make 也支持 `make CC=gcc CXX=g++ ...`，MinGW 打包加 `DEPLOY_RUNTIME=1`。GCC/LLVM-MinGW 不能链接 MSVC Qt。
- **版本号**：本地默认 `v.dev`；部署/打包用 `-DFFCHAN_VERSION=vYY.MM.DD.N` 或 `make VERSION=...`；`tools/version.sh` 按 HEAD 日期和当天第 n 次提交生成，nightly 自动传入。
- **Nightly 发布**：每次有代码更新时，以 `vYY.MM.DD.N` 为 tag 创建**正式 release**（非 prerelease、latest），release 资产文件名带版本号；Windows 提供无后缀（不带 FFmpeg）与 `_with_ffmpeg` 两种 ZIP，release 推荐后者；正文包含 commit hash 与 commit message；没有新提交则跳过；手动 Run 可勾选 `force`。
- **Nightly 质检门（必须）**：`nightly.yml` 的 `quality` job 跑与 `ci.yml` 的 `test-linux` 相同的全量 `ctest` + `run_lint.py --all`（apt 依赖含 `fonts-noto-cjk`，CJK 字体回退用例才不会退化成跳过）；`publish-nightly` 额外依赖它，**只有质检通过才创建 release**。质检失败/取消时构建矩阵照常编译并上传 artifact（可手动下载），但不发版。改 `nightly.yml` 或 `ci.yml` 时两处检查项必须保持一致。
- **CMake 开关**：`-DFFCHAN_BUILD_TESTS=ON`（测试树）、`-DFFCHAN_STRICT_WARNINGS=ON`（`-Wall -Wextra -Wpedantic`）、`-DFFCHAN_BUNDLE_YAMLCPP=ON/OFF`（默认 ON：静态构建 yaml-cpp，保证 Linux 便携包不依赖发行版 libyaml-cpp soname；OFF 用系统包）。应用代码已拆成 `ffchan_core` 静态库（除 `main.cpp` 外的全部组件），可执行文件与所有测试链接同一份代码；测试目标由 `tests/CMakeLists.txt` 的 glob 自动发现。
- **当前基线（Round-5，2026-12-04）**：Round-4 的 P0/P1 修复保持（[`.agents/FIX_ROUND4.md`](.agents/FIX_ROUND4.md)）；本轮新增字幕多轨/双语烧录、CodeShot 高亮库+分页、序号命名/批量冲突、Windows FFmpeg 下载向导与 6 步向导（见 [`.agents/FEATURES_ROUND5.md`](.agents/FEATURES_ROUND5.md)）。`make test` 22/22、`make lint` 7/7。新增 feature/回归用例请放 `tests/unit/tst_*.cpp` / `tests/gui/tst_*.cpp`。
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

### 格式支持文档（`CODEC.md`）
- 根目录 [`CODEC.md`](CODEC.md) 是格式/编码器支持的**权威矩阵**：容器、编码器、像素格式、速率控制、输入识别、兼容代理、自动兜底与已知限制都在其中。新增/删除容器或编码器时必须同步更新该文件。
- 当前额外覆盖的格式族：MP2、RMVB、H.263、Speex、DTS、MPEG-1 Part 2（`mpeg1video` + `m1v` + MP2）、M3U/M3U8（HLS）。
- UI 约定：默认速率控制为**目标码率**（CRF 需显式切换）；硬件编码器紧跟软件 H.264/H.265，不沉底；容器/编码器按常用度排序。非主流/复古编码器用 `makeUncommonOption()` 标记，容器用 `isUncommonContainer()` 标记，`AppComboBox`/容器选择器显示“不推荐 / Not recommended”；MP4 的 Opus/MP3/FLAC/PCM 等少见搭配也会标记。
- HLS：`m3u8`/`m3u` 支持 `hlsTime`（1–60s）、`hlsListSize`（0–1000）、`hlsSegmentType`（MPEG-TS/fMP4）；自动 `-force_key_frames`，fMP4 init 文件名必须相对播放列表目录。
- 字幕：多轨（外挂文件 + 源内嵌轨，每条可设语言 ISO 639-2/标题/default/forced/模式）、软字幕（MP4/MOV/MKV/WebM/HLS，多语言元数据）、主/副双语烧录（每轨独立字体/字号/颜色/描边/阴影/背景框/边距/对齐，`si=N` 支持内嵌轨，trim 用 `setpts` 偏移）、播放画面 QML 实时近似预览（主/副两层，`ffmpeg.subtitleCues()` 缓存，不逐帧起进程）。**默认样式**：字号 24、白色、黑色描边 1.5、无阴影/背景框、MarginH 10 / MarginV 20、底部居中，字体留空按语言自动（中文 Noto Sans CJK SC / 日文 JP / 韩文 KR / 其他 DejaVu Sans）；**双语副轨**默认同为白色、字号约主轨 80%（≥12）并自动叠在主轨上方（仅对未手动改过的样式生效）。字幕模式为「不烧录」时添加文件按钮禁用；每轨「样式」按钮在轨道卡片下方内嵌展开样式编辑器（字体/字号/颜色/描边/阴影/背景框/边距/对齐，卡片高度随内容增长并自动滚入视野），字体一行必须明确标注「字体」。`tools/demo/subtitle_demo.sh` 可生成单语/双语/特别样式/多软轨演示素材。**sidecar「仅外挂」模式已移除**；烧录+copy 自动改用容器兼容编码器；缺 libass 时按 烧录→软字幕→无 降级并在 UI 显示原因。选项经 `subtitleTracks` 传递，旧 `subtitlePath/subtitleMode` 键兼容历史/重试。容器矩阵见 `CODEC.md` 11.2 与 `.agents/HLS_SUBTITLE_PLAN.md`。
- `libjxl_anim` 不作为转码目标：FFmpeg 没有可承载动画 JPEG XL 的 muxer（MKV/MP4/MOV/NUT 拒绝、AVI 退化成 rawvideo）；静态 JPEG XL 属于图片工坊。
- 回归用例：`tests/unit/tst_extra_formats.cpp`（RMVB/H.263/Speex/DTS/M1V/HLS）、`tst_mp2_support.cpp`、`tst_retro_extreme.cpp`、`tst_capability_filter.cpp`；UI 用例在 `tests/gui/tst_qml_smoke.cpp`。
- 本机 `/tmp` 为 tmpfs 且会被全量 codec matrix 写满时，构建/测试请设置
  `TMPDIR=/media/Coding/.ffchan-tmp`（位于仓库所在的 `/media` 数据盘），不要依赖 `/tmp` 的剩余空间。

### ZIP / OOXML 容器解析（`ZipMini.h` + `third_party/miniz`）
- `src/core/ZipMini.h` 只保留业务逻辑与 IO：读取 = `QFile` 读字节 → `mz_zip_reader_init_mem` → 预算校验 → `mz_zip_reader_extract_to_heap`（miniz 负责中央目录/本地头校验、zip64、CRC32、UTF-8 名）→ `mz_zip_end`；写入 = `mz_zip_writer_init_heap` + `mz_zip_writer_add_mem` + `mz_zip_writer_finalize_heap_archive` → `QSaveFile` 原子提交。
- 硬性预算：条目 ≤10000、归档 ≤1 GiB、单条目解压 ≤64 MiB、总解压 ≤256 MiB、deflate 压缩比 ≤1000:1（+64 KiB 余量）；任何越界一律 fail closed。
- **不要**恢复自研 inflate/deflate、直接 zlib 调用，或改用 miniz 的 `*_file` API：源文件编译时带 `MINIZ_NO_STDIO`，Windows 非 ASCII 路径必须走 `QFile` + 内存 API。
- 升级 miniz 时整组替换 `third_party/miniz`，更新其 `README.md` 的版本记录并跑 `tst_zipmini`（畸形中央目录/坏 CRC/压缩比炸弹/非 ASCII 名往返）。

### 办公文档转换（`DocumentService.cpp` + `DocumentsPage.qml`）
- 引擎顺序（auto）：Windows Office/WPS COM → Pandoc（富文本对）→ 原生解析 → LibreOffice；`enginePriority` 由设置决定，新增引擎必须同时接入 `missingEngineFor()` 与 `runXxx()` 回退链。
- **PDF 文本层探测**：PDF→TXT/MD/HTML/DOCX/DOC/RTF 前先跑 `probePdfTextLayer()`（Qt6::Pdf 前 3 页，必要时 pdftotext 复核）。无文本层（扫描件/纯图片）或加密 PDF 直接返回可操作提示（导出图片后 OCR / 先解除密码），不要交给 Word COM 空转到 60–180 秒。Office COM 对 PDF 的超时放宽到 180 秒，其他格式仍为 60 秒。
- **OFD（GB/T 33190）原生文本提取**：`extractOfdToHtmlAndText()` 经 `ZipMini` 解析 `OFD.xml → DocRoot → Document.xml → Pages/Page_N/Content.xml`，提取 `TextCode` 文本并按基线合并成行；支持 TXT/Markdown/HTML/DOCX/DOC/RTF。版式渲染（PDF/图片）需要 WPS 等专用 OFD 阅读器，遇到这类目标要给出明确提示。加密包（`encryptions.xml`/`decryptseed.dat`/`entriesmap.dat`）和不含 Unicode 的纯字形 OFD 分别报错。OFD 输入必须在 Office/WPS/LibreOffice 之前走原生分支（COM 打不开 OFD，只会超时并吐 CLIXML）。
- **外部引擎错误归一化**：PowerShell/Office COM 的 stderr 是 CLIXML，统一经 `src/core/ToolOutputCleanup.h` 的 `cleanEngineOutput()` 提取 `<S S="Error">` 文本（解码 `_xHHHH_` 转义）后再写入任务日志；不要把 `<Objs …>` XML 原样展示给用户。
- 新增输入格式时同步补 `tests/unit/tst_document_service.cpp`（OFD 用 helper `minimalOfdPackage()` 现场造包，扫描 PDF 用 `QPdfWriter` 画整页图片）并跑 `make test`。

### 硬件加速（`FFmpegService.cpp`）
- 硬件加速 API 仅在**设置页**（`SettingsPage.qml`）选择，转码页（`ConvertPage.qml`）只保留单一开关并展示实际解析到的硬编器名称。
- 原生识别本机显卡厂商（Linux 读取 `/sys/class/drm/card*/device/vendor`，Windows 调用 DXGI `CreateDXGIFactory1` 并过滤软件渲染器，macOS 识别 Apple），并对候选硬编器做真实空编码探测（AMF/QSV/NVENC 传 `-pix_fmt nv12`，VA-API 传 `-vaapi_device` + `format=nv12,hwupload`）。不要在纯 AMD 机器上暴露 NVIDIA CUDA / NVENC。
- Windows AMF 注意：`av1_amf` 使用 `-rc qvbr -qvbr_quality_level <crf>`，而 `h264_amf` / `hevc_amf` 使用 `-rc cqp -qp_i <crf> -qp_p <crf>`。

### 图片工坊（`PicturesPage.qml` + `ImageService.cpp`）

- 通过 `QImageReader` 支持 GIF / WebP 多帧动图预览、逐帧滑块、动态多帧 / 静态单帧导出切换，以及各格式细分编码参数（GIF 调色板策略、最大颜色数、抖动算法、Bayer 强度、透明保留、循环次数；PNG 位深与压缩；WebP 无损与编码力度；JPG 色度抽样与渐进式；AVIF 速度与色深；TIFF/TGA/JP2/EXR/ICO）。
- **超大图仅转换模式（>144 MP）**：`ImageService::largeSource` 为 true 时只保留 ≤640 px 预览（`decodeLargePreview()`：QImageReader 缩放解码，失败回退 FFmpeg），绝不把全分辨率位图留在进程里；QML 禁用裁剪/旋转/抠图/滤镜/调色四个标签页，`buildOptions()` 同时清零全部编辑参数，仅保留格式与输出尺寸。导出走 `TaskQueueManager::enqueueImageFfmpegTask()`（真实 FFmpeg 子进程，支持进度/暂停/取消与同目录临时文件原子替换），`ImageService::largeExportArguments()` 生成参数；缩放默认 `lanczos`，并按 UI 选择的算法映射到 swscale flags。绝对上限 400 MP（`FFCHAN_MAX_SOURCE_PIXELS` 可覆盖），可编辑上限 144 MP（`FFCHAN_MAX_EDITABLE_PIXELS` 供测试覆盖）。ICO 无 FFmpeg muxer，用 ≤640 预览经 `writeIcoFile()` 编码。
- 抠图「标记保留」必须恢复原像素透明度 `origAlpha[idx]`（绝不能把原本透明的区域涂黑）；动图自动禁用抠图；「标记保留 / 标记删除」画笔按钮只在区域抠图选项卡下显示。
- **裁剪与旋转合并为一个标签页**（`pictures.tab.cropAndRotate` = 「裁剪与旋转」，内部仍用 `inspectorTab === 1`）：上半部分是裁剪（启用裁剪、比例、调整裁剪框/查看结果切换、裁剪框角度、结果尺寸），下半部分是整图旋转/翻转 + 圆角。**裁剪框旋转**（`cropAngle`）的实现是「画面在固定裁剪框下旋转、导出时按该角度裁正」（Lightroom 拉直模式）：预览在调整裁剪框时把预览图绕裁剪框中心旋转 `-cropAngle`（QML `Rotation`），导出在 `applyCrop()` 里按同角度旋转后裁切；两者必须保持一致。调整裁剪框时预览显示旋转/裁剪之前的原图（保证选框与画面坐标对齐），切到「查看结果」或离开该标签页显示最终结果。缩略图里标签页顺序变为：格式与缩放 / 裁剪与旋转 / 区域抠图 / 滤镜 / 色彩（其余标签页索引相应前移 1，写新代码时不要再用旧的 3/4/5 索引）。
- **「关闭」= 完全不抠图**：`mattingMode === "none"` 时后端 `applyMatting()` 直接返回原图（区域框与笔刷都不参与），区域框覆盖层不显示；选项卡里除模式选择行以外的整组控件（区域框/紫红遮罩/画笔/大小/灵敏度/键色/色差/羽化）整体降透明并禁用，`AppSwitch` 的禁用态用灰色轨道 + 降透明，不能用强调色伪装成可用。切到「关闭」时还必须立刻收起画笔/吸管（`canvasTool = "none"`、清空 `strokeDrawing`/`activeStrokePoints`），不能等切标签页才消失。

### 代码截图（`CodeShotPage.qml` + `CodeShotService.cpp`）
- 纯 Qt/QPainter 渲染，不引入 WebEngine；语法高亮以 vendored QSourceHighlite 为主、自研零依赖词法器兜底（两者都只产出 token，不参与绘制）。
- 内置 22 种语言、10 套配色和 3 种边框（纯色 / 圆角卡片 / 窗口标题栏）；行号、字体、字号、内边距、Tab 宽度、窗口标题都可调。
- 画布输入框留空或填 0 表示自动；填写后作为最终画布尺寸，代码内容按比例缩放（可放大/缩小）并保持画布宽高比；锁定比例时宽高联动，解锁后可指定任意画布。单边与面积均有上限（5120 px），并提供常用宽度快捷按钮。
- 编辑器实时高亮采用「透明 TextArea + 富文本 Text 叠加层」：TextArea 负责输入、选区与光标，`CodeShotService::highlightHtml()` 生成逐 token 的 `<span>`；普通文件同步刷新，超大文本回落为纯文本。图片的「语法高亮」开关同时作用于编辑器和导出/预览。
- 「打开代码文件」读取本地 UTF-8 文本（≤512 KB，拒绝二进制），按扩展名自动切换语言并同步窗口标题；`CodeShotService::readCodeFile()` 返回 `ok/errorKey/text/language/fileName`。
- 预览通过 `image://codeshot` 图像提供器返回最长边 ≤1600 px 的位图，点击预览可打开全窗口灯箱（Esc / 点击背景 / 关闭按钮退出），导出/复制时才按目标尺寸完整渲染；`codeShot.previewWidth/previewHeight` 始终报告逻辑导出尺寸。
- **拖入文件路由**：**当前页面优先**——在代码截图页拖代码文件留在代码截图页，在文档页拖 Markdown/HTML/XML/JSON/YAML 留在文档页；其余页面按「图片 > 代码截图 > 文档 > 媒体」的全局顺序。`CodeShotService::isCodeFile()` 判定代码文件，`codeShotPage.openCodePath(path)` 是对话框与拖入共用的加载入口。
- **高亮引擎**：`third_party/qsourcehighlite`（MIT，QSyntaxHighlighter）为 C/C++/C#/CSS/CMake/Go/HTML/XML/INI/Java/JS/TS/JSON/Lua/Make/PHP/Python/QML/Rust/SQL/Shell/YAML 提供 token（离屏 `QTextDocument` + `QTextLayout` format range → role，颜色仍由 FFChan 的 10 套主题决定）；自研词法器作为缺口填充，并独立负责 Markdown/TOML/Dockerfile/PowerShell/Kotlin/Swift/Ruby/Plain Text。
- **长图/分页**：`pageMode` = off/height/lines（`pageHeight` 200–5120、`pageLines` 默认 100），按逻辑源码行切页；导出多张时用 `sysfetch.formatIndexedStem()` 生成文件名（默认 `name_1.png`，遵循「序号命名规则」），`exportImages()` 返回全部路径；预览只显示第一页 + 页数徽标。
  - **每页是独立卡片，不要切片整张大图**：`computePagePlan()` 产出 `PageSlice`（逻辑行范围），`renderCodePage()` 为每页单独调用 `paintNatural()`，再按统一的 `pageWidth` 缩放；只有第一页保留窗口标题栏（`ParsedOptions::showTitleBar=false` 用于后续页），后续页仍有外留白、圆角卡片、背景、边框、内边距、行号与行号分隔线。
  - **统一页宽/行号槽**：`PagePlan::forcedContentWidth` 与 `forcedLineNumberCount` 让每页使用完整文档的最大行宽和最大行号位数，避免各页卡片宽度、行号槽跳动；`lines` 模式在末页只剩少量行时会按页数均分，避免孤行页。
  - 分页时 `logicalCanvasSize()` 只用宽度决定缩放（完整文档高度不再把每页字体压小）；`renderImage()` 仍返回整张长图（复制用），`updatePreview()` 返回第一页。
- **中文字体回落**：`FontSet` 保存主字体 + CJK 回落字体（`pickFallbackFontFamily()`，优先 Sarasa/Noto CJK 等宽，其次系统 CJK 字体），按码点判断主字体缺字时用回落字体绘制；**测量与绘制必须共用同一个 `FontSet`**（`advanceText()` / `drawTextRuns()`），否则换行、行号与绘制位置会错位。回落字体**可选**：`fallbackFontFamily` 选项 = 空（自动挑系统 CJK 字体）/ `"none"`（关闭，主字体设 `NoFontMerging`，缺字显示方框）/ 具体字体名；CodeShot 页有开关 + 选择按钮（`FontPicker`），显示自动解析结果。`fallbackFontFor()` / `resolvedFallbackFont()` 暴露给 QML/测试查询。
- **窗口标题栏**：标题在 card 上水平居中（长标题从红绿灯后截断 + 省略号），颜色 = `foreground` 向背景混合 15%，字号约 0.78 em + DemiBold；不要再用低对比度的 `theme.comment`，也不要 `Qt::AlignCenter` 画在红绿灯右侧的不对称矩形里（会看起来偏右）。

- **横向溢出**：`wrapMode` = wrap（默认软换行）/ nowrap（按 `maxLineWidthPx` 200–5120 截断并加省略号）；缩放下限与预览/导出一致。
- 新增语言/配色只需扩展静态表；新增界面文案必须经 `tools/i18n_add.py` 写入两份翻译。回归用例：`tests/unit/tst_codeshot.cpp`、`tests/gui/tst_codeshot_ui.cpp` 与 `tst_qml_smoke.cpp` 的 CodeShot 用例。

### 首次启动向导（`Wizard.qml`）
- 仅在可写目录下不存在 `ffchan_config.yaml` 时由 `Loader.cpp` 加载，共 6 步：欢迎与语言 → 主题（明暗模式 + 主题色）→ FFmpeg 路径 → 文档转换引擎 → 硬件加速 → 完成；顶部为编号圆形步骤条（连接进度线、已完成打勾、当前步骤显示标题、`n / 6`），窄窗口自动省略标题。
- **FFmpeg 下载向导（双轨制）**：欢迎向导与设置页统一入口（`FFmpegDownloadDialog.qml`），分「包管理器」与「二进制下载」两条轨道：
  - 包管理器：Windows `winget`（`winget install --id Gyan.FFmpeg -e --accept-source-agreements --accept-package-agreements --disable-interactivity`，缺 id 时回退 BtbN.FFmpeg；`wingetAvailable()` 探测后才启用）；Linux 用发行版包管理器（`startPackageInstall()`，pkexec）。
  - 二进制：`github`（BtbN 官方构建）/ `jellyfin`（兰州大学镜像的 Jellyfin FFmpeg 8.1.3 便携包，Linux tar.xz / Windows zip，国内直连）/ `ghproxy`（gh-proxy.com 前缀）/ `ghfast`（ghfast.top 前缀）/ `gyan`（`ffmpeg-release-essentials.zip`，仅 Windows x64；arm64 回退 github）。FFmpeg 官方不发布二进制，以上都是第三方构建，镜像只是代理/镜像源。Jellyfin 的 Linux 包是扁平 `ffmpeg`/`ffprobe`（不是 BtbN 的 `*/bin/*`），Windows 包也是扁平 exe，安装脚本已分别适配。
  - 安装：Windows 优先 curl.exe + tar.exe，回退 PowerShell；装到 `<app-dir>/ffmpeg`（可写，便携）或配置目录并写 `ffmpeg-path`；装后跑 `-version` 校验、清理临时文件；取消/状态/日志语义一致。
- 文档转换引擎（LibreOffice/Pandoc/pywpsrpc）向导已从 FFmpeg 步骤拆成独立步骤；主页不再提供「安装向导」按钮，入口只在首次向导、设置页与文档页。国内镜像下 Pandoc 便携包来自兰大 `github-release/jgm/pandoc` 镜像（3.14，Linux tar.gz / Windows zip 均支持）；LibreOffice 已改为**仅包管理器安装**（deb/rpm/winget），不再提供便携二进制安装，但检测仍接受用户已有的 `libreoffice/libreoffice.AppImage` 或手动路径；「官网下载」指向清华 `libreoffice` 镜像。pywpsrpc 安装会优先选择带 `ssl` 模块的 python3（`/usr/bin/python3` 等）创建独立 venv；若解释器确实没有 ssl，则自动回退到 HTTP 清华镜像并提示，避免出现 `The 'ssl' module is unavailable` 直接失败。
- 向导结束后用 `Qt.createComponent(...).createObject(null)` 创建主窗口，**必须**把对象保存在 `mainWin` 属性里，否则会被 QML 垃圾回收导致闪退或主窗口不弹出；不要把主窗口设为向导的子对象（向导关闭时会被一并隐藏）。
- 没有检测到硬件编码器时，隐藏「硬件加速接口」下拉框，只显示「未检测到可用硬件编码器」；Linux 的 VA-API 设备输入框保留。向导进入文档转换引擎步骤时会重新 `detectEngines()`；LibreOffice/Pandoc 指示点分别按是否检测到显示绿色，旁边提供「重新检测」。

### 主题色与明暗识别（`Sysfetch.cpp` + `ThemeManager.cpp` + `main.cpp`）
- 色板第一个圆点是**系统色**（`sysfetch.getSystemThemeColor()`），与预设色重复时会从预设里去重，避免出现两个勾；首次启动默认主题色取系统色，默认语言为 `zh_CN`。
- `main.cpp` 在创建 `QApplication` 前，若 `QT_QPA_PLATFORMTHEME` 为空，则 KDE 设为 `kde`，其余桌面设为 `xdgdesktopportal`，否则读到的是 Qt 默认蓝 `#308cc6`。
- Linux 取色顺序：`kdeglobals` 的 `AccentColor`（注意 QSettings 中 `[General]` 段的键不带 `General/` 前缀）→ `QPalette::Accent`（排除 Qt 默认蓝）→ GNOME `gsettings accent-color` → `~/.config/gtk-{4,3}.0/gtk.css` 的 `@define-color` → `Colors:Selection/BackgroundNormal` → `Highlight`。
- Windows 取色顺序：`QPalette::Accent` → `Explorer\Accent\AccentColorMenu`（`0xAABBGGRR`）→ `DWM\ColorizationColor`（`0xAARRGGBB`，仅旧系统）→ `Highlight`。
- 明暗识别：优先 `QStyleHints::colorScheme()`；未知时依次尝试 GNOME `color-scheme`、`GTK_THEME`、各 DE 的 `gtk-theme` gsettings、`gtk-*/settings.ini`，最后才按窗口背景亮度推断。
- 已保存的 `theme/color` 不会被系统色覆盖：调试系统色时需删除 `ffchan_config.yaml` 与 `~/.config/FFChan/`。
- `Settings.cpp` 的 `loadYaml` / `saveYaml` 对键做了白名单，新增设置项必须同时在两处登记。
- **硬件加速接口标签**：`ffmpeg.hwAccelModes()` 只提供稳定的 id；QML 用 `qml/components/HwAccelLabels.js` 映射到 `settings.hwApi.*` 文案（Wizard、LinuxFFmpegWizardDialog、SettingsPage 共用），不要在 C++ 里写死英文展示文案。

### 任务队列：删除、历史与重试（`TaskQueueManager` + `QueueFlyout.qml`）
- 已完成且输出文件仍存在的任务显示垃圾桶按钮，经 `globalConfirm` 二次确认后，`sysfetch.deleteFile()` 优先移入回收站（`QFile::moveToTrash`），再从列表移除。
- 历史记录默认关闭（设置页开关，`history/enabled`），单独存为 `ffchan_history.json`（与 `ffchan_config.yaml` 同目录，原子写入 `QSaveFile`，任务变化后 400 ms 防抖保存，退出时再存一次）；关闭开关会删除该文件。
- 启动时按 `initHistory()` 读回，未完成（排队、运行中、暂停）的任务一律转为 `cancelled`（「已中断」），不自动重跑；历史只保存日志末尾 8 KB。
- 失败 / 已取消的任务显示「重试」按钮（`rerunTask(id)`），按原参数重新排队，本次运行内的失败任务同样可用。
- **并发执行**：设置页「并行任务数」（`queue/concurrency`，默认 2，范围 1..8）决定同时运行的媒体（FFmpeg）任务数；`TaskQueueManager` 用 `Job` 槽位管理多个 `QProcess`，`runningTaskId` 指向最早启动的任务，其余并发行由 `QueueFlyout` 通过 `taskProgress()/taskStats()/taskEta()` 轮询刷新（不触发 `tasksChanged()` 重建委托）。图像/文档任务在 1 线程 worker 池串行执行，**不占媒体并发槽位**；不能暂停（无安全挂起点），但**可以软取消**：`canCancel(id)` 为 true，取消后行立即变为「已取消」，服务调用返回时 `finishJob` 丢弃结果并清理本次产物（同步服务内部无法中断，CPU 可能继续到当前操作返回）；媒体任务的取消仍是直接 kill QProcess。QML 用 `canPause(id)`/`canCancel(id)`/`taskCategory(id)` 控制按钮。
- **输出安全**：入队时记录目标「运行前状态」并拒绝 `output == input`（规范化路径、Windows 大小写不敏感）；单文件媒体输出先写同目录 `.<name>.ffchan-tmp-<id>.<ext>`，成功后再原子 rename；HLS（`.m3u8`/`.m3u`）与批量抽帧目录/模板输出仍原地写。失败/取消只清理本次产生的临时文件，**绝不删除运行前已存在的用户文件**。目录输出用 `outputIsDirectory(id)` 标记，`sysfetch.deleteFile(目录)` 拒绝整目录进回收站。
- **日志与配置**：`tasks()` 不再包含每任务日志（避免逐 tick 全量拷贝）；日志用 `taskLog(id)` / `taskLogTail(id, maxChars)`。配置以 YAML 为唯一真源（加载前清空 QSettings），`QSaveFile` 原子写、损坏备份为 `.bad-<ts>`；历史 ≤200 行且日志有上限。
- **单实例**：锁按 `AppPaths::dataDirectory()` 哈希隔离（不同 `FFCHAN_CONFIG_DIR` 可并行）；第二个实例先通过 `QLocalServer` 请求已有实例**唤起窗口**，随后**仍然弹出**「FFChan 已在运行」提示对话框（不能静默退出，用户需要明确提醒；唤起失败时同样弹窗）。锁的 stale 时间为 30 秒，崩溃后不会永久卡住后续启动。
- **码率默认跟随源**：目标码率输入框未手改时，单文件默认取源视频流码率（无流码率时用总码率减音频码率估算），按 50 kbps 网格取整并限制 200–100000；批量模式下每个条目各用自己源文件的默认值；用户一旦编辑/应用码率则所有条目统一使用该值。回归：`tst_qml_smoke::convertPage_bitrateDefaultsFollowSource`。
- **序号命名**：单文件仍用 `output/name-regex` + `output/name-replace`；批量/多页/多图用 `output/index-regex` + `output/index-replace`（默认 `(.+)` / `\1_{n}`，支持 `{n:02d}`），统一由 `Sysfetch::formatIndexedStem(stem, index)` 生成（含 CodeShot 分页、文档多页 `pageIndexRegex/pageIndexReplace`、批量媒体）。设置页有「序号命名规则」卡片与实时预览。
- **批量冲突**：`QueueFlyout` 在冲突 ≥2 时显示「全部替换 / 全部重命名 / 全部跳过」（`resolveAllConflicts`），单行冲突按钮保留；失败原因不再截断，行内「详情」可展开完整 stderr/引擎名/退出码（`taskErrorMessage(id)`）。
- **语言切换**：选项标签必须显式依赖 `i18n.locale`（禁止在创建时捕获一次字符串），切换语言后 codec/容器/硬件/批量状态标签即时刷新。

### Qt 6 / QML 已知坑点
- **QML 语法**：不要在对象绑定块后紧跟分号再写属性（如 `validator: IntValidator { ... }; onTextEdited: ...` 会直接报语法错误，应去掉 `;`）。
- **Fluent 切页动画（`AnimatedTabContainer.qml`）**：不要对 `anchors.fill: parent` 的元素直接做 `y` 属性动画（应使用 `transform: Translate { y: ... }`）；不要同时声明式绑定 `opacity: active ? 1 : 0` 并用 `enterAnim` 驱动透明度（会导致切换前闪 1 帧）。
- **任务队列防抽搐（`TaskQueueManager`）**：高频进度与日志更新必须发轻量的 `runningProgressChanged()` / `logRevisionChanged()`，避免频繁发 `tasksChanged()` 导致 QML `Repeater` 重建委托。
- **右上角悬浮队列按钮避让**：右侧参数栏顶部（`PicturesPage`、`CodeShotPage`、`DocumentsPage`、`HomePage` 及 `ConvertPage` 顶栏）需保留顶部/右侧安全边距，防止选项卡与悬浮「队列」按钮重叠。
- **参数说明 tooltip**：普通用户不理解的参数（码率/CRF/预设/像素格式/线程/HLS/调色/压缩等）在 label 旁放 `HelpTip { text: i18n.tr("...help.*") }`（`qml/components/HelpTip.qml` → `HelpToolTip.qml` 主题化圆角卡片，问号图标 + 悬浮说明，文案必须用大白话）。所有 ToolTip 统一用 `HelpToolTip`，不要直接裸 `ToolTip`。`ConvertPage`/`PicturesPage`/`CodeShotPage`/`DocumentsPage`/`SettingsPage` 均已覆盖主要参数；新增参数时同步补 `*.help.*` 键。
- **「不推荐」原因**：编码器/容器的 `uncommon` 徽标必须带悬浮原因（`qml/components/UncommonReason.js` 的 `codecReason/containerReason` → `uncommon.*`）。后端对「技术合法但与当前容器少见搭配」的编码器（MP4 的 MPEG-1/2、MJPEG、Opus/MP3/FLAC/PCM 等）在 option 里带 `uncommonReason: "container"`，工具提示用 `uncommon.containerMismatch`（「该编码通常不搭配当前容器使用」），不要笼统说「非主流编码」。
- **MP4 网页快启（faststart）**：开关位于视频编码器设置区（仅 MP4 容器显示），旁边问号 tooltip 解释 `-movflags +faststart`（moov 前置、边下边播、不影响画质）。
- **下拉框边界**：`AppComboBox` 的 Popup 右对齐字段并夹在窗口宽度内，空间不足时自动向上展开，避免在右侧窄栏里溢出屏幕。
- **AppImage 与硬件加速**：AppImage 不能打包 `libva.so.2` / `libva-drm.so.2` / `libva-x11.so.2`——libva 需要按宿主路径加载 GPU 驱动，打包后 VA-API 初始化会报 `unknown libva error`，向导就会显示“未检测到可用硬件编码器”。`build-appimage.sh` 通过 `LINUXDEPLOY_EXCLUDED_LIBRARIES` 排除并在 `prune_appdir` 兜底清理，使用宿主 libva + 驱动。
- **图片清除元数据**：图片导出提供「清除元数据」开关（默认关，用户要保留原始 EXIF 等元数据），经 `stripMetadata` 传入 ImageService；打开后 FFmpeg 编码加 `-map_metadata -1`，jpegtran 用 `-copy none`。

---

## 5. 仓库约定与约束

- **禁止读取或修改 `.vscode/`**。
- **跨平台一致性**：所有功能、进程暂停/恢复（Unix `SIGSTOP`/`SIGCONT` 与 Windows `SuspendThread`/`ResumeThread`）、路径处理、硬编探测与着色器均须同时兼容 **Linux** 与 **Windows**（x64 & ARM64）。
- **界面文案**：中英文标签保持简洁直接，避免在界面文案里写多余的括号解释；品牌标语为「媒体小工坊！」；FFChan 图标保持无边框展示。
- **产物体积**：不要重新引入未使用的 `qt_add_qml_module` 动态库或多余的 QtQuick Controls 样式。
- **交付前必须编译**：每次向用户交付功能、修复或文档改动前，都要实际执行一次用户侧构建（至少 `cmake --build build -j$(nproc)` / `make` / `ninja -C build`），确认 `build/src/FFChan` 是最新可执行产物；不能只改源码、只跑测试或只更新文档就宣告交付。交付说明中注明构建目录、构建类型（如 `MinSizeRel` / `Debug`）和离屏冒烟结果（`QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan`），方便用户直接运行验证。
