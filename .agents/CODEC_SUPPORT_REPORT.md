# 编解码器 / 容器支持追加报告（2026-12-03）

> 基线：`04c7da3` + 工作区并行改动
> 关联文档：根目录 [`CODEC.md`](../CODEC.md)（权威支持矩阵）、
> `.agents/RETRO_EXTREME_REPORT.md`（复古编码器极限测试）
> 环境：Linux x86_64、Qt 6.12.1、FFmpeg n9.1

## 1. 本次追加的格式

| 类别 | 新增 | 说明 |
|---|---|---|
| 视频编码 | H.263 (`h263`) | 3GP/AVI/MOV/MKV；固定 CIF 352×288、仅码率 |
| 视频编码 | MPEG-1 Part 2 (`mpeg1video`) | mpg/vob 已有；新增裸 `m1v` 容器 |
| 视频容器 | RMVB (`rmvb`) | 与 RM 共用 RV10/RV20；输出强制 `-f rm` |
| 视频容器 | HLS (`m3u8` / `m3u`) | libx264/libx265 + AAC/MP3/AC-3，自动分片 |
| 音频编码 | MP2 (`mp2`) | 新增 `mp2` 容器，并挂到 WAV/MOV/AVI/TS/MPG/VOB/MKV/MKA/NUT |
| 音频编码 | Speex (`libspeex`) | 新增 `spx` 容器；OGG/MKV 已有 |
| 音频编码 | DTS (`dca`) | 新增裸 `dts` 容器；MKV/MKA/NUT 已有 |
| 输入 | M3U/M3U8 | `isMediaFile`、兼容代理、文件过滤器；HLS 输入 |
| 移除 | `libjxl_anim` | FFmpeg 无 muxer（MKV/MP4/MOV/NUT 拒绝，AVI 退化为 rawvideo） |

## 2. 覆盖补齐与“不推荐”标签

- 补齐了此前只挂单一容器的有效组合：
  - Cinepak → MKV/NUT（原 AVI/MOV）；
  - MS Video 1 → MKV/NUT（原 AVI）；
  - RPZA → AVI/MKV/NUT（原 MOV）；
  - SVQ1 → AVI/MKV/NUT（原 MOV）；
  - H.263/H.263+ → NUT；DV → MXF。
- 上述组合均已用真实 FFmpeg 编码 + ffprobe codec_name + 完整解码验证
  （`tst_extra_formats::expandedRetroMuxing`）。
- MP4 补充旧编码：MPEG-1/2 Video、MJPEG、Vorbis、DTS 与更多 PCM 变体；
  MP3 容器经探测只能容纳单个 MP3 流（MP2 被 muxer 拒绝）。
- 非主流/复古编码器在 UI 下拉框中显示小号 **“不推荐 / Not recommended”** 标签：
  `makeUncommonOption()` 在选项映射中写入 `uncommon: true`，`AppComboBox` 在
  当前值与弹出列表两处渲染徽标。当前覆盖 Cinepak、MS Video 1、qtrle、RPZA、SVQ1、
  MS-MPEG-4 v2/v3、WMV1、H.263/H.263+、ZMBV、FlashSV、RV10/RV20、DV、H.261、AMV，
  以及 MP2、PCM u8、Microsoft ADPCM、Nellymoser、GSM、RealAudio、AMV ADPCM、Speex、DTS。
  标签只影响展示，不影响选中/编码。

## 3. 关键规则与兜底

- **能力过滤**：所有列表仍经 `filterAvailableCodecs()`；本机未编译的编码器不出现。
- **H.263**：固定 CIF 352×288（`tuneRetroVideo` 与 H.261 共用），25 fps 兜底，仅码率。
- **RMVB**：`-f rm` 解决 FFmpeg 不认识 `.rmvb` 扩展名的问题；视频仍为 RV10/RV20。
- **MP2**：容器/编码器排序在主流项之后；码率 32–384 kbps；采样率 16/22.05/24/32/44.1/48 kHz；>2 声道降为 2。
- **Speex**：8/16/32 kHz；>2 声道降为 2。
- **DTS**：自动 `-strict -2`；裸 `.dts` 码率映射 384/768/1536 kbps，5.1 至少 768；采样率 22.05/32/44.1/48 kHz；>6 声道降为 6。
- **HLS**：`-f hls -hls_time 2 -hls_list_size 0 -hls_playlist_type vod`，分片 `<stem>_%03d.ts`；`canStreamCopy()` 对 H.264/HEVC + AAC/MP3/AC-3 返回 true。
- **UI 排序**：容器与编码器按常用度排序；MP2/SPX/DTS 位于末尾，MPG/VOB 的 MP2 保持首位。

## 3. HLS 分片参数与字幕

- 已实现 HLS 分片参数：`hlsTime`（1–60 秒）、`hlsListSize`（0–1000）、
  `hlsSegmentType`（MPEG-TS / fMP4）；自动 `-force_key_frames`，fMP4 生成
  `<stem>_init.mp4`，UI 在选中 m3u8/m3u 时显示三项控件。
- 字幕：已实现字幕文件输入、软字幕封装、烧录字幕（字体/字号/语言）、sidecar 外挂与
  HLS WebVTT rendition；不支持软字幕的容器自动回退烧录。方案与限制见 `.agents/HLS_SUBTITLE_PLAN.md`、
  `CODEC.md` 第 11.2 节。
- 新增 `tst_extra_formats::hlsSegmentOptions` 覆盖 fMP4/分片时长/force keyframes；
  `hlsExtremes` 覆盖多分片、stream copy、纯音频 HLS 与 HLS 烧录；
  `subtitleSupport` 覆盖 MP4 mov_text、MKV subrip、烧录字体/字号、语言字体回退、
  AVI 回退烧录、HLS master playlist 与 sidecar 复制；共 15/15 通过。
- 默认速率控制改为目标码率；硬件编码器移到软件 H.264/H.265 之后；容器与
  MP4 的 Opus/MP3/FLAC/PCM 等“常见编码 + 少见搭配”都显示“不推荐”标签。

## 4. 主要修改文件

- `src/services/FFmpegService.cpp`：容器/编码器列表、能力位、参数兜底、`canStreamCopy`、输入识别、HLS/RMVB 参数、移除 `libjxl_anim`。
- `qml/components/AppComboBox.qml`：渲染 `uncommon` 小标签；
- `qml/pages/ConvertPage.qml`：新增字幕文件/模式/字体/字号/语言控件与 HLS 分片控件；
- `qml/pages/ConvertPage.qml`：MP2 自定义码率上限（384）、`retroSpecHint`、`*.mp2` 过滤器；其他过滤器由并行会话补 `*.m3u *.m3u8 *.spx *.m1v *.m2v`。
- `qml/pages/HomePage.qml`：All Supported 过滤器补 `*.mp2 *.m3u *.m3u8 *.m1v *.m2v`。
- `translations/{en,zh_CN}.json`：`convert.retroSpec.*`（DV/H.261/AMV/H.263+/SVQ1/RealVideo/Cinepak/MS Video 1）。
- `tests/unit/tst_extra_formats.cpp`：11 个测试槽，覆盖 RMVB/H.263/Speex/DTS/M1V/HLS/MP4 旧编码/扩展复古组合/HLS 分片参数。
- `tests/unit/tst_mp2_support.cpp`：5 个测试槽，覆盖 MP2 列表/编码/钳制/输入/stream copy。
- `tests/unit/tst_retro_extreme.cpp`、`tests/unit/tst_capability_filter.cpp`、`tests/gui/tst_qml_smoke.cpp`：复古极限、能力门控、UI 能力/排序用例。
- `CODEC.md`：新增权威支持矩阵，补充“精选组合”原则、“不推荐”标签、MP4 旧编码、HLS 分片参数与字幕矩阵。
- `.agents/HLS_SUBTITLE_PLAN.md`：HLS 分片/字幕的探测结果与落地方案。
- `AGENTS.md`：补充“格式支持与 CODEC.md 维护”说明。

## 5. 验证结果

| 项目 | 结果 |
|---|---|
| `tst_extra_formats` | 15/15 PASS |
| `tst_mp2_support` | 7/7 PASS |
| `tst_ffmpeg_service` | 122 PASS / 1 SKIP |
| `tst_qml_smoke` | 19/19 PASS（含 MP2 与复古 UI 截图） |
| `tst_retro_extreme` | 11/11 PASS（此前构建） |
| `tst_capability_filter` | 6/6 PASS（此前构建） |
| `python3 tools/lint/run_lint.py --all` | 7/7 PASS，0 findings（最新一次） |
| 全量 ctest | 见本轮运行结果；与本轮格式改动无关的并行会话问题需单独看 |

## 6. ENOSPC 事故记录（/tmp）

- 现象：构建/测试时 `ENOSPC`，但 `df -h /media/Coding` 仍有大量空间；实际是 **`/tmp` tmpfs（12G）被写满**。
- 原因：全量 codec matrix（约 1700+ 组合）+ 4 并行 ctest + 多个并行会话的 AppImage/Qt 临时目录。
- 影响：部分构建/测试中断；一次 Python 批量编辑被中断，但源码经行数/尾部校验完好。
- 处理：清理 `/tmp/CodecMatrixTest-*`、`/tmp/tst_*` 等；重启后 `/tmp` 自动清空。
- 预防：测试/构建使用 `TMPDIR=/media/Coding/.ffchan-tmp`，它位于 `/media/Coding`（50G 空闲），不再占用 tmpfs。

## 7. 已知限制

- HLS 输出会留下 `*_%03d.ts` 分片；任务删除不会自动删除分片。
- RMVB 仅支持 RV10/RV20（FFmpeg 无 RV30/RV40 编码器）。
- H.263/H.261/AMV/DV 为固定规格，用户自定义尺寸会被自动覆盖。
- 裸 `.dts`、`.spx`、`.m1v` 的播放器兼容性取决于外部播放器。
- `libjxl_anim` 不再作为转码目标；图片工坊负责静态/动画 JPEG XL 导出。
