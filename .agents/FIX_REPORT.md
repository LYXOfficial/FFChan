# FFChan 修复与验证报告

> 生成时间：**2026-12-02 13:38 +0800**
> 基线问题清单：`.agents/ISSUES.md`（2026-12-02 02:50 +0800 快照）

---

## 1. 修复总览

`.agents/ISSUES.md` 中登记的 P1–P3 问题及全部 C++ 编译告警 / `clang-tidy` 告警均已修复，并额外完成了 Markdown 预览字体修复与「GIF 转视频」功能实现。

| 类别 | 状态 | 说明 |
|---|---|---|
| **P1（HW-01 / CORE-01）** | 已修复 | 反向 + 裁剪输出区间错误已彻底修复；`tst_hw_params` 移除 `QEXPECT_FAIL` 后全绿 |
| **P2（MUX-01..03、HW-02/04/05、IMG-01/02、DOC-01..03、QML-01）** | 已修复 | 全部 12 项均已修复并通过自动化回归 |
| **P3（HW-06/07/09、IMG-03..05、SVC-01/03..08、QML-02、GUI-01）** | 已修复 | 全部已修复并通过测试验证 |
| **Lint（C++ 告警 + clang-tidy）** | 已清零 | 3 个 `-Wunused-parameter` + 16 个 `clang-tidy` 告警全部清零 |
| **新增功能：GIF 转视频** | 已实现 | 支持 `loopCount`（`-stream_loop`）、自动 `yuv420p` 与偶数对齐，打通首页/图片页/媒体页入口 |

---

## 2. 按模块修复明细

### 2.1 `src/services/FFmpegService.cpp`
- **HW-01 / CORE-01（P1 反向+裁剪）**：在 `buildVideoFilters()` 与 `buildAudioFilters()` 中，当开启 `reverseVideo` / `reverseAudio` 且存在有效裁剪时长（`endTime > startTime && endTime > 0`）时，在 `reverse` / `areverse` 之前插入 `trim=duration=...` + `setpts=PTS-STARTPTS` / `atrim=duration=...` + `asetpts=PTS-STARTPTS`，确保反向的是裁剪区间而非文件尾部。
- **MUX-01 / MUX-02 / SVC-01 / SVC-04（容器与编码器列表 / `canStreamCopy`）**：
  - 拆分并修正 `mp4`、`mov`、`m4v`、`f4v`、`3gp`、`mxf`、`avi`、`ts`、`m4a`、`aac`、`caf` 的音视频编码器列表，移除 muxer 不支持的组合（如 `mp4`/`m4v` 中的 `prores_ks`、`mov` 中的 `av1`/`vp9`/`opus`/`flac`、`m4v` 中的 `hevc`/`av1`/`vp9`/`opus`/`mp3`/`flac`/`pcm`、`3gp` 的 `h263p`、`caf` 的 `aac`/`libopus`、`avi` 的 `libopus`/`flac`、`f4v` 的 `flv1`、`mxf` 的 `dnxhd`、`aac` ADTS 的 `alac`）。
  - 修正 `canStreamCopy()`：`mp4`/`m4v` 不再误报 `prores` 可 copy；补齐 `avi+mp3`、`mp4+flac`、`mov+pcm_*` 等音频流直拷支持。
  - 为 `libopencore_amrnb` 自动设置 `-b:a 12.2k -ar 8000 -ac 1`，使 `3gp`/`amr` 的 AMR-NB 编码开箱可用。
  - 32 容器全量矩阵扫描（`tst_codec_matrix`）：静态失败数由 73 降至 **0**（`ok=342 failed=0`）。
- **MUX-03（滤镜预设像素格式）**：`pixFmt=auto` 且非 VA-API/ProRes 时，使用 `sepia` / `cool` / `warm` 滤镜显式附加 `-pix_fmt yuv420p`，避免协商成 `yuv444p`。
- **HW-04（VA-API 最小尺寸 128）**：当解析到 `*_vaapi` 硬编器且显式目标尺寸或裁剪尺寸 `< 128` 时自动回退软编；若回退后尺寸为奇数，自动追加 `scale=trunc(iw/2)*2:trunc(ih/2)*2`。
- **HW-02 / HW-09（硬件参数映射）**：补齐 `*_qsv` 的 `-preset` 映射、`*_vaapi` 的 `-compression_level` 映射以及 `h264_amf` CQP 模式的 `-qp_b`。
- **HW-05 / HW-06（音频采样率）**：AAC 采样率超过 `96000 Hz` 时自动钳位（`176400 -> 88200`，其余 `-> 96000`）；开启 `loudnorm` 且未指定采样率时默认 `-ar 48000`，避免升频至 `96 kHz` / `192 kHz`。
- **HW-07 / SVC-03 / SVC-06**：负 `startTime` 钳位为 `0.0`；禁止「无视频 + 无音频」生成无效命令；仅对支持 `-crf` 的编码器（`libx264`/`libx265`/`libsvtav1`/`libvpx*`/`libaom-av1`）输出 `-crf`。
- **SVC-05（重复结束信号）**：在 `onProcessFinished()` 增加 `if (!m_running) return;`，在 `onProcessError()` 中忽略取消后的 `QProcess::Crashed`，保证 SIGKILL/崩溃只发射一次 `taskFinished`。
- **GIF 转视频**：支持 `loopCount`（`> 1` 时在 `-i` 前输出 `-stream_loop <N-1>`）；对 `.gif` 输入自动附加 `-pix_fmt yuv420p` 与 `scale=trunc(iw/2)*2:trunc(ih/2)*2`（无显式缩放时），保证任意奇数尺寸调色板 GIF 均可直接编码为高兼容 MP4/WebM/MKV。

### 2.2 `src/core/TaskQueueManager.cpp`
- **SVC-07**：任务取消或失败时清理已写入的半成品输出文件（校验为独立文件且非输入路径）。
- **SVC-08**：`onProcessFinished()` 入口增加 `if (m_runningTaskId == 0) return;`，避免硬崩溃时重复触发 `taskCompleted`。

### 2.3 `src/services/ImageService.cpp`
- **IMG-01**：重载失败路径重置 `m_animPlaying = false` 并补发 `animPlayingChanged()` / `sourceChanged()` / `currentFrameChanged()`；`setAnimPlaying()` 在单帧/空帧时同步收敛状态。
- **IMG-02**：移除 `QPngHandler` 不支持且压制 `setQuality()` 的 `writer.setCompression(pngComp)`，仅保留 `setQuality()`（0..9 映射到 quality 100..0），PNG 压缩等级生效。
- **IMG-03**：`jpgProgressive=true` 且采样为 `444`/`422` 时，先经 FFmpeg 按目标色度采样输出 JPEG，再调用 `jpegtran -progressive -copy all` 无损转为渐进式 SOF2（若系统无 `jpegtran` 则回退 Qt 渐进式写入）。
- **IMG-04**：`loadImage()` 遇空路径或不存在文件时设置 `m_lastSuccess = false`、`m_lastMessage = "图片文件不存在"` 并发射 `statusChanged()`。
- **IMG-05**：将 `QImageReader::allocationLimit()` 提升至 `1024 MiB`，`12000×12000` 有效 PNG 可原生快速解码。

### 2.4 `src/services/DocumentService.cpp` & `qml/pages/DocumentsPage.qml`
- **DOC-01**：在 `compatibleTargets()` 补齐 5 个原生目标：`xlsx -> md/txt/yaml`、`csv -> docx`、`pdf -> md`。
- **DOC-02**：PDF 文本提取优先调用 `pdftotext -enc UTF-8`；无 `pdftotext` 时在 Qt6::Pdf 路径自动检测并合并 PDFium 逐字符换行。
- **DOC-03**：`DocumentsPage.qml` 拆分为独立的 Markdown 渲染预览（`TextEdit.MarkdownText`，继承应用默认无衬线字体链）与纯文本等宽预览（`TextEdit.PlainText` + `monospace`），同时修复了切到 `.md` 时字体未从等宽重置的问题。

### 2.5 `qml/pages/ConvertPage.qml`、`qml/components/QueueFlyout.qml`、`qml/pages/HomePage.qml`、`qml/pages/PicturesPage.qml`、`qml/MainWindow.qml`
- **QML-01**：`Shortcut` 中 `Window.activeFocusItem` 改为 `convertPage.Window.activeFocusItem`，消除非 `Item` 附加属性警告。
- **QML-02**：`onPositionChanged` 显式声明参数 `(position) =>`。
- **GUI-01**：`QueueFlyout` `closePolicy` 改为 `Popup.CloseOnEscape | Popup.CloseOnPressOutside`，点击面板外部即可关闭。
- **GIF 转视频入口**：
  - 首页新增「GIF 转视频」（`preset.gifToVideo`）快捷入口；
  - 图片页动图卡片新增「转为视频」（`pictures.convertToVideo`）一键跳转按钮；
  - 媒体页新增 `gif_to_video` 预设与 GIF 专属「GIF 循环次数」（1×/2×/3×/5×/10×）选择控件，中英文翻译保持 100% 同步（287 键）。

### 2.6 Lint & 静态检查清零
- `src/core/Sysfetch.cpp`：消除 3 个 `-Wunused-parameter` 与 1 个 `performance-for-range-copy`。
- `src/core/ZipMini.h`：消除 4 个 `bugprone-signed-bitwise`。
- `src/core/TaskQueueManager.cpp`：消除 2 个 `performance-implicit-conversion-in-loop`。
- `src/services/DocumentService.cpp`：消除 7 个 `performance-*`（`const &`、`std::move`、`const auto &`）。
- `src/services/FFmpegService.cpp`：消除 3 个 `performance-*`（去掉阻止移动的 `const` 与循环隐式转换）。

---

## 3. 最终验证结果

- **严格 Lint**（`python3 tools/lint/run_lint.py --all`）：
  - **7/7 PASS，0 findings**（`qml`: 19 文件、`i18n`: 287 键、`qrc`: 22 资源、`shell`: 5 脚本、`cpp:warnings`: 12 TU 洁净、`cpp:clang-tidy`: 12 TU 洁净）。
- **全量自动化测试**（`ctest --test-dir build-tests --output-on-failure`）：
  - **10/10 PASS（100%）**：`fixtures_setup`、`tst_codec_matrix`、`tst_core_utils`、`tst_document_service`、`tst_ffmpeg_service`（含新增 `gif_toVideoProducesDecodableMp4`）、`tst_hw_params`（无 XFAIL）、`tst_image_extreme`、`tst_image_service`、`tst_qml_smoke`、`e2e_test_gui_startup`。
- **离线发布构建与无头冒烟**（`make OFFLINE=1` + `QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan`）：
  - 构建成功，产物 `build/src/FFChan` 体积 **1.6 MB**，无头冒烟 `EXIT=124`，无 QML / Shader / FontAwesome 告警。
