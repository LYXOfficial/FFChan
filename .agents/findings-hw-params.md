# 硬件编码器参数矩阵与软硬编差异测试报告

> 任务：`task-5` — 专项验证“开启硬件加速后哪些参数不被支持 / 被静默忽略 / 命令拼接错误”，以及软编 vs 硬编差异。
>
> 测试文件：`tests/unit/tst_hw_params.cpp`（新增，Qt Test，真实执行 ffmpeg/ffprobe）
>
> 报告文件：`.agents/findings-hw-params.md`（本文件）
>
> 测试快照时间：**2026-12-02 02:29–02:37（Asia/Shanghai）**；`HEAD = b22795a`；工作树当时有 26 条用户并发未提交改动，**本任务未 revert 任何用户改动**。
>
> 源码快照：`src/services/FFmpegService.cpp` sha256 `8df1ca70f4df3adeb39fd5f8991221ab74391aa5bbc1fbb8ca2934737b40d998`（02:36 复核未变）；`.h` sha256 `dd9e81b6…`。
>
> 报告日期：2026-12-02。

---

## 1. 结论摘要

- 最终仍以 **真实 ffmpeg 执行**：`ctest -R tst_hw_params` **Passed**（约 29 s）；直接运行 **76 项通过、0 失败、0 跳过、2 个 XFAIL**（XFAIL 即已登记缺陷 HW-01）。
- 覆盖 **62 行参数矩阵**（每行都：`buildTranscodeArgs()` 生成命令 → 真实 ffmpeg 执行 → ffprobe 校验 codec/pix_fmt/尺寸/时长/帧率/音频布局 → `ffmpeg -v error -i out -f null -` 完整解码），另有裁剪语义 5 行、反向+裁剪 1 项、软硬编对照 1 项、码控有效性 1 项、元数据/faststart/extraArgs 1 项、静态审查 1 项。
- 缺陷计数：**P0 = 0，P1 = 1，P2 = 4，P3 = 4**；另有 4 条观察项（非缺陷）。
- 最严重问题 **HW-01（P1）**：同时开启“反向视频/反向音频”和“时间裁剪”时，导出的是**文件尾部的反向**，而不是**裁剪区间的反向**，且完全不报错（静默输出错误内容）。视频首帧 luma 实测 255（期望 0），音频过零率实测 0.220（880 Hz，期望 0.11/440 Hz）。
- 硬编专属结论速览（VA-API，本机 RX 6600）：
  - `-qp`（CRF 模式）与 `-b:v`（码率模式）**都真实生效**（qp14→1,228,398 B，qp35→268,128 B；500k→341,224 B，4000k→1,383,879 B）。
  - `-preset` **对 `*_vaapi` 根本不发送**（`*_qsv` 同样），属于**静默忽略**；UI 的速度档位在硬编下无效。
  - `-pix_fmt` **被丢弃**：请求 `yuv420p10le` / `yuv444p` 无效；10-bit / yuv444 输入在硬编路径被静默压成 8-bit 4:2:0（`format=nv12,hwupload`）。**注意**：`-hwaccel vaapi` 解码 + 软编（AV1/ProRes）路径反而保留 10-bit/4:4:4，降级发生在**编码侧**，不是解码侧。
  - VA-API 有**最小尺寸 128×128** 约束：101×101、裁剪到 200×100 直接失败（软编 200×100 正常）；而 ≥128 的奇数尺寸（641×361）可正常输出。
  - 1080p / 4K / 0.1 s 超短输入、旋转/翻转/EQ 极值/gblur/unsharp、fps 23.976/60/120、reverse、8000 Hz/1ch/6ch、faststart/stripMetadata/extraArgs、copy+hwaccel 均真实通过。
- 非硬编专属但由矩阵暴露：**AAC + 192000 Hz 必失败**（界面提供 176400/192000 选项，P2）；loudnorm 会把输出采样率变为 96 kHz（P3）。

---

## 2. 测试环境与隔离

| 项目 | 值 |
|---|---|
| 工作目录 | `/media/Coding/FFChan` |
| 构建目录 | `build-tests`（Debug + ccache；`tools/test/build_tests.sh --target tst_hw_params`） |
| 运行入口 | `tools/test/run_test.sh tst_hw_params` 或 `ctest --test-dir build-tests -R tst_hw_params --output-on-failure` |
| Qt / 编译器 | Qt 6.12.1；GCC 16.2.1 |
| ffmpeg / ffprobe | n9.1（`/usr/bin/ffmpeg`，GPL，启用 vaapi/amf/nvenc/qsv/vulkan/libx264/libx265/libsvtav1/libvpx） |
| GPU | AMD RX 6600；`/dev/dri/renderD128` 存在；`ffmpeg -hwaccels` 含 `vaapi` |
| 可用硬编 | `h264_vaapi`、`hevc_vaapi` 真实可用（`progress`/`taskFinished` 之前任务已确认）；`av1_vaapi`/`vp9_vaapi` 无编码 entrypoint |
| 不可用硬编 | AMF（缺 `libamfrt64.so.1`）、NVENC（无 NVIDIA）、QSV（无 Intel）；本报告这些分支仅**静态审查**并标注“未实测” |
| 测试隔离 | `QSettings` 重定向到临时目录 + `initializeSettings()`；所有输出写入 `QTemporaryDir`；不触碰用户真实 `~/.config`，不启动任何 GUI / 文件对话框 |

测试环境变量（ctest 已设置）：`QT_QPA_PLATFORM=offscreen`、`FFCHAN_TEST_FIXTURES=<build-tests>/test-fixtures`、`FFCHAN_FFMPEG=<ffmpeg>`。

---

## 3. 测试方法与判定

每个矩阵用例统一走：

1. 组装 `opts`（输入、容器、`videoCodec`、`useHwAccel`、参数…）；
2. 调用真实 `FFmpegService::buildTranscodeArgs(opts)`（不是手工拼命令）；
3. 执行 `ffmpeg <args>`（超时 180 s）；
4. `ffprobe -show_format -show_streams` 读取 codec / pix_fmt / 宽高 / 帧率 / 时长 / 采样率 / 声道 / 标签；
5. `ffmpeg -v error -i out -f null -` 完整解码，必须 exit 0；
6. 将「实际命令 + 期望 + 实际 + stderr 关键行」写为 `HWCMD|…` / `HWMATRIX|…` 结构化日志；
7. 失败/观察项按 P0–P3 登记到本报告。

失败用例分为三类并显式区分：

- **参数被静默忽略**：命令里没有该参数（不报错、输出正常但参数无效）→ 如 preset/pixFmt。
- **参数导致失败**：ffmpeg 非 0 退出（记录完整 stderr 关键行）→ 如 101×101、AAC 192 kHz。
- **命令拼接/语义错误**：命令能跑，但输出内容与用户意图不符 → 如 reverse + trim。

软硬编对照的做法：同一输入、同一“质量数值”，分别用 `libx264/libx265`（软编）与 `h264_vaapi/hevc_vaapi`（硬编）真实编码，比较 codec / pix_fmt / 时长 / 体积 / PSNR-Y（`ffmpeg -lavfi [0:v][1:v]psnr`，参考为原素材）。

---

## 4. 缺陷与问题清单

### 4.1 汇总表

> “命令”列为由 `buildTranscodeArgs()` 生成的命令（省略重复的 `-y`；`<out>` 为输出路径；`sample_h264.mp4` 为 640×360/30fps/4s AAC 素材）。

| ID | 级别 | 用例 | 关键命令 | stderr 关键行 | 期望 | 实际 | 源码行 | 影响普通路径 |
|---|---|---|---|---|---|---|---|---|
| **HW-01** | **P1** | reverse/areverse + 时间裁剪 | `-vaapi_device /dev/dri/renderD128 -ss 0.500 -i tones.mp4 -t 1.000 -c:v h264_vaapi -qp 23 -vf reverse,format=nv12,hwupload -an <out>` | 无（exit 0） | 裁剪区间 [0.5,1.5) 的反向：视频首帧黑（luma≈0）、音频 440 Hz（zcr≈0.11） | 文件尾部 [3,4) 的反向：首帧白（luma=255）、音频 880 Hz（zcr=0.220） | 998-1004（`-ss`/`-t`）、848-850（reverse）、954-956（areverse） | **是**（同时开启反向+裁剪即触发） |
| **HW-02** | P2 | VA-API/QSV preset | `… -c:v h264_vaapi -qp 23 -vf format=nv12,hwupload …`（preset=slow） | 无（`-preset` 根本没发送） | 输出 `-preset slow` 或映射为 `-quality`/`-preset` | 命令中无任何 preset/quality 参数；6 个档位全部被忽略 | 1047-1073（`_vaapi`/`_qsv` 无分支；对照 libx264 1049-1050、NVENC 1051-1055、AMF 1056-1061） | **是**（硬编下速度/质量档位无效） |
| **HW-03** | P2 | pixFmt / 10-bit / 444 硬编降级 | `… -c:v hevc_vaapi -qp 23 -vf format=nv12,hwupload -an <out>`（输入 `sample_10bit.mkv`） | 无（exit 0） | 请求 `yuv420p10le` 应输出 10-bit；10-bit/444 输入应保留规格 | 请求被丢弃；所有输出 `yuv420p`：10-bit→8-bit（74,380 B）、444→420（105,402 B）；软编对照分别为 40,737 B/`yuv420p10le`、62,068 B/`yuv444p` | 1085-1088（丢弃 `-pix_fmt`）、852-854（`format=nv12,hwupload`）、983-987 | **是**（选 10-bit/444 或输入 10-bit/444 + 硬编即静默降级） |
| **HW-04** | P2 | VA-API 最小尺寸/小裁剪 | `… -vf 'scale=101:101:flags=lanczos,format=nv12,hwupload' …`；`… -vf 'crop=200:100:10:10,format=nv12,hwupload' …` | `Hardware does not support encoding at size 112x112 (constraints: width 128-4096 height 128-4096).` / `… size 208x112 …`（exit 234） | 小尺寸/裁剪应成功或给出可读的 UI 提示 | 101×101、200×100 直接失败；641×361、200×140 正常；libx264 200×100 正常（实测 exit 0，200×100/yuv420p 可解码） | 771-775（crop）、802-806（scale）、852-854；预览路径 787 强制偶数，转码路径无此处理 | **是**（自定义尺寸/裁剪 <128px 时硬编失败） |
| **HW-05** | P2 | AAC + 192000 Hz | `… -c:a aac -b:a 192k -ar 192000 …` | `[aac] Specified sample rate 192000 is not supported by the aac encoder`（exit 234） | 界面提供 176400/192000 时不应直接失败，或应禁用/退回可用采样率 | 任务直接失败；同参数 FLAC 输出 192000 Hz 成功（605,862 B） | 1104-1106；UI `qml/pages/ConvertPage.qml:158-159`（176400/192000 选项） | **是**（非硬编专属） |
| **HW-06** | P3 | loudnorm 采样率变化 | `… -c:a aac -b:a 192k -af loudnorm=I=-14.0:TP=-1.5:LRA=11 …` | 无 | 48 kHz 输入保持 48 kHz | 输出 96 kHz（AAC 上限；loudnorm 内部 192 kHz，ffmpeg 协商到 96 kHz） | 948-951、1104-1106 | 否（音质不降，文件变大；非硬编专属） |
| **HW-07** | P3 | 裁剪边界语义 | `-ss 3.000 -i sample_h264.mp4`（start>end，无 `-t`）等 | 无 | start>end 应视为无效；负 start 应按 0 计算 | start>end：3s→EOF，输出 1.0 s（end 被忽略）；start=1/end=0：3.0 s；start==end：2.0 s；负 start：不发 `-ss` 但 `-t=end-start=3`，输出 3.0 s（比语义多 1 s） | 998-1004 | 低（仅非法/边界输入；QML `effectiveDuration()` 与 start>end 行为一致） |
| **HW-08** | P3 | CRF/QP 数值语义 | 见 §6.1 | 无 | UI 上“CRF 23”在软/硬编应大体等价 | 硬编 `-qp` 是 CQP（无 psy/AQ）：同数值下硬编体积大 30–48%、PSNR 更高 1.6–3.9 dB；码率模式则与目标接近 | 1034-1035（`-qp`）、1019-1025（软编 `-crf`） | **是**（预期管理/UI 文案，非功能错误） |
| **HW-09** | P3 | AMF/QSV/NVENC/VideoToolbox 静态审查 | 见 §7 | — | 无 | 见 §7：AMF 仅 `qp_i/qp_p`（无 `qp_b`）、AMF 码率模式只发 `-b:v` 无 `-rc`、QSV preset 缺失、VideoToolbox `-q:v` 映射待验证 | 1021-1044、1051-1072、1036-1038 | 潜在（Windows/Intel/macOS；**未实测**） |

### 4.2 HW-01（P1）反向 + 裁剪输出错误片段（静默）

- 测试函数：`TestHwParams::reverseWithTrimProducesWrongSegment`（内置 2 个 `QEXPECT_FAIL`，当前记 XFAIL；若修复，会以 XPASS 提醒更新测试）。
- 测试素材：`tones.mp4`（0–2 s 纯黑，2–4 s 纯白）、`tones.wav`（0–2 s 440 Hz，2–4 s 880 Hz）。
- 生成命令（`buildTranscodeArgs()` 输出，视频；音频把 `-vf` 换成 `-af areverse`、用 `-vn` 与 `.m4a`）：

  ```bash
  ffmpeg -y -vaapi_device /dev/dri/renderD128 \
    -ss 0.500 -i tones.mp4 -t 1.000 \
    -c:v h264_vaapi -qp 23 -vf reverse,format=nv12,hwupload \
    -an -movflags +faststart out.mp4
  ```

- 实测结果（首帧灰度均值 / 音频过零率）：

  | 用例 | 时长 | 首帧 luma | 音频 zcr | 结论 |
  |---|---|---|---|---|
  | 对照：普通裁剪 0.5–1.5 s（无反向） | 1.000 s | **0.0**（黑） | — | 裁剪正确 |
  | 对照：整段反向（无裁剪） | 2.000 s | **255.0**（白） | — | 反向正确 |
  | **反向 + 裁剪 0.5–1.5 s（视频）** | 1.000 s | **255.0**（应≈0） | — | **取到 3–4 s 的内容** |
  | **反向 + 裁剪 0.5–1.5 s（音频）** | 1.000 s | — | **0.220**（应≈0.11） | **取到 880 Hz 尾段** |

- 完整解码均 exit 0，**无任何 stderr**，属静默数据错误。
- 根因：`-ss` 放在 `-i` 之前（输入 seek，正确），但 `-t` 是**输出选项**（`FFmpegService.cpp:1002-1004`）；`reverse`/`areverse` 需要缓冲 **输入侧从 `-ss` 到 EOF 的全部帧**后才开始输出，`-t` 只截取“反向流”的头部 → 得到 `[3,4]` 的反向而不是 `[0.5,1.5]` 的反向。涉及 `848-850`（`reverse` 滤镜追加）、`954-956`（`areverse`）、`1075`（滤镜串拼接）。
- 修复建议：当 `reverseVideo`/`reverseAudio` 为真时，把 `-t <end-start>` 放在 `-i` **之前**（作为输入选项），或在 `reverse`/`areverse` **之前**插入 `trim=start=…:end=…` 滤镜；二者都能保证“先裁剪后反向”。同时补一个“反向+裁剪”回归用例（本测试已就位）。
- 影响面：普通用户主路径——只要同时开启「反向视频/反向音频」与时间范围即复现；输出文件合法、无报错，用户很难察觉。

### 4.3 HW-02（P2）VA-API / QSV 下 preset 被静默忽略

- 现象：`preset` 为 `ultrafast/veryfast/fast/medium/slow/veryslow` 任一档时，`h264_vaapi`/`hevc_vaapi` 命令中**完全没有** `-preset`（`h264_qsv`/`hevc_qsv` 同样）。
- 证据（参数级断言，6 档全部通过“不存在 `-preset`”断言）：

  ```bash
  ffmpeg -y -vaapi_device /dev/dri/renderD128 -i in.mp4 \
    -c:v h264_vaapi -qp 23 -vf format=nv12,hwupload \
    -c:a aac -b:a 192k -movflags +faststart out.mp4
  ```

- 对照：同参数 `libx264` 会输出 `-preset veryslow`；NVENC 有 p1–p7 映射、AMF 有 `-quality` 映射、libsvtav1/libvpx 也有映射；唯独 `_vaapi` 与 `_qsv` 没有任何分支（`FFmpegService.cpp:1047-1073`）。
- 结论：**参数被静默忽略**（不是失败，也不会产生错误输出），但用户在硬编下调整“速度/质量档位”不会有任何效果；VA-API 实际有 `-quality`（h264_vaapi，int，越大越快）可用而未映射。
- 建议：至少为 `_vaapi` 映射到 `-quality`（如 speed/balanced/quality），QSV 映射到 `-preset`（int 0–7）；若产品决定不支持，UI 应在硬编时隐藏/置灰速度档位并提示。
- 影响：普通用户主路径（质量/速度预期不符）。

### 4.4 HW-03（P2）pixFmt 被丢弃，10-bit / 444 在硬编路径静默降为 8-bit 4:2:0

- 参数级证据：`pixFmt = auto / yuv420p / yuv420p10le / yuv444p` 四种请求，`h264_vaapi` 命令中**均无 `-pix_fmt`**，`-vf` 恒为 `format=nv12,hwupload`（`FFmpegService.cpp:1085-1088`、`852-854`）。
- 结果级证据（真实编码 + ffprobe）：

  | 用例 | 输入规格 | 硬编输出 | 软编对照 |
  |---|---|---|---|
  | `input_10bit_hevc_vaapi` | `yuv420p10le` 160×120 | `hevc/yuv420p` 74,380 B | `libx265`：`hevc/yuv420p10le` 40,737 B |
  | `input_10bit_h264_vaapi` | `yuv420p10le` 160×120 | `h264/yuv420p` 59,703 B | — |
  | `input_yuv444_h264_vaapi` | `yuv444p` 320×240 | `h264/yuv420p` 105,402 B | `libx264`：`h264/yuv444p` 62,068 B |
  | `hevc_pix_yuv420p10le` / `hevc_pix_yuv444p` | 请求 10-bit/444 | 均 `yuv420p`，体积与 auto 完全相同（753,420 B） | — |

- 重要澄清：`-hwaccel vaapi` **解码** + 软编路径**没有**降级——10-bit 源 + libsvtav1 输出 `av1/yuv420p10le`（63,243 B），444 源 + ProRes 输出 `prores/yuv444p12le`（2,782,717 B）。降级发生在**编码侧** `format=nv12,hwupload`，不是硬件解码。
- 结论：**参数被静默忽略 + 输出规格静默下降**。HEVC 硬件本身可做 Main10（`hevc_vaapi` 支持 `-profile main10`/p010），但因固定 nv12 不可达；444 在当前 VA-API entrypoint 上大概率不支持，但应在 UI 侧禁用并提示。
- 建议：硬编开启时在 UI 把画质档/像素格式置灰或显示“硬件编码固定 8-bit 4:2:0”；如目标设备支持 10-bit，可在 `format=p010le,hwupload` + `-profile main10` 分支实现。
- 影响：普通用户主路径（规格/画质静默下降，无报错）。

### 4.5 HW-04（P2）VA-API 最小尺寸 128：101×101 与小裁剪直接失败

- 实测（均 exit 234）：

  ```bash
  # 101x101
  ffmpeg -y -vaapi_device /dev/dri/renderD128 -i sample_h264.mp4 \
    -c:v h264_vaapi -qp 23 -vf 'scale=101:101:flags=lanczos,format=nv12,hwupload' \
    -c:a aac -b:a 192k -movflags +faststart out.mp4
  # stderr: [h264_vaapi] Hardware does not support encoding at size 112x112
  #         (constraints: width 128-4096 height 128-4096).

  # crop 200x100
  ffmpeg -y -vaapi_device /dev/dri/renderD128 -i sample_h264.mp4 \
    -c:v h264_vaapi -qp 23 -vf 'crop=200:100:10:10,format=nv12,hwupload' \
    -c:a aac -b:a 192k -movflags +faststart out.mp4
  # stderr: [h264_vaapi] Hardware does not support encoding at size 208x112 …
  ```

- 对照（真实执行）：`libx264` 对 `crop=200:100:10:10` **成功**（`h264/yuv420p/200×100`，完整解码 exit 0）；`libx264` 对 101×101 失败但报的是另一个原因（`width not divisible by 2 (101x101)`）。
- 通过项：`scale=641:361`（奇数且 ≥128）→ 输出 641×361，VA-API 内部对齐+裁剪；`scale=160:120`、`200×140` 正常。
- 结论：硬编将“尺寸 <128 或裁剪后 <128”变成**必然失败**，而软编可以处理其中一部分（200×100）；当前 `buildVideoFilters()` 在非预览路径既不校验最小尺寸、也不强制偶数（预览路径 `787` 行会 `trunc(iw/2)*2`）。错误会直接抛给任务队列，用户只看到 ffmpeg 原始 stderr。
- 建议：在 `buildTranscodeArgs()`/UI 层对“硬编 + 目标尺寸 <128”给出前置提示；或至少把 stderr 翻译成可读文案。
- 影响：普通用户主路径（自定义尺寸/裁剪到小尺寸时硬编失败）。

### 4.6 HW-05（P2）AAC + 192000 Hz 必然失败（界面提供了该选项）

- 命令与实测：

  ```bash
  ffmpeg -y -vaapi_device /dev/dri/renderD128 -i clip_2s.mp4 \
    -c:v h264_vaapi -qp 23 -vf 'format=nv12,hwupload' \
    -c:a aac -b:a 192k -ar 192000 -movflags +faststart out.mp4
  # stderr: [aac] Specified sample rate 192000 is not supported by the aac encoder
  #           Supported sample rates: 96000 88200 64000 …
  # exit 234
  ```

- 对照：同素材 `-c:a flac -ar 192000` → 成功，`flac/192000 Hz`（605,862 B），完整解码通过。
- 界面来源：`qml/pages/ConvertPage.qml:158-159` 提供 `176400 Hz`、`192000 Hz · 母带`；AAC 编码器上限 96000，因此 176400 预计同样失败（未逐一实测，同一编码器支持列表）。
- 建议：当音频编码器为 AAC 且采样率 >96000 时前置提示/自动回退到 96 kHz；非硬编专属，任何编码组合都可能触发。
- 影响：普通用户主路径（选择母带采样率 + AAC 即失败）。

### 4.7 P3 项

**HW-06 loudnorm 改变输出采样率（P3，非硬编专属）**

```bash
ffmpeg -y -vaapi_device /dev/dri/renderD128 -i clip_2s.mp4 \
  -c:v h264_vaapi -qp 23 -vf 'format=nv12,hwupload' \
  -c:a aac -b:a 192k -af loudnorm=I=-14.0:TP=-1.5:LRA=11 \
  -movflags +faststart out.mp4
```

输入 48 kHz，输出 `aac/96000 Hz`（时长 2.000 s，解码通过）。原因：loudnorm 内部工作在 192 kHz，AAC 编码器支持上限 96 kHz，ffmpeg 在滤镜/编码器之间协商为 96 kHz。音质不下降、文件更大；建议 UI 明示或对 AAC 强制 `-ar 48000`。源码：`948-951`、`1104-1106`。

**HW-07 裁剪边界语义（P3）**

| 用例 | 生成参数 | 实际时长 | 说明 |
|---|---|---|---|
| 正常 1→2 s | `-ss 1 -t 1` | 1.000 s | 正确 |
| start>end（3→1） | `-ss 3`（无 `-t`） | 1.000 s | end 被忽略，输出 3 s→EOF；QML `effectiveDuration()` 恰好也按 1 s 计算，因此进度条“自洽”，但用户设定的 end 无效果 |
| 负 start（-1→2） | 无 `-ss`，`-t 3`（=2-(-1)） | 3.000 s | 负 start 不产生 `-ss`，却仍参与 `-t` 计算 → 比“从 0 开始”多 1 s |
| end=0（1→0） | `-ss 1`（无 `-t`） | 3.000 s | 语义为“到文件尾”，可接受 |
| start==end（2→2） | `-ss 2`（无 `-t`） | 2.000 s | 语义为“2 s→EOF” |

源码 `998-1004`。建议：对 `endTime > 0 && endTime <= startTime` 或负值做显式校验（UI 限制 + 后端 clamp），避免“看似生效实为忽略”。

**HW-08 CRF/QP 数值语义不同（P3，预期管理）**

- 软编 `-crf`：x264/x265 的感知量化 + psy/AQ；硬编 `-qp`：VA-API CQP，无同等 psy 调节。
- 同数值“23”下，硬编体积明显更大、PSNR 更高（见 §6.1）。UI 目前两种模式都显示“CRF 23”，建议对硬编显示为“QP 23”或在提示中说明不是同一标尺。
- 源码：`1034-1035`（VA-API `-qp`）、`1019-1025`（软编 `-crf`）。

**HW-09 AMF/QSV/NVENC/VideoToolbox 静态审查（P3，未实测）**

见 §7；其中 AMF `-qp_b` 缺失与 AMF 码率模式仅发 `-b:v` 两项属于**潜在**问题，因本机无 AMF 运行时无法证实实际影响。

---

## 5. 通过项矩阵（真实执行结果）

> 每行均执行了真实 ffmpeg，且 `ffmpeg -v error -i out -f null -` 完整解码 exit 0。除特别说明外，输入为 `sample_h264.mp4`（640×360/30 fps/4 s/AAC 48 kHz 单声道）。

### 5.1 速率控制（4 行）

| 用例 | 生成参数 | ffprobe 实际 | 体积 | 结论 |
|---|---|---|---|---|
| h264_vaapi_crf23 | `-c:v h264_vaapi -qp 23 -vf format=nv12,hwupload` | h264 / yuv420p / 640×360 / 4.000 s | 631,707 B | 通过 |
| h264_vaapi_bitrate2000 | `… -b:v 2000k` | h264 / yuv420p / 640×360 / 4.000 s | 1,027,955 B | 通过（码率生效） |
| hevc_vaapi_crf23 | `-c:v hevc_vaapi -qp 23 …` | hevc / yuv420p / 640×360 / 4.000 s | 753,420 B | 通过 |
| hevc_vaapi_bitrate2000 | `… -c:v hevc_vaapi -b:v 2000k …` | hevc / yuv420p / 640×360 / 4.000 s | 1,109,266 B | 通过（码率生效） |

### 5.2 pix_fmt（6 行，全部“请求被丢弃”）

| 请求 pixFmt | 实际输出 | 体积 | 结论 |
|---|---|---|---|
| auto / yuv420p / yuv420p10le / yuv444p（h264_vaapi） | 均 `h264/yuv420p` | 均 631,707 B | 完全一致 → `-pix_fmt` 未发送 |
| yuv420p10le / yuv444p（hevc_vaapi） | 均 `hevc/yuv420p` | 均 753,420 B | 完全一致 → `-pix_fmt` 未发送 |

### 5.3 缩放 / 裁剪 / 尺寸（10 行）

| 用例 | 关键参数 | 实际 | 结论 |
|---|---|---|---|
| scale_stretch_1280x720 | `scale=1280:720` | 1280×720 / 1,339,423 B | 通过 |
| scale_pad_1000x1000 | `scale=…decrease,pad=1000:1000:…:color=0x000000` | 1000×1000 / 1,158,840 B | 通过 |
| scale_crop_400x400 | `scale=…increase,crop=400:400` | 400×400 / 570,556 B | 通过 |
| crop_manual_200x140 | `crop=200:140:10:10` | 200×140 / 145,674 B | 通过 |
| crop_manual_200x100 | `crop=200:100:10:10` | exit 234 | **失败（HW-04）** |
| scale_odd_101x101 | `scale=101:101` | exit 234 | **失败（HW-04）** |
| scale_odd_641x361 | `scale=641:361` | 641×361 / 686,158 B | 通过（内部对齐） |
| size_zero_zero | 0×0（不发 scale） | 640×360 / 631,707 B | 通过（保持原尺寸） |
| size_zero_720 | `scale=-2:720` | 1280×720 / 1,339,423 B | 通过 |
| scale_algo_box_average | `box_average` → `area` | 320×240 / 284,179 B | 通过 |

### 5.4 旋转 / 翻转（5 行）

| 用例 | 滤镜 | 实际尺寸 | 结论 |
|---|---|---|---|
| rotate90 | `transpose=1` | 360×640 | 通过 |
| rotate_minus90 | `transpose=2` | 360×640 | 通过 |
| rotate180 | `hflip,vflip` | 640×360 | 通过 |
| flip_h | `hflip` | 640×360 | 通过 |
| flip_v | `vflip` | 640×360 | 通过 |

### 5.5 颜色 / 模糊 / 锐化 / 预设（8 行，全部通过）

| 用例 | 滤镜 | 体积（参考） |
|---|---|---|
| eq_plus100 | `eq=brightness=1.00:contrast=2.00:saturation=2.00` | 804,195 B |
| eq_minus100 | `eq=brightness=-1.00:contrast=0.10:saturation=0.00` | 102,916 B |
| gblur_1 | `gblur=sigma=1` | 349,775 B |
| gblur_20 | `gblur=sigma=20` | 158,477 B |
| unsharp_100 | `unsharp=5:5:2.00:5:5:0.0` | 921,290 B |
| filter_grayscale | `hue=s=0` | 405,201 B |
| filter_sepia | `colorchannelmixer=.393:…` | 446,567 B |
| filter_invert | `negate` | 631,451 B |

### 5.6 帧率（3 行）

| 用例 | 实测 fps | 时长 | 结论 |
|---|---|---|---|
| fps_23_976 | 23.976（2997/125） | 2.085 s | 通过 |
| fps_60 | 60 | 2.000 s | 通过 |
| fps_120 | 120 | 2.000 s | 通过（60 帧源补帧） |

### 5.7 reverse（无裁剪，3 行）

| 用例 | 参数 | 时长 | 结论 |
|---|---|---|---|
| reverse_video | `-vf reverse,format=nv12,hwupload` | 2.000 s | 通过 |
| reverse_audio | `-af areverse` | 2.000 s | 通过 |
| reverse_both | 两者同时 | 2.000 s | 通过 |

### 5.8 音频（7 行）

| 用例 | 参数 | 实际 | 结论 |
|---|---|---|---|
| audio_eq_extremes | 5 段 EQ ±12 dB | aac/48 kHz/1ch/2.000 s | 通过 |
| audio_8000 | `-ar 8000` | aac/8000 Hz | 通过 |
| audio_192000_aac | `-ar 192000` | exit 234 | **失败（HW-05）** |
| audio_192000_flac | mkv + flac + `-ar 192000` | flac/192000 Hz/605,862 B | 通过（对照） |
| audio_ch1 | `-ac 1` | 1 ch | 通过 |
| audio_ch6 | `-ac 6` | 6 ch | 通过 |
| audio_loudnorm | `loudnorm=I=-14:TP=-1.5:LRA=11` | aac/**96000 Hz**/2.000 s | 通过（观察 HW-06） |

### 5.9 输入格式 / 尺寸 / 时长（6 行）

| 用例 | 输入 | 实际输出 | 结论 |
|---|---|---|---|
| input_10bit_h264_vaapi | `yuv420p10le` 160×120 | h264/yuv420p 160×120/2.000 s | 通过（降级，HW-03） |
| input_10bit_hevc_vaapi | 同上 | hevc/yuv420p 160×120/2.000 s | 通过（降级，HW-03） |
| input_yuv444_h264_vaapi | `yuv444p` 320×240 | h264/yuv420p 320×240/2.000 s | 通过（降级，HW-03） |
| input_1080p | 1920×1080/0.4 s | 1920×1080/0.400 s | 通过 |
| input_4k | 3840×2160/0.25 s | 3840×2160/0.250 s | 通过 |
| input_0_1s | 320×240/0.1 s | 320×240/0.100 s | 通过 |

### 5.10 `-hwaccel vaapi` 解码 + 软编（9 行）

| 用例 | 生成参数（关键） | 实际输出 | 结论 |
|---|---|---|---|
| hwdec_vaapi_av1 | `-hwaccel vaapi … -c:v libsvtav1 -crf 23` | av1/yuv420p/4.000 s | 通过 |
| hwdec_vaapi_vp9 | `-hwaccel vaapi … -c:v libvpx-vp9` | vp9/yuv420p/4.021 s | 通过 |
| hwdec_vaapi_mpeg4 | `-hwaccel vaapi … -c:v mpeg4` | mpeg4/yuv420p/4.000 s | 通过 |
| hwdec_vaapi_prores | `-hwaccel vaapi … -c:v prores_ks` | prores/yuv422p10le/4.000 s | 通过 |
| hwdec_vaapi_wmv_source | WMV 源 + `-hwaccel vaapi` + libsvtav1 | av1/yuv420p/2.049 s/44.1 kHz | 通过（不可硬解时回退软解） |
| hwdec_vaapi_10bit_av1 | 10-bit 源 + `-hwaccel vaapi` + libsvtav1 | av1/**yuv420p10le**/2.000 s | 通过（解码保留 10-bit） |
| hwdec_vaapi_444_prores | 444 源 + `-hwaccel vaapi` + ProRes | prores/**yuv444p12le**/2.000 s | 通过（高比特/444 保留） |
| swdec_10bit_x265 | 软件解码 + libx265（对照组） | hevc/**yuv420p10le**/2.000 s | 通过 |
| swdec_444_x264 | 软件解码 + libx264（对照组） | h264/**yuv444p**/2.000 s | 通过 |

结论：`-hwaccel vaapi` 解码路径本身稳定；10-bit/444 的丢失只发生在选择 `*_vaapi` 编码器时（固定 `format=nv12`）。

### 5.11 copy / 元数据 / faststart / extraArgs

| 用例 | 参数 | 实际 | 结论 |
|---|---|---|---|
| copy_with_hwaccel | `-c:v copy` + `useHwAccel=true` + `width=320,height=180` | h264/640×360/4.000 s；命令无 `-vaapi_device`/`-hwaccel`/`-vf`/`-pix_fmt`/`-b:v` | 通过；宽高被忽略（copy 语义） |
| faststart 开 | `-movflags +faststart` | `moov@36 < mdat@5516` | 通过 |
| faststart 关 | 不传 `-movflags` | `moov@626239 > mdat@44` | 通过（对照） |
| stripMetadata | `-map_metadata -1` | 输入 title=Secret → 输出无 title | 通过 |
| extraArgs | `-metadata "title=Hello World" -max_muxing_queue_size 128` | 输出 `title=Hello World`（空格保留），extraArgs 位于输出路径之前 | 通过（`QProcess::splitCommand` 语义正确） |

---

## 6. 软编 vs 硬编对照

### 6.1 同数值“23”的规格/体积/PSNR（输入 640×360/30fps/4s）

| 编码器 | 命令（关键） | 体积 | PSNR-Y（对比原素材） | pix_fmt | 时长 |
|---|---|---|---|---|---|
| libx264 | `-c:v libx264 -crf 23` | 485,500 B | 43.71 dB | yuv420p | 4.000 s |
| h264_vaapi | `-vaapi_device … -c:v h264_vaapi -qp 23 -vf format=nv12,hwupload` | 631,707 B（+30%） | 45.30 dB（+1.6） | yuv420p | 4.000 s |
| libx265 | `-c:v libx265 -crf 23` | 528,856 B | 45.35 dB | yuv420p | 4.000 s |
| hevc_vaapi | `-vaapi_device … -c:v hevc_vaapi -qp 23 -vf format=nv12,hwupload` | 753,420 B（+42%） | 49.29 dB（+3.9） | yuv420p | 4.000 s |

解释：VA-API 的 `-qp` 是纯 CQP（没有 x264/x265 的 psy/RDOQ 感知优化），同样数值下“更费码率、PSNR 更高”，二者不是同一质量标尺；见 HW-08。四者时长、pix_fmt、完整解码均一致，**硬编没有改变规范（8-bit 场景）**。

### 6.2 码率控制是否真的生效（防止“参数写了但被忽略”）

| 用例 | 参数 | 体积 | 结论 |
|---|---|---|---|
| crf14 | `-qp 14` | 1,228,398 B | ✅ `-qp` 生效 |
| crf35 | `-qp 35` | 268,128 B | （14 为 35 的 4.6×） |
| br500 | `-b:v 500k` | 341,224 B | ✅ `-b:v` 生效 |
| br4000 | `-b:v 4000k` | 1,383,879 B | （4000k 为 500k 的 4.1×） |

高码率行输出 ≈2.05 Mbps（4 s 视频 1,027,955 B，含 192k 音频），与 2000k 目标吻合；说明码率模式没有被忽略。

---

## 7. AMF / QSV / NVENC / VideoToolbox 静态审查（未实测）

> 本机 AMD RX 6600 + VA-API，AMF 缺 `libamfrt64.so.1`、无 NVIDIA/Intel、非 macOS。以下仅验证 `buildTranscodeArgs()` 生成的参数串，**编码未执行**；选项名/取值合法性同时用 `ffmpeg -h encoder=...`（ffmpeg n9.1）核对。

| 分支 | 生成参数（crf 模式） | 静态结论 | 风险/备注 |
|---|---|---|---|
| `h264_amf` / `hevc_amf` | `-rc cqp -qp_i <crf> -qp_p <crf>` + `-quality {speed\|balanced\|quality}`（preset 映射） | 选项名在 n9.1 均存在且取值合法（quality 枚举 0–3 / 0–15）；**未设置 `-qp_b`** | `-qp_b` 缺失：B 帧 QP 由编码器默认决定；若默认 B 帧开启，P/B 质量可能不一致。P3（未实测） |
| `av1_amf` | `-rc qvbr -qvbr_quality_level <crf>` + `-quality …` | 选项存在；quality 枚举 0–100（high_quality/quality/balanced/speed），映射字符串合法 | AV1 AMF 的 CQP 不用（正确），其余同 H.264 |
| AMF 码率模式 | 仅 `-b:v <kbps>`，**不发 `-rc`** | AMF 默认 rate control 未知；若默认是 CQP，`-b:v` 会被静默忽略 | **潜在 P3**：建议显式 `-rc cbr` 或 `vbr_peak`；未实测 |
| AMF 硬件解码 | Windows 上 `-hwaccel d3d11va`（`991` 行） | 参数存在；未实测 | 与 AMF 编码组合的拷贝开销未验证 |
| `h264_qsv` / `hevc_qsv` | `-global_quality <crf>`（crf 模式）；`-b:v`（码率模式） | 选项合法；**preset 完全没有映射**（无 `-preset` 分支） | QSV preset 静默忽略（并入 HW-02）；未实测 |
| `h264_nvenc` / `hevc_nvenc` | `-rc vbr -cq <crf> -b:v 0`；preset → `p1/p2/p3/p4/p6/p7` | 映射值均存在于 n9.1 的 preset 枚举（p1–p7 + slow/medium/fast） | 未实测；比特率模式仅 `-b:v`（NVENC 默认 VBR，合理） |
| `h264_videotoolbox` | crf → `-q:v = clamp(100-2*crf,1,100)`（UI 14–35 → 30–72）；码率 → `-b:v` | 参数语法有效 | macOS 未实测；`-q:v` 在 VideoToolbox 中的实际语义需真机确认 |
| `prores_ks`（非硬编，顺带发现） | 落入通用分支 → `-crf 23` | `prores_ks` 在 n9.1 没有 `-crf` 选项（`ffmpeg -h encoder=prores_ks` 无此项） | **观察项**：`-crf` 大概率被忽略，ProRes 质量档不受滑块控制；超出本任务 hw 范围，建议另立任务确认 |

---

## 8. 观察项（非缺陷）

| ID | 内容 | 证据 |
|---|---|---|
| OBS-01 | `-hwaccel vaapi` 解码 + 软件编码（AV1/VP9/MPEG-4/ProRes/WMV 源）全部可用，10-bit/444 在软编路径保留；此前 task-1 报告标注“未验证”的解码路径本次已覆盖 | §5.10，全部 exit 0 + 完整解码 |
| OBS-02 | `useHwAccel=true` + `videoCodec=copy` 时完全绕过硬编 plumbing 与滤镜，宽高参数被忽略（copy 语义） | §5.11 |
| OBS-03 | `faststart` / `stripMetadata` / `extraArgs` 在硬编路径行为与软编一致；带空格的 metadata 经 `QProcess::splitCommand` 正确保留 | §5.11（moov/mdat 偏移、title 断言） |
| OBS-04 | ≥128 的奇数尺寸（641×361）VA-API 可正常输出（内部对齐 + 裁剪），因此 HW-04 的根因是最小尺寸限制而非“所有奇数尺寸都不支持” | §5.3 |

---

## 9. 未覆盖与已知限制

1. **AMF / QSV / NVENC / VideoToolbox 未执行**：仅静态审查（§7）。Windows AMD（AMF）、Intel（QSV）、NVIDIA（NVENC）、macOS（VideoToolbox）的真实行为需对应硬件回归。
2. **VA-API 编码 10-bit / 4:4:4 不可达**：当前实现固定 `format=nv12`，因此无法验证 RX 6600 的 HEVC Main10 编码能力；若实现 p010 分支，需要另测。
3. **硬件解码能力矩阵未穷举**：只验证了 h264 / hevc / vp9 / 10-bit hevc / 444 h264 / WMV 源；AV1 硬解（RDNA2 无 AV1 解码）等组合未逐一验证。
4. **长视频 / 大文件**：只用了 0.1 s–4 s、最高 4K@30fps 0.25 s 的样本；`reverse`/`areverse` 在长视频上的内存与耗时未测（该滤镜必须整段缓冲）。
5. **并发/取消**：本任务不涉及；由 `tst_ffmpeg_service` 覆盖。
6. 工作树在测试期间存在用户并发未提交改动（26 条），本报告结论对应 §2 的源码快照哈希；若 `FFmpegService.cpp` 后续被改动，请以新哈希重跑 `tst_hw_params`。

---

## 10. 复现方式与测试资产

```bash
cd /media/Coding/FFChan

# 构建（内部 flock，可与其他 agent 并发）
tools/test/build_tests.sh --target tst_hw_params

# 方式 A：ctest（自动设置 fixtures 与环境变量）
tools/test/run_test.sh tst_hw_params
# 或
ctest --test-dir build-tests -R tst_hw_params --output-on-failure

# 方式 B：直接运行（查看 HWMATRIX/HWCMD 结构化日志）
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
FFCHAN_FFMPEG=/usr/bin/ffmpeg \
./build-tests/tests/tst_hw_params -o /tmp/hw.txt,txt
```

- 结构化日志前缀：`HWCMD|<id>|<完整命令>`、`HWMATRIX|<id>|exit=…|dec=…|codec=…|pix=…|WxH|fps|dur|sr|ch|size|err=…`；专项：`HWTRIM`、`HWREVTRIM`、`HWCOMPARE`、`HWRATE`、`HWSTATIC`、`HWMETA`、`HWCOPY`。
- 测试资产：`tests/unit/tst_hw_params.cpp`（仅新增该文件）；所有媒体输出均在 `QTemporaryDir`，测试结束自动清理；`QSettings` 重定向到临时目录，不读写开发者真实配置。
- 本次未修改：`src/`、`qml/`、`CMakeLists.txt`、`Makefile`、`Makefile.win`、`.vscode/`；未 revert 任何用户未提交改动。

---

## 11. 建议的处理优先级

| 优先级 | 事项 | 建议动作 |
|---|---|---|
| **P1** | HW-01 反向+裁剪输出错误片段 | 修复 `-t` 位置（reverse 时改为输入选项）或前置 `trim` 滤镜；补回归（测试已就位，修复后 XFAIL 会变 XPASS） |
| **P2** | HW-02 硬编 preset 无效果 | VA-API 映射 `-quality`、QSV 映射 `-preset`；否则 UI 置灰 |
| **P2** | HW-03 10-bit/444 静默降级 | UI 明确“硬编固定 8-bit 4:2:0”，或实现 p010/Main10 分支 |
| **P2** | HW-04 小尺寸硬编失败 | 前置校验/提示（<128 时禁用硬编或自动改软编） |
| **P2** | HW-05 AAC 192 kHz 失败 | 采样率 >96 kHz 时对 AAC 禁用/回退并提示（非硬编专属） |
| **P3** | HW-06/07/08/09 | 文案与边界校验；AMF/QSV/VideoToolbox 需真机回归确认 |
