# HLS 分片参数与字幕支持方案

> **Round-5 更新（2026-12-04）**：sidecar「仅外挂字幕」模式已移除；字幕改为多轨（外挂 + 内嵌、语言/标题/default/forced）、主/副双语烧录与每轨独立样式，trim 用 `setpts` 偏移；容器矩阵以 `CODEC.md` 11.2 为准。本文其余内容是当时的探测记录。


> 状态：HLS 分片参数、软字幕、烧录字幕（含字体/字号/语言）与 sidecar 外挂均已实现。
> 关联 [`CODEC.md`](../CODEC.md)。

## 1. HLS 分片参数（已实现）

`FFmpegService::buildTranscodeArgs()` 读取：

| 选项 | 默认 | 范围 | FFmpeg 参数 |
|---|---|---|---|
| `hlsTime` | 2 | 1–60 秒 | `-hls_time` |
| `hlsListSize` | 0 | 0–1000 | `-hls_list_size`（0 = 全部） |
| `hlsSegmentType` | `mpegts` | `mpegts` / `fmp4` | `-hls_segment_type` + `-hls_fmp4_init_filename` |

- 分片模板：`<output-stem>_%03d.ts`；fMP4 为 `<output-stem>_%03d.m4s`，init 为
  `<output-stem>_init.mp4`。
- **关键点**：非 copy 视频会追加
  `-force_key_frames "expr:gte(t,n_forced*<hlsTime>)"`。否则编码器 IDR 间隔可能远大于
  分片时长，`-hls_time 1` 实际只产生一个巨大分片。
- fMP4 的 `-hls_fmp4_init_filename` 必须是**相对文件名**：FFmpeg 会把它拼到播放列表
  所在目录；传绝对路径会被重复拼接并报 `Failed to open segment`。
- `-hls_playlist_type vod` 下 FFmpeg 会列出全部分片，`-hls_list_size` 只对直播式列表
  生效；UI 仍暴露该参数并注明“VOD 通常保留全部”。
- UI：ConvertPage 的 Video 页在选中 `m3u8`/`m3u` 时显示“分片时长 / 分片数量 / 分片格式”。

## 2. 字幕支持：两种模式

### 2.1 软字幕（可开关，推荐用于归档）

把字幕作为独立流封装，播放器可关/切换语言。需要按容器选择字幕编码器：

| 容器 | 推荐字幕编码 | 备注 |
|---|---|---|
| MP4 / M4V / MOV | `mov_text`（tx3g） | 兼容性最好；ASS 样式会丢失 |
| MKV / MKA | `srt` / `ass` / `webvtt` / `copy` | 支持样式、字体附件、多语言 |
| WebM | `webvtt` | 只支持 WebVTT |
| TS | `dvbsub` / `dvb_teletext` | 广播字幕；不是 WebVTT |
| HLS（m3u8） | `webvtt` + 独立 subtitle rendition | 必须生成 master playlist |
| AVI / FLV / WMV / ASF / RM / RMVB / AMV / M1V | 无标准软字幕 | 只能烧录或外挂 |

### 2.2 烧录字幕（burn-in，推荐用于 HLS/分享）

`-vf "subtitles=<file>"` 把字幕画进画面：

- 所有视频容器（包括 HLS 的 MPEG-TS 分片）都能用；
- 字幕不可关闭，样式由 SRT/ASS 或 `force_style` 决定；
- 对 `-c:v copy` 无效，必须重新编码；
- 路径含空格/冒号/逗号/方括号时需要正确转义。

## 3. HLS 字幕的 FFmpeg 结构（已探测）

单变体 HLS 只写 `out.m3u8`；带字幕时必须写 master + 变体 + WebVTT 播放列表：

```bash
ffmpeg -i input.mp4 -i subs.srt \
  -map 0:v -map 0:a -map 1:s \
  -c:v libx264 -c:a aac -c:s webvtt \
  -f hls -hls_time 2 -hls_playlist_type vod \
  -master_pl_name master.m3u8 \
  -var_stream_map "v:0,a:0,s:0,sgroup:subs" \
  -hls_segment_filename "out_%v_%03d.ts" \
  out_%v.m3u8
```

产物：

- `master.m3u8`：含 `#EXT-X-MEDIA:TYPE=SUBTITLES,...,URI="out_0_vtt.m3u8"` 和
  `#EXT-X-STREAM-INF:...,SUBTITLES="subs"`；
- `out_0.m3u8` + `.ts` 分片；
- `out_0_vtt.m3u8` + `.vtt` 分片。

如果只做 `-c:s webvtt` 而不写 master/`var_stream_map`，FFmpeg 会生成孤立的
`out_vtt.m3u8`，主播放列表不会引用它，播放器看不到字幕。

## 4. 已落地步骤

1. `FFmpegService` 已增加选项：
   - `subtitlePath`（空 = 无字幕）
   - `subtitleMode`：`soft` / `burn` / `sidecar`
   - `subtitleLanguage`、`subtitleTitle`
2. 参数拼接（已实现）：
   - 软字幕：追加 `-i <subtitle>`，`-map 1:s`，按容器选 `-c:s`；
   - 烧录：在视频滤镜链末尾追加 `subtitles=...`，禁止 `copy`；
   - HLS：软字幕自动切换为 master/variant/var_stream_map 结构；
   - sidecar：只复制 `.srt/.vtt/.ass` 到输出旁，不重新封装。
3. UI（已实现）：
   - ConvertPage 增加“字幕文件”选择（`*.srt *.ass *.ssa *.vtt`）；
   - 模式下拉：软字幕 / 烧录 / 仅外挂；
   - 不支持的容器禁用软字幕并提示。
4. 测试（已实现）：
   - 每个支持软字幕的容器做真实封装 + ffprobe `codec_type=subtitle` + 解码；
   - HLS 检查 master 的 `EXT-X-MEDIA` 与 `EXT-X-STREAM-INF`；
   - 烧录字幕用抽帧对比（画面底部出现文字）。
5. 文档（已实现）：更新 `CODEC.md` 的字幕矩阵与 `AGENTS.md` 维护清单。

## 5. 当前限制

- 软字幕在 TS/AVI/FLV/WMV/ASF/RM/RMVB/AMV/M1V 上无标准编码，UI 会提示并回退烧录；
- 烧录字幕会重新编码画面；`copy` 会被服务改成 `libx264`；
- HLS 软字幕会生成 master + variant + WebVTT 播放列表，删除任务只清理播放列表，分片需手动清理；
- 字体查找依赖系统已安装字体，缺少 CJK 字体时会出现方框；
- sidecar 在任务入队时复制，若之后取消/失败，字幕文件仍会留在输出目录。
