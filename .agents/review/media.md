# 媒体核心审阅：FFmpegService + AudioPreviewEngine + video_fx.frag 接口

> **Round-4（2026-12-03）**：本清单的条目已在本轮修复（P0/P1 全部，P2/P3 约 90%），逐条状态见 [`FIX_ROUND4.md`](../FIX_ROUND4.md)；原文保留作为问题描述与证据。


- 审阅方式：只读静态阅读；对容器/编码器组合用本机 **FFmpeg n9.1** 做了只读命令验证（输出到管道 / `-f null`，未写仓库文件）。
- **快照**：2026-12-03 17:16 (UTC+8)。审阅期间 `FFmpegService.cpp/.h` 与 `ConvertPage.qml` 被并发修改（新增字幕/HLS/sidecar），行号以该快照为准，并用函数名 + 代码片段双重锚定。
  - `src/services/FFmpegService.cpp` sha256 `a989cd9f59dcb56530f4ea15885505f4702ef546486ce6b9d8f9aefbf23109a5`（3250 行，mtime 17:13:48）
  - `src/services/FFmpegService.h` sha256 `bfd757f1c1dd1cddbd0118730d9f09d5275a925e4d7847e886bd7f0ec7278995`
  - `src/services/AudioPreviewEngine.cpp` sha256 `f28c6a7898acde18ca8b27fa2cd002be3dc138b8ed344de3ac0972344eec92cb`
  - `shaders/video_fx.frag` sha256 `3d5a297b1950700899715384abb55911dca2a3df1a6891a8217a94fe33c03312`
  - `qml/pages/ConvertPage.qml` sha256 `fe8650aa5c4d22d9eec582576d588c609ef26936a3def83d4e65122200de3f0e`（mtime 17:14:22）
- 结论概览：**P0 0 条；P1 4 条；P2 14 条；P3 10 条**；另有可维护性建议 5 条。没有发现 FFmpegService 内部数据竞争（所有状态都在 GUI 线程；TaskQueueManager 只调用 `ffmpegPath()/formatCommand()` 与 QML 预生成的参数）。

---

## 一、P1（功能错误 / 常见路径失败 / 数据丢失）

> **Round-3 复核（2026-12-03 18:20，只读实测）**：28 条中 **3 条已修复/不成立**（M-02、M-07 为静态审阅误报，app 实际走 mp4 muxer；M-22 已修复为 `supportsCrf=false`），**1 条部分**（M-14：奇 crop 已自动对齐，超大 crop 仍失败），其余 24 条仍存在。逐条证据见 [`.agents/round3/codec.md`](../round3/codec.md) 第 5 节。

### M-01 P1 · MXF 输出未强制 48 kHz 音频，44.1 kHz 源必然失败
- 位置：`src/services/FFmpegService.cpp:2495`（读取 `sampleRate`）与 `src/services/FFmpegService.cpp:1347-1350`（`compatibleAudioCodecs("mxf")` 只提供 PCM）；音频构造段 `2435-2500` 没有针对 `container == "mxf"` 的采样率钳位。
- 触发条件：默认「保持原样」采样率（QML `sampleRateOptions` 首项 val=0，`ConvertPage.qml:318-333`）转换任意 44.1 kHz 音轨到 MXF（PCM 16/24-bit）。这是 MXF 默认选项组合。
- 根因：MXF muxer 只接受 48 kHz PCM（`only 48khz is implemented`）；代码只对 mp2/speex/dca/gsm/nelly/amv 做了采样率修正，漏了 mxf。
- 实测：`ffmpeg -f lavfi -i testsrc -f lavfi -i sine=r=44100 -c:v mpeg2video -c:a pcm_s16le -f mxf -` → 退出码 255，`[mxf] only 48khz is implemented`。加 `-ar 48000` 后成功。
- 修复建议：在音频段对 `container == "mxf"` 强制 `-ar 48000`（或把 sampleRate 选项限定为 48 kHz 并写进 capability），并加 e2e 用例含 44.1 kHz 源。

### ✅ [Round-3 复核：不成立] M-02 P1 · M4V 容器提供音频选项，实际被 muxer 静默丢弃
- 位置：`src/services/FFmpegService.cpp:1373-1380`（`compatibleAudioCodecs("m4v")` 提供 aac/alac/ac3/eac3/copy/none）；`src/services/FFmpegService.cpp:2435` 仍会拼出 `-c:a aac`。
- 触发条件：任意带音轨的视频 → 输出容器选 M4V（UI `availableContainers()` 含 m4v），保持默认 AAC。
- 根因：`.m4v` 是 raw MPEG-4 video 复用器，只有视频流；FFmpeg 对无法封装的音频**静默忽略**（不报错、退出 0）。用户得到一个没有声音的文件，队列仍显示“完成”。
- 实测：`ffmpeg ... -c:v mpeg4 -c:a aac -f m4v -` 退出码 0；`ffprobe` 只有 `video` 流。
- 修复建议：M4V 按纯视频容器处理（音频列表只留 `none`，`isAudioOnly` 语义同步），或把 m4v 当作 mp4 处理并显式 `-f mp4`；无论哪种都要在能力矩阵/CODEC.md 中写明，并加回归测试。

### M-03 P1 · 字幕烧录路径转义不完整：Windows 盘符 `:` 直接让 filtergraph 解析失败；文件名含 `'` 会指向错误文件
- 位置：`src/services/FFmpegService.cpp:50-54`（`escapeSubtitleFilterPath`）、`src/services/FFmpegService.cpp:56-78`（`subtitleBurnFilter`，QML 已在 `ConvertPage.qml:1430-1435` / 2965-2970 接入 burn 模式）。
- 触发条件：
  1. Windows（或任何含 `:` 的路径）烧录字幕：`C:\Users\a\sub.srt` → 生成 `subtitles=filename='C\:\\Users\\a\\sub.srt'`。冒号未转义，filtergraph 把 `filename='C` 与 `\\Users...` 当成两个选项。
  2. 文件名含单引号（`Bob's.srt`）：代码输出的 `\'` 会被 filtergraph 吃掉引号，实际去找 `Bobs.srt`。
- 实测（FFmpeg n9.1，参数等价于代码生成物）：
  - `-vf "subtitles=filename='C:/x.srt'"` → `No option name near '/x.srt'`（解析失败）；`'C\\:/x.srt'` 才能走到 `Unable to open C:/x.srt`。
  - `filename='/tmp/a\'b.srt'` → 实际尝试打开 `/tmp/ab.srt`（引号丢失）。
- 根因：filtergraph 的引号不保护选项分隔符 `:`，且 `\'` 的转义层级与 libass 选项解析不一致；只做了 `\`→`\\`、`'`→`\'` 两次替换。
- 修复建议：按 FFmpeg filtergraph 规则同时转义 `\`、`:`、`'`（并用一个真实临时目录的单测覆盖 Windows 盘符、中文、空格、单引号、逗号/方括号）；更稳的做法是避免把路径拼进 filter 字符串（例如先复制/规范化到无特殊字符的临时文件，或用 libass 可接受的最短路径）。

### M-04 P1 · 预览/兼容代理 QProcess 启动失败时 busy 永久卡住且无错误
- 位置：`prepareCompatProxy` 的 `m_proxyProc`（`FFmpegService.cpp:2822` 置 busy、`:2868` start，仅连接 `finished`/`readyReadStandardOutput`）；`renderPreviewClip` 的 `m_previewProc`（`:2947` 置 busy、`:2968` start，仅连接 `finished`）；海报进程 `:2765` 同样只连 `finished`。
- 触发条件：设置里配置了无效/无执行权限的 `ffmpeg-path`（`ffmpegPath()` 不校验，见 M-12），或内置 ffmpeg 被删除后，打开需要兼容代理的小众格式，或点击「反向预览」。
- 根因：`QProcess::start()` 失败时只发 `errorOccurred(FailedToStart)`，**不发 `finished`**。代码没有连接 `errorOccurred`，因此 `m_compatProxyBusy` / `m_previewBusy` 永远为 true，`compatProxyReady(false,…)` / `previewReady(false,…)` 永远不发出；UI 一直转圈，且 `mediaPlayer.source` 为空。
- 修复建议：为 poster/proxy/preview 三个进程统一连接 `errorOccurred`；失败时置 busy=false、清临时文件并发出对应的失败信号。也可给代理加超时定时器兜底。

---

## 二、P2（边界条件错误、功能不完整、性能/资源问题）

### M-05 P2 · 字幕烧录遇到 `videoCodec == copy` 一律强转 libx264，WebM/OGV/M1V/AMV 等容器必失败
- 位置：`FFmpegService.cpp:2058-2061`。
- 触发条件：容器为 WebM/OGV（`compatibleVideoCodecs` 提供 `copy`）且源是 VP8/VP9/Theora，用户选「直接复制」+ 字幕 burn 模式。
- 根因：烧录必须重编码，但回退写死 `libx264`；WebM muxer 只允许 VP8/VP9/AV1，OGV 只允许 Theora/VP8 等，直接 `Could not write header`。实测 `libx264` 进 WebM 报 “Only VP8 or VP9 or AV1 … supported”。
- 修复建议：按当前容器从 `compatibleVideoCodecs(container)` 里选择一个可用软件编码器（webm→libvpx-vp9，ogv→libtheora，m1v→mpeg1video，amv→amv），而不是硬编码 libx264。

### M-06 P2 · 修剪 + 字幕时，字幕没有跟随 `-ss` 偏移，软字幕/烧录都会错位
- 位置：`FFmpegService.cpp:2136`（`-ss` 只作用于紧随其后的主输入）、`:2148`（字幕输入后追加、无 `-ss`）、`:2373`（burn filter 直接读文件，无时间偏移）。
- 触发条件：设置 `startTime > 0` 的裁剪区间，同时启用 soft 或 burn 字幕。
- 根因：主输入被 seek 到 `startTime` 后输出 PTS 从 0 开始，而字幕文件仍从 0s 开始计时。软字幕表现在比画面晚 `startTime`；烧录则把开头几秒的台词画到裁剪后的内容上。正确做法需要对字幕输入同样 `-ss startTime`，烧录则需把字幕时间轴前移（例如在 `subtitles` 前后做 PTS 平移，或输出侧 `-ss` + `-copyts` 方案）。
- 修复建议：软字幕给字幕输入加 `-ss startTime`；烧录用 `setpts=PTS+startTime/TB,subtitles=…,setpts=PTS-STARTPTS`（或等价的时间轴平移）并加一条裁剪+烧录的像素/OCR 级回归用例。

### ✅ [Round-3 复核：不成立] M-07 P2 · softSubtitleCodecFor 把 M4V/NUT 标成支持软字幕，但 muxer 拒绝字幕流
- 位置：`FFmpegService.cpp:41-48`（`m4v`→mov_text、`nut`→srt）；`softSubtitleSupported()` 因此对这两个容器返回 true（`:1008-1010`），UI 不会显示“不支持软字幕”的警告。
- 触发条件：M4V 或 NUT 容器 + 软字幕模式。
- 根因：m4v 是 raw video muxer（`m4v muxer does not support any stream of type subtitle`）；NUT 对 srt 报 `No codec tag defined for stream 1`。
- 实测（n9.1）：两者均在写头阶段失败。
- 修复建议：从 `softSubtitleCodecFor` 移除 m4v/nut（或按 M-02 把 m4v 重新映射到 mp4 muxer），让 UI 自动回退到 burn/sidecar，并补容器×字幕模式矩阵测试。

### M-08 P2 · sidecar 字幕在“入队时”就写入，任务失败/取消/输出改名后留下孤儿或与成片不匹配
- 位置：`qml/pages/ConvertPage.qml:1607`（`enqueueCurrentTask` 里先 `writeSubtitleSidecar` 再 `enqueueFFmpegTask`）；`FFmpegService.cpp:1012-1033`（先 `QFile::remove(destination)` 再 copy，返回值未检查）。
- 触发条件：
  1. 输出已存在 → 队列冲突对话框选择「重命名」：视频写成 `out (1).mp4`，字幕仍叫 `out.chi.srt`；
  2. 编码失败/被取消：字幕文件已经先落盘，成为孤儿；
  3. 目标目录已有同名 sidecar：出队时就被删除覆盖，随后编码失败则旧字幕也丢了。
- 根因：副作用（写 sidecar）发生在任务成功之前，且 `TaskQueueManager::updateTaskOutputPath` 只修改 ffmpeg 参数最后一个路径，不会联动字幕。
- 修复建议：编码成功后再写 sidecar（监听 `taskCompleted` 或让 TaskQueueManager 回调提供最终 outputPath），或把 sidecar 作为任务产物一起管理（改名/删除/重试时同步）；写入前不要删除已有文件，改用 QSaveFile/临时名+rename。

### M-09 P2 · 批量模式完全忽略字幕设置（无 soft/burn 参数，也无 sidecar）
- 位置：`qml/pages/ConvertPage.qml:1134`(`buildBatchArgsForEntry`) 未传 `subtitlePath/subtitleMode/...`；单文件在 `:1430-1435` 才传；`:1607` 的 sidecar 也只在非批量分支执行。
- 触发条件：批量（≥2 个文件）导出时选择任意字幕模式。
- 根因：批量参数构造器没有接入新的字幕选项，UI 面板却仍然可见可编辑，属于静默丢功能。
- 修复建议：把字幕相关字段加入 `buildBatchArgsForEntry`，按每个输出写 sidecar；或在批量模式隐藏/禁用字幕面板并提示。

### M-10 P2 · DNxHR 固定 `dnxhr_hq`（8-bit 4:2:2），但像素格式列表提供 10-bit/444 选项
- 位置：`FFmpegService.cpp:1599`（`pixFmts = {"auto","yuv422p","yuv422p10le","yuv444p10le"}`）；`:2202`（`-profile:v dnxhr_hq` 硬编码）。
- 触发条件：MKV/NUT/MXF + dnxhd 编码 + 像素格式选 `yuv422p10le` 或 `yuv444p10le`。
- 根因：DQ 系列 profile 决定位深/色度：dnxhr_hq 只支持 8-bit 4:2:2；10-bit 需要 dnxhr_hqx，444 需要 dnxhr_444。
- 实测：`-c:v dnxhd -pix_fmt yuv422p10le -profile:v dnxhr_hq` → `pixel format is incompatible with DNxHR LB/SQ/HQ profile`；`yuv422p` 正常。
- 修复建议：按所选 pix_fmt 选择 profile（auto/yuv422p→hq，*10le→hqx，*444*→444），或把 pixFmts 限制为 hq 支持的集合。

### M-11 P2 · MXF 视频列表提供 VC-2，但 MXF muxer 不支持 VC-2
- 位置：`FFmpegService.cpp:1116-1124`（mxf 列表含 `vc2`）。
- 触发条件：容器 MXF + 编码器 VC-2。
- 根因：FFmpeg mxfenc 找不到 VC-2 的 essence container UL。
- 实测：`[mxf] track 0: could not find essence container ul, codec not currently supported in container`（退出 255）。
- 修复建议：从 mxf 列表移除 vc2（MOV/MKV 仍可用），或接入 `mxf_opatom` 并验证。

### M-12 P2 · ffmpegPath() 无条件信任设置里的自定义路径，失效后不会回退
- 位置：`FFmpegService.cpp:416-435`（`:426` `if (!configured.isEmpty()) return configured;`）。
- 触发条件：用户曾在设置页选择自定义 ffmpeg，之后该文件被移动/删除/权限变化；或手工编辑 yaml 写入错误路径。
- 根因：未检查 `QFileInfo(configured).isExecutable()`，也不回退到 bundled/PATH；此后 `probeMedia` 失败（所有文件被判非媒体）、`refreshVersion` 清空版本、编码全部失败。
- 修复建议：解析时校验存在且可执行；无效则回退到 bundled → PATH，并在设置页/日志中给出明确警告。

### M-13 P2 · probeMedia/isMediaFile/refreshVersion 在 GUI 线程同步等待子进程，批量拖入或切路径时界面冻结
- 位置：`FFmpegService.cpp:857-876`（`probeMedia` 内 `QProcess::waitForFinished(3000)`）；`:851`（未知扩展名在 `isMediaFile` 里再探一次）；`refreshVersion` 有 ~10 个同步 `waitForFinished`（`:462`、`:532-540`、`:633-651`、`:675-690`）；QML 调用点 `qml/pages/ConvertPage.qml:1072`（每个文件顺序 `probeMedia`）。
- 触发条件：一次拖入大量文件（每个 50–300 ms，异常文件 3 s），或磁盘/网络盘慢；或转码过程中在设置页切换 ffmpeg 路径。
- 根因：全部阻塞在 GUI 线程，事件循环无法更新进度/重绘；`refreshVersion` 的多个探针最长可累计十几秒。
- 修复建议：probe/refresh 移到 worker 线程（QProcess 异步 + 排队），批量探测并发受限并缓存（path+mtime），UI 显示忙碌态。

### ⚠️ [Round-3 复核：部分] M-14 P2 · 尺寸校验缺失：奇数裁剪/目标尺寸 + 显式 yuv420p 或硬编会失败；超大裁剪直接报错
- 位置：`FFmpegService.cpp:1773`（crop 原样拼入）、`:2354-2358`（`oddDim` 修正只对 `vaapiSmallFallback || isGifInput` 生效）。
- 触发条件：
  1. 裁剪框拖动或手输得到奇数宽高（如 1001×999），同时 pixFmt 选 `yuv420p`（UI 提供该选项）→ libx264 报 `width not divisible by 2`；
  2. 手输 crop 大于源尺寸（字段允许到 15360）→ `crop: Invalid too big or non positive size`。
- 根因：crop 没有按编码器/pix_fmt 约束对齐，也没有与源尺寸取 min；现有的偶数修正只覆盖 GIF/VAAPI 回退分支。
- 实测：`-vf crop=101:99 -c:v libx264 -pix_fmt yuv420p` 失败；`crop=4000:4000` 于 320×240 失败。
- 修复建议：构建过滤器前把 crop 钳制到源显示尺寸内，并按 pix_fmt/编码器要求向下对齐到偶数（必要时追加 `scale=trunc(iw/2)*2:trunc(ih/2)*2`）。

### M-15 P2 · AudioPreviewEngine：设备首选格式回退后强制 Int16，未再校验，可能永远起不来且无提示
- 位置：`src/services/AudioPreviewEngine.cpp:88-97`。
- 触发条件：默认输出设备不支持 48 kHz/2ch/Int16（常见于 PipeWire 以 F32LE 为 preferred format 的配置）。
- 根因：拿到 `dev.preferredFormat()` 后直接改 sampleFormat 为 Int16，没有再 `isFormatSupported`；`QAudioSink::start()` 返回 null 时只是静默 stop，用户感知为“实时混音没声音”。
- 修复建议：使用 `dev.preferredFormat()` 的原始 sampleFormat 驱动 ffmpeg（如 `-f f32le`）而不是强转 Int16；构造前再校验一次，失败时通过信号告知 UI。

### M-16 P2 · AudioPreviewEngine 的错误信号没有被 FFmpegService 连接，混音失败完全静默
- 位置：`src/services/AudioPreviewEngine.cpp:134`（`emit errorOccurred`）；`src/services/FFmpegService.cpp:317-319` 只连接了 `activeChanged`。
- 触发条件：ffmpeg 路径错误、滤镜参数被拒绝（如 loudnorm/aecho 版本差异）、解码器缺失、音频设备启动失败。
- 根因：错误信号悬空；`liveMixActive` 又会因 `stop()` 变为 false，UI 只看到“混音没开”，没有任何原因。
- 修复建议：连接 `errorOccurred`，转发到日志/状态并在 QML 显示 toast 或状态文案（可新增 `liveMixError` 信号）。

### M-17 P2 · AudioPreviewEngine 不处理 QAudioSink 状态变化，设备拔出/挂起时 active 永真、15 ms 定时器空转
- 位置：`src/services/AudioPreviewEngine.cpp:149-183`（只在 EOF 且 pending 为空且 `IdleState` 时 stop）；全文件没有 `stateChanged` 连接。
- 触发条件：播放混音过程中切换/拔出音频设备，或 sink 进入 Stopped/Suspended（设备错误）。
- 根因：sink 停止后 `bytesFree()` 不再增长，`m_pendingPcm` 永不排空，EOF 分支也不会 stop；`m_active` 一直为 true，pump 定时器 15 ms 持续空转，UI 的实时混音指示器卡住。
- 修复建议：连接 `QAudioSink::stateChanged`，在 `StoppedState` 时清理并 emit 错误/activeChanged；给 pump 增加“长时间无进展”超时保护。

### M-18 P2 · COPY 命令文本不是 shell 安全的等价命令（含命令注入/显示错误）
- 位置：`FFmpegService.cpp:3078-3088`（仅对含空格的参数加双引号，不转义 `"`、`$`、反引号、`\`）；QML 复制入口 `qml/pages/ConvertPage.qml:4309`。
- 触发条件：点击「复制命令」后粘贴到终端；或文件名/目录名含 `$(...)`、反引号、双引号。
- 根因：实际执行是 `QProcess` 参数列表（安全），但展示/复制的字符串用“含空格才加双引号”的朴素拼接。含引号的 `-vf scale='…'` 参数不会被包引号，粘贴后 shell 解析错误；含 `$(cmd)` 的文件名在双引号内仍会被命令替换。
- 修复建议：对每个参数做 POSIX shell 单引号转义（`'` → `'\''`），或把复制内容改为 JSON/`ffmpeg ...` 参数数组；至少不要提供“可直接粘贴执行”的错误文本。

---

## 三、P3（轻微、健壮性、可维护性相关缺陷）

### M-19 P3 · refreshVersion 失败早退时不清空能力缓存，切到坏 ffmpeg 后仍展示旧硬编器
- 位置：`FFmpegService.cpp:462-469`。
- 触发条件：设置页把 `ffmpeg-path` 改成无效路径（Loader 会调用 `refreshVersion`），`ffmpeg -version` 失败即 return。
- 根因：`m_availableEncoders/m_hwEncoders/m_availableHwApis/m_apv*` 的清理都在 `-version` 成功之后；早退时保留旧值且不 emit `hwEncodersChanged`。
- 修复建议：进入函数先清空/标记 unknown，再探测；失败时 emit 一次能力变化。

### M-20 P3 · filterAvailableCodecs 在能力缓存为空时退回“全量列表”，与“绝不展示未编译编码器”的约束相反
- 位置：`FFmpegService.cpp:1048-1051`。
- 触发条件：`-version` 成功但 `-encoders` 失败/超时（慢盘、被杀），或 ffmpeg 路径错误但 probe 通过其它二进制。
- 根因：空缓存被当作“不过滤”，UI 会提供本机不存在的编码器，用户编码必然失败。
- 修复建议：缓存为空时返回空列表+错误状态，或进入“未验证”模式在 UI 标注；能力探测失败应显式提示，而不是静默放行。

### M-21 P3 · APV Vulkan 探测与编码都使用 nv12，而 apv_vulkan 要求 yuv422p10le
- 位置：`FFmpegService.cpp:683`（APV 探测 `format=nv12,hwupload`）、`:2377`（buildTranscodeArgs 的 `_vulkan` 上传）。
- 触发条件：本机 FFmpeg 带 `apv_vulkan` 且用户尝试 APV 输出。
- 根因：当前 FFmpeg 的 APV 编码仅接受 4:2:2 10-bit；nv12 探测失败导致 `m_apvOutputAvailable` 永远为 false（APV 输出被整体隐藏），即使手工构造也编码失败。
- 实测（n9.1）：nv12 → `Unsupported sw_format nv12 for APV`（退出 234）；yuv422p10le → 退出 0。
- 修复建议：探测与编码统一改为 `format=yuv422p10le,hwupload`；同步修正 AGENTS.md/CODEC.md 中“APV 需要 nv12”的描述。
- 备注：现有 bundling 的 n8.1.3 若确实接受 nv12，需要按版本区分，但当前开发/测试机 n9.1 上该路径必然失败。

### ✅ [Round-3 复核：已修复] M-22 P3 · vc2 的 CRF 滑块是“假控件”：能力表允许 CRF，但参数构造器不为 vc2 发任何码控参数
- 位置：`FFmpegService.cpp:1560-1561`（vc2 落入默认 supportsCrf=true）与 `:2235-2270`（vc2 不在任何 `-crf/-qp/-b:v` 分支）。
- 触发条件：MOV/MKV/MXF + VC-2，调整 CRF 滑块。
- 根因：能力表与参数构造器不同步；vc2 没有 CRF 概念（基于 `-tolerance`），UI 却显示滑块。
- 修复建议：在 capability 里把 vc2 标记为 supportsCrf=false/supportsRateControl=false（或接 `-tolerance`），隐藏对应控件。

### M-23 P3 · 兼容代理/预览的 stderr 只在进程结束时读取，错误输出在 QProcess 内部无界缓冲
- 位置：`FFmpegService.cpp:2844-2868`（proxy 只连 stdout）+ `:2911`（结束时一次性 `readAllStandardError`）；preview 同理 `:2944-2968`。
- 触发条件：损坏/截断的输入，`-loglevel error` 逐帧刷错误直到进程结束。
- 根因：运行期不消费 stderr；错误文本也会延迟到结束后才给出。
- 修复建议：连接 `readyReadStandardError` 持续读取并做环形缓冲（仅保留最后 N KB），同时用该缓冲生成失败原因。

### M-24 P3 · buildBatchFramesArgs 的 prefix 未净化（`%` / 路径分隔符 / `..`）
- 位置：`FFmpegService.cpp:3040-3042`（`prefix` 直接进入 image2 模板 `%1_%04d.%2`）。
- 触发条件：用户在抽帧前缀里输入 `%02d`、`a/b`、`../evil`。
- 根因：文件名模板拼接没有替换/拒绝 `%` 与路径分隔符；`%` 会被 image2 当作格式说明符，`../` 可把序列写到目标目录之外（自伤型）。
- 修复建议：清洗 prefix（仅允许安全字符，替换 `%`），并用 `QDir::cleanPath` 校验最终路径仍在 outputDir 下。

### M-25 P3 · appendLog 的 64KB 截断按字节切，可能切断多字节 UTF-8
- 位置：`FFmpegService.cpp:3230-3235`（`m_logs = m_logs.right(49152)`）。
- 触发条件：日志超过 64KB 且截断点落在中文/emoji 的 UTF-8 字节序列中间。
- 根因：`QString::right()` 按 UTF-16 code unit 截断，阈值判断按字符数却又可能落在代理对中间；显示层得到损坏字符。
- 修复建议：截断前从边界向后找合法码点起始位置，或按行截断。

### M-26 P3 · 未探测 `subtitles` 滤镜（libass）是否存在，burn 模式在无 libass 的 FFmpeg 构建上必然失败
- 位置：`FFmpegService.cpp:2365-2374`（burn 过滤器无条件拼入）；能力探测只验证了容器→字幕编码器映射（`:1008-1010`），没有验证滤镜。
- 触发条件：使用未 `--enable-libass` 的发行版/自编译 FFmpeg，选择 burn 模式，或软字幕不支持的容器自动回退到 burn。
- 根因：`subtitles` 滤镜依赖 libass；缺失时错误只会在编码启动后以 `No such filter` 出现。
- 修复建议：refreshVersion 时解析 `ffmpeg -filters` 缓存 `subtitles` 可用性，UI 禁用 burn 或提示；sidecar 作为无 libass 时的兜底。

### M-27 P3 · 画面预览与导出的特效不一致（着色器顺序/近似算法）
- 位置：`shaders/video_fx.frag:47-93`（blur→sharpen→eq→preset；cool/warm 用简单 mid mask 近似）与 `FFmpegService.cpp:1817-1846`（导出顺序 eq→preset→blur→sharpen；cool/warm 用 colorbalance，sharpen 用 unsharp 5×5）。
- 触发条件：同时启用亮度/对比度/饱和度 + 模糊/锐化 + cool/warm/sepia 预设，对比预览与成片。
- 根因：预览用 13-tap 近似高斯 + 4 邻域 unsharp，导出用 gblur/unsharp 5×5；处理顺序与 colorbalance 的阴影/中间调/高光模型也不同。注释“matching FFmpeg exactly”不成立。
- 修复建议：至少统一处理顺序与 cool/warm 的数学；在无法完全一致时把预览标为“近似”，或用导出首帧做一次真实预览。

### M-28 P3 · activeHwApi 把 "none" 当 "auto"
- 位置：`FFmpegService.cpp:708-716`（`pref != "none"` 才采用，随后直接走自动优先级）。
- 触发条件：配置文件/未来 UI 写入 `ffmpeg/hwaccel: none`（当前 SettingsPage 只提供 auto+已探测 API，但 YAML 可手改）。
- 根因：`none` 语义被当作“未设置”，会重新启用硬件 API；与用户/配置表达相反。
- 修复建议：`pref == "none"` 直接返回空，并让 `applyPlaybackHwDecode` 走软件解码。

---

## 四、可维护性建议（不计入缺陷）

1. **死代码/第二套任务执行路径**：`startTask()`（`FFmpegService.cpp:3120`）、`cancelTask()`（`:3156`）、`running/progress/status/logs` 属性与 `onProcess*` 槽在 QML 和 TaskQueueManager 中都没有调用者（队列用自己的 QProcess）。建议删除或明确标注为测试/未来 API，否则容易误用“terminate-only 取消”等旧语义。
2. **`suggestOutputPath()`（`:3091`）无调用方**（QML 用 `sysfetch.suggestOutputPath`），与后者形成双份实现，行为可能漂移。
3. **`refreshVersion()` 重复执行两次 `ffmpeg -encoders`**（`:532-540` 用于 probe 预过滤，`:633-651` 用于能力缓存），可合并为一次；`probeEncoder` 的预过滤依赖 1.5 s 超时的结果，慢启动机器会误判“无硬编”。
4. **字幕/滤镜字符串拼接集中在匿名 namespace**（`softSubtitleCodecFor`/`escapeSubtitleFilterPath`/`subtitleBurnFilter` 与 `buildVideoFilters` 分离），建议抽成可单测的 `FilterGraph` 辅助类，避免“同一路径转义规则”散落多处。
5. **QML 中两处重复的 ShaderEffect 代码块**（主视频 `ConvertPage.qml:2015-2030` 与海报 `:2045-2060` 附近）参数完全一致，建议抽成组件（Repeater/自定义类型），避免今后改一个漏一个。

---

## 五、模块结构摘要

### 数据流
- **探测**：`ConvertPage.qml` 拖放/选择文件 → `ffmpeg.isMediaFile()`（已知扩展名直接判断；未知扩展名调用 `probeMedia()`）→ `probeMedia()` 启动 `ffprobe -print_format json -show_format -show_streams`，解析 duration/分辨率/旋转矩阵/`avg_frame_rate`/音轨信息，返回 `valid/hasVideo/hasAudio/displayWidth/displayHeight` 等；`FFmpegService` 用 `m_apvInputAvailable/m_apvOutputAvailable` 做 APV 门控。
- **能力**：`Loader.cpp` 启动时调用 `refreshVersion()` → 识别 GPU 厂商（Windows DXGI / Linux `/sys/class/drm` / macOS Apple）→ 读 `-hwaccels`/`-encoders`/`-decoders` → 对 AMF/QSV/NVENC/VAAPI 候选做真实空编码 → 缓存 `m_availableEncoders`、`m_hwEncoders`、`m_availableHwApis`；QML 通过 `compatibleVideoCodecs/compatibleAudioCodecs/encoderPresets/videoCodecCapabilities` 拿到过滤后的选项。
- **构建参数**：QML 组装 `opts` → `buildTranscodeArgs()`（容器/编码器/裁剪旋转/缩放/色彩/音频滤镜/字幕/HLS/额外参数）→ `TaskQueueManager::enqueueFFmpegTask()` → TaskQueueManager 用独立 `QProcess` 执行（`-progress pipe:1 -nostats`），进度/日志在队列内解析。
- **预览旁路**：`prepareCompatProxy()`（小众格式 → 首帧海报 + 960p ultrafast 代理）、`renderPreviewClip()`（反向音视频短片段）、`AudioPreviewEngine`（`ffmpeg -re … -f s16le pipe:1` → `QAudioSink`，避开修改主 MediaPlayer）三条独立 QProcess 通道。
- **渲染**：`VideoOutput` 常开 bounded layer + `video_fx.frag`（std140 uniform block：`qt_Matrix/qt_Opacity/uBrightness/uContrast/uSaturation/uFilterMode/uBlur/uSharpen/uTexelSize` + `source` sampler）；QML 按同序声明 real/size 属性，UI 的 flip/zoom 在外层、rotate 在内层，与 FFmpeg `crop→transpose→hflip/vflip` 对齐。

### 关键 API
`refreshVersion()`, `ffmpegPath()/ffprobePath()`, `probeMedia()`, `compatibleVideoCodecs()/compatibleAudioCodecs()`, `videoCodecCapabilities()/audioCodecCapabilities()`, `canStreamCopy()`, `buildTranscodeArgs()/buildExtractFrameArgs()/buildBatchFramesArgs()/buildGifArgs()`, `formatCommand()`, `prepareCompatProxy()/cancelCompatProxy()`, `renderPreviewClip()/cancelPreview()`, `startLiveMixAudio()/stopLiveMixAudio()/setLiveMixVolume()`, `softSubtitleSupported()/writeSubtitleSidecar()`, `formatTime()/suggestOutputPath()`。

### 与任务队列/线程的关系
- `FFmpegService` 的可变状态（能力缓存、代理/预览/进程指针、日志、进度）全部在 GUI 线程读写；`TaskQueueManager` 只从 GUI 线程调用 `ffmpegPath()/formatCommand()`，不存在共享状态数据竞争。
- 真正的并发风险不是竞态而是**阻塞**：`probeMedia`/`refreshVersion` 的同步 `waitForFinished` 会卡住事件循环，导致多任务队列的进度/日志刷新停摆（见 M-13）。
