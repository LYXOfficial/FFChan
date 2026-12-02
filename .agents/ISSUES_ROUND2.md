# FFChan Round-2 严苛测试问题表

> 基线：HEAD `7d89ffa`（第一轮问题已修复、新增 GIF→视频）
> 生成时间：**2026-12-02 14:00 +0800**
> 第一轮问题与修复：`.agents/ISSUES.md`、`.agents/FIX_REPORT.md`
> 本轮人工/自动化详细报告：`.agents/MANUAL_ROUND2.md`、`.agents/FEAT_ROUND2.md`
> 测试方法：`.agents/TEST_METHODOLOGY.md`
>
> 说明：以下均为 Lead 已独立复核的**新增问题**（不是第一轮回归）。所有命令均可直接复现；测试时不发出声音（`source tests/support/quiet-audio.env`）。
>
> **最终状态（2026-12-02 22:50，已修复）**：✅ **R2-01、R2-02、R2-03、R2-04、R2-05、R2-10 均已解决**；全量 `ctest` **11/11 PASS（100%，含 `tst_round2_features` 全绿）**，严格 `make lint` **7/7 PASS（0 findings）**，离线 `MinSizeRel` 发布构建与无头冒烟通过。

## P2

### ✅ [已解决] R2-01 反向预览（reverse preview）取文件尾部，而非“当前位置起 8 秒”的反向

- **级别**：P2（预览内容与界面位置不一致；导出已修复，预览仍错误）
- **现象**：`renderPreviewClip()` 使用 `-ss <current> -t <8s> -vf reverse`。`reverse` 先缓冲 `[current, EOF)`，`-t` 再截取反向流头部 → 得到**文件尾部 8 秒的反向**，而不是 `[current, current+8s]` 的反向。
- **复现（C++/Qt 探针，Lead 已复核）**：
  - 素材：0–2s 黑、2–4s 白；
  - `renderPreviewClip({inputPath: tones.mp4, previewStartSec: 0.5, previewDurationSec: 1.0, reverseVideo: true})`；
  - 输出首帧 luma 实测 **235（白，文件尾部）**；按 `[0.5,1.5]` 反向应为 **16（黑）**。
  - 音频 `areverse` 同理（`440Hz` 区间会变成尾部 `880Hz`）。
- **源码**：`src/services/FFmpegService.cpp:905-916`（`if (!forPreview && ...)` 跳过 `trim=duration` + `setpts`）、`1563-1576`（`renderPreviewClip` 的 `-ss/-t`）、`1016-1026`（`areverse` 同样跳过）。
- **影响**：用户点“反向预览/试听”时，看到的不是当前播放位置后的内容；长视频（>8s）尤其明显。
- **人工复核（manual-round2）**：预览片段 3.498s，首帧 YAVG=235、音频 zcr=0.0366（≈880Hz）；截图 `24-preview-at05.png`、`26-export-done.png`。
- **修复方向**：preview 模式也用 `previewDurationSec` 在 `reverse`/`areverse` 前插入 `trim=duration=<previewDurationSec>` + `setpts`/`asetpts`；或先切出窗口再反向。

### ✅ [已解决] R2-02 显式选择硬件编码器 + 小尺寸裁剪/缩放时没有回退，直接失败

- **级别**：P2（UI 可选路径，硬件默认开启；错误信息对普通用户不可读）
- **现象**：自动解析（`libx264 → h264_vaapi`）的小尺寸会回退软编；但用户在编码器下拉框中**显式选择 `h264_vaapi`/`hevc_vaapi`** 时，`rawVideoCodec == videoCodec`，回退条件 `rawVideoCodec != videoCodec` 不成立 → 仍然调用 VA-API，101×101/200×100 失败。
- **复现（Lead 已复核）**：
  ```bash
  ffmpeg -y -vaapi_device /dev/dri/renderD128 \
    -i build-tests/test-fixtures/sample_h264.mp4 \
    -c:v h264_vaapi -qp 28 \
    -vf crop=101:101:0:0,format=nv12,hwupload -an /tmp/out.mp4
  # [h264_vaapi] Hardware does not support encoding at size 112x112
  #             (constraints: width 128-4096 height 128-4096)
  # exit 234，输出为空
  ```
- **源码**：`src/services/FFmpegService.cpp:1053`（`usingVaapiEnc && useHwAccel && rawVideoCodec != videoCodec`；显式 hw 编码器永远不满足）、`1055-1066`（smallScale/smallCrop 判定）；UI 编码器列表含硬件项 `FFmpegService.cpp:618-624`。
- **影响**：用户从列表选 `h264_vaapi` 后裁剪到小区域或自定义小尺寸，任务立即失败；同一输入用 libx264 正常。
- **feat-round2 结论**：错误信息本身明确（`Hardware does not support encoding at size ...`），但 UI 队列只显示“FFmpeg 执行失败”；按“可接受但可改进”可降为 P3。Lead 保留 **P2** 的理由：硬件编码器在 UI 下拉框中可见且无预检/回退，普通用户不会读日志。
- **修复方向**：回退条件不依赖 `rawVideoCodec != videoCodec`，改为“最终编码器是 VA-API 且目标/裁剪尺寸 <128”；显式选择时要么回退软编并提示，要么在 UI 禁用/校验并给出可读错误。

### ✅ [已解决] R2-03 1×1（或任一维为 1）GIF 转视频：自动偶数对齐得到 0×0，编码失败

- **级别**：P3（合法但极端的输入；GIF→视频新功能）
- **现象**：GIF 输入默认使用 `scale=trunc(iw/2)*2:trunc(ih/2)*2` 做偶数对齐；当宽或高为 1 时得到 0，libx264/VP9 直接报 `width not divisible by 2 (1x1)` / `Invalid argument`，输出为空。
- **复现（Lead 已复核）**：
  ```bash
  ffmpeg -y -f lavfi -i "color=red:s=1x1:d=0.2" -loop 0 one.gif
  ffmpeg -y -i one.gif -c:v libx264 -crf 28 -preset ultrafast \
    -vf "scale=trunc(iw/2)*2:trunc(ih/2)*2" -pix_fmt yuv420p -an one.mp4
  # [libx264] width not divisible by 2 (1x1)
  # exit 187，输出为空
  ```
  `1×N`、`N×1` 同理（某一边为 0）。
- **源码**：`src/services/FFmpegService.cpp:1199`（GIF/奇数尺寸统一偶数对齐）、`844`（预览 `min(640,trunc(iw/2)*2)`）、`1456`（兼容代理 `min(960,trunc(iw/2)*2)`）同样存在 1px 源风险。
- **影响**：GIF 转视频/兼容预览/预览片段对 1px 源静默失败；用户只会看到任务失败。
- **feat-round2 复核**：`gifOneByOneInput` 失败，exit 187、0 字节；`scale=trunc(iw/2)*2` 对 1 得 0，ffmpeg 把 0 当自动 → 仍 1×1。
- **修复方向**：偶数对齐用 `max(2,trunc(iw/2)*2)`，或在宽/高 <2 时跳过缩放/明确拒绝并提示。

## P2（续）

### ✅ [已解决] R2-04 新功能 GIF→视频在默认硬件加速下，小尺寸/奇数 GIF 直接失败

- **级别**：P2（新功能主路径；硬件加速默认开启，小 GIF 很常见）
- **现象**：GIF 专用处理（偶数对齐 + `-pix_fmt yuv420p`）只在 `isGifInput && !usingVaapiEnc` 时追加；默认 `useHwAccel=true` 时解析为 `h264_vaapi`，直接走 `format=nv12,hwupload`，没有偶数对齐、也没有基于 GIF 尺寸的 VA-API 128×128 回退。
- **复现（Lead 已复核，C++ 探针调用 buildTranscodeArgs）**：
  - 输入 `100×100` GIF，`useHwAccel=true`、`videoCodec=libx264`、默认目标尺寸：
    ```bash
    ffmpeg -y -vaapi_device /dev/dri/renderD128 -i small.gif       -c:v h264_vaapi -qp 23 -vf format=nv12,hwupload -an out.mp4
    # [h264_vaapi] Hardware does not support encoding at size 112x112
    #             (constraints: width 128-4096 height 128-4096)
    # failed，0 字节
    ```
  - `101×99` GIF 同样失败（未做偶数对齐）；关闭硬件加速后 100×100/101×99 均可成功。
  - 160×120 GIF 可成功。
- **源码**：`src/services/FFmpegService.cpp:1188-1210`（GIF 分支包在 `!usingVaapiEnc` 内）、`1053`（VAAPI 小尺寸回退只看显式 width/height/crop，不看 GIF 源尺寸）、`1055-1066`；UI 默认 `ConvertPage.qml:82`。
- **影响**：用户从首页/图片页/媒体页把常见小 GIF（表情包、图标）转视频，默认硬件加速直接失败；错误只有“FFmpeg 执行失败”。
- **人工复核（manual-round2）**：101×99 GIF 默认硬件加速，队列只显示“处理失败 · FFmpeg 执行失败”；截图 `35-gif101-hw-queued.png`、`36-gif101-hw-result.png`、`37-gif101-error-detail.png`、`38-gif101-log.png`。
- **修复方向**：GIF 源按最终尺寸（含偶数对齐）判断 `<128` 时回退软编；或无条件先做偶数缩放再决定硬编；显式硬件编码器同 R2-02。

## P3

### ✅ [已解决] R2-05 GIF 循环 + 起点裁剪时的任务进度时长估算错误

- **级别**：P3（只影响进度条/任务 duration，不影响输出内容）
- **现象**：`effectiveDuration()` 返回 `(total - start) * loopCount`；真实 ffmpeg 输出为 `loopCount*total - start`。
- **复现（Lead 已复核）**：`sample_anim.gif` 1s、`loopCount=3`、`startSec=0.2`：
  - 实际命令输出 2.8s（`-stream_loop 2 -ss 0.2`）；
  - QML `effectiveDuration()` = `(1-0.2)*3 = 2.4s`。
- **源码**：`qml/pages/ConvertPage.qml:768-774`；`enqueue` 在 `:785` 使用该值。
- **影响**：GIF 循环 + 起点裁剪时进度条会提前到 100%（或按 2.4s 分母计算），任务仍能完成。

### ❌ R2-06（仍存在）无 `jpegtran` 时，JPG 4:4:4 + 渐进式静默降为 4:2:0

- **级别**：P3（跨平台/可选依赖；Windows 默认无 jpegtran）
- **现象**：`jpgProgressive=true` + `jpgSubsampling=444` 在系统无 `jpegtran` 时走 Qt 渐进式写入，实际采样变回 4:2:0（测试断言 components 17 vs 34 失败）；有 jpegtran 时正常。
- **复现**：`PATH=/tmp/ffonly`（仅 ffmpeg/ffprobe）运行 `tst_image_service export_jpg_progressiveWith444_keepsProgressive` → FAIL；带 `/usr/bin` 全部 PASS。
- **源码**：`src/services/ImageService.cpp:1227-1242`（`progressive && (sub == "420" || jpegtranBin.isEmpty())` 走 Qt 路径）；建议 UI 在无 jpegtran 时禁用 4:4:4+渐进式或提示会降采样。

### ⚠️ R2-07（仍为观察）loudnorm 在“保持原样”时强制 48 kHz

- **级别**：P3（行为变化/预期管理）
- **现象**：`sampleRate=0` 且启用 loudnorm 时，`buildTranscodeArgs` 追加 `-ar 48000`；44.1 kHz 源会被上采样到 48 kHz，而 UI 仍显示“保持原样”。
- **源码**：`src/services/FFmpegService.cpp:1246-1249`。
- **复现**：44.1k WAV + loudnorm + 采样率“保持原样” → ffprobe sample_rate=48000。
- **建议**：优先使用 `mediaInfo.sampleRate`；或在 UI 标注 loudnorm 会统一到 48k。

### ⚠️ R2-08（仍为观察）VA-API 缩放 129×129 输出奇数尺寸

- **级别**：P3（长尾兼容性）
- **现象**：`feat-round2` 的 `vaapiScaleBoundary(scale_129)` 输出 129×129（h264_vaapi 内部填充），奇数宽高对部分播放器/后续处理不友好；101/127 回退软编后为偶数，128 正常。
- **源码**：`FFmpegService.cpp:1055-1066`（只有 <128 回退，129 不回退/不对齐）。
- **建议**：对 VA-API 输出统一偶数对齐（或至少提示）。

### ✅ [已解决] R2-10 小尺寸 GIF 硬编失败时 UI 只显示泛化错误（可诊断性）

- **级别**：P3（与 R2-04 同场景）
- **现象**：`101×99`/`100×100`/`1×1` GIF 默认硬编失败时，队列只显示“处理失败 · FFmpeg 执行失败”；展开日志才能看到 `Invalid argument` / `Hardware does not support encoding at size 112x112 (constraints: 128-4096)`。
- **证据**：manual-round2 `36-gif101-hw-result.png`、`38-gif101-log.png`、`50-gif100-hw-result.png`、`55-gif1x1-result.png`。
- **修复**：工作树 `TaskQueueManager.cpp:540+` 已在失败消息中附加 stderr 最后一条 error/invalid/not supported 行。
- **建议**：如需更友好，可把 VA-API 约束映射成中文提示。

### ⚠️ R2-11（观察）右侧页签 Flow 在大窗口/特定字体下换行

- **级别**：P3/观察（不影响功能）
- **现象**：窗口 1500×940 时“剪辑与高级”被 Flow 换到第二行且未激活时无胶囊背景，视觉上像分组标题；1180×730 正常。
- **来源**：manual-round2 第 5 节；未单独截图索引，建议修复时用 1500×940 复现。
- **建议**：右侧 inspector 页签使用 `Flow` 时给每个 tab 固定最小宽度/统一 `active` 背景，或改为可横向滚动。

### ⚠️ R2-09（仍为观察）AAC 采样率钳位是静默的

- **级别**：P3（体验）
- **现象**：UI 仍允许 176400/192000，实际输出 88200/96000；无提示。
- **源码**：`FFmpegService.cpp:1243-1249`；UI `ConvertPage.qml:158-159`。
- **建议**：选择 AAC 时禁用 >96k 选项或标注会钳位。

## Round-2 验证汇总（人工 + 自动化）

- **人工（manual-round2，96 张截图）**：
  - ✅ 反向+裁剪导出（YAVG=16、zcr=0.018312、1.000s、h264/yuv420p）；
  - ✅ QueueFlyout 外点关闭、Markdown 富文本渲染、PDF→TXT 可读、GIF 循环控件仅 GIF 显示、无 QML Shortcut/position 警告；
  - ❌ 反向预览（R2-01）、101×99/100×100/1×1 GIF 默认硬编失败（R2-04/R2-03）、失败提示泛化（R2-10）。
  - 未覆盖：GIF 各循环档端到端、webm/mkv、透明/大写 GIF、图片页入口、MOV/M4V UI、warm/sepia pix_fmt、显式 VAAPI、AAC 192k、PNG 压缩、最小窗口/主题/极端 UI。
- **自动化（feat-round2，`tests/unit/tst_round2_features.cpp`，45 PASS / 2 FAIL）**：
  - ✅ GIF loop 1/3/10 时长 1/3/10s；101×99→100×98；透明/单帧/大写；mp4/webm/mkv；无音频 none/aac；非法 loop clamp；reverse+trim 视频/音频多组 luma/zcr；VAAPI 小裁剪回退/101/127/128/129；AAC 钳位；loudnorm 48k；MOV/M4V 列表+实编；canStreamCopy；PNG 压缩递减；PDF→TXT；Markdown 配置；
  - ❌ `reversePreviewFirstFrameMatchesTrimRange`（R2-01）、`gifOneByOneInput`（R2-03）。
- **仍需修复后回归**：R2-01、R2-02（建议）、R2-03、R2-04、R2-05、R2-06、R2-10；R2-07/08/09/11 为体验/观察项。
