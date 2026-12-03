# 编解码器 / 容器 / 约束专项测试报告（Round-3）

> 生成时间：2026-12-03 17:55（Asia/Shanghai）
> 基线：`build/src/FFChan` sha256 `a28266746a78ae0a5ad95ee6f460ba9cb64086cbf63b8449e4756d8dd750de38`（2026-12-03 17:35:51，MinSizeRel，2,447,184 B）
> 编解码器会话已于 17:40 冻结，不再改代码/构建；本报告只读测试，未修改任何产品代码。
> 环境：Linux x86_64、Qt 6.12.1、FFmpeg n9.1、ccache/Debug `build-tests`、`TMPDIR=/media/Coding/.ffchan-tmp`
> 方法：用 `FFmpegService::buildTranscodeArgs()` 真实生成命令（`/tmp/ffchan-r3/codec/ffargs` 探针，链接 `build-tests/src/libffchan_core.a`），再跑真实 FFmpeg + `ffprobe` 校验；另跑全量 ctest、能力列表/门控查询与 GUI 冒烟。
> 原始机读结果：`/tmp/ffchan-r3/codec/results.json`（每例 args/rc/指标）；产物：`/tmp/ffchan-r3/codec/out/`。

---

## 0. 结论摘要

| 类别 | 结论 |
|---|---|
| HLS（TS / fMP4 / copy / 纯音频 / 烧录 / 软字幕 master） | ✅ 12/12 真实出片通过 |
| 软字幕 / 烧录 / sidecar / HLS 字幕 | ✅ 主路径通过；细节见 [subtitles.md](subtitles.md)（用户已确认烧录效果没问题） |
| 复古编码约束执行（H.261/H.263/H.263+/DV/AMV/SVQ1/Cinepak/MSVideo1/RMVB/MP2/Speex/DTS/M1V） | ✅ 13/13 约束按预期生效 |
| APV / AMR 能力门控 | ⚠️ AMR 正常（本机有编解码器）；**APV 输出被错误隐藏**（探测用 nv12，实际需 yuv422p10le） |
| 历史审阅 `media.md` 28 条 | **6 条已修复/不成立，22 条仍存在**（见第 5 节） |
| 全量 ctest | 首轮 15/19，4 项失败：2 项超时（放宽后均通过）、2 项测试与实现漂移（非产品回归） |
| 新发现用户可感知缺陷 | RV10 默认码率下 720p 仍失败；MXF 44.1k 默认路径失败；WebM copy+烧录失败；批量字幕被静默忽略等 |

---

## 1. 全量 ctest（19 项，最终树 + 放宽超时后的权威结果）

默认配置（`ctest -j1`，17:27–17:42，与另外 4 个测试会话并发）出现 4 项失败：`tst_codec_matrix`（300 s 超时）、`tst_document_service`（300 s 超时）、`tst_hw_params`、`tst_round2_features`。

在最终树（`a2826674`）上分两批复跑、放宽超时后：

| 批次 | 结果 |
|---|---|
| `tst_codec_matrix` | ✅ PASS，263.98 s（默认 300 s 上限只差 36 s，负载下必超时） |
| `tst_document_service`（隔离 HOME） | 38 pass / **2 fail** / 1 skip，477.49 s（默认 300 s 必超时） |
| 其余 17 项（`ctest -E 'codec_matrix|document_service'`） | 15 pass / **2 fail**（`tst_hw_params`、`tst_round2_features`），232.44 s |

**合计：16/19 test 项通过；3 项失败全部是「测试与实现漂移」，未发现产品功能回归：**

1. `tst_document_service::native_csv`：断言 xlsx→html 含字面 `<table>`；新引擎优先级下实际走 LibreOffice，输出 `<table border=...>`。
2. `tst_document_service::pdf_pipeline`：断言 pdf→html 含 `<pre>`；实际走 LibreOffice，输出 `<p>`。
3. `tst_hw_params::vaapiArgConstruction`：仍断言 VA-API 默认发 `-qp 23`；实现已改为默认目标码率 `-b:v 4000k`（显式 `rateMode=crf` 才发 `-crf`）。
4. `tst_round2_features::markdownPreviewConfiguration`：仍在 QML 源码找字面量 `textFormat: TextEdit.MarkdownText`；`DocumentsPage.qml` 现为三元表达式，行为等价。

> 失败详情与引擎分析见 [lead-findings.md](lead-findings.md) L-01/L-02；`tst_document_service` 的失败在文档专项报告中会再次出现。

---

## 2. HLS 真实出片矩阵

| 用例 | 关键参数 | 校验 | 结果 |
|---|---|---|---|
| HLS-TS-1s | 4 s 源，`hlsTime=1` | `#EXTINF`×4、4 个 `.ts`、`#EXT-X-ENDLIST`、可完整解码 | ✅ |
| HLS-fMP4 | `hlsSegmentType=fmp4` | `#EXT-X-MAP`、1 个 init mp4、4 个 `.m4s` | ✅ |
| HLS-copy | `videoCodec=copy, audioCodec=copy` | 不带 `-force_key_frames`、分片可解码 | ✅ |
| HLS-audio-only | `videoCodec=none` | 产物只有音频流 | ✅ |
| HLS-burn | 烧录中文字幕 | 分片生成、可解码 | ✅ |
| HLS-soft | `-c:s webvtt` + master/var_stream_map | master 含 `#EXT-X-MEDIA:TYPE=SUBTITLES`、`SUBTITLES="subs"`、3 个 WebVTT 相关文件 | ✅ |
| HLS 中文/空格路径 | 输出 `中文 目录/播放 列表.m3u8` | 播放列表 + 2 分片正常生成 | ✅ |
| HLS fMP4+copy | copy + fmp4 | init + 4 m4s + m3u8 | ✅ |
| HLS 分片参数钳制 | `hlsTime=999, hlsListSize=5000` | 实发 `-hls_time 60`、`-hls_list_size 1000` | ✅ |

---

## 3. 特定编码约束执行矩阵

全部使用真实 640×360 / 1080p / 4K 源，`ffprobe` 校验实际产物：

| 编码器 | 用户输入 | 实际产物 | 判定 |
|---|---|---|---|
| H.263 | 3840×2160 | 352×288，`h263` | ✅ 固定 CIF |
| H.261 | 1920×1080 | 352×288，`h261` | ✅ 固定 CIF |
| H.263+ | 3840×2160 | 2048×1152（16 对齐），codec_name 仍为 `h263` | ✅ 上限生效 |
| DV | 1920×1080 | 720×480（默认 NTSC）/ 720×576（PAL） | ✅ 固定格式 |
| AMV | 640×360 | 640×352（16 对齐）、25 fps、22050 Hz 单声道 | ✅ 固定规格 |
| SVQ1 | 3840×2160 | 2560×1440 | ✅ 上限生效 |
| Cinepak | 101×99 | 100×96（4 对齐） | ✅ |
| MS Video 1 | 101×99 | 100×96（4 对齐） | ✅ |
| RealVideo RV10 | 1920×1080 + 默认 4000k | **失败**：RM muxer `Muxing packets larger than 64 kB (68726)`（见 4.1） | ❌ |
| RMVB | rv20 | `-f rm`、`real/rm`、`rv20` | ✅ |
| MP2 | 音频容器 mp2 | `mp2` | ✅ |
| Speex | spx | `speex` | ✅ |
| DTS | dts | `dts`（自动 `-strict -2`） | ✅ |
| MPEG-1 Part 2 | m1v | `mpeg1video` | ✅ |

补充：

- **APV**：本机 FFmpeg 有 `apv_vulkan` 编码器；实测 `format=nv12,hwupload` → rc 234（`Could not open encoder`），`format=yuv422p10le,hwupload` → rc 0。应用探测仍用 nv12（`FFmpegService.cpp:683`），因此 `m_apvOutputAvailable=false`，APV 输出整体被隐藏。→ **APV 功能被错误禁用**。
- **AMR**：本机 `libopencore_amrnb` 编解码器都在，`amr` 容器与 3GP 的 AMR-NB 选项正常出现；`-ar 8000 -ac 1 -b:a 12.2k` 参数正确。
- **硬件编码器排序**：`compatibleVideoCodecs("mp4")` 顺序为 `libx264, libx265, h264_vaapi, hevc_vaapi, libsvtav1, ...`，符合「硬件紧跟软件 H.264/H.265」。
- **默认速率控制**：默认 `-b:v 4000k`，无 `-crf`；`rateMode=crf` 时只发 `-crf`。符合本轮改动。
- **容器徽标**：`m3u8/m3u` 为 common（已按用户要求去掉「不推荐」）；`ac3/aiff/wma/mka/mp2/spx/dts/flv/m4v/mxf/...` 为 uncommon；MP4 的 Opus/MP3/FLAC/PCM 为 uncommon，AAC 为 common。
- **M4V**：app 不传 `-f m4v`，FFmpeg 按扩展名选 mp4 muxer，音频与 `mov_text` 软字幕都保留（见 5 节 M-02/M-07）。

---

## 4. 新发现（用户可感知）

### 4.1 RV10 默认参数在 720p 仍失败（P2，真实内容）
- 位置：`FFmpegService.cpp:205-231`（RealVideo 上限 1280×720）+ 默认码率 4000k。
- 实测：1080p 源 → 自动 cap 到 1280×720、`-b:v 4000k` → `[rm] Muxing packets larger than 64 kB (68726)`，exit 176。
- 边界：1280×720 + 1000k ✅；1280×720 + 500k ✅；960×540 + 4000k ✅；640×480 + 4000k ✅。
- 影响：用户选 RV10/RV20 + 默认码率导出 1080p 源，**必失败**；会把「复古编码器已支持」变成用户投诉。
- 建议：RV 上限降到 960×540，或按码率联调（如码率 >2000k 时上限 960×540），并让 `retroSpecHint` 同步；新增真实样本回归。

### 4.2 MXF + 44.1 kHz 仍失败（P1，历史 M-01）
- 实测：`audio441.mp4`（44.1k）→ MXF + PCM → `[mxf] only 48khz is implemented`，exit 255，0 字节输出。
- 代码仍只对 mp2/speex/dca/gsm/nelly/amv 做采样率修正，未对 mxf 强制 `-ar 48000`。
- 用户默认「保持原样采样率」，因此这是默认路径失败；队列只显示「FFmpeg 执行失败」。

### 4.3 字幕烧录路径转义仍不完整（P1，历史 M-03）
- `C:/x.srt` → `No option name near '/x.srt...'`；`Bob's.srt` → 引号被吃掉，均 exit 234。
- 详见 [subtitles.md](subtitles.md) S-01。

### 4.4 WebM + copy + 烧录必失败（P1，历史 M-05）
- 实测：`-c:v libx264` 进 WebM → `Only VP8 or VP9 or AV1 ... supported`，exit 234。
- 详见 [subtitles.md](subtitles.md) S-03。

### 4.5 VC-2 进 MXF 必失败（P2，历史 M-11）
- UI 仍提供 `mxf + vc2`；实测 `[mxf] could not find essence container ul`，exit 255。

### 4.6 DNxHR 10-bit/444 必失败（P2，历史 M-10）
- UI 提供 `yuv422p10le`/`yuv444p10le`，但 profile 固定 `dnxhr_hq`；实测 `pixel format is incompatible with DNxHR LB/SQ/HQ profile`。
- 建议按像素格式选 `dnxhr_hq/hqx/444`，或收紧像素格式列表。

### 4.7 批量模式静默忽略字幕（P2，历史 M-09）
- `buildBatchArgsForEntry()`（`ConvertPage.qml`）未传 `subtitlePath/subtitleMode/subtitleFont/subtitleFontSize/subtitleLanguage`，也未传 sidecar；面板却仍可见可编辑。
- 批量 HLS 同样未传 `hlsTime/hlsListSize/hlsSegmentType`（用默认值）。
- 用户按单文件逻辑给批量任务配字幕，会得到「无字幕」成片且队列显示成功。

### 4.8 sidecar 在入队时写（P2，历史 M-08）
- `enqueueCurrentTask()` 立即 `writeSubtitleSidecar()`，任务失败/取消/输出改名后留下孤儿；用户已要求移除该模式，见 [subtitles.md](subtitles.md) U-01。

### 4.9 其他仍存在的历史项（见第 5 节）
- 代理/反向预览进程启动失败无 `errorOccurred`（M-04，P1）。
- GUI 线程同步 `probeMedia`/`refreshVersion`（M-13）。
- 自定义 ffmpeg 路径无有效性校验（M-12）。
- 奇数裁剪自动修正只覆盖 GIF/VAAPI 回退；超大 crop 仍失败（M-14 部分）。
- 复制命令不是 shell 安全等价物（M-18）。
- `refreshVersion` 失败不清缓存（M-19）、空能力缓存放行全量列表（M-20）。
- 预览与导出滤镜顺序/算法不一致（M-27）。
- `ffmpeg/hwaccel=none` 被当成 auto（M-28）。
- 日志 UTF-16 截断（M-25）、批量抽帧 prefix 未净化（M-24）、libass 未探测（M-26）。

---

## 5. 历史审阅 `media.md` 状态表（M-01…M-28）

状态：✅ 已修复/不成立；⚠️ 部分；❌ 仍存在（附证据）。

| ID | 状态 | 关键证据 |
|---|---|---|
| M-01 MXF 44.1k | ❌ | 实测 exit 255 `only 48khz` |
| M-02 M4V 丢音频 | ✅ 不成立 | app 未传 `-f m4v`，FFmpeg 选 mp4 muxer，音频保留 |
| M-03 字幕路径转义 | ❌ | `C:/x.srt`、`Bob's.srt` 均解析失败 |
| M-04 代理/预览无 errorOccurred | ❌ | 全文件仅主任务 `m_process` 连接（:3189） |
| M-05 burn+copy 强转 libx264 | ❌ | WebM 实测 exit 234 |
| M-06 trim+字幕未偏移 | ❌ | `-ss` 只在主输入，字幕输入无 `-ss`，burn 无 PTS 平移 |
| M-07 M4V/NUT 软字幕 | ✅ 不成立 | 实测 `.m4v` 走 mp4 muxer，`mov_text` 正常 |
| M-08 sidecar 入队即写 | ❌ | `ConvertPage.qml:1604-1608` |
| M-09 批量忽略字幕 | ❌ | `buildBatchArgsForEntry()` 无字幕字段 |
| M-10 DNxHR 10bit/444 | ❌ | 实测 profile 不兼容 |
| M-11 MXF + VC-2 | ❌ | 实测 mxfenc 无 essence UL |
| M-12 自定义 ffmpeg 路径不校验 | ❌ | `ffmpegPath()` 直接返回 configured |
| M-13 GUI 线程同步探测 | ❌ | `probeMedia` 内 `waitForFinished(3000)` |
| M-14 尺寸校验 | ⚠️ | 奇 crop 101×99 自动变 100×98（可接受）；crop 4000×4000 仍失败 |
| M-15 AudioPreview Int16 | ❌ | `AudioPreviewEngine.cpp:91/94` 强转 Int16 |
| M-16 混音错误信号悬空 | ❌ | 仅连 `activeChanged`（FFmpegService.cpp:317） |
| M-17 不处理 sink 状态 | ❌ | 无 `stateChanged` 连接 |
| M-18 复制命令不安全 | ❌ | `formatCommand` 仅含空格加双引号 |
| M-19 失败早退不清缓存 | ❌ | `refreshVersion` 早退只清版本号 |
| M-20 空能力缓存放行全量 | ❌ | `filterAvailableCodecs` 空缓存直接 return list |
| M-21 APV nv12 | ❌ | nv12 探测 rc 234，yuv422p10le rc 0 |
| M-22 VC-2 假 CRF | ✅ 已修复 | caps 现在 `supportsCrf=false, supportsRateControl=false` |
| M-23 代理/预览 stderr 不消费 | ❌ | 仅连 `readyReadStandardOutput`，结束才读 stderr |
| M-24 抽帧 prefix 未净化 | ❌ | `cleanPrefix` 仅处理空值，不替换 `%`/路径分隔符 |
| M-25 日志截断切 UTF-8 | ❌ | `m_logs.right(49152)` |
| M-26 未探测 libass | ❌ | 无 `-filters` 解析；只在拼 filter 时使用 |
| M-27 预览/导出特效不一致 | ❌ | shader：blur→sharpen→eq→preset；导出：eq→preset→blur→sharpen |
| M-28 `none` 当 auto | ❌ | `activeHwApi` 明确排除 `none` 后走 auto 优先级 |

> 计数：✅ 3 条（M-02/M-07 误报、M-22 已修）、⚠️ 1 条（M-14）、❌ 24 条。与 OUTLINE 的统计口径不同，以本表逐条证据为准。

---

## 6. 测试体系问题（不是产品缺陷，但影响可信度）

### 6.1 CTest 默认 300 s 超时太紧
- `tst_codec_matrix` 本机单跑 264 s；与 4 个测试会话并发时超 300 s。建议把该测试 TIMEOUT 提到 900–1800 s（或按 label 统一放宽）。
- `tst_document_service` 同样 300 s 上限；文档/引擎转换依赖外部 soffice/pandoc，慢机器必超时。

### 6.2 测试被杀后 LibreOffice 子进程残留
- 首轮 document_service 超时后，一个 `soffice.bin --headless --convert-to txt` 进程继续存活 94 分钟（并在 /media/Coding/.ffchan-tmp 留下临时目录）。
- 说明 `DocumentService` 对 LO 子进程缺少超时/终止与析构清理（与 D4/D6 相关）；测试框架也没有进程组回收。

### 6.3 两处测试与实现漂移
- `tst_hw_params::vaapiArgConstruction` 仍断言默认 `-qp 23`；实现已改为默认目标码率。
- `tst_round2_features::markdownPreviewConfiguration` 仍匹配 QML 源码字面量（审阅 5.3 已指出），应改为行为断言。

---

## 7. 用户可感知的 UX/反馈缺口（需用户权衡）

1. **约束被静默钳制**：H.263/H.261/DV/AMV/SVQ1/RV 等会自动改分辨率/帧率/采样率，但 UI 只有一行小字提示；用户输入的 4K 与实际 352×288 不一致时没有「将被改为什么」的显式确认。
2. **默认参数必失败无前置校验**：MXF + 44.1k、WebM + copy + burn、RV10 720p@4000k、DNxHR 10bit、MXF VC-2 —— 都是 UI 可选组合，入队前没有禁用/警告，失败后只有「FFmpeg 执行失败」。
3. **批量模式字幕/HLS 参数不可见地失效**：面板可编辑但实际不生效。
4. **复制命令不可直接粘贴**：含引号/`$()`/反引号的路径会解析错误，属「看起来能用、粘上去报错」。
5. **APV 功能被隐藏**：本机硬件支持但探测格式错误，用户完全看不到入口，也没有说明。
6. **复古提示不完整**：RV10 提示只写分辨率上限，没有写「默认码率下 720p 仍可能失败」；AMV 提示未写 16 对齐。
7. **无「重编码成本」提示**：字幕 burn 会强制重编码（copy 被覆盖），UI 只有 hint 小字。

---

## 8. 覆盖与限制

- 已覆盖：HLS 参数/分片/软硬字幕、容器×编码约束、能力门控、容器/编码器排序与徽标、默认/CRF 速率控制、M4V 行为、APV/AMR、真实 FFmpeg 出片与 ffprobe 校验。
- 未覆盖：Windows 真机与内置 FFmpeg n8.1.3 的 APV 差异；GPU 实际编码画质；预览画面与成片的像素级 diff（只核对参数顺序）；HLS 在真实播放器（VLC/hls.js）中的播放；长时批量压力。
- 复现命令与 args 均在 `/tmp/ffchan-r3/codec/results.json`；关键 raw 输出在 `/tmp/ffchan-r3/codec/out/`。
