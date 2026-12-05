# 媒体转码与预览（convert + ffmpeg）

范围：`qml/pages/convert/`、`src/services/ffmpeg/`、`AudioPreviewEngine`、`video_fx.frag`、`CODECS.md` 的落地规则。
格式能力的**权威清单**仍是根目录 [`CODECS.md`](../../CODECS.md)，本文只写「改代码时不能违反什么」。

## 音视频预览管线

- **严禁把主 `MediaPlayer.source` 替换成短临时片段来预览混音或滤镜**：主 `mediaPlayer` 始终绑定完整原文件（或小众格式的完整兼容代理 `compatProxyPath`），保证时间轴、总时长、裁剪区和任意定位始终稳定。
- **实时 GPU 画面特效**：`VideoOutput` 常驻开启有界离屏层（长边 `≤ 1920px`，避免 4K / 800% 缩放爆 FBO 显存），配合预编译着色器 `qrc:/shaders/video_fx.frag.qsb` 实时渲染亮度/对比度/饱和度/滤镜（含反色）/模糊/锐化。缩放与屏幕空间翻转放在外层 `videoStage`，旋转放在内层 `videoInner`（与 FFmpeg `crop -> transpose -> hflip/vflip` 顺序一致）。由于 `layer.enabled` 保持常开，暂停状态下拖动滑块也会即时刷新。
- **实时混音试听**：当 5 段 EQ、多级 `aecho` 混响、压缩器、限制器、响度标准化开启并播放时，静音 `mediaPlayer.audioOutput`，由 `AudioPreviewEngine` 拉起 `ffmpeg -re -ss <pos> -i <input> -vn -af <filters> -f s16le -ar 48000 -ac 2 pipe:1` 直输 `QAudioSink`，画面与完整时间轴完全不中断。
- **小众格式兼容预览**：`FFmpegService::needsCompatProxy()` 识别 Qt `MediaPlayer` 易失败的冷门容器/编码/像素格式（如 `.rmvb`、`.mxf`、`.vob`、`.ts`、`.wmv`、`.flv`、`.wv`、`.ape`、`.dts`、`.ac3`、10-bit / `yuv444` 等），先在 `<120ms` 内抽首帧展示，同时后台生成可定位代理（已是 H.264/yuv420p 时直接 `-c:v copy` 快速重封装，否则 `ultrafast` 960p 转码）。`MediaPlayer.onErrorOccurred` 与 2.2 秒无帧超时也会自动触发该回退。最终导出始终直读原始 `inputPath`。
- **原视频切换**：`showOriginalVideo` 一键临时旁路全部画面特效、旋转翻转、裁剪遮罩与实时混音，不做分屏对照。

## FFmpeg 路径解析（内置优先）

- 查找顺序：`<app-dir>/ffmpeg/`（或 `<app-dir>` / `bin/`）的内置 `ffmpeg(.exe)` → 设置里的 `ffmpeg-path` → 系统 `PATH`。
- 解析顺序：**用户显式选择的二进制**（`ffmpeg/user-choice=true`，设置页选路径/安装器写入）→ **随包内置的 FFmpeg**（存在即用）→ 自动探测/旧配置 → PATH。设置页不再有“优先使用内置”开关：选择路径本身就是覆盖。
- Windows nightly 会打包固定版本的 BtbN FFmpeg n8.1.3 GPL shared（`ffmpeg/` 子目录，含 DLL 与许可证）；见 `packaging/FFMPEG_BUNDLE.md`。
- 内置 FFmpeg 是独立进程，不链接进 MIT 的 FFChan；分发时须遵守 GPL 并提供对应源码。

## 编解码能力过滤

- `refreshVersion()` 缓存 `ffmpeg -encoders` / `-decoders`；UI 的容器 codec 列表必须经过 `filterAvailableCodecs()`，不得提供本机 FFmpeg 未编译的编码器。
- AMR：缺少 `libopencore_amrnb` 时隐藏 3GP AMR 与 **整个 AMR 输出容器**，不要用 `copy` 伪造可选项。
- APV：仅当存在 `apv` 解码器时允许 `.apv`/容器内 APV 输入；仅当 `apv_vulkan` 编码器存在且实际探测成功时开放 raw `apv` 与 MP4/MKV/MOV 的 APV 输出；命令需 `-init_hw_device vulkan` + `format=nv12,hwupload`。

## 格式支持：容器 / 编码 / HLS / 字幕（权威说明在 CODECS.md）

- 根目录 [`CODECS.md`](../../CODECS.md) 是格式/编码器支持的**权威说明**：容器、编码器、像素格式、速率控制、输入识别、兼容代理、自动兜底与已知限制都在其中。新增/删除容器或编码器时必须同步更新该文件。
- 当前额外覆盖的格式族：MP2、RMVB、H.263、Speex、DTS、MPEG-1 Part 2（`mpeg1video` + `m1v` + MP2）、M3U/M3U8（HLS）。
- UI 约定：默认速率控制为**目标码率**（CRF 需显式切换）；硬件编码器紧跟软件 H.264/H.265，不沉底；容器/编码器按常用度排序。非主流/复古编码器用 `makeUncommonOption()` 标记，容器用 `isUncommonContainer()` 标记，`AppComboBox`/容器选择器显示“不推荐 / Not recommended”；MP4 的 Opus/MP3/FLAC/PCM 等少见搭配也会标记。
- HLS：`m3u8`/`m3u` 支持 `hlsTime`（1–60s）、`hlsListSize`（0–1000）、`hlsSegmentType`（MPEG-TS/fMP4）；自动 `-force_key_frames`，fMP4 init 文件名必须相对播放列表目录。
- 字幕：多轨（外挂文件 + 源内嵌轨，每条可设语言 ISO 639-2/标题/default/forced/模式）、软字幕（MP4/MOV/MKV/WebM/HLS，多语言元数据）、主/副双语烧录（每轨独立字体/字号/颜色/描边/阴影/背景框/边距/对齐，`si=N` 支持内嵌轨，trim 用 `setpts` 偏移）、播放画面 QML 实时近似预览（主/副两层，`ffmpeg.subtitleCues()` 缓存，不逐帧起进程）。**默认样式**：字号 24、白色、黑色描边 1.5、无阴影/背景框、MarginH 10 / MarginV 20、底部居中，字体留空按语言自动（中文 Noto Sans CJK SC / 日文 JP / 韩文 KR / 其他 DejaVu Sans）；**双语副轨**默认同为白色、字号约主轨 80%（≥12）并自动叠在主轨上方（仅对未手动改过的样式生效）。字幕模式为「不烧录」时添加文件按钮禁用；每轨「样式」按钮在轨道卡片下方内嵌展开样式编辑器（字体/字号/颜色/描边/阴影/背景框/边距/对齐，卡片高度随内容增长并自动滚入视野），字体一行必须明确标注「字体」。`tools/demo/subtitle_demo.sh` 可生成单语/双语/特别样式/多软轨演示素材。**sidecar「仅外挂」模式已移除**；烧录+copy 自动改用容器兼容编码器；缺 libass 时按 烧录→软字幕→无 降级并在 UI 显示原因。选项经 `subtitleTracks` 传递，旧 `subtitlePath/subtitleMode` 键兼容历史/重试。容器矩阵见 `CODECS.md` 第八节。
- `libjxl_anim` 不作为转码目标：FFmpeg 没有可承载动画 JPEG XL 的 muxer（MKV/MP4/MOV/NUT 拒绝、AVI 退化成 rawvideo）；静态 JPEG XL 属于图片工坊。
- 手动验证：RMVB/H.263/Speex/DTS/M1V/HLS 各转一次，确认能播放；清单见 `.agents/TEST_METHODOLOGY.md`。
- 本机 `/tmp` 为 tmpfs 且会被全量 codec matrix 写满时，构建/测试请设置
  `TMPDIR=/media/Coding/.ffchan-tmp`（位于仓库所在的 `/media` 数据盘），不要依赖 `/tmp` 的剩余空间。

## 硬件加速

- 硬件加速 API 仅在**设置页**（`SettingsPage.qml`）选择，转码页（`ConvertPage.qml`）只保留单一开关并展示实际解析到的硬编器名称。
- 原生识别本机显卡厂商（Linux 读取 `/sys/class/drm/card*/device/vendor`，Windows 调用 DXGI `CreateDXGIFactory1` 并过滤软件渲染器，macOS 识别 Apple），并对候选硬编器做真实空编码探测（AMF/QSV/NVENC 传 `-pix_fmt nv12`，VA-API 传 `-vaapi_device` + `format=nv12,hwupload`）。不要在纯 AMD 机器上暴露 NVIDIA CUDA / NVENC。**厂商识别为空（unknownGpu，例如 Optimus / 私有驱动下 `/sys/class/drm` 为空）时仍要探测三家的候选**，否则能用的 NVENC/QSV/AMF 会被静默漏掉——最终以真实探测结果为准。
- 设置页同时列出 `ffmpeg.hwDecoders`（`-decoders` 里带 `_cuvid/_qsv/_vaapi/_d3d11va/_dxva2/_videotoolbox/_vulkan/_v4l2m2m/_mediacodec` 后缀的**已编译**硬件解码器，不做逐编解码器实测）和 `ffmpeg.hwUnverifiedEncoders`（已编译但空编码探测失败的候选，灰显并解释原因），避免“为什么没显示”这类疑问。
- Windows AMF 注意：`av1_amf` 使用 `-rc qvbr -qvbr_quality_level <crf>`，而 `h264_amf` / `hevc_amf` 使用 `-rc cqp -qp_i <crf> -qp_p <crf>`。
