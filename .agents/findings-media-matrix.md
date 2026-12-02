# 长尾容器×编码矩阵 + 极端参数叠加 测试报告

> 任务：`task-4` — 程序化遍历 `availableContainers()` × `compatibleVideoCodecs()` × `compatibleAudioCodecs()`，对每组用真实 ffmpeg 执行 `buildTranscodeArgs()`，并验证极端参数叠加。
>
> 测试文件：`tests/unit/tst_codec_matrix.cpp`（新增）
>
> 报告时间戳：**2026-12-02 02:33 +0800**（最终 ctest 约在 02:31 完成；此后仅修订本报告，未再改测试代码）
>
> 当前工作树说明：仓库存在用户/其他 agent 的**未提交并行改动**（`git status` 共 20+ 个 modified 文件）。本任务**没有 revert 任何改动**，测试以当前树为准；`src/services/FFmpegService.cpp` 与 `.h` 均未被本任务修改。
>
> 代码快照：`src/services/FFmpegService.cpp` = `sha256:8df1ca70f4df3adeb39fd5f8991221ab74391aa5bbc1fbb8ca2934737b40d998`，git blob `2ce219992c2e6ea8ce0de944dab460ac2d7bb2be`；`FFmpegService.h` = `sha256:dd9e81b681d62c7701c64de9fb248513d301e80b801f0d823a91e80742aaa1c3`；`tst_codec_matrix.cpp` = `sha256:d2a4041098e84a774faaef8b9feff5cab9a724d97f8eeb5292952edc7b5f5174`。
>
> 关联：`.agents/findings-ffmpeg.md`（task-1）；硬件编码器参数细节已按 Lead 要求交给 **hwparam-tests / task-5（tst_hw_params）**，本报告只保留 1 个 VA-API 极端叠加交叉项 + 交接说明。

---

## 1. 概述

### 1.1 核心结论

- 矩阵规模：**32 个容器 × 完整视频/音频列表 = 622 个真实转码组合**。
- 结果：**341 成功**（54.8%），**98 个静态列表错误失败**（15.8%），**172 个 `copy` 源相关组合中 41 个失败**，**11 个“视频+音频都为 none”预期无效组合**。
- 测试结果：`tst_codec_matrix` 共 **9 个测试项（含 init/cleanup）：7 通过，2 失败**，CTest 耗时 **约 68–70 s**（最终实测 69.9 s；矩阵单测 37–44 s）。
- **最严重问题**：
  1. **MOV / M4V 的编码器列表严重超出 ffmpeg muxer 支持范围**：`73/98` 个静态失败来自这两个容器；MOV 是主流容器，ffmpeg 明确报 `[mov] av1/vp9/opus/flac only supported in MP4`。
  2. **滤镜预设 warm/cool/sepia 在默认 `pixFmt=auto` 下把导出 H.264 变成 `yuv444p`**（不是 yuv420p），影响播放兼容性，并且会被 FFChan 自己的 `needsCompatProxy()` 判定为需要二次代理。
  3. **VA-API + 奇数/小尺寸裁剪（如 101×101）直接失败**；硬件编码开关默认开启、裁剪输入框允许任意整数，任务没有任何预检或软件回退。
- 无 **P0 / P1**；确认 **P2 × 4、P3 × 8**（详见第 4 节）。
- 任务需求中列出的“应当可用”的主流长尾组合（mp4+FLAC/PCM/Opus/VP9/AV1、mxf+libx264、wmv/asf+h264/mpeg4、ts+mpeg2、webm+vp8/vp9/av1、m4a+ALAC、wav+pcm_f32le、ogv+FLAC）**全部真实成功**。

### 1.2 环境

| 项目 | 值 |
|---|---|
| 工作目录 | `/media/Coding/FFChan` |
| 构建目录 | `build-tests`（Debug，`FFCHAN_BUILD_TESTS=ON`，ccache） |
| 编译器 / Qt | GCC 16.2.1 / Qt 6.12.1 |
| ffmpeg / ffprobe | n9.1（libx264 / libx265 / libsvtav1 / libvpx / vaapi / amf / vulkan） |
| CPU | Intel i5-13400TEF（16 线程） |
| GPU | AMD RX 6600（`0x1002`），VA-API `/dev/dri/renderD128` 可用；`h264_vaapi` / `hevc_vaapi` 实测可用 |
| 显示 | `QT_QPA_PLATFORM=offscreen` |
| 输入素材 | `build-tests/test-fixtures/sample_h264.mp4`：640×360、30 fps、H.264 + AAC、4 s；矩阵统一 `-t 1.000` |
| 输出 | 每个组合写入 `QTemporaryDir`，执行后立即删除，不污染仓库/磁盘 |

---

## 2. 矩阵方法（可复现）

1. 用 `FFmpegService::availableContainers()` 枚举 32 个容器。
2. 对每个容器取 `compatibleVideoCodecs(container)` 与 `compatibleAudioCodecs(container)` 的完整 ID 列表，做**全笛卡尔积**（包含 `none`、`copy`）。
3. 对每个组合调用真实 `buildTranscodeArgs()`：
   - `container=<容器>`、`videoCodec=<列表项>`、`audioCodec=<列表项>`
   - `startTime=0`、`endTime=1.0`、`preset=ultrafast`、`crf=30`、`audioBitrateKbps=96`
4. 以 6 个 worker 线程执行真实 ffmpeg（任务前已调用 `refreshVersion()`，因此矩阵包含本机检测到的 `h264_vaapi` / `hevc_vaapi`）。
5. 结果写入 TSV：`<container> <video> <audio> <ok> <exit> <category> <stderr> <command>`，默认 `/tmp/ffchan-codec-matrix.tsv`（可用 `FFCHAN_MATRIX_TSV` 覆盖）。本次运行 622 行 + 表头。
6. 分类规则：
   - `ok`：退出码 0；
   - `failed`：非 copy 组合的真实失败（**本报告重点，98 条**）；
   - `copy-source-dependent`：视频或音频选了 `copy`；是否成功取决于源编码（本次源固定 H.264+AAC，172 条中 41 条失败）；
   - `both-none`：视频/音频列表都选了 `none`，ffmpeg 无流可写，属“用户可构造的无效组合”（11 条，单独列出）。
7. 复现完整矩阵：

   ```bash
   cd /media/Coding/FFChan
   tools/test/build_tests.sh --target tst_codec_matrix
   FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
   FFCHAN_FFMPEG=/usr/bin/ffmpeg \
   FFCHAN_MATRIX_TSV=/tmp/ffchan-codec-matrix.tsv \
   QT_QPA_PLATFORM=offscreen \
     ./build-tests/tests/tst_codec_matrix matrix_traverseOfferedCombinations
   ```

**矩阵限制**：源固定为 8-bit 4:2:0 H.264 + AAC，因此：
- `copy` 结果只对“H.264+AAC 源”成立；
- 音频编码器与源采样率是 48 kHz 单声道，AMR-NB 需要 8 kHz 的失败与此有关；
- DNxHD 需要特定分辨率/码率，640×360 必然失败；
- 10-bit / 4:4:4 / HEVC 源的容器行为见 task-1 和 task-5，不在本矩阵内。

---

## 3. 矩阵结果总览

### 3.1 按容器统计

| 容器 | 组合数 | ok | failed(非 copy) | copy 失败/总数 | both-none |
|---|---:|---:|---:|---:|---:|
| `mp4` | 72 | 48 | 7 | 1/16 | 1 |
| `mkv` | 72 | 55 | 0 | 0/16 | 1 |
| `webm` | 20 | 11 | 0 | 8/8 | 1 |
| `mov` | 72 | 29 | 26 | 4/16 | 1 |
| `flv` | 16 | 8 | 0 | 0/7 | 1 |
| `avi` | 40 | 23 | 4 | 1/12 | 1 |
| `ts` | 40 | 27 | 0 | 0/12 | 1 |
| `m4v` | 72 | 8 | 47 | 9/16 | 1 |
| `3gp` | 15 | 3 | 5 | 2/7 | 0 |
| `ogv` | 12 | 9 | 0 | 3/3 | 0 |
| `wmv` | 15 | 8 | 0 | 0/7 | 0 |
| `asf` | 15 | 8 | 0 | 0/7 | 0 |
| `mpg` | 12 | 6 | 0 | 4/6 | 0 |
| `vob` | 12 | 6 | 0 | 4/6 | 0 |
| `mxf` | 8 | 4 | 2 | 0/2 | 0 |
| `f4v` | 16 | 5 | 3 | 1/7 | 1 |
| `nut` | 72 | 55 | 0 | 0/16 | 1 |
| `mp3` | 2 | 1 | 0 | 1/1 | 0 |
| `m4a` | 3 | 2 | 0 | 0/1 | 0 |
| `flac` | 2 | 1 | 0 | 1/1 | 0 |
| `wav` | 3 | 3 | 0 | 0/0 | 0 |
| `ogg` | 3 | 3 | 0 | 0/0 | 0 |
| `opus` | 2 | 1 | 0 | 1/1 | 0 |
| `aac` | 3 | 1 | 1 | 0/1 | 0 |
| `ac3` | 2 | 1 | 0 | 1/1 | 0 |
| `aiff` | 2 | 2 | 0 | 0/0 | 0 |
| `wma` | 3 | 2 | 0 | 0/1 | 0 |
| `amr` | 1 | 0 | 1 | 0/0 | 0 |
| `wv` | 1 | 1 | 0 | 0/0 | 0 |
| `mka` | 8 | 6 | 0 | 0/1 | 1 |
| `caf` | 4 | 2 | 2 | 0/0 | 0 |
| `au` | 2 | 2 | 0 | 0/0 | 0 |

### 3.2 需求重点组合的实测结果（全部成功）

| 组合 | 结果 |
|---|---|
| mp4 + FLAC / PCM s16le / Opus / VP9 / AV1 音频/视频 | ✅ |
| mxf + libx264 + PCM | ✅ |
| wmv / asf + libx264 / mpeg4 + wmav2 | ✅ |
| ts + mpeg2video + aac | ✅ |
| webm + VP8 / VP9 / AV1 + Opus | ✅ |
| m4a + ALAC | ✅ |
| wav + pcm_f32le | ✅ |
| ogv + Theora + FLAC | ✅ |
| mkv / nut / mka 全编码器 | ✅（Matroska/NUT 通用） |

### 3.3 98 个静态失败按根因分类

| 根因 | 数量 | 容器 | 严重级别 |
|---|---:|---|---|
| MOV / M4V 的 muxer 不支持列表里的编码 | 73 | mov 26 + m4v 47 | **P2** |
| MP4 列表提供 ProRes | 7 | mp4 | **P2** |
| 3GP：H.263+ 无 tag + AMR-NB 未设 8 kHz/码率 | 5 | 3gp | P3 |
| AVI 音频列表提供 Opus | 4 | avi | P3 |
| F4V 视频列表提供 FLV1 | 3 | f4v | P3 |
| CAF 音频列表提供 AAC / Opus | 2 | caf | P3 |
| ADTS(aac) 提供 ALAC + AMR 容器仅 AMR-NB | 2 | aac、amr | P3 |
| MXF 提供 DNxHD（无分辨率/码率约束） | 2 | mxf | P3 |
| **合计** | **98** | | |

---

## 4. 缺陷详情

### MATRIX-01（P2）MOV / M4V 编码器列表远超容器能力（73 条）

- **期望**：`compatibleVideoCodecs/AudioCodecs("mov"/"m4v")` 返回的组合都能被真实 ffmpeg mux。
- **实际**：MOV 26 条、M4V 47 条失败。
- **完整复现命令（代表）**

  ```bash
  # MOV: 音频 Opus
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v libx264 -crf 30 -preset ultrafast -c:a libopus -b:a 96k \
    -movflags +faststart /tmp/ffchan-matrix-repro/mov_opus.mov

  # MOV: 视频 AV1
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v libsvtav1 -crf 30 -preset 11 -c:a aac -b:a 96k \
    -movflags +faststart /tmp/ffchan-matrix-repro/mov_av1.mov

  # M4V: 视频 HEVC
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v libx265 -crf 30 -preset ultrafast -c:a aac -b:a 96k \
    /tmp/ffchan-matrix-repro/m4v_hevc.m4v

  # M4V: 音频 MP3
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v libx264 -crf 30 -preset ultrafast -c:a libmp3lame -b:a 96k \
    /tmp/ffchan-matrix-repro/m4v_mp3.m4v
  ```

- **stderr 证据**

  ```text
  # MOV
  [mov @ ...] av1 only supported in MP4 and AVIF.
  [mov @ ...] vp9 only supported in MP4.
  [mov @ ...] opus only supported in MP4.
  [mov @ ...] flac only supported in MP4.
  [out#0/mov @ ...] Could not write header (incorrect codec parameters ?): Invalid argument

  # M4V（ipod muxer）
  [ipod @ ...] Could not find tag for codec hevc/av1/vp9/prores in stream #0,
               codec not currently supported in container
  [ipod @ ...] Could not find tag for codec opus/mp3/flac/pcm_s16le in stream #1,
               codec not currently supported in container
  ```

- **失败矩阵明细**
  - `mov`（26）：
    - 视频：`libsvtav1` × 所有 7 种音频 = 7；`libvpx-vp9` × 7 = 7；
    - 音频：`libopus`/`flac` 与 `libx264/libx265/prores_ks/h264_vaapi/hevc_vaapi/none` 的 12 个组合。
  - `m4v`（47）：
    - 视频：`libx265`/`libsvtav1`/`libvpx-vp9`/`prores_ks`/`hevc_vaapi` 各 × 7 = 35；
    - 音频：`libopus`/`libmp3lame`/`flac`/`pcm_s16le` 与 `libx264`/`h264_vaapi` 的 8 个组合；
    - 无视频流（`none`）+ 上述 4 种不支持的音频 = 4。
- **源码位置**
  - `src/services/FFmpegService.cpp:611-629`：`mp4/mkv/mov/m4v/nut` 共用同一个“万能”视频列表（`libx265` 614、`libsvtav1` 615、`libvpx-vp9` 616、`prores_ks` 626、硬件编码器 618-624）。
  - `src/services/FFmpegService.cpp:698-707`：`mp4/mkv/mov/avi/ts/m4v/mka/nut` 共用同一个音频列表（`libopus` 701、`libmp3lame` 702、`flac` 703、`pcm_s16le` 705），没有区分 MOV/M4V 的 muxer tag 能力。
  - UI 消费点：`qml/pages/ConvertPage.qml:497-499` 把返回列表直接灌入 ComboBox，选择后不会二次校验。
- **影响面**：
  - `mov` 是主流容器（iPhone/QuickTime/剪辑软件交换格式），**影响 UI 主路径**；用户选 “MOV + Opus/FLAC/AV1/VP9” 会立即失败。
  - `m4v` 属长尾容器，但列表错误率 65%（47/72），实际上只有 `libx264 + AAC/ALAC` 可用。
- **建议修复方向（仅记录）**：
  - 为 `mov`/`m4v` 拆分独立白名单：MOV 视频仅 `libx264/libx265/prores_ks/h264_vaapi/hevc_vaapi`，音频仅 `aac/alac/ac3/pcm_*`（实测 ac3 在 mov 通过）；M4V 视频仅 `libx264/h264_vaapi`，音频仅 `aac/alac`。
  - MP4 保持现有列表（已实测 FLAC/PCM/Opus/VP9/AV1 全部可用）。

---

### MATRIX-02（P2）MP4 列表提供 Apple ProRes（7 条）

- **复现命令**

  ```bash
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v prores_ks -crf 30 -c:a aac -b:a 96k -movflags +faststart \
    /tmp/ffchan-matrix-repro/mp4_prores.mp4
  ```

- **期望**：`compatibleVideoCodecs("mp4")` 中的 `prores_ks` 能成功输出。
- **实际**：7 个音频组合全部失败。
- **stderr 证据**

  ```text
  [mp4 @ ...] Could not find tag for codec prores in stream #0, codec not currently supported in container
  [out#0/mp4 @ ...] Could not write header (incorrect codec parameters ?): Invalid argument
  ```

- **源码**：`src/services/FFmpegService.cpp:626`（默认分支无条件加入 `prores_ks`；`mov` 支持 ProRes，但 `mp4`/`m4v` 不支持）。
- **影响**：MP4 是主流容器；ProRes 用户通常选 MOV，但 UI 在 MP4 下也提供了该选项。P2。
- **建议**：ProRes 只出现在 `mov`/`mkv`/`nut` 列表；`mp4`/`m4v` 移除。

---

### MATRIX-03（P3）3GP：H.263+ 无 tag、AMR-NB 参数不匹配（5 条）

- **复现命令**

  ```bash
  # H.263+ 无容器 tag
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v h263p -crf 30 -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/h263p.3gp

  # AMR-NB：未重采样 8 kHz，且 96 kbps 码率对 AMR 无效
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v libx264 -crf 30 -preset ultrafast -c:a libopencore_amrnb -b:a 96k \
    /tmp/ffchan-matrix-repro/amr.3gp
  ```

- **stderr 证据**

  ```text
  [3gp @ ...] Could not find tag for codec h263p in stream #0, codec not currently supported in container
  [libopencore_amrnb @ ...] Only 8000Hz sample rate supported
  [libopencore_amrnb @ ...] Error while opening encoder - maybe incorrect parameters
  ```

- **源码**
  - `src/services/FFmpegService.cpp:591`（`compatibleVideoCodecs("3gp")` 加入 `h263p`）。
  - `src/services/FFmpegService.cpp:691`（`compatibleAudioCodecs("3gp")` 加入 `libopencore_amrnb`）。
  - `src/services/FFmpegService.cpp:1099-1107`：统一用用户码率/采样率，没有为 AMR 强制 `-ar 8000 -ac 1` 和 4.75–12.2 kbps 合法码率。
- **影响**：长尾容器 3GP；`libx264/mpeg4 + AAC` 正常，只有 H.263+ 与 AMR-NB 坏。P3。

---

### MATRIX-04（P3）AVI 音频列表提供 Opus（4 条）

- **复现命令**

  ```bash
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v libx264 -crf 30 -preset ultrafast -c:a libopus -b:a 96k \
    /tmp/ffchan-matrix-repro/avi_opus.avi
  ```

- **stderr**：`[out#0/avi @ ...] Could not write header (incorrect codec parameters ?): Operation not permitted`
- **源码**：`src/services/FFmpegService.cpp:698-707` 默认音频分支（`libopus` 701）作用于 AVI；AVI muxer 无 Opus tag。
- **影响**：AVI + AAC/MP3/FLAC/AC3/PCM 均通过，仅 Opus 失败；长尾。P3。

---

### MATRIX-05（P3）F4V 视频列表提供 FLV1（3 条）

- **复现命令**

  ```bash
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v flv -crf 30 -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/flv1.f4v
  ```

- **stderr**：`[f4v @ ...] Could not find tag for codec flv1 in stream #0, codec not currently supported in container`
- **源码**：`src/services/FFmpegService.cpp:567-571`（`c == "flv" || c == "f4v"` 共用 FLV1 选项，`flv` 569）。
- **影响**：F4V 实际是 MP4-like muxer，只支持 H.264 视频；长尾。P3。

---

### MATRIX-06（P3）CAF 音频列表提供 AAC / Opus（2 条）

- **复现命令**

  ```bash
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -vn -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/caf_aac.caf
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -vn -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/caf_opus.caf
  ```

- **stderr**：`[caf @ ...] muxing codec currently unsupported` → `Not yet implemented in FFmpeg`
- **源码**：`src/services/FFmpegService.cpp:659-663`（CAF 列表含 `aac`/`libopus`；实测只有 `alac`/`pcm_s16le` 可用）。
- **影响**：长尾容器。P3。

---

### MATRIX-07（P3）AAC(ADTS) 列表提供 ALAC；AMR 容器参数错误（2 条）

- **复现命令**

  ```bash
  # ADTS 只支持 AAC
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -vn -c:a alac /tmp/ffchan-matrix-repro/x.aac

  # AMR 容器只有 AMR-NB，且需要 8 kHz
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -vn -c:a libopencore_amrnb -b:a 96k /tmp/ffchan-matrix-repro/x.amr
  ```

- **stderr**：`[adts @ ...] adts muxer supports only codec aac for type audio`；`Only 8000Hz sample rate supported`
- **源码**：`src/services/FFmpegService.cpp:645-648`（`m4a` 与 `aac` 共用 `aac/alac/copy`，但 `.aac` 是 ADTS，只能 AAC）；`src/services/FFmpegService.cpp:678-680` + `1099-1107`（AMR 无 8 kHz/码率适配）。
- **影响**：长尾。P3。

---

### MATRIX-08（P3）MXF 列表提供 DNxHD 但无分辨率/码率约束（2 条）

- **复现命令**

  ```bash
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v dnxhd -crf 30 -c:a pcm_s16le /tmp/ffchan-matrix-repro/dnxhd.mxf
  ```

- **stderr 证据**

  ```text
  [dnxhd @ ...] video parameters incompatible with DNxHD. Valid DNxHD profiles:
  [dnxhd @ ...] Frame size: 1920x1080p; bitrate: 175Mbps; pixel format: yuv422p10
  [dnxhd @ ...] ff_frame_thread_encoder_init failed
  ```

- **源码**：`src/services/FFmpegService.cpp:597`（MXF 列表无条件加入 `dnxhd`）；`buildTranscodeArgs()` 不设置 DNxHD profile / 分辨率 / 10-bit 422 像素格式。
- **影响**：MXF 的 MPEG-2 / H.264 路径可用，DNxHD 对 640×360 这类常见源必然失败；长尾。P3。

---

### MATRIX-09（P2）滤镜预设 warm / cool / sepia 把导出像素格式变成 `yuv444p`

- **关联测试（失败）**：`tst_codec_matrix presetFilters_keepYuv420p`
- **复现命令**

  ```bash
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 0.500 \
    -c:v libx264 -crf 30 -preset ultrafast \
    -vf colorchannelmixer=.393:.769:.189:0:.349:.686:.168:0:.272:.534:.131 \
    -c:a aac -b:a 192k -movflags +faststart /tmp/ffchan-matrix-repro/sepia.mp4

  ffprobe -v error -show_entries stream=pix_fmt -of default=nw=1 \
    /tmp/ffchan-matrix-repro/sepia.mp4
  # pix_fmt=yuv444p   <-- 期望 yuv420p
  ```

  `warm`/`cool` 使用 `colorbalance=...`，同样输出 `yuv444p`；`grayscale`（`hue=s=0`）和 `invert`（`negate`）保持 `yuv420p`。

- **期望**：默认 `pixFmt=auto` 且无显式像素格式时，导出的 H.264 应与普通转码一致为 `yuv420p`（`-pix_fmt` 由 UI 默认 auto，用户没有选 4:4:4）。
- **实际**：`colorchannelmixer` / `colorbalance` 滤镜协商出 `yuv444p`，libx264 按 4:4:4 编码；文件体积变大、硬件播放器/TV 兼容性变差，并且 FFChan 自己的 `needsCompatProxy()` 会把这种文件判定为需要代理（`yuv444p` 不在白名单）。
- **证据**：测试失败原文

  ```text
  FAIL!  : TestCodecMatrix::presetFilters_keepYuv420p()
  filterPreset=warm -> pix_fmt=yuv444p (expected yuv420p)
  filterPreset=cool -> pix_fmt=yuv444p (expected yuv420p)
  filterPreset=sepia -> pix_fmt=yuv444p (expected yuv420p)
  ```

  极端叠加 `extremeStack_softwareAllFeatures` 也记录到 `extreme software output pix_fmt=yuv444p`。
- **源码位置**
  - `src/services/FFmpegService.cpp:824-836`：`sepia` 使用 `colorchannelmixer`（829）、`cool`/`warm` 使用 `colorbalance`（833/835）。
  - `src/services/FFmpegService.cpp:852-854`：只有 VA-API 分支追加 `format=nv12,hwupload`；软件分支没有在滤镜链末尾追加 `format=yuv420p`。
  - `src/services/FFmpegService.cpp:1085-1088`：`pixFmt` 只在用户显式选择（且非 auto）时传给 ffmpeg；UI 默认 `pixFmtOptions[0] = "auto"`（`qml/pages/ConvertPage.qml:138`、`714`）。
- **验证的 workaround**：显式 `pixFmt=yuv420p` 时同一 sepia 输出为 `yuv420p`（测试内已验证通过）。
- **影响**：**UI 主路径**。用户只勾选“暖色/冷色/怀旧”预设，默认导出结果就可能从 4:2:0 变成 4:4:4。P2。
- **建议修复方向（仅记录）**：软件滤镜链末尾统一追加 `format=<用户 pixFmt 或 yuv420p>`；或把这些预设改成支持 yuv420p 的等价滤镜。

---

### MATRIX-10（P2）VA-API + 奇数/小尺寸裁剪（101×101）直接失败，无软件回退

- **关联测试（失败）**：`tst_codec_matrix extremeStack_vaapiOddCropWithoutScale`
- **复现命令**

  ```bash
  ffmpeg -y -vaapi_device /dev/dri/renderD128 \
    -ss 0.500 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v h264_vaapi -qp 30 \
    -vf crop=101:101:1:1,transpose=1,hflip,eq=brightness=0.05:contrast=1.10:saturation=0.95,reverse,format=nv12,hwupload \
    -r 24 -c:a aac -b:a 192k \
    -af bass=g=3.0:f=100:w=0.6,equalizer=f=250:t=o:w=1.4:g=-2.0,volume=-2.5dB,loudnorm=I=-16.0:TP=-1.5:LRA=11,areverse \
    -map_metadata -1 -metadata title=Extreme /tmp/ffchan-matrix-repro/odd_vaapi.mp4
  ```

- **期望**：裁剪 101×101 后（最终尺寸为奇数/小于驱动最小尺寸）应自动补齐偶数、放大到硬件最小尺寸，或回退软件编码；至少不应直接失败。
- **实际 stderr**

  ```text
  [h264_vaapi @ ...] Hardware does not support encoding at size 112x112
  (constraints: width 128-4096 height 128-4096).
  [vost#0:0/h264_vaapi @ ...] [enc:h264_vaapi @ ...] Error while opening encoder
  - maybe incorrect parameters such as bit_rate, rate, width or height.
  ```

  （101 会被 h264_vaapi 内部按 16 对齐到 112；驱动最小 128×128。）
- **源码位置**
  - `src/services/FFmpegService.cpp:768-775`：crop 直接使用用户尺寸，没有偶数/最小尺寸约束。
  - `src/services/FFmpegService.cpp:852-854`：VA-API 只是 `format=nv12,hwupload`，不做尺寸归一化。
  - `src/services/FFmpegService.cpp:975-987`：只要硬件开关打开就选 `h264_vaapi`，没有预检/回退。
  - UI：`qml/pages/ConvertPage.qml:2123-2124` 裁剪宽高 `IntValidator { bottom: 0; top: 15360/8640 }` 允许任意整数；`qml/pages/ConvertPage.qml:82` 硬件开关默认 `ffmpeg.hwAccelAvailable`（本机为 true）。
- **对照**：同一 101×101 裁剪用 `libx264` 成功（ffmpeg 自动裁成 100×100 `yuv420p`）；VA-API 128×128 成功。说明是硬件尺寸约束而非用户输入本身非法。
- **影响**：**UI 主路径**（硬件默认开启、裁剪到小区域是常见操作）。P2。细节归 **hwparam-tests / task-5** 继续验证。

---

### MATRIX-11（P3）`copy` 选项不区分源编码，用户直接选择即可能失败（41/172）

- **机制**：每个容器的视频/音频列表都无条件包含 `copy`（如 `FFmpegService.cpp:565/570/575/581/586/592/598/603/609/627/640/...`）。UI 只在“切换容器时”调用 `canStreamCopy()` 校正之前选中的 copy（`qml/pages/ConvertPage.qml:508, 519`）；用户在新容器下直接选 `copy` 不会被拦截。
- **本次以 H.264+AAC 源实测**：172 个 copy 组合中 **41 个失败**，主要是：
  - `webm` 8/8（H.264/AAC 不能进 WebM），`ogv` 3/3，`m4v` 9/16，`mpg`/`vob` 各 4/6（AAC 不能进 MPEG-PS），`mov` 4/16（Opus/FLAC），`mp4` 1/16（ProRes+copy），`3gp` 2/7，`avi` 1/12，`f4v` 1/7，`mp3`/`flac`/`opus`/`ac3` 各 1（AAC 源不能 copy 进纯音频容器）。
- **完整命令示例**

  ```bash
  ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v copy -c:a copy /tmp/ffchan-matrix-repro/copy.webm
  # [out#0/webm @ ...] Could not write header (incorrect codec parameters ?): Invalid argument
  ```

- **期望**：UI 在用户直接选择 `copy` 时也应基于当前源编码实时禁用/提示，或执行前调用 `canStreamCopy()` 再校验。
- **源码**：`src/services/FFmpegService.cpp:712-749`（`canStreamCopy` 已存在且逻辑基本正确）+ 列表中的 `copy` 项；UI 消费点 `ConvertPage.qml:508/519` 只覆盖“保留旧选择”路径。
- **影响**：P3（用户操作路径可绕过校验）。41 条完整命令见附录 D.2。

---

### MATRIX-12（P3）允许同时选择“无视频 + 无音频”，任务必然失败（11 条）

- 11 个容器（mp4/mkv/webm/mov/flv/avi/ts/m4v/f4v/nut/mka）的视频列表与音频列表都含 `none`，允许组合出 `-vn -an`。
- 实测 ffmpeg 报 `Output file #0 does not contain any stream` 或 `Invalid argument`（exit 234）。
- **源码**：`buildTranscodeArgs()` 只检查 input/output 非空（`FFmpegService.cpp:961-964`），没有“至少一个流”校验；`-vn`/`-an` 在 1007-1008、1094-1095 无条件应用。
- **影响**：用户主动选择两个 none 才会触发，属边界输入。P3；UI 可在开始前直接禁用。

---

### OBS-01（P3，交接 task-5）VA-API 下 UI 暴露的 preset / pixFmt 被静默忽略

- `qml/pages/ConvertPage.qml:1686`（速度预设）与 `1703`（像素格式）对硬件编码同样可见；但 `buildTranscodeArgs()`：
  - 预设只对 `libx264/libx265/_nvenc/_amf/libsvtav1/libvpx*` 生效（`FFmpegService.cpp:1047-1073`），`_vaapi` 没有分支 → `-preset` 根本不会出现。
  - `pixFmt` 在 `1085-1088` 明确 `!usingVaapiEnc` 才追加，VA-API 永远被强制 `format=nv12`（8-bit 4:2:0）。
- **实测**（`extremeStack_vaapiAllFeatures`）：传入 `preset=fast`、`pixFmt=yuv420p10le`，生成的命令没有 `-preset`/`-pix_fmt`，输出 `yuv420p`；任务成功但两个 UI 参数被静默丢弃。
- **交接**：具体的 10-bit/4:4:4 输入位深保留、硬编码控参数矩阵由 **hwparam-tests / task-5** 覆盖；本报告仅记录 UI 参数无效这一事实。P3。

### OBS-02（P3，观察）非 CRF 编码器仍收到 `-crf`

- 对 `mpeg2video/mpeg4/wmv2/flv/libtheora/prores_ks/dnxhd/h263p` 等编码器，`buildTranscodeArgs()` 仍追加 `-crf`（`FFmpegService.cpp:1019-1044` 的 else 分支），ffmpeg 只打印 warning 并忽略。
- 复现：

  ```bash
  ffmpeg -hide_banner -v warning -y -i build-tests/test-fixtures/sample_h264.mp4 -t 0.4 \
    -c:v mpeg2video -crf 30 -c:a mp2 /tmp/ffchan-matrix-repro/crf.mpg
  # [out#0/mpeg @ ...] Codec AVOption crf (Select the quality for constant quality mode)
  # has not been used for any stream. ...
  # exit=0（warning，不失败）
  ```

- 不导致失败（矩阵中这些编码器多数链路成功），但属于“无效参数”；P3/观察。建议按编码器 capability 决定是否发 `-crf`。

---

## 5. 极端参数叠加测试

极端参数集合（`extremeOpts()`）：

```text
crop=201x101（奇数） + rotate=90 + hflip + scale pad 320x320 + reverse
+ eq(brightness/contrast/saturation) + sepia + gblur + unsharp + fps=24
+ 5 段 EQ + cathedral 混响 + compressor + volume + limiter + loudnorm + areverse
+ trim 0.5~1.5s + stripMetadata + extraArgs(-metadata title/comment)
```

| 用例 | 结果 | 关键观察 |
|---|---|---|
| `extremeStack_softwareAllFeatures`（libx264+aac） | ✅ 成功 | 输出 320×320、时长 1.0 s、title/comment 保留、可完整解码；**`pix_fmt=yuv444p`（MATRIX-09）** |
| `extremeStack_vaapiAllFeatures`（h264_vaapi+aac） | ✅ 成功 | 输出 320×320、`yuv420p`、时长 1.0 s、title 保留、可解码；preset/pixFmt 静默忽略（OBS-01） |
| `extremeStack_vaapiOddCropWithoutScale`（去 scale/pad，101×101） | ❌ 失败 | h264_vaapi 最小 128×128（对齐后 112×112）报错（MATRIX-10） |

- **重复/冲突参数检查**：`extremeStack_softwareAllFeatures` 对 `-c:v/-c:a/-vf/-af/-ss/-t/-r/-pix_fmt/-movflags/-map_metadata` 逐项断言出现次数 ≤ 1，**通过**；未发现重复。
- **极端叠加完整命令**（软件路径，来自测试）：

  ```bash
  ffmpeg -y -ss 0.500 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 \
    -c:v libx264 -crf 30 -preset ultrafast \
    -vf "crop=201:101:1:1,transpose=1,hflip,scale=320:320:force_original_aspect_ratio=decrease:flags=bicubic,pad=320:320:(ow-iw)/2:(oh-ih)/2:color=0x123456,eq=brightness=0.05:contrast=1.10:saturation=0.95,colorchannelmixer=.393:.769:.189:0:.349:.686:.168:0:.272:.534:.131,gblur=sigma=3,unsharp=5:5:0.60:5:5:0.0,reverse" \
    -r 24 -c:a aac -b:a 192k \
    -af "bass=g=3.0:f=100:w=0.6,equalizer=f=250:t=o:w=1.4:g=-2.0,equalizer=f=1000:t=o:w=1.4:g=1.0,equalizer=f=3500:t=o:w=1.4:g=4.0,treble=g=5.0:f=8000:w=0.6,acompressor=threshold=0.1000:ratio=6.0:attack=10.0:release=300.0:makeup=1.413,aecho=0.8:0.90:90|190|330|490:0.51|0.40|0.30|0.22,aecho=0.8:0.86:70|155:0.37|0.25,volume=-2.5dB,alimiter=limit=0.8414:attack=5:release=50,loudnorm=I=-16.0:TP=-1.5:LRA=11,areverse" \
    -movflags +faststart -map_metadata -1 \
    -metadata title=Extreme -metadata comment=FFChan \
    /tmp/ffchan-matrix-repro/extreme_soft.mp4
  ```

  实际输出：`h264 320x320 pix_fmt=yuv444p`，`aac`，duration 1.000，title/comment 正确，`ffmpeg -v error -i out -f null -` 通过。

---

## 6. 与 task-1 / task-5 的关系

- **task-1（已修正）**：10-bit `yuv420p10le` 项已按 Lead 真机 GUI 验证降级为“文档与实现不一致/需确认”（OBS-01），不再是 P2。`tst_ffmpeg_service` 在修正后为 **113 passed / 4 failed / 0 skipped**（剩余 4 项：MOV/M4V 列表、ProRes copy 误报、copy 漏判、崩溃重复 `taskFinished`）。本报告的 MOV/M4V、ProRes、copy 矩阵、滤镜预设 pix_fmt、VAAPI 裁剪均为新增问题。
- **task-5（hwparam-tests）**：本报告只覆盖 VA-API 的极端叠加与奇数裁剪；建议 task-5 进一步验证：
  1. VA-API 对 10-bit（`sample_10bit.mkv`）与 4:4:4（`sample_yuv444.mkv`）输入的输出位深/色度是否被强制降为 8-bit 4:2:0；
  2. 奇数 crop 的偶数对齐 + 128×128 最小尺寸预检/软件回退；
  3. VA-API preset（若产品决定支持）应映射到 `-quality`/`-rc_mode`，否则 UI 应隐藏；pixFmt 同理。
- 本报告没有修改 `src/`、`qml/`；所有输出在 `/tmp`/QTemporaryDir，矩阵 TSV 位于 `/tmp/ffchan-codec-matrix.tsv`。

---

## 7. 未覆盖项 / 限制

1. **源单一**：矩阵只用了 H.264+AAC 8-bit 4:2:0 源；HEVC/VP9/AV1 源、10-bit、4:4:4、纯音频源的 `copy` 与容器兼容矩阵未覆盖（task-5/后续）。
2. **AMF / QSV / NVENC**：本机不可用，相关分支仅按源码扫描标注未实测。
3. **Windows / macOS**：muxer 能力与编码器 tag 可能不同（尤其 MOV/M4V in WMF/AVFoundation），本报告结论仅 Linux x86_64 + ffmpeg n9.1。
4. **长文件与大分辨率**：矩阵统一 1 s、640×360；DNxHD/ProRes 等对分辨率/帧率/码率敏感的编码器只验证了 640×360 下的失败，未系统遍历合法 profile。
5. **多流/字幕/章节/附件封面/HDR**：未覆盖。
6. **UI 端到端**：未做 GUI 点击验证；`ConvertPage.qml` 的行号来自源码阅读与既有 GUI 测试，建议 QML 测试覆盖“列表项直接选择 copy/ProRes/MOV+Opus”的路径。
7. **both-none**：只作为“用户可构造的无效组合”记录，未判断 UI 是否应完全禁止。
8. **`-crf` 被忽略**：仅抽样验证 warning，未遍历所有编码器。
9. **矩阵并行执行**：6 worker，单个组合超时 60 s；极端 GPU/CPU 负载下结果可能个别波动（本报告结果在连续 2 次运行中一致：98/41/11 分类稳定）。

---

## 8. 如何运行

```bash
cd /media/Coding/FFChan

# 构建（脚本必须显式传 --target）
tools/test/build_tests.sh --target tst_codec_matrix

# 完整矩阵 + 极端叠加（CTest，约 67 s）
tools/test/run_test.sh tst_codec_matrix

# 只跑矩阵（约 37-44 s，输出 TSV）
FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
FFCHAN_FFMPEG=/usr/bin/ffmpeg \
FFCHAN_MATRIX_TSV=/tmp/ffchan-codec-matrix.tsv \
QT_QPA_PLATFORM=offscreen \
  ./build-tests/tests/tst_codec_matrix matrix_traverseOfferedCombinations

# 只跑两个失败用例
QT_QPA_PLATFORM=offscreen FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
  ./build-tests/tests/tst_codec_matrix presetFilters_keepYuv420p
QT_QPA_PLATFORM=offscreen FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
  ./build-tests/tests/tst_codec_matrix extremeStack_vaapiOddCropWithoutScale
```

- 预期：`Totals: 7 passed, 2 failed`（`presetFilters_keepYuv420p`、`extremeStack_vaapiOddCropWithoutScale`）；矩阵本身以“记录”为目的通过，失败组合全部落在 TSV 和本报告附录。
- 矩阵用 `QTemporaryDir` 输出，执行后立即删除；可用 `FFCHAN_MATRIX_TSV` 指定审计文件路径。

---

## 附录 A：98 条非 copy 静态失败（逐容器，stderr 摘要）

#### `mp4`（7 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `prores_ks` | `aac` | 234 | [mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `libopus` | 234 | [mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `libmp3lame` | 234 | [mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `flac` | 234 | [mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `ac3` | 234 | [mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `pcm_s16le` | 234 | [mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `none` | 234 | [mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |

#### `mov`（26 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `libx264` | `libopus` | 234 | [mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx264` | `flac` | 234 | [mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `libopus` | 234 | [mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `flac` | 234 | [mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `aac` | 234 | [mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `libopus` | 234 | [mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `libmp3lame` | 234 | [mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `flac` | 234 | [mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `ac3` | 234 | [mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `pcm_s16le` | 234 | [mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `none` | 234 | [mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `aac` | 234 | [mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `libopus` | 234 | [mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `libmp3lame` | 234 | [mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `flac` | 234 | [mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `ac3` | 234 | [mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `pcm_s16le` | 234 | [mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `none` | 234 | [mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `h264_vaapi` | `libopus` | 234 | [mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `h264_vaapi` | `flac` | 234 | [mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `libopus` | 234 | [mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `flac` | 234 | [mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `libopus` | 234 | [mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `flac` | 234 | [mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `none` | `libopus` | 234 | [mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `none` | `flac` | 234 | [mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |

#### `avi`（4 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `libx264` | `libopus` | 255 | [out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [vf#0:0 @ 0x…] Error sending frames to consumers: Operation not permitted |
| `mpeg4` | `libopus` | 255 | [out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [vf#0:0 @ 0x…] Error sending frames to consumers: Operation not permitted |
| `mjpeg` | `libopus` | 255 | [out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [vf#0:0 @ 0x…] Error sending frames to consumers: Operation not permitted |
| `none` | `libopus` | 255 | [out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [af#0:0 @ 0x…] Error sending frames to consumers: Operation not permitted |

#### `m4v`（47 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `libx264` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec opus in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx264` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec mp3 in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx264` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec flac in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx264` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec pcm_s16le in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `aac` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `ac3` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libx265` | `none` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `aac` | 234 | [ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `ac3` | 234 | [ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libsvtav1` | `none` | 234 | [ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `aac` | 234 | [ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `ac3` | 234 | [ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `libvpx-vp9` | `none` | 234 | [ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `h264_vaapi` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec opus in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `h264_vaapi` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec mp3 in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `h264_vaapi` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec flac in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `h264_vaapi` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec pcm_s16le in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `aac` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `ac3` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `hevc_vaapi` | `none` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `aac` | 234 | [ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `ac3` | 234 | [ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `prores_ks` | `none` | 234 | [ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `none` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec opus in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `none` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec mp3 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `none` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec flac in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `none` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec pcm_s16le in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |

#### `3gp`（5 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `libx264` | `libopencore_amrnb` | 218 | [libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:1/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height. |
| `mpeg4` | `libopencore_amrnb` | 218 | [libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:1/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height. |
| `h263p` | `aac` | 234 | [3gp @ 0x…] Could not find tag for codec h263p in stream #0, codec not currently supported in container; [out#0/3gp @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `h263p` | `libopencore_amrnb` | 218 | [libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:1/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height. |
| `none` | `libopencore_amrnb` | 218 | [libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:0/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height. |

#### `mxf`（2 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `dnxhd` | `pcm_s16le` | 234 | [dnxhd @ 0x…] video parameters incompatible with DNxHD. Valid DNxHD profiles:; [dnxhd @ 0x…] ff_frame_thread_encoder_init failed |
| `dnxhd` | `pcm_s24le` | 234 | [dnxhd @ 0x…] video parameters incompatible with DNxHD. Valid DNxHD profiles:; [dnxhd @ 0x…] ff_frame_thread_encoder_init failed |

#### `f4v`（3 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `flv` | `aac` | 234 | [f4v @ 0x…] Could not find tag for codec flv1 in stream #0, codec not currently supported in container; [out#0/f4v @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `flv` | `libmp3lame` | 234 | [f4v @ 0x…] Could not find tag for codec flv1 in stream #0, codec not currently supported in container; [out#0/f4v @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `flv` | `none` | 234 | [f4v @ 0x…] Could not find tag for codec flv1 in stream #0, codec not currently supported in container; [out#0/f4v @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |

#### `aac`（1 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `none` | `alac` | 234 | [adts @ 0x…] adts muxer supports only codec aac for type audio; [out#0/adts @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |

#### `amr`（1 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `none` | `libopencore_amrnb` | 218 | [libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:0/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height. |

#### `caf`（2 条）

| video | audio | exit | stderr 摘要 |
|---|---|---:|---|
| `none` | `aac` | 176 | [caf @ 0x…] muxing codec currently unsupported; [out#0/caf @ 0x…] Could not write header (incorrect codec parameters ?): Not yet implemented in FFmpeg, patches welcome |
| `none` | `libopus` | 176 | [caf @ 0x…] muxing codec currently unsupported; [out#0/caf @ 0x…] Could not write header (incorrect codec parameters ?): Not yet implemented in FFmpeg, patches welcome |


## 附录 B：41 条 copy 相关失败（源固定 H.264+AAC）

| 容器 | video | audio | exit | stderr 摘要 |
|---|---|---|---:|---|
| `mp4` | `prores_ks` | `copy` | 234 | [mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `webm` | `libvpx-vp9` | `copy` | 234 | [out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument |
| `webm` | `libvpx` | `copy` | 234 | [out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument |
| `webm` | `libaom-av1` | `copy` | 234 | [out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument |
| `webm` | `copy` | `libopus` | 234 | [out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument |
| `webm` | `copy` | `libvorbis` | 234 | [out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument |
| `webm` | `copy` | `copy` | 234 | [out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed! |
| `webm` | `copy` | `none` | 234 | [out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed! |
| `webm` | `none` | `copy` | 234 | [out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed! |
| `mov` | `libsvtav1` | `copy` | 234 | [mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `mov` | `libvpx-vp9` | `copy` | 234 | [mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `mov` | `copy` | `libopus` | 234 | [mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `mov` | `copy` | `flac` | 234 | [mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `avi` | `copy` | `libopus` | 255 | [out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [af#0:1 @ 0x…] Error sending frames to consumers: Operation not permitted |
| `m4v` | `libx265` | `copy` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `m4v` | `libsvtav1` | `copy` | 234 | [ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `m4v` | `libvpx-vp9` | `copy` | 234 | [ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `m4v` | `hevc_vaapi` | `copy` | 234 | [ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `m4v` | `prores_ks` | `copy` | 234 | [ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `m4v` | `copy` | `libopus` | 234 | [ipod @ 0x…] Could not find tag for codec opus in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `m4v` | `copy` | `libmp3lame` | 234 | [ipod @ 0x…] Could not find tag for codec mp3 in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `m4v` | `copy` | `flac` | 234 | [ipod @ 0x…] Could not find tag for codec flac in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `m4v` | `copy` | `pcm_s16le` | 234 | [ipod @ 0x…] Could not find tag for codec pcm_s16le in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `3gp` | `h263p` | `copy` | 234 | [3gp @ 0x…] Could not find tag for codec h263p in stream #0, codec not currently supported in container; [out#0/3gp @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `3gp` | `copy` | `libopencore_amrnb` | 218 | [libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:1/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height. |
| `ogv` | `copy` | `libvorbis` | 234 | [out#0/ogv @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument |
| `ogv` | `copy` | `libopus` | 234 | [out#0/ogv @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument |
| `ogv` | `copy` | `flac` | 234 | [out#0/ogv @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument |
| `mpg` | `mpeg2video` | `copy` | 234 | [out#0/mpeg @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument |
| `mpg` | `mpeg1video` | `copy` | 234 | [out#0/mpeg @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument |
| `mpg` | `copy` | `copy` | 234 | [out#0/mpeg @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed! |
| `mpg` | `none` | `copy` | 234 | [out#0/mpeg @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed! |
| `vob` | `mpeg2video` | `copy` | 234 | [out#0/svcd @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument |
| `vob` | `mpeg1video` | `copy` | 234 | [out#0/svcd @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument |
| `vob` | `copy` | `copy` | 234 | [out#0/svcd @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed! |
| `vob` | `none` | `copy` | 234 | [out#0/svcd @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed! |
| `f4v` | `flv` | `copy` | 234 | [f4v @ 0x…] Could not find tag for codec flv1 in stream #0, codec not currently supported in container; [out#0/f4v @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `mp3` | `none` | `copy` | 234 | [mp3 @ 0x…] Invalid audio stream. Exactly one MP3 audio stream is required.; [out#0/mp3 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `flac` | `none` | `copy` | 234 | [flac @ 0x…] Invalid audio stream. Exactly one FLAC audio stream is required.; [out#0/flac @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |
| `opus` | `none` | `copy` | 234 | [out#0/opus @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed! |
| `ac3` | `none` | `copy` | 234 | [ac3 @ 0x…] ac3 muxer supports only codec ac3 for type audio; [out#0/ac3 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument |

## 附录 C：11 条 both-none 组合

- `mp4`
- `mkv`
- `webm`
- `mov`
- `flv`
- `avi`
- `ts`
- `m4v`
- `f4v`
- `nut`
- `mka`

## 附录 D：失败组合的完整 ffmpeg 命令（逐条）

### D.1 非 copy 失败（98 条，完整命令）

> 先执行 `mkdir -p /tmp/ffchan-matrix-repro`；输出文件会写到该目录（可重复覆盖）。

1. `mp4/prores_ks/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a aac -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mp4
   ```
   stderr: `[mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
2. `mp4/prores_ks/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mp4
   ```
   stderr: `[mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
3. `mp4/prores_ks/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a libmp3lame -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mp4
   ```
   stderr: `[mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
4. `mp4/prores_ks/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mp4
   ```
   stderr: `[mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
5. `mp4/prores_ks/ac3` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a ac3 -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mp4
   ```
   stderr: `[mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
6. `mp4/prores_ks/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a pcm_s16le -movflags +faststart /tmp/ffchan-matrix-repro/case.mp4
   ```
   stderr: `[mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
7. `mp4/prores_ks/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -an -movflags +faststart /tmp/ffchan-matrix-repro/case.mp4
   ```
   stderr: `[mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
8. `mov/libx264/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx264 -crf 30 -preset ultrafast -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
9. `mov/libx264/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx264 -crf 30 -preset ultrafast -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
10. `mov/libx265/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
11. `mov/libx265/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
12. `mov/libsvtav1/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a aac -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
13. `mov/libsvtav1/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
14. `mov/libsvtav1/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a libmp3lame -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
15. `mov/libsvtav1/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
16. `mov/libsvtav1/ac3` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a ac3 -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
17. `mov/libsvtav1/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a pcm_s16le -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
18. `mov/libsvtav1/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -an -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
19. `mov/libvpx-vp9/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a aac -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
20. `mov/libvpx-vp9/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
21. `mov/libvpx-vp9/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a libmp3lame -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
22. `mov/libvpx-vp9/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
23. `mov/libvpx-vp9/ac3` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a ac3 -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
24. `mov/libvpx-vp9/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a pcm_s16le -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
25. `mov/libvpx-vp9/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -an -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
26. `mov/h264_vaapi/libopus` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h264_vaapi -qp 30 -vf format=nv12,hwupload -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
27. `mov/h264_vaapi/flac` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h264_vaapi -qp 30 -vf format=nv12,hwupload -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
28. `mov/hevc_vaapi/libopus` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
29. `mov/hevc_vaapi/flac` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
30. `mov/prores_ks/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
31. `mov/prores_ks/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
32. `mov/none/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
33. `mov/none/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
34. `avi/libx264/libopus` exit=255

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx264 -crf 30 -preset ultrafast -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.avi
   ```
   stderr: `[out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [vf#0:0 @ 0x…] Error sending frames to consumers: Operation not permitted`
35. `avi/mpeg4/libopus` exit=255

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v mpeg4 -crf 30 -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.avi
   ```
   stderr: `[out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [vf#0:0 @ 0x…] Error sending frames to consumers: Operation not permitted`
36. `avi/mjpeg/libopus` exit=255

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v mjpeg -crf 30 -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.avi
   ```
   stderr: `[out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [vf#0:0 @ 0x…] Error sending frames to consumers: Operation not permitted`
37. `avi/none/libopus` exit=255

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.avi
   ```
   stderr: `[out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [af#0:0 @ 0x…] Error sending frames to consumers: Operation not permitted`
38. `m4v/libx264/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx264 -crf 30 -preset ultrafast -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec opus in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
39. `m4v/libx264/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx264 -crf 30 -preset ultrafast -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec mp3 in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
40. `m4v/libx264/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx264 -crf 30 -preset ultrafast -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec flac in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
41. `m4v/libx264/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx264 -crf 30 -preset ultrafast -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec pcm_s16le in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
42. `m4v/libx265/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
43. `m4v/libx265/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
44. `m4v/libx265/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
45. `m4v/libx265/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
46. `m4v/libx265/ac3` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a ac3 -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
47. `m4v/libx265/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
48. `m4v/libx265/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -an /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
49. `m4v/libsvtav1/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
50. `m4v/libsvtav1/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
51. `m4v/libsvtav1/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
52. `m4v/libsvtav1/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
53. `m4v/libsvtav1/ac3` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a ac3 -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
54. `m4v/libsvtav1/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
55. `m4v/libsvtav1/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -an /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
56. `m4v/libvpx-vp9/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
57. `m4v/libvpx-vp9/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
58. `m4v/libvpx-vp9/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
59. `m4v/libvpx-vp9/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
60. `m4v/libvpx-vp9/ac3` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a ac3 -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
61. `m4v/libvpx-vp9/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
62. `m4v/libvpx-vp9/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -an /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
63. `m4v/h264_vaapi/libopus` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h264_vaapi -qp 30 -vf format=nv12,hwupload -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec opus in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
64. `m4v/h264_vaapi/libmp3lame` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h264_vaapi -qp 30 -vf format=nv12,hwupload -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec mp3 in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
65. `m4v/h264_vaapi/flac` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h264_vaapi -qp 30 -vf format=nv12,hwupload -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec flac in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
66. `m4v/h264_vaapi/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h264_vaapi -qp 30 -vf format=nv12,hwupload -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec pcm_s16le in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
67. `m4v/hevc_vaapi/aac` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
68. `m4v/hevc_vaapi/libopus` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
69. `m4v/hevc_vaapi/libmp3lame` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
70. `m4v/hevc_vaapi/flac` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
71. `m4v/hevc_vaapi/ac3` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a ac3 -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
72. `m4v/hevc_vaapi/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
73. `m4v/hevc_vaapi/none` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -an /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
74. `m4v/prores_ks/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
75. `m4v/prores_ks/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
76. `m4v/prores_ks/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
77. `m4v/prores_ks/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
78. `m4v/prores_ks/ac3` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a ac3 -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
79. `m4v/prores_ks/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
80. `m4v/prores_ks/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -an /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
81. `m4v/none/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec opus in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
82. `m4v/none/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec mp3 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
83. `m4v/none/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec flac in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
84. `m4v/none/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec pcm_s16le in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
85. `3gp/libx264/libopencore_amrnb` exit=218

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx264 -crf 30 -preset ultrafast -c:a libopencore_amrnb -b:a 96k /tmp/ffchan-matrix-repro/case.3gp
   ```
   stderr: `[libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:1/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height.`
86. `3gp/mpeg4/libopencore_amrnb` exit=218

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v mpeg4 -crf 30 -c:a libopencore_amrnb -b:a 96k /tmp/ffchan-matrix-repro/case.3gp
   ```
   stderr: `[libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:1/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height.`
87. `3gp/h263p/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h263p -crf 30 -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/case.3gp
   ```
   stderr: `[3gp @ 0x…] Could not find tag for codec h263p in stream #0, codec not currently supported in container; [out#0/3gp @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
88. `3gp/h263p/libopencore_amrnb` exit=218

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h263p -crf 30 -c:a libopencore_amrnb -b:a 96k /tmp/ffchan-matrix-repro/case.3gp
   ```
   stderr: `[libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:1/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height.`
89. `3gp/none/libopencore_amrnb` exit=218

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a libopencore_amrnb -b:a 96k /tmp/ffchan-matrix-repro/case.3gp
   ```
   stderr: `[libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:0/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height.`
90. `mxf/dnxhd/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v dnxhd -crf 30 -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.mxf
   ```
   stderr: `[dnxhd @ 0x…] video parameters incompatible with DNxHD. Valid DNxHD profiles:; [dnxhd @ 0x…] ff_frame_thread_encoder_init failed`
91. `mxf/dnxhd/pcm_s24le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v dnxhd -crf 30 -c:a pcm_s24le /tmp/ffchan-matrix-repro/case.mxf
   ```
   stderr: `[dnxhd @ 0x…] video parameters incompatible with DNxHD. Valid DNxHD profiles:; [dnxhd @ 0x…] ff_frame_thread_encoder_init failed`
92. `f4v/flv/aac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v flv -crf 30 -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/case.f4v
   ```
   stderr: `[f4v @ 0x…] Could not find tag for codec flv1 in stream #0, codec not currently supported in container; [out#0/f4v @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
93. `f4v/flv/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v flv -crf 30 -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.f4v
   ```
   stderr: `[f4v @ 0x…] Could not find tag for codec flv1 in stream #0, codec not currently supported in container; [out#0/f4v @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
94. `f4v/flv/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v flv -crf 30 -an /tmp/ffchan-matrix-repro/case.f4v
   ```
   stderr: `[f4v @ 0x…] Could not find tag for codec flv1 in stream #0, codec not currently supported in container; [out#0/f4v @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
95. `aac/none/alac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a alac /tmp/ffchan-matrix-repro/case.aac
   ```
   stderr: `[adts @ 0x…] adts muxer supports only codec aac for type audio; [out#0/adts @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
96. `amr/none/libopencore_amrnb` exit=218

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a libopencore_amrnb -b:a 96k /tmp/ffchan-matrix-repro/case.amr
   ```
   stderr: `[libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:0/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height.`
97. `caf/none/aac` exit=176

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a aac -b:a 96k /tmp/ffchan-matrix-repro/case.caf
   ```
   stderr: `[caf @ 0x…] muxing codec currently unsupported; [out#0/caf @ 0x…] Could not write header (incorrect codec parameters ?): Not yet implemented in FFmpeg, patches welcome`
98. `caf/none/libopus` exit=176

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.caf
   ```
   stderr: `[caf @ 0x…] muxing codec currently unsupported; [out#0/caf @ 0x…] Could not write header (incorrect codec parameters ?): Not yet implemented in FFmpeg, patches welcome`

### D.2 copy 相关失败（41/172 条，完整命令）

> 源文件固定为 H.264 + AAC；`copy` 是否合法取决于源编码，服务列表本身不做源过滤。

1. `mp4/prores_ks/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a copy -movflags +faststart /tmp/ffchan-matrix-repro/case.mp4
   ```
   stderr: `[mp4 @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/mp4 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
2. `webm/libvpx-vp9/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a copy /tmp/ffchan-matrix-repro/case.webm
   ```
   stderr: `[out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument`
3. `webm/libvpx/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx -crf 30 -b:v 0 -cpu-used 5 -c:a copy /tmp/ffchan-matrix-repro/case.webm
   ```
   stderr: `[out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument`
4. `webm/libaom-av1/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libaom-av1 -crf 30 -c:a copy /tmp/ffchan-matrix-repro/case.webm
   ```
   stderr: `[out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument`
5. `webm/copy/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.webm
   ```
   stderr: `[out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument`
6. `webm/copy/libvorbis` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libvorbis -b:a 96k /tmp/ffchan-matrix-repro/case.webm
   ```
   stderr: `[out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument`
7. `webm/copy/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a copy /tmp/ffchan-matrix-repro/case.webm
   ```
   stderr: `[out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed!`
8. `webm/copy/none` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -an /tmp/ffchan-matrix-repro/case.webm
   ```
   stderr: `[out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed!`
9. `webm/none/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a copy /tmp/ffchan-matrix-repro/case.webm
   ```
   stderr: `[out#0/webm @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed!`
10. `mov/libsvtav1/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a copy -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] av1 only supported in MP4 and AVIF.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
11. `mov/libvpx-vp9/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a copy -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] vp9 only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
12. `mov/copy/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libopus -b:a 96k -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] opus only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
13. `mov/copy/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a flac -movflags +faststart /tmp/ffchan-matrix-repro/case.mov
   ```
   stderr: `[mov @ 0x…] flac only supported in MP4.; [out#0/mov @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
14. `avi/copy/libopus` exit=255

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.avi
   ```
   stderr: `[out#0/avi @ 0x…] Could not write header (incorrect codec parameters ?): Operation not permitted; [af#0:1 @ 0x…] Error sending frames to consumers: Operation not permitted`
15. `m4v/libx265/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libx265 -crf 30 -preset ultrafast -c:a copy /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
16. `m4v/libsvtav1/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libsvtav1 -crf 30 -preset 11 -c:a copy /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec av1 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
17. `m4v/libvpx-vp9/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v libvpx-vp9 -crf 30 -b:v 0 -cpu-used 5 -c:a copy /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec vp9 in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
18. `m4v/hevc_vaapi/copy` exit=234

   ```bash
   ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v hevc_vaapi -qp 30 -vf format=nv12,hwupload -c:a copy /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec hevc in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
19. `m4v/prores_ks/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v prores_ks -crf 30 -c:a copy /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec prores in stream #0, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
20. `m4v/copy/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec opus in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
21. `m4v/copy/libmp3lame` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libmp3lame -b:a 96k /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec mp3 in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
22. `m4v/copy/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a flac /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec flac in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
23. `m4v/copy/pcm_s16le` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a pcm_s16le /tmp/ffchan-matrix-repro/case.m4v
   ```
   stderr: `[ipod @ 0x…] Could not find tag for codec pcm_s16le in stream #1, codec not currently supported in container; [out#0/ipod @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
24. `3gp/h263p/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v h263p -crf 30 -c:a copy /tmp/ffchan-matrix-repro/case.3gp
   ```
   stderr: `[3gp @ 0x…] Could not find tag for codec h263p in stream #0, codec not currently supported in container; [out#0/3gp @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
25. `3gp/copy/libopencore_amrnb` exit=218

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libopencore_amrnb -b:a 96k /tmp/ffchan-matrix-repro/case.3gp
   ```
   stderr: `[libopencore_amrnb @ 0x…] Only 8000Hz sample rate supported; [aost#0:1/libopencore_amrnb @ 0x…] [enc:libopencore_amrnb @ 0x…] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height.`
26. `ogv/copy/libvorbis` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libvorbis -b:a 96k /tmp/ffchan-matrix-repro/case.ogv
   ```
   stderr: `[out#0/ogv @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument`
27. `ogv/copy/libopus` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a libopus -b:a 96k /tmp/ffchan-matrix-repro/case.ogv
   ```
   stderr: `[out#0/ogv @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument`
28. `ogv/copy/flac` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a flac /tmp/ffchan-matrix-repro/case.ogv
   ```
   stderr: `[out#0/ogv @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [af#0:1 @ 0x…] Error sending frames to consumers: Invalid argument`
29. `mpg/mpeg2video/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v mpeg2video -crf 30 -c:a copy /tmp/ffchan-matrix-repro/case.mpg
   ```
   stderr: `[out#0/mpeg @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument`
30. `mpg/mpeg1video/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v mpeg1video -crf 30 -c:a copy /tmp/ffchan-matrix-repro/case.mpg
   ```
   stderr: `[out#0/mpeg @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument`
31. `mpg/copy/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a copy /tmp/ffchan-matrix-repro/case.mpg
   ```
   stderr: `[out#0/mpeg @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed!`
32. `mpg/none/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a copy /tmp/ffchan-matrix-repro/case.mpg
   ```
   stderr: `[out#0/mpeg @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed!`
33. `vob/mpeg2video/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v mpeg2video -crf 30 -c:a copy /tmp/ffchan-matrix-repro/case.vob
   ```
   stderr: `[out#0/svcd @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument`
34. `vob/mpeg1video/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v mpeg1video -crf 30 -c:a copy /tmp/ffchan-matrix-repro/case.vob
   ```
   stderr: `[out#0/svcd @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; [vf#0:0 @ 0x…] Error sending frames to consumers: Invalid argument`
35. `vob/copy/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v copy -c:a copy /tmp/ffchan-matrix-repro/case.vob
   ```
   stderr: `[out#0/svcd @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed!`
36. `vob/none/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a copy /tmp/ffchan-matrix-repro/case.vob
   ```
   stderr: `[out#0/svcd @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed!`
37. `f4v/flv/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -c:v flv -crf 30 -c:a copy /tmp/ffchan-matrix-repro/case.f4v
   ```
   stderr: `[f4v @ 0x…] Could not find tag for codec flv1 in stream #0, codec not currently supported in container; [out#0/f4v @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
38. `mp3/none/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a copy /tmp/ffchan-matrix-repro/case.mp3
   ```
   stderr: `[mp3 @ 0x…] Invalid audio stream. Exactly one MP3 audio stream is required.; [out#0/mp3 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
39. `flac/none/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a copy /tmp/ffchan-matrix-repro/case.flac
   ```
   stderr: `[flac @ 0x…] Invalid audio stream. Exactly one FLAC audio stream is required.; [out#0/flac @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
40. `opus/none/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a copy /tmp/ffchan-matrix-repro/case.opus
   ```
   stderr: `[out#0/opus @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument; Conversion failed!`
41. `ac3/none/copy` exit=234

   ```bash
   ffmpeg -y -i /media/Coding/FFChan/build-tests/test-fixtures/sample_h264.mp4 -t 1.000 -vn -c:a copy /tmp/ffchan-matrix-repro/case.ac3
   ```
   stderr: `[ac3 @ 0x…] ac3 muxer supports only codec ac3 for type audio; [out#0/ac3 @ 0x…] Could not write header (incorrect codec parameters ?): Invalid argument`
