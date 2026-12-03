# FFChan 代码审阅总报告（项目结构 + 缺陷汇总）

> **Round-4（2026-12-03）**：本清单的条目已在本轮修复（P0/P1 全部，P2/P3 约 90%），逐条状态见 [`FIX_ROUND4.md`](../FIX_ROUND4.md)；原文保留作为问题描述与证据。


> 审阅时间：2026-12-03 16:52 – 17:25（Asia/Shanghai）
> 方式：Lead 通读架构与构建体系，4 名审阅员分模块只读深读；关键结论由 Lead 二次复核（复核记录见第 6 节）。
> **重要前提：仓库在审阅期间持续被并发修改**（`FFmpegService.cpp` 17:04/17:13、`ConvertPage.qml` 17:04/17:14、`AGENTS.md` 17:07、新增字幕/HLS 代码）。所有行号是快照，修复前请用"函数名 + 代码片段"重新定位。

---

> **Round-3 只读复核（2026-12-03 19:00，最终树 `a2826674`）**
> 由 4 名测试员 + Lead 按 UI/UX、办公文档、文档多引擎、近期新功能、编解码/字幕五条线复测，并按本报告 100 条逐条核对（动态优先）。
> **已确认解决/误报 5 条**：`ui.md` P2-6（输出名换文件已修复）、`media.md` M-02/M-07（静态审阅误报，app 走 mp4 muxer）、`media.md` M-22（vc2 caps 已修）、`infra.md` P1-1（worker 已不读全局 QSettings）。
> **部分/重定级 2 条**：`media.md` M-14（奇 crop 已自动对齐，超大 crop 仍失败）、`ui.md` P2-12（图片任务实际单线程串行）。其余 93 条仍存在或本轮未动态覆盖（以各分报告逐条状态为准）。
> 本轮新增编号问题 43 条（UI3 5、DOC3 9、DOCE3 18、FEAT3 11），另有编解码/文档专项新发现（RV10 默认失败、docx 表格结尾触发 LO 挂起、native OOXML 前缀属性恒空等）。
> **后续修复请直接读 [`.agents/round3/HANDOFF.md`](../round3/HANDOFF.md)**（待修复 + 待用户决定合并版）。

---

## 0. 一句话结论

FFChan 的分层与工程质量**明显高于同规模个人项目**（`ffchan_core` 静态库、19 个 ctest 用例、7 段 lint、i18n 100% 覆盖、构建全绿），但当前工作区正处在一次**未完成、未提交的并发化 + 文档引擎 + 字幕重构**中间状态（约 8000 行未提交改动），因此它同时具备：1 个可被畸形文档触发的**堆越界写（P0）**、20 个 P1、48 个 P2。

**结构性判断：这个项目现在最需要的不是更多功能，而是把"工作线程化"和"输出文件写入"这两个横切改动收口。**

| 严重度 | 数量 | 性质 |
| --- | ---: | --- |
| P0 | 1 | 不可信文档 ZIP 解压可堆越界写 |
| P1 | 20 | 数据丢失 / 崩溃 / 常见路径必然失败 |
| P2 | 48 | 边界、性能、资源、状态机错配 |
| P3 | 31 | 健壮性与可维护性 |
| **合计** | **100** | 4 份分报告合并去重前计数 |

---

## 1. 项目全景

### 1.1 是什么

**FFChan —「媒体小工坊！」**：跨平台（Linux / Windows，x64 & ARM64）本地媒体、图片、办公文档处理桌面应用。技术栈 C++23 + Qt 6（Quick / QuickControls2 / Qml / Widgets / Multimedia / ShaderTools，可选 Pdf）+ 外部 FFmpeg/FFprobe 进程。产物是单文件可执行程序 `FFChan`。

### 1.2 规模（当前工作区，含未提交改动）

| 部分 | 行数 | 说明 |
| --- | ---: | --- |
| `src/`（C++） | ~15.4k | 15 个翻译单元，全部编入 `ffchan_core` 静态库 |
| `qml/`（QML） | ~15.2k | 26 个文件：3 个顶层窗口 + 6 个页面 + 17 个组件 |
| `tests/` | ~17.7k | 16 个单元 + 1 个 GUI + 1 个 e2e（ctest 共 19 个条目） |
| `tools/` `packaging/` | ~2.2k | lint runner、构建/打包脚本 |
| 翻译键 | 542 键 × 2 语言 | QML 实际引用 476 键，50 键未被任何 QML 引用 |

四个最大的文件集中了大部分复杂度：`DocumentService.cpp` 4162 行、`ConvertPage.qml` 4300+ 行、`FFmpegService.cpp` 3250 行、`PicturesPage.qml` 2253 行。

### 1.3 目录与职责

```text
CMakeLists.txt / Makefile / Makefile.win   构建入口（GNU Make 封装 CMake，Linux + MSYS2）
src/
  main.cpp                    单实例锁、字体、平台主题钩子，再交给 Loader
  app/Loader.{cpp,h}          QML 引擎装配：创建全部服务并注入上下文属性
  app/Settings.{cpp,h}        YAML ⇄ QSettings 双存储（白名单式读写）
  app/SettingsBridge.*        QML 侧 settings.get/set 桥
  core/AppPaths.cpp           便携配置目录解析 + 旧文件名迁移
  core/Sysfetch.cpp           文件对话框、系统主题色/明暗、路径/URL 工具、删除到回收站
  core/TaskQueueManager.*     任务队列：并发槽位、进度/ETA、暂停/取消、历史 JSON、覆盖冲突
  core/ThemeManager.*         明暗模式与强调色派生
  core/Translator.cpp         JSON 翻译加载（回退返回 key 本身）
  core/ZipMini.h              自研 ZIP 读/写（OOXML 基础）
  services/FFmpegService.*    探测、能力过滤、参数拼装、预览/兼容代理、硬编探测
  services/AudioPreviewEngine.*  ffmpeg -re → PCM → QAudioSink 实时混音试听
  services/ImageService.*     多帧动图、抠图、各格式导出参数
  services/DocumentService.*  原生 OOXML/ODF/EPUB 解析 + LibreOffice/Pandoc/WPS/Wine/COM 回退
  services/CodeShotService.*  零依赖 QPainter 代码截图 + 轻量词法高亮
  services/LinuxFFmpegSetup.* Linux 下 FFmpeg/引擎的一键安装向导后端
qml/
  MainWindow.qml              侧边栏导航 + 页面容器 + 拖拽浮层 + 右上角队列按钮
  pages/ConvertPage.qml       媒体工作台（预览/裁剪/滤镜/字幕/抽帧/GIF/批量）
  pages/PicturesPage.qml      图片工坊（缩放平移、对照、裁剪、抠图、动图、ICO）
  pages/DocumentsPage.qml     文档互转、逐页预览、引擎向导
  pages/CodeShotPage.qml      代码截图工坊
  pages/SettingsPage.qml      设置
  components/                 自绘 Fluent 控件 + 队列浮层 + 两个引擎向导
tests/                        unit（Qt Test + ffchan_core）、gui（真 QML 引擎）、e2e（真 ffmpeg）
tools/lint/run_lint.py        qmllint / i18n / qrc / shell / 编译告警 / clang-tidy / format
```

### 1.4 运行时装配（`Loader::initializeAndRunEngine()`）

所有能力以**上下文属性**暴露给 QML，QML 不 new 任何 C++ 对象：

| 上下文名 | C++ 类型 | 职责 |
| --- | --- | --- |
| `i18n` | Translator | `tr(key)`，JSON 文案 |
| `settings` | SettingsBridge | `get/set(key)`，写时 `saveYaml` 落盘 |
| `theme` | ThemeManager | 明暗 + 强调色派生色板 |
| `sysfetch` | Sysfetch | 对话框、系统信息、路径工具、回收站删除 |
| `ffmpeg` | FFmpegService | 探测器 + 参数生成器（不直接跑导出） |
| `imageService` / `docService` / `codeShot` | 对应 Service | 各自的处理与预览 |
| `linuxFFmpegSetup` | LinuxFFmpegSetup | Linux 安装向导 |
| `taskQueue` | TaskQueueManager | 唯一的执行者：QProcess 槽位 + 工作线程池 |

三条主数据流：

1. **媒体**：`ConvertPage` 收集参数 → `ffmpeg.buildTranscodeArgs()` 产出 `QStringList` → `taskQueue.enqueueFFmpegTask()` → `QProcess` 执行 → stderr 正则解析进度 → `runningProgressChanged` → `QueueFlyout` 轮询。预览走 `MediaPlayer + VideoOutput + video_fx.frag`，混音试听走 `AudioPreviewEngine` 独立 ffmpeg 管道。
2. **图片**：`PicturesPage` → `imageService`（QImageReader 多帧/抠图/参数）→ `captureExportSnapshot()` 把状态快照后投进 `QThreadPool`（单线程）执行。
3. **文档**：`DocumentsPage` → `docService.previewDocument()/convertDocument()`；引擎级联 = 原生解析（`ZipMini` + `QXmlStreamReader`）→ LibreOffice → Pandoc → WPS/Wine/COM。

### 1.5 构建、测试与质量基线（Lead 实测，16:55 快照）

| 检查 | 命令 | 结果 |
| --- | --- | --- |
| 构建 | `cmake --build build -j16` | ✅ 成功，`build/src/FFChan` 2.4 MB（MinSizeRel + LTO） |
| 离屏冒烟 | `QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan` | ✅ `EXIT=124`，无 QML/ShaderEffect 告警 |
| i18n | AGENTS.md 内置脚本 | ✅ zh=en=526 键，0 键缺失；⚠️ 按字面量统计有 50 键未被 QML 引用（lint 含动态前缀统计为 476/526 引用） |
| lint | `python3 tools/lint/run_lint.py --all --no-strict` | ✅ 7/7 段通过、0 findings；⚠️ 15 个文件 clang-format 漂移（无 `.clang-format`，该项恒不通过） |
| ctest（子集 7 个） | `ctest -R "app_paths\|core_utils\|codeshot\|task_queue\|capability_filter\|round2"` | ⚠️ 6/7 通过，`tst_round2_features` 失败（见 6.2，属测试脆弱而非功能回归） |

测试体系本身是亮点：`ffchan_core` 保证测试跑的是同一份代码；fixtures 由 lavfi 确定性生成；`quiet-audio.env` 强制音频设备为 null；GUI 测试真起 QML 引擎。**但 CI 的 Windows 任务只跑 `tst_core_utils`**，而 P1 里有多条 Windows 专属缺陷，覆盖不匹配。

---

## 2. 三条横切线：本次改动最需要收口的地方

### 2.1 并发化只做了一半（引入 3 个 P1）

上一次提交 `04c7da3` 引入"并行任务"，工作区又进一步把 image/doc 任务从主线程搬到 `QThreadPool`，但配套假设没改：

- `m_workerPool.setMaxThreadCount(1)` 与 UI 的"并行任务数 1..8"语义冲突：image/doc 占满槽位却串行执行，媒体任务可能饿死，行状态显示 `running` 但实际在排队。
- 工作线程里调用 `resolvedFFmpegPath()` → `getSetting()` → 全局 `QSettings` 单实例，与 UI 线程 `setSetting()` 构成数据竞争（QSettings 只保证 reentrant）。
- 预览线程与 UI 线程同时读写 `DocumentService` 的 `m_libreOfficePath` 等 `QString` 成员（`detectEngines()` 的 `std::move` 赋值 vs worker 读取）。
- `requestRichPreview` 把 `this` 裸指针投进 `QThreadPool::globalInstance()`，析构时不等待 → **退出时 use-after-free**。
- 代码注释与 `AGENTS.md` 都还写着"图像/文档任务仍在主线程同步执行"，这会让后来者继续踩同样的坑。

**收口建议**：先定"服务是否线程安全"的规则（推荐：服务只允许在 GUI 线程调用，worker 只跑纯函数 + 入参快照），把 `Job` 生命周期换成 `unique_ptr` + 显式状态机，再补 TSAN 用例。

### 2.2 输出文件写入不原子（数据丢失面）

全链路（ffmpeg 任务、文档、图片、ZIP 写回）都是**直接写目标路径**：

- `finishJob()` 在失败/取消时无条件 `QFile::remove(outPath)`，而 ffmpeg 带 `-y`、可能根本没打开过输出（参数非法、输入消失、硬编不可用）→ **删除用户运行前已存在的文件**。
- 入队不校验 `outputPath == inputPath`，`-y` 会截断源文件。
- `writeAllText` 先截断再写；`QFile::remove` 后再 `QFile::copy`；`ZipMini::writeAllEntries` 直接截断写。

**收口建议**：统一"写同目录临时文件 → 校验 → 原子 rename"；入队时拒绝 output==input（规范化路径比较）；`finishJob` 只在确认本次真的产出过该文件时才清理。

### 2.3 不可信输入解析（这是唯一 P0 的来源）

文档页的"选中即预览"会把**任意文件**直接喂给自研解析器，而解析发生在 GUI 线程：

- `ZipMini::inflate` 用 ZIP 中央目录声明的 `uncompressed size` 直接分配缓冲区：`> INT_MAX` 时 `static_cast<int>` 变负 → `QByteArray` 为空，但 `zs.avail_out` 仍是数十亿 → **堆越界写**；同时对 `compSize` 的边界检查同样可被负溢出绕过（越界读）。
- 无单条目/总量/压缩比上限（zip bomb），`readAll()` 整包入内存。
- xlsx 列号 `colLettersToZeroBased` 用 `int` 累乘且无饱和，构造 `r="ZZZZZ1"` 就能让 GUI 线程进入数亿次循环。

**收口建议**：给 ZIP 解析定硬预算（单条目 ≤64 MB、总量 ≤256 MB、条目数、压缩比），所有 `QXmlStreamReader` 循环检查 `hasError()`，单元格/行列号 `qBound` 到 OOXML 规范上限（16383 列 / 1048576 行），并为解析器补畸形输入用例。

---

## 3. 优先修复清单（Top 12，已跨模块去重排序）

| # | 严重度 | 问题 | 位置 | 为什么先修 |
| --- | --- | --- | --- | --- |
| 1 | **P0** | ZIP inflate 目标缓冲区无边界校验 → 堆越界写 | `src/core/ZipMini.h:78-90` | 一个畸形 docx 就能崩/破坏内存，且在 GUI 线程 |
| 2 | P1 | 富预览线程池任务持裸 `this`，析构不等待 → 退出闪退 | `DocumentService.cpp:2728-2813`、`:1661-1676` | 用户视角的"偶发闪退"，难查 |
| 3 | P1 | 失败/取消无条件删除输出文件 | `TaskQueueManager.cpp:709-728` | 静默丢用户文件 |
| 4 | P1 | 不拒绝 `output == input`，`-y` 截断源文件 | `TaskQueueManager.cpp:375-401`、`FFmpegService.cpp:2081` | 源文件被毁，不可恢复 |
| 5 | P1 | Windows 非 ASCII 路径下 YAML 永远读不出来 | `Settings.cpp:29` + yaml-cpp `std::ifstream` | 中文用户名 Windows 上"设置永不保存"，且无提示 |
| 6 | P1 | 工作线程使用全局 `QSettings` / 服务可变成员 | `TaskQueueManager.cpp:577/607`、`Settings.cpp:280` | 数据竞争，且是后续 worker 改动的地基 |
| 7 | P1 | 输出写非原子（截断/先删后拷） | `DocumentService.cpp:2955/3318/3725`、`ZipMini.h:97` | 失败场景毁既有文件 |
| 8 | P1 | 字幕烧录路径转义不完整（Windows `:`、`'`） | `FFmpegService.cpp:50-78` | 新功能，Windows 用户直接不可用；Lead 已用 ffmpeg n9.1 复现 |
| 9 | P1 | MXF 未强制 48 kHz、M4V 静默丢音轨 | `FFmpegService.cpp:2495`、`1373-1380` | 默认参数下必然产出坏文件/失败 |
| 10 | P1 | 代理/反向预览进程启动失败无 `errorOccurred` → busy 永久卡住 | `FFmpegService.cpp:2822/2868/2947` | ffmpeg 路径失效后 UI 死转圈 |
| 11 | P1 | 批量抽帧任务输出是**目录**，垃圾桶确认后整目录进回收站 | `TaskQueueManager.cpp` + `Sysfetch.cpp:532` + `QueueFlyout.qml:320` | 会连带删掉目录里别人的文件 |
| 12 | P1 | 动图/长 PDF 无内存预算（240 帧全分辨率 / 全页位图 ≤1200 DPI） | `ImageService.cpp:239-255`、`DocumentService.cpp:2832-2875` | 常见大文件即 OOM |

紧随其后的 P2 高价值项：`setMaxConcurrency` 未 `Q_INVOKABLE`（每次改并行数刷 QML TypeError）、重复 `Space` 快捷键（空格播放失效）、image/doc 任务的暂停/取消是死按钮、`probeMedia/refreshVersion` 阻塞 GUI、启动期同步扫 wine prefix、CUDA/编码器能力缓存早退不清空、`cleanupTempFiles` 删正在使用的代理文件。

---

## 4. 分模块结论摘要

### 4.1 媒体核心（`FFmpegService` + `AudioPreviewEngine`）— 28 条：P1×4 / P2×14 / P3×10

| 优点 | 问题 |
| --- | --- |
| 能力探测是"真探测"（硬编真实空编码、GPU 厂商识别、能力表驱动 UI）；参数拼装集中在一个函数；`needsCompatProxy` 的兜底思路正确 | 容器×编码器矩阵仍有手工遗漏（MXF 采样率、M4V 音频、VC-2、DNxHR 位深）；字幕转义与 trim 时间轴未处理；探针在 GUI 线程同步跑；`formatCommand` 生成的"复制命令"不是 shell 安全等价物 |

### 4.2 任务队列与基础设施（`TaskQueueManager` / `Settings` / `Loader` / `AppPaths` / `Sysfetch`）— 24 条：P1×7 / P2×9 / P3×8

| 优点 | 问题 |
| --- | --- |
| 队列职责边界清楚（QML 只描述任务，执行全在 C++）；历史原子写、400 ms 防抖、启动归一化；进度信号与 `tasksChanged` 解耦做得好 | 并发槽位与线程池语义错配；失败清理删用户文件；QSettings+YAML 双存储导致旧值泄漏、删除配置文件不能重置；`AppPaths` 会把任意 `config.yaml` 当旧版配置改名 |

### 4.3 文档与图片（`DocumentService` / `ZipMini` / `ImageService`）— 30 条：P0×1 / P1×8 / P2×13 / P3×8

| 优点 | 问题 |
| --- | --- |
| 不依赖 Office 的原生 OOXML/ODF/EPUB 解析 + 多级引擎回退，覆盖面罕见；导出参数粒度细 | 解析器对不可信输入几乎没有预算与错误分支（CRC 完全不校验、`hasError()` 不检查）；LibreOffice 未隔离 user profile；输出非原子；多页 PDF/动图内存无上限；EPUB→HTML 透传可执行内容 |

### 4.4 QML 界面层 — 18 条：P1×1 / P2×12 / P3×5

| 优点 | 问题 |
| --- | --- |
| 控件自绘统一、主题色派生完整、i18n 覆盖 100%、QML→C++ 成员访问 2772 处无拼写错误 | 状态机与 C++ 契约失配（死按钮、不可调用方法）；多个页面用"可编辑 Text 绑定输出名"导致换文件后名字不更新；文档页同步解析冻结 UI；代码截图每键全篇重新高亮；快捷键冲突；无障碍（焦点/读屏）基本缺失 |

---

## 5. 工程与流程问题（不属于产品缺陷，但影响可维护性）

1. **8000+ 行未提交改动 + 审阅期间仍在并发修改**：`git status` 有 35 个修改 + 20 个未跟踪文件；`FFmpegService.cpp`/`ConvertPage.qml`/`AGENTS.md` 在我审阅的 30 分钟内又变了 3 次。建议尽快切分支、分批提交（按"队列并发 / 文档引擎 / 字幕 / 代码截图"四个主题），否则 review、回滚、bisect 都失效。
2. **文档与实现脱节**：`AGENTS.md` 仍写"图像/文档任务在主线程同步执行"（实际已是 worker）、"基线 10/10 测试"（实际 19 个）、"tst_round2_features 因 2 个真实缺陷失败"（实际 1 个失败且是测试本身脆弱）；`TaskQueueManager.cpp:464/502` 注释同样过期。
3. **测试对源码做字符串匹配**：`tst_round2_features::markdownPreviewConfiguration` 断言 QML 里存在字面量 `textFormat: TextEdit.MarkdownText`，而本次重写把它改成三元表达式 → 测试红，但功能其实正确。建议改为行为断言（真正实例化 QML 检查 `textFormat`）。
4. **无 `.clang-format`**：`format` 检查用默认风格，必然报 15 个文件漂移，"漂移数"这个指标实际上没有信息量。
5. **`make package`（Linux）不是自包含的**：只拷二进制 + 图标 + desktop，依赖系统 Qt/FFmpeg；真正自包含走 `packaging/linux/build-appimage.sh`。两条打包路径并存容易误用。
6. **仓库卫生**：`xvfb.pid`、`aqtinstall.log`、`dist/` 等本地产物留在根目录（部分已 gitignore，`xvfb.pid` 未忽略）。
7. **依赖默认值不安全**：`installBinaryEngine` 从 GitHub/镜像**下载可执行文件并 `chmod +x` 后运行，无校验和/签名**；且 LibreOffice"中国镜像"分支里算出的清华 `url` 根本没被使用（两分支都下载 libreitalia 的 AppImage），属死逻辑。

---

## 6. 复核记录：我验证过什么、推翻了什么

### 6.1 已由 Lead 直接验证成立的结论

| 结论 | 复核方式 |
| --- | --- |
| `ZipMini` 堆越界写（P0） | 读 `ZipMini.h:54-93`：`QByteArray(static_cast<int>(uncompSize))` 与 `zs.avail_out = uncompSize` 量纲不一致；`compSize` 的边界检查可被 `static_cast<int>` 负溢出绕过 |
| `finishJob` 无条件删输出 | 读 `TaskQueueManager.cpp:709-728`：无"运行前是否已存在"判断 |
| 无 `output==input` 防护 | `grep` 全 `ConvertPage.qml` 无该比较；`enqueueFFmpegTask` 只查磁盘冲突 |
| 字幕路径转义缺陷 | 本机 ffmpeg n9.1 实测：`subtitles=filename='C:/x.srt'` → `Error parsing filterchain`；`'C\\:/x.srt'` 才能进入打开阶段 |
| 代理/预览进程缺 `errorOccurred` | `grep errorOccurred` 仅命中主任务进程、AudioPreviewEngine、LinuxFFmpegSetup，代理/预览/poster 均未连 |
| YAML 窄字符路径（Windows 中文） | 读 `yaml-cpp/src/parse.cpp`：`LoadFile` 用 `std::ifstream(std::string)` |
| 重复 `Space` 快捷键 | 读 `ConvertPage.qml:375-379` 与 `609-614`：两个 `Shortcut` 在焦点非输入框时同时 `enabled` |
| `setMaxConcurrency` 非 `Q_INVOKABLE` | 读 `TaskQueueManager.h`（无 `Q_INVOKABLE`）+ `SettingsPage.qml:645` 以方法方式调用 |
| 批量抽帧输出为目录 | `ConvertPage.qml:1596` 用 `batchOutputDir` 作 target；`hasFileConflict` 只对 `isFile()` 生效，因此不会被冲突拦截 |

### 6.2 已推翻的误报（重要）

- **「MultiEffect 的 `visible:false` source 导致队列按钮/浮层背景不可见」— 误报。** 子审阅员据 offscreen 最小复现得出此结论；我用仓库自带实机截图 `.agents/screenshots/gui-13-queue-flyout-closed.png` 证明按钮**清晰可见且带阴影**，且 `git diff qml/MainWindow.qml` 显示该写法在 HEAD 就存在。根因是 offscreen/software 后端下 `MultiEffect` 不出图，最小复现的对照组同样无输出，属于复现方法无效。已让该审阅员把此条移入"已排除"，不计入统计（该报告 P1 由 3 降为 1）。
- **「Markdown 预览渲染回归」— 不是功能回归。** 失败的是测试对源码字面量的匹配（见 5.3），`DocumentsPage.qml:1021-1023` 的三元表达式功能等价。

### 6.3 本次未覆盖

- 未跑完整 `ctest`（19 项，全量含 622 组编解码矩阵，约 30+ 分钟，且工作区仍在变）；未跑 ASAN/TSAN。
- Windows / Wine / WPS / COM 分支仅静态分析（本机 Linux）。
- `LinuxFFmpegWizardDialog.qml`、`DocEngineWizardDialog.qml` 只做了抽查。
- 视频渲染管线（`video_fx.frag` 实际画面）未做像素级比对，仅审阅接口与参数一致性。

---

## 7. 建议的修复路线图

**第一阶段（1–2 天，止血，不碰架构）**
ZIP 边界与预算（P0）→ 输出临时文件 + 原子 rename + 入队拒绝 output==input → `finishJob` 加"运行前快照" → 三个代理进程补 `errorOccurred` → `setMaxConcurrency` 标 `Q_INVOKABLE` → 删重复 `Space` shortcut。

**第二阶段（3–5 天，收口并发化）**
定线程模型（服务只在 GUI 线程；worker 只跑快照 + 纯函数）→ `Job` 改 `unique_ptr` + 状态机 → 修复 image/doc 槽位语义与暂停/取消按钮 → `DocumentService` 富预览改 `QPointer`/`QFuture` 等待 → MXF/M4V/字幕转义与 trim 时间偏移 → 补畸形输入、并发、output==input 单测。

**第三阶段（1 周，健壮性与体验）**
内存预算（动图/PDF/大文本流式）→ LibreOffice profile 隔离 → 引擎安装脚本加校验和 → GUI 线程阻塞项下沉（probeMedia/refreshVersion/文档预览）→ 配置键表驱动 + round-trip 测试 → 无障碍与键盘操作 → 更新 `AGENTS.md` 与 `CODEC.md` 使文档与实现一致。

---

## 8. 分报告索引

| 报告 | 范围 | 条目 |
| --- | --- | --- |
| [media.md](media.md) | `FFmpegService`、`AudioPreviewEngine`、着色器接口 | 28 |
| [infra.md](infra.md) | `TaskQueueManager`、`Settings`、`Loader`、`AppPaths`、`Sysfetch`、`ThemeManager` | 24 |
| [docs.md](docs.md) | `DocumentService`、`ZipMini`、`ImageService` | 30 |
| [ui.md](ui.md) | 全部 QML（含 i18n 与属性一致性核对） | 18 |
| 本文件 | 结构总览 + 跨模块去重 + 复核记录 | — |

每份分报告都包含：严重度 / `文件:行号` / 触发条件 / 根因 / 修复建议，末尾附该模块的结构摘要；`media.md`、`infra.md`、`docs.md` 还记录了实测命令与验证方法。

---

## 9. 局限声明

本报告是**静态审阅 + 少量只读实测**的产物，不是完整测试报告。审阅期间仓库被并发修改，行号会漂移；建议把本报告当作"排查地图"，修复时以函数名和代码片段为准，并在动手前先执行一次 `git status` / `git diff --stat` 确认基线。
