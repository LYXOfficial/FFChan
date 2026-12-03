# 复古编解码器 · 极限 / UI 追加测试报告

> 生成时间：**2026-12-03 04:05 +0800**
> 基线：`04c7da3 feat(queue): parallel task execution and audio-only video synthesis`
> 目标：在完成复古格式追加后，按 `.agents/TEST_METHODOLOGY.md` 做全量回归，并针对
> `9f91644` / `261a330` / `04c7da3` 以及本轮复古编码器改动做严苛追加：
> 极端尺寸、像素格式、滤镜叠加、纯音频源、GIF、10-bit/444、stream copy、能力过滤与 UI 展现。
> 环境：Linux x86_64、Qt 6.12.1、FFmpeg n9.1、`build-tests/`（Debug + ccache + offscreen）。

## 1. 新增测试

| 文件 | 内容 |
|---|---|
| `tests/unit/tst_retro_extreme.cpp` | 9 个槽 / 约 150 次真实 FFmpeg 编码：新编码器「视频×音频」交叉组合、全部公开 `pixFmts`、1×1/17×17/321×241/720p/2K/4K、全滤镜叠加、纯音频源合成、1×1/101×99 GIF、10-bit/yuv444 源、`canStreamCopy()` 真复制、能力位与参数一致性 |
| `tests/unit/tst_capability_filter.cpp` | 4 个槽：用假 `ffmpeg` 构造「未编译某编码器 / 缺 libopencore_amrnb / APV 探测成功或失败」的构建，验证 `filterAvailableCodecs()`、AMR 容器隐藏、APV 输出门控 |
| `tests/gui/tst_qml_smoke.cpp` | 新增 `convertPage_retroCodecsDriveCapabilityUi`：容器双列（视频/音频）排序、msvideo1 固定像素格式、msmpeg4v2 仅码率、zmbv 无损、qtrle argb、RM/AMV、libgsm 无码率控件，以及 5 张 UI 截图 |
| `qml/pages/ConvertPage.qml` + `translations/*` | 新增 `retroSpecHint` 提示：DV/H.261/AMV/H.263+/SVQ1/RealVideo/Cinepak/MS Video 1 的固定规格或上限会直接显示在视频编码器下方 |

新增截图：`.agents/screenshots/retro-ui-01-msvideo1-fixed-rate.png`、
`retro-ui-02-msmpeg4v2-bitrate-only.png`、`retro-ui-03-rm-realvideo.png`、
`retro-ui-04-amv.png`、`retro-ui-05-libgsm.png`。

## 2. 发现并修复的真实缺陷

以下均为「UI 可选、真实 ffmpeg 失败/崩溃」的路径，不是测试脚本问题。

### R-EXT-01 Cinepak / MS Video 1 未按 4×4 宏块对齐（P2）

- 复现：
  ```bash
  ffmpeg -y -f lavfi -i color=red:s=1x1:d=0.3:r=10 -loop 0 one.gif
  ffmpeg -y -i one.gif -c:v cinepak -pix_fmt rgb24 -an out.avi
  # [cinepak] width and height must be multiples of four (got 1x1)
  ffmpeg -y -i one.gif -c:v msvideo1 -pix_fmt rgb555le -an out.avi
  # [msvideo1] width and height must be multiples of 4
  ```
- 影响：1×1 / 101×99 等常见表情包 GIF、以及用户自定义奇数尺寸，选择 Cinepak/MS Video 1 会直接失败。
- 修复：`tuneRetroVideo()` 对两者按 4 对齐（无显式尺寸时追加
  `scale='max(4,trunc(iw/4)*4)':'max(4,trunc(ih/4)*4)'`）。
- 回归：`extremeTargetSizes_alignAndCap`、`gifExtremes_areAligned`。

### R-EXT-02 H.263+ 超过 2048×1152 无法编码（P2）

- 复现：4K/2K 目标 + `h263p` → `H.263 does not support resolutions above 2048x1152`。
- 影响：UI 提供 4K / 2K 预设；1 秒素材也会失败。
- 修复：按比例降采样并 16 对齐，最高 2048×1152；无显式目标时用
  `scale='min(2048,iw)':'min(1152,ih)':force_original_aspect_ratio=decrease` 再对齐。
- 回归：`extremeTargetSizes_alignAndCap`（3840×2160 → 2048×1152）。

### R-EXT-03 RealVideo（rv10/rv20）高分辨率失败或产出坏 RM（P2）

- 复现：`rv10 1920×1080` → 编码器 `Invalid argument`；`rv20 1920×1080` → RM muxer
  `Muxing packets larger than 64 kB` / `Not yet implemented`，输出不完整。
- 修复：rv10/rv20 统一按比例上限 1280×720，并保持 16 对齐。
- 回归：`extremeTargetSizes_alignAndCap`（1920×1080 与 4K → 1280×720）。

### R-EXT-04 SVQ1 4K 触发 FFmpeg 断言崩溃（P2）

- 复现：`-vf scale=3840:2160 -c:v svq1` →
  `Assertion length <= put_bits_left(pb) failed at libavcodec/bitstream.c:58`（进程 abort）。
- 修复：SVQ1 上限 2560×1440（3200×1800 实测可用，但留安全边界），并保持 /4 对齐。
- 回归：`extremeTargetSizes_alignAndCap`（3840×2160 → 2560×1440）。

### R-EXT-05 固定规格只在参数层生效，UI 不展示（P3，体验）

- 现象：AMV 输出强制 25 fps / 22050 Hz 单声道，DV 强制 720×480 或 720×576，
  H.261 强制 352×288，但 UI 仍显示「保持原帧率 30 fps」「保持原分辨率 640×360」。
- 修复：新增 `retroSpecHint` 提示行（7 个 i18n 键），在视频编码器下方明确展示固定规格/上限。
- 回归：新增 GUI 用例断言 AMV 显示「25 fps」、H.261 显示「352×288」、DV 显示「720×480」、
  RealVideo 显示「1280×720」、Cinepak/MS Video 1 显示「4 对齐」。

## 3. 覆盖与判定方式

- **行为级**：每条用例都真实执行 `buildTranscodeArgs()` 生成的命令，`ffprobe` 校验
  `codec_name` / `pix_fmt` / 宽高 / 采样率 / 声道 / 时长，并用
  `ffmpeg -v error -i out -f null -` 完整解码。
- **极端尺寸**：1×1、17×17、101×99、321×241、720p、2K、4K；固定规格（DV/H.261）与上限（H.263+/SVQ1/RV）。
- **滤镜叠加**：奇数 crop 201×101 + rotate 90 + flip + pad + sepia + blur + sharpen +
  23.976 fps + reverse + trim + 5 段 EQ + cathedral 混响 + compressor + limiter +
  loudnorm + stripMetadata + extraArgs，逐个复古编码器出片。
- **输入形态**：正常 H.264、纯音频 MP3（合成黑场）、1×1/101×99 GIF、10-bit HEVC、
  yuv444 H.264、无音频源。
- **容器/编码**：AVI/MOV/WMV/ASF/FLV/MKV/RM/AMV 与新增音频编码交叉；
  `canStreamCopy()` 声称可复制的 19 个组合全部用真实 `-c copy` 验证。
- **能力门控**：假 `ffmpeg` 覆盖「缺 cinepak/msvideo1/libgsm」「缺 libopencore_amrnb」
  「APV 探测成功/失败/缺编码器」，断言 UI 列表与容器同步隐藏/出现。

## 4. 最终验证

| 项目 | 结果 |
|---|---|
| `python3 tools/lint/run_lint.py --all` | **7/7 PASS，0 findings**（qml / i18n 368 键 / qrc / shell / cpp warnings / clang-tidy / format） |
| `CCACHE_DIR=/tmp/ffchan-ccache bash tools/test/build_tests.sh` | 通过（自动发现 `tst_retro_extreme`、`tst_capability_filter`） |
| `ctest --test-dir build-tests --output-on-failure` | **17/17 PASS**（unit + GUI + e2e + fixtures，含新增 `tst_mp2_support`） |
| `CCACHE_DIR=/tmp/ffchan-ccache make OFFLINE=1` | 通过 |
| `QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan` | `EXIT=124`；在清空 `DISPLAY/XAUTHORITY/DBUS` 的纯无头环境下 stderr 为空 |

> 环境备注：本机 shell 自带 `DISPLAY=:1` 但无 X 授权，Qt multimedia 的 VA-API 探测会打印
> `Authorization required, but no authorization protocol specified`；这是环境噪声，
> 清空显示相关变量后同一条冒烟命令完全静默。仓库内 ctest 已使用 offscreen + 静默音频环境。

## 5. 追加：MP2 输出支持

- 新增音频输出容器 `mp2`（MPEG Audio Layer II），并把它排在音频容器列表末尾
  （`mp3, m4a, flac, wav, opus, aac, ogg, ac3, aiff, wma, mka, wv, caf, amr, au, mp2`），
  避免把冷门格式放在常用格式前面。
- 在真正能封装的容器中提供 MP2 编码：AVI、MOV、WAV、TS、MPG/VOB、MKV/MKA/NUT；
  MP4/WebM/FLV/WMV/3GP 不提供（muxer 不支持或被 FFmpeg 映射成 mp3）。
- 在每个容器的音频编码器列表中，MP2 放在主要编码器之后、`copy/none` 之前；
  MPG/VOB 例外（MP2 是该容器的原生/常用编码，保持首位）。
- 能力与兜底：
  - `audioCodecCapabilities("mp2")` 暴露 `maxBitrate=384`，自定义码率控件与
    `buildTranscodeArgs()` 双重钳制（32..384 kbps）；
  - 采样率自动落到 16/22.05/24/32/44.1/48 kHz（其他值回退 48 kHz）；
  - 多声道输入自动降到双声道；
  - `.mp2` 输入已在 `isMediaFile()` 中识别，文件对话框与首页过滤器补上 `*.mp2`；
  - `canStreamCopy()` 只对真实支持 MP2 的容器返回 true。
- 新增 `tests/unit/tst_mp2_support.cpp`（6 个槽）与 GUI 用例
  `convertPage_mp2OutputAndCapabilities`，覆盖列表顺序、真实编码/解码、
  码率钳制、96 kHz/5.1 回退、`.mp2` 探测与 stream copy。
- 截图：`.agents/screenshots/mp2-ui-01-output.png`（本地，gitignore）。

## 6. 结论

复古编码器在主路径之外的高风险路径（小尺寸、4K、固定规格、纯音频、GIF、10-bit/444、
stream copy、能力过滤、UI 控制显隐）已全部覆盖并通过；期间发现并修复 4 个真实导出缺陷
和 1 个 UI 规格展示问题。新增测试不依赖真实 GPU / 声卡 / 网络，可在 CI 离线复现。
