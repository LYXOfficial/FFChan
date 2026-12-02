# FFmpegService 测试报告与缺陷记录

> 任务：`task-1` — 为 `src/services/FFmpegService.{h,cpp}` 编写 Qt Test 单元/集成测试，尽量真实执行 ffmpeg/ffprobe，记录真实缺陷。
>
> 测试文件：`tests/unit/tst_ffmpeg_service.cpp`（新增）
>
> 报告日期：2026-12-02（02:10 修订：根据 Lead 真机 GUI 验证，FFMPEG-01 降级为观察项 OBS-01）

---

## 1. 概述与环境

### 1.1 结论

- 共执行 **117** 个测试调用（含 data-driven 行）：**113 通过，4 失败，0 跳过**，总耗时约 **10.5 s**。
- 确认 **4 个真实缺陷**：**0 个 P0，0 个 P1，2 个 P2（FFMPEG-02/03），2 个 P3（FFMPEG-04/05）**。
- 另有 **1 个观察项 OBS-01**：10-bit `yuv420p10le` 不触发兼容代理，属于“文档与实现不一致/需确认”，**不是 P2 缺陷**（Lead 已验证真实 GUI + Qt MediaPlayer 能正常播放，见第 3 节 OBS-01）。
- VA-API 硬编路径在本机 **真实可用**：`h264_vaapi` 真实转码输出可完整解码，进度正常到 1.0，`taskFinished(true, "completed")`。
- 本报告只记录缺陷，**未修改 `src/`、`qml/`、`CMakeLists.txt`、`Makefile`、`.vscode`**。

### 1.2 测试环境

| 项目 | 值 |
|---|---|
| 工作目录 | `/media/Coding/FFChan` |
| 构建目录 | `build-tests`（`FFCHAN_BUILD_TESTS=ON`，`CMAKE_BUILD_TYPE=Debug`，ccache） |
| 编译器 | GCC 16.2.1 20260810 |
| Qt | 6.12.1（Qt Test / Qt Multimedia FFmpeg 后端） |
| ffmpeg / ffprobe | n9.1（GPL，启用 libx264 / libx265 / libsvtav1 / libvpx / vaapi / amf / vulkan） |
| CPU | 13th Gen Intel Core i5-13400TEF（16 线程） |
| GPU | AMD RX 6600（`/sys/class/drm/card1/device/vendor = 0x1002`） |
| 硬件加速 | VA-API 可用：`/dev/dri/renderD128`，`ffmpeg -hwaccels` 含 `vaapi`；实测 `h264_vaapi` / `hevc_vaapi` 空编码成功；AMF 因缺少 `libamfrt64.so.1` 不可用，`av1_vaapi` / `vp9_vaapi` 无编码 entrypoint |
| 显示环境 | `QT_QPA_PLATFORM=offscreen`（ctest 自带；直接运行测试二进制时手动覆盖，避免继承全局 wayland） |
| 音频设备 | 存在 PulseAudio 默认输出设备（`liveMixAudio` 正/反向路径都执行到了） |

### 1.3 测试隔离与清理

- `initTestCase()` 使用临时目录重定向 `QSettings`（`QSettings::setPath` + 独立 org/app 名），**不会读写开发者真实 `~/.config`**，也不会污染仓库根目录 `config.yaml`。
- 所有真实输出均写入 `QTemporaryDir`；`prepareCompatProxy` / `renderPreviewClip` 自身固定写到 `QDir::temp()`，测试在断言后主动删除捕获到的临时文件，服务析构时也会清理。
- 每个测试用例都可单独重复运行；连续运行 3 次结果一致（113/4/0）。

---

## 2. 覆盖概况

测试文件按功能分为 8 组，全部使用真实 `ffmpeg` / `ffprobe` 执行（除纯参数拼接断言外）：

| 组 | 覆盖点 | 测试数 |
|---|---|---|
| 1. 版本 / 硬件探测 | `refreshVersion()`、`ffmpegPath/ffprobePath`、GPU vendor（与 `/sys/class/drm` 独立核对）、`hwAccelModes`、`activeHwApi`、`resolveHwEncoder`、设置偏好 | 6 |
| 2. 转码参数 | 基础转码、`-ss/-t`、纯音频容器、copy、scale/crop/pad（含 pad 颜色）、旋转/翻转、EQ/模糊/锐化/预设/反色/reverse、5 段 EQ/压缩/混响/限幅/loudnorm/areverse、faststart/metadata/extraArgs、VA-API 参数 | 13 |
| 3. 真实转码 | libx264、完整视频+音频滤镜链、VA-API、优雅取消、失败、硬崩溃（SIGKILL 注入） | 6 |
| 4. 抽帧 / 批量 / GIF | 真实 PNG 抽帧（160×90）、JPG/WebP 质量参数、批量 fps=2 输出 2 帧、GIF 调色板管线 15 帧 | 5 |
| 5. `probeMedia` | 视频+音频元数据、缺失文件、无音频、纯音频、旋转元数据（240×320 display）、MKV 容器时长缺失回退（真实修补 Segment Duration） | 4 |
| 6. 兼容代理 | `needsCompatProxy` fixture/synthetic 矩阵、10-bit 专项、`prepareCompatProxy` yuv444 转码 / WMV 转码 / H.264 免转封装 / 非法输入 / 不可用 info | 9 |
| 7. 预览与混音 | `renderPreviewClip` 视频（旋转+EQ）与纯音频、非法输入、`startLiveMixAudio` 非法输入 / 有声卡启动停止 | 5 |
| 8. 静态矩阵/工具 | `canStreamCopy` 30 行矩阵 + 真实正向/反向验证、codec 列表可用性、容器分类、`formatTime`、`suggestOutputPath`、`formatCommand`、媒体分类 + probe 回退 | 12 |

**已经通过的关键真实媒体验证**（说明测试不是只比字符串）：

- `libx264` 裁剪真实转码：输入 4 s，`-ss 1 -t 2`，输出 ffprobe `h264+aac`，时长 ≈2 s，`ffmpeg -v error -i out -f null -` 全部通过；进度信号单调递增且最终 = 1.0。
- **VA-API 真实转码**：`h264_vaapi` + `scale=320:180`，输出 `h264/yuv420p/320×180/≈2 s`，完整解码无错误。
- **完整滤镜链真实转码**：`crop→transpose→hflip→scale/pad→eq→sepia→gblur→unsharp` + `EQ→acompressor→aecho→volume→alimiter→loudnorm`，输出 320×320、h264+aac，可解码。
- 抽取 PNG 帧真实尺寸 160×90；批量抽帧 fps=2 输出 2 帧；GIF 输出 160×90/15 帧/1.5 s，可解码。
- 旋转元数据：`sample_rotate.mp4` 原始 320×240，`probeMedia` 返回 `displayRotation=90`、`displayWidth=240`、`displayHeight=320`。
- MKV 时长回退：将 Matroska Segment Duration 置 0 后，ffprobe 容器 duration 缺失，`probeMedia` 仍通过流 `DURATION` tag 得到 ≈2.0 s。
- 兼容代理：yuv444→h264/yuv420p 可定位代理；WMV（wmv2+wmav2）→h264+aac；已是 h264/yuv420p 的 MKV 走 `-c:v copy` 快速重封装，时长 ≈4 s。
- 预览片段：视频预览（旋转 90°）输出 360×640、时长 ≈2 s；纯音频预览输出 `pcm_s16le` WAV、时长 ≈1.5 s。
- 实时混音：有效输入 + 有声卡时 `liveMixActive=true`，`stopLiveMixAudio()` 后回到 false；非法输入保持 false。
- `canStreamCopy` 30 行矩阵（Matroska/NUT 通用、WebM/FLV/TS/WMV/MPG/3GP/MXF/AVI 视频、各类音频）全部符合预期（除第 4 节记录的两个反向缺陷）。

---

## 3. 失败用例表

| ID | 严重级别 | 测试函数 | 摘要 | 涉及源码 |
|---|---|---|---|---|
| FFMPEG-02 | **P2** | `compatibleCodecMatrix_offeredCombinationsAreUsable` | 编码器/容器列表提供 7 组 ffmpeg 无法 mux 的组合 | `FFmpegService.cpp:591, 626, 659-663, 691, 698-707` |
| FFMPEG-03 | **P2** | `canStreamCopy_falsePositivesAreReallyCopyable` | `canStreamCopy()` 声称 ProRes 可复制进 MP4/M4V，实际必然失败 | `FFmpegService.cpp:723` |
| FFMPEG-04 | **P3** | `canStreamCopy_falseNegativesAreActuallyCopyable` | `canStreamCopy()` 误判 AVI+MP3、MP4+FLAC 不可复制 | `FFmpegService.cpp:733-747` |
| FFMPEG-05 | **P3** | `transcode_hardCrashEmitsSingleFinishedSignal` | 进程被 SIGKILL 时 `taskFinished` 重复发射两次 | `FFmpegService.cpp:1691-1713` |

**观察项（非缺陷，不进入修复队列）**

| ID | 结论 | 测试函数 | 说明 | 涉及源码 |
|---|---|---|---|---|
| OBS-01 | **需确认 / 文档与实现不一致** | `needsCompatProxy_tenBitHevcPolicyNeedsDocAlignment`（改为断言当前策略，测试通过） | 10-bit `yuv420p10le` 被白名单放行、不生成代理；Lead 真机 GUI 验证播放正常，判断为刻意兼容策略 | `FFmpegService.cpp:1194`；`AGENTS.md` 文档仍写“10-bit 需要代理” |

> 复现环境（下文命令均基于此）：
>
> ```bash
> cd /media/Coding/FFChan
> export FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures
> export FFCHAN_FFMPEG=/usr/bin/ffmpeg
> export QT_QPA_PLATFORM=offscreen
> tools/test/build_tests.sh --target tst_ffmpeg_service   # 注意：脚本必须显式传 --target
> # 单测运行：./build-tests/tests/tst_ffmpeg_service <测试函数名>
> ```

---

### OBS-01（观察项，非缺陷）10-bit `yuv420p10le` 不触发兼容代理 —— 文档与实现不一致，需产品确认

- **2026-12-02 02:10 修订**：Lead 使用真实 GUI + Qt MediaPlayer 在本机播放 `sample_10bit.mkv` **成功**（无 compat banner、画面正常）。因此 `yuv420p10le` 白名单应视为**刻意的兼容策略**，不再作为 P2 缺陷交给修复 agent。原 task-1 中的 `needsCompatProxy_tenBitHevcIsFlagged` 失败用例已改为 `needsCompatProxy_tenBitHevcPolicyNeedsDocAlignment`，断言当前策略（测试通过）。
- **当前行为（复现命令）**

  ```bash
  ffprobe -v error -show_entries stream=codec_name,pix_fmt -of default=nw=1 \
    build-tests/test-fixtures/sample_10bit.mkv
  # codec_name=hevc
  # pix_fmt=yuv420p10le

  ./build-tests/tests/tst_ffmpeg_service needsCompatProxy_tenBitHevcPolicyNeedsDocAlignment
  # PASS：needsCompatProxy() == false
  ```

- **文档与实现的差异**：`AGENTS.md` 的兼容代理章节仍写“10-bit / yuv444 等”需要代理；实际代码 `src/services/FFmpegService.cpp:1192-1196` 把 `yuv420p10le` 列入白名单：

  ```cpp
  const QString pf = info.value("pixFmt").toString().toLower();
  if (!pf.isEmpty() && pf != "yuv420p" && pf != "yuvj420p" &&
      pf != "nv12" && pf != "yuv420p10le") {   // 10-bit 被放行
    return true;
  }
  ```

- **需确认事项**：
  1. 10-bit HEVC（`yuv420p10le`）在 Qt MediaPlayer 上本机播放正常，是否所有平台/后端（Windows WMF、macOS AVFoundation）都能直接播放 10-bit？
  2. 10-bit VP9/AV1 或 `yuv422p10le`/`yuv444p10le` 是否也应加入白名单，还是只有 `yuv420p10le` 例外？
  3. 若决定保留白名单，请同步更新 `AGENTS.md`，避免后续测试/代码按文档误判。
- **影响**：纯文档/策略一致性问题；本机未观察到用户可见故障。

---

### FFMPEG-02（P2）codec 列表提供 7 组无法 mux 的组合

- **复现命令**

  ```bash
  ./build-tests/tests/tst_ffmpeg_service compatibleCodecMatrix_offeredCombinationsAreUsable
  ```

  单项原始 ffmpeg 复现（示例）：

  ```bash
  # 1) MP4 + ProRes
  ffmpeg -y -v error -i build-tests/test-fixtures/sample_h264.mp4 -t 1 \
    -c:v prores_ks -profile:v 0 -c:a aac /tmp/out.mp4
  # [mp4] Could not find tag for codec prores ... codec not currently supported in container

  # 2) 3GP + H.263+
  ffmpeg -y -v error -i build-tests/test-fixtures/sample_h264.mp4 -t 1 \
    -c:v h263p -c:a aac /tmp/out.3gp
  # [3gp] Could not find tag for codec h263p ... codec not currently supported in container

  # 3) CAF + AAC / Opus
  ffmpeg -y -v error -i build-tests/test-fixtures/sample_audio.wav -c:a aac /tmp/out.caf
  # [caf] muxing codec currently unsupported

  # 4) AVI + Opus
  ffmpeg -y -v error -i build-tests/test-fixtures/sample_h264.mp4 -t 1 \
    -c:v libx264 -c:a libopus /tmp/out.avi
  # [out#0/avi] Could not write header ... Operation not permitted

  # 5) 3GP + AMR-NB（未重采样到 8 kHz）
  ffmpeg -y -v error -i build-tests/test-fixtures/sample_h264.mp4 -t 1 \
    -c:v libx264 -c:a libopencore_amrnb /tmp/out.3gp
  # [libopencore_amrnb] Only 8000Hz sample rate supported
  ```

- **期望**：`compatibleVideoCodecs(container)` / `compatibleAudioCodecs(container)` 返回的每个选项都应能被 `buildTranscodeArgs()` + 真实 ffmpeg 成功产出。用户界面上可选的编码器不应在点击“开始”后立即失败。
- **实际**：以下 7 组由服务端列表提供、真实执行失败：

  | 容器 | 类型 | 编码器 | ffmpeg 错误 |
  |---|---|---|---|
  | mp4 | video | `prores_ks` | Could not find tag for codec prores |
  | m4v | video | `prores_ks` | Could not find tag for codec prores（ipod muxer） |
  | 3gp | video | `h263p` | Could not find tag for codec h263p |
  | caf | audio | `aac` | muxing codec currently unsupported |
  | caf | audio | `libopus` | muxing codec currently unsupported |
  | avi | audio | `libopus` | Could not write header: Operation not permitted |
  | 3gp | audio | `libopencore_amrnb` | Only 8000Hz sample rate supported |

- **证据**（测试输出原文，节选）：

  ```text
  FAIL!  : TestFFmpegService::compatibleCodecMatrix_offeredCombinationsAreUsable()
  'failures.isEmpty()' returned FALSE. (codec lists advertise container/codec
  combinations ffmpeg cannot mux:
  mp4/video/prores_ks: ... Could not find tag for codec prores ...
  m4v/video/prores_ks: ... Could not find tag for codec prores ...
  3gp/video/h263p: ... Could not find tag for codec h263p ...
  caf/audio/aac: ... muxing codec currently unsupported ...
  caf/audio/libopus: ... muxing codec currently unsupported ...
  avi/audio/libopus: ... Could not write header ... Operation not permitted ...
  3gp/audio/libopencore_amrnb: ... Only 8000Hz sample rate supported ...)
  ```

- **源码位置**：
  - MP4/M4V 等默认列表加入 Apple ProRes：`src/services/FFmpegService.cpp:626`（默认分支 `611-629` 覆盖 mp4/mkv/mov/m4v/nut）。
  - 3GP 视频列表加入 `h263p`：`src/services/FFmpegService.cpp:591`。
  - CAF 音频列表加入 `aac` / `libopus`：`src/services/FFmpegService.cpp:659-663`。
  - 3GP 音频列表加入 `libopencore_amrnb`：`src/services/FFmpegService.cpp:691`。
  - AVI 音频走默认分支，含 `libopus`：`src/services/FFmpegService.cpp:698-707`（`libopus` 在 701 行）。
  - UI 消费点：`qml/pages/ConvertPage.qml:497-499`（直接把列表灌入 ComboBox，无二次校验）。
- **影响**：用户选择了下拉框里“支持”的编码器后，ffmpeg 在写 header 阶段立即失败；对 ProRes→MP4 这种长编码甚至可能先浪费编码时间（取决于 muxer 报错时机）。P2。
- **建议修复方向（仅记录）**：按容器实际 muxer tag 收敛列表；ProRes 仅在 mov/mkv/nut 中提供；3GP 移除 `h263p`；CAF 仅保留 `alac/pcm_*`；AVI 移除 `libopus`；AMR-NB 需要强制 `-ar 8000 -ac 1` 并在列表中标注。

---

### FFMPEG-03（P2）`canStreamCopy()` 对 ProRes→MP4/M4V 误报可用

- **复现命令**

  ```bash
  ./build-tests/tests/tst_ffmpeg_service canStreamCopy_falsePositivesAreReallyCopyable
  ```

  原始复现：

  ```bash
  ffmpeg -y -v error -i build-tests/test-fixtures/sample_h264.mp4 -t 1 \
    -c:v prores_ks -profile:v 0 -an /tmp/prores-src.mov
  ffmpeg -y -v error -i /tmp/prores-src.mov -c:v copy -an /tmp/copy.mp4
  # [mp4] Could not find tag for codec prores ... codec not currently supported in container
  ffmpeg -y -v error -i /tmp/prores-src.mov -c:v copy -an /tmp/copy.m4v
  # [ipod] Could not find tag for codec prores ...
  ```

- **期望**：`canStreamCopy("mp4", "prores", true) == false`；`canStreamCopy("m4v", "prores", true) == false`。该 API 在 `qml/pages/ConvertPage.qml:508` 用于校验用户之前选中的 “copy” 是否仍然合法。
- **实际**：两者都返回 `true`；UI 会保留 “直接复制” 选项，用户点击开始后 ffmpeg 在写 header 阶段失败。
- **证据**（测试输出原文）：

  ```text
  FAIL!  : TestFFmpegService::canStreamCopy_falsePositivesAreReallyCopyable()
  'failures.isEmpty()' returned FALSE. (canStreamCopy() advertises copies that are impossible:
  mp4: canStreamCopy='true' but ffmpeg failed: [mp4 @ ...] Could not find tag for codec
       prores in stream #0, codec not currently supported in container | ... Invalid argument
  m4v: canStreamCopy='true' but ffmpeg failed: [ipod @ ...] Could not find tag for codec
       prores in stream #0, codec not currently supported in container | ... Invalid argument)
  ```

- **源码位置**：`src/services/FFmpegService.cpp:723`：

  ```cpp
  if (c == "mp4" || c == "mov" || c == "m4v")
    return s == "h264" || s == "hevc" || s == "av1" || s == "vp9" ||
           s == "mpeg4" || s == "prores";
  ```

  MOV 容器确实支持 ProRes，但同一分支把 mp4/m4v（ipod muxer）也当成支持。
- **影响**：P2。Remux/复制路径对 MP4 用户可见地失败；`syncCodecsForContainer()` 的校验失效。
- **建议修复方向（仅记录）**：拆分 `mov` 与 `mp4/m4v` 分支；或直接验证目标 muxer 的 codec tag。

---

### FFMPEG-04（P3）`canStreamCopy()` 误判可复制的音频组合

- **复现命令**

  ```bash
  ./build-tests/tests/tst_ffmpeg_service canStreamCopy_falseNegativesAreActuallyCopyable
  ```

  原始复现（均成功）：

  ```bash
  ffmpeg -y -v error -i build-tests/test-fixtures/sample_audio.mp3 -c:a copy /tmp/copy.avi
  ffmpeg -y -v error -i build-tests/test-fixtures/sample_audio.flac -c:a copy /tmp/copy.mp4
  ```

- **期望**：`canStreamCopy("avi", "mp3", false) == true`，`canStreamCopy("mp4", "flac", false) == true`。ffmpeg 真实流复制成功。
- **实际**：均返回 `false`。UI 的 `syncCodecsForContainer()`（`qml/pages/ConvertPage.qml:519`）不会纠正，但用户从其它容器切换到 AVI/MP4 时，之前选中的 “直接复制” 会被静默重置为第一个编码器，导致不必要的重编码。
- **证据**（测试输出原文）：

  ```text
  FAIL!  : TestFFmpegService::canStreamCopy_falseNegativesAreActuallyCopyable()
  'failures.isEmpty()' returned FALSE. (canStreamCopy() rejects supported audio stream copies:
  avi/mp3: canStreamCopy() returned false but stream copy succeeds
  mp4/flac: canStreamCopy() returned false but stream copy succeeds)
  ```

- **源码位置**：`src/services/FFmpegService.cpp:733-747` 音频分支：
  - `avi` 没有单独 case，直接落到最后的 `return false`；
  - `mp4` 分支 `735` 行只允许 `aac/mp3/opus/alac/ac3`，未包含 `flac`（ffmpeg 的 MP4 muxer 已支持 `fLaC`）。
- **影响**：P3。功能可用但体验退化（多一次有损/无损重编码），属于兼容矩阵不准确。
- **建议修复方向（仅记录）**：为 `avi` 增加 `mp3/aac/ac3/pcm_*`；`mp4` 音频补充 `flac`；用真实 muxer tag 校验替代手写白名单。

---

### FFMPEG-05（P3）编码进程被 SIGKILL 时 `taskFinished` 重复发射两次

- **复现命令**

  ```bash
  ./build-tests/tests/tst_ffmpeg_service transcode_hardCrashEmitsSingleFinishedSignal
  ```

  该用例真实启动 ffmpeg（1280×720、20 s、`libx264 -preset veryslow`），700 ms 后从 `/proc` 找到 ffmpeg 子进程并 `SIGKILL`，模拟 OOM killer / 驱动崩溃。

- **期望**：一次任务只发射一次 `taskFinished`（`success=false, status="failed"`）。
- **实际**：发射 **两次** `taskFinished(false, "failed")`。
- **证据**（测试输出原文）：

  ```text
  FAIL!  : TestFFmpegService::transcode_hardCrashEmitsSingleFinishedSignal()
  'finished.count() == 1' returned FALSE. (a hard-killed ffmpeg must emit exactly
  one taskFinished, got 2 signals: failed, failed)
  ```

- **源码位置**：`src/services/FFmpegService.cpp:1691-1713` 中 `onProcessFinished()` 和 `onProcessError()` 各自都会发射 `taskFinished`：
  - `onProcessError()` 在 `m_running == true` 时先执行 `setRunning(false); setStatus("failed"); emit taskFinished(false, m_status);`（1712 行）；
  - 随后 Qt 仍会为同一个进程发射 `finished`，`onProcessFinished()` 看到 `m_running == false` 但没有任何“已经完成”的标记，继续走到失败分支再次 `emit taskFinished(false, m_status);`（1702 行）。
  - 正常 `cancelTask()`（SIGTERM）因为 ffmpeg 安装了自己的信号处理器并以 `NormalExit` 退出，不触发 `errorOccurred`，所以取消路径只发一次（对应用例 `transcode_cancellationEmitsSingleFinishedSignal` 通过）。
- **影响**：P3。当前工作树中 `taskFinished` 还没有 QML/C++ 消费者（`grep -rn "taskFinished" qml src` 只命中声明和发射点），所以暂时是潜在问题；一旦接入任务队列/通知，硬崩溃会触发两次完成回调（重复弹窗、队列重复收尾或状态机混乱）。
- **建议修复方向（仅记录）**：增加 `m_finishedEmitted` 标志（`startTask` 重置，任一路径发射后置位并在 `onProcessFinished`/`onProcessError` 中提前返回），同时避免 `onProcessError` 与 `onProcessFinished` 都修改状态。

---

## 4. 未覆盖项 / 未自动化验证项

以下内容受机器条件或时间限制，未纳入自动测试；不是“已确认无问题”。

1. **AMF / QSV / NVENC 分支**：本机为 AMD + VA-API，`h264_amf` 因缺少 `libamfrt64.so.1` 失败，NVIDIA 不存在。`buildTranscodeArgs()` 中 `_nvenc` 的 `-rc vbr -cq`、`_amf` 的 `-rc cqp / qvbr`、`_qsv` 的 `-global_quality`、`_videotoolbox` 的 `-q:v` 分支（`FFmpegService.cpp:1021-1044`）以及 Windows DXGI 枚举、macOS `videotoolbox` 探测（`refreshVersion()`）均未执行。
2. **硬件解码**：只验证了 VA-API 编码（`-vaapi_device` + `format=nv12,hwupload`），未验证 `-hwaccel vaapi/cuda/qsv/vulkan` 的解码路径。`activeHwApi()` 在只有 `vulkan` 但没有硬编器的机器上会返回 `vulkan`，随后 `buildTranscodeArgs()` 可能给软件编码器加 `-hwaccel vulkan`；该场景无法在本机模拟。
3. **无声卡环境**：本机存在默认音频输出，`liveMixAudio_startsAndStopsWhenDeviceAvailable` 走的是成功路径；`QMediaDevices::defaultAudioOutput().isNull()` 的优雅失败分支只在无设备机器上生效（测试会自动 QSKIP）。`PULSE_SERVER` 强制失效的方式未能可靠让 Qt Multimedia 返回 null，故未纳入。
4. **`startLiveMixAudio` 在没有 ffmpeg 二进制时的行为**：可构造 `ffmpeg-path` 指向不存在文件来观察 `AudioPreviewEngine` 是否短暂 `active=true`，但该现象可能因 QAudioSink 欠载自动恢复，且属于 `AudioPreviewEngine` 内部实现，未作为失败项。
5. **取消竞态**：`startTask()` 后立即 `cancelTask()`（QProcess 仍处于 `Starting`）可能把实际已完成的输出标记为 `cancelled`，未做稳定复现。
6. **reverse 预览**：`renderPreviewClip()` 的 `reverseVideo` / `reverseAudio` 完整链路（需要缓冲整段输入）未做真实预览测试；`buildVideoFilters()`/`buildAudioFilters()` 中的 reverse 字符串已覆盖，完整滤镜链真实转码也覆盖了非 reverse 组合。
7. **长文件 / 大文件 / 磁盘满 / 权限不足**：未测试 4K、超长时长、进度条长时间运行、目标目录只读等场景。
8. **多流 / 字幕 / 章节 / HDR 元数据**：`probeMedia()` 只取首条 video/audio 流；未测试多音轨、字幕、附件封面（`attached_pic` 逻辑有代码但无 fixture）、HDR10/DoVi side data。
9. **10-bit 全矩阵**：只验证了 HEVC `yuv420p10le` MKV；VP9/AV1 10-bit、`yuv422p10le`、`yuv444p10le` 未覆盖。
10. **`formatCommand()` 的 shell 引号转义**：只验证了含空格参数会被双引号包裹；含 `"`、`$`、`'`、反斜杠的参数会生成不可安全复制的展示字符串（该函数只用于日志展示，未作为缺陷计入）。
11. **UI 与服务的联动**：`ConvertPage.qml` 的 `syncCodecsForContainer()`、`currentArgs()` 实际交互未做 GUI 自动化；本报告通过阅读 QML 消费点确认了影响范围，但未做端到端界面测试。
12. **Windows/macOS 构建与运行**：全部测试仅在 Linux x86_64 验证。

---

## 5. 测试如何运行

### 5.1 构建

```bash
cd /media/Coding/FFChan

# 首次或改了测试后；带 flock，可与其他 agent 并发安全
tools/test/build_tests.sh --target tst_ffmpeg_service
```

> 注意：`tools/test/build_tests.sh` 内部直接执行 `cmake --build <dir> --parallel N "$@"`，**必须显式传 `--target tst_ffmpeg_service`**；只写 `tst_ffmpeg_service` 会被 CMake 当作未知参数（本仓库脚本的小坑，建议后续修正脚本）。

### 5.2 直接运行（推荐，输出最清晰）

```bash
cd /media/Coding/FFChan
export FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures
export FFCHAN_FFMPEG=/usr/bin/ffmpeg
export QT_QPA_PLATFORM=offscreen

./build-tests/tests/tst_ffmpeg_service            # 全部
./build-tests/tests/tst_ffmpeg_service formatTime_formats   # 单个
```

预期结果：`Totals: 113 passed, 4 failed, 0 skipped`，进程退出码 `4`（每个失败用例对应本报告第 3 节的一条缺陷；OBS-01 已改为通过用例）。

### 5.3 通过 CTest 运行

```bash
tools/test/run_test.sh tst_ffmpeg_service
# 或者
ctest --test-dir build-tests -R tst_ffmpeg_service --output-on-failure
```

CTest 会先运行 `fixtures_setup`（幂等）再执行测试；由于 4 个缺陷用例故意失败，CTest 整体返回非零，这是预期行为。

### 5.4 测试数据

- `FFCHAN_TEST_FIXTURES` 指向 `build-tests/test-fixtures`，由 `tests/fixtures/generate_fixtures.sh` 生成；本报告使用的素材：
  `sample_h264.mp4`（4 s, 640×360, h264+aac）、`sample_h264_noaudio.mp4`、`sample_hevc.mkv`、`sample_mpeg2.mpg`、`sample_wmv.wmv`、`sample_vp9.webm`、`sample_yuv444.mkv`、`sample_10bit.mkv`、`sample_rotate.mp4`、`sample_audio.{mp3,wav,flac}`、`sample_anim.gif`、`sample_image.png`。
- 未额外生成 `tests/e2e/test_media_pipeline.sh`：核心真实媒体流程已由本 Qt Test 直接覆盖（见第 2 节），无需重复 shell 层。

---

## 6. 附：本报告对应的测试代码位置

| 测试组 | 测试文件内位置（近似） |
|---|---|
| 硬件探测 | `tests/unit/tst_ffmpeg_service.cpp`：`refreshVersion_*` / `hwAccelModes_*` / `resolveHwEncoder_*` / `activeHwApi_*` |
| 参数拼接 | `buildTranscodeArgs_*`（含 scale/filter/vaapi/metadata/extraArgs） |
| 真实转码 | `transcode_libx264_*` / `transcode_fullFilterChain_*` / `transcode_vaapi_*` / `transcode_cancellation*` / `transcode_failure*` / `transcode_hardCrash*` |
| 抽帧/GIF | `extractFrame_*` / `batchFrames_*` / `gif_*` |
| 探测 | `probeMedia_*` |
| 兼容代理 | `needsCompatProxy_*` / `prepareCompatProxy_*` |
| 预览/混音 | `renderPreviewClip_*` / `liveMixAudio_*` |
| 静态矩阵 | `canStreamCopy_*` / `compatibleCodecMatrix_*` / `formatTime_*` / `suggestOutputPath_*` / `formatCommand_*` / `mediaFileClassification_*` |

所有临时输出均由测试删除；服务自身写入 `/tmp/ffchan_compat_*` / `/tmp/ffchan_preview_*` / `/tmp/ffchan_poster_*` 的文件由测试捕获后删除，服务析构时再次兜底清理。
