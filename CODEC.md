# FFChan 格式与编解码器支持矩阵

> 本文是 FFChan 媒体转码能力的**权威清单**。任何新增/删除容器、编码器、像素格式或
> 兜底规则时，必须同步更新本文、`src/services/FFmpegService.cpp` 与 `tests/unit/tst_*`。
>
> 基线：`04c7da3` + 本轮工作区改动（2026-12-03）。
> 本机验证环境：Linux x86_64、Qt 6.12.1、FFmpeg n9.1（`/usr/bin/ffmpeg`）。
> 其他平台以本机 FFmpeg 的 `-encoders` / `-decoders` 实测为准，
> 列表会经过 `filterAvailableCodecs()` 自动裁剪。

---

## 1. 能力判定与通用规则

### 1.1 不暴露未编译的编码器

`FFmpegService::refreshVersion()` 缓存：

- `ffmpeg -encoders` → `m_availableEncoders`；
- `ffmpeg -decoders` → APV 输入能力；
- 真机硬编探测 → `m_hwEncoders` / `m_availableHwApis`。

`compatibleVideoCodecs()` / `compatibleAudioCodecs()` 返回的每一项都会经过
`filterAvailableCodecs()`：本机没有编译的编码器自动隐藏（`copy` / `none` 除外）。
因此不同发行版/内置 FFmpeg 的列表可能比本文短，但不会出现“下拉框里有、一点就失败”。

### 1.2 容器可编码性优先

即使编码器存在，容器 muxer 本身不支持的组合也不会提供。例如：

- `h263p` 只出现在 MOV/AVI/MKV/NUT（3GP/FLV muxer 不接受 H.263+）；
- `rv10`/`rv20` 只出现在 RM/RMVB（Matroska 不支持 RealVideo，AVI 会退化成 rawvideo）；
- `mp2` 不出现在 MP4/WebM/FLV/WMV/3GP；
- `libjxl_anim` **已移除**：FFmpeg 没有可承载动画 JPEG XL 的 muxer
  （MKV/MP4/MOV/NUT 均报错，AVI 只写出 rawvideo）。静态 JPEG XL 导出属于图片工坊。

### 1.3 速率控制约定

- **默认使用目标码率**（`rateMode=bitrate`）；CRF/QP 需要用户显式切换。
- 视频能力位：

- `supportsRateControl=false`：固定量化/无损，UI 同时隐藏 CRF 与码率；
- `supportsRateControl=true && supportsCrf=false`：仅目标码率，UI 隐藏 CRF，
  `buildTranscodeArgs()` 即使收到 `rateMode=crf` 也会自动发 `-b:v`；
- `supportsCrf=true`：CRF/QP 或码率二选一。

音频能力位：

- `supportsBitrate=false`：无损或固定码率（PCM、ADPCM、GSM、Nellymoser、RealAudio、
  AMV ADPCM、AMR-NB），UI 隐藏码率控件；
- `supportsVbrQuality=true`：libmp3lame / libvorbis；
- `supportsCompressionLevel=true`：FLAC / WavPack。

---

## 2. 输出容器

### 2.1 视频容器（按 UI 常用度排序）

| 容器 | 扩展名 | 说明 |
|---|---|---|
| `mp4` | .mp4 | 主流；H.264/H.265/AV1/VVC/VP9（视编码器可用性） |
| `mkv` | .mkv | 通用封装；额外支持 ProRes、DNxHD、FFV1、无损与复古编码 |
| `mov` | .mov | QuickTime；ProRes、qtrle/rpza/svq1、DV、H.263 等 |
| `webm` | .webm | VP8/VP9/AV1 + Vorbis/Opus |
| `avi` | .avi | 经典 AVI；Cinepak、MS Video 1、MS-MPEG-4、H.263、ZMBV、DV 等 |
| `flv` | .flv | H.264 / FLV1 / Flash Screen Video；Nellymoser 音频 |
| `ts` | .ts | MPEG-TS；H.264/H.265/VVC/MPEG-2 + AAC/MP3/AC-3/E-AC-3/MP2 |
| `m4v` | .m4v | H.264（含硬编）+ AAC/ALAC/AC-3/E-AC-3 |
| `wmv` / `asf` | .wmv / .asf | WMV2/WMV1/H.264/MPEG-4/MS-MPEG-4 |
| `mpg` / `vob` | .mpg / .vob | MPEG-2 / MPEG-1 Video + MP2/AC-3 |
| `3gp` | .3gp | H.264 / MPEG-4 / H.263 + AAC/AMR-NB（有编码器时） |
| `ogv` | .ogv | Theora / VP8 + Vorbis/Opus/FLAC/Speex |
| `mxf` | .mxf | 广播；MPEG-2 / DNxHD / VC-2 / H.264 + PCM |
| `f4v` | .f4v | H.264 + AAC/MP3 |
| `nut` | .nut | FFmpeg 通用容器；等同 MKV 的扩展编码集 |
| `rm` / `rmvb` | .rm / .rmvb | RealMedia；RV10/RV20 + AC-3/AAC/RealAudio |
| `amv` | .amv | AMV 玩具格式；H.263 变体 + ADPCM IMA AMV |
| `m1v` | .m1v | 裸 MPEG-1 Part 2 视频（无音轨） |
| `m3u8` / `m3u` | .m3u8 / .m3u | HLS：播放列表 + MPEG-TS 分片 |
| `apv` | .apv | 仅当 `apv_vulkan` 实测可用时出现；裸 APV 视频 |

### 2.2 音频容器（按 UI 常用度排序）

| 容器 | 扩展名 | 说明 |
|---|---|---|
| `mp3` | .mp3 | MP3 |
| `m4a` | .m4a | AAC / ALAC |
| `flac` | .flac | FLAC 无损 |
| `wav` | .wav | PCM / ADPCM / GSM / G.711 / MP2 |
| `opus` | .opus | Opus |
| `aac` | .aac | AAC |
| `ogg` | .ogg | Vorbis / Opus / FLAC / Speex |
| `ac3` | .ac3 | Dolby AC-3 |
| `aiff` | .aiff | PCM BE |
| `wma` | .wma | WMAv2 / WMAv1 / MP3 |
| `mka` | .mka | Matroska 音频；等同 MKV 音频集 |
| `wv` | .wv | WavPack |
| `caf` | .caf | ALAC / PCM |
| `amr` | .amr | AMR-NB；缺少编码器时整个容器隐藏 |
| `au` | .au | PCM BE |
| `mp2` | .mp2 | MPEG Audio Layer II |
| `spx` | .spx | Ogg Speex |
| `dts` | .dts | 裸 DTS（DCA） |

---

## 3. 视频编码器

### 3.1 主流 / 现代编码器

| 编码器 ID | 显示名 | 容器 | 速率控制 | 像素格式 | 备注 |
|---|---|---|---|---|---|
| `libx264` | H.264 · libx264 | mp4/mkv/mov/avi/flv/ts/m4v/wmv/asf/f4v/mxf/m3u8/m3u… | CRF + 码率 | auto, yuv420p, yuv422p, yuv444p, yuv420p10le | 最常用默认 |
| `libx265` | H.265 / HEVC | mp4/mkv/mov/ts/m3u8/m3u… | CRF + 码率 | auto, yuv420p, yuv420p10le, yuv422p10le, yuv444p, yuv444p10le | |
| `libsvtav1` | AV1 · libsvtav1 | mp4/mkv/webm/nut | CRF + 码率 | 同 HEVC 组 | 支持 tile 参数 |
| `libaom-av1` | AV1 · libaom-av1 | mp4/mkv/webm/nut | CRF + 码率 | 同 HEVC 组 | |
| `librav1e` | AV1 · librav1e | mp4/mkv/webm/nut | QP + 码率 | 同 HEVC 组 | |
| `libvvenc` | H.266 / VVC | mp4/mkv/ts/nut | QP + 码率 | 同 HEVC 组 | 需要本机编译 |
| `libvpx-vp9` | VP9 · libvpx-vp9 | webm/mp4/mkv/nut | CRF + 码率 | 同 HEVC 组 | 支持 row-mt/tile |
| `libvpx` | VP8 · libvpx | webm/ogv | CRF + 码率 | auto, yuv420p | |
| `libtheora` | Theora | ogv | 仅码率 | yuv420p | |
| `flv` | FLV1 · Sorenson | flv | 仅码率 | yuv420p | |
| `mpeg2video` | MPEG-2 | mp4/mpg/vob/ts/mxf | 仅码率 | yuv420p | MXF 为广播档 |
| `mpeg1video` | MPEG-1 Video | mp4/mpg/vob/m1v | 仅码率 | yuv420p | MPEG-1 Part 2 |
| `mpeg4` | MPEG-4 / Xvid | mp4/avi/3gp/wmv/asf/mov | 仅码率 | yuv420p | |
| `mjpeg` | Motion JPEG | mp4/avi | 仅码率 | auto, yuvj420p, yuvj422p, yuvj444p | |
| `prores_ks` | Apple ProRes | mov/mkv/nut | 固定 | auto, yuv422p10le, yuv444p10le, yuva444p10le | |
| `dnxhd` | Avid DNxHR | mxf/mkv/nut | 固定 | auto, yuv422p, yuv422p10le, yuv444p10le | 强制 `dnxhr_hq` |
| `cfhd` | GoPro CineForm HD | avi/mov/mkv/nut | 固定 | auto, yuv422p10le, gbrp12le, gbrap12le | |
| `vc2` | SMPTE VC-2 / Dirac | mxf/mov/mkv/nut | 固定 | yuv420p（默认列表） | |
| `ffv1` | FFV1 归档无损 | avi/mkv/nut | 无损 | auto, yuv420p, yuv422p10le, yuv444p10le, bgra, rgb48le | 支持 slices |
| `utvideo` / `magicyuv` / `huffyuv` | Ut Video / MagicYUV / HuffYUV | avi/mkv/nut | 无损 | auto, yuv420p, yuv422p, rgb24, rgba | |
| `apv_vulkan` | APV（硬件） | apv/mp4/mkv/mov | QP | 无 `-pix_fmt` | 需 Vulkan 实测成功 |

### 3.2 复古 / 经典编码器

| 编码器 ID | 显示名 | 容器 | 速率控制 | 像素格式 | 规格兜底 |
|---|---|---|---|---|---|
| `cinepak` | Cinepak | avi/mov/mkv/nut | 固定 | rgb24, gray | 宽高按 **4** 对齐 |
| `msvideo1` | Microsoft Video 1 | avi/mkv/nut | 固定 | rgb555le | 宽高按 **4** 对齐 |
| `qtrle` | QuickTime Animation | mov | 无损 | rgb24, argb, rgb555be, gray | 1×1 可直接编码 |
| `rpza` | Apple Video | mov/avi/mkv/nut | 固定 | rgb555be | 输出实际为 rgb555le（FFmpeg 自动转换） |
| `svq1` | Sorenson Video 1 | mov/avi/mkv/nut | 固定 | yuv410p | 宽高按 **4** 对齐；上限 **2560×1440**（4K 会触发断言崩溃） |
| `msmpeg4v2` | MS MPEG-4 v2 | avi/wmv/asf | 仅码率 | yuv420p | 宽高按 2 对齐 |
| `msmpeg4` | MS MPEG-4 v3 | avi/wmv/asf | 仅码率 | yuv420p | 宽高按 2 对齐 |
| `wmv1` | WMV1 | wmv/asf | 仅码率 | yuv420p | 宽高按 2 对齐 |
| `h263` | H.263 | 3gp/avi/mov/mkv/nut | 仅码率 | yuv420p | 固定 **CIF 352×288**、25 fps 兜底 |
| `h263p` | H.263+ | avi/mov/mkv/nut | 仅码率 | yuv420p | 宽高按 **16** 对齐；上限 **2048×1152** |
| `zmbv` | Zip Motion Blocks | avi/mkv/nut | 无损 | bgr0, rgb555le, rgb565le, pal8 | 1×1 可编码 |
| `flashsv` | Flash Screen Video | flv | 无损 | bgr24 | |
| `rv10` | RealVideo 1.0 | rm/rmvb | 仅码率 | yuv420p | 宽高按 16；上限 **1280×720** |
| `rv20` | RealVideo 2.0 | rm/rmvb | 仅码率 | yuv420p | 宽高按 16；上限 **1280×720** |
| `dvvideo` | DV | avi/mov/mkv/nut/mxf | 固定 | yuv411p（NTSC）, yuv420p（PAL） | 自动 NTSC 720×480@30000/1001 或 PAL 720×576@25 |
| `h261` | H.261 | avi/mov/mkv/nut | 固定 | yuv420p | 固定 **CIF 352×288**、25 fps 兜底 |
| `amv` | AMV | amv | 固定 | yuvj420p | **25 fps**、宽高 16 对齐；音频强制 `adpcm_ima_amv` 22050 Hz mono、`-block_size 882` |

### 3.3 硬件编码器

仅当 `refreshVersion()` 真机探测成功时出现：

- `h264_vaapi` / `hevc_vaapi` / `av1_vaapi` / `vp9_vaapi`（Linux）
- `h264_nvenc` / `hevc_nvenc` / `av1_nvenc`（NVIDIA）
- `h264_amf` / `hevc_amf` / `av1_amf`（AMD，Windows）
- `h264_qsv` / `hevc_qsv` / `av1_qsv` / `vp9_qsv`（Intel）
- `h264_videotoolbox` / `hevc_videotoolbox`（macOS）

像素格式：`auto / nv12 / p010le`。VA-API 最低 128×128；小尺寸/小裁剪自动回退软编。

---

## 4. 音频编码器

### 4.1 主流 / 现代

| 编码器 ID | 显示名 | 容器 | 特性 / 备注 |
|---|---|---|---|
| `aac` | AAC | m4a/mp4/mov/avi/ts/flv/f4v/3gp/m4v/m3u8/m3u… | 采样率 >96k 自动钳位（176.4→88.2、192→96）；可选 profile |
| `alac` | ALAC 无损 | m4a/mov/mp4/mkv/caf… | 无损 |
| `libmp3lame` | MP3 | mp3/mp4/mov/avi/ts/flv/wmv/asf/m3u8/m3u… | CBR/VBR |
| `libopus` | Opus | webm/ogg/opus/mp4/mkv… | VBR 模式/应用类型 |
| `libvorbis` | Vorbis | mp4/webm/ogg/ogv/mkv… | VBR |
| `flac` | FLAC 无损 | flac/ogg/ogv/mp4/mkv… | 压缩级别 |
| `ac3` | Dolby AC-3 | ac3/mpg/vob/ts/mov/avi/mp4/mkv… | |
| `eac3` | E-AC-3 | ts/mov/m4v/mp4/mkv… | |
| `dca` | DTS | dts/mp4/mkv/mka/nut | 实验性，自动 `-strict -2`；5.1 至少 768k；裸 DTS 384/768/1536 档 |
| `truehd` / `mlp` | Dolby TrueHD / MLP | mkv/mka/nut | 无损，自动 `-strict -2` |
| `wavpack` | WavPack 无损 | wv/mkv/mka/nut | 压缩级别 |
| `tta` | TTA 无损 | mkv/mka/nut | |
| `pcm_*` | PCM 16/24/32/F32/BE/U8 | wav/aiff/au/caf/mp4/mov/mkv/avi… | 无损 |
| `adpcm_ima_wav` | IMA ADPCM | wav | 固定码率 |
| `adpcm_ms` | Microsoft ADPCM | wav/avi | 固定码率 |
| `pcm_alaw` / `pcm_mulaw` | G.711 A-law / μ-law | wav | 固定码率 |
| `wmav1` / `wmav2` | WMAv1 / WMAv2 | wma/wmv/asf | wmav1 为本轮新增 |
| `libopencore_amrnb` | AMR-NB | 3gp/amr | 8000 Hz mono、≤12.2 kbps；缺编码器时 3GP AMR 与 AMR 容器整体隐藏 |

### 4.2 复古 / 经典

| 编码器 ID | 显示名 | 容器 | 特性 |
|---|---|---|---|
| `mp2` | MPEG Audio Layer II | mp2/mpg/vob/ts/mov/avi/wav/mkv/mka/nut | 32–384 kbps；采样率 16/22.05/24/32/44.1/48 kHz；≤2 声道 |
| `pcm_u8` | PCM 8-bit | wav/avi | 无损，隐藏码率 |
| `adpcm_ms` | Microsoft ADPCM | wav/avi | 固定码率，隐藏码率 |
| `nellymoser` | Nellymoser | flv | 单声道；采样率自动 44.1/22.05/11.025/8 kHz；固定码率 |
| `libgsm` | GSM 6.10 | wav/mkv/mka/nut | WAV/Matroska 只认 GSM_MS，实际自动用 `libgsm_ms`；8000 Hz mono |
| `real_144` | RealAudio 1.0 | rm/rmvb | 8000 Hz mono |
| `adpcm_ima_amv` | ADPCM IMA AMV | amv | 22050 Hz mono；`-block_size 882` |
| `libspeex` | Speex | spx/ogg/ogv/mkv/mka/nut | 8/16/32 kHz、≤2 声道 |

---

## 5. 容器 × 编码器矩阵

> **覆盖原则**：下表是“容器 muxer 实际接受 + 播放器兼容性可接受 + 已用真实编码验证”的
> 精选组合，**不是**“每个容器都列出所有编码器”。同一个编码器通常只出现在少数容器中，
> 例如 H.263+ 只在 MOV/AVI/MKV、RealVideo 只在 RM/RMVB、MP2 不进入 MP4/WebM/FLV/WMV/3GP。
> 未列出的组合不等于 FFmpeg 一定拒绝；有些是出于播放器兼容性/产物可用性主动不提供。
> 如需“容器 × 所有理论可用编码”的穷举审计，应单独执行 muxer 探测并扩充本表。
> 本轮已补齐 Cinepak/MS Video 1/RPZA/SVQ1 的 MKV/NUT（RPZA/SVQ1 另含 AVI）以及 DV 的 MXF 组合。
> MP4 还支持 MPEG-1/2 Video、MJPEG、Vorbis、DTS 与更多 PCM 变体，但这些属于旧/冷门组合，带 `*` 的选项显示“不推荐”标签。
> MP4 的 Opus/MP3/FLAC/PCM 虽然本身常见，但在 MP4 中属于少见搭配，同样带“不推荐”标签。
> MP3 是 MPEG Audio Layer III 基本流，muxer 只接受单个 MP3 流；不能封装 MP2 或其他旧编码。

### 5.1 视频

| 容器 | 视频编码器（按 UI 顺序） |
|---|---|
| mp4 | libx264, libx265, libsvtav1, libaom-av1, librav1e, libvvenc, libvpx-vp9, mpeg2video, mpeg1video, mjpeg*, [apv_vulkan], [硬编], copy, none |
| mkv / nut | 同上 + prores_ks, dnxhd, cfhd, ffv1, utvideo, magicyuv, huffyuv, vc2, cinepak, msvideo1, rpza, svq1, zmbv, h263, h263p, dvvideo, h261 |
| mov | libx264, libx265, [apv_vulkan], [硬编], prores_ks, cfhd, vc2, cinepak, qtrle, rpza, svq1, h263, h263p, dvvideo, h261, copy, none |
| webm | libvpx-vp9, libvpx, libsvtav1, libaom-av1, librav1e, copy, none |
| avi | libx264, mpeg4, mjpeg, ffv1, utvideo, magicyuv, huffyuv, cfhd, cinepak, msvideo1, msmpeg4v2, msmpeg4, h263, h263p, rpza, svq1, zmbv, dvvideo, h261, copy, none |
| flv | libx264, flv, flashsv, copy, none |
| ts | libx264, libx265, libvvenc, mpeg2video, copy, none |
| m4v | libx264, [h264 硬编], copy, none |
| wmv / asf | wmv2, wmv1, libx264, mpeg4, msmpeg4, msmpeg4v2, copy, none |
| mpg / vob | mpeg2video, mpeg1video, copy, none |
| 3gp | libx264, mpeg4, h263, copy, none |
| ogv | libtheora, libvpx, copy, none |
| mxf | mpeg2video, dnxhd, dvvideo, vc2, libx264, copy |
| f4v | libx264, copy, none |
| rm / rmvb | rv10, rv20, copy, none |
| amv | amv, copy（无 none，muxer 必须双流） |
| m1v | mpeg1video, copy（无 none，裸视频轨） |
| m3u8 / m3u | libx264, libx265, copy, none |
| apv | apv_vulkan, copy（条件出现） |

### 5.2 音频

| 容器 | 音频编码器 |
|---|---|
| mp3 | libmp3lame, copy |
| mp2 | mp2, copy |
| spx | libspeex, copy |
| dts | dca, copy |
| m4a | aac, alac, copy |
| aac | aac, copy |
| flac | flac, copy |
| wav | pcm_s16le, pcm_s24le, pcm_s32le, pcm_f32le, pcm_u8, adpcm_ima_wav, adpcm_ms, libgsm, pcm_alaw, pcm_mulaw, mp2 |
| aiff / au | pcm_s16be, pcm_s24be |
| caf | alac, pcm_s16le |
| ogg / ogv | libvorbis, libopus, flac, libspeex |
| opus | libopus, copy |
| ac3 | ac3, copy |
| wma / wmv / asf | wmav2, wmav1, libmp3lame, copy |
| amr | libopencore_amrnb（条件） |
| wv | wavpack |
| mpg / vob | mp2, ac3, copy |
| mxf | pcm_s16le, pcm_s24le |
| 3gp | aac, libopencore_amrnb, copy |
| flv / f4v | aac, libmp3lame, [nellymoser，仅 flv], copy, none |
| mov | aac, alac, libmp3lame, ac3, eac3, pcm_s16le, pcm_s24le, mp2, copy, none |
| m4v | aac, alac, ac3, eac3, copy, none |
| avi | libmp3lame, aac, ac3, pcm_s16le, pcm_u8, adpcm_ms, mp2, copy, none |
| rm / rmvb | ac3, aac, real_144, copy, none |
| amv | adpcm_ima_amv |
| ts | aac, libmp3lame, ac3, eac3, mp2, copy, none |
| m3u8 / m3u | aac, libmp3lame, ac3, copy, none |
| mkv / mka / nut | aac, libopus, libmp3lame, flac, ac3, eac3, alac, pcm_s16le, pcm_s24le, pcm_f32le, wavpack, tta, truehd, mlp, dca, libvorbis, libspeex, libgsm, mp2, copy, none |
| mp4 | aac, libopus, libvorbis*, libmp3lame, flac, ac3, eac3, dca*, alac, pcm_s16le, pcm_s24le, pcm_s32le, pcm_f32le, pcm_s16be, pcm_s24be, copy, none |

---

## 6. 输入与预览

### 6.1 媒体扩展名（`isMediaFile`）

```
mp4 mkv webm mov flv avi ts m2ts mts m4v 3gp 3g2 ogv wmv asf
mpg mpeg vob m1v m2v mxf f4v nut rm rmvb divx y4m wtv dav gif
mp3 m4a m4b flac wav ogg oga opus aac ac3 eac3 aiff aif wma amr
wv mka caf au ape mpc dts spx alac tak tta dsf dff mlp thd mp2 ra voc gsm
m3u m3u8
```

- `.apv` 仅在本地 FFmpeg 有 `apv` 解码器时接受；
- 未列出的扩展名走 `probeMedia()` 回退：有效且含音频/多帧视频即视为媒体。

### 6.2 兼容预览代理（`needsCompatProxy`）

Qt `MediaPlayer` 易失败的容器/编码会先生成 H.264/yuv420p 代理：

- 容器：`rmvb rm mxf vob mts m2ts ts asf wmv nut y4m wtv dav flv f4v divx mpg mpeg m1v m2v ogv 3gp 3g2 ape wv tak tta mpc dsf dff amr dts thd mlp au caf wma ra voc gsm ac3 eac3 gif apv m3u m3u8`
- 视频编码：非 H.264/HEVC/VP8/VP9/AV1，或 10-bit/非 yuv420p 等；
- 音频编码：AC-3/E-AC-3/DTS/TrueHD/MLP/WMA/APE/WavPack/TTA/AMR/RealAudio/DSD 等。

HLS（`.m3u8`/`.m3u`）输入同样走兼容代理；导出时直接读取原始播放列表。

---

## 7. 特殊规格与自动兜底

| 场景 | 行为 |
|---|---|
| H.261 / H.263 | 强制 CIF 352×288；H.261/H.263 未给帧率时 25 fps |
| H.263+ | 宽高按 16 对齐；按比例降到 ≤2048×1152 |
| SVQ1 | 宽高按 4 对齐；按比例降到 ≤2560×1440（避免 4K 断言崩溃） |
| Cinepak / MS Video 1 | 宽高按 4 对齐 |
| RealVideo | 宽高按 16 对齐；按比例降到 ≤1280×720 |
| DV | 720×480@30000/1001（yuv411p）或 720×576@25（yuv420p）；用户选择被忽略并强制正确档 |
| AMV | 25 fps；320×320 等 16 对齐；音频 22050 mono、`-block_size 882` |
| MP2 | 码率钳制 32–384 kbps；非法采样率回退 48 kHz；>2 声道降为 2 |
| DTS（裸 .dts） | 码率映射 384/768/1536 kbps；5.1 至少 768；采样率 22.05/32/44.1/48 kHz；>6 声道降为 6；自动 `-strict -2` |
| Speex | 采样率 8/16/32 kHz；>2 声道降为 2 |
| libgsm | 8000 Hz mono；WAV/MKV 实际使用 `libgsm_ms` |
| Nellymoser | mono；采样率回退 44100 |
| AMR-NB | 8000 Hz mono、12.2 kbps |
| AAC | >96 kHz 钳位到 96/88.2 kHz |
| loudnorm | 未指定采样率时统一 48 kHz |
| GIF → 视频 | 自动偶数对齐；1×1 用 `max(2,...)` 兜底 |
| HLS | `-f hls -hls_time 2 -hls_list_size 0 -hls_playlist_type vod`；分片 `<stem>_%03d.ts` |
| RMVB | 输出强制 `-f rm`（FFmpeg 无 .rmvb 扩展名映射） |

---

## 8. UI 排序与“不推荐”小标签

- 非主流/复古/冷门编码器在编码器下拉框中显示一个小号 **“不推荐 / Not recommended”**
  标签（选项映射里的 `uncommon: true`，由 `AppComboBox` 渲染）。当前标记包括：
  Cinepak、MS Video 1、QuickTime Animation、RPZA、SVQ1、MS-MPEG-4 v2/v3、WMV1、
  H.263/H.263+、ZMBV、FlashSV、RV10/RV20、DV、H.261、AMV、MP2、PCM u8、Microsoft ADPCM、
  Nellymoser、GSM、RealAudio、AMV ADPCM、Speex、DTS。
- 标记只影响展示，不影响可选中/编码；主流编码器（H.264/HEVC/AV1/VP9、AAC、Opus、FLAC 等）不显示标签。
- 容器按常用度排序（视频：mp4 → mkv → mov → … → rm/rmvb → amv → m1v → m3u8/m3u；
  硬件编码器紧跟在软件 H.264/H.265 之后，不再沉底；
  音频：mp3 → m4a → flac → wav → … → au → mp2 → spx → dts）。
- 每个容器内编码器按常用度排序；复古/冷门编码器放在主流编码器之后。
- 容器本身也带“不推荐”标签：RM/RMVB、AMV、M1V、MP2/SPX/DTS、NUT、
  F4V/OGV/VOB/MXF、AU/CAF/WV/AMR/AC3/AIFF/MKA、WMV/ASF/WMA、FLV、M4V、3GP、APV。
  M3U8/M3U 作为 HLS 输出容器不标记“不推荐”。
- 容器/编码器“常见但搭配不常见”的组合也标不推荐：MP4 的 Opus、MP3、FLAC、全部 PCM，
  AVI 的 AAC，以及除 MPG/VOB/TS/MP2 容器外的 MP2。
- MP2 在音频容器与音频编码器列表中均位于主流项之后；MPG/VOB 例外，MP2 是该容器的原生默认。
- `libjxl_anim` 已从所有列表移除；图片工坊负责静态/动画 JPEG XL 导出。

---

## 9. 验证

本轮新增/相关回归：

| 测试 | 覆盖 |
|---|---|
| `tests/unit/tst_codec_matrix.cpp` | 全容器 × 编码器真实矩阵、retro 能力与真实编码 |
| `tests/unit/tst_retro_extreme.cpp` | 复古编码器极限尺寸/像素格式/滤镜叠加/纯音频/GIF/10-bit/stream copy |
| `tests/unit/tst_capability_filter.cpp` | 假 FFmpeg：未编译编码器、AMR、APV 能力门控 |
| `tests/unit/tst_mp2_support.cpp` | MP2 容器/编码、码率钳制、排序、输入识别、stream copy |
| `tests/unit/tst_extra_formats.cpp` | RMVB、H.263、Speex、DTS、M1V、M3U/M3U8(HLS) |
| `tests/gui/tst_qml_smoke.cpp` | 容器双列排序、MP2/复古能力控件显隐、UI 截图 |

推荐命令（`/tmp` 为 tmpfs 时设置 `TMPDIR` 到大磁盘）：

```bash
TMPDIR=/media/Coding/.ffchan-tmp \
  CCACHE_DIR=/tmp/ffchan-ccache bash tools/test/build_tests.sh
TMPDIR=/media/Coding/.ffchan-tmp \
  ctest --test-dir build-tests --output-on-failure
python3 tools/lint/run_lint.py --all
```

---

## 10. 维护清单

新增编码器/容器时：

1. 在 `compatibleVideoCodecs()` / `compatibleAudioCodecs()` 增加选项；
2. 在 `videoCodecCapabilities()` / `audioCodecCapabilities()` 补速率控制与像素格式；
3. 在 `buildTranscodeArgs()` 补规格兜底/特殊参数（`-strict`、分片、`-f` 等）；
4. 在 `canStreamCopy()` 补真实可复制声明；
5. 在 `isMediaFile()` / `needsCompatProxy()` / QML 文件过滤器补输入扩展名；
6. 在 `tests/unit/` 补真实编码 + 探测 + 解码用例；
7. 更新本文件与 `.agents/` 报告；
8. 确认 `filterAvailableCodecs()` 能在缺少编码器的构建上隐藏它。

---

## 11. HLS 分片参数与字幕

### 11.1 HLS 分片参数

选中 `m3u8`/`m3u` 时，Video 页提供：

| 选项 | 默认 | 范围 | 说明 |
|---|---|---|---|
| 分片时长 `hlsTime` | 2 秒 | 1–60 | `-hls_time`；自动追加 `-force_key_frames expr:gte(t,n_forced*N)` |
| 分片数量 `hlsListSize` | 0 | 0–1000 | `-hls_list_size`；VOD 播放列表通常仍保留全部分片 |
| 分片格式 `hlsSegmentType` | MPEG-TS | MPEG-TS / fMP4 | fMP4 额外生成 `<stem>_init.mp4` |

分片命名 `<stem>_%03d.ts` / `.m4s`。fMP4 的 init 文件名必须相对播放列表目录。

### 11.2 字幕容器支持（规划）

| 容器 | 软字幕 | 烧录 | 说明 |
|---|---|---|---|
| MP4 / M4V / MOV | `mov_text` | 支持 | 兼容性最好；ASS 样式丢失 |
| MKV / MKA | `srt` / `ass` / `webvtt` / copy | 支持 | 多语言/样式/字体附件 |
| WebM | `webvtt` | 支持 | 仅 WebVTT |
| TS | `dvbsub` / teletext | 支持 | 广播字幕，不是 WebVTT |
| HLS (m3u8) | WebVTT rendition | 支持 | 需 master playlist + `var_stream_map` |
| AVI / FLV / WMV / ASF / RM / RMVB / AMV / M1V | 无标准软字幕 | 支持 | 只能烧录（sidecar 已移除） |

**现状（已实现，Round-5）**：

- ConvertPage 的 Video 页提供“字幕模式（无 / 软字幕 / 烧录）+ 多轨编辑器”：
  外挂文件与源内嵌字幕轨都可加入，每条可设语言（ISO 639-2）、标题、default、forced、模式
  （soft / burnMain / burnSub / none）；**sidecar「仅外挂」模式已移除**。
- 软字幕多轨：MP4/M4V/MOV → `mov_text`，MKV/NUT → `srt`，WebM → `webvtt`，
  HLS → master playlist + 单条 WebVTT rendition；逐轨写入 `-metadata language/title` 与
  default/forced disposition。
- 双语烧录：`burnMain` + `burnSub` 用两层 `subtitles=` 滤镜叠加，每轨独立
  `force_style`（字体/字号/主色/描边色+宽度/阴影/背景框/边距/对齐/粗斜体）；副轨未指定
  MarginV 时自动叠在主轨上方。内嵌轨用 `si=N`；trim 用 `setpts` 窗口偏移。
- 烧录时若视频编码为 `copy`，按容器自动改用兼容软件编码器（webm→libvpx-vp9、
  ogv→libtheora、m1v→mpeg1video 等，见 M-05），不再硬编码 libx264。
- 缺 libass 时按 烧录→软字幕→无 降级，并通过 `resolveSubtitlePlan()` 的 reason token
  在 UI 显示原因；无软字幕轨输出会带 `-sn`，避免静默复制内嵌字幕。
- 软字幕不支持的容器（AVI/FLV/WMV/ASF/RM/RMVB/AMV/M1V/TS）会自动回退烧录并提示。
- 详细探测见 [`.agents/HLS_SUBTITLE_PLAN.md`](.agents/HLS_SUBTITLE_PLAN.md)。

---

## 12. 已知限制与移除项

- `libjxl_anim`：无 muxer，已移除；动画 JPEG XL 不作为转码目标。
- H.263+：3GP/FLV muxer 不接受，仅 MOV/AVI/MKV。
- RealVideo：仅 RM/RMVB；MKV 不支持，AVI 会退化成 rawvideo。
- MP2：MP4/WebM/FLV/WMV/3GP 不提供（muxer 不支持或被 FFmpeg 映射成 mp3）。
- MP3 容器只接受 MP3；MP2 等旧编码不能写入 `.mp3`。
- MP4 的 MPEG-1/2 Video、MJPEG、Vorbis、DTS 属于旧/冷门组合，UI 标记“不推荐”。
- DV/H.261/H.263/AMV 为固定规格，用户自定义尺寸/帧率会被自动覆盖。
- HLS 输出会在播放列表旁生成 `*_%03d.ts` 分片；删除任务不会自动删除分片。
- 裸 `.dts` 与 `.spx` 是音频基本流；播放器兼容性取决于设备。
- 本机硬件编码器仅经空编码探测；Windows AMF/QSV/NVENC 与 macOS VideoToolbox 仍需真机复核。
