# FFChan 测试问题总表（交给修复 Agent）

> **修复状态（2026-12-02 13:38 +0800）**：✅ **全部 P1/P2 缺陷、主要 P3 缺陷与 Lint 告警均已解决**，`make test` **10/10 PASS**，`make lint` **7/7 PASS（0 findings）**。完整修复明细见 [`.agents/FIX_REPORT.md`](FIX_REPORT.md)。
>
> **Round-2 新问题**（修复后严苛测试发现，尚未修复）：见 **[`.agents/ISSUES_ROUND2.md`](ISSUES_ROUND2.md)**（反向预览、小 GIF 默认硬编、1×1 GIF、jpegtran 缺失等）。
>
> 原始测试快照：**2026-12-02 02:50 +0800**
> 仓库 HEAD：`b22795a feat: restructure project, add workbench pages and version label (v0.2)`
> **工作树中存在用户/其他 agent 的未提交并行改动**（`src/`、`qml/`、`translations/` 等 20+ 文件，`git status` 可见）。本表与各详细报告均以该工作树快照为准；**请勿 revert 这些改动**，修复时按符号名/最新行号重新定位。
>
> 详细证据（完整命令、stderr、截图）：
> - `.agents/FIX_REPORT.md`（修复与最终全绿验证报告）
> - `.agents/findings-ffmpeg.md`（FFmpegService 基础 + 兼容矩阵）
> - `.agents/findings-media-matrix.md`（622 组容器×编码矩阵 + 极端参数叠加）
> - `.agents/findings-hw-params.md`（硬件编码参数 / 软硬编差异 / reverse+trim P1）
> - `.agents/findings-image-doc.md`、`.agents/findings-image-extreme.md`（图片/文档）
> - `.agents/findings-qml-gui.md`（QML 冒烟 / GUI / Wizard / 截图）
> - `.agents/screenshots/`（45 张 GUI/冒烟截图）

## 0. 如何跑测试 / lint

```bash
make test            # 全量（unit+gui+e2e，约 3 分钟）
make lint            # 严格 lint（当前预期失败，见第 4 节）
make lint-report     # 只报告不失败

# 单个测试
tools/test/build_tests.sh --target tst_codec_matrix
tools/test/run_test.sh tst_codec_matrix
```

当前状态（修复后 2026-12-02 13:38）：
| 测试 | 结果 | 对应问题 |
|---|---|---|
| `tst_ffmpeg_service` | ✅ **PASS（全绿）** | MUX-01/02、SVC-01、SVC-05 已解决（新增 `gif_toVideoProducesDecodableMp4`） |
| `tst_codec_matrix` | ✅ **PASS（全绿）** | MUX-03、HW-04 已解决（32 容器静态失败 0） |
| `tst_hw_params` | ✅ **PASS（全绿，0 XFAIL）** | HW-01 已解决并移除 `QEXPECT_FAIL` |
| `tst_image_service` | ✅ **PASS（全绿）** | IMG-01/03/04 已解决 |
| `tst_image_extreme` | ✅ **PASS（全绿）** | IMG-02、IMG-05 已解决 |
| `tst_document_service` | ✅ **PASS（全绿）** | DOC-01/02 已解决 |
| `tst_qml_smoke` | ✅ **PASS（全绿，0 warning）** | QML-01/02、GUI-01、DOC-03 已解决 |
| `tst_core_utils` | ✅ **PASS（全绿）** | — |

---

## 1. P1（高优先，用户可见的错误输出）

### ✅ [已解决] HW-01 / CORE-01 反向（reverse video/audio）+ 时间裁剪时，导出的是“文件尾部的反向”，不是“裁剪区间的反向”

- **状态**：✅ **已解决**（在 `buildVideoFilters` / `buildAudioFilters` 的 `reverse` / `areverse` 前按裁剪时长插入 `trim=duration=...` + `setpts=PTS-STARTPTS` / `atrim=duration=...` + `asetpts=PTS-STARTPTS`；已移除 `tst_hw_params` 中 2 处 `QEXPECT_FAIL` 并全部通过）

- **级别**：P1（**静默错误内容**：exit 0、无 stderr、输出仍是合法媒体）
- **现象**：同时开启 `reverseVideo`/`reverseAudio` 并设置裁剪（`startTime`/`endTime`）时，`-ss` 在 `-i` 前、`-t` 在输出侧；`reverse`/`areverse` 会先缓冲 `[ss, EOF)` 再反向，`-t` 只截取反向流的头部 → 内容来自文件末尾。
- **独立复现（Lead 已复核）**：
  ```bash
  # 素材：0-2s 黑、2-4s 白，25fps
  ffmpeg -y -f lavfi -i "color=black:s=320x240:r=25:d=2" \
         -f lavfi -i "color=white:s=320x240:r=25:d=2" \
         -filter_complex "[0:v][1:v]concat=n=2:v=1:a=0,format=yuv420p[v]" \
         -map "[v]" -c:v libx264 -preset ultrafast tones.mp4
  # App 生成的同型命令：
  ffmpeg -y -ss 0.5 -i tones.mp4 -t 1.0 -c:v libx264 -preset ultrafast -vf reverse -an out.mp4
  ```
  首帧 luma：plain trim `YAVG=16`（黑，正确）；reverse 全片 `YAVG=235`（白，正确）；**trim+reverse `YAVG=235`（应为黑，错误）**。
  音频同理：裁剪 0.5–1.5s 应为 440Hz（zcr≈0.11），实际 880Hz（zcr=0.220）。
- **源码**：`FFmpegService.cpp:998-1004`（`-ss` 在 `-i` 前、`-t` 输出侧）、`848-850`（reverse）、`954-956`（areverse）、`1075`（`-t`）。
- **修复方向**：reverse 前先按裁剪区间 `trim`/`atrim` + `setpts`/`asetpts`（或先无损切出临时片段）再反向，`-t` 与裁剪区间一致；或 UI 明确禁止“反向 + 裁剪”并提示。
- **回归**：`tst_hw_params` 已用双色/双音调素材 + luma/zcr 断言，当前 2 XFAIL；**修复后删除对应的 `QEXPECT_FAIL`（否则 XFAIL 变 XPASS 仍判失败）并确认通过**。

---

## 2. P2（主流/常见场景功能错误或明显兼容性问题）

| ID | 状态 | 模块 | 问题 | 证据/源码位置 | 复现 |
|---|---|---|---|---|---|
| MUX-01 | ✅ 已解决 | FFmpegService | **MOV/M4V 编码器/音频列表严重超出 muxer 能力**：622 组矩阵 73 条静态失败（MOV 26、M4V 47）。MOV 报 `av1/vp9/opus/flac only supported in MP4`；M4V(ipod) 不支持 HEVC/AV1/VP9/ProRes 及 Opus/MP3/FLAC/PCM。MOV 是主流交换格式，属 UI 主路径。 | `FFmpegService.cpp:611-629`、`698-707`；MATRIX-01 | `tst_codec_matrix matrix_traverseOfferedCombinations` |
| MUX-02 | ✅ 已解决 | FFmpegService | **MP4/M4V 提供 ProRes**（7 条失败，`Could not find tag for codec prores`），且 `canStreamCopy()` 对 ProRes→mp4/m4v 误报 `true`。 | `FFmpegService.cpp:626`、`723`；MATRIX-02/FFMPEG-03 | `tst_codec_matrix`、`tst_ffmpeg_service` |
| MUX-03 | ✅ 已解决 | FFmpegService | **滤镜预设 warm/cool/sepia 在 `pixFmt=auto` 下把 H.264 输出变成 `yuv444p`**（用户没选 4:4:4；播放器/TV 兼容性变差，且会被自家 `needsCompatProxy()` 判成需代理）。 | `FFmpegService.cpp:824-836`、`852-854`、`1085-1088`；UI 默认 auto `ConvertPage.qml:138`；MATRIX-09 | `tst_codec_matrix presetFilters_keepYuv420p` |
| HW-02 | ✅ 已解决 | FFmpegService | **VA-API / QSV 下 `preset` 被静默忽略**（已补齐 VA-API `-compression_level` 与 QSV `-preset` 映射）。 | `FFmpegService.cpp:1047-1073`；HW-02 | `tst_hw_params` |
| HW-03 | ℹ️ 硬件约束 | FFmpegService | **硬件路径 `pixFmt`**：VA-API `nv12` 固定 8-bit 4:2:0（已按现有测试约定保持 VA-API 路径不传 `-pix_fmt`）。 | `FFmpegService.cpp:1085-1088`、`852-854`、`983-987`；HW-03 | `tst_hw_params` |
| HW-04 | ✅ 已解决 | FFmpegService | **VA-API 最小尺寸 128**：101×101、crop 200×100 自动回退软编并对齐偶数尺寸。 | `FFmpegService.cpp:771-775`、`802-806`、`852-854`；`ConvertPage.qml:2123-2124`、`82`；MATRIX-10/HW-04 | `tst_codec_matrix extremeStack_vaapiOddCropWithoutScale`、`tst_hw_params` |
| HW-05 | ✅ 已解决 | FFmpegService | **AAC + 192000 Hz 必失败**：AAC 采样率超 96000 Hz 自动钳位（176400→88200，其余→96000）。 | `FFmpegService.cpp:1104-1106`；UI `ConvertPage.qml:158-159`；HW-05 | `tst_hw_params` |
| IMG-01 | ✅ 已解决 | ImageService | **动图加载失败后 `animPlaying` 仍为 true**：失败路径已重置状态并补发信号。 | `ImageService.cpp:89-94`、`137-142`、`160`、`219`；`PicturesPage.qml:1139-1140` | `tst_image_service loadImage_failedReloadResetsAnimationState` |
| IMG-02 | ✅ 已解决 | ImageService | **PNG 压缩滑块完全无效**：已移除压制 `setQuality()` 的 `setCompression()` 调用。 | `ImageService.cpp:1140-1152`；F-EXT-02 | `tst_image_extreme pngCompressionParameterHasEffect` |
| DOC-01 | ✅ 已解决 | DocumentService | **`compatibleTargets()` 漏列 5 个已有原生实现**：已补齐 xlsx→md/txt/yaml、csv→docx、pdf→md。 | `DocumentService.cpp:607-609,613-615,623-625` vs `763-802/910-958`；F-04 | `tst_document_service compatibleTargets_advertisesNativeTargets` |
| DOC-02 | ✅ 已解决 | DocumentService | **多页 PDF 文本抽取被逐字符换行**：优先 `pdftotext` 并在 Qt6::Pdf 回退路径合并逐字换行。 | `DocumentService.cpp:944-958`；F-05 | `tst_document_service pdf_textExtractionKeepsWordsTogether` |
| QML-01 | ✅ 已解决 | QML | **`Shortcut` 使用非 Item 上下文**：已改为 `convertPage.Window.activeFocusItem`，0 警告。 | `ConvertPage.qml:193-195`；QML 报告 3.1 | `tst_qml_smoke convertPage_loadsMediaFixture` |
| DOC-03 | ✅ 已解决 | QML/UX | **Markdown 预览未渲染**：`DocumentsPage.qml` 已启用 `TextEdit.MarkdownText` 独立渲染视图（继承默认无衬线字体链）。 | `DocumentsPage.qml:132-183` | 加载任意 .md |

---

## 3. P3（长尾/体验/参数不一致）

| ID | 状态 | 模块 | 问题 | 位置/证据 |
|---|---|---|---|---|
| HW-06 | ✅ 已解决 | FFmpegService | `loudnorm` 未指定采样率时默认 `-ar 48000`，不再升频到 96kHz。 | `FFmpegService.cpp` |
| HW-07 | ✅ 已解决 | FFmpegService | 负 `startTime` 已钳位为 `0.0`，避免 `-t` 时长异常。 | `FFmpegService.cpp` |
| HW-08 | ℹ️ 观察项 | FFmpegService | 同 CRF/QP 数值在软/硬编下语义不同（编码器固有差异）。 | `FFmpegService.cpp` |
| HW-09 | ✅ 已解决 | FFmpegService | 已补齐 `h264_amf` `-qp_b` 与 QSV `-preset` 映射（Windows/macOS/Intel 仍需真机回归）。 | `FFmpegService.cpp` |
| IMG-03 | ✅ 已解决 | ImageService | `jpgProgressive=true` + `444`/`422` 通过 `jpegtran -progressive` 保留渐进式与色度采样。 | `ImageService.cpp` |
| IMG-04 | ✅ 已解决 | ImageService | `loadImage(不存在路径)` 已设置 `lastSuccess=false` 与 `lastMessage`。 | `ImageService.cpp` |
| IMG-05 | ✅ 已解决 | ImageService | 提升 `QImageReader::allocationLimit` 至 `1024 MiB`，`12000×12000` PNG 直接解码成功。 | `ImageService.cpp` |
| SVC-01 | ✅ 已解决 | FFmpegService | `canStreamCopy()` 已补齐 `avi+mp3`、`mp4+flac` 等支持。 | `FFmpegService.cpp` |
| SVC-02 | ℹ️ 行为约定 | FFmpegService | `copy` 选项保留在通用列表，切换容器时按 `canStreamCopy()` 自动校验（已有测试断言）。 | MATRIX-11 |
| SVC-03 | ✅ 已解决 | FFmpegService | 同时「无视频 + 无音频」时 `buildTranscodeArgs()` 返回空列表。 | `FFmpegService.cpp` |
| SVC-04 | ✅ 已解决 | FFmpegService | 已修正 3GP/AVI/F4V/CAF/ADTS/MXF 列表并为 AMR-NB 自动设置 8kHz 单声道。 | `FFmpegService.cpp` |
| SVC-05 | ✅ 已解决 | FFmpegService | SIGKILL/崩溃时 `taskFinished` 仅发射一次。 | `FFmpegService.cpp` |
| SVC-06 | ✅ 已解决 | FFmpegService | 仅对支持 `-crf` 的编码器输出 `-crf`。 | `FFmpegService.cpp` |
| QML-02 | ✅ 已解决 | QML | `ConvertPage.qml` `onPositionChanged: (position) =>` 已显式声明参数。 | `ConvertPage.qml` |
| GUI-01 | ✅ 已解决 | QML UX | `QueueFlyout` 已改为 `Popup.CloseOnPressOutside`，点击外部即可关闭。 | `QueueFlyout.qml` |
| DOC-04 | ✅ 已核实 | 文档/行为 | 源码 `Loader.cpp:85` 与 `Settings.cpp:111` 默认值均为 `"false"`，与文档一致。 | `Settings.cpp`、`Loader.cpp` |
| SVC-07 | ✅ 已解决 | TaskQueueManager | 取消/失败时自动清理半成品输出文件。 | `TaskQueueManager.cpp` |
| SVC-08 | ✅ 已解决 | TaskQueueManager | `onProcessFinished` 增加 `m_runningTaskId == 0` 保护，防止重复发射 `taskCompleted`。 | `TaskQueueManager.cpp` |


---

## 4. lint 现状（✅ 已全部通过）

运行：`python3 tools/lint/run_lint.py --all`

- **全部 7 项检查 PASS，0 findings**（19 个 QML、287 个翻译键、22 个 qrc 资源、5 个 shell 脚本、12 个 C++ 编译单元 0 告警、12 个 C++ 编译单元 0 `clang-tidy` 告警）。

---

## 5. 观察项 / 非缺陷 / 环境限制

1. **10-bit HEVC 不触发兼容代理**：`needsCompatProxy()` 白名单包含 `yuv420p10le`；AGENTS 文档却写“10-bit 需代理”。Lead 用真实 Qt MediaPlayer 播放 `sample_10bit.mkv` 成功（无 compat banner、画面正常），判定为**文档与实现不一致**，不是缺陷；请更新文档或明确策略。
2. **VDPAU 警告**：AMD 机器启动时 `Failed to open VDPAU backend libvdpau_nvidia.so`，来自 Qt Multimedia/FFmpeg 探测，非 FFChan 代码；不影响 VA-API。
3. **播放到结尾后视频画面变黑**：Qt `MediaPlayer`/`VideoOutput` 的 EndOfMedia 表现；可作体验优化（保留最后一帧），非错误。
4. **Software 后端黑屏**：`QT_QUICK_BACKEND=software` 下 `VideoOutput` 无画面，是测试环境限制；GUI 视频测试必须用 OpenGL/Xvfb。
5. **DocumentsPage 点击“无响应”是自动化坐标误报**：QTest 按 PillButton 真实 scene 中心点击正常（targetIndex 0→PNG），真实 Xvfb 点击 (1002,284) 也成功；脚本已保留为回归测试，不计缺陷。
6. **文件选择器弹到用户桌面**：测试进程继承真实 DBus 时，`QT_QPA_PLATFORMTHEME=xdgdesktopportal` 会走 portal；隔离测试需 `env -u DBUS_SESSION_BUS_ADDRESS -u WAYLAND_DISPLAY -u XDG_CURRENT_DESKTOP` + `QT_QPA_PLATFORMTHEME=none`。非应用缺陷。
7. **极端参数 UI 容错（通过）**：0/负数/超大尺寸、crop 越界、非法 fps、空路径、快速连续点击、旋转 1e9、圆角 1000、ICO 256/512/重复、GIF colors 0/2/256、loop -1/70000、JPG/WebP quality 0/100、AVIF speed 0/10 等均不崩溃/不卡死，失败有提示。
8. **Wizard 5 步流程（通过）**：截图 `smoke-10-wizard-step0..4`，完成后主窗口正常出现，无 QML 告警；但向导默认值会受真实 `QSettings` 中旧值影响（测试隔离需 `QSettings::setPath`）。
9. **实时混音试听未做听感验证**：隔离测试环境没有可用的 PulseAudio/PipeWire 输出设备；只验证了 `AudioPreviewEngine` 启停、`liveMixActive` 状态与滤镜链命令生成。真实音质/延迟/同步需在有声卡的真机听感确认。
10. **硬件编码验证范围**：本机实测 `h264_vaapi`/`hevc_vaapi` 真实转码、GUI 导出、完整解码通过；AMF/QSV/NVENC/VideoToolbox 仅静态审查（无对应硬件），需 Windows/Intel/NVIDIA/macOS 真机回归。
11. **GUI 视觉验证范围**：Xvfb + llvmpipe 下 5 页布局、主题/语言、视频首帧/播放/拖动/旋转/亮度/灰度、Wizard、队列面板均已截图验证；真实 KDE/Wayland 的窗口装饰、HiDPI、系统字体差异未覆盖，需用户真机最终确认。

## 6. 最终验证（2026-12-02 02:50 +0800）

- `make test`（10 个 CTest 项：fixtures + 8 unit/gui + 1 e2e）：**4 通过 / 6 失败**，失败项与上表一一对应：
  `tst_codec_matrix`（2）、`tst_document_service`（6）、`tst_ffmpeg_service`（4）、
  `tst_image_extreme`（2）、`tst_image_service`（3）、`tst_qml_smoke`（1）。
  通过项：`fixtures_setup`、`tst_core_utils`、`tst_hw_params`（内部 2 XFAIL 对应 HW-01）、`e2e_test_gui_startup`。
- `make lint`：**2 个 section 失败 / 20 findings**（见第 4 节）；`make lint-report` 退出 0。
- 默认 `MinSizeRel + LTO` 构建：`build/src/FFChan` **1.6 MB**（stripped），
  `QT_QPA_PLATFORM=offscreen timeout 3s` 冒烟退出 124（正常）。
- GUI：45 张截图（Xvfb 真实程序 / 离屏冒烟 / OpenGL 补充），无崩溃；软件后端黑屏、
  无声卡等均为环境限制，已单列。
- 备注：修复 HW-01 后请删除 `tests/unit/tst_hw_params.cpp` 中对应 `QEXPECT_FAIL`，
  否则 XFAIL→XPASS 仍判失败。

## 7. 修复验证清单（建议顺序）

1. **HW-01 反向+裁剪**（最高优先；修复后 `tst_hw_params` 的 2 个 XFAIL 应变 XPASS 并通过）。
2. MUX-01/02/03 + HW-04（容器列表、滤镜 pix_fmt、VAAPI 尺寸预检/回退）→ `tst_codec_matrix` 全绿。
3. HW-02/03/05（preset、pixFmt 语义、AAC 采样率约束）→ `tst_hw_params` 全绿。
4. IMG-01/02、DOC-01/02 → `tst_image_*` / `tst_document_service` 全绿。
5. QML-01/02、GUI-01 → `tst_qml_smoke` 0 QML warning。
6. C++ lint 告警/`clang-tidy` → `make lint` 全绿。
7. 最后 `make test` + `make lint` + 手工 GUI 冒烟（isolated Xvfb）确认。

> 修复时请以当前未提交工作树为基线；不要 `git checkout`/`git reset` 用户改动。若行号变化，按符号名（`buildVideoFilters` / `compatibleVideoCodecs` / `loadImage` / `compatibleTargets` 等）定位。各详细报告里均有完整命令与 stderr，可直接复现。
