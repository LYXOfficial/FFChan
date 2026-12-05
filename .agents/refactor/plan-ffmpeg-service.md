# FFmpegService 行为不变拆解规划

> 仓库：`/media/Coding/FFChan`（C++23 + Qt 6）
> 基线：`30bd329`（2026-12-05）。工作区已有其他未提交改动；本次只新增本文件，未修改任何源码。
> 对象：`src/services/FFmpegService.cpp`（4611 行）与 `src/services/FFmpegService.h`（238 行）。
> 约束：只做结构迁移，公开 API 与可观察行为（参数顺序、字符串、数值格式、信号顺序、进程超时）100% 不变。
> 本规划阶段未执行构建与测试（按只读要求）；第 6 节给出落地时的验证命令。

**结论先行**：把 4611 行拆成 1 个 facade（`FFmpegService.cpp`，约 330 行）+ 27 个新文件；除 `buildTranscodeArgs` 需要“抽内聚块 + 内部 context”外，其余全部是类方法定义移动或纯 helper/静态表提升。16 个 Q_PROPERTY、51 个 Q_INVOKABLE、15 个 signal 的签名全部冻结；最大目标文件 `FfmpegSubtitles.cpp` 约 540 行，全部 <600。

---

## 1. 逐块文件结构（真实行号）

### 1.1 文件头与匿名 namespace（1–638）

| 行范围 | 块 / 符号 | 类型 | 一句话职责 |
|---|---|---|---|
| 1–33 | includes | 头文件 | 引入 Qt、AppPaths、AudioPreviewEngine、Settings；按平台引入 `<windows.h>/<dxgi.h>` 或 `<signal.h>`。 |
| 37–638 | `namespace { ... }` | 匿名 namespace | 全部无外部链接的纯工具、静态表与 OS 小工具。 |
| 41–52 | `softSubtitleCodecFor` | 纯函数 | 容器 → 软字幕编码器（mov_text/srt/webvtt），无可用编码器返回空。 |
| 57–76 | `containerSoftwareVideoCodec` | 纯函数 | 烧录强制重编码时按容器选软件视频编码器（WebM→VP9、OGV→Theora 等）。 |
| 86–91 | `escapeSubtitleFilterPath` | 纯函数 | 为 `subtitles` 滤镜转义 `\` 与 `:`；单引号另行 staging。 |
| 100–151 | `assColorFromString` | 纯函数 | CSS/ASS/颜色名 → ASS `&HAABBGGRR`。 |
| 153–156 | `assColorFromVariant` | 纯函数 | 带 fallback 的颜色解析。 |
| 161–169 | `sanitizeForceStyleValue` | 纯函数 | 将 force_style 中的逗号/引号/控制字符折叠为空格。 |
| 171–181 | `defaultSubtitleFontForLanguage` | 纯函数 | 按语言给 CJK/DejaVu 默认字体。 |
| 186–252 | `subtitleForceStyle` | 纯函数 | 生成单轨完整 `force_style` 体（主/副轨 MarginV 堆叠）。 |
| 254–261 | `subtitleBurnFilter` | 纯函数 | 生成 `subtitles=filename='…':si=N:force_style='…'`。 |
| 266–289 | `sanitizeBatchPrefix` | 纯函数 | 批量抽帧前缀消毒（`%`、分隔符、`..`、控制字符）。 |
| 294–318 | `shellQuotePosix` | 纯函数 | POSIX 单引号转义。 |
| 325–341 | `shellQuoteWindows` | 纯函数 | cmd.exe 双引号转义（无 POSIX 单引号）。 |
| 343–349 | `shellQuoteArgument` | 纯函数 + `#ifdef` | 按平台分派上面两个实现；仅用于命令展示。 |
| 354–361 | `pixFmtNeedsEvenDimensions` | 纯函数 + 静态表 | 该像素格式是否拒绝奇数尺寸。 |
| 366–370 | `hwEncoderNeedsEvenDimensions` | 纯函数 | NVENC/QSV/AMF/VideoToolbox/Vulkan 硬编是否要求偶数尺寸。 |
| 375–386 | `codecAutoPixFmtNeedsEven` | 纯函数 + 静态表 | 自动像素格式为 YUV 子采样、因而拒绝奇数的软件编码器集合。 |
| 388–394 | `makeOption` | 纯函数 | 生成 `{id,label,uncommon=false}` 选项 map。 |
| 398–402 | `makeUncommonOption` | 纯函数 | 生成带 `uncommon=true` 的选项。 |
| 404–413 | `parseRationalFps` | 纯函数 | `30000/1001` 或小数 → double。 |
| 415–423 | `sanitizeScaleAlgo` | 纯函数 | UI 缩放算法名归一化/白名单，默认 lanczos。 |
| 431–439 | `isRetroVideoCodec` | 纯函数 + 静态表 | 复古视频编码器集合。 |
| 443–449 | `isRetroFixedRateVideo` | 纯函数 + 静态表 | 无 CRF/可用目标码率的固定量化编码器。 |
| 452–457 | `isRetroBitrateOnlyVideo` | 纯函数 + 静态表 | 只接受目标码率的老编码器。 |
| 459–465 | `struct RetroVideoTune` | 数据结构 | 复古编码器的 opts/pixFmt/fps/filters/forcePixFmt 修正结果。 |
| 469–619 | `tuneRetroVideo` | 纯函数 | 按编码器修正尺寸/帧率/像素格式并生成 scale 滤镜。 |
| 621–636 | `isProcessAlive` | 纯函数 + `#ifdef` | Windows `OpenProcess` / POSIX `kill(pid,0)` 判活，用于清理陈旧临时文件。 |

### 1.2 生命周期、路径、临时文件（640–880）

| 行范围 | 方法 | 职责 |
|---|---|---|
| 640–651 | 构造函数 | 创建 `AudioPreviewEngine`、转发其 `activeChanged`/`errorOccurred`、启动时清陈旧临时文件。 |
| 653–667 | 析构函数 | 终止主进程、停混音/代理/预览、删除烧录字幕副本、清临时文件。 |
| 669 | `liveMixActive()` | 返回音频引擎是否 active。 |
| 671–681 | `cleanupTempFiles()` | 删除 `m_tempFiles` 中仍存在的文件，失败的保留。 |
| 683–715 | `cleanupStaleTempFiles()` | 扫 `QDir::temp()` 的 `ffchan_{compat,poster,preview,sub}_*`，按 PID 判活/旧文件 1 小时清理。 |
| 717–750 | `bundledFfmpegPath()` | 依次查 app-dir 的 `ffmpeg/`、app-dir、`bin/`、`ffmpeg/bin/`、AppImage 目录。 |
| 752–780 | `stageBurnSubtitle()` | 对含单引号/换行的字幕复制到中性临时路径并缓存。 |
| 782–823 | `validatedConfiguredFfmpeg()` | 校验设置里的 FFmpeg 路径（存在/可执行/`-version`），按 path+size+mtime 缓存。 |
| 825–842 | `ffmpegPath()` | 内置优先 → 校验后的设置路径 → `PATH`。 |
| 844–868 | `ffprobePath()` | 从 FFmpeg 同目录找 ffprobe，回退内置目录与 `PATH`。 |
| 870–881 | `clearCapabilityCache()` | 清空能力缓存，仅在确实有变化时发 `hwEncodersChanged()`。 |

### 1.3 版本/GPU/硬件能力探测（883–1256）

| 行范围 | 方法 | 职责 |
|---|---|---|
| 883–1151 | `refreshVersion()` | 探测版本、GPU 厂商、hwaccels、编码器/解码器、APV、libass、硬编候选并写缓存、发信号。 |
| 883–902 | 版本段 | `ffmpeg -version`；失败清版本+能力缓存，成功首行写入 `m_ffmpegVersion`。 |
| 904–950 | GPU 厂商段 | macOS Apple；Windows DXGI `CreateDXGIFactory1` 过滤软件渲染器；Linux `/sys/class/drm/card*/device/vendor`。 |
| 952–968 | hwaccels/encoders 查询段 | 各跑一次 `-hide_banner -hwaccels` / `-encoders`（1500 ms）。 |
| 970–1041 | 候选列表段 | 按平台/厂商生成候选硬编器；Linux 还需 VA-API 设备存在、hwaccels 含 vaapi/cuda/qsv/amf。 |
| 1043–1070 | 实测与 API 列表段 | 对候选逐个空编码探测；仅保留实测成功的 API（Windows 另有 d3d11va）。 |
| 1072–1127 | 编码器缓存与 APV 段 | 再跑 `-encoders` 存 `m_availableEncoders`；`-decoders` 判 APV 输入；`apv_vulkan` 空编码判 APV 输出。 |
| 1129–1146 | libass 段 | `-filters` 中找 `subtitles` 过滤器。 |
| 1148–1151 | 收尾段 | 写 `m_availableHwApis`/`m_hwEncoders`，发 `hwEncodersChanged()`。 |
| 1153–1171 | `hwAccelModes()` | 把可用 API 映射为 `{id,label}` 选项（auto 永远第一）。 |
| 1173–1191 | `activeHwApi()` | 设置 `ffmpeg/hwaccel` 优先；`none` 显式禁用；否则按固定优先级 auto 选。 |
| 1193–1212 | `applyPlaybackHwDecode()` | 设/清 `QT_FFMPEG_DECODING_HW_DEVICE_TYPES`（Windows AMF→d3d11va,dxva2）。 |
| 1214–1256 | `resolveHwEncoder()` | 软件编码器家族 + API 后缀 → 已探测到的硬编器，否则原样返回。 |

### 1.4 输入分类与媒体探测（1258–1465）

| 行范围 | 方法 | 职责 |
|---|---|---|
| 1258–1268 | `isImageFile()` | 图片扩展名白名单（含 gif）。 |
| 1270–1289 | `isDocumentFile()` | 文档/办公/PDF/文本扩展名白名单。 |
| 1291–1295 | `isSubtitleFile()` | srt/ass/ssa/vtt/sub/webvtt。 |
| 1297–1337 | `isMediaFile()` | 先排除图片/文档/字幕；媒体扩展名白名单；`.apv` 看 APV 输入能力；未知扩展名回退 `probeMedia` 判音频/多帧视频。 |
| 1339–1465 | `probeMedia()` | 跑 ffprobe JSON，解析 format/streams、时长回退（stream/tags/nb_frames）、旋转元数据、首视频/首音频字段；APV 输入不可用时使结果 invalid。 |

### 1.5 容器能力与字幕（1467–2016）

| 行范围 | 方法 / 块 | 职责 |
|---|---|---|
| 1467–1490 | `availableContainers()` | 固定容器顺序；缺 `libopencore_amrnb` 时移除 amr；APV 可用时追加 apv。 |
| 1492–1494 | `softSubtitleSupported()` | 查 `softSubtitleCodecFor` 是否非空。 |
| 1496–1506 | `isUncommonContainer()` | 非主流容器集合（大小写不敏感）。 |
| 1508–1582 | 匿名 namespace | 字幕文本解析工具。 |
| 1511–1524 | `parseSubtitleTimestamp` | `[HH:]MM:SS[,.]mmm` → 秒。 |
| 1528–1538 | `stripSubtitleMarkup` | 去 ASS override 块与简单 HTML 标签，反转义实体。 |
| 1542–1580 | `parseSubtitleCueText` | 解析 SRT/WebVTT → `{start,end,text}` 列表，带上限。 |
| 1584–1617 | `probeSubtitleStreams()` | ffprobe 字幕流 → 相对索引/绝对索引/codec/language/title/default/forced。 |
| 1619–1694 | 匿名 namespace `mapSubtitleLanguageToken` | 语言名/ISO 639-2/BCP47/中文别名 → 639-2；可选短码映射。 |
| 1696–1704 | `normalizeSubtitleLanguageCode()` | 先映射，失败则回退小写原值。 |
| 1706–1767 | `detectSubtitleLanguageFromPath()` | 从 `[CHS]`/`(eng)`/文件名尾 token/`zh-CN` 复合 token 猜语言。 |
| 1769–1813 | `subtitleCues()` | SRT/VTT 直接读文件解析（UTF-8，≤8 MiB）；其余走 ffmpeg 抽 SRT 再解析。 |
| 1815–1991 | `planSubtitleTracks()` | 归一化 `subtitleTracks` 与旧单字幕键，解析每轨 mode/reason，执行主/副烧录上限与 HLS 单软轨限制。 |
| 1993–2016 | `resolveSubtitlePlan()` | `planSubtitleTracks` + 去重 reason token 列表。 |

### 1.6 能力矩阵、参数元数据与校验（2018–2885）

| 行范围 | 方法 | 职责 |
|---|---|---|
| 2018–2070 | `codecSpecConstraints()` | 固定格式编码器约束（H.261/H.263/DV/AMV/SVQ/RealVideo/MPEG/DNxHD/MXF 音频）。 |
| 2072–2207 | `validateCombinationItems()` | 结构化组合校验：字幕计划错误、MXF+VC2、M1V 音频、AMV、H.261/H.263/H.263+、DNxHD 像素格式、APV 输出可用性；按 message 去重保序。 |
| 2209–2216 | `validateCombination()` | 把 items 的 message 用 `"; "` 拼接。 |
| 2218–2226 | `isAudioOnlyContainer()` | 纯音频容器白名单。 |
| 2228–2246 | `filterAvailableCodecs()` | 用本机编码器缓存过滤选项；缓存为空时只保留 copy/none/空 id。 |
| 2248–2422 | `compatibleVideoCodecs()` | 按容器给视频编码器选项；插入硬编器；APV/复古/无损选项；最后过滤。 |
| 2424–2575 | `compatibleAudioCodecs()` | 按容器给音频编码器选项；MP4/AVI/MP2 的 uncommon 标记；最后过滤。 |
| 2577–2615 | `encoderPresets()` | 按编码器给预设列表（x264/x265、NVENC、QSV、AMF、SVT-AV1、AOM、rav1e、VP9、vvenc）。 |
| 2617 | `cpuCoreCount()` | `max(1, idealThreadCount())`。 |
| 2619–2737 | `videoCodecCapabilities()` | 码控能力、CRF 标签/范围、像素格式列表、并行模式。 |
| 2739–2766 | `audioCodecCapabilities()` | 无损/固定码率、VBR、压缩级别、Opus/AAC、MP2 最大码率。 |
| 2768–2874 | `canStreamCopy()` | 容器 × 源编码器（视频/音频）的 copy 白名单。 |
| 2876–2885 | `scalingAlgorithms()` | 缩放算法选项表。 |

### 1.7 滤镜构建（2887–3126）

| 行范围 | 方法 / 子块 | 职责 |
|---|---|---|
| 2887–3006 | `buildVideoFilters()` | 生成视频滤镜链。 |
| 2890–2897 | 裁剪 | `crop=w:h:x:y`。 |
| 2899–2910 | 旋转/翻转 | transpose/hflip/vflip。 |
| 2912–2936 | 缩放/宽高比 | 预览 640 宽；正式 stretch/crop/pad/scale。 |
| 2938–2949 | 色彩 EQ | brightness/contrast/saturation。 |
| 2952–2982 | 预设/模糊/锐化 | grayscale/sepia/invert/cool/warm、box/avg/gblur、unsharp。 |
| 2984–2999 | 反向 | trim+setpts+reverse（预览用短时长）。 |
| 3001–3003 | VA-API 上传 | `format=nv12,hwupload`。 |
| 3008–3126 | `buildAudioFilters()` | 生成音频滤镜链。 |
| 3012–3028 | 5 段 EQ | bass/equalizer×3/treble。 |
| 3030–3045 | 压缩器 | acompressor（dB→线性）。 |
| 3047–3084 | 混响 | room/hall/plate/cathedral/custom 的多级 aecho。 |
| 3086–3092 | 音量 | `volume=0` 或 `volume=<dB>dB`。 |
| 3094–3099 | 限制器 | alimiter。 |
| 3101–3105 | 响度 | loudnorm。 |
| 3107–3123 | 反向音频 | atrim+asetpts+areverse。 |

### 1.8 转码命令（3128–3896，单函数 769 行，最需拆）

| 行范围 | 子块 | 职责 |
|---|---|---|
| 3128–3173 | 选项解码与保流标志 | input/output/container/codecs/trim、keepVideo/keepAudio、音频源合成视频、GIF 输入、旧硬件开关。 |
| 3175–3253 | 硬件编码解析与 VA-API 小尺寸回退 | `activeHwApi`/`resolveHwEncoder`、burn+copy 回退容器编码器、VA-API <128px 回退软件。 |
| 3255–3341 | 设备参数、输入、映射 | VAAPI/Vulkan/hwaccel 设备参数、loop/ss/-i、合成 lavfi 输入、外挂字幕输入、trim、map、`-sn`。 |
| 3343–3680 | 视频参数 | 复古编码器 tune、无损/固定码率、线程/并行、码控、preset、crop 钳制、滤镜链、帧率、像素格式。 |
| 3682–3814 | 音频参数 | libgsm→libgsm_ms、AMR 固定参数、无损/固定码率、VBR、FLAC/WavPack 压缩、Opus/AAC 参数、采样率/声道钳制、音频滤镜。 |
| 3816–3839 | 软字幕元数据 | `-c:s`、language/title metadata、default/forced disposition（总是写）。 |
| 3841–3887 | 容器标志与 HLS | faststart、strip metadata、rmvb 的 `-f rm`、HLS 时间/列表/fMP4/segment 模板/master playlist/force_key_frames。 |
| 3889–3895 | 额外参数与输出 | `extraArgs`（`QProcess::splitCommand`）+ 最终输出路径。 |

### 1.9 实时混音、兼容代理、预览片段（3898–4321）

| 行范围 | 方法 | 职责 |
|---|---|---|
| 3898–3911 | `startLiveMixAudio()` | 禁用 reverseAudio 后构建音频滤镜，交给 `AudioPreviewEngine` 流式播放。 |
| 3913–3917 | `stopLiveMixAudio()` | 停音频引擎。 |
| 3919–3923 | `setLiveMixVolume()` | 设音频引擎音量。 |
| 3925–3992 | `needsCompatProxy()` | 按扩展名/编码器/像素格式判断 Qt MediaPlayer 是否需要代理；无成员访问。 |
| 3994–4023 | `cancelCompatProxy()` | 断开并终止 poster/proxy QProcess、清缓冲、复位 busy/progress 并发信号。 |
| 4025–4196 | `prepareCompatProxy()` | 抽 poster 首帧；已 H.264/yuv420p 则 `-c:v copy` 重封装，否则 ultrafast 960p 转码；进度/错误/失败启动处理。 |
| 4198–4213 | `cancelPreview()` | 终止预览进程、清 stderr、复位 busy。 |
| 4215–4321 | `renderPreviewClip()` | 渲染 1–15 s 短预览（视频 H.264/AAC 或音频 WAV），带滤镜；处理 finished/FailedToStart。 |

### 1.10 抽帧、GIF、命令格式化（4323–4466）

| 行范围 | 方法 | 职责 |
|---|---|---|
| 4323–4352 | `buildExtractFrameArgs()` | 单帧抽图；按 webp/jpg 处理质量参数。 |
| 4354–4399 | `buildBatchFramesArgs()` | 批量抽帧；fps/scale 滤镜、扩展名与前缀消毒、路径逃逸校验。 |
| 4401–4427 | `buildGifArgs()` | GIF：fps/scale + palettegen/paletteuse。 |
| 4429–4439 | `formatCommand()` | `ffmpegPath + 每个参数` 的 shell 可粘贴展示。 |
| 4441–4448 | `suggestOutputPath()` | 输入同目录的 `base+suffix.ext`。 |
| 4450–4466 | `formatTime()` | `HH:MM:SS.d` / `MM:SS.d`。 |

### 1.11 任务执行、进度、日志（4468–4609）

| 行范围 | 方法 | 职责 |
|---|---|---|
| 4468–4498 | `startTask()` | 创建主 QProcess、接四个槽、加 `-progress pipe:1 -nostats`、打印命令、启动。 |
| 4500–4505 | `cancelTask()` | 标记取消并 `terminate()`（不是 kill）。 |
| 4507–4512 | `clearLogs()` | 清日志并发 `logsChanged()`。 |
| 4514–4525 | `onReadyReadStandardOutput()` | 按行切 stdout，调用 `parseProgressLine`。 |
| 4527–4533 | `onReadyReadStandardError()` | stderr 直接追加日志。 |
| 4535–4550 | `onProcessFinished()` | 正常结束/取消/失败 → status + `taskFinished`；成功时进度 1.0。 |
| 4552–4561 | `onProcessError()` | 取消引发的 Crashed 忽略；否则记录错误、failed、`taskFinished(false)`。 |
| 4563–4568 | `setRunning()` | 去重后发 `runningChanged`。 |
| 4570–4576 | `setProgress()` | 夹到 [0,1]、模糊比较去重。 |
| 4578–4583 | `setStatus()` | 去重后发 `statusChanged`。 |
| 4585–4597 | `appendLog()` | 追加日志；>65536 截到末 49152，去掉切断产生的孤立低代理项。 |
| 4599–4609 | `parseProgressLine()` | `out_time_us=` 换算进度，`progress=end` 置 1。 |

---

## 2. 无状态工具簇、静态表簇与依赖

### 2.1 无状态工具函数簇（最适合独立 .cpp/.h）

| 簇 | 行范围 | 代表符号 | 对类私有成员 / QSettings / 实例的依赖 |
|---|---|---|---|
| 字幕样式 | 41–52、86–261 | `softSubtitleCodecFor`、`escapeSubtitleFilterPath`、`assColor*`、`subtitleForceStyle`、`subtitleBurnFilter` | 无。只用函数内静态 `QMap`（104–110）与正则。 |
| 容器编码器映射 | 57–76 | `containerSoftwareVideoCodec` | 无。 |
| shell/批量/缩放/像素格式 | 266–423 | `sanitizeBatchPrefix`、`shellQuote*`、`pixFmtNeedsEvenDimensions`、`hwEncoderNeedsEvenDimensions`、`codecAutoPixFmtNeedsEven`、`makeOption*`、`parseRationalFps`、`sanitizeScaleAlgo` | 无；`shellQuoteArgument` 仅 `#ifdef Q_OS_WIN`。 |
| 复古编码器 | 431–619 | `isRetroVideoCodec`、`isRetroFixedRateVideo`、`isRetroBitrateOnlyVideo`、`tuneRetroVideo` | 无。 |
| 进程判活 | 621–636 | `isProcessAlive` | 无；仅 OS API。 |
| 字幕文本/语言 | 1511–1580、1621–1692 | `parseSubtitleTimestamp`、`stripSubtitleMarkup`、`parseSubtitleCueText`、`mapSubtitleLanguageToken` | 无；函数内静态 `QHash`（1628–1670、1678–1690）。 |
| 扩展名分类 | 1258–1295 | `isImageFile`、`isDocumentFile`、`isSubtitleFile` | 无；`isMediaFile`（1297–1337）例外，依赖 `m_apvInputAvailable` 与 `probeMedia`。 |
| 纯参数构建 | 2887–3126、4323–4352、4354–4399、4401–4427、4450–4466 | `buildVideoFilters`、`buildAudioFilters`、`buildExtractFrameArgs`、`buildBatchFramesArgs`、`buildGifArgs`、`formatTime` | 无。`formatCommand`（4429）依赖 `ffmpegPath()`。 |
| 兼容代理判定 | 3925–3992 | `needsCompatProxy` | **零成员访问**，只读 `info`；可降为自由函数，成员签名保留为转发。 |
| 能力元数据 | 2018–2070、2577–2615、2619–2766、2768–2874、2876–2885 | `codecSpecConstraints`、`encoderPresets`、`videoCodecCapabilities`、`audioCodecCapabilities`、`canStreamCopy`、`scalingAlgorithms`、`cpuCoreCount` | 无。 |
| 容器判定 | 1492–1506、2218–2226 | `softSubtitleSupported`、`isUncommonContainer`、`isAudioOnlyContainer` | 无。 |

### 2.2 静态数据表簇

| 表 | 行范围 | 当前作用域 | 谁在用 | 建议 |
|---|---|---|---|---|
| ASS 颜色名 `named` | 104–110 | `assColorFromString` 内 `static` | 仅字幕样式 | 留在 `FfmpegSubtitleStyle.cpp`。 |
| 偶数尺寸像素格式 `evenOnly` | 355–359 | 函数内 `static QSet` | 仅视频参数 | 提升到 `FfmpegTables`。 |
| 自动偶数尺寸编码器 `codecs` | 376–384 | 函数内 `static QSet` | 仅视频参数 | 提升到 `FfmpegTables`。 |
| POSIX/Windows 安全字符 `safe` | 297–298、328 | 函数内 `static QString` | 仅 shell quote | 留在 `FfmpegUtils.cpp`。 |
| 复古视频编码器 | 432–437 | 函数内 `static QStringList` | 复古 tune + 视频参数 | 提升到 `FfmpegTables`。 |
| 固定码率复古编码器 | 444–447 | 同上 | 同上 | 提升。 |
| 仅目标码率复古编码器 | 453–455 | 同上 | 同上 | 提升。 |
| 非主流容器 | 1497–1504 | 函数内 `static QSet` | 仅容器能力 | 提升到 `FfmpegTables`。 |
| 语言精确映射 `exactMap` | 1628–1670 | 函数内 `static QHash` | 仅字幕语言 | 留在 `FfmpegSubtitles.cpp`，避免头文件膨胀。 |
| 语言短码 `shortMap` | 1678–1690 | 同上 | 同上 | 同上。 |
| 图片扩展名 | 1259–1266 | 函数内 `static QStringList` | 仅输入分类 | 提升到 `FfmpegTables`。 |
| 文档扩展名 | 1271–1287 | 同上 | 同上 | 提升。 |
| 字幕扩展名 | 1292–1293 | 同上 | 同上 | 提升。 |
| 媒体扩展名 | 1309–1326 | 同上 | 同上 | 提升。 |
| 纯音频容器 | 2219–2224 | 函数内 `static QStringList` | `isAudioOnlyContainer`；多处调用方法而非表 | 提升。 |
| 输出容器基础列表 | 1468–1479 | 方法内局部 `QStringList` | 仅 `availableContainers` | 提升。 |
| 硬件 API 优先级 | 1183–1185 | 函数内 `static QStringList` | 仅 `activeHwApi` | 提升。 |
| vvenc/rav1e/NVENC/QSV/SVT/AOM/VP 预设映射 | 3480–3483、3486–3487、3493–3494、3498–3501、3519–3520、3523–3524、3527–3528 | `buildTranscodeArgs` 内 `static QMap` | 仅视频参数 | 留在 `FfmpegVideoArgs.cpp`（算法局部、单消费者）。 |
| MP2/Speex/DCA/Nelly 采样率 | 3761、3768、3775、3786 | `buildTranscodeArgs` 内 `static QList` | 仅音频参数 | 留在 `FfmpegAudioArgs.cpp`。 |
| 代理容器/编码器 | 3931–3943、3949–3951、3964–3986 | 函数内 `static QStringList` | 仅 `needsCompatProxy` | 提升到 `FfmpegTables`。 |
| 清理正则 | 695–696 | 函数内 `static QRegularExpression` | 仅清理 | 留在 `FfmpegCapabilityProbe.cpp` 或主文件。 |
| 字幕解析正则 | 1529–1530、1712、1722、1735 | 函数内 `static` | 仅字幕 | 留在 `FfmpegSubtitles.cpp`。 |

> 像素格式表分两类：`evenOnly`/`autoEvenCodecs`（355–384）提升到 `FfmpegTables`；`videoCodecCapabilities()` 内的 `pixFmts` 分支（2675–2723）与编码器语义强耦合，随函数留在 `FfmpegCodecMeta.cpp`，不要强行数据化。硬件候选列表（1007–1036）与 `#ifdef`/厂商判断交织，保留在 `FfmpegCapabilityProbe.cpp`；只有 `hwApiPriority`（1183–1185）提升。

**跨 TU 共享判定**：严格说，以上大多数表只有一个消费 TU。把它们集中到 `FfmpegTables` 的主要收益是“数据可盘点、后续不重复”，不是链接需要。因此本方案建议：
1. 先把**真正被两个以上目标文件调用**的函数提升到头文件：`makeOption*`、`softSubtitleCodecFor`、`subtitleForceStyle`、`subtitleBurnFilter`、`isRetro*`/`tuneRetroVideo`、`sanitizeScaleAlgo`、`shellQuoteArgument`、`sanitizeBatchPrefix`、`pixFmtNeedsEvenDimensions` 等。
2. 表本身放 `FfmpegTables.h/.cpp`，用**返回 `const &` 的访问器 + 函数内 `static`**，保留原来的懒初始化语义；不要在头文件里定义 `inline` 大对象（见 5.5 ODR）。

### 2.3 依赖类私有成员 / QSettings / 实例的清单

| 方法 | 依赖 | 拆分处理 |
|---|---|---|
| `refreshVersion()` | 写 8 个能力成员、`getSetting`、发信号 | 在 `FfmpegCapabilityProbe.cpp` 定义类方法；整段移动，不并行化、不改超时。 |
| `activeHwApi()` | `getSetting("ffmpeg/hwaccel")`、`m_availableHwApis` | 类方法定义移动。 |
| `resolveHwEncoder()` | `m_hwEncoders`、`activeHwApi()` | 同上。 |
| `applyPlaybackHwDecode()` | `hwAccelAvailable()`、`activeHwApi()`、`qputenv` | 同上。 |
| `availableContainers()` | `m_availableEncoders`、`m_apvOutputAvailable` | 类方法定义移动。 |
| `filterAvailableCodecs()` | `m_availableEncoders`（**空集合 = 未探测/失败**） | 保持“空则只放行 copy/none”语义，不要改成 optional。 |
| `compatibleVideoCodecs()` | `m_hwEncoders`、`m_apvOutputAvailable`、`filterAvailableCodecs` | 类方法定义移动。 |
| `compatibleAudioCodecs()` | `filterAvailableCodecs` | 同上。 |
| `planSubtitleTracks()` | `m_subtitlesFilterAvailable` | 同上；内部逻辑整段移动，不重排主/副轨提升算法。 |
| `validateCombinationItems()` | `planSubtitleTracks`、`m_apvOutputAvailable` | 同上；保持 `seenMessages` 插入顺序去重。 |
| `buildTranscodeArgs()` | `m_availableEncoders`、`planSubtitleTracks`、`stageBurnSubtitle`、`probeMedia`、`compatibleVideoCodecs`、`videoCodecCapabilities`、`activeHwApi`、`resolveHwEncoder` | 最后拆（第 6 节 P17–P20）；用内部 context + 回调，保持追加顺序。 |
| `probeMedia()` | `ffprobePath()`、`m_apvInputAvailable` | 类方法定义移动。 |
| `isMediaFile()` | `isImageFile/isDocumentFile/isSubtitleFile`、`probeMedia`、`m_apvInputAvailable` | 类方法定义移动。 |
| `probeSubtitleStreams()` | `ffprobePath()` | 类方法定义移动。 |
| `subtitleCues()` | `ffmpegPath()`、字幕解析器 | 类方法定义移动。 |
| `needsCompatProxy()` | 无成员访问 | 类方法定义移动（可选自由函数 + 成员转发）。 |
| `formatCommand()` | `ffmpegPath()` | 类方法定义移动。 |
| `prepareCompatProxy()` / `cancelCompatProxy()` | `ffmpegPath()`、`m_proxy*`、`m_tempFiles`、`m_previewSeq`、信号 | 类方法定义移动；QProcess/lambda 原样。 |
| `renderPreviewClip()` / `cancelPreview()` | `ffmpegPath()`、`m_preview*`、`m_tempFiles`、`m_previewSeq`、信号 | 同上。 |
| `stageBurnSubtitle()` | `m_burnSubtitleCopies`、`m_subtitleCopySeq` | 定义移动到 `FfmpegSubtitles.cpp`，逻辑不变。 |
| `cleanupStaleTempFiles()` | 无成员；`isProcessAlive` + PID | 可留在主文件或独立；建议留主文件。 |
| `cleanupTempFiles()` | `m_tempFiles` | 留主文件。 |
| `startTask()` / `cancelTask()` / 四个槽 / `set*` / `appendLog` / `parseProgressLine` | `m_process`、`m_*` 状态、QProcess | 留 `FFmpegService.cpp`。 |

**QSettings 键**（拆分时必须逐字保留）：`ffmpeg-path`、`ffmpeg/use-bundled`、`ffmpeg/hwaccel`、`ffmpeg/vaapi-device`。`activeHwApi()` 与路径解析每次都读设置，不能改成静态缓存（测试会在同一进程内反复改设置）。

---

## 3. 公开 API 冻结清单与 grep 验证

### 3.1 头文件冻结范围

`src/services/FFmpegService.h` 中：
- 22–37：16 个 `Q_PROPERTY`
- 40–41：构造/析构
- 43–64：16 个属性 getter（含 `bundledFfmpegAvailable/Path`）
- 65–150：51 个 `Q_INVOKABLE`
- 152–168：15 个 signals
- 170–174：4 个私有槽（`onReadyReadStandardOutput/Error`、`onProcessFinished/Error`）
- 176–199：13 个私有方法
- 201–235：成员

**拆分后允许变化的**：私有方法/成员的实现所在 TU、私有 helper 的自由函数化。
**绝不允许变化的**：Q_PROPERTY 的 name/type/READ/NOTIFY/CONSTANT；Q_INVOKABLE 的参数类型、默认值、const、返回类型；signal 的名称与参数；QObject 父子/线程亲和性。

### 3.2 Q_PROPERTY（16）

| 属性 | QML 使用 | 测试直接读 | 说明 |
|---|---|---|---|
| `running` | — | ✓（`tst_ffmpeg_service`） | 旧 `startTask` 状态；生产代码现由 `TaskQueueManager` 管进程。 |
| `progress` | — | ✓ | 通知信号 `progressChanged` 仍需保留。 |
| `status` | — | ✓ | idle/running/completed/failed/cancelled。 |
| `ffmpegVersion` | ✓ | ✓ | `refreshVersion` 写。 |
| `gpuVendors` | ✓ | ✓ | DXGI/sysfs。 |
| `hwEncoders` | ✓ | ✓ | 直接驱动 QML 硬编列表。 |
| `hwAccelAvailable` | ✓ | ✓ | 计算属性（不缓存）。 |
| `previewBusy` | ✓ | ✓ | 预览片段。 |
| `liveMixActive` | ✓ | ✓ | 转发 `AudioPreviewEngine::active`。 |
| `compatProxyBusy` | ✓ | ✓ | 兼容代理。 |
| `compatProxyProgress` | ✓ | ✓ | 兼容代理进度。 |
| `subtitleBurnAvailable` | ✓ | ✓ | libass 探测结果。 |
| `apvOutputAvailable` | — | ✓ | APV 编码探测结果；QML 通过编码器选项间接使用。 |
| `logs` | — | ✓ | 主任务日志。 |
| `bundledFfmpegAvailable` | ✓ | — | `CONSTANT`，保持。 |
| `bundledFfmpegPath` | ✓ | — | `CONSTANT`，保持。 |

### 3.3 Q_INVOKABLE（51）

| 符号 | QML | 测试/生产 C++ | 备注 |
|---|---|---|---|
| `ffmpegPath` | ✓ | ✓（+ `TaskQueueManager`） | 路径解析。 |
| `ffprobePath` | — | ✓ | 探测。 |
| `refreshVersion` | ✓ | ✓（+ `Loader`） | 能力探测入口。 |
| `hwAccelModes` | ✓ | ✓ | 稳定 id；标签由 QML `HwAccelLabels.js` 映射。 |
| `activeHwApi` | ✓ | ✓ | 设置优先 + auto。 |
| `resolveHwEncoder` | ✓ | ✓ | 硬编映射。 |
| `applyPlaybackHwDecode` | ✓ | ✓（`Loader`） | 设置 `QT_FFMPEG_DECODING_HW_DEVICE_TYPES`。 |
| `startLiveMixAudio` | ✓ | ✓ | 实时混音。 |
| `stopLiveMixAudio` | ✓ | ✓ | 高频调用。 |
| `setLiveMixVolume` | ✓ | — | 音量。 |
| `needsCompatProxy` | ✓ | ✓ | 纯判定。 |
| `prepareCompatProxy` | ✓ | ✓ | 代理生成。 |
| `cancelCompatProxy` | ✓ | — | 取消。 |
| `renderPreviewClip` | ✓ | ✓ | 短预览。 |
| `cancelPreview` | ✓ | — | 取消。 |
| `isMediaFile` | ✓ | ✓ | 拖入分类。 |
| `isImageFile` | ✓ | ✓ | 拖入分类。 |
| `isDocumentFile` | ✓ | ✓ | 拖入分类。 |
| `isSubtitleFile` | ✓ | ✓ | 拖入附加字幕。 |
| `probeMedia` | ✓ | ✓ | ffprobe。 |
| `availableContainers` | ✓ | ✓ | 容器顺序。 |
| `isAudioOnlyContainer` | ✓ | ✓ | 高频。 |
| `softSubtitleSupported` | ✓ | ✓ | 软字幕。 |
| `isUncommonContainer` | ✓ | ✓ | UI 徽标。 |
| `probeSubtitleStreams` | ✓ | ✓ | 内嵌轨发现。 |
| `normalizeSubtitleLanguageCode` | ✓ | ✓ | 语言归一化。 |
| `detectSubtitleLanguageFromPath` | ✓ | ✓ | 文件名猜语言。 |
| `subtitleCues` | ✓ | ✓ | 预览字幕。 |
| `resolveSubtitlePlan` | ✓ | ✓ | 计划/原因。 |
| `codecSpecConstraints` | ✓ | ✓ | 约束提示。 |
| `validateCombination` | ✓ | ✓ | 字符串校验。 |
| `validateCombinationItems` | ✓ | ✓ | 结构化校验。 |
| `compatibleVideoCodecs` | ✓ | ✓（40 次） | 容器矩阵。 |
| `compatibleAudioCodecs` | ✓ | ✓（27 次） | 容器矩阵。 |
| `encoderPresets` | ✓ | — | 预设。 |
| `videoCodecCapabilities` | ✓ | ✓ | 码控/像素格式。 |
| `audioCodecCapabilities` | ✓ | ✓ | 音频能力。 |
| `cpuCoreCount` | ✓ | — | 线程默认值。 |
| `canStreamCopy` | ✓ | ✓（36 次） | copy 判定。 |
| `scalingAlgorithms` | ✓ | — | 缩放算法。 |
| `buildTranscodeArgs` | ✓ | ✓（90 次） | **最大、最后拆**。 |
| `buildExtractFrameArgs` | ✓ | ✓ | 抽帧。 |
| `buildBatchFramesArgs` | ✓ | ✓ | 批量抽帧。 |
| `buildGifArgs` | ✓ | ✓ | GIF。 |
| `formatCommand` | ✓ | ✓（+ `TaskQueueManager`） | 命令展示。 |
| `suggestOutputPath` | — | ✓ | 输出命名。 |
| `formatTime` | ✓ | ✓ | 时间显示。 |
| `startTask` | — | ✓ | 旧任务接口，生产已不用但测试覆盖。 |
| `cancelTask` | — | ✓ | 同上。 |
| `clearLogs` | — | — | 当前无外部调用；仍保留公开 API。 |
| `cleanupTempFiles` | ✓ | — | 清理。 |

统计口径：QML 为 `grep -rho 'ffmpeg\.<name>\b' qml`；测试为 `grep -rhoE -- '(->|\.)<name>\(' tests/unit/*.cpp tests/gui/*.cpp`（含少量同名对象噪声，已逐项核对；`tst_task_queue` 的 `m_queue->running()` 不计入 service）。`tst_qml_smoke.cpp` 直接使用 `refreshVersion`、`buildTranscodeArgs`、`probeMedia`，其余通过 QML 上下文属性 `ffmpeg` 调用。

### 3.4 Signals（15）

| 信号 | QML 显式 handler | 测试 spy / 引用 | 说明 |
|---|---|---|---|
| `runningChanged` | — | — | `running` 的 NOTIFY，必须保留。 |
| `progressChanged` | — | ✓ | `progress` NOTIFY。 |
| `statusChanged` | — | — | `status` NOTIFY。 |
| `ffmpegVersionChanged` | — | — | 版本 NOTIFY。 |
| `hwEncodersChanged` | — | — | 同时是 4 个属性的 NOTIFY（gpuVendors/hwEncoders/hwAccelAvailable/subtitle/apv）。 |
| `previewBusyChanged` | — | ✓ | `previewBusy` NOTIFY。 |
| `liveMixActiveChanged` | — | ✓ | 由 `AudioPreviewEngine::activeChanged` 转发。 |
| `compatProxyBusyChanged` | — | ✓ | `compatProxyBusy` NOTIFY。 |
| `compatProxyProgressChanged` | — | — | `compatProxyProgress` NOTIFY。 |
| `logsChanged` | — | — | `logs` NOTIFY。 |
| `taskFinished(bool, QString)` | — | ✓（7 个 spy） | 旧任务接口；参数顺序不能变。 |
| `previewReady(QString, bool, QString)` | ✓ `onPreviewReady` | ✓（4 个 spy） | 预览。 |
| `compatProxyPosterReady(QString)` | ✓ `onCompatProxyPosterReady` | ✓ | 首帧海报。 |
| `compatProxyReady(QString, bool, QString)` | ✓ `onCompatProxyReady` | ✓（5 个 spy） | 代理。 |
| `liveMixError(QString)` | ✓ `onLiveMixError` | — | 构造时从音频引擎转发，不能丢。 |

### 3.5 grep 证据与测试矩阵

- 引用 `FFmpegService` 的测试：`tst_ffmpeg_service.cpp`、`tst_capability_filter.cpp`、`tst_codec_matrix.cpp`、`tst_extra_formats.cpp`、`tst_hw_params.cpp`、`tst_mp2_support.cpp`、`tst_retro_extreme.cpp`、`tst_round2_features.cpp`、`tst_task_queue.cpp`、`tst_qml_smoke.cpp`。
- 没有测试用 `#define private public` 或 `friend` 绕过私有；只通过公开 API。
- `tst_capability_filter.cpp` 用 fake `ffmpeg` 脚本覆盖 `-version/-encoders/-decoders/-hwaccels/-filters` 与空编码探测；`refreshVersion` 的解析/超时/顺序不能动。
- `tst_ffmpeg_service.cpp` 覆盖：`refreshVersion`、`hwAccelModes/activeHwApi/resolveHwEncoder`、`buildTranscodeArgs` 全链、抽帧/GIF、`probeMedia`、`needsCompatProxy`、`prepareCompatProxy`、`renderPreviewClip`、`liveMix`、`canStreamCopy`、`compatible*`、`formatTime/suggestOutputPath/formatCommand`、临时文件清理、字幕烧录/多轨/双语/内嵌/trim。
- `tst_qml_smoke.cpp` 覆盖 QML 侧实际调用：容器/编码器列表、字幕计划、硬件 API、队列、图片/文档页联动等。
- 覆盖率最高、对顺序/字符串最敏感的测试：`tst_ffmpeg_service`、`tst_codec_matrix`、`tst_extra_formats`、`tst_hw_params`、`tst_retro_extreme`、`tst_round2_features`。

---

## 4. 建议目标文件划分

目录：`src/services/ffmpeg/`。所有文件在 `src/CMakeLists.txt` 的 `FFCHAN_CORE_SOURCES` 中登记。`FFmpegService.h` 公开部分保持原样；如采用第 4.2 节的内部 context 方案，头文件可完全不动。

### 4.1 文件表

| 目标文件 | 来源 | 职责 | 预计行数 | 迁移类型 |
|---|---|---|---|---|
| `services/FFmpegService.cpp` | 1–33、640–715、3898–3923、4468–4609 | 生命周期、临时文件、实时混音、主任务 QProcess/进度/日志 | 330 | 保留 + 删已移方法 |
| `services/ffmpeg/FfmpegTables.h` | 静态表声明 | 容器/扩展名/复古编码器/像素格式/代理表访问器 | 140 | 新增 |
| `services/ffmpeg/FfmpegTables.cpp` | 表数据 | 函数内 static + 返回 `const &`，保留懒初始化 | 240 | 新增（提升） |
| `services/ffmpeg/FfmpegUtils.h` | 声明的纯工具 | `makeOption*`、`sanitizeScaleAlgo`、`sanitizeBatchPrefix`、`shellQuoteArgument`、`parseRationalFps`、像素格式/硬编偶数判定、`isProcessAlive`、`containerSoftwareVideoCodec` | 70 | 新增（提升） |
| `services/ffmpeg/FfmpegUtils.cpp` | 266–423、621–636、57–76 | 上述实现；`shellQuotePosix/Windows` 保持匿名 | 210 | 新增（提升） |
| `services/ffmpeg/FfmpegRetroTune.h` | 425–465 声明 | `RetroVideoTune` 与三个 `isRetro*` | 35 | 新增（提升） |
| `services/ffmpeg/FfmpegRetroTune.cpp` | 431–619 | 复古编码器判定与 `tuneRetroVideo` | 200 | 新增（提升） |
| `services/ffmpeg/FfmpegSubtitleStyle.h` | 41–52、186–261 声明 | 软字幕编码器、force_style、烧录滤镜声明 | 40 | 新增（提升） |
| `services/ffmpeg/FfmpegSubtitleStyle.cpp` | 41–52、86–261 | 颜色/字体/样式/滤镜/转义实现 | 200 | 新增（提升） |
| `services/ffmpeg/FfmpegSubtitles.cpp` | 752–780、1508–1582、1619–2016 | 字幕文本解析、语言映射/检测、`subtitleCues`、`planSubtitleTracks`、`resolveSubtitlePlan`、`stageBurnSubtitle` | 540 | 类方法定义移动 + 局部工具 |
| `services/ffmpeg/FfmpegProbe.cpp` | 1258–1465、1584–1617 | 扩展名分类、`probeMedia`、`probeSubtitleStreams` | 270 | 类方法定义移动 |
| `services/ffmpeg/FfmpegPathResolver.cpp` | 717–868 | 内置/设置/PATH 路径解析与校验缓存 | 150 | 纯移动 |
| `services/ffmpeg/FfmpegCapabilityProbe.cpp` | 870–1151 | `clearCapabilityCache`、`refreshVersion`（版本/GPU/编码器/APV/libass） | 310 | 纯移动 |
| `services/ffmpeg/FfmpegHwAccel.cpp` | 1153–1256 | `hwAccelModes`、`activeHwApi`、`applyPlaybackHwDecode`、`resolveHwEncoder` | 125 | 纯移动 |
| `services/ffmpeg/FfmpegCapabilities.cpp` | 1467–1506、2218–2246、2617、2876–2885 | 容器能力、`filterAvailableCodecs`、音频容器判定、缩放算法、CPU 核数 | 120 | 纯移动 |
| `services/ffmpeg/FfmpegCodecMatrix.cpp` | 2248–2575、2768–2874 | 视频/音频编码器矩阵、`canStreamCopy` | 480 | 纯移动 |
| `services/ffmpeg/FfmpegCodecMeta.cpp` | 2018–2070、2577–2615、2619–2766 | 约束元数据、预设、视频/音频能力 map | 265 | 纯移动 |
| `services/ffmpeg/FfmpegValidation.cpp` | 2072–2216 | `validateCombinationItems`、`validateCombination` | 180 | 纯移动 |
| `services/ffmpeg/FfmpegFilters.h` | 滤镜声明 | `buildVideoFilters`/`buildAudioFilters` 纯函数声明 | 45 | 新增 |
| `services/ffmpeg/FfmpegFilters.cpp` | 2887–3126 | 两类滤镜实现；`FFmpegService` 私有方法转发 | 265 | 纯移动 + 自由函数 |
| `services/ffmpeg/FfmpegCapture.cpp` | 4323–4466 | 抽帧/批量/GIF 参数、`formatCommand`、`suggestOutputPath`、`formatTime` | 170 | 纯移动 |
| `services/ffmpeg/FfmpegCompatProxy.cpp` | 3925–4196 | `needsCompatProxy`、`cancelCompatProxy`、`prepareCompatProxy` | 300 | 纯移动 |
| `services/ffmpeg/FfmpegPreviewClip.cpp` | 4198–4321 | `cancelPreview`、`renderPreviewClip` | 150 | 纯移动 |
| `services/ffmpeg/FfmpegTranscodeInternal.h` | 新 | `TranscodeContext`、三个 append 函数声明、回调类型 | 110 | 新增（仅内部） |
| `services/ffmpeg/FfmpegTranscode.cpp` | 3128–3341、3894–3895 | `buildTranscodeArgs` 顶层：选项、硬件、输入、map、调度 append、最终输出 | 310 | **抽函数** |
| `services/ffmpeg/FfmpegVideoArgs.cpp` | 3343–3680 | 视频参数、复古 tune、码控/preset、滤镜、像素格式 | 390 | **抽函数** |
| `services/ffmpeg/FfmpegAudioArgs.cpp` | 3682–3814 | 音频参数、码率/采样率/声道、音频滤镜 | 165 | **抽函数** |
| `services/ffmpeg/FfmpegMuxArgs.cpp` | 3816–3893 | 软字幕元数据、faststart/metadata、rmvb、HLS、extraArgs | 105 | **抽函数** |

所有目标 `.cpp` 均 <600 行；最大的两个是 `FfmpegSubtitles.cpp`（540）与 `FfmpegCodecMatrix.cpp`（480）。

### 4.2 buildTranscodeArgs 的无行为变化拆法（唯一非纯移动）

`buildTranscodeArgs` 是 769 行的单一函数，跨文件必须先抽内聚块。推荐**不改 `FFmpegService.h`**：

1. `FfmpegTranscodeInternal.h` 定义：
   - `struct TranscodeContext`：持有 `opts/inputPath/outputPath/container/audioCodec/videoCodec/startTime/endTime/keepVideo/keepAudio/synthVideo/isGifInput/softSub/burnSub/usingVaapiEnc/usingVulkanEnc/vaapiSmallFallback/softTracks/burnTracks` 的 const 引用，以及 `const FFmpegService *service`、`const QSet<QString> &availableEncoders`。
   - 三个回调：`std::function<QString(const QString&)> stageBurnSubtitle`、`std::function<QStringList(const QVariantMap&, bool, bool)> buildVideoFilters`。
   - `appendVideoArguments(QStringList&, const TranscodeContext&)`、`appendAudioArguments(...)`、`appendMuxArguments(QStringList&, const TranscodeContext&, QString &finalOutputPath)`。
2. `FfmpegTranscode.cpp` 保留 `FFmpegService::buildTranscodeArgs` 本体（3128–3341），构造 context 后按原顺序调用：
   - 先 `appendVideoArguments`（对应 3343–3680）
   - 再 `appendAudioArguments`（对应 3682–3814）
   - 再 `appendMuxArguments`（对应 3816–3893）
   - 最后追加 `finalOutputPath`（3894–3895）
3. `appendVideoArguments` 通过 `ctx.service->probeMedia()`/`compatibleVideoCodecs()`/`videoCodecCapabilities()` 调公开方法；私有 `stageBurnSubtitle` 与 `buildVideoFilters` 用回调（在 `buildTranscodeArgs` 内用 lambda 捕获 `this`，保持 const 访问）。
4. 所有 `args << ...` 的相对顺序、数值格式（`'f',3`、`'g',6` 等）、条件分支原样复制；禁止用容器遍历替代手写顺序。
5. `appendMuxArguments` 对 `finalOutputPath` 的写入必须发生在最后 `args << finalOutputPath` 之前；最终输出追加仍由 `FfmpegTranscode.cpp` 顶层完成。

此方案下 `FFmpegService.h` 可做到零 diff（除了第 1 节说的“定义位置变化”不涉及头文件）。若团队接受改私有区，也可用私有成员函数代替 context，但会多出私有声明，不如内部头隔离干净。

---

## 5. 风险点

### 5.1 静态缓存与懒初始化

- `m_availableEncoders` 空集合是**哨兵**：表示“能力探测未跑或失败”。`filterAvailableCodecs`（2228–2246）在此状态下只放行 `copy/none/空 id`；`availableContainers`（1484–1486）在空集合时会隐藏 `amr`。拆分时不要改成 `std::optional`/默认全放行。
- `m_ffmpegVersion`、`m_gpuVendors`、`m_availableHwApis`、`m_hwEncoders`、`m_apvInputAvailable`、`m_apvOutputAvailable`、`m_subtitlesFilterAvailable` 全部由 `refreshVersion` 唯一写入。不要在新文件里加第二处写入或“按需补探”。
- `clearCapabilityCache`（870–881）只在**确实有变化**时发 `hwEncodersChanged`；保持这一条件，避免 QML 无谓刷新。
- `validatedConfiguredFfmpeg`（782–823）按 `canonical|size|mtime` 缓存 `-version` 结论；`ffmpegPath()` 每次都会走它。拆分后不要让 `ffmpegPath()` 缓存整个路径（设置可被测试/设置页实时修改）。
- `stageBurnSubtitle`（752–780）缓存原路径 → 临时副本，`m_subtitleCopySeq` 共享递增，析构时统一删除。不要给每个 TU 各自建缓存/计数器。
- `m_previewSeq` 同时用于 poster、proxy、preview 三种临时名；`cleanupStaleTempFiles` 的正则依赖 `ffchan_(compat|poster|preview|sub)_<pid>_<seq>` 格式。拆开后仍只保留一个计数器。
- `cleanupTempFiles` 的语义：存在且删除失败才保留；不存在的条目被丢弃。不要改成“全部保留”。

### 5.2 QProcess 交互

- `refreshVersion` 依次启动 7 个左右的 QProcess（version、hwaccels、encoders 探测、encoders 缓存、decoders、APV、filters），超时分别为 1500/2500/5000 ms。**不要合并 encoders 的两次调用**，也不要并行化；fake-ffmpeg 测试依赖调用形态。
- `probeEncoder` 用 `encodersOut.contains(" " + enc + " ")` 判断，不能用 split 后的集合（会改变边界匹配）。
- 兼容代理/预览：`finished` 与 `errorOccurred(FailedToStart)` 两套收尾都必须保留；`finished` 里先读 stderr、`deleteLater()`、置空指针、清 busy/progress、再发 `*Ready` 的顺序不能变。`cancel*` 里的 `disconnect(this)`、`kill()`、`waitForFinished(300/500)` 不能省。
- `startTask` 的 `-progress pipe:1 -nostats` 前缀、`m_stdoutBuffer` 按行切、`parseProgressLine` 的 `line.mid(12)` 偏移必须保持。
- `cancelTask` 用 `terminate()`，由 `onProcessFinished` 发 `cancelled`；不要改成 `kill()` 或直接发信号。
- `appendLog` 的 65536→49152 截断与孤立低代理项修正是行为的一部分，不要“顺手简化”。

### 5.3 平台条件编译

- Windows：`dxgi.h`/`windows.h`（`refreshVersion` GPU 枚举、`isProcessAlive`）、`ffmpeg.exe`/`ffprobe.exe`、`shellQuoteWindows`、AMF→`d3d11va,dxva2`、AMF/NVENC/QSV 候选、`-hwaccel d3d11va`。
- macOS：`Q_OS_MAC` → Apple、`videotoolbox` 候选、`h264_videotoolbox/hevc_videotoolbox`。
- Linux：`/sys/class/drm`、`kill(pid,0)`、`-vaapi_device`、VA-API 候选需 `hwaccels` 含 `vaapi` 且设备存在。
- `shellQuoteArgument`（343–349）的 `#if` 留在 `FfmpegUtils.cpp`，不要放到头文件造成每 TU 分支。
- `buildTranscodeArgs` 里 VA-API 设备参数有 `#if !defined(Q_OS_WIN) && !defined(Q_OS_MAC)`（3261–3264）；抽到 `FfmpegVideoArgs.cpp` 时原样保留。
- `windows.h` 只允许出现在需要的 .cpp，避免污染其他 TU 的宏（`min/max` 等）。

### 5.4 CMake 与构建

- `src/CMakeLists.txt` 是**显式源文件列表**，没有 glob。每新增一个 `.cpp` 必须同时加入 `FFCHAN_CORE_SOURCES`，否则链接期报未定义符号。建议新增 `FFCHAN_FFMPEG_SOURCES` 子列表再并入，减少后续 diff。
- 头文件也建议登记（IDE/ lint / 依赖追踪）；不登记不会导致编译失败，但容易漏。
- `tests/CMakeLists.txt` 对 `tests/unit|gui` 使用 `CONFIGURE_DEPENDS` glob，测试侧无需改动。
- `qml.qrc`、shaders、打包脚本均无需改动。
- 现有 `target_include_directories(ffchan_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})` 已覆盖 `services/ffmpeg/...`，include 用 `#include "services/ffmpeg/FfmpegTables.h"`。
- lint 通过 `compile_commands.json` 扫 `src/`；新文件只要进 target 就会被 `-Wall -Wextra -Wpedantic` 与 clang-tidy 检查。拆出的文件要各自补齐 Qt include（`QJson*`、`QImageReader`、`QtMath`、`QStringDecoder` 等），不要依赖传递包含。

### 5.5 ODR 与头文件

- `FfmpegTables.h` 只放**声明**（返回 `const QStringList&`/`const QSet<QString>&` 的访问器），定义放 `FfmpegTables.cpp`；这样保留函数内 `static` 的懒初始化与单实例，无 ODR 问题。
- `FfmpegUtils.h`、`FfmpegRetroTune.h`、`FfmpegSubtitleStyle.h`、`FfmpegFilters.h` 只放声明与非内联 struct；实现放 `.cpp`。
- 如果确实要在头文件放表，使用 C++17 `inline const` / `inline constexpr`；禁止 `static const QStringList`（每 TU 一份）或非 inline 全局定义。
- 新内部命名空间用 `namespace FFChan::ffmpeg`，避免与 `FFChan` 现有符号冲突；匿名 namespace 的 TU 局部 helper 不要提升到头文件。
- `RetroVideoTune` 只有字段，无虚函数/静态成员，放头文件 ODR 安全。

### 5.6 测试直接断言的字符串/顺序

- 视频滤镜精确链（`tst_ffmpeg_service.cpp:983-985`）：
  `crop=320:180:10:20,transpose=1,hflip,vflip,scale=640:360:flags=lanczos,eq=brightness=0.10:contrast=1.20:saturation=0.90,negate,gblur=sigma=5,unsharp=5:5:0.80:5:5:0.0,reverse`
- 音频滤镜精确链（`tst_ffmpeg_service.cpp:1034-1040`）：
  `acompressor=threshold=0.1259:ratio=4.0:attack=20.0:release=250.0:makeup=1.259`、`aecho=...`、`volume=-3.0dB`、`alimiter=...`、`loudnorm=...`、`areverse`。
- 临时文件名（2442–2444）：`ffchan_compat_<pid>_<seq>.mp4`。
- 字幕 staging（2507–2520）：`ffchan_sub_`；特殊文件名是否 staging。
- 烧录滤镜（3001、3042、3103）：`subtitles=filename=` 出现次数、`:si=0`。
- `tst_extra_formats.cpp:266/775/818`：`subtitles=filename=`；`:795`：sidecar 不产生 `subtitles=`。
- `tst_hw_params.cpp:662-672`：`gblur sigma=1/20`、`unsharp 强度 2.0`、`hue=s=0`、`negate`；`:1236` 反向音频顺序。
- `tst_round2_features.cpp:1001-1010`：`areverse`、`atrim=duration=`、`asetpts=PTS-STARTPTS` 顺序。
- `planSubtitleTracks` 的 reason token：`no-soft-subtitle-codec`、`libass-unavailable`、`burn-track-limit`、`hls-multiple-subtitle-tracks-unsupported`、`burnPending`、`unknown-mode`、`subtitle-file-missing`、`invalid-stream-index`、`no-video-stream`；mode：`none/soft/burnMain/burnSub`。
- `validateCombinationItems` 的 `code`/`message` 与 `seenMessages` 插入顺序（测试取 `first()`，如 AVI 的 `subtitleNoSoft`）。
- `availableContainers` 的顺序与去重；不要改成 `QSet` 排序。
- 数值格式：`QString::number(x,'f',2/3)`、`'g',6`、`arg(w,2,10,'0')` 等必须逐字保留。
- HLS：`_%03d.ts` / `_%03d.m4s`、`_%v`、`_init.mp4`、`-master_pl_name`、`-var_stream_map`、`force_key_frames` 字符串。
- `formatCommand` 的 shell quoting、`suggestOutputPath` 的 `base+suffix.ext`、`formatTime` 的 `MM:SS.d`/`HH:MM:SS.d`。

### 5.7 其他

- `QSettings` 的四个键与默认值（`/dev/dri/renderD128`、`use-bundled=true`、`hwaccel=auto`）不能变；测试在同一进程内 set/restore。
- `TaskQueueManager` 只依赖 `ffmpegPath()` 与 `formatCommand()`；这两个方法虽可移走定义，但签名与行为不变。
- `Loader.cpp` 在创建引擎前调用 `refreshVersion()` 与 `applyPlaybackHwDecode(hwAccelAvailable())`；启动顺序不变。
- 生产代码已不再使用 `startTask/taskFinished`（队列自管 QProcess），但测试覆盖它；不要趁拆分删除“死代码”。
- `Q_PROPERTY` 的 `CONSTANT`（`bundledFfmpegAvailable/bundledFfmpegPath`）不能改成普通 NOTIFY。

---

## 6. 建议拆分顺序（先易后难，每步可独立编译）

> 每个 commit 只做一件事：移动 + 必要的 include/CMake + 删除旧定义。不要在同一 commit 里做 clang-format 全文件重排、重命名或逻辑优化。
> 构建遵循仓库约束：`-j4` 上限；构建、ctest、lint 串行，不同时跑重型任务。

| 步骤 | 建议 commit | 内容 | 主要文件 | 验证 |
|---|---|---|---|---|
| P0 | — | 记录基线：`git rev-parse HEAD`、`wc -l`、`make test` 现状 | — | 先跑一次当前基线（落地时） |
| P1 | `refactor(ffmpeg): add shared tables and stateless helpers` | 新增 `FfmpegTables.h/.cpp`、`FfmpegUtils.h/.cpp`；搬 266–423、621–636、57–76 与共享表；`FFmpegService.cpp` 删除旧定义、补 include | 2 新 .h + 2 新 .cpp + 主文件 | 编译 + `tst_ffmpeg_service` |
| P2 | `refactor(ffmpeg): extract retro codec tuning` | 新增 `FfmpegRetroTune.h/.cpp`；搬 431–619 | 2 新文件 | 编译 + `tst_retro_extreme`/`tst_extra_formats` |
| P3 | `refactor(ffmpeg): extract subtitle style helpers` | 新增 `FfmpegSubtitleStyle.h/.cpp`；搬 41–52、86–261 | 2 新文件 | 编译 + `tst_ffmpeg_service` 字幕用例 |
| P4 | `refactor(ffmpeg): move subtitle planning and cue parsing` | 新增 `FfmpegSubtitles.cpp`；搬 752–780、1508–1582、1619–2016 | 1 新 .cpp | `tst_ffmpeg_service` 字幕全组 + `tst_extra_formats` |
| P5 | `refactor(ffmpeg): move probing and input classification` | 新增 `FfmpegProbe.cpp`；搬 1258–1465、1584–1617 | 1 新 .cpp | `tst_ffmpeg_service` probe 用例 |
| P6 | `refactor(ffmpeg): move ffmpeg path resolution` | 新增 `FfmpegPathResolver.cpp`；搬 717–868 | 1 新 .cpp | `tst_ffmpeg_service` 路径用例 |
| P7 | `refactor(ffmpeg): move capability probe` | 新增 `FfmpegCapabilityProbe.cpp`；搬 870–1151 | 1 新 .cpp | `tst_ffmpeg_service` 硬件 + `tst_capability_filter` |
| P8 | `refactor(ffmpeg): move hardware api selection` | 新增 `FfmpegHwAccel.cpp`；搬 1153–1256 | 1 新 .cpp | `tst_ffmpeg_service` 硬件 + `tst_hw_params` |
| P9 | `refactor(ffmpeg): move container capabilities` | 新增 `FfmpegCapabilities.cpp`；搬 1467–1506、2218–2246、2617、2876–2885 | 1 新 .cpp | `tst_capability_filter` + `tst_ffmpeg_service` |
| P10 | `refactor(ffmpeg): move codec matrix` | 新增 `FfmpegCodecMatrix.cpp`；搬 2248–2575、2768–2874 | 1 新 .cpp | `tst_capability_filter` + `tst_ffmpeg_service` |
| P11 | `refactor(ffmpeg): move codec metadata` | 新增 `FfmpegCodecMeta.cpp`；搬 2018–2070、2577–2766 | 1 新 .cpp | `tst_ffmpeg_service` + `tst_mp2_support` |
| P12 | `refactor(ffmpeg): move combination validation` | 新增 `FfmpegValidation.cpp`；搬 2072–2216 | 1 新 .cpp | `tst_ffmpeg_service` 校验用例 |
| P13 | `refactor(ffmpeg): move filter builders` | 新增 `FfmpegFilters.h/.cpp`；搬 2887–3126；类方法转发 | 2 新文件 | `tst_hw_params` + `tst_ffmpeg_service` 滤镜链 |
| P14 | `refactor(ffmpeg): move capture and formatting args` | 新增 `FfmpegCapture.cpp`；搬 4323–4466 | 1 新 .cpp | `tst_ffmpeg_service` 抽帧/GIF/格式化 |
| P15 | `refactor(ffmpeg): move compat proxy` | 新增 `FfmpegCompatProxy.cpp`；搬 3925–4196 | 1 新 .cpp | `tst_ffmpeg_service` 代理用例 |
| P16 | `refactor(ffmpeg): move preview clip` | 新增 `FfmpegPreviewClip.cpp`；搬 4198–4321 | 1 新 .cpp | `tst_ffmpeg_service` 预览用例 |
| P17 | `refactor(ffmpeg): add transcode context and extract mux args` | 新增 `FfmpegTranscodeInternal.h`；先抽 3816–3893 到 `FfmpegMuxArgs.cpp` | 2 新文件 | 全量 `tst_ffmpeg_service` + `tst_extra_formats` HLS |
| P18 | `refactor(ffmpeg): extract audio args` | 抽 3682–3814 到 `FfmpegAudioArgs.cpp` | 1 新 .cpp + 主文件 | `tst_hw_params` + `tst_round2_features` |
| P19 | `refactor(ffmpeg): extract video args` | 抽 3343–3680 到 `FfmpegVideoArgs.cpp` | 1 新 .cpp + 主文件 | `tst_ffmpeg_service` 全链 + `tst_retro_extreme` |
| P20 | `refactor(ffmpeg): finish transcode orchestration` | 新增 `FfmpegTranscode.cpp`，搬 3128–3341、3894–3895；删旧宏/局部 helper；CMake 分组 | 1 新 .cpp + 主文件 + CMake | 全量 `tst_ffmpeg_service` + `tst_codec_matrix` |
| P21 | `refactor(ffmpeg): finalize layout and cmake list` | 整理 `FFCHAN_FFMPEG_SOURCES`、include、注释；不改逻辑 | CMake + 头注释 | `make lint` + `make test` + 冒烟 |

**P17–P20 的关键纪律**：每个子步骤后先跑 `tst_ffmpeg_service` 中与 `buildTranscodeArgs` 相关的全部用例；再跑 `tst_extra_formats`/`tst_hw_params`。如果参数顺序出现一丁点差异，立即回退该子步骤，不要把问题留到 P20。

### 6.1 一次 commit 一个子模块的切分示例

```
P1  refactor(ffmpeg): add shared tables and stateless helpers
P2  refactor(ffmpeg): extract retro codec tuning
P3  refactor(ffmpeg): extract subtitle style helpers
P4  refactor(ffmpeg): move subtitle planning and cue parsing
P5  refactor(ffmpeg): move probing and input classification
P6  refactor(ffmpeg): move ffmpeg path resolution
P7  refactor(ffmpeg): move capability probe
P8  refactor(ffmpeg): move hardware api selection
P9  refactor(ffmpeg): move container capabilities
P10 refactor(ffmpeg): move codec matrix
P11 refactor(ffmpeg): move codec metadata
P12 refactor(ffmpeg): move combination validation
P13 refactor(ffmpeg): move filter builders
P14 refactor(ffmpeg): move capture and formatting args
P15 refactor(ffmpeg): move compat proxy
P16 refactor(ffmpeg): move preview clip
P17 refactor(ffmpeg): add transcode context and extract mux args
P18 refactor(ffmpeg): extract audio args
P19 refactor(ffmpeg): extract video args
P20 refactor(ffmpeg): finish transcode orchestration
P21 refactor(ffmpeg): finalize layout and cmake list
```

每个 commit 的验收命令（示例，按仓库并发约束串行执行）：

```bash
# 只编目标（示例）
cmake --build build -j4
# 精准单测
tools/test/build_tests.sh tst_ffmpeg_service
tools/test/run_test.sh tst_ffmpeg_service
# 相关矩阵（按步骤选择）
tools/test/build_tests.sh tst_capability_filter && tools/test/run_test.sh tst_capability_filter
tools/test/build_tests.sh tst_hw_params && tools/test/run_test.sh tst_hw_params
# 全部完成后
make test          # 不要与 lint/构建并发
make lint
QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan 2>&1; echo "EXIT=$?"
```

---

## 7. 验收清单

- [ ] `git diff <baseline> -- src/services/FFmpegService.h` 为空（公开/私有签名均未改；若采用内部 context 方案应做到零 diff）。
- [ ] `wc -l src/services/FFmpegService.cpp src/services/ffmpeg/*.cpp` 全部 <600。
- [ ] `FFCHAN_CORE_SOURCES` 包含全部新 `.cpp`；链接无 undefined symbol。
- [ ] 所有 Q_PROPERTY/Q_INVOKABLE/signal 名称、参数、NOTIFY/CONSTANT 与基线一致。
- [ ] `tst_ffmpeg_service`、`tst_capability_filter`、`tst_codec_matrix`、`tst_extra_formats`、`tst_hw_params`、`tst_mp2_support`、`tst_retro_extreme`、`tst_round2_features`、`tst_task_queue`、`tst_qml_smoke` 全绿。
- [ ] `make lint` 无新增告警；`clang-tidy` 不因拆分产生 `performance-*`/`bugprone-*` 新项。
- [ ] 离屏冒烟 `EXIT=124`，无 QML/Shader/FFmpeg 警告。
- [ ] 最终 `git log --oneline` 每个子模块一个 commit，`git show --stat` 可独立回滚。
- [ ] 文档/CODEC.md 无需改动（纯重构，无能力变化）；如发现行为变化，停止并按第 5 节回退。

---

## 8. 附录：本次使用的 grep 命令

```bash
# QML 实际调用
grep -rhoE '\bffmpeg\.[A-Za-z_][A-Za-z0-9_]*' qml tests/gui/tst_qml_smoke.cpp \
  | sort | uniq -c | sort -rn

# 测试中的成员调用（含 -> 与 .）
grep -rhoE -- '->(buildTranscodeArgs|compatibleVideoCodecs|canStreamCopy|probeMedia|...)\(' \
  tests/unit/*.cpp tests/gui/*.cpp | sort | uniq -c | sort -rn

# 信号引用
grep -rhoE -- '&FFmpegService::[A-Za-z_]+' tests/ src/ | sort | uniq -c

# 引用服务的测试文件
grep -rln 'FFmpegService' tests/ | sort

# 检查是否有私有访问 hack
grep -rn '#define private\|private public\|friend class' tests/unit/*.cpp src/services/FFmpegService.h
```

> 说明：QML 的 `ffmpeg.wizardDiskEst` / `ffmpeg.wizardBinaryInstall` 是 i18n key 字符串，`ffmpeg.exe` 是路径/过滤器字符串，均不是 `FFmpegService` 成员，已从统计中排除。
