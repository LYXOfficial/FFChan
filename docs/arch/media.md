# 媒体转码与预览（convert + ffmpeg）

> **职责**：把用户选的媒体文件探测成参数、做可交互预览（画面特效 / 实时混音 / 小众格式代理），再生成 FFmpeg 命令行交给任务队列。
> **什么时候读**：改转码参数、预览管线、字幕、硬件加速、格式能力过滤，或排查「预览和导出不一致」。
> **代码入口**：`qml/pages/convert/`、`src/services/ffmpeg/`、`src/services/AudioPreviewEngine.*`、`shaders/video_fx.frag`。
> **权威说明**：格式与编码器能力见 [CODECS.md](../../CODECS.md)；本文只写「改代码时不能违反什么」。

## 1. 它在整体里的位置

`ConvertPage.qml` 是页面外壳，正文与逻辑在 `qml/pages/convert/`；`FFmpegService` 是媒体门面（facade：只做转发，实现放同名子目录），实现按职责拆在 `src/services/ffmpeg/`。

- 输入：文件路径 + FFprobe 信息 + 页面上的参数模型。
- 预览：Qt `MediaPlayer` + `VideoOutput` 播完整原文件；画面特效走预编译着色器；混音试听走独立 FFmpeg 管道。
- 输出：`ConvertArgsLogic` 汇总参数 → `buildTranscodeArgs` 类实现拼参数 → `TaskQueueManager::enqueueFFmpegTask()` 入队 → FFmpeg 子进程。
- 相邻模块：队列（进度 / 取消 / 输出安全，见 [queue.md](queue.md)）、设置页（硬编 API 选择，见 [settings.md](settings.md)）。

最小数据流：

1. 用户选文件 → FFprobe 读出时长 / 流 / 像素格式 → 得到页面参数默认值（含跟随源码率）。
2. 预览源：正常文件直接给 `mediaPlayer.source`；小众格式先给 `compatProxyPath`。
3. 播放中改参数 → 着色器 uniform / `AudioPreviewEngine` 重启滤镜链 → 不重载时间轴。
4. 点开始 → 参数快照入队 → 队列起 FFmpeg → 写出输出文件。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| 页面外壳 / 页面级状态 | `qml/pages/ConvertPage.qml` |
| 预览画面 / 着色器 / 尺寸翻转 | `qml/pages/convert/ConvertVideoStage.qml` |
| 播放、错误回退、2.2 秒无帧兜底 | `qml/pages/convert/ConvertPlayback.qml` |
| 参数 → FFmpeg 命令行 | `src/services/ffmpeg/Ffmpeg{Video,Audio,Mux}Args.cpp`、`FfmpegFilters.cpp` |
| 能力探测 / 内置优先路径 | `src/services/ffmpeg/FfmpegCapabilityProbe.cpp`、`FfmpegPathResolver.cpp` |
| 编码器 / 容器矩阵与过滤 | `src/services/ffmpeg/FfmpegCodecMatrix.cpp`、`FfmpegCapabilities.cpp` |
| 小众格式代理 | `src/services/ffmpeg/FfmpegCompatProxy.cpp` |
| 实时混音试听 | `src/services/AudioPreviewEngine.cpp` |
| 字幕规划 / 烧录样式 | `src/services/ffmpeg/FfmpegSubtitles.cpp`、`FfmpegSubtitleStyle.cpp` |
| 硬件加速探测与参数 | `src/services/ffmpeg/FfmpegHwAccel.cpp`、`FfmpegCapabilityProbe.cpp` |

## 3. 关键设计

### 3.1 预览时间轴只认完整文件

主 `mediaPlayer` 始终绑定完整原文件，或小众格式的**完整兼容代理** `compatProxyPath`。
预览混音 / 滤镜时也绝不把 source 换成短临时片段——时间轴、总时长、裁剪区和任意定位都依赖它。
`showOriginalVideo` 可一键临时旁路全部画面特效、旋转翻转、裁剪遮罩与实时混音；它不做分屏对照。

### 3.2 实时 GPU 画面特效与缩放插值预览

- 音视频的 `videoSourceHolder` 与图片工坊的预览纹理共用有界离屏代理 `ScaledSurface`（`qml/components/ScaledSurface.qml` → `ShaderEffectSource`，视频长边 `≤ 1920px`、图片 `≤ 640px`），避免 4K / 1600% 缩放时爆 FBO 显存。
- 着色器 `qrc:/shaders/video_fx.frag.qsb` 在单遍片元着色中实现全部缩放插值（`lanczos` / `bicubic` / `spline` / `bilinear` / `neighbor` / `single_pixel` / `box_average` / `area`，采样次数硬封顶 `4×4`）以及视频特效（亮度 / 对比度 / 饱和度 / 滤镜 / 模糊 / 锐化）。
- 视频缩放尺寸由外层 `videoStage`（`width`/`height`）与 `ScaledSurface` 直接呈现，屏幕空间翻转放在外层 `Scale` 变换，旋转放在内层 `videoInner`；顺序与 FFmpeg 的 `crop -> transpose -> scale -> eq -> filter` 一致。
- `ShaderEffectSource.live` 在视图可见期间常开，暂停状态切算法或拖滑块也会即时刷新。

### 3.3 实时混音试听

当 5 段 EQ、多级 `aecho` 混响、压缩器、限制器、响度标准化开启并播放时：

- 静音 `mediaPlayer.audioOutput`，避免和试听双声。
- `AudioPreviewEngine` 直接拉 FFmpeg，典型命令：`ffmpeg -re -ss <pos> -i <input> -vn -af <filters> -f s16le -ar 48000 -ac 2 pipe:1`。
- 实际采样格式 / 采样率 / 声道按 `QAudioSink` 协商结果（可能是 `s16be`）。
- PCM 直输 `QAudioSink`，画面与完整时间轴完全不中断；倍速不等于 1.0 时不再加 `-re`，交给管道背压控速。

### 3.4 小众格式兼容预览

- `FFmpegService::needsCompatProxy()` 识别 Qt `MediaPlayer` 易失败的冷门容器 / 编码 / 像素格式：`.rmvb`、`.mxf`、`.vob`、`.ts`、`.wmv`、`.flv`、`.wv`、`.ape`、`.dts`、`.ac3`、10-bit、`yuv444` 等。
- 先 `< 120ms` 抽首帧展示，同时后台生成可定位代理：
  - 已是 H.264 / yuv420p → 直接 `-c:v copy` 快速重封装；
  - 否则用 `ultrafast` 转成宽度上限 960 px 的代理（`scale='max(2,min(960,trunc(iw/2)*2))':-2`）。
- `MediaPlayer.onErrorOccurred` 与 2.2 秒无帧超时也会自动触发该回退。
- 最终导出始终直读原始 `inputPath`，代理只用于预览。

### 3.5 FFmpeg 路径解析（内置优先）

- 内置查找顺序：`<app-dir>/ffmpeg/`（或 `<app-dir>` / `bin/` / `ffmpeg/bin/`）里的 `ffmpeg(.exe)`；AppImage 同目录及其 `ffmpeg/` 也参与。
- 解析顺序：用户显式选择的二进制（`ffmpeg/user-choice=true`，设置页选路径 / 安装器写入）→ 随包内置（存在即用）→ 自动探测 / 旧配置 → PATH。
- 设置页不再有「优先使用内置 FFmpeg」开关：选路径本身就是覆盖。
- Windows nightly 打包固定版本的 BtbN FFmpeg n8.1.3 GPL shared（`ffmpeg/` 子目录，含 DLL 与许可证），见 `packaging/FFMPEG_BUNDLE.md`。
- 内置 FFmpeg 是独立进程，不链接进 MIT 的 FFChan；分发必须遵守 GPL 并提供对应源码。

### 3.6 编解码能力过滤

- `refreshVersion()` 缓存 `ffmpeg -encoders` / `-decoders`；UI 的容器 codec 列表必须经过 `filterAvailableCodecs()`，不得提供本机 FFmpeg 未编译的编码器。
- AMR：缺少 `libopencore_amrnb` 时隐藏 3GP AMR 与**整个 AMR 输出容器**，不要用 `copy` 伪造可选项。
- APV：仅当存在 `apv` 解码器时允许 `.apv` / 容器内 APV 输入；仅当 `apv_vulkan` 编码器存在且实际探测成功时开放 raw `apv` 与 MP4/MKV/MOV 的 APV 输出。
- APV 探测需 `-init_hw_device vulkan` + `format=yuv422p10le,hwupload`；APV 只接受 4:2:2 10-bit，传 `nv12` 会报 `Unsupported sw_format nv12 for APV`。

### 3.7 容器 / 编码 UI 约定

- 根目录 [CODECS.md](../../CODECS.md) 是格式支持的**权威说明**（容器、编码器、像素格式、速率控制、输入识别、兼容代理、自动兜底、已知限制）；新增 / 删除容器或编码器必须同步更新它。
- 当前额外覆盖的格式族：MP2、RMVB、H.263、Speex、DTS、MPEG-1 Part 2（`mpeg1video` + `m1v` + MP2）、M3U/M3U8（HLS）。
- 默认速率控制为**目标码率**（CRF 需显式切换）；硬件编码器紧跟软件 H.264/H.265，不沉底；容器 / 编码器按常用度排序。
- 非主流 / 复古编码器用 `makeUncommonOption()` 标记，容器用 `isUncommonContainer()` 标记；`AppComboBox` / 容器选择器显示「不推荐 / Not recommended」。MP4 的 Opus/MP3/FLAC/PCM 等少见搭配也会标记。
- HLS：`m3u8` / `m3u` 支持 `hlsTime`（1–60s）、`hlsListSize`（0–1000）、`hlsSegmentType`（MPEG-TS / fMP4）；自动加 `-force_key_frames`，fMP4 的 init 文件名必须相对播放列表目录。
- `libjxl_anim` 不作为转码目标：FFmpeg 没有可承载动画 JPEG XL 的 muxer（MKV/MP4/MOV/NUT 拒绝、AVI 退化成 rawvideo）。静态 JPEG XL 属于图片工坊。

### 3.8 字幕

- **多轨**：外挂文件 + 源内嵌轨，每条可设语言（ISO 639-2）/ 标题 / default / forced / 模式。
- **软字幕**：MP4 / MOV / MKV / WebM / HLS，带多语言元数据。
- **主 / 副双语烧录**：每轨独立字体 / 字号 / 颜色 / 描边 / 阴影 / 背景框 / 边距 / 对齐；`si=N` 支持内嵌轨；trim 用 `setpts` 偏移。
- **预览**：QML 实时近似预览（主 / 副两层），`ffmpeg.subtitleCues()` 缓存，不逐帧起进程。
- **默认样式**：字号 24、白色、黑色描边 1.5、无阴影 / 背景框、MarginH 10 / MarginV 20、底部居中；字体留空按语言自动（中文 `Noto Sans CJK SC`、日文 JP、韩文 KR、其他 `DejaVu Sans`）。
- **双语副轨默认**：同为白色，字号约主轨 80%（≥12），自动叠在主轨上方；只对未手动改过的样式生效。
- **交互**：字幕模式为「不烧录」时添加文件按钮禁用；每轨「样式」按钮在轨道卡片下方内嵌展开样式编辑器（字段同默认样式），卡片高度随内容增长并自动滚入视野；字体一行必须明确标注「字体」。
- **降级**：`sidecar`「仅外挂」模式已移除；烧录 + copy 自动改用容器兼容编码器；缺 libass 时按 烧录 → 软字幕 → 无 降级，并在 UI 显示原因。
- **数据**：选项经 `subtitleTracks` 传递；旧 `subtitlePath` / `subtitleMode` 键兼容历史 / 重试。容器矩阵见 `CODECS.md` 第八节。
- **演示素材**：`tools/demo/subtitle_demo.sh` 可生成单语 / 双语 / 特别样式 / 多软轨演示素材。

### 3.9 硬件加速

- 硬件加速 API 只在**设置页**（`SettingsPage.qml` / `SettingsHwAccelCard.qml`）选择；转码页（`ConvertPage.qml`）只保留单一开关并展示实际解析到的硬编器名称。
- 原生识别本机显卡厂商：Linux 读 `/sys/class/drm/card*/device/vendor`，Windows 调 DXGI `CreateDXGIFactory1` 并过滤软件渲染器，macOS 识别 Apple。
- 对候选硬编器做真实空编码探测（AMF/QSV/NVENC 传 `-pix_fmt nv12`，VA-API 传 `-vaapi_device` + `format=nv12,hwupload`）；不要在纯 AMD 机器上暴露 NVIDIA CUDA / NVENC。
- **厂商识别为空**（`unknownGpu`，例如 Optimus / 私有驱动下 `/sys/class/drm` 为空）时仍要探测三家候选，否则能用的 NVENC/QSV/AMF 会被静默漏掉；最终以真实探测结果为准。
- **Gen7 及更早的 Intel 核显（HD 4000 / Ivy Bridge 等）QSV 必然探测失败，这是预期**：BtbN / gyan 等现代构建都已从 Media SDK（`libmfx`）切到 oneVPL（`libvpl`），而 oneVPL 的 Media SDK 运行时最低支持第 5 代 Broadwell。`h264_qsv` 会出现在 `-encoders` 里但空编码初始化失败；不要为此放宽探测，也不要换成 BtbN/gyan 的新构建——都是 oneVPL，一样失败。理论上 2022-10 之前的 libmfx 构建（gyan 5.1.x full）可能救活 Gen7，但依赖系统保留老 MSDK 运行时（`libmfxhw64.dll`）且 FFmpeg 5.1 已 EOL，不作为推荐路径。这类机器要么走软件 H.264，要么走独显 AMF/NVENC。
- 设置页列出 `ffmpeg.hwDecoders`：`-decoders` 里带 `_cuvid/_qsv/_vaapi/_d3d11va/_dxva2/_videotoolbox/_vulkan/_v4l2m2m/_mediacodec` 后缀的**已编译**硬件解码器，不做逐编解码器实测。
- 同时列出 `ffmpeg.hwUnverifiedEncoders`：已编译但空编码探测失败的候选，灰显并解释原因，避免「为什么没显示」。`ffmpeg.hwEncoderProbeErrors` 取每个失败候选 FFmpeg stderr 的第一条真正错误行（去掉 `[enc @ 0x…]` 前缀、跳过 `Error while opening encoder…` / `Nothing was written…` 这类统一套话、截断到 160 字符），拼成一行行 `编码器 · 原因`，设置页与首次向导的硬件加速一步用可滚动的小窗原样展示——否则「已编译但不显示」会被误读成「FFmpeg 没编这个编码器」。
- Windows AMF：`av1_amf` 用 `-rc qvbr -qvbr_quality_level <crf>`；`h264_amf` / `hevc_amf` 用 `-rc cqp -qp_i <crf> -qp_p <crf>`（`h264_amf` 另加 `-qp_b`）。
- Windows MediaFoundation：候选 `h264_mf` / `hevc_mf` / `av1_mf`，**探测与转码都必须带 `-hw_encoding 1`**——不带这个开关，MF 会静默用软件 MFT，界面就会把 CPU 编码谎报成硬编。只有硬件 MFT 空编码通过才把 `mf` 加入 `hwAvailableHwApis`；编译期没有 mediafoundation 的 FFmpeg（Linux、部分精简构建）`-encoders` 里没有这些名字，候选自动落空。MF 没有 CRF，走 `-b:v`。
- **哪个 MFT 被选中由驱动枚举决定**：Intel 核显 + AMD 独显的实机（HD 4000 + 独显）上，`h264_mf` 选中的是 `AMDh264Encoder`（独显），并不会因为想用核显就换实现；排查时用 `-v verbose` 看 `MFT name`。
- MF 的**输入像素格式随驱动 MFT 而变**（有的只吃 `nv12`，有的吃 `yuv420p`，10-bit HEVC MFT 可能要 `p010le`）：探测按 `nv12 → yuv420p`（hevc 再试 `p010le`）逐个空编码，把成功的那个记进 `m_hwEncoderPixFmts`，转码时 `auto` 复用同一格式；不要在任何一处写死 `nv12`，否则会出现「探测通过、实际转码 format negotiation failed」。

## 4. 硬性规则（违反会坏）

- **不要把主 `MediaPlayer.source` 换成短片段**：时间轴 / 总时长 / 裁剪区都绑在完整文件上；换掉后定位跳变、时长错、导出区间错。
- **离屏层长边不能超过 1920px**：4K 素材放大到 800% 会瞬间分配巨大 FBO；症状是显存暴涨、画面卡死。
- **缩放 / 翻转在外层，旋转在内层**：两层混用会让预览方向和导出方向对不上。
- **混音试听必须静音 `mediaPlayer.audioOutput`**：否则原声和滤镜声叠在一起，听起来像破音。
- **导出永远直读 `inputPath`**：代理只有宽度 960 px 或 copy 重封装，拿它导出会降画质或参数错。
- **codec 列表必须走 `filterAvailableCodecs()`**：未编译的编码器出现在 UI 里，用户选中后 FFmpeg 直接报 unknown encoder。
- **AMR 缺库时整容器隐藏，不用 `copy` 伪造**：`copy` 需要源里已有 AMR 轨，普通输入必然失败。
- **APV 输出必须探测成功，且上传格式是 `yuv422p10le`**：写 `nv12` 会直接 `Unsupported sw_format`。
- **`unknownGpu` 仍要探测三家硬编**：静默漏掉能用的硬编比探测失败更难排查。
- **硬编 API 只在设置页选**：转码页再放一套选择会形成两个真源。
- **新增 / 删除容器或编码器必须同步 `CODECS.md`**：用户文档失真的第一来源就是这里。
- **改字幕默认样式必须同时改 C++ `force_style` 与 QML 近似预览**：否则预览和导出字形 / 位置不一致。
- **libass 缺失必须降级而不是失败**：否则整条转码到编码阶段才报滤波器不存在。

## 5. 常见改动怎么做

1. **加一个编码器**：`FfmpegCodecMatrix.cpp` 列表 → `FfmpegCodecMeta.cpp` 能力上限 / 备注 → `CODECS.md` → 若是硬编补 `FfmpegHwAccel.cpp` 后缀与探测 → 实转一次。
2. **加一个字幕参数**：`ConvertSubtitleLogic.js`（默认值 + payload）→ `FfmpegSubtitleStyle.cpp` 的 `force_style` → `ConvertVideoStage` 预览 → 用 `subtitle_demo.sh` 验证。
3. **改画面特效**：`shaders/video_fx.frag` + `ConvertVideoStage` 的 uniform → 导出侧 `FfmpegFilters.cpp` 用同参数 → 对比预览与导出。
4. **加 FFmpeg 选项**：`ConvertArgsLogic.js` / `ConvertFileLogic.js` 传参 → `Ffmpeg*Args.cpp` 拼命令 → 看一眼真实命令行。
5. **改硬编探测**：`FfmpegCapabilityProbe.cpp` 候选与探测参数 → `FfmpegHwAccel.cpp` 后缀映射 → 设置页卡片显示。

## 6. 验证

- 构建：`cmake --build build -j4`；冒烟（隔离环境，不会碰用户桌面）：`tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"`，期望 `EXIT=124`。
- 手动格式矩阵：RMVB / H.263 / Speex / DTS / M1V / HLS 各转一次，确认能播放；清单见 `.agents/TEST_METHODOLOGY.md`。
- 硬编：设置页确认 `hwDecoders` / `hwUnverifiedEncoders` 有内容，选 `auto` 转一小段，确认实际编码器名。
- 字幕：跑 `tools/demo/subtitle_demo.sh`，逐项看单语 / 双语 / 特别样式 / 多软轨。
- 本机 `/tmp` 是 tmpfs 且会被全量 codec matrix 写满时，构建 / 测试设置 `TMPDIR=/media/Coding/.ffchan-tmp`（仓库所在的 `/media` 数据盘），不要依赖 `/tmp` 剩余空间。
