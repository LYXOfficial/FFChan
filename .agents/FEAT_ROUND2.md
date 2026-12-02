# FEAT_ROUND2 — 7d89ffa 修复回归 + GIF→视频 新增自动化测试报告

> 生成时间：**2026-12-02 14:05 +0800**
> 仓库：`/media/Coding/FFChan`，HEAD `7d89ffa fix: resolve audit issues, clean lint warnings, and add GIF-to-video support`
> 新增文件：`tests/unit/tst_round2_features.cpp`（本报告只新增测试与文档，未修改 `src/`、`qml/`、`CMakeLists.txt`、`Makefile`；未 revert 任何用户/其他 agent 改动）
> 环境：Qt 6.12.1 + Qt Test，FFmpeg n9.1（`/usr/bin/ffmpeg`），AMD VA-API（`/dev/dri/renderD128`，`h264_vaapi`/`hevc_vaapi` 真机可用），`build-tests/`（Debug、ccache、offscreen、静默音频 env）。

---

## 1. 结果总览

| 项目 | 数值 |
|---|---|
| 新增测试文件 | `tests/unit/tst_round2_features.cpp`（1 个文件，CMake 自动发现） |
| 测试槽（test slots） | **19** 个（A:5 / B:4 / C:3 / D:7） |
| Qt Test 用例总数 | **47**（45 个内容用例 + initTestCase/cleanupTestCase） |
| 数据行级用例（含参数化行） | **45**：**43 通过 / 2 失败** |
| 失败（真实缺陷） | **2 项**：`R2-REVPREVIEW-01`（**P2**）、`R2-GIF-1x1`（**P3**） |
| 观察项（不判失败、需产品决策） | **2 项**：显式 `h264_vaapi` 小尺寸不自动回退（P3）、VA-API scale 129 保留奇数尺寸（观察） |
| 单次运行耗时 | ≈ **8.7 s**（含 ctest fixtures 约 8.8 s） |
| 命令 | `tools/test/build_tests.sh tst_round2_features` → `tools/test/run_test.sh tst_round2_features` |

> ctest 结果为 **1 个测试二进制失败**，原因就是上述 2 个失败用例；其余 43 个内容用例全部 PASS。
> 失败断言**未放宽**：反向预览首帧要求严格落在 `[0.5,1.5]` 反向区间；1×1 GIF 要求产出合法可解码视频。

---

## 2. 覆盖矩阵与结果

### A. GIF → 视频（新功能）

| 用例 | 覆盖点 | 结果 | 实测证据 |
|---|---|---|---|
| `gifLoopCountDurations`（3 行） | loopCount 1/3/10：`-stream_loop N-1` 在 `-i` 前、时长 ≈ N×1.0 s、可完整解码 | ✅ 3/3 PASS | dur=1.000 / 3.000 / 10.000 s |
| `gifEdgeInputs`（4 行） | 奇数 101×99→100×98、大写 `.GIF`、透明 GIF、单帧 GIF；均 yuv420p+偶数尺寸+可解码 | ✅ 4/4 PASS | 100×98 / 160×120 / 64×64 / 32×32，dur 1.0/1.0/1.0/0.1 |
| `gifOneByOneInput` | 1×1 GIF 自动 2 对齐后产出合法视频 | ❌ **FAIL（P3 缺陷）** | exit=187，0 字节；`width not divisible by 2 (1x1)` |
| `gifContainersAndAudioModes`（4 行） | mp4/libx264、webm/libvpx-vp9、mkv/libx264；无音频输入时 audioCodec=`none`/`aac` 均产出合法文件且无音轨 | ✅ 4/4 PASS | h264/vp9/h264，fmt mp4/webm/matroska，dur 1.000 s，无 audio stream |
| `gifArgConstructionAndLoopClamp`（6 行） | `-stream_loop` 位置/取值；`-pix_fmt yuv420p`；自动偶数 scale；非法 loopCount 0/-5/101/200 钳位且不崩溃；101 实跑输出 100 s | ✅ 6/6 PASS | 0/-5→1（无 stream_loop，dur 1.0）；101→100（stream_loop 99，dur 100.000）；200→99 |

### B. 反向 + 裁剪（HW-01 修复回归）

素材：4 s，视频 [0,2) 黑 / [2,4) 白；音频 [0,2) 440 Hz / [2,4) 880 Hz。

| 用例 | 覆盖点 | 结果 | 实测证据 |
|---|---|---|---|
| `reverseTrimVideo`（5 行） | 裁剪 0.5–1.5 / 0–1 / 2–4 / 无裁剪 / start>end；首帧 luma；`trim→setpts→reverse` 顺序；`-t` 语义 | ✅ 5/5 PASS | 首帧 luma：0.5–1.5=**0.0**（修复前≈235）、0–1=0.0、2–4=255.0、无裁剪=255.0、start>end=255.0；时长 1/1/2/4/1 s |
| `reverseTrimAudio`（5 行） | 同上音频；首秒过零率；`atrim→asetpts→areverse` 顺序 | ✅ 5/5 PASS | zcr：0.5–1.5=**0.110**（修复前≈0.220）、0–1=0.110、2–4=0.220、无裁剪=0.220、start>end=0.220 |
| `reverseTrimVaapiScaleFps` | reverse video+audio + trim + VA-API(h264_vaapi) + scale 160×128 + fps 24 | ✅ PASS | dur=1.000、fps=24.00、luma=0.0、zcr=0.110、pix_fmt yuv420p、可解码 |
| `reversePreviewFirstFrameMatchesTrimRange` | `renderPreviewClip(previewStartSec=0.5, previewDurationSec=1.0, reverseVideo=true)` 首帧是否对应 `[0.5,1.5]`；同时含非反向对照组 | ❌ **FAIL（P2 缺陷）** | 对照组 luma=**0.0**（`-ss 0.5` 定位正确）；反向预览 luma=**255.0**（取到文件尾 [3,4)） |

### C. VA-API 小尺寸

| 用例 | 覆盖点 | 结果 | 实测证据 |
|---|---|---|---|
| `vaapiSmallCropFallsBackToSoftware` | `useHwAccel=true + libx264 + crop 101×101` → 自动回退软编，args 不含 `_vaapi`/`-vaapi_device`，含偶数对齐；输出可解码 | ✅ PASS | `-c:v libx264`、`-vf crop=101:101:0:0,scale=trunc(iw/2)*2:trunc(ih/2)*2`；输出 **100×100** yuv420p |
| `vaapiExplicitSmallCropClearErrorOrFallback` | 显式 `videoCodec=h264_vaapi + crop 101×101`：期望回退或明确报错 | ✅ PASS（按“明确报错”分支） | exit=234；stderr 含 `Hardware does not support encoding at size ... (constraints: width 128-4096 height 128-4096)` → 明确但**未自动回退**（观察项 P3，见 §4.1） |
| `vaapiScaleBoundary`（4 行） | 显式 scale 101/127/128/129 | ✅ 4/4 PASS | 101→软编 100×100；127→软编 126×126；128→VAAPI 128×128；129→VAAPI **129×129**（奇数，见 §4.2） |

### D. 其它修复回归

| 用例 | 覆盖点 | 结果 | 实测证据 |
|---|---|---|---|
| `aacHighSampleRateClamped`（3 行） | AAC 176400→88200、192000→96000、48000 不变；参数与真实输出采样率 | ✅ 3/3 PASS | 输出 88200 / 96000 / 48000 Hz，均可解码 |
| `loudnormDefaultsTo48k` | loudnorm 且未指定采样率 → `-ar 48000` | ✅ PASS | 参数含 `-ar 48000`，输出 48000 Hz |
| `movM4vCodecListsHaveNoInvalidCombos` | MOV/M4V 视频/音频列表含必需项、无已知无效组合（av1/vp9/opus/flac/PCM 等）；代表组合真实编码 | ✅ PASS | mov: libx264/libx265/prores_ks/aac/alac/mp3/ac3/pcm；m4v: libx264(+h264_vaapi)/aac/alac/ac3；实跑 mov/libx264+aac、mov/prores_ks+pcm_s16le、m4v/libx264+aac 均成功 |
| `canStreamCopyRegressions` | `mp4+flac`、`avi+mp3` 必须 true；`mp4+prores`、`m4v+hevc/av1`、`mov+flac`、`m4v+mp3` 必须 false | ✅ PASS（8 例） | 全部符合 |
| `pngCompressionLevelsDecreaseSize` | pngCompression 0/3/6/9（1920×1080 素材）体积递减 | ✅ PASS | 0=**8,308,808 B**、3=256,124 B、6=233,436 B、9=233,385 B；严格递减，9 档比 0 档小 97.2% |
| `pdfToTextKeepsWordsTogether` | 120 行文本 → 多页 PDF → txt，不逐字符换行 | ✅ PASS | 124 行中仅 4 行单字符（3.2%），正文含 `FFChan` |
| `markdownPreviewConfiguration` | DocumentsPage.qml 启用 `TextEdit.MarkdownText` + `PlainText` 分流；预览缓冲为原始 Markdown | ✅ PASS（静态+服务） | 命中 `textFormat: TextEdit.MarkdownText`、`PlainText`、`.md` 分流；`readTextPreview` 返回含 `# FFChan Test Document` / `**world**` |

---

## 3. 失败项（真实缺陷）

### 3.1 R2-REVPREVIEW-01（P2，静默错误内容）— 反向预览取文件尾部，与导出的反向+裁剪区间不一致

- **测试**：`reversePreviewFirstFrameMatchesTrimRange`（`tests/unit/tst_round2_features.cpp:1256` 断言处）
- **场景**：`renderPreviewClip({inputPath: tones.mp4, previewStartSec: 0.5, previewDurationSec: 1.0, reverseVideo: true, hasVideo: true, hasAudio: false})`
- **期望**：首帧来自反向后的 `[0.5,1.5]` 区间。双色素材该区间全黑 → luma ≈ 0–16。
- **实际**：首帧 **luma = 255.0（白）**，即预览显示文件尾部 `[3,4)` 的反向；对照组（同样的 `-ss 0.5 -t 1.0`，不反向）首帧 luma = 0.0，证明 `-ss` 定位本身正确，问题只在 reverse 路径。
- **完整 App 同型命令**（由 `renderPreviewClip` 生成）：
  ```bash
  ffmpeg -y -hide_banner -loglevel error -ss 0.500 -i <tones.mp4> -t 1.00 \
    -c:v libx264 -preset ultrafast -crf 26 -pix_fmt yuv420p \
    -vf "scale='min(640,trunc(iw/2)*2)':-2:flags=bilinear,reverse" \
    -an -movflags +faststart <preview.mp4>
  # 首帧 luma = 255（期望 0–16）；输出时长 1.000 s
  ```
- **根因**：
  - `FFmpegService::renderPreviewClip()`（`src/services/FFmpegService.cpp:1541-1601`）把 `-ss` 放在 `-i` 前、`-t` 放在输出侧（1556-1561），随后 `buildVideoFilters(opts, true, false)`（1574）生成 `reverse`。
  - `buildVideoFilters()` 的 trim+setpts 修复只在 `!forPreview` 分支插入（`FFmpegService.cpp:908`）；预览路径跳过 trim。
  - `-t` 是输出选项，`reverse` 会先缓冲整个 `[0.5, EOF)`，再从缓冲尾部输出，因此首 1 s 是 `[3,4)`。
  - 音频同理：`buildAudioFilters()` 的 `atrim` 也仅 `!forPreview`（`FFmpegService.cpp:1020`），若预览开启 reverseAudio，也会取尾部。
- **影响**：导出结果正确（`reverseTrimVideo/Audio` 5+5 行全 PASS），但**预览内容不可信**：用户按预览判断“反向+裁剪”效果会看到完全不同的区间。属静默错误（exit 0、无 stderr、文件合法）。
- **建议修复方向**（未实施，未改产品代码）：预览路径同样在 `reverse`/`areverse` 前按 `previewStartSec/previewDurationSec` 插入 `trim=duration=…,setpts=PTS-STARTPTS`（或先无损切出临时片段再反向）；`-t` 保留输出侧即可。
- **复现**：
  ```bash
  cd /media/Coding/FFChan && source tests/support/quiet-audio.env
  FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures FFCHAN_FFMPEG=/usr/bin/ffmpeg \
  QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  build-tests/tests/tst_round2_features reversePreviewFirstFrameMatchesTrimRange
  ```

### 3.2 R2-GIF-1x1（P3）— 1×1 GIF 转视频失败（0 字节），自动偶数对齐对 1×1 失效

- **测试**：`gifOneByOneInput`（`tests/unit/tst_round2_features.cpp:686` 断言处）
- **场景**：`color=c=red:s=1x1:rate=10:duration=1` 生成 1×1 GIF → 使用 App 的 gif_to_video 默认参数（mp4/libx264/crf26/ultrafast）转换。
- **完整命令**（由 `buildTranscodeArgs` 生成）：
  ```bash
  ffmpeg -y -i <one_1x1.gif> -c:v libx264 -crf 26 -preset ultrafast \
    -vf scale=trunc(iw/2)*2:trunc(ih/2)*2 -pix_fmt yuv420p -an \
    -movflags +faststart <out.mp4>
  ```
- **期望**：自动对齐到可编码的最小偶数尺寸（≥2×2）并产出可完整解码的视频。
- **实际**：exit=187，输出 **0 字节**；stderr 关键行：
  ```
  [libx264] width not divisible by 2 (1x1)
  [libx264] Error while opening encoder - maybe incorrect parameters such as bit_rate, rate, width or height.
  [out#0/mp4] Nothing was written into output file ...
  ```
- **根因**：`FFmpegService.cpp:1199` 的 `scale=trunc(iw/2)*2:trunc(ih/2)*2` 对 1 得到 `0`；ffmpeg 的 `scale=0` 表示“自动/保持原尺寸”，于是帧仍为 1×1，libx264 拒绝 yuv420p 奇数宽度。FIX_REPORT 声称“任意奇数尺寸调色板 GIF 均可直接编码”，1×1 是该承诺的边界反例。
- **级别**：P3（极罕见输入；失败的 task 会显示失败，但无静默错误）。
- **建议修复方向**（未实施）：将自动对齐改为带下限的表达式，如 `scale=trunc(max(iw\,2)/2)*2:trunc(max(ih\,2)/2)*2`，或在 GIF 分支对 <2 的尺寸 pad/scale 到 2×2。
- **复现**：
  ```bash
  cd /media/Coding/FFChan && source tests/support/quiet-audio.env
  FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures FFCHAN_FFMPEG=/usr/bin/ffmpeg \
  QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  build-tests/tests/tst_round2_features gifOneByOneInput
  ```

---

## 4. 观察项（测试通过，记录供产品决策）

### 4.1 显式 `h264_vaapi` + crop 101×101 不自动回退（P3 观察）

- 用例 `vaapiExplicitSmallCropClearErrorOrFallback` 走“明确报错”分支并 PASS（任务允许“回退或明确报错”）。
- 实际命令：`ffmpeg … -vaapi_device /dev/dri/renderD128 -i sample_h264_noaudio.mp4 -c:v h264_vaapi -qp 23 -compression_level 7 -vf crop=101:101:0:0,format=nv12,hwupload …`
- ffmpeg 退出码 234，stderr：`Hardware does not support encoding at size 112x112 (constraints: width 128-4096 height 128-4096)`。
- 回退条件 `usingVaapiEnc && useHwAccel && rawVideoCodec != videoCodec`（`FFmpegService.cpp:1050-1067`）在用户显式选择硬件编码器时不成立，因此不会回退。错误清晰可理解，判定为“可接受但可改进”（P3），不计缺陷。

### 4.2 VA-API 显式 scale 129 输出奇数尺寸（观察）

- 用例 `vaapiScaleBoundary(scale_129)`：101/127 自动回退软编并偶数对齐；128 保持 VA-API 128×128；129 保持 VA-API 且输出 **129×129**（h264_vaapi 内部按编码块填充，ffprobe 报 yuv420p）。
- 非缺陷（可正常编码/解码），但奇数显示尺寸的跨播放器兼容性未在本环境验证；若产品要求“输出始终偶数”，需在 VA-API 路径也追加偶数对齐（当前仅回退/GIF 路径追加）。

### 4.3 GIF + `audioCodec=aac` 但输入无音频

- 输出合法、无音轨（`-c:a aac` 对无音频输入是 no-op），与 UI 预设“GIF 转视频默认无音频”一致；4 个容器/音频模式用例均 PASS。

---

## 5. 覆盖盲区

1. **Markdown 真实渲染**：单元测试只能验证 QML 配置（`TextEdit.MarkdownText`/`PlainText` 分流）与 `readTextPreview()` 原始文本；实际渲染效果需 GUI（已有 `tests/gui/tst_qml_smoke.cpp` 的 QML 引擎冒烟，不在本测试二进制内）。
2. **硬件范围**：本机仅 AMD VA-API；AMF / QSV / NVENC / VideoToolbox 的显式小尺寸回退、preset 映射未实测（对应 Windows/Intel/NVIDIA/macOS 真机）。
3. **反向预览音频**：只测了 `reverseVideo` 预览首帧；`reverseAudio` 预览（`audioOnlyPreview`/预览音频尾部问题，代码同样跳过 `atrim`）未做听觉/波形断言，推测存在同类缺陷，建议随后补测。
4. **1×1 仅默认 mp4/libx264**：webm/mkv 下 1×1 的表现未验证。
5. **GIF 长时长/高帧率**：loopCount 10 只基于 1 s/10 fps/160×120 fixture；超长/高帧率 GIF 的耗时与内存未覆盖。
6. **PDF→txt**：当前环境存在 `pdftotext`，实际走 `pdftotext` 优先路径；Qt6::Pdf 的“逐字符行合并”回退分支未被强制覆盖。
7. **MOV/M4V 列表**：静态断言覆盖全部已知无效组合，真实编码只抽查 3 组代表组合；全量容器×编码矩阵仍由 `tst_codec_matrix` 覆盖。
8. **VA-API 显式 129 奇数输出**：不同播放器兼容性未验证（见 §4.2）。
9. **GIF 透明语义**：只验证“透明 GIF 可成功编码为 yuv420p”，未验证透明区域颜色/Alpha 压平的具体像素值。

---

## 6. 构建 / 运行 / 复现命令

```bash
cd /media/Coding/FFChan
source tests/support/quiet-audio.env          # 禁止出声（PULSE/PIPEWIRE/ALSA 全部指向空设备）

# 构建（flock，串行安全）
tools/test/build_tests.sh tst_round2_features

# 运行（ctest 自动带 offscreen + 静默音频 env，并自动跑 fixtures_setup）
tools/test/run_test.sh tst_round2_features

# 只跑两个失败用例（直接运行二进制，需手动指定 fixture/ffmpeg env）
FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures FFCHAN_FFMPEG=/usr/bin/ffmpeg \
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
build-tests/tests/tst_round2_features \
  gifOneByOneInput reversePreviewFirstFrameMatchesTrimRange

# 全量回归（不要漏掉既有测试）
tools/test/run_test.sh 'tst_(round2_features|ffmpeg_service|hw_params|codec_matrix|image|document|core)'
```

失败用例的完整证据（命令 / stderr / 期望 / 实际 / 源码行号 / P 级别）已打印在 Qt Test 输出与本文 §3。

---

## 7. 变更清单

| 文件 | 类型 | 说明 |
|---|---|---|
| `tests/unit/tst_round2_features.cpp` | 新增 | 19 个测试槽 / 45 个内容用例；A/B/C/D 全部分组；真实执行 ffmpeg/ffprobe + 完整解码；QTemporaryDir 输出；QSettings 临时隔离 |
| `.agents/FEAT_ROUND2.md` | 新增 | 本报告 |

未修改：`src/`、`qml/`、`CMakeLists.txt`、`Makefile`、`.vscode/`；未 revert 工作树中用户/其他 agent 的既有未提交改动（`.github/workflows/ci.yml`、`BUILDING.md`、`tests/CMakeLists.txt`、`tests/e2e/*`、`tests/support/*`、`.agents/` 其余文件）。
